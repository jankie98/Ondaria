/*
    Sonora - test di overdrive, ampli, cabinet, chorus e delay.

    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include <tracktion_engine/tracktion_engine.h>

#include "devices/AmpDevices.h"
#include "devices/GuitarDevices.h"
#include "session/Presets.h"
#include "session/Session.h"
#include "session/Tasks.h"

namespace te = tracktion;

namespace
{

namespace devices = sonora::devices;
namespace dsp = sonora::dsp;
using Samples = std::vector<float>;

Samples sine (double hz, float amplitude, double seconds, double rate = 48000.0)
{
    Samples s ((size_t) (seconds * rate));

    for (size_t i = 0; i < s.size(); ++i)
        s[i] = amplitude * (float) std::sin (juce::MathConstants<double>::twoPi * hz * (double) i / rate);

    return s;
}

/** Ampiezza di una frequenza nella seconda meta' del segnale (finestra di Hann). */
double toneAt (const Samples& s, double hz, double rate = 48000.0)
{
    const size_t from = s.size() / 2, num = s.size() - from;
    std::complex<double> sum;

    for (size_t i = 0; i < num; ++i)
        sum += (double) s[from + i] * (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * (double) i / (double) num))
                * std::polar (1.0, -juce::MathConstants<double>::twoPi * hz * (double) i / rate);

    return 4.0 * std::abs (sum) / (double) num;
}

double rms (const Samples& s, size_t from = 0)
{
    double sum = 0.0;

    for (size_t i = from; i < s.size(); ++i)
        sum += (double) s[i] * s[i];

    return std::sqrt (sum / (double) (s.size() - from));
}

bool finite (const Samples& s, float limit)
{
    return std::all_of (s.begin(), s.end(), [limit] (float v) { return std::isfinite (v) && std::abs (v) < limit; });
}

struct AmpTests final : public juce::UnitTest
{
    AmpTests() : UnitTest ("Ampli", "Sonora") {}

    void runTest() override
    {
        filters();
        overdrive();
        amp();
        cabinet();
        chorusAndEcho();
        inTheEngine();
    }

    void filters()
    {
        beginTest ("Filtri: la curva calcolata e' quella che si sente");
        {
            constexpr double rate = 48000.0;
            std::array<dsp::Biquad, 5> f;
            f[0].lowPass (rate, 1000.0, 0.707);
            f[1].highPass (rate, 1000.0, 0.707);
            f[2].peak (rate, 1000.0, 1.0, 6.0);
            f[3].lowShelf (rate, 500.0, -9.0);
            f[4].highShelf (rate, 2000.0, 9.0);

            for (auto& filter : f)
                for (double hz : { 100.0, 1000.0, 8000.0 })
                {
                    auto s = sine (hz, 0.5f, 0.5);
                    filter.reset();

                    for (auto& v : s)
                        v = filter.process (v);

                    expectWithinAbsoluteError (toneAt (s, hz) / 0.5, filter.magnitude (rate, hz), 0.003);
                }

            expectWithinAbsoluteError (f[0].magnitude (rate, 1000.0), 0.707, 0.001);
            expectWithinAbsoluteError (f[2].magnitude (rate, 1000.0), 1.995, 0.01);
            expectWithinAbsoluteError (f[3].magnitude (rate, 20.0), 0.355, 0.01);
            expectWithinAbsoluteError (f[3].magnitude (rate, 15000.0), 1.0, 0.01);
            expectWithinAbsoluteError (f[4].magnitude (rate, 20000.0), 2.818, 0.03);
        }
    }

    /** Fa passare un segnale mono da un effetto sovracampionato. */
    template <typename Effect>
    static Samples run (Effect& effect, Samples s, int block = 256, double rate = 48000.0)
    {
        devices::Oversampler oversampler;
        oversampler.prepare (rate, block);
        effect.prepare (oversampler.getSampleRate());

        for (size_t i = 0; i < s.size(); i += (size_t) block)
            oversampler.process (effect, s.data() + i, nullptr, (int) juce::jmin ((size_t) block, s.size() - i));

        return s;
    }

    static double harmonics (const Samples& s, double hz)
    {
        double sum = 0.0;

        for (int h = 2; h <= 9; ++h)
            sum += juce::square (toneAt (s, hz * h));

        return std::sqrt (sum) / toneAt (s, hz);
    }

