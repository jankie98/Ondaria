/*
    Sonora - test dei device di Ondaria: gain, accordatore, noise gate.

    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include <tracktion_engine/tracktion_engine.h>

#include "devices/GuitarDevices.h"
#include "session/Automation.h"
#include "session/ParameterEdit.h"
#include "session/Racks.h"
#include "session/Session.h"
#include "session/Tasks.h"

namespace te = tracktion;
using namespace tracktion::literals;

namespace
{

namespace devices = sonora::devices;
namespace dsp = sonora::dsp;

using Samples = std::vector<float>;

Samples sine (double frequency, double amplitude, double seconds, double sampleRate)
{
    Samples s ((size_t) (seconds * sampleRate));

    for (size_t i = 0; i < s.size(); ++i)
        s[i] = (float) (amplitude * std::sin (juce::MathConstants<double>::twoPi * frequency * (double) i / sampleRate));

    return s;
}

/** Suono simile a una corda: fondamentale debole, armoniche forti e un po' di fruscio. */
Samples stringSound (double frequency, double sampleRate, double seconds = 0.4)
{
    Samples s ((size_t) (seconds * sampleRate));
    juce::Random random (7);

    for (size_t i = 0; i < s.size(); ++i)
    {
        const double p = juce::MathConstants<double>::twoPi * frequency * (double) i / sampleRate;
        const double v = 0.4 * std::sin (p) + std::sin (2.0 * p + 1.0) + 0.6 * std::sin (3.0 * p) + 0.3 * std::sin (4.0 * p + 2.0);
        s[i] = (float) (0.1 * v) + (random.nextFloat() - 0.5f) * 0.001f;
    }

    return s;
}

float peak (const Samples& s, size_t from, size_t to)
{
    float p = 0.0f;

    for (size_t i = from; i < juce::jmin (to, s.size()); ++i)
        p = juce::jmax (p, std::abs (s[i]));

    return p;
}

float largestStep (const Samples& s)
{
    float step = 0.0f;

    for (size_t i = 1; i < s.size(); ++i)
        step = juce::jmax (step, std::abs (s[i] - s[i - 1]));

    return step;
}

struct DeviceTests final : public juce::UnitTest
{
    DeviceTests() : UnitTest ("Device", "Sonora") {}

    void runTest() override
    {
        gainStage();
        noiseGate();
        pitchTracker();
        inTheEngine();
    }

    void gainStage()
    {
        using Channels = dsp::GainStage::Channels;

        beginTest ("Gain: guadagno, fase e canali");
        {
            auto run = [] (dsp::GainStage::Settings s)
            {
                dsp::GainStage stage;
                stage.prepare (48000.0);
                stage.set (s);
                float l[] = { 0.1f, 0.2f }, r[] = { 0.4f, -0.2f };
                stage.process (l, r, 2);
                return std::array { l[0], r[0], l[1], r[1] };
            };

            auto check = [&] (std::array<float, 4> got, std::array<float, 4> want)
            {
                for (size_t i = 0; i < 4; ++i)
                    expectWithinAbsoluteError (got[i], want[i], 1.0e-4f);
            };

            check (run ({}), { 0.1f, 0.4f, 0.2f, -0.2f });
            check (run ({ .gainDb = 6.0206f }), { 0.2f, 0.8f, 0.4f, -0.4f });
            check (run ({ .invert = true }), { -0.1f, -0.4f, -0.2f, 0.2f });
            check (run ({ .channels = Channels::mono }), { 0.25f, 0.25f, 0.0f, 0.0f });
            check (run ({ .channels = Channels::left }), { 0.1f, 0.1f, 0.2f, 0.2f });
            check (run ({ .channels = Channels::right }), { 0.4f, 0.4f, -0.2f, -0.2f });
            check (run ({ .mute = true }), { 0.0f, 0.0f, 0.0f, 0.0f });
        }

        beginTest ("Gain: nessun click quando si cambia mentre suona");
        {
            dsp::GainStage stage;
            stage.prepare (48000.0);
            stage.set ({});
            Samples s (9600, 0.5f);
            stage.process (s.data(), nullptr, 1000);
            stage.set ({ .invert = true });
            stage.process (s.data() + 1000, nullptr, 3000);
            stage.set ({ .mute = true });
            stage.process (s.data() + 4000, nullptr, 5600);

            expectLessThan (largestStep (s), 0.002f);
            expectWithinAbsoluteError (s[3999], -0.5f, 1.0e-6f);
            expectEquals (s.back(), 0.0f);
        }
    }

