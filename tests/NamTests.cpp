/*
    Sonora - test dei modelli NAM: motore, device, libreria e uso in Guitar Studio.

    I modelli di prova sono quelli di NeuralAmpModelerCore (licenza MIT).

    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include <thread>

#include <tracktion_engine/tracktion_engine.h>

#include "devices/AmpDevices.h"
#include "devices/NamDevice.h"
#include "session/GuitarRig.h"
#include "session/NamLibrary.h"
#include "session/Presets.h"
#include "session/Session.h"
#include "session/Tasks.h"

namespace te = tracktion;

namespace
{

namespace devices = sonora::devices;
namespace dsp = sonora::dsp;
namespace guitar = sonora::guitar;
using Samples = std::vector<float>;

Samples sine (double hz, float amplitude, double seconds, double rate)
{
    Samples s ((size_t) (seconds * rate));

    for (size_t i = 0; i < s.size(); ++i)
        s[i] = amplitude * (float) std::sin (juce::MathConstants<double>::twoPi * hz * (double) i / rate);

    return s;
}

double rms (const Samples& s, size_t from = 0)
{
    double sum = 0.0;

    for (size_t i = from; i < s.size(); ++i)
        sum += (double) s[i] * s[i];

    return std::sqrt (sum / (double) (s.size() - from));
}

double db (double gain)     { return juce::Decibels::gainToDecibels (gain); }

/** Ampiezza e fase di una frequenza nella seconda meta' del segnale (finestra di Hann). */
std::complex<double> toneAt (const Samples& s, double hz, double rate)
{
    const size_t from = s.size() / 2, num = s.size() - from;
    std::complex<double> sum;

    for (size_t i = 0; i < num; ++i)
        sum += (double) s[from + i] * (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * (double) i / (double) num))
                * std::polar (1.0, -juce::MathConstants<double>::twoPi * hz * (double) (from + i) / rate);

    return 4.0 * sum / (double) num;
}

struct NamTests final : public juce::UnitTest
{
    NamTests() : UnitTest ("NAM", "Sonora") {}

    static juce::File example (const char* name)    { return juce::File (SONORA_NAM_EXAMPLES).getChildFile (name); }

    static std::unique_ptr<dsp::NamModel> open (const juce::File& f)
    {
        juce::MemoryBlock data;
        f.loadFileAsData (data);
        std::string error;
        return dsp::NamModel::load (data.getData(), data.getSize(), error);
    }

    static Samples run (dsp::NamModel& m, Samples s, double rate, int block)
    {
        m.prepare (rate, block);

        for (size_t i = 0; i < s.size(); i += (size_t) block)
            m.process (s.data() + i, (int) juce::jmin ((size_t) block, s.size() - i));

        return s;
    }

    void runTest() override
    {
        engineTests();
        inTheEngine();
    }