    void overdrive()
    {
        beginTest ("Overdrive: il drive aggiunge armoniche, non volume");
        {
            double lastDirt = -1.0;

            for (float drive : { 0.0f, 4.0f, 10.0f })
            {
                dsp::Overdrive od;
                od.set ({ .drive = drive, .tone = 10.0f });
                auto out = run (od, sine (500.0, 0.15f, 0.5));
                expect (finite (out, 1.5f));
                const double dirt = harmonics (out, 500.0);
                expectGreaterThan (dirt, lastDirt);
                lastDirt = dirt;
                const double change = juce::Decibels::gainToDecibels (rms (out, out.size() / 2) / (0.15 / std::sqrt (2.0)));
                expect (std::abs (change) < 5.0, "Volume: " + juce::String (change, 1) + " dB con drive " + juce::String (drive));
            }

            expectGreaterThan (lastDirt, 0.15);
        }

        beginTest ("Overdrive: il tono scurisce, i bassi restano puliti");
        {
            auto highs = [] (float tone)
            {
                dsp::Overdrive od;
                od.set ({ .drive = 5.0f, .tone = tone });
                return toneAt (run (od, sine (5000.0, 0.05f, 0.3)), 5000.0);
            };

            expectGreaterThan (highs (10.0f), highs (0.0f) * 4.0);

            dsp::Overdrive low, high;
            low.set ({ .drive = 6.0f });
            high.set ({ .drive = 6.0f });
            expectLessThan (harmonics (run (low, sine (82.0, 0.15f, 0.5)), 82.0), harmonics (run (high, sine (700.0, 0.15f, 0.5)), 700.0));
        }
    }

    void amp()
    {
        using Voice = dsp::GuitarAmp::Voice;

        beginTest ("Ampli: le tre voci sono sempre piu' sature, a volume simile");
        {
            double lastDirt = -1.0, lowest = 1.0e9, highest = 0.0;

            for (auto voice : { Voice::clean, Voice::crunch, Voice::high })
            {
                dsp::GuitarAmp a;
                a.set ({ .voice = voice });
                auto out = run (a, sine (220.0, 0.15f, 0.6));
                expect (finite (out, 2.0f));
                const double dirt = harmonics (out, 220.0), level = rms (out, out.size() / 2);
                logMessage ("  distorsione " + juce::String (dirt * 100.0, 1) + "%, livello " + juce::String (juce::Decibels::gainToDecibels (level), 1) + " dB");
                expectGreaterThan (dirt, lastDirt);
                lastDirt = dirt;
                lowest = juce::jmin (lowest, level);
                highest = juce::jmax (highest, level);
            }

            expectLessThan (juce::Decibels::gainToDecibels (highest / lowest), 6.0);
        }

        beginTest ("Ampli: il pulito con poco gain e' davvero pulito");
        {
            dsp::GuitarAmp a;
            a.set ({ .voice = Voice::clean, .gain = 1.0f });
            const double dirt = harmonics (run (a, sine (220.0, 0.1f, 0.6)), 220.0);
            expect (dirt < 0.03, juce::String (dirt * 100.0, 2) + "%");
        }

        beginTest ("Ampli: silenzio in ingresso, silenzio in uscita, a ogni impostazione estrema");
        {
            for (auto voice : { Voice::clean, Voice::crunch, Voice::high })
                for (float v : { 0.0f, 10.0f })
                {
                    dsp::GuitarAmp a;
                    a.set ({ voice, v, v, v, v, v, v });
                    auto silent = run (a, Samples (24000, 0.0f));
                    expectLessThan (rms (silent, 12000), 1.0e-6);
                    a.set ({ voice, v, v, v, v, v, 10.0f });
                    expect (finite (run (a, sine (110.0, 1.0f, 0.3)), 12.0f));
                }

            dsp::GuitarAmp a;
            a.set ({ .master = 0.0f });
            expectLessThan (rms (run (a, sine (220.0, 0.2f, 0.2))), 1.0e-6);
        }

        beginTest ("Ampli: ogni tono agisce sulla sua zona");
        {
            using S = dsp::GuitarAmp::Settings;
            const auto change = [] (float S::* knob, double hz)
            {
                S low, high;
                low.*knob = 0.0f;
                high.*knob = 10.0f;
                return dsp::GuitarAmp::toneDb (high, hz) - dsp::GuitarAmp::toneDb (low, hz);
            };

            expectGreaterThan (change (&S::bass, 70.0), 18.0);
            expectLessThan (change (&S::bass, 2000.0), 1.0);
            expectGreaterThan (change (&S::mid, 600.0), 18.0);
            expectGreaterThan (change (&S::treble, 6000.0), 16.0);
            expectLessThan (change (&S::treble, 200.0), 1.0);
            expectGreaterThan (change (&S::presence, 4200.0), 15.0);
        }

        beginTest ("Ampli: poche frequenze ripiegate col gain al massimo");
        {
            dsp::GuitarAmp a;
            a.set ({ .voice = Voice::high, .gain = 10.0f });
            const auto out = run (a, sine (4990.0, 0.3f, 1.0));
            // 5a armonica: 24950 Hz, che senza sovracampionare tornerebbe a 23050; la 9a (44910) a 3090
            const double alias = juce::Decibels::gainToDecibels (toneAt (out, 3090.0) / toneAt (out, 4990.0));
            expect (alias < -45.0, juce::String (alias, 1) + " dB");
        }

        beginTest ("Ampli: cambiare voce e manopole mentre suona non fa click");
        {
            dsp::GuitarAmp a;
            a.set ({ .voice = Voice::clean });
            devices::Oversampler os;
            os.prepare (48000.0, 64);
            a.prepare (os.getSampleRate());
            auto s = sine (110.0, 0.05f, 1.0);

            for (size_t i = 0; i < s.size(); i += 64)
            {
                if (i == 64 * 200)
                    a.set ({ .voice = Voice::clean, .bass = 9.0f, .treble = 1.0f });

                if (i == 64 * 400)
                    a.set ({ .voice = Voice::crunch, .gain = 0.0f });

                os.process (a, s.data() + i, nullptr, (int) juce::jmin ((size_t) 64, s.size() - i));
            }

            float step = 0.0f;

            for (size_t i = 6000; i < s.size(); ++i)
                step = juce::jmax (step, std::abs (s[i] - s[i - 1]));

            expect (step < 0.03f, juce::String (step, 4));
        }

        beginTest ("Ampli: quanto pesa sul processore");
        {
            dsp::GuitarAmp a;
            a.set ({ .voice = Voice::high });
            const auto s = sine (110.0, 0.2f, 5.0);
            const auto start = juce::Time::getMillisecondCounterHiRes();
            run (a, s, 128);
            const double used = (juce::Time::getMillisecondCounterHiRes() - start) / 5000.0;
            logMessage ("  " + juce::String (used * 100.0, 2) + "% di un core, mono a 48 kHz");
            expectLessThan (used, 1.0);
        }

        beginTest ("Il risultato non dipende dalla dimensione del buffer");
        {
            dsp::GuitarAmp a, b;
            const auto s = sine (196.0, 0.2f, 0.2);
            expect (run (a, s, 64) == run (b, s, 480));
        }
    }