    void noiseGate()
    {
        constexpr double rate = 48000.0;

        beginTest ("Noise gate: chiuso sotto la soglia, trasparente sopra");
        {
            dsp::NoiseGate gate;
            gate.set ({ .thresholdDb = -40.0f, .reductionDb = -60.0f });
            gate.prepare (rate);

            auto quiet = sine (200.0, 0.005, 0.5, rate);   // -46 dB
            gate.process (quiet.data(), nullptr, (int) quiet.size());
            expect (! gate.isOpen());
            expectLessThan (peak (quiet, 0, quiet.size()), 0.00001f);

            auto loud = sine (200.0, 0.1, 0.5, rate);
            const auto original = loud;
            gate.process (loud.data(), nullptr, (int) loud.size());
            expect (gate.isOpen());

            // Dopo l'attacco di 1 ms il suono passa identico
            bool same = true;

            for (size_t i = 480; i < loud.size(); ++i)
                same = same && juce::exactlyEqual (loud[i], original[i]);

            expect (same);
        }

        beginTest ("Noise gate: l'isteresi lo tiene aperto poco sotto la soglia");
        {
            for (float hysteresis : { 0.0f, 6.0f })
            {
                dsp::NoiseGate gate;
                gate.set ({ .thresholdDb = -40.0f, .hysteresisDb = hysteresis });
                gate.prepare (rate);
                auto loud = sine (200.0, 0.1, 0.2, rate), lower = sine (200.0, 0.0075, 0.6, rate);   // -42,5 dB
                gate.process (loud.data(), nullptr, (int) loud.size());
                gate.process (lower.data(), nullptr, (int) lower.size());
                expect (gate.isOpen() == (hysteresis > 3.0f));
            }
        }

        beginTest ("Noise gate: tenuta e rilascio durano quanto indicato");
        {
            dsp::NoiseGate gate;
            gate.set ({ .thresholdDb = -20.0f, .reductionDb = -60.0f, .hysteresisDb = 0.0f, .holdMs = 100.0f, .releaseMs = 200.0f });
            gate.prepare (rate);
            Samples on (4800, 0.1001f), off (48000, 0.0f);
            gate.process (on.data(), nullptr, (int) on.size());

            int closedAt = -1, silentAt = -1;

            for (int i = 0; i < (int) off.size(); ++i)
            {
                gate.process (&off[(size_t) i], nullptr, 1);

                if (closedAt < 0 && ! gate.isOpen())
                    closedAt = i;

                if (silentAt < 0 && gate.getGain() <= 0.001001f)
                    silentAt = i;
            }

            expectWithinAbsoluteError (closedAt / 48.0, 100.0, 1.0);
            expectWithinAbsoluteError ((silentAt - closedAt) / 48.0, 200.0, 2.0);
        }

        beginTest ("Noise gate: non sfarfalla su un Mi grave di basso che si spegne");
        {
            dsp::NoiseGate gate;
            gate.set ({ .thresholdDb = -40.0f });
            gate.prepare (rate);
            auto note = sine (41.2, 0.3, 3.0, rate);
            int changes = 0;
            bool was = false;

            for (size_t i = 0; i < note.size(); ++i)
            {
                note[i] *= (float) std::exp (-2.0 * (double) i / rate);
                gate.process (&note[i], nullptr, 1);
                changes += gate.isOpen() != was;
                was = gate.isOpen();
            }

            expectEquals (changes, 2);   // si apre una volta, si chiude una volta
        }

        beginTest ("Noise gate: i due canali si muovono insieme");
        {
            dsp::NoiseGate gate;
            gate.set ({ .thresholdDb = -40.0f });
            gate.prepare (rate);
            auto left = sine (200.0, 0.1, 0.2, rate), right = sine (300.0, 0.001, 0.2, rate);
            const auto original = right;
            gate.process (left.data(), right.data(), (int) left.size());
            expectEquals (right[9000], original[9000]);
        }
    }

