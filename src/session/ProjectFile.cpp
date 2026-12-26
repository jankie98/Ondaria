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

    juce::Result cannotWrite (const juce::File& file)
    {
        return juce::Result::fail (file.hasWriteAccess()
                                     ? juce::String::fromUTF8 ("Scrittura non riuscita. Il disco potrebbe essere pieno o la cartella protetta: ")
                                         + file.getParentDirectory().getFullPathName()
                                     : "Non hai il permesso di scrivere in " + file.getFullPathName());
    }

    /** I controlli e i preparativi prima di scrivere un progetto aperto. */
    juce::Result prepare (te::Edit& edit, const juce::File& file)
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
        return juce::Result::ok();
    }

    // Qui stanno i nodi la cui proprieta' "source" e' un file audio. Altrove (es. nei
    // modulatori) lo stesso nome indica un altro oggetto del progetto.
    bool holdsAudioPath (const juce::ValueTree& v)
    {
        return te::Clip::isClipState (v) || v.hasType (te::IDs::SOUND) || v.hasType ("LOOPLAYER") || v.getParent().hasType (te::IDs::TAKES);
    }

    void movePaths (juce::ValueTree v, const juce::File& from, const juce::File& to)
    {
        if (const auto path = v[te::IDs::source].toString(); path.isNotEmpty() && holdsAudioPath (v)
              && ! te::ProjectItemRef (path).isProjectItemID())
        {
            // Relativo solo se l'audio sta nella cartella del progetto nuovo, cosi' la si puo' spostare intera.
            // Vale anche per i file che mancano: resta scritto dove cercarli
            const auto audio = session::resolveProjectPath (from, path);
            v.setProperty (te::IDs::source, audio.isAChildOf (to.getParentDirectory()) ? audio.getRelativePathFrom (to)
                                                                                      : audio.getFullPathName(), nullptr);
        }

        for (auto child : v)
            movePaths (child, from, to);
    }

    juce::File temporaryFolder (te::Engine& engine, te::ProjectItemID id)
    {
        // Come Edit::getTempDirectory
        return engine.getTemporaryFileManager().getTempDirectory().getChildFile ("edit_" + id.toStringSuitableForFilename());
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
    const auto file = ops.getEditFile();

    if (auto r = prepare (edit, file); r.failed())
        return r;

    // EditFileOperations::save cancella il file vecchio prima di rinominare quello nuovo.
    // writeToFile invece passa da juce::TemporaryFile, che lo sostituisce con una rename.
    if (! ops.writeToFile (file, false))
        return cannotWrite (file);

    edit.engine.getEngineBehaviour().editHasBeenSaved (edit, file);
    ops.deleteTempVersion();
    edit.resetChangedStatus();
    return juce::Result::ok();
}

juce::Result saveCopy (te::Edit& edit, const juce::File& file)
{
    if (auto r = prepare (edit, file); r.failed())
        return r;

    edit.flushState();
    te::ProjectItemID id;

    if (auto r = writeAsNewProject (edit.state.createCopy(), te::EditFileOperations (edit).getEditFile(), file, &id); r.failed())
        return r;

    // Se un file non si copia, all'apertura quella traccia torna semplicemente non congelata
    const auto folder = temporaryFolder (edit.engine, id);

    for (auto t : te::getAudioTracks (edit))
        if (const auto frozen = te::TemporaryFileManager::getFreezeFileForTrack (*t); frozen.existsAsFile())
            if (folder.createDirectory().wasOk())
                frozen.copyFileTo (folder.getChildFile (frozen.getFileName()));

    edit.engine.getEngineBehaviour().editHasBeenSaved (edit, file);
    return juce::Result::ok();
}

juce::Result writeAsNewProject (juce::ValueTree state, const juce::File& from, const juce::File& to, te::ProjectItemID* id)
{
    const auto newID = te::ProjectItemID::createNewID ({});
    state.setProperty (te::IDs::projectID, newID.toString(), nullptr);

    // Nella stessa cartella i percorsi valgono gia'
    if (from.getParentDirectory() != to.getParentDirectory())
        movePaths (state, from, to);

    // XmlElement::writeTo sostituisce il file con una rename, come save
    auto xml = state.createXml();

    if (xml == nullptr || to.isDirectory() || ! to.hasWriteAccess() || ! xml->writeTo (to))
        return cannotWrite (to);

    if (id != nullptr)
        *id = newID;

    return juce::Result::ok();
}

juce::ValueTree readState (te::Engine& engine, const juce::File& file)
{
    // Per un file vuoto il motore darebbe un progetto nuovo
    if (file.getSize() == 0)
        return {};

    auto state = te::loadEditFromFile (engine, file, te::ProjectItemID::createNewID ({}));
    return state.hasType (te::IDs::EDIT) ? state : juce::ValueTree();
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

juce::Result restoreBackup (te::Engine& engine, const juce::File& project, const Backup& backup, juce::File& restored)
{
    const auto target = project.getParentDirectory()
                          .getNonexistentChildFile (project.getFileNameWithoutExtension() + " (versione del "
                                                      + backup.time.formatted (backupTimeFormat) + ")", extension);

    auto state = readState (engine, backup.file);

    if (! state.isValid())
        return juce::Result::fail ("La copia non si legge: " + backup.file.getFullPathName());

    // I percorsi nella copia valgono per il progetto, non per la cartella "Backup"
    if (auto r = writeAsNewProject (state, project, target); r.failed())
        return r;

    restored = target;
    return juce::Result::ok();
}

} // namespace sonora::projectfile
