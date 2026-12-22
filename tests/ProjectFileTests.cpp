/*
    Sonora - test di apertura e salvataggio dei progetti.

    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include <tracktion_engine/tracktion_engine.h>

#include "session/Arrangement.h"
#include "session/Freeze.h"
#include "session/ProjectFile.h"
#include "session/Recovery.h"
#include "session/Session.h"
#include "session/Tasks.h"

namespace te = tracktion;

namespace
{

namespace pf = sonora::projectfile;

struct ProjectFileTests final : public juce::UnitTest
{
    ProjectFileTests() : UnitTest ("File di progetto", "Sonora") {}

    static juce::MemoryBlock bytes (const juce::File& f)
    {
        juce::MemoryBlock b;
        f.loadFileAsData (b);
        return b;
    }

    // Il motore comincia a seguire le modifiche poco dopo l'apertura
    static void settle()    { juce::MessageManager::getInstance()->runDispatchLoopUntil (400); }

    static juce::File writeWav (const juce::File& f)
    {
        f.getParentDirectory().createDirectory();
        juce::WavAudioFormat wav;
        auto stream = std::unique_ptr<juce::OutputStream> (f.createOutputStream().release());
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (44100.0)
                                                                                  .withNumChannels (1)
                                                                                  .withBitsPerSample (16));
        juce::AudioBuffer<float> buffer (1, 44100);

        for (int i = 0; i < buffer.getNumSamples(); ++i)
            buffer.setSample (0, i, 0.5f * std::sin (0.05f * (float) i));

        writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
        return f;
    }

    // Tutti i file audio nominati da un progetto: clip, take e suoni del campionatore
    static juce::Array<juce::File> audioFiles (te::Edit& e)
    {
        juce::Array<juce::File> files;

        std::function<void (const juce::ValueTree&)> visit = [&] (const juce::ValueTree& v)
        {
            if (v.hasType (te::IDs::AUDIOCLIP) || v.hasType (te::IDs::TAKE) || v.hasType (te::IDs::SOUND))
                files.add (te::SourceFileReference::findFileFromString (e, v[te::IDs::source].toString()));

            for (auto c : v)
                visit (c);
        };

        visit (e.state);
        return files;
    }

    void runTest() override
    {
        te::Engine engine ("SonoraProjectFileTests", std::make_unique<sonora::tasks::HeadlessUIBehaviour>(), nullptr);

        // Con spazi e accenti, come capita davvero
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                     .getChildFile (juce::String::fromUTF8 ("sonora project file \xc3\xa8"));
        dir.deleteRecursively();
        dir.createDirectory();

        beginTest ("Un file che non si legge non si apre e resta identico");
        {
            const std::pair<const char*, const char*> broken[] = {
                { "troncato", "<?xml version=\"1.0\"?><EDIT projectID=\"1/abc\"><TRACK name=\"prezioso\"" },
                { "vuoto", "" },
                { "altro xml", "<?xml version=\"1.0\"?><html><body/></html>" },
                { "spazzatura", "\x01\x02 non sono un progetto" } };

            for (auto [name, content] : broken)
            {
                auto f = dir.getChildFile (juce::String (name) + pf::extension);
                expect (f.create().wasOk());
                expect (f.replaceWithText (content));
                const auto before = bytes (f);

                auto opened = pf::open (engine, f);
                expect (opened.edit == nullptr, name);
                expect (opened.error.isNotEmpty(), name);
                expect (f.existsAsFile() && bytes (f) == before, name);
            }

            expect (pf::open (engine, dir.getChildFile ("inesistente.tracktionedit")).edit == nullptr);
        }

        beginTest ("All'avvio un progetto rovinato viene saltato, non sostituito");
        {
            auto first = dir.getChildFile (juce::String ("Avvio") + pf::extension);
            expect (first.replaceWithText ("<EDIT rovinato"));
            const auto before = bytes (first);

            for (int run = 0; run < 2; ++run)
            {
                juce::Array<juce::File> unreadable;
                auto edit = pf::openOrCreate (engine, dir, "Avvio", unreadable);
                expect (edit != nullptr);
                expectEquals (unreadable.size(), 1);
                expectEquals (te::EditFileOperations (*edit).getEditFile().getFileName(), juce::String ("Avvio (2)") + pf::extension);

                // La seconda volta si ritrova il progetto nato dalla prima
                expectEquals (te::getAudioTracks (*edit).size(), 4 + run);

                if (run == 0)
                {
                    sonora::session::addTrack (*edit);
                    expect (pf::save (*edit).wasOk());
                }
            }

            expect (bytes (first) == before);
        }

        beginTest ("Salvataggio e riapertura: tracce e plugin mancanti restano");
        {
            auto f = dir.getChildFile (juce::String ("Buono") + pf::extension);
            auto edit = pf::create (engine, f);
            expect (! f.exists());
            settle();

            juce::PluginDescription d;
            d.name = "Fantasma";
            d.pluginFormatName = "VST3";
            d.fileOrIdentifier = "/niente/fantasma.vst3";
            auto plugin = edit->getPluginCache().createNewPlugin (te::ExternalPlugin::xmlTypeName, d);
            plugin->state.setProperty ("state", "U1RBVE8=", nullptr);
            te::getAudioTracks (*edit)[0]->pluginList.insertPlugin (plugin, 0, nullptr);
            sonora::session::addTrack (*edit);
            expect (pf::isModified (*edit));

            expect (pf::save (*edit).wasOk());
            expect (! pf::isModified (*edit));
            plugin = nullptr;
            edit = nullptr;

            auto opened = pf::open (engine, f);
            expect (opened.edit != nullptr);

            if (opened.edit != nullptr)
            {
                expectEquals (te::getAudioTracks (*opened.edit).size(), 5);
                expect (pf::save (*opened.edit).wasOk());
            }

            const auto text = f.loadFileAsString();
            expect (text.contains ("Fantasma") && text.contains ("U1RBVE8="));

            // Nessun file provvisorio lasciato in giro
            expectEquals (dir.getNumberOfChildFiles (juce::File::findFiles, "*Buono*"), 1);
        }

        beginTest ("Salvataggio fallito: errore, progetto ancora modificato, file vecchio intatto");
        {
            auto folder = dir.getChildFile ("sparita");
            folder.createDirectory();
            auto f = folder.getChildFile (juce::String ("Brano") + pf::extension);
            auto edit = pf::create (engine, f);
            settle();
            expect (pf::save (*edit).wasOk());

            // File protetto. Da amministratore il permesso non conta, quindi li' non si prova
            sonora::session::addTrack (*edit);
            const auto before = bytes (f);
            f.setReadOnly (true);

            if (! f.hasWriteAccess())
            {
                auto r = pf::save (*edit);
                expect (r.failed() && r.getErrorMessage().isNotEmpty());
                expect (pf::isModified (*edit));
                expect (bytes (f) == before);
            }
            else
            {
                logMessage ("   file protetto: saltato, l'utente puo' scrivere ovunque");
            }

            f.setReadOnly (false);

           #if ! JUCE_WINDOWS
            // Cartella protetta: non si crea nemmeno il file provvisorio
            folder.setReadOnly (true);

            if (! folder.hasWriteAccess())
            {
                expect (pf::save (*edit).failed());
                expect (pf::isModified (*edit));
                expect (bytes (f) == before);
            }

            folder.setReadOnly (false);
           #endif

            // La cartella non c'e' piu' (es. disco esterno staccato)
            auto moved = dir.getChildFile ("spostata");
            expect (folder.moveFileTo (moved));
            expect (pf::save (*edit).failed());
            expect (pf::isModified (*edit));
            expect (bytes (moved.getChildFile (f.getFileName())) == before);

            // Tornata la cartella, "Riprova" funziona
            expect (moved.moveFileTo (folder));
            expect (pf::save (*edit).wasOk());
            expect (! pf::isModified (*edit));
        }

        beginTest ("Una sostituzione impedita lascia sempre un progetto leggibile");
        {
            auto f = dir.getChildFile (juce::String ("Occupato") + pf::extension);
            auto edit = pf::create (engine, f);
            settle();
            expect (pf::save (*edit).wasOk());
            const auto before = bytes (f);
            sonora::session::addTrack (*edit);

            // Con il file aperto altrove Windows puo' rifiutare la sostituzione; Linux la permette
            juce::FileInputStream reader (f);
            expect (reader.openedOk());
            const auto result = pf::save (*edit);

            expect (pf::isModified (*edit) == result.failed());
            expect ((bytes (f) == before) == result.failed());

            auto opened = pf::open (engine, f);
            expect (opened.edit != nullptr);

            if (opened.edit != nullptr)
                expectEquals (te::getAudioTracks (*opened.edit).size(), result.wasOk() ? 5 : 4);
        }

        beginTest ("La copia non tocca l'originale, e una copia fallita non cambia niente");
        {
            auto f = dir.getChildFile (juce::String ("Originale") + pf::extension);
            auto copy = dir.getChildFile (juce::String ("Copia") + pf::extension);
            auto edit = pf::create (engine, f);
            settle();
            expect (pf::save (*edit).wasOk());
            const auto before = bytes (f);
            sonora::session::addTrack (*edit);

            expect (pf::saveCopy (*edit, dir.getChildFile ("non/esiste").getChildFile (copy.getFileName())).failed());
            expect (pf::saveCopy (*edit, copy).wasOk());
            expect (bytes (f) == before);
            expect (pf::isModified (*edit));
            expect (te::EditFileOperations (*edit).getEditFile() == f);

            auto opened = pf::open (engine, copy);
            expect (opened.edit != nullptr && te::getAudioTracks (*opened.edit).size() == 5);
        }

        beginTest ("Audio importato prima del primo salvataggio: alla riapertura la clip suona");
        {
            auto folder = dir.getChildFile ("mai salvato");
            expect (folder.createDirectory().wasOk());
            auto f = folder.getChildFile (juce::String ("Nuovo") + pf::extension);
            auto sample = folder.getChildFile ("campione.wav");
            writeWav (sample);

            {
                auto edit = pf::create (engine, f);
                expect (sonora::arrangement::createClipFromFile (*te::getAudioTracks (*edit)[0], te::BeatPosition(), sample) != nullptr);
                expect (pf::save (*edit).wasOk());
            }

            auto opened = pf::open (engine, f);
            expect (opened.edit != nullptr, opened.error);

            // Il file che la clip suona davvero, non solo quello scritto nel progetto
            if (opened.edit != nullptr)
                if (auto wave = dynamic_cast<te::WaveAudioClip*> (te::getAudioTracks (*opened.edit)[0]->getClips().getFirst()))
                    expectEquals (wave->getAudioFile().getFile().getFullPathName(), sample.getFullPathName());
                else
                    expect (false, "la clip non c'e'");
        }

        beginTest ("Una copia in un'altra cartella ritrova tutto l'audio");
        {
            const auto home = dir.getChildFile ("canzone/progetto");
            home.createDirectory();
            const auto loop = writeWav (dir.getChildFile ("canzone/audio/loop.wav"));
            const auto near = writeWav (dir.getChildFile ("altrove/campioni/vicino.wav"));
            const auto f = home.getChildFile (juce::String ("brano") + pf::extension);
            const auto copy = dir.getChildFile ("altrove").getChildFile (juce::String ("brano 2") + pf::extension);

            auto edit = pf::create (engine, f);
            sonora::session::ensureGrid (*edit);
            auto& track = *te::getAudioTracks (*edit)[0];
            auto clip = sonora::session::createClipFromFile (*sonora::session::getSlot (track, 0), loop);
            sonora::session::createClipFromFile (*sonora::session::getSlot (track, 1), near);
            expect (clip != nullptr && ! juce::File::isAbsolutePath (clip->state[te::IDs::source].toString()));

            // Una take, e un suono del campionatore con un percorso relativo
            juce::ValueTree takes (te::IDs::TAKES), take (te::IDs::TAKE);
            take.setProperty (te::IDs::source, clip->state[te::IDs::source], nullptr);
            takes.addChild (take, -1, nullptr);
            clip->state.addChild (takes, -1, nullptr);

            auto sampler = edit->getPluginCache().createNewPlugin (te::SamplerPlugin::xmlTypeName, {});
            track.pluginList.insertPlugin (sampler, 0, nullptr);
            dynamic_cast<te::SamplerPlugin*> (sampler.get())->addSound (loop.getRelativePathFrom (f), "loop", 0.0, 1.0, 0.0f);

            // La sorgente di un modulatore non e' un file: non va toccata
            juce::ValueTree assignment ("LFO");
            assignment.setProperty (te::IDs::source, "1234", nullptr);
            edit->state.getOrCreateChildWithName ("PROVA", nullptr).addChild (assignment, -1, nullptr);

            const auto expected = audioFiles (*edit);
            expectEquals (expected.size(), 4);
            expect (pf::save (*edit).wasOk());
            const auto before = bytes (f);
            expect (pf::saveCopy (*edit, copy).wasOk());
            expect (bytes (f) == before);
            expect (audioFiles (*edit) == expected);          // l'Edit aperto non cambia

            auto opened = pf::open (engine, copy);
            expect (opened.edit != nullptr);

            if (opened.edit != nullptr)
            {
                expect (audioFiles (*opened.edit) == expected);

                for (auto& a : audioFiles (*opened.edit))
                    expect (a.existsAsFile(), a.getFullPathName());

                expect (opened.edit->state.getChildWithName ("PROVA").getChild (0)[te::IDs::source].toString() == "1234");
                expect (opened.edit->getProjectItemRef() != edit->getProjectItemRef());
                opened.edit = nullptr;
            }

            // Portando altrove la cartella della copia, l'audio che contiene la segue
            expect (dir.getChildFile ("altrove").copyDirectoryTo (dir.getChildFile ("traslocata")));
            auto moved = pf::open (engine, dir.getChildFile ("traslocata").getChildFile (copy.getFileName()));
            expect (moved.edit != nullptr
                      && audioFiles (*moved.edit).contains (dir.getChildFile ("traslocata/campioni/vicino.wav")));

            // Anche un recupero finito in un'altra cartella
            const auto recoveryFolder = dir.getChildFile ("Recupero");
            {
                settle();
                sonora::recovery::Autosaver saver (*edit, recoveryFolder);
                sonora::session::addTrack (*edit);
                expect (saver.saveNow());
            }

            const auto fallback = dir.getChildFile ("riserva");
            fallback.createDirectory();
            auto orphans = sonora::recovery::findOrphans (recoveryFolder);
            expectEquals (orphans.size(), 1);
            expect (home.deleteRecursively());

            if (orphans.size() == 1)
            {
                juce::File restored;
                expect (sonora::recovery::restore (engine, orphans[0], fallback, restored).wasOk());
                auto recovered = pf::open (engine, restored);
                expect (recovered.edit != nullptr && audioFiles (*recovered.edit).contains (loop));
            }
        }

        beginTest ("Una traccia congelata resta congelata nella copia, e le due sono indipendenti");
        {
            const auto f = dir.getChildFile ("gelo").getChildFile (juce::String ("Gelo") + pf::extension);
            const auto copy = dir.getChildFile (juce::String ("Gelo 2") + pf::extension);
            f.getParentDirectory().createDirectory();
            auto edit = pf::create (engine, f);
            auto& track = *te::getAudioTracks (*edit)[0];
            sonora::arrangement::createClipFromFile (track, te::BeatPosition(), writeWav (f.getSiblingFile ("seno.wav")));
            edit->dispatchPendingUpdatesSynchronously();

            auto r = sonora::freeze::freeze (track);
            expect (r.wasOk(), r.getErrorMessage());
            expect (pf::save (*edit).wasOk());
            expect (pf::saveCopy (*edit, copy).wasOk());

            const auto frozenFile = te::TemporaryFileManager::getFreezeFileForTrack (track);
            const auto frozenAudio = bytes (frozenFile);
            sonora::freeze::unfreeze (track);

            auto opened = pf::open (engine, copy);
            expect (opened.edit != nullptr);

            if (opened.edit != nullptr)
            {
                auto& copied = *te::getAudioTracks (*opened.edit)[0];
                expect (sonora::freeze::isFrozen (copied));
                expect (! sonora::freeze::isFrozen (track));
                expect (bytes (te::TemporaryFileManager::getFreezeFileForTrack (copied)) == frozenAudio);
                opened.edit->getTempDirectory (false).deleteRecursively();
            }
        }

        dir.deleteRecursively();
    }
};

ProjectFileTests projectFileTests;

} // namespace