    void pitchTracker()
    {
        beginTest ("Accordatore: corde di basso e chitarra entro 1 cent");
        {
            for (double rate : { 44100.0, 48000.0, 96000.0 })
                for (double f : { 30.87, 41.20, 55.0, 73.42, 82.41, 98.0, 110.0, 146.83, 196.0, 246.94, 329.63, 659.26 })
                    for (double detune : { -30.0, 0.0, 12.0 })
                    {
                        const double real = f * std::pow (2.0, detune / 1200.0);
                        dsp::PitchTracker tracker;
                        tracker.prepare (rate);
                        auto s = stringSound (real, rate);
                        tracker.push (s.data(), nullptr, (int) s.size());
                        auto result = tracker.analyse();
                        const auto label = juce::String (real) + " Hz a " + juce::String (rate);
                        expect (result.has_value(), label);

                        if (result)
                            expectWithinAbsoluteError (1200.0 * std::log2 (result->frequency / real), 0.0, 1.0, label);
                    }
        }

        beginTest ("Accordatore: silenzio e rumore non sono note");
        {
            dsp::PitchTracker tracker;
            tracker.prepare (48000.0);
            expect (! tracker.analyse().has_value());

            juce::Random random (3);
            Samples noise (24000);

            for (auto& v : noise)
                v = random.nextFloat() * 0.4f - 0.2f;

            tracker.push (noise.data(), nullptr, (int) noise.size());
            expect (! tracker.analyse().has_value());
        }

        beginTest ("Accordatore: nome della nota e cent");
        {
            auto a = dsp::Note::fromFrequency (110.0);
            expectEquals (a.midi, 45);
            expectWithinAbsoluteError (a.cents, 0.0f, 0.01f);

            auto flat = dsp::Note::fromFrequency (82.41 * std::pow (2.0, -20.0 / 1200.0));
            expectEquals (flat.midi, 40);
            expectWithinAbsoluteError (flat.cents, -20.0f, 0.1f);

            // Con il La a 432 Hz la stessa nota e' piu' alta
            expectWithinAbsoluteError (dsp::Note::fromFrequency (110.0, 432.0).cents, 31.77f, 0.1f);
        }
    }