    void engineTests()
    {
        beginTest ("Ogni architettura di NAM si carica e suona");
        {
            for (auto name : { "wavenet_a1_standard.nam", "A2.nam", "lstm.nam", "wavenet.nam", "wavenet_a2_feature_test.nam", "slimmable_container.nam", "wavenet_condition_dsp.nam" })
            {
                auto m = open (example (name));
                expect (m != nullptr, name);

                if (m == nullptr)
                    continue;

                const auto out = run (*m, sine (220.0, 0.2f, 0.3, 48000.0), 48000.0, 128);
                expect (std::all_of (out.begin(), out.end(), [] (float v) { return std::isfinite (v) && std::abs (v) < 20.0f; }), name);
                expectGreaterThan (rms (out), 1.0e-5);
                expectEquals (m->getLatencySamples(), 0);
            }
        }

        beginTest ("Il risultato non dipende dalla dimensione del buffer");
        {
            const auto in = sine (196.0, 0.2f, 0.2, 48000.0);
            const auto a = run (*open (example ("A2.nam")), in, 48000.0, 64), b = run (*open (example ("A2.nam")), in, 48000.0, 480);
            float worst = 0.0f;

            for (size_t i = 0; i < a.size(); ++i)
                worst = juce::jmax (worst, std::abs (a[i] - b[i]));

            expectLessThan (worst, 1.0e-4f);
        }

        beginTest ("Alle altre frequenze il timbro e' lo stesso, e il ritardo e' quello dichiarato");
        {
            constexpr double hz = 440.0;
            const auto reference = toneAt (run (*open (example ("A2.nam")), sine (hz, 0.1f, 0.6, 48000.0), 48000.0, 128), hz, 48000.0);

            for (double rate : { 44100.0, 88200.0, 96000.0 })
            {
                auto m = open (example ("A2.nam"));
                const auto tone = toneAt (run (*m, sine (hz, 0.1f, 0.6, rate), rate, 128), hz, rate);
                expectWithinAbsoluteError (db (std::abs (tone) / std::abs (reference)), 0.0, 0.2);

                // Il ritardo misurato dalla fase, a meno di un periodo
                const double period = rate / hz;
                double samples = std::arg (reference / tone) / juce::MathConstants<double>::twoPi * period;
                samples += period * std::round ((m->getLatencySamples() - samples) / period);
                logMessage ("  " + juce::String (rate) + " Hz: " + juce::String (m->getLatencySamples()) + " campioni dichiarati, " + juce::String (samples, 1) + " misurati");
                expectWithinAbsoluteError (samples, (double) m->getLatencySamples(), 0.6);
            }
        }

        beginTest ("File che non sono modelli");
        {
            std::string error;
            const auto refuses = [&] (const juce::String& text)
            {
                error.clear();
                return dsp::NamModel::load (text.toRawUTF8(), text.getNumBytesAsUTF8(), error) == nullptr && ! error.empty();
            };

            expect (refuses (""));
            expect (refuses ("ciao"));
            expect (refuses ("[1, 2]"));
            expect (refuses ("{\"version\": 3, \"architecture\": []}"));
            expect (refuses ("{\"version\": \"0.5.4\", \"architecture\": \"Boh\", \"config\": {}, \"weights\": []}"));
            expect (refuses ("{\"version\": \"9.0.0\", \"architecture\": \"LSTM\", \"config\": {}, \"weights\": []}"));
            const auto whole = example ("wavenet.nam").loadFileAsString();
            expect (refuses (whole.dropLastCharacters (whole.length() / 2)));
            expect (! refuses (whole));
        }

        beginTest ("Quanto pesa sul processore");
        {
            for (auto name : { "A2.nam", "wavenet_a1_standard.nam" })
            {
                auto m = open (example (name));
                m->prepare (48000.0, 128);
                auto s = sine (110.0, 0.2f, 2.0, 48000.0);
                const auto start = juce::Time::getMillisecondCounterHiRes();

                for (size_t i = 0; i < s.size(); i += 128)
                    m->process (s.data() + i, 128);

                const double used = (juce::Time::getMillisecondCounterHiRes() - start) / 2000.0;
                logMessage ("  " + juce::String (name) + ": " + juce::String (used * 100.0, 1) + "% di un core a 48 kHz");
                expectLessThan (used, 1.0);
            }
        }
    }

    /** Una copia di un modello di prova, con il tipo di apparecchio che serve. */
    static juce::File makeModel (const juce::File& folder, const juce::String& name, const juce::String& gear, const char* source = "wavenet.nam")
    {
        auto text = example (source).loadFileAsString();
        auto json = juce::JSON::parse (text);
        json["metadata"].getDynamicObject()->setProperty ("gear_type", gear.isEmpty() ? juce::var() : juce::var (gear));
        const auto file = folder.getChildFile (name + ".nam");
        file.replaceWithText (juce::JSON::toString (json));
        return file;
    }

    static void waitUntilLoaded (devices::NamDevice& d)
    {
        for (int i = 0; i < 500 && d.isLoading(); ++i)
            juce::Thread::sleep (10);
    }

