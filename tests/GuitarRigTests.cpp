/*
    Sonora - test di Guitar Studio: traccia, moduli e suoni.

    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include <tracktion_engine/tracktion_engine.h>

#include "devices/AmpDevices.h"
#include "session/GuitarRig.h"
#include "session/Racks.h"
#include "session/Session.h"
#include "session/Tasks.h"

namespace te = tracktion;

namespace
{

struct GuitarRigTests final : public juce::UnitTest
{
    GuitarRigTests() : UnitTest ("Chitarra", "Sonora") {}

    static juce::String order (te::AudioTrack& t)
    {
        juce::StringArray names;

        for (auto p : sonora::guitar::getModules (t))
            names.add (sonora::guitar::getModuleName (*p));

        return names.joinIntoString (",");
    }

    void runTest() override
    {
        namespace guitar = sonora::guitar;
        namespace devices = sonora::devices;

        te::Engine engine ("SonoraGuitarTests", std::make_unique<sonora::tasks::HeadlessUIBehaviour>(), nullptr);
        devices::registerAll (engine);
        guitar::getSoundsFolder (engine).deleteRecursively();

        juce::TemporaryFile folder;
        const auto dir = folder.getFile();
        dir.createDirectory();
        auto edit = te::createEmptyEdit (engine, dir.getChildFile ("Chitarra.tracktionedit"));
        edit->ensureNumberOfAudioTracks (2);
        sonora::session::ensureGrid (*edit);
        sonora::session::setUpFilePaths (*edit);
        auto& undo = edit->getUndoManager();
        const juce::String standard ("Gate,Compressore,Overdrive,Ampli,Cabinet,EQ,Chorus,Delay,Riverbero");

        beginTest ("La traccia nasce con tutti i moduli, una volta sola, e si annulla");

        expect (guitar::findTrack (*edit) == nullptr);
        undo.beginNewTransaction();
        expect (guitar::ensureTrack (*edit) != nullptr);
        expectEquals (te::getAudioTracks (*edit).size(), 3);
        undo.undo();
        expectEquals (te::getAudioTracks (*edit).size(), 2);
        expect (guitar::findTrack (*edit) == nullptr);
        undo.beginNewTransaction();
        auto created = guitar::ensureTrack (*edit);
        expect (created != nullptr && guitar::ensureTrack (*edit) == created && guitar::findTrack (*edit) == created);

        if (created == nullptr)
            return;

        auto& track = *created;
        expectEquals (order (track), standard);
        expect (guitar::getTuner (track) != nullptr);
        expect (dynamic_cast<devices::TunerDevice*> (track.pluginList.getPlugins()[0].get()) != nullptr);
        expectEquals (track.getName(), juce::String ("Chitarra"));
        expectEquals (guitar::getSoundName (track), guitar::getFactorySounds()[0].name);
        expect (! guitar::isSoundModified (track));

        auto modules = guitar::getModules (track);
        auto ampOf = [&] { for (auto p : guitar::getModules (track)) if (auto a = dynamic_cast<devices::AmpDevice*> (p)) return a; return (devices::AmpDevice*) nullptr; };
        auto cabOf = [&] { for (auto p : guitar::getModules (track)) if (auto c = dynamic_cast<devices::CabinetDevice*> (p)) return c; return (devices::CabinetDevice*) nullptr; };

        beginTest ("Ogni suono di partenza si applica senza ricreare i moduli, e i suoi valori esistono");
        {
            for (auto& s : guitar::getFactorySounds())
            {
                // Un identificatore sbagliato passerebbe in silenzio: si controllano tutti
                int i = 0;

                for (auto e : s.content->getChildIterator())
                {
                    auto p = modules[i++];
                    expectEquals (p->getPluginType(), e->getStringAttribute ("type"));

                    for (auto v : e->getChildIterator())
                    {
                        auto param = p->getAutomatableParameterByID (v->getStringAttribute ("id"));
                        expect (param != nullptr, s.name + ": " + v->getStringAttribute ("id"));

                        if (param != nullptr)
                            expect (param->getValueRange().expanded (0.001f).contains ((float) v->getDoubleAttribute ("value")),
                                    s.name + ": " + v->getStringAttribute ("id") + " fuori intervallo");
                    }
                }

                const auto r = guitar::applySound (track, s);
                expect (r.wasOk(), r.getErrorMessage());
                expect (guitar::getModules (track) == modules);
                expect (! guitar::isSoundModified (track), s.name);
                expect (s.character == (ampOf()->isEnabled() ? ampOf()->voice.getCurrentValueAsString() : juce::String ("Senza ampli")), s.name);
            }
        }

        beginTest ("I suoni di partenza stanno allo stesso volume, e un accordo forte non arriva al massimo");
        {
            // Accordo di mi che si spegne, col picco a -9 dB: una chitarra con il livello giusto
            juce::AudioBuffer<float> chord (1, 96000);
            chord.clear();

            for (float hz : { 82.4f, 123.5f, 164.8f, 207.7f, 246.9f, 329.6f })
                for (int h = 1; h <= 8; ++h)
                    for (int i = 0; i < chord.getNumSamples(); ++i)
                    {
                        const float time = (float) i / 48000.0f;
                        chord.addSample (0, i, std::sin (juce::MathConstants<float>::twoPi * hz * (float) h * time) * std::exp (-time * (1.0f + (float) h)) / (float) h);
                    }

            chord.applyGain (juce::Decibels::decibelsToGain (-9.0f) / chord.getMagnitude (0, chord.getNumSamples()));

            const auto wave = dir.getChildFile ("accordo.wav"), out = dir.getChildFile ("suono.wav");
            {
                std::unique_ptr<juce::OutputStream> stream = wave.createOutputStream();
                auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (48000.0)
                                                                                  .withNumChannels (1).withBitsPerSample (24));
                writer->writeFromAudioSampleBuffer (chord, 0, chord.getNumSamples());
            }

            auto clip = track.insertWaveClip ("accordo", wave, { { te::TimePosition(), te::TimePosition::fromSeconds (2.0) } }, false);
            float quietest = 100.0f, loudest = -100.0f;

            for (auto& s : guitar::getFactorySounds())
            {
                expect (guitar::applySound (track, s).wasOk());
                out.deleteFile();
                te::Renderer::renderToFile (*edit, out, false);
                std::unique_ptr<juce::AudioFormatReader> reader (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (out));
                expect (reader != nullptr);

                if (reader == nullptr)
                    continue;

                juce::AudioBuffer<float> audio (2, (int) reader->lengthInSamples);
                reader->read (&audio, 0, audio.getNumSamples(), 0, true, true);

                // Il master del progetto parte da -3 dB: qui interessa l'uscita della traccia
                const float peak = juce::Decibels::gainToDecibels (audio.getMagnitude (0, audio.getNumSamples())) + 3.0f;
                const float level = juce::Decibels::gainToDecibels (audio.getRMSLevel (0, 0, juce::jmin (48000, audio.getNumSamples()))) + 3.0f;
                logMessage (s.name + ": picco " + juce::String (peak, 1) + ", medio " + juce::String (level, 1) + " dB");
                expectLessThan (peak, -2.0f, s.name);
                quietest = juce::jmin (quietest, level);
                loudest = juce::jmax (loudest, level);
            }

            expectLessThan (loudest - quietest, 4.0f);
            clip->removeFromParent();
            clip = nullptr;
            expect (guitar::applySound (track, guitar::getFactorySounds().back()).wasOk());
        }

        beginTest ("Annulla torna al suono di prima, nome compreso");
        {
            const auto& all = guitar::getFactorySounds();
            undo.beginNewTransaction();
            expect (guitar::applySound (track, all[3]).wasOk());
            const float gain = ampOf()->gain.getCurrentValue();
            undo.beginNewTransaction();
            expect (guitar::applySound (track, all[0]).wasOk());
            undo.undo();
            expectEquals (guitar::getSoundName (track), all[3].name);
            expectEquals (ampOf()->gain.getCurrentValue(), gain);
            expect (! guitar::isSoundModified (track));
        }

        beginTest ("Modificare, spostare, spegnere: il suono risulta modificato");
        {
            ampOf()->gain.setParameter (9.0f, juce::sendNotification);
            expect (guitar::isSoundModified (track));
            expect (guitar::applySound (track, guitar::getFactorySounds()[0]).wasOk());
            expect (! guitar::isSoundModified (track));

            undo.beginNewTransaction();
            guitar::moveModule (track, *modules[7], 2);     // il delay prima dell'overdrive
            expectEquals (order (track), juce::String ("Gate,Compressore,Delay,Overdrive,Ampli,Cabinet,EQ,Chorus,Riverbero"));
            expect (guitar::isSoundModified (track));
            undo.undo();
            expectEquals (order (track), standard);
            guitar::moveModule (track, *modules[0], 99);
            expect (order (track).endsWith ("Riverbero,Gate"));
            expect (dynamic_cast<te::VolumeAndPanPlugin*> (track.pluginList.getPlugins()[10].get()) != nullptr, "Il fader resta in fondo");
            guitar::moveModule (track, *modules[0], 0);
            expectEquals (order (track), standard);

            modules[2]->setEnabled (! modules[2]->isEnabled());
            expect (guitar::isSoundModified (track));
            modules[2]->setEnabled (! modules[2]->isEnabled());
        }

        beginTest ("I pedali nuovi vanno prima dell'ampli, gli altri in fondo");
        {
            undo.beginNewTransaction();
            auto pedal = guitar::addModule (track, devices::OverdriveDevice::xmlTypeName);
            auto room = guitar::addModule (track, te::ReverbPlugin::xmlTypeName);
            expect (pedal != nullptr && room != nullptr);
            expectEquals (order (track), juce::String ("Gate,Compressore,Overdrive,Overdrive,Ampli,Cabinet,EQ,Chorus,Delay,Riverbero,Riverbero"));
            expect (guitar::addModule (track, "nonEsiste") == nullptr);
        }

        beginTest ("Salvare un suono con ordine, moduli e IR propri, e richiamarlo su un'altra catena");
        {
            const auto wave = dir.getChildFile ("Mia cassa.wav");
            juce::AudioBuffer<float> ir (1, 500);
            ir.clear();
            ir.setSample (0, 0, 0.9f);
            ir.setSample (0, 30, -0.4f);
            {
                std::unique_ptr<juce::OutputStream> stream = wave.createOutputStream();
                juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (24))
                    ->writeFromAudioSampleBuffer (ir, 0, 500);
            }

            expect (cabOf()->importImpulse (wave).wasOk());
            guitar::moveModule (track, *cabOf(), 0);
            const auto custom = order (track);
            ampOf()->gain.setParameter (7.7f, juce::sendNotification);

            expect (guitar::saveSound (track, " ").failed());
            const auto r = guitar::saveSound (track, "Prova / mia");
            expect (r.wasOk(), r.getErrorMessage());
            expect (! guitar::isSoundModified (track));

            auto saved = guitar::getUserSounds (engine);
            expectEquals ((int) saved.size(), 1);

            if (saved.empty())
                return;

            expectEquals (guitar::getSoundName (track), saved[0].name);
            expect (! saved[0].isFactory() && saved[0].character == "Pulito");

            undo.beginNewTransaction();
            expect (guitar::applySound (track, guitar::getFactorySounds()[1]).wasOk());
            expectEquals (order (track), standard);
            expect (cabOf()->getImportedName().isEmpty());

            undo.beginNewTransaction();
            expect (guitar::applySound (track, saved[0]).wasOk());
            expectEquals (order (track), custom);
            expectWithinAbsoluteError (ampOf()->gain.getCurrentValue(), 7.7f, 0.001f);
            expect (cabOf()->usesImported() && cabOf()->getImportedName() == "Mia cassa");
            expect (! guitar::isSoundModified (track));

            undo.undo();
            expectEquals (order (track), standard);
            expect (guitar::getTuner (track) != nullptr);
            undo.redo();
            expectEquals (order (track), custom);
        }

        beginTest ("Riaprendo il progetto la catena e il suono sono gli stessi");
        {
            edit->dispatchPendingUpdatesSynchronously();
            edit->flushState();
            auto reopened = te::Edit::createEdit ({ engine, juce::ValueTree::fromXml (edit->state.toXmlString()), edit->getProjectItemRef() });
            auto again = guitar::findTrack (*reopened);
            expect (again != nullptr);

            if (again != nullptr)
            {
                expectEquals (order (*again), order (track));
                expectEquals (guitar::getSoundName (*again), guitar::getSoundName (track));
                expect (! guitar::isSoundModified (*again));
            }
        }

        beginTest ("Le varianti: ognuna tiene la sua catena, ordine e modifiche comprese");
        {
            const auto& sounds = guitar::getFactorySounds();
            undo.beginNewTransaction();
            expect (guitar::applySound (track, sounds[0]).wasOk());
            expectEquals (guitar::getVariant (track), 0);
            expect (guitar::hasVariant (track, 0) && ! guitar::hasVariant (track, 1));

            // Vuota: parte dalla catena di adesso
            undo.beginNewTransaction();
            expect (guitar::useVariant (track, 1).wasOk());
            expectEquals (guitar::getVariant (track), 1);
            expectEquals (guitar::getSoundName (track), sounds[0].name);
            expect (guitar::hasVariant (track, 0) && guitar::hasVariant (track, 1) && ! guitar::hasVariant (track, 2));

            undo.beginNewTransaction();
            expect (guitar::applySound (track, sounds[3]).wasOk());
            guitar::moveModule (track, *guitar::getModules (track)[1], 0);
            ampOf()->getAutomatableParameter (1)->setParameter (7.5f, juce::dontSendNotification);
            edit->dispatchPendingUpdatesSynchronously();
            const auto moved = order (track);
            expect (moved != standard && guitar::isSoundModified (track));

            undo.beginNewTransaction();
            expect (guitar::useVariant (track, 0).wasOk());
            expectEquals (order (track), standard);
            expectEquals (guitar::getSoundName (track), sounds[0].name);
            expect (! guitar::isSoundModified (track));
            expectEquals (guitar::getVariantSound (track, 1), sounds[3].name);

            undo.beginNewTransaction();
            expect (guitar::useVariant (track, 1).wasOk());
            expectEquals (order (track), moved);
            expectEquals (guitar::getSoundName (track), sounds[3].name);
            expect (guitar::isSoundModified (track));
            expectWithinAbsoluteError (ampOf()->getAutomatableParameter (1)->getCurrentValue(), 7.5f, 0.01f);

            undo.undo();
            edit->dispatchPendingUpdatesSynchronously();
            expectEquals (guitar::getVariant (track), 0);
            expectEquals (order (track), standard);
            expect (guitar::hasVariant (track, 1));

            guitar::clearVariant (track, 0);        // quella in uso non si svuota
            expect (guitar::hasVariant (track, 0));
            guitar::clearVariant (track, 1);
            expect (! guitar::hasVariant (track, 1));
            expect (guitar::getVariantSound (track, 1).isEmpty());
        }

        beginTest ("Suoni rovinati, di versioni future o con device sconosciuti");
        {
            const auto before = order (track);
            guitar::getSoundsFolder (engine).getChildFile ("rotto.ondasuono").replaceWithText ("<non");
            expectEquals ((int) guitar::getUserSounds (engine).size(), 1);
            expect (guitar::applySound (track, {}).failed());

            guitar::Sound future { "Futuro", {}, {}, std::shared_ptr<juce::XmlElement> (juce::parseXML ("<ONDARIASUONO version=\"99\"/>")) };
            expect (guitar::applySound (track, future).failed());
            expectEquals (order (track), before);

            guitar::Sound unknown { "Strano", {}, {}, std::shared_ptr<juce::XmlElement> (juce::parseXML (
                "<ONDARIASUONO version=\"1\"><MODULO type=\"boh\"/><MODULO type=\"ondariaAmp\" enabled=\"0\"/></ONDARIASUONO>")) };
            const auto r = guitar::applySound (track, unknown);
            expect (r.failed() && r.getErrorMessage().contains ("boh"));
            expectEquals (order (track), juce::String ("Ampli"));
            expect (! ampOf()->isEnabled());
        }

        beginTest ("Un rack nella catena non si salva in un suono, e lo dice");
        {
            te::Plugin::Array group;
            group.add (guitar::getModules (track)[0]);
            expect (sonora::racks::group (track, group) != nullptr);
            expect (guitar::saveSound (track, "Con rack").failed());
            expectEquals ((int) guitar::getUserSounds (engine).size(), 1);
        }

        guitar::getSoundsFolder (engine).deleteRecursively();
        modules.clear();
        undo.clearUndoHistory();
    }
};

GuitarRigTests guitarRigTests;
} // namespace