    void inTheEngine()
    {
        te::Engine engine ("SonoraDeviceTests", std::make_unique<sonora::tasks::HeadlessUIBehaviour>(), nullptr);
        devices::registerAll (engine);

        juce::TemporaryFile folder;
        auto dir = folder.getFile();
        dir.createDirectory();

        auto edit = te::createEmptyEdit (engine, dir.getChildFile ("Device.tracktionedit"));
        edit->ensureNumberOfAudioTracks (1);
        sonora::session::ensureGrid (*edit);
        sonora::session::setUpFilePaths (*edit);
        auto& track = *te::getAudioTracks (*edit)[0];

        auto create = [&] (const char* type) { return edit->getPluginCache().createNewPlugin (type, {}); };

        beginTest ("I device si creano, si inseriscono e hanno i loro parametri");

        auto gainPlugin = create (devices::GainDevice::xmlTypeName);
        auto tunerPlugin = create (devices::TunerDevice::xmlTypeName);
        auto gatePlugin = create (devices::NoiseGateDevice::xmlTypeName);
        auto gain = dynamic_cast<devices::GainDevice*> (gainPlugin.get());
        auto tuner = dynamic_cast<devices::TunerDevice*> (tunerPlugin.get());
        auto gate = dynamic_cast<devices::NoiseGateDevice*> (gatePlugin.get());
        expect (gain != nullptr && tuner != nullptr && gate != nullptr);

        if (gain == nullptr || tuner == nullptr || gate == nullptr)
            return;

        track.pluginList.insertPlugin (gainPlugin, 0, nullptr);
        track.pluginList.insertPlugin (tunerPlugin, 1, nullptr);
        track.pluginList.insertPlugin (gatePlugin, 2, nullptr);

        expectEquals (gain->getAutomatableParameters().size(), 4);
        expectEquals (tuner->getAutomatableParameters().size(), 2);
        expectEquals (gate->getAutomatableParameters().size(), 6);

        for (auto* d : std::initializer_list<devices::Device*> { gain, tuner, gate })
            expectEquals (d->getLatencySeconds(), 0.0);

        beginTest ("Parametri: testi, valori scritti, valore iniziale");
        {
            auto& p = *gain->findParameter ("gain");
            expectEquals (p.valueToString (3.0f), juce::String ("+3.0 dB"));
            expectEquals (p.valueToString (-0.01f), juce::String ("0.0 dB"));
            expectEquals (p.stringToValue ("-4,5 dB"), -4.5f);
            expectEquals (p.stringToValue ("100"), 36.0f);
            expectEquals (p.getDefaultValue().value_or (-1.0f), 0.0f);

            auto& channels = *gain->findParameter ("channels");
            expect (channels.isDiscrete());
            channels.setNormalisedParameter (0.7f, juce::sendNotification);
            expectEquals (channels.getChoice(), 2);
            expectEquals (channels.getCurrentValueAsString(), juce::String ("Sinistro"));
            channels.setParameter (0.0f, juce::sendNotification);

            // Ogni parametro sa rileggere il proprio testo
            for (auto* d : std::initializer_list<devices::Device*> { gain, tuner, gate })
                for (auto param : d->getAutomatableParameters())
                    expectWithinAbsoluteError (param->stringToValue (param->valueToString (param->getCurrentValue())),
                                               param->getCurrentValue(), 0.051f, param->getParameterName());
        }

        beginTest ("Annulla e ripeti riportano il parametro ai valori del gesto");
        {
            auto& p = *gain->findParameter ("gain");
            auto& um = edit->getUndoManager();

            auto move = [&] (std::initializer_list<float> values)
            {
                const float before = p.getCurrentExplicitValue();

                for (float v : values)
                    p.setParameter (v, juce::sendNotification);

                sonora::parameters::recordChange (p, before);
            };

            um.beginNewTransaction();
            move ({ 1.0f, 3.0f, 6.0f });
            move ({ 7.0f });                // stesso passo: due scatti di rotella
            um.beginNewTransaction();
            move ({ -5.0f });

            edit->undo();
            expectEquals (p.getCurrentValue(), 7.0f);
            edit->undo();
            expectEquals (p.getCurrentValue(), 0.0f);
            edit->redo();
            expectEquals (p.getCurrentValue(), 7.0f);
            expectEquals ((float) gain->state["gain"], 7.0f);
            edit->undo();
            expectEquals (p.getCurrentValue(), 0.0f);
        }

        beginTest ("Il suono passa dalla catena: guadagno, bypass, gate e accordatore");
        {
            auto file = dir.getChildFile ("la.wav");
            writeStereo (file, sine (110.0, 0.1, 3.0, 44100.0));
            track.insertWaveClip ("la", file, { { 0_tp, 3_tp } }, false);

            auto& p = *gain->findParameter ("gain");
            const auto base = renderPeak (engine, *edit, dir);
            expectGreaterThan (base, 0.02f);
            expect (gate->open.load());

            auto heard = tuner->tracker.analyse();
            expect (heard.has_value());

            if (heard)
                expectWithinAbsoluteError (heard->frequency, 110.0, 0.05);

            p.setParameter (6.0206f, juce::sendNotification);
            expectWithinAbsoluteError (renderPeak (engine, *edit, dir) / base, 2.0f, 0.01f);

            gain->setEnabled (false);
            expectWithinAbsoluteError (renderPeak (engine, *edit, dir) / base, 1.0f, 0.01f);
            gain->setEnabled (true);
            p.setParameter (0.0f, juce::sendNotification);

            gate->threshold.setParameter (-10.0f, juce::sendNotification);
            expectLessThan (renderPeak (engine, *edit, dir), base * 0.001f);
            gate->threshold.setParameter (-50.0f, juce::sendNotification);

            tuner->findParameter ("mute")->setParameter (1.0f, juce::sendNotification);
            expectLessThan (renderPeak (engine, *edit, dir), 1.0e-6f);
            tuner->findParameter ("mute")->setParameter (0.0f, juce::sendNotification);
        }

        beginTest ("Il clip resta segnalato finche' non si azzera");
        {
            gain->inputClipped = gain->outputClipped = false;
            gain->findParameter ("gain")->setParameter (24.0f, juce::sendNotification);
            renderPeak (engine, *edit, dir);
            expect (! gain->inputClipped.load());
            expect (gain->outputClipped.load());
            gain->findParameter ("gain")->setParameter (0.0f, juce::sendNotification);
        }

        beginTest ("Automazione: il guadagno segue la curva");
        {
            auto& p = *gain->findParameter ("gain");
            sonora::automation::addPoint (p, 0_tp, p.valueRange.convertTo0to1 (-12.0f));
            sonora::automation::addPoint (p, 1_tp, p.valueRange.convertTo0to1 (-12.0f));
            const auto quiet = renderPeak (engine, *edit, dir);
            sonora::automation::clear (p);
            p.setParameter (0.0f, juce::sendNotification);
            const auto normal = renderPeak (engine, *edit, dir);
            expectWithinAbsoluteError (juce::Decibels::gainToDecibels (quiet / normal), -12.0f, 0.2f);
        }

        beginTest ("Riaprendo il progetto i device tornano com'erano");
        {
            gain->findParameter ("gain")->setParameter (-7.5f, juce::sendNotification);
            gain->findParameter ("channels")->setParameter (2.0f, juce::sendNotification);
            gain->findParameter ("invert")->setParameter (1.0f, juce::sendNotification);
            tuner->findParameter ("reference")->setParameter (432.0f, juce::sendNotification);
            gate->threshold.setParameter (-33.0f, juce::sendNotification);
            edit->dispatchPendingUpdatesSynchronously();
            edit->flushState();

            auto reopened = te::Edit::createEdit ({ engine, edit->state.createCopy(), edit->getProjectItemRef() });
            auto plugins = te::getAudioTracks (*reopened)[0]->pluginList.getPlugins();
            auto g = dynamic_cast<devices::GainDevice*> (plugins[0].get());
            auto t = dynamic_cast<devices::TunerDevice*> (plugins[1].get());
            auto n = dynamic_cast<devices::NoiseGateDevice*> (plugins[2].get());
            expect (g != nullptr && t != nullptr && n != nullptr);

            if (g != nullptr && t != nullptr && n != nullptr)
            {
                expectEquals (g->findParameter ("gain")->getCurrentValue(), -7.5f);
                expectEquals (g->findParameter ("channels")->getChoice(), 2);
                expect (g->findParameter ("invert")->isOn());
                expectEquals (t->getReference(), 432.0f);
                expectEquals (n->threshold.getCurrentValue(), -33.0f);
            }
        }

        beginTest ("Un preset sostituisce tutti i valori, anche quelli che non contiene");
        {
            juce::ValueTree preset (te::IDs::PLUGIN);
            preset.setProperty ("threshold", -21.0f, nullptr);
            gate->reduction.setParameter (-12.0f, juce::sendNotification);
            gate->restorePluginStateFromValueTree (preset);
            expectEquals (gate->threshold.getCurrentValue(), -21.0f);
            expectEquals (gate->reduction.getCurrentValue(), -80.0f);
        }

        beginTest ("Dentro un rack una macro muove i parametri");
        {
            namespace racks = sonora::racks;
            edit->getUndoManager().beginNewTransaction();
            auto instance = racks::createRack (track, 0);
            expect (instance != nullptr);

            if (instance != nullptr)
            {
                auto& rack = *racks::getRackType (*instance);
                auto inside = create (devices::GainDevice::xmlTypeName);
                expect (racks::insertPlugin (rack, 0, inside));
                auto& p = *dynamic_cast<devices::GainDevice*> (inside.get())->findParameter ("gain");
                expect (racks::map (rack, 0, p));
                racks::setMacroValue (rack, 0, 1.0f);
                p.updateToFollowCurve (0_tp);
                expectWithinAbsoluteError (p.getCurrentValue(), 36.0f, 0.1f);
            }
        }

        // I device non possono sopravvivere al progetto
        gainPlugin = tunerPlugin = gatePlugin = nullptr;
        edit.reset();
        dir.deleteRecursively();
    }