    static Samples play (te::Plugin& device, Samples s, int block = 128)
    {
        juce::AudioBuffer<float> buffer (2, block);
        te::MidiMessageArray midi;

        for (size_t i = 0; i + (size_t) block <= s.size(); i += (size_t) block)
        {
            for (int c = 0; c < 2; ++c)
                buffer.copyFrom (c, 0, s.data() + i, block);

            device.applyToBuffer ({ &buffer, 0, block, &midi, 0.0, {}, true, false, false, false });
            std::copy_n (buffer.getReadPointer (0), block, s.data() + i);
        }

        return s;
    }

    static juce::String order (te::AudioTrack& t)
    {
        juce::StringArray names;

        for (auto p : guitar::getModules (t))
            names.add (guitar::getModuleName (*p) + (p->isEnabled() ? "" : "-"));

        return names.joinIntoString (",");
    }

    void inTheEngine()
    {
        te::Engine engine ("SonoraNamTests", std::make_unique<sonora::tasks::HeadlessUIBehaviour>(), nullptr);
        devices::registerAll (engine);
        namespace library = sonora::namlibrary;
        library::getFolder (engine).deleteRecursively();
        guitar::getSoundsFolder (engine).deleteRecursively();

        juce::TemporaryFile folder;
        const auto dir = folder.getFile();
        dir.createDirectory();
        const auto ampFile = makeModel (dir, "Testata", "amp"), comboFile = makeModel (dir, "Combo", "amp_cab", "wavenet_condition_dsp.nam"),
                   pedalFile = makeModel (dir, "Pedalino", "pedal", "lstm.nam"), unknownFile = makeModel (dir, "Mistero", {});

        auto edit = te::createEmptyEdit (engine, dir.getChildFile ("Nam.tracktionedit"));
        edit->ensureNumberOfAudioTracks (1);
        sonora::session::ensureGrid (*edit);
        sonora::session::setUpFilePaths (*edit);
        auto& undo = edit->getUndoManager();
        const auto tone = sine (220.0, 0.1f, 0.512, 48000.0);     // blocchi interi da 128

        beginTest ("Il device: senza modello passa tutto, con un modello suona, anche dopo un cambio al volo");
        {
            te::Plugin::Ptr holder = edit->getPluginCache().createNewPlugin (devices::NamDevice::xmlTypeName, {});
            auto& nam = *dynamic_cast<devices::NamDevice*> (holder.get());
            holder->baseClassInitialise ({ {}, 48000.0, 128 });
            expect (play (nam, tone) == Samples (tone));

            undo.beginNewTransaction();
            expect (nam.importModel (ampFile).wasOk());
            expectEquals (nam.getModelName(), juce::String ("Testata"));
            expect (nam.needsCabinet() && ! nam.includesCabinet() && ! nam.isPedal());
            waitUntilLoaded (nam);
            expect (! nam.isLoading() && nam.getProblem().isEmpty());

            auto out = play (nam, tone);
            const auto expected = run (*open (ampFile), tone, 48000.0, 128);
            const double normalised = db (rms (Samples (out.end() - 9600, out.end())) / rms (Samples (expected.end() - 9600, expected.end())));
            logMessage ("  pareggiato di " + juce::String (normalised, 2) + " dB");
            expectWithinAbsoluteError (normalised, 2.02, 0.4);              // il file dice -20.02 dB, il riferimento e' -18

            nam.normalise.setParameter (0.0f, juce::sendNotification);
            out = play (nam, tone);
            expectWithinAbsoluteError (db (rms (Samples (out.end() - 9600, out.end())) / rms (Samples (expected.end() - 9600, expected.end()))), 0.0, 0.4);

            // Cambio mentre suona: nessun salto piu' grande di quelli dei due suoni
            const auto biggestStep = [] (const Samples& s)
            {
                float step = 0.0f;

                for (size_t i = 1; i < s.size(); ++i)
                    step = juce::jmax (step, std::abs (s[i] - s[i - 1]));

                return step;
            };

            const float before = biggestStep (Samples (out.end() - 9600, out.end()));
            undo.beginNewTransaction();
            expect (nam.importModel (comboFile).wasOk());
            waitUntilLoaded (nam);
            const auto change = play (nam, tone);
            const float after = biggestStep (Samples (change.end() - 9600, change.end()));
            const float worst = biggestStep (Samples (change.begin() + 64, change.end()));
            expect (worst < 1.6f * juce::jmax (before, after) + 0.002f, juce::String (worst, 4) + " contro " + juce::String (before, 4) + " e " + juce::String (after, 4));

            undo.undo();
            expectEquals (nam.getModelName(), juce::String ("Testata"));

            const auto text = dir.getChildFile ("testo.nam");
            text.replaceWithText ("{}");
            const auto r = nam.importModel (text);
            expect (r.failed() && r.getErrorMessage().contains ("testo.nam"), r.getErrorMessage());
            expect (nam.importModel (dir.getChildFile ("manca.nam")).failed());
            expectEquals (nam.getModelName(), juce::String ("Testata"));

            holder->baseClassDeinitialise();
        }

        beginTest ("Cambiare modello di continuo mentre un altro thread suona");
        {
            te::Plugin::Ptr holder = edit->getPluginCache().createNewPlugin (devices::NamDevice::xmlTypeName, {});
            auto& nam = *dynamic_cast<devices::NamDevice*> (holder.get());
            holder->baseClassInitialise ({ {}, 48000.0, 128 });
            std::atomic<bool> stop { false }, healthy { true };
            std::atomic<int> passes { 0 };

            std::thread audio ([&]
            {
                while (! stop)
                {
                    const auto out = play (*holder, Samples (tone.begin(), tone.begin() + 1280));
                    healthy = healthy && std::all_of (out.begin(), out.end(), [] (float v) { return std::isfinite (v) && std::abs (v) < 20.0f; });
                    ++passes;
                }
            });

            for (int i = 0; i < 40; ++i)
            {
                expect (nam.importModel (i % 2 == 0 ? comboFile : ampFile).wasOk());
                juce::Thread::sleep (i % 5 * 4);
                juce::MessageManager::getInstance()->runDispatchLoopUntil (5);
            }

            waitUntilLoaded (nam);
            stop = true;
            audio.join();
            expect (healthy && passes > 10);

            // Anche senza nessuno che ritiri i modelli finiti il suono continua
            expect (nam.importModel (comboFile).wasOk());
            waitUntilLoaded (nam);
            expectGreaterThan (rms (play (*holder, tone)), 1.0e-4);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (150);
            const auto last = play (*holder, tone);
            expect (rms (last) > 1.0e-4 && last != tone);
            holder->baseClassDeinitialise();
        }

        beginTest ("Il ritardo si dichiara solo quando si ricampiona");
        {
            te::Plugin::Ptr holder = edit->getPluginCache().createNewPlugin (devices::NamDevice::xmlTypeName, {});
            expect (dynamic_cast<devices::NamDevice*> (holder.get())->importModel (ampFile).wasOk());
            holder->baseClassInitialise ({ {}, 48000.0, 128 });
            expectEquals (holder->getLatencySeconds(), 0.0);
            holder->baseClassDeinitialise();
            holder->baseClassInitialise ({ {}, 44100.0, 128 });
            expect (holder->getLatencySeconds() > 0.0 && holder->getLatencySeconds() < 0.002, juce::String (holder->getLatencySeconds() * 1000.0) + " ms");
            holder->baseClassDeinitialise();
        }

        undo.beginNewTransaction();
        auto& track = *guitar::ensureTrack (*edit);
        const auto cabinetOf = [&]() -> te::Plugin* { for (auto p : guitar::getModules (track)) if (dynamic_cast<devices::CabinetDevice*> (p) != nullptr) return p; return nullptr; };

        beginTest ("Guitar Studio: il modello prende il posto dell'ampli, e la cassa segue il file");
        {
            expect (guitar::applySound (track, guitar::getFactorySounds()[3]).wasOk());
            const auto start = order (track);
            undo.beginNewTransaction();
            te::Plugin::Ptr module;
            expect (guitar::useNamModel (track, ampFile, &module).wasOk());
            expect (module != nullptr && guitar::getAmp (track) == module.get());
            expect (order (track).contains ("Ampli-,Ampli NAM,Cabinet,"), order (track));
            expectEquals (guitar::getModuleSummary (*module), juce::String ("Testata"));
            expect (cabinetOf()->isEnabled());

            undo.beginNewTransaction();
            te::Plugin::Ptr same;
            expect (guitar::useNamModel (track, comboFile, &same).wasOk());
            expect (same == module);
            expect (order (track).contains ("Ampli-,Ampli NAM,Cabinet-,"), order (track));

            // Chi non dice niente non tocca la cassa
            expect (guitar::useNamModel (track, unknownFile).wasOk());
            expect (! cabinetOf()->isEnabled());

            undo.undo();
            expect (order (track).contains ("Ampli-,Ampli NAM,Cabinet,"), order (track));
            undo.undo();
            expectEquals (order (track), start);
            undo.redo();
            undo.redo();

            expect (guitar::useNamModel (track, comboFile).wasOk());
            undo.beginNewTransaction();
            guitar::useBuiltInAmp (track, 2);
            expect (order (track).contains ("Ampli,Ampli NAM-,Cabinet,"), order (track));
            expect (dynamic_cast<devices::AmpDevice*> (guitar::getAmp (track))->voice.getChoice() == 2);
            undo.undo();
            expect (order (track).contains ("Ampli-,Ampli NAM,Cabinet-,"), order (track));
        }

        beginTest ("Un pedale NAM va prima dell'ampli e lo lascia acceso; i file sbagliati non cambiano niente");
        {
            undo.beginNewTransaction();
            expect (guitar::useNamModel (track, pedalFile).wasOk());
            expect (order (track).contains ("Pedale NAM,Ampli-,Ampli NAM,Cabinet-,"), order (track));
            const auto before = order (track);
            expect (guitar::useNamModel (track, dir.getChildFile ("testo.nam")).failed());
            expectEquals (order (track), before);
            undo.undo();
            expect (! order (track).contains ("Pedale"), order (track));
        }

        beginTest ("Il modello resta nei suoni, nei preset e nel progetto anche senza il file");
        {
            const auto custom = order (track);
            expect (guitar::saveSound (track, "Con NAM").wasOk());
            const auto saved = guitar::getUserSounds (engine);
            expect (saved.size() == 1 && saved[0].character == "NAM");
            expect (guitar::applySound (track, guitar::getFactorySounds()[0]).wasOk());
            expect (! order (track).contains ("NAM"));

            for (auto& f : { ampFile, comboFile, unknownFile, pedalFile })
                f.deleteFile();

            if (! saved.empty())
                expect (guitar::applySound (track, saved[0]).wasOk());

            expectEquals (order (track), custom);
            auto nam = dynamic_cast<devices::NamDevice*> (guitar::getAmp (track));
            expect (nam != nullptr && nam->getModelName() == "Combo" && nam->includesCabinet());

            if (nam == nullptr)
                return;

            namespace presets = sonora::presets;
            expect (presets::save (*nam, "Mio NAM").wasOk());
            presets::reset (*nam);
            expect (! nam->hasModel());
            expect (presets::load (*nam, presets::getFileFor (*nam, "Mio NAM")).wasOk());
            expect (nam->hasModel() && nam->includesCabinet());
            presets::getFolder (*nam).deleteRecursively();

            edit->flushState();
            auto reopened = te::Edit::createEdit ({ engine, juce::ValueTree::fromXml (edit->state.toXmlString()), edit->getProjectItemRef() });
            auto again = dynamic_cast<devices::NamDevice*> (guitar::getAmp (*guitar::findTrack (*reopened)));
            expect (again != nullptr && again->getModelName() == "Combo");

            if (again != nullptr)
            {
                again->baseClassInitialise ({ {}, 48000.0, 128 });
                nam->baseClassInitialise ({ {}, 48000.0, 128 });
                expect (again->getProblem().isEmpty(), again->getProblem());
                const auto one = play (*again, tone), two = play (*nam, tone);
                expect (one == two && rms (one) > 1.0e-4 && one != tone);
                again->baseClassDeinitialise();
                nam->baseClassDeinitialise();
            }
        }

        beginTest ("Un modello rovinato nel progetto lascia passare il suono e lo dice");
        {
            te::Plugin::Ptr holder = edit->getPluginCache().createNewPlugin (devices::NamDevice::xmlTypeName, {});
            holder->state.setProperty ("namData", juce::var (juce::MemoryBlock ("rotto", 5)), nullptr);
            holder->baseClassInitialise ({ {}, 48000.0, 128 });
            expect (dynamic_cast<devices::NamDevice*> (holder.get())->getProblem().isNotEmpty());
            expect (play (*holder, tone) == Samples (tone));
            holder->baseClassDeinitialise();
        }

        beginTest ("Nell'export l'ampli c'e' dal primo campione");
        {
            const auto wave = dir.getChildFile ("chitarra.wav"), out = dir.getChildFile ("fuori.wav");
            {
                juce::AudioBuffer<float> audio (1, 48000);

                for (int i = 0; i < 48000; ++i)
                    audio.setSample (0, i, 0.15f * std::cos (juce::MathConstants<float>::twoPi * 196.0f * (float) i / 48000.0f));

                std::unique_ptr<juce::OutputStream> stream = wave.createOutputStream();
                juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (24))
                    ->writeFromAudioSampleBuffer (audio, 0, 48000);
            }

            auto clip = track.insertWaveClip ("chitarra", wave, { { te::TimePosition(), te::TimePosition::fromSeconds (1.0) } }, false);
            expect (te::Renderer::renderToFile (*edit, out, false));
            std::unique_ptr<juce::AudioFormatReader> reader (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (out));
            expect (reader != nullptr);

            if (reader != nullptr)
            {
                juce::AudioBuffer<float> audio (2, 44100);
                audio.clear();
                reader->read (&audio, 0, (int) juce::jmin ((juce::int64) 44100, reader->lengthInSamples), 0, true, true);
                const float early = audio.getRMSLevel (0, 200, 1500), later = audio.getRMSLevel (0, 20000, 10000);
                expect (early > later * 0.3f && later > 1.0e-4f, juce::String (early, 5) + " " + juce::String (later, 5));
            }

            clip->removeFromParent();
        }

