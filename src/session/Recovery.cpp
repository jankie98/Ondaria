/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "Recovery.h"
#include "ProjectFile.h"

namespace te = tracktion;

namespace sonora::recovery
{

namespace
{
    const juce::Identifier originalFileID ("ondariaFileOriginale");

    // Il nome e' diverso per ogni utente: JUCE da' per preso anche un lock il cui file, creato
    // da un altro utente, non si puo' aprire.
    juce::String lockName (int seat)
    {
        const auto user = juce::SystemStats::getLogonName()
                            + juce::File::getSpecialLocation (juce::File::userHomeDirectory).getFullPathName();
        return "ondaria-recupero-" + juce::String::toHexString (user.hashCode64()) + "-" + juce::String (seat);
    }

    // Ogni processo occupa un posto numerato finche' vive, anche se finisce in crash: il numero
    // apre il nome dei suoi file di recupero, e dice agli altri processi se sono ancora in uso.
    // I posti si riusano, cosi' i file di lock del sistema non si accumulano.
    struct Seat
    {
        Seat()
        {
            for (int i = 0; i < 64 && lock == nullptr; ++i)
            {
                auto candidate = std::make_unique<juce::InterProcessLock> (lockName (i));

                if (candidate->enter (0))
                {
                    number = i;
                    lock = std::move (candidate);
                }
            }
        }

        int number = -1;    // -1: il sistema non da' lock, si va avanti senza
        std::unique_ptr<juce::InterProcessLock> lock;
    };

    const Seat& mySeat()
    {
        static const Seat seat;
        return seat;
    }

    // Il proprio posto non si prova a prendere: su Linux riaprirne il file lo libererebbe
    bool isSeatFree (int number)
    {
        if (number < 0 || number == mySeat().number)
            return true;

        juce::InterProcessLock lock (lockName (number));
        return lock.enter (0);
    }

    // I progetti aperti in questo processo
    juce::StringArray& liveSessions()
    {
        static juce::StringArray ids;
        return ids;
    }

    std::unique_ptr<juce::XmlElement> parse (const juce::File& f)
    {
        return juce::XmlDocument (f).getDocumentElementIfTagMatches (te::IDs::EDIT.toString());
    }
}

juce::File getDefaultFolder (te::Engine& engine)
{
    return engine.getPropertyStorage().getAppPrefsFolder().getChildFile ("Recupero");
}

//==============================================================================
Autosaver::Autosaver (te::Edit& e, const juce::File& folder)
    : edit (e), id (juce::String (mySeat().number) + "_" + juce::Uuid().toString()),
      file (folder.getChildFile (id + projectfile::extension))
{
    liveSessions().add (id);
}

Autosaver::~Autosaver()
{
    waitForWrite();
    liveSessions().removeString (id);
}

void Autosaver::tick()
{
    const auto now = juce::Time::getMillisecondCounter();

    if (now - lastAttempt < (juce::uint32) intervalMs)
        return;

    lastAttempt = now;
    saveNow();
}

bool Autosaver::saveNow()
{
    // Una scrittura ancora in corso (disco lento): si riprova al prossimo giro
    if (edit.isSaveInhibited() || pool.getNumJobs() > 0
         || ! projectfile::isModified (edit) || edit.getTimeOfLastChange() == lastChangeWritten)
        return false;

    lastChangeWritten = edit.getTimeOfLastChange();

    if (! edit.getTransport().isPlaying())
        edit.flushState();

    auto state = edit.state.createCopy();
    state.setProperty (originalFileID, te::EditFileOperations (edit).getEditFile().getFullPathName(), nullptr);

    pool.addJob ([this, state]
    {
        auto xml = state.createXml();
        const bool ok = file.getParentDirectory().createDirectory().wasOk() && xml != nullptr && xml->writeTo (file);

        if (ok)
            failureTold = false;

        failed = ! ok;
    });

    return true;
}

void Autosaver::waitForWrite()
{
    // removeAllJobs butterebbe via una scrittura non ancora cominciata
    while (pool.getNumJobs() > 0)
        juce::Thread::sleep (1);
}

void Autosaver::clear()
{
    pool.removeAllJobs (false, -1);
    file.deleteFile();
    failed = false;
    lastChangeWritten = {};
    lastAttempt = juce::Time::getMillisecondCounter();
}

bool Autosaver::takeFailure()
{
    if (pool.getNumJobs() > 0 || ! failed.exchange (false))
        return false;

    // Si riprova anche senza altre modifiche: il lavoro non e' ancora al sicuro
    lastChangeWritten = {};
    return ! std::exchange (failureTold, true);
}

//==============================================================================
juce::Array<Orphan> findOrphans (const juce::File& folder)
{
    juce::Array<Orphan> found;

    for (auto& f : folder.findChildFiles (juce::File::findFiles, false, juce::String ("*") + projectfile::extension))
    {
        const auto id = f.getFileNameWithoutExtension();

        if (liveSessions().contains (id) || ! isSeatFree (id.getIntValue()))
            continue;

        auto xml = parse (f);

        if (xml == nullptr)
            continue;

        const auto path = xml->getStringAttribute (originalFileID);

        if (juce::File::isAbsolutePath (path))
            found.add ({ f, juce::File (path), f.getLastModificationTime() });
    }

    std::sort (found.begin(), found.end(), [] (const Orphan& a, const Orphan& b) { return a.time > b.time; });
    return found;
}

juce::Result restore (te::Engine& engine, const Orphan& orphan, const juce::File& fallbackFolder, juce::File& restored)
{
    auto state = projectfile::readState (engine, orphan.file);

    if (! state.isValid())
        return juce::Result::fail ("Il file di recupero non si legge: " + orphan.file.getFullPathName());

    state.removeProperty (originalFileID, nullptr);
    const auto name = orphan.original.getFileNameWithoutExtension() + " (recuperato)";

    for (auto& folder : { orphan.original.getParentDirectory(), fallbackFolder })
    {
        if (! folder.isDirectory())
            continue;

        auto target = folder.getNonexistentChildFile (name, projectfile::extension);

        if (projectfile::writeAsNewProject (state.createCopy(), orphan.original, target).wasOk())
        {
            restored = target;
            orphan.file.deleteFile();
            return juce::Result::ok();
        }
    }

    return juce::Result::fail ("Non riesco a scrivere il progetto recuperato in "
                                 + orphan.original.getParentDirectory().getFullPathName());
}

} // namespace sonora::recovery