    static void writeStereo (const juce::File& f, const Samples& s)
    {
        juce::WavAudioFormat wav;
        auto stream = std::unique_ptr<juce::OutputStream> (f.createOutputStream().release());
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (44100.0)
                                                                                  .withNumChannels (2)
                                                                                  .withBitsPerSample (24));
        const float* channels[] = { s.data(), s.data() };
        writer->writeFromFloatArrays (channels, 2, (int) s.size());
    }

    /** Picco del render tra 0,5 e 1,5 secondi. */
    float renderPeak (te::Engine& engine, te::Edit& edit, const juce::File& dir)
    {
        auto out = dir.getChildFile ("render.wav");
        out.deleteFile();
        edit.dispatchPendingUpdatesSynchronously();
        te::Renderer::renderToFile ("Device", out, edit, { 0_tp, 2_tp }, te::toBitSet (te::getAllTracks (edit)), true, false, {}, false);
        std::unique_ptr<juce::AudioFormatReader> reader (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (out));
        expect (reader != nullptr);

        if (reader == nullptr)
            return -1.0f;

        const int start = (int) (0.5 * reader->sampleRate), num = (int) reader->sampleRate;
        juce::AudioBuffer<float> buffer ((int) reader->numChannels, num);
        reader->read (&buffer, 0, num, start, true, true);
        return buffer.getMagnitude (0, num);
    }
};

DeviceTests deviceTests;
} // namespace
