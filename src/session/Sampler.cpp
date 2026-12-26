/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "Sampler.h"

namespace te = tracktion;

namespace sonora::sampler
{

namespace
{
    constexpr int defaultKeyNote = 60;

    bool isValid (te::SamplerPlugin& s, int index)      { return juce::isPositiveAndBelow (index, s.getNumSounds()); }

    bool coversWholeKeyboard (te::SamplerPlugin& s, int index)
    {
        return s.getMinKey (index) == 0 && s.getMaxKey (index) == 127;
    }

    /** Il primo tasto senza campioni da firstPadNote in su, poi sotto; -1 se sono tutti presi. */
    int firstFreeNote (te::SamplerPlugin& s)
    {
        juce::BigInteger used;

        for (int i = 0; i < s.getNumSounds(); ++i)
            used.setRange (s.getMinKey (i), s.getMaxKey (i) - s.getMinKey (i) + 1, true);

        for (int i = 0; i < 128; ++i)
            if (const int note = (firstPadNote + i) % 128; ! used[note])
                return note;

        return -1;
    }

    void setPad (te::SamplerPlugin& s, int index, int note)
    {
        s.setSoundParams (index, note, note, note);
        s.setSoundOpenEnded (index, true);
    }

    /** Relativo se il file sta nella cartella del progetto, cosi' la si puo' spostare intera. */
    juce::String pathFor (te::Edit& edit, const juce::File& file)
    {
        const auto project = te::EditFileOperations (edit).getEditFile();
        return project != juce::File() && file.isAChildOf (project.getParentDirectory()) ? file.getRelativePathFrom (project)
                                                                                        : file.getFullPathName();
    }

    /** Il tasto scritto nel file, se c'e'. */
    int keyNoteOf (const te::AudioFile& audio)
    {
        const int root = audio.getInfo().loopInfo.getRootNote();
        return root > 0 && root < 128 ? root : defaultKeyNote;
    }
}

std::vector<Sound> getSounds (te::SamplerPlugin& s)
{
    std::vector<Sound> result;

    for (auto v : s.state)
    {
        if (! v.hasType (te::IDs::SOUND))
            continue;

        const int i = (int) result.size();
        result.push_back ({ s.getSoundName (i), te::SourceFileReference::findFileFromString (s.edit, v[te::IDs::source].toString()),
                            s.getKeyNote (i), s.getMinKey (i), s.getMaxKey (i), s.getSoundGainDb (i), s.isSoundOpenEnded (i) });
    }

    return result;
}

bool isAudioFile (const juce::File& f)
{
    return f.hasFileExtension (te::soundFileExtensions);
}

Loaded add (te::SamplerPlugin& s, const juce::Array<juce::File>& files)
{
    Loaded result;
    juce::Array<juce::File> readable;

    for (auto& f : files)
    {
        if (isAudioFile (f) && te::AudioFile (s.edit.engine, f).isValid())
            readable.add (f);
        else
            result.unreadable.add (f.getFileName());
    }

    const bool wholeKeyboard = s.getNumSounds() == 0 && readable.size() == 1;

    // Il primo suonava ovunque: lasciandolo cosi' coprirebbe quelli nuovi
    if (! readable.isEmpty() && s.getNumSounds() == 1 && coversWholeKeyboard (s, 0))
        setPad (s, 0, firstPadNote);

    for (auto& f : readable)
    {
        const int index = s.getNumSounds();
        const int note = wholeKeyboard ? 0 : firstFreeNote (s);

        if (note < 0 || s.addSound (pathFor (s.edit, f), f.getFileNameWithoutExtension(), 0.0, 0.0, 0.0f).isNotEmpty())
        {
            result.full = true;
            break;
        }

        if (wholeKeyboard)
            s.setSoundParams (index, keyNoteOf (te::AudioFile (s.edit.engine, f)), 0, 127);
        else
            setPad (s, index, note);

        ++result.added;
    }

    s.flushPendingUpdates();
    return result;
}

bool replace (te::SamplerPlugin& s, int index, const juce::File& f)
{
    if (! isValid (s, index) || ! isAudioFile (f) || ! te::AudioFile (s.edit.engine, f).isValid())
        return false;

    s.setSoundMedia (index, pathFor (s.edit, f));
    s.setSoundName (index, f.getFileNameWithoutExtension());
    s.setSoundExcerpt (index, 0.0, 0.0);
    s.flushPendingUpdates();
    return true;
}

void remove (te::SamplerPlugin& s, int index)
{
    // SamplerPlugin::removeSound conta anche i figli che non sono campioni
    for (int child = 0, sound = 0; child < s.state.getNumChildren(); ++child)
    {
        if (s.state.getChild (child).hasType (te::IDs::SOUND) && sound++ == index)
        {
            s.state.removeChild (child, &s.edit.getUndoManager());
            break;
        }
    }

    s.flushPendingUpdates();
}

void setNotes (te::SamplerPlugin& s, int index, int keyNote, int lowNote, int highNote)
{
    if (isValid (s, index))
        s.setSoundParams (index, keyNote, lowNote, highNote);
}

void setGainDb (te::SamplerPlugin& s, int index, float db)
{
    if (isValid (s, index))
        s.setSoundGains (index, db, s.getSoundPan (index));
}

void setPlaysToEnd (te::SamplerPlugin& s, int index, bool b)
{
    if (isValid (s, index))
        s.setSoundOpenEnded (index, b);
}

} // namespace sonora::sampler
