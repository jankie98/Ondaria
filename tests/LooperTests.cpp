/*
    Sonora - test del looper di Guitar Studio.

    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include <juce_core/juce_core.h>

#include "dsp/Looper.h"

namespace
{

using sonora::dsp::Looper;

/** Un looper con i suoi strati, un ingresso che vale sempre livello e un orologio finto. */
struct Bench
{
    static constexpr double rate = 48000.0;
    static constexpr double beatsPerSample = 2.0 / rate;    // 120 BPM
    static constexpr int bar = 96000;                       // 4/4

    Bench()     { looper.prepare (rate); }

    Looper::Layer& layer (int numSamples = 4 * bar)
    {
        layers.push_back (std::make_unique<Looper::Layer> ((int) layers.size() + 1, (size_t) numSamples));
        return *layers.back();
    }

    /** Suona input per numSamples campioni e restituisce solo quello che aggiunge il looper. */
    std::vector<float> run (int numSamples, const std::function<float (int64_t)>& input, int block = 256)
    {
        std::vector<float> loop;

        for (int done = 0; done < numSamples;)
        {
            const int num = std::min (block, numSamples - done);
            std::vector<float> left ((size_t) num), right;

            for (int i = 0; i < num; ++i)
                left[(size_t) i] = input (now + i);

            right = left;
            const auto dry = left;
            looper.process (left.data(), right.data(), num, { playing, beat, beatsPerSample, 4.0 });
            takeEvents();

            for (int i = 0; i < num; ++i)
                loop.push_back (left[(size_t) i] - dry[(size_t) i]);

            now += num;
            done += num;

            if (playing)
                beat += num * beatsPerSample;
        }

        return loop;
    }

    std::vector<float> run (int numSamples, float level = 0.0f)
    {
        return run (numSamples, [level] (int64_t) { return level; });
    }

    void takeEvents()
    {
        looper.takeEvents ([this] (const Looper::Event& e)
        {
            (e.kind == Looper::Event::Kind::ready ? ready : released).push_back (e.layer->id);
        });
    }

    Looper looper;
    std::vector<std::unique_ptr<Looper::Layer>> layers;
    std::vector<int> ready, released;
    bool playing = false;
    double beat = 0.0;
    int64_t now = 0;
};

float peakOf (const std::vector<float>& v)
{
    float peak = 0.0f;

    for (auto s : v)
        peak = std::max (peak, std::abs (s));

    return peak;
}

float biggestStep (const std::vector<float>& v)
{
    float step = 0.0f;

    for (size_t i = 1; i < v.size(); ++i)
        step = std::max (step, std::abs (v[i] - v[i - 1]));

    return step;
}

struct LooperTests final : public juce::UnitTest
{
    LooperTests() : UnitTest ("Looper", "Sonora") {}

    using State = Looper::State;
    using Begin = Looper::Begin;