    void cabinet()
    {
        beginTest ("Cabinet: le casse calcolate suonano come casse");
        {
            for (int type = 0; type < 4; ++type)
                for (double rate : { 44100.0, 96000.0 })
                {
                    const auto ir = dsp::CabinetModel::make ((dsp::CabinetModel::Type) type, rate);
                    const auto db = [&] (double hz) { return juce::Decibels::gainToDecibels (dsp::CabinetModel::magnitude (ir, rate, hz)); };
                    expect (finite (ir, 10.0f));
                    expect (std::abs (db (1000.0)) < 9.0, juce::String (db (1000.0)));
                    expectLessThan (db (10000.0), db (1000.0) - 15.0);
                    expectLessThan (db (20.0), db (150.0) - 15.0);

                    // Nessun ritardo: il colpo e' nei primi campioni
                    const auto peak = std::max_element (ir.begin(), ir.end(), [] (float a, float b) { return std::abs (a) < std::abs (b); }) - ir.begin();
                    expect (peak / rate < 0.0006, juce::String (peak));
                }
        }
    }

    void chorusAndEcho()
    {
        beginTest ("Chorus: da mono a stereo, senza cambiare volume");
        {
            dsp::Chorus c;
            c.set ({});
            c.prepare (48000.0);
            auto l = sine (330.0, 0.2f, 3.0), r = l;
            const double before = rms (l);
            c.process (l.data(), r.data(), (int) l.size());
            Samples difference (l.size());

            for (size_t i = 0; i < l.size(); ++i)
                difference[i] = l[i] - r[i];

            expectGreaterThan (rms (difference, 4800), 0.01);
            expect (std::abs (juce::Decibels::gainToDecibels (rms (l, 4800) / before)) < 3.0);
        }

        beginTest ("Delay: tempo, ripetizioni e rimbalzo");
        {
            for (bool bounce : { false, true })
            {
                dsp::Echo e;
                e.set ({ .timeMs = 100.0f, .feedback = 0.5f, .toneHz = 12000.0f, .mix = 1.0f, .pingPong = bounce });
                e.prepare (48000.0);
                Samples l (24000, 0.0f), r (24000, 0.0f);

                // Un colpetto basso, che il filtro del tono non tocca
                for (int i = 0; i < 480; ++i)
                    l[(size_t) i] = r[(size_t) i] = 0.5f - 0.5f * std::cos ((float) i * juce::MathConstants<float>::twoPi / 480.0f);

                e.process (l.data(), r.data(), (int) l.size());

                const auto peak = [] (const Samples& s, int repeat)
                {
                    return *std::max_element (s.begin() + repeat * 4800, s.begin() + repeat * 4800 + 1000);
                };

                expectWithinAbsoluteError (peak (l, 1), 1.0f, 0.02f);
                expectWithinAbsoluteError (peak (r, 1), bounce ? 0.0f : 1.0f, 0.02f);
                expectWithinAbsoluteError (peak (l, 2), bounce ? 0.0f : 0.5f, 0.02f);
                expectWithinAbsoluteError (peak (r, 2), bounce ? 1.0f : 0.5f, 0.02f);
                expectWithinAbsoluteError (peak (l, 3), bounce ? 0.5f : 0.25f, 0.02f);
            }
        }

        beginTest ("Delay: cambiare tempo mentre suona non fa click e resta stabile");
        {
            dsp::Echo e;
            e.set ({ .feedback = 0.9f, .mix = 1.0f });
            e.prepare (48000.0);
            auto s = sine (200.0, 0.05f, 4.0);

            for (int i = 0; i < (int) s.size(); i += 480)
            {
                e.set ({ .timeMs = 100.0f + (float) (i % 7) * 211.0f, .feedback = 0.9f, .mix = 1.0f });
                e.process (s.data() + i, nullptr, 480);
            }

            float step = 0.0f;

            for (size_t i = 1; i < s.size(); ++i)
                step = juce::jmax (step, std::abs (s[i] - s[i - 1]));

            expect (finite (s, 2.0f) && step < 0.05f, juce::String (step));
        }
    }