        beginTest ("Libreria: file, archivi, doppioni e file sbagliati");
        {
            const auto a = makeModel (dir, "Uno", "amp"), b = makeModel (dir, "Due", "pedal", "lstm.nam");
            const auto other = dir.getChildFile ("altro");
            other.createDirectory();
            const auto homonym = makeModel (other, "Uno", "amp_cab");
            const auto zipped = dir.getChildFile ("pacco.zip");
            {
                juce::ZipFile::Builder builder;
                builder.addFile (homonym, 6, "../../fuori/Tre.nam");
                builder.addFile (dir.getChildFile ("testo.nam"), 6, "dentro/leggimi.txt");
                juce::FileOutputStream stream (zipped);
                builder.writeToStream (stream, nullptr);
            }

            auto r = library::import (engine, { a, b, a, homonym, zipped, dir.getChildFile ("testo.nam") });
            expectEquals ((int) r.files.size(), 5);
            expectEquals (r.rejected.joinIntoString (","), juce::String ("testo.nam"));

            juce::StringArray names;

            for (auto& m : library::getModels (engine))
                names.add (m.name + ":" + m.detail + (m.isPedal ? "!" : ""));

            expectEquals (names.joinIntoString (","), juce::String ("Due:Pedale!,Tre:Ampli e cassa,Uno:Pulito,Uno (2):Ampli e cassa"));

            for (auto& f : r.files)
                expect (f.getParentDirectory() == library::getFolder (engine));

            library::getFolder (engine).getChildFile ("Due.nam").deleteFile();
            expectEquals ((int) library::getModels (engine).size(), 3);
        }

        library::getFolder (engine).deleteRecursively();
        guitar::getSoundsFolder (engine).deleteRecursively();
        undo.clearUndoHistory();
    }
};

NamTests namTests;
} // namespace
