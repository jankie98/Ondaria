/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "ProjectFile.h"
#include "Session.h"

namespace te = tracktion;

namespace sonora::projectfile
{

namespace
{
    // In fondo al nome della copia; in ordine alfabetico e' anche in ordine di tempo
    constexpr const char* backupTimeFormat = "%Y-%m-%d %H.%M.%S";

    juce::File backupFolder (const juce::File& project)    { return project.getSiblingFile ("Backup"); }

    void backUp (const juce::File& project)
    {
        if (! project.existsAsFile())
            return;

        const auto time = project.getLastModificationTime();
        const auto backups = getBackups (project);

        if (! backups.isEmpty() && std::abs ((time - backups[0].time).inMinutes()) < minBackupMinutes)
            return;

        const auto folder = backupFolder (project);
        const auto copy = folder.getChildFile (project.getFileNameWithoutExtension() + " "
                                                 + time.formatted (backupTimeFormat) + extension);

        if (copy.exists() || folder.createDirectory().failed() || ! project.copyFileTo (copy))
            return;

        copy.setLastModificationTime (time);

        for (int i = maxBackups - 1; i < backups.size(); ++i)
            backups[i].file.deleteFile();
    }

    juce::Result write (te::Edit& edit, const juce::File& file)
    {
        if (file == juce::File())
            return juce::Result::fail ("Il progetto non ha ancora un file.");

        // Il motore sta cambiando il progetto per un momento (es. durante un render)
        if (edit.isSaveInhibited())
            return juce::Result::fail (juce::String::fromUTF8 ("C'\xc3\xa8 un'operazione in corso: riprova quando \xc3\xa8 finita."));

        if (! file.getParentDirectory().isDirectory())
            return juce::Result::fail (juce::String::fromUTF8 ("La cartella non esiste pi\xc3\xb9: ")
                                         + file.getParentDirectory().getFullPathName());

        te::CustomControlSurface::saveAllSettings (edit.engine);
        edit.getParameterControlMappings().saveToEdit();

        backUp (file);

        // EditFileOperations::save cancella il file vecchio prima di rinominare quello nuovo.
        // writeToFile invece passa da juce::TemporaryFile, che lo sostituisce con una rename.
        if (! te::EditFileOperations (edit).writeToFile (file, false))
            return juce::Result::fail (file.hasWriteAccess()
                                         ? juce::String::fromUTF8 ("Scrittura non riuscita. Il disco potrebbe essere pieno o la cartella protetta: ")
                                             + file.getParentDirectory().getFullPathName()
                                         : "Non hai il permesso di scrivere in " + file.getFullPathName());

        edit.engine.getEngineBehaviour().editHasBeenSaved (edit, file);
        return juce::Result::ok();
    }
}

//==============================================================================
Opened open (te::Engine& engine, const juce::File& file)
{
    if (! file.existsAsFile())
        return { nullptr, "Il file non esiste: " + file.getFullPathName() };

    auto edit = session::loadEdit (engine, file);

    if (edit == nullptr)
        return { nullptr, juce::String::fromUTF8 ("Il file non si legge o \xc3\xa8 rovinato. Non \xc3\xa8 stato modificato: ")
                            + file.getFullPathName() };

    session::setUpFilePaths (*edit);
    return { std::move (edit), {} };
}

std::unique_ptr<te::Edit> create (te::Engine& engine, const juce::File& file)
{
    auto edit = te::createEmptyEdit (engine, file);
    edit->ensureNumberOfAudioTracks (4);

    int i = 0;

    for (auto t : te::getAudioTracks (*edit))
    {
        t->setName ("Traccia " + juce::String (++i));
        t->setColour (session::colourForIndex (i - 1));
    }

    session::setUpFilePaths (*edit);
    return edit;
}

std::unique_ptr<te::Edit> openOrCreate (te::Engine& engine, const juce::File& folder, const juce::String& name,
                                        juce::Array<juce::File>& unreadable)
{
    for (int i = 1;; ++i)
    {
        auto file = folder.getChildFile (i == 1 ? name + extension
                                                : name + " (" + juce::String (i) + ")" + extension);

        if (! file.exists())
            return create (engine, file);

        if (auto opened = open (engine, file); opened.edit != nullptr)
            return std::move (opened.edit);

        unreadable.add (file);
    }
}

//==============================================================================
bool isModified (te::Edit& edit)
{
    edit.getUndoManager().dispatchPendingMessages();
    return edit.hasChangedSinceSaved();
}

juce::Result save (te::Edit& edit)
{
    te::EditFileOperations ops (edit);
    auto result = write (edit, ops.getEditFile());

    if (result.wasOk())
    {
        ops.deleteTempVersion();
        edit.resetChangedStatus();
    }

    return result;
}

juce::Result saveCopy (te::Edit& edit, const juce::File& file)
{
    return write (edit, file);
}

//==============================================================================
juce::Array<Backup> getBackups (const juce::File& project)
{
    juce::Array<Backup> found;
    const auto prefix = project.getFileNameWithoutExtension() + " ";
    const int timeLength = juce::Time().formatted (backupTimeFormat).length();

    for (auto& f : backupFolder (project).findChildFiles (juce::File::findFiles, false, juce::String ("*") + extension))
    {
        // "Brano 2 <data>" non e' una copia di "Brano"
        const auto name = f.getFileNameWithoutExtension();
        const auto date = name.substring (prefix.length());

        if (name.startsWith (prefix) && date.length() == timeLength && date.containsOnly ("0123456789-. "))
            found.add ({ f, f.getLastModificationTime() });
    }

    std::sort (found.begin(), found.end(), [] (const Backup& a, const Backup& b) { return a.time > b.time; });
    return found;
}

juce::Result restoreBackup (const juce::File& project, const Backup& backup, juce::File& restored)
{
    const auto target = project.getParentDirectory()
                          .getNonexistentChildFile (project.getFileNameWithoutExtension() + " (versione del "
                                                      + backup.time.formatted (backupTimeFormat) + ")", extension);

    if (! backup.file.copyFileTo (target))
        return juce::Result::fail ("Non riesco a copiare " + backup.file.getFullPathName()
                                     + " in " + target.getParentDirectory().getFullPathName());

    restored = target;
    return juce::Result::ok();
}

} // namespace sonora::projectfile