    void runTest() override
    {
        beginTest ("Il giro libero dura quanto lo si suona e si ripete uguale");
        {
            Bench b;
            b.looper.start (b.layer(), Begin::now, 0.0, 0, nullptr);
            b.run (30000, [] (int64_t i) { return (float) (i % 1000) / 1000.0f; });
            expect (b.looper.getState() == State::recording);
            b.looper.close();
            expect (b.looper.getState() == State::playing);
            expectEquals ((int) b.looper.getLength(), 30000);

            const auto one = b.run (30000), two = b.run (30000);
            expectWithinAbsoluteError (one[15500], 0.5f, 1.0e-6f);
            expectWithinAbsoluteError (two[15500], 0.5f, 1.0e-6f);
            expect (b.ready == std::vector<int> { 1 });
        }

        beginTest ("Un tocco doppio per sbaglio non lascia un loop di un attimo");
        {
            Bench b;
            b.looper.start (b.layer(), Begin::now, 0.0, 0, nullptr);
            b.run (1000, 0.5f);
            b.looper.close();
            b.takeEvents();
            expect (b.looper.getState() == State::empty);
            expect (b.released == std::vector<int> { 1 });
        }

        beginTest ("La giuntura non scatta");
        {
            Bench b;
            const auto sine = [] (int64_t i) { return 0.5f * (float) std::sin ((double) i * 0.03); };
            b.looper.start (b.layer(), Begin::now, 0.0, 0, nullptr);
            b.run (30050, sine);
            b.looper.close();
            b.run (5000, sine);
            expectLessThan (biggestStep (b.run (90000)), 0.03f);
        }

        beginTest ("A battuta: aspetta la battuta e si chiude da solo");
        {
            Bench b;
            b.playing = true;
            b.beat = 1.0;
            b.looper.start (b.layer(), Begin::onBar, 1.0, 0, nullptr);
            b.run (Bench::bar * 3 / 4 - 100);
            expect (b.looper.getState() == State::waiting);
            b.run (200, 0.5f);
            expect (b.looper.getState() == State::recording);
            expectWithinAbsoluteError (b.looper.getOrigin(), 4.0, 1.0e-4);
            b.run (Bench::bar, 0.5f);
            expect (b.looper.getState() == State::playing);
            expectEquals ((int) b.looper.getLength(), Bench::bar);
            expectWithinAbsoluteError (b.looper.getLengthInBeats(), 4.0, 1.0e-9);
        }

        beginTest ("Chiuso prima, un loop a battute finisce la battuta");
        {
            Bench b;
            b.playing = true;
            b.looper.start (b.layer(), Begin::onBar, 4.0, 0, nullptr);
            b.run (Bench::bar + 5000, 0.5f);
            b.looper.close();
            expect (b.looper.getState() == State::recording);
            b.run (Bench::bar, 0.5f);
            expect (b.looper.getState() == State::playing);
            expectEquals ((int) b.looper.getLength(), 2 * Bench::bar);
            expectWithinAbsoluteError (b.looper.getLengthInBeats(), 8.0, 1.0e-9);
        }

        beginTest ("Appena suono");
        {
            Bench b;
            b.looper.start (b.layer(), Begin::onSound, 0.0, 0, nullptr);
            b.run (5000, 0.001f);
            expect (b.looper.getState() == State::waiting);
            b.run (256, [&b] (int64_t i) { return i >= 5100 ? 0.3f : 0.0f; });
            expect (b.looper.getState() == State::recording);
            expectEquals ((int) b.looper.getPosition(), 156);
        }

        beginTest ("La latenza si toglie: quello che si suona sul battere sta sul battere");
        {
            Bench b;
            const int latency = 700;
            const auto click = [] (int64_t at) { return [at] (int64_t i) { return i == at ? 1.0f : 0.0f; }; };
            b.playing = true;
            b.looper.start (b.layer(), Begin::onBar, 1.0, latency, nullptr);
            // Suonato a meta' battuta, arriva con 700 campioni di ritardo
            b.run (Bench::bar, click (48000 + latency));
            expectWithinAbsoluteError (b.run (Bench::bar)[48000], 1.0f, 1.0e-6f);

            // Uguale per uno strato aggiunto
            b.looper.overdub (b.layer(), latency);
            const auto begin = b.now;
            b.run (Bench::bar + 5000, click (begin + 24000 + latency));
            b.looper.endOverdub();
            b.run (Bench::bar - 5000);
            const auto loop = b.run (Bench::bar);
            expectWithinAbsoluteError (loop[24000], 1.0f, 1.0e-6f);
            expectWithinAbsoluteError (loop[48000], 1.0f, 1.0e-6f);
        }

        beginTest ("Gli strati si sommano, si silenziano e si tolgono senza scatti");
        {
            Bench b;
            auto& one = b.layer();
            auto& two = b.layer();
            b.looper.start (one, Begin::now, 0.0, 0, nullptr);
            b.run (30000, 0.25f);
            b.looper.close();
            b.run (1000);
            b.looper.overdub (two, 0);
            // Quello che si suona adesso si sente dal prossimo giro, non subito due volte
            expectWithinAbsoluteError (peakOf (b.run (20000, 0.5f)), 0.25f, 1.0e-5f);
            b.run (10000, 0.5f);
            b.looper.endOverdub();
            b.run (1000);
            expect (b.looper.getState() == State::playing);
            expect (b.ready == std::vector<int> { 1, 2 });
            expectWithinAbsoluteError (peakOf (b.run (30000)), 0.75f, 0.01f);

            one.muted = true;
            const auto fading = b.run (1000);
            expectLessThan (biggestStep (fading), 0.01f);
            expectWithinAbsoluteError (fading.back(), 0.5f, 0.01f);

            one.muted = false;
            b.looper.remove (two);
            expectLessThan (biggestStep (b.run (1000)), 0.01f);
            expect (b.released == std::vector<int> { 2 });
            expectWithinAbsoluteError (peakOf (b.run (30000)), 0.25f, 0.01f);

            b.looper.remove (one);
            expect (b.looper.getState() == State::empty);
            expectLessThan (biggestStep (b.run (1000)), 0.01f);
            expect (b.released == std::vector<int> ({ 2, 1 }));
            expectEquals (peakOf (b.run (1000)), 0.0f);
        }

        beginTest ("Chiuso il giro si puo' continuare subito ad aggiungere");
        {
            Bench b;
            auto& one = b.layer();
            auto& two = b.layer();
            b.looper.start (one, Begin::now, 0.0, 0, &two);
            b.run (30000, 0.25f);
            b.looper.close();
            expect (b.looper.getState() == State::overdubbing);
            b.run (30000, 0.5f);
            b.looper.endOverdub();
            b.run (1000);
            expect (b.ready == std::vector<int> ({ 1, 2 }));
            expect (b.released.empty());
        }

        beginTest ("Togliere lo strato che si sta registrando lo annulla");
        {
            Bench b;
            b.looper.start (b.layer(), Begin::now, 0.0, 0, nullptr);
            b.run (30000, 0.25f);
            b.looper.close();
            b.run (1000);
            auto& two = b.layer();
            b.looper.overdub (two, 0);
            b.run (5000, 0.5f);
            b.looper.remove (two);
            b.run (1000);
            expect (b.looper.getState() == State::playing);
            expect (b.released == std::vector<int> { 2 });
            expectWithinAbsoluteError (peakOf (b.run (30000)), 0.25f, 0.01f);
        }

        beginTest ("Fermo e di nuovo in moto: riparte dall'inizio");
        {
            Bench b;
            b.looper.start (b.layer(), Begin::now, 0.0, 0, nullptr);
            b.run (30000, [] (int64_t i) { return i < 15000 ? 0.5f : 0.25f; });
            b.looper.close();
            b.run (20000);
            b.looper.stop();
            expectLessThan (biggestStep (b.run (1000)), 0.01f);
            expectEquals (peakOf (b.run (1000)), 0.0f);
            b.looper.play();
            const auto loop = b.run (20000);
            expectWithinAbsoluteError (loop[5000], 0.5f, 1.0e-6f);
            expectWithinAbsoluteError (loop[18000], 0.25f, 1.0e-6f);
        }

        beginTest ("Il loop segue il brano: salta, si ferma e riparte con lui");
        {
            Bench b;
            const auto ramp = [] (int64_t i) { return (float) (i % Bench::bar) / (float) Bench::bar; };
            b.playing = true;
            b.looper.start (b.layer(), Begin::onBar, 1.0, 0, nullptr);
            b.run (Bench::bar, ramp);
            b.run (10000);

            b.beat = 6.0;       // meta' battuta
            const auto jumped = b.run (4800);
            expectLessThan (biggestStep (jumped), 0.02f);
            expectWithinAbsoluteError (jumped.back(), 0.55f, 0.001f);

            b.playing = false;
            b.run (1000);
            expect (b.looper.getState() == State::stopped);
            b.playing = true;
            b.beat = 9.0;
            const auto again = b.run (4800);
            expect (b.looper.getState() == State::playing);
            expectWithinAbsoluteError (again.back(), 0.30f, 0.001f);

            // Fermato a mano, resta fermo
            b.looper.stop();
            b.playing = false;
            b.run (1000);
            b.playing = true;
            b.run (1000);
            expect (b.looper.getState() == State::stopped);
        }

        beginTest ("Un loop letto dal progetto suona");
        {
            Bench b;
            auto& layer = b.layer (Bench::bar);

            for (auto& channel : layer.samples)
                std::fill (channel.begin(), channel.end(), 0.5f);

            b.looper.setLoop (Bench::bar, 4.0, 0.0);
            b.looper.add (layer);
            expect (b.looper.getState() == State::stopped);
            expectEquals (peakOf (b.run (1000)), 0.0f);
            b.looper.play();
            expectWithinAbsoluteError (b.run (1000).back(), 0.5f, 1.0e-6f);
            b.looper.setLevel (0.5f);
            expectWithinAbsoluteError (b.run (1000).back(), 0.25f, 1.0e-6f);
        }

        beginTest ("Uno strato troppo corto o di troppo torna indietro");
        {
            Bench b;
            b.looper.start (b.layer(), Begin::now, 0.0, 0, nullptr);
            b.run (30000, 0.1f);
            b.looper.close();
            b.run (1000);
            b.looper.overdub (b.layer (1000), 0);
            b.takeEvents();
            expect (b.released == std::vector<int> { 2 });
            expect (b.looper.getState() == State::playing);
        }
    }
};

static LooperTests looperTests;

} // namespace
