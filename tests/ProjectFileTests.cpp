/*
    Sonora - test di apertura e salvataggio dei progetti.

    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include <tracktion_engine/tracktion_engine.h>

#include "session/ProjectFile.h"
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

        dir.deleteRecursively();
    }
};

ProjectFileTests projectFileTests;

} // namespace