    static void writeWave (const juce::File& file, const juce::AudioBuffer<float>& audio, double rate)
    {
        file.deleteFile();
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate)
                                                                          .withNumChannels (audio.getNumChannels()).withBitsPerSample (24));
        writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
    }

    void inTheEngine()
    {
        te::Engine engine ("SonoraAmpTests", std::make_unique<sonora::tasks::HeadlessUIBehaviour>(), nullptr);
        devices::registerAll (engine);

        juce::TemporaryFile folder;
        const auto dir = folder.getFile();
        dir.createDirectory();
        auto edit = te::createEmptyEdit (engine, dir.getChildFile ("Ampli.tracktionedit"));
        edit->ensureNumberOfAudioTracks (1);
        sonora::session::setUpFilePaths (*edit);
        auto& track = *te::getAudioTracks (*edit)[0];
        auto& undo = edit->getUndoManager();

        juce::AudioBuffer<float> guitar (2, 96000);

        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < guitar.getNumSamples(); ++i)
                guitar.setSample (c, i, 0.15f * std::sin (juce::MathConstants<float>::twoPi * 196.0f * (float) i / 48000.0f));

        const auto wave = dir.getChildFile ("chitarra.wav");
        writeWave (wave, guitar, 48000.0);
        track.insertWaveClip ("chitarra", wave, { { te::TimePosition(), te::TimePosition::fromSeconds (2.0) } }, false);

        std::vector<te::Plugin::Ptr> chain;

        for (auto type : { devices::OverdriveDevice::xmlTypeName, devices::AmpDevice::xmlTypeName, devices::CabinetDevice::xmlTypeName,
                           devices::ChorusDevice::xmlTypeName, devices::EchoDevice::xmlTypeName })
        {
            auto p = edit->getPluginCache().createNewPlugin (type, {});
            expect (p != nullptr, type);
            track.pluginList.insertPlugin (p, (int) chain.size(), nullptr);
            chain.push_back (p);
        }

        auto& cab = *dynamic_cast<devices::CabinetDevice*> (chain[2].get());

        auto render = [&]
        {
            const auto out = dir.getChildFile ("fuori.wav");
            out.deleteFile();
            te::Renderer::renderToFile (*edit, out, false);
            std::unique_ptr<juce::AudioFormatReader> reader (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (out));
            juce::AudioBuffer<float> audio (2, reader != nullptr ? (int) reader->lengthInSamples : 1);
            audio.clear();

            if (reader != nullptr)
                reader->read (&audio, 0, audio.getNumSamples(), 0, true, true);

            Samples s (audio.getReadPointer (0), audio.getReadPointer (0) + juce::jmin (audio.getNumSamples(), 88200));
            return s;
        };

        beginTest ("La catena completa suona nel motore, con la cassa dal primo istante");
        {
            const auto out = render();
            expect (finite (out, 1.5f));
            expectGreaterThan (rms (out), 0.02);

            float early = 0.0f;

            for (size_t i = 0; i < 2000; ++i)
                early = juce::jmax (early, std::abs (out[i]));

            expectGreaterThan (early, 0.02f);
        }

        beginTest ("Latenza dichiarata: solo overdrive e ampli, pochi campioni");
        {
            devices::Oversampler os;
            os.prepare (48000.0, 256);
            const double samples = os.getLatencySeconds() * 48000.0;
            logMessage ("  " + juce::String (samples, 1) + " campioni");
            expect (samples > 0.0 && samples < 16.0);
            expectEquals (cab.getLatencySeconds(), 0.0);
        }

        // Una "cassa" riconoscibile: mezzo volume ai bassi e mezzo secondo di silenzio davanti
        const auto irFile = dir.getChildFile ("Mia cassa.wav");
        {
            juce::AudioBuffer<float> ir (1, 30000);
            ir.clear();
            dsp::Biquad f;
            f.lowPass (44100.0, 700.0, 0.707);

            for (int i = 24000; i < 30000; ++i)
                ir.setSample (0, i, f.process (i == 24000 ? 1.0f : 0.0f));

            writeWave (irFile, ir, 44100.0);
        }

        const auto db = [&cab] (double hz) { return juce::Decibels::gainToDecibels (cab.getMagnitude (hz)); };
        const auto settle = [&cab] { te::Plugin& p = cab; p.initialise ({ {}, 48000.0, 256 }); };
        const auto dark = [&] { settle(); return db (3000.0) - db (300.0); };

        beginTest ("Cabinet: importare un'IR, annullare e rifare");
        {
            const double before = dark();
            undo.beginNewTransaction();
            const auto r = cab.importImpulse (irFile);
            expect (r.wasOk(), r.getErrorMessage());
            expect (cab.usesImported());
            expectEquals (cab.getImportedName(), juce::String ("Mia cassa"));
            expectLessThan (dark(), -20.0);

            undo.undo();
            expect (! cab.usesImported() && cab.getImportedName().isEmpty());
            expectWithinAbsoluteError (dark(), before, 0.01);
            undo.redo();
            expect (cab.usesImported());
            expectLessThan (dark(), -20.0);
            expectGreaterThan (rms (render()), 0.005);
        }

        beginTest ("Cabinet: file sbagliati non cambiano niente");
        {
            const auto text = dir.getChildFile ("testo.wav");
            text.replaceWithText ("non e' audio");
            expect (cab.importImpulse (text).failed());
            expect (cab.importImpulse (dir.getChildFile ("manca.wav")).failed());

            const auto silent = dir.getChildFile ("muto.wav");
            juce::AudioBuffer<float> nothing (1, 1000);
            nothing.clear();
            writeWave (silent, nothing, 48000.0);
            expect (cab.importImpulse (silent).failed());
            expectEquals (cab.getImportedName(), juce::String ("Mia cassa"));
        }

        beginTest ("Cabinet: l'IR resta nel progetto e nei preset anche senza il file");
        {
            irFile.deleteFile();
            edit->flushState();
            const auto xml = edit->state.toXmlString();
            auto reopened = te::Edit::createEdit ({ engine, juce::ValueTree::fromXml (xml), edit->getProjectItemRef() });
            auto again = te::getAudioTracks (*reopened)[0]->pluginList.getPlugins()[2];
            auto other = dynamic_cast<devices::CabinetDevice*> (again.get());
            expect (other != nullptr && other->usesImported() && other->getImportedName() == "Mia cassa");

            if (other != nullptr)
            {
                other->baseClassInitialise ({ {}, 48000.0, 256 });
                expectWithinAbsoluteError (other->getMagnitude (3000.0) / other->getMagnitude (300.0), juce::Decibels::decibelsToGain (dark()), 0.001);
                other->baseClassDeinitialise();
            }

            again = nullptr;
            namespace presets = sonora::presets;
            expect (presets::save (cab, "Con IR").wasOk());
            presets::reset (cab);
            expect (! cab.usesImported() && cab.getImportedName().isEmpty());
            const auto r = presets::load (cab, presets::getFileFor (cab, "Con IR"));
            expect (r.wasOk(), r.getErrorMessage());
            expect (cab.usesImported() && cab.getImportedName() == "Mia cassa");
            expectLessThan (dark(), -20.0);
            presets::getFolder (cab).deleteRecursively();
        }

        undo.clearUndoHistory();
        chain.clear();
    }
};

AmpTests ampTests;
} // namespace
