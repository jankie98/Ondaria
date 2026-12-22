/*
    Sonora - test di copie precedenti e recupero dopo una chiusura improvvisa.

    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include <tracktion_engine/tracktion_engine.h>

#include "session/ProjectFile.h"
#include "session/Recovery.h"
#include "session/Session.h"
#include "session/Tasks.h"

namespace te = tracktion;

namespace
{

namespace pf = sonora::projectfile;
namespace rec = sonora::recovery;

struct RecoveryTests final : public juce::UnitTest
{
    RecoveryTests() : UnitTest ("Recupero", "Sonora") {}

    static void settle()    { juce::MessageManager::getInstance()->runDispatchLoopUntil (400); }
    static int numTracks (te::Edit& e)    { return te::getAudioTracks (e).size(); }

    void runTest() override
    {
        te::Engine engine ("SonoraRecoveryTests", std::make_unique<sonora::tasks::HeadlessUIBehaviour>(), nullptr);

        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("sonora-recovery-test");
        dir.deleteRecursively();
        dir.createDirectory();
        const auto folder = dir.getChildFile ("Recupero");

        beginTest ("Copie precedenti: a ogni salvataggio resta la versione di prima");
        {
            auto f = dir.getChildFile (juce::String ("Brano") + pf::extension);
            auto edit = pf::create (engine, f);
            settle();
            expect (pf::save (*edit).wasOk());
            expectEquals (pf::getBackups (f).size(), 0);

            // Versioni a dieci minuti l'una dall'altra
            const auto start = juce::Time::getCurrentTime() - juce::RelativeTime::hours (10);
            const int numSaves = pf::maxBackups + 3;

            for (int i = 0; i < numSaves; ++i)
            {
                expect (f.setLastModificationTime (start + juce::RelativeTime::minutes (10 * i)));
                expect (pf::save (*edit).wasOk());
            }

            auto backups = pf::getBackups (f);
            expectEquals (backups.size(), pf::maxBackups);

            // Dalla piu' recente; le piu' vecchie sono state tolte
            for (int i = 0; i < backups.size(); ++i)
                expect (std::abs ((backups[i].time - (start + juce::RelativeTime::minutes (10 * (numSaves - 1 - i)))).inSeconds()) < 2.0);

            // Salvataggi ravvicinati non consumano lo spazio delle copie
            const auto newest = backups[0].file;
            expect (f.setLastModificationTime (backups[0].time + juce::RelativeTime::seconds (30)));
            expect (pf::save (*edit).wasOk());
            expect (pf::getBackups (f)[0].file == newest);

            // Un progetto dal nome simile ha le sue copie
            auto other = dir.getChildFile (juce::String ("Brano 2") + pf::extension);
            expect (pf::saveCopy (*edit, other).wasOk());
            expectEquals (pf::getBackups (other).size(), 0);
            expectEquals (pf::getBackups (f).size(), pf::maxBackups);
        }

        beginTest ("Una copia si riapre come progetto nuovo, accanto all'originale");
        {
            auto f = dir.getChildFile (juce::String ("Versioni") + pf::extension);
            auto edit = pf::create (engine, f);
            settle();
            expect (pf::save (*edit).wasOk());
            sonora::session::addTrack (*edit);
            expect (pf::save (*edit).wasOk());

            auto backups = pf::getBackups (f);
            expectEquals (backups.size(), 1);

            juce::File restored;
            expect (pf::restoreBackup (engine, f, backups[0], restored).wasOk());
            expect (restored != f && restored.getParentDirectory() == f.getParentDirectory());

            auto old = pf::open (engine, restored);
            auto current = pf::open (engine, f);
            expect (old.edit != nullptr && numTracks (*old.edit) == 4);
            expect (current.edit != nullptr && numTracks (*current.edit) == 5);
            expect (backups[0].file.existsAsFile());
        }

        beginTest ("Chiusura improvvisa: il lavoro non salvato si recupera, l'originale non cambia");
        {
            auto f = dir.getChildFile (juce::String ("Crash") + pf::extension);
            auto edit = pf::create (engine, f);
            settle();
            expect (pf::save (*edit).wasOk());

            auto saver = std::make_unique<rec::Autosaver> (*edit, folder);
            expect (! saver->saveNow());                      // niente da salvare
            sonora::session::addTrack (*edit);
            expect (saver->saveNow());
            saver->waitForWrite();
            expect (saver->getFile().existsAsFile());
            expect (! saver->saveNow());                      // niente di nuovo
            expect (pf::isModified (*edit));                  // per l'utente resta da salvare
            expectEquals (rec::findOrphans (folder).size(), 0);   // e' in uso

            // Come se il processo fosse finito qui
            saver = nullptr;
            edit = nullptr;

            auto orphans = rec::findOrphans (folder);
            expectEquals (orphans.size(), 1);

            if (orphans.size() == 1)
            {
                expect (orphans[0].original == f);
                juce::File restored;
                expect (rec::restore (engine, orphans[0], dir, restored).wasOk());
                expectEquals (restored.getFileName(), juce::String ("Crash (recuperato)") + pf::extension);
                expect (! restored.loadFileAsString().contains ("ondariaFileOriginale"));

                auto recovered = pf::open (engine, restored);
                auto original = pf::open (engine, f);
                expect (recovered.edit != nullptr && numTracks (*recovered.edit) == 5);
                expect (original.edit != nullptr && numTracks (*original.edit) == 4);
            }

            expectEquals (rec::findOrphans (folder).size(), 0);
        }

        beginTest ("Dopo un salvataggio non resta niente da recuperare");
        {
            auto edit = pf::create (engine, dir.getChildFile (juce::String ("Pulito") + pf::extension));
            settle();
            rec::Autosaver saver (*edit, folder);
            sonora::session::addTrack (*edit);
            expect (saver.saveNow());
            saver.clear();                                    // anche con la scrittura ancora in corso
            expect (! saver.getFile().exists());
            expect (saver.saveNow());                         // ancora modificato: si riparte
            saver.clear();
        }

        beginTest ("Se la cartella del progetto e' sparita il recupero va in quella di riserva");
        {
            auto gone = dir.getChildFile ("disco esterno");
            gone.createDirectory();
            auto edit = pf::create (engine, gone.getChildFile (juce::String ("Lontano") + pf::extension));
            settle();

            {
                rec::Autosaver saver (*edit, folder);
                sonora::session::addTrack (*edit);
                expect (saver.saveNow());
            }

            gone.deleteRecursively();

            // Un file di recupero rovinato non blocca gli altri e non viene cancellato
            auto broken = folder.getChildFile (juce::String ("rovinato") + pf::extension);
            expect (broken.replaceWithText ("<EDIT rovin"));

            auto orphans = rec::findOrphans (folder);
            expectEquals (orphans.size(), 1);
            juce::File restored;

            if (orphans.size() == 1)
                expect (rec::restore (engine, orphans[0], dir, restored).wasOk());

            expect (restored.getParentDirectory() == dir);
            expect (broken.existsAsFile());
        }

        beginTest ("Recupero non scrivibile: lo dice una volta sola e continua a provare");
        {
            auto blocked = dir.getChildFile ("bloccata");
            expect (blocked.replaceWithText ("un file al posto della cartella"));
            auto edit = pf::create (engine, dir.getChildFile (juce::String ("Senza posto") + pf::extension));
            settle();
            rec::Autosaver saver (*edit, blocked);
            sonora::session::addTrack (*edit);

            expect (saver.saveNow());
            saver.waitForWrite();
            expect (saver.takeFailure());
            expect (saver.saveNow());
            saver.waitForWrite();
            expect (! saver.takeFailure());

            expect (blocked.deleteFile());
            expect (saver.saveNow());
            saver.waitForWrite();
            expect (! saver.takeFailure() && saver.getFile().existsAsFile());
        }

        dir.deleteRecursively();
    }
};

RecoveryTests recoveryTests;

} // namespace
