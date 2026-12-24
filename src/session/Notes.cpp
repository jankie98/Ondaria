/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "Notes.h"

namespace te = tracktion;
using namespace tracktion::literals;

namespace sonora::notes
{

namespace
{
    juce::UndoManager* um (te::MidiClip& c)     { return &c.edit.getUndoManager(); }
}

te::BeatPosition snapDown (te::BeatPosition p, te::BeatDuration grid)
{
    if (grid <= 0_bd)
        return p;

    return te::BeatPosition::fromBeats (std::floor (p.inBeats() / grid.inBeats() + 1.0e-6) * grid.inBeats());
}

te::BeatPosition snapNearest (te::BeatPosition p, te::BeatDuration grid)
{
    if (grid <= 0_bd)
        return p;

    return te::BeatPosition::fromBeats (std::round (p.inBeats() / grid.inBeats()) * grid.inBeats());
}

te::BeatDuration getClipLength (te::MidiClip& c)
{
    if (c.isLooping())
        return c.getLoopLengthBeats();

    return te::toDuration (getClipStart (c)) + c.getLengthInBeats();
}

te::BeatPosition getClipStart (te::MidiClip& c)
{
    return c.isLooping() ? 0_bp : te::toPosition (c.getOffsetInBeats());
}

void setClipLengthInBars (te::MidiClip& c, int bars)
{
    auto& ts = c.edit.tempoSequence;
    const auto beatsPerBar = (double) ts.getTimeSigAt (c.getPosition().getStart()).numerator.get();
    const auto length = te::BeatDuration::fromBeats (beatsPerBar * juce::jmax (1, bars));

    const auto startBeat = c.getStartBeat();
    c.setEnd (ts.toTime (startBeat + length), true);

    // Accorciata da sinistra: un loop da zero farebbe tornare le note nascoste
    if (getClipStart (c) > 0_bp)
        return;

    c.setLoopRangeBeats ({ 0_bp, length });
}

te::MidiNote* addNote (te::MidiClip& c, int pitch, te::BeatPosition start, te::BeatDuration length, int velocity)
{
    const auto clipLength = getClipLength (c);

    if (start < 0_bp || start >= te::toPosition (clipLength) || ! juce::isPositiveAndBelow (pitch, 128))
        return nullptr;

    length = juce::jmin (length, clipLength - te::toDuration (start));
    return c.getSequence().addNote (pitch, start, length, juce::jlimit (1, 127, velocity), 0, um (c));
}

te::MidiNote* findNote (te::MidiClip& c, int pitch, te::BeatPosition beat)
{
    // Dall'ultima: tra note sovrapposte vince quella disegnata sopra.
    auto& list = c.getSequence().getNotes();

    for (int i = list.size(); --i >= 0;)
    {
        auto n = list.getUnchecked (i);

        if (n->getNoteNumber() == pitch && beat >= n->getStartBeat() && beat < n->getEndBeat())
            return n;
    }

    return nullptr;
}

void moveNote (te::MidiClip& c, te::MidiNote& n, te::BeatPosition newStart, int newPitch)
{
    const auto clipLength = te::toPosition (getClipLength (c));
    const auto maxStart = clipLength - n.getLengthBeats();
    newStart = juce::jlimit (0_bp, juce::jmax (0_bp, maxStart), newStart);
    newPitch = juce::jlimit (0, 127, newPitch);

    if (newStart != n.getStartBeat())
        n.setStartAndLength (newStart, n.getLengthBeats(), um (c));

    if (newPitch != n.getNoteNumber())
        n.setNoteNumber (newPitch, um (c));
}

void resizeNote (te::MidiClip& c, te::MidiNote& n, te::BeatDuration newLength, te::BeatDuration minLength)
{
    const auto available = te::toPosition (getClipLength (c)) - n.getStartBeat();
    newLength = juce::jlimit (minLength, juce::jmax (minLength, available), newLength);

    if (newLength != n.getLengthBeats())
        n.setStartAndLength (n.getStartBeat(), newLength, um (c));
}

void setVelocity (te::MidiClip& c, te::MidiNote& n, int velocity)
{
    velocity = juce::jlimit (1, 127, velocity);

    if (velocity != n.getVelocity())
        n.setVelocity (velocity, um (c));
}

void deleteNote (te::MidiClip& c, te::MidiNote& n)
{
    c.getSequence().removeNote (n, um (c));
}

void quantise (te::MidiClip& c, te::BeatDuration grid)
{
    for (auto n : c.getSequence().getNotes())
        moveNote (c, *n, snapNearest (n->getStartBeat(), grid), n->getNoteNumber());
}

//==============================================================================
void moveNotes (te::MidiClip& c, const std::vector<te::MidiNote*>& group, te::BeatDuration shift, int semitones)
{
    const auto end = te::toPosition (getClipLength (c));

    for (auto n : group)
    {
        // Una nota gia' fuori dalla clip non trascina dentro le altre
        shift = juce::jmin (shift, juce::jmax (0_bd, end - n->getEndBeat()));
        shift = juce::jmax (shift, -te::toDuration (n->getStartBeat()));
        semitones = juce::jlimit (-n->getNoteNumber(), 127 - n->getNoteNumber(), semitones);
    }

    for (auto n : group)
    {
        if (shift != 0_bd)
            n->setStartAndLength (n->getStartBeat() + shift, n->getLengthBeats(), um (c));

        if (semitones != 0)
            n->setNoteNumber (n->getNoteNumber() + semitones, um (c));
    }
}

Phrase copyNotes (te::MidiClip& c, const std::vector<te::MidiNote*>& group, te::BeatDuration grid)
{
    Phrase phrase;

    if (group.empty())
        return phrase;

    double first = group.front()->getStartBeat().inBeats(), last = first;

    for (auto n : group)
    {
        first = juce::jmin (first, n->getStartBeat().inBeats());
        last = juce::jmax (last, n->getEndBeat().inBeats());
    }

    // Il tratto piu' piccolo che le contiene tutte partendo da un suo multiplo
    const double bar = (double) c.edit.tempoSequence.getTimeSigAt (c.getPosition().getStart()).numerator.get();
    const double step = grid.inBeats() > 0.0 ? grid.inBeats() : 0.25;
    double origin = std::floor (first / step + 1.0e-6) * step;
    double span = std::ceil ((last - origin) / step - 1.0e-6) * step;

    for (double s : { step, 1.0, 2.0, bar, 2.0 * bar, 4.0 * bar, 8.0 * bar })
    {
        const double o = std::floor (first / s + 1.0e-6) * s;

        if (s <= juce::jmax (step, 2.0 * (last - first)) && o + s >= last - 1.0e-6)
        {
            origin = o;
            span = s;
            break;
        }
    }

    phrase.origin = te::BeatPosition::fromBeats (origin);
    phrase.span = te::BeatDuration::fromBeats (span);

    for (auto n : group)
        phrase.notes.push_back ({ n->getNoteNumber(), n->getVelocity(), n->getStartBeat() - phrase.origin, n->getLengthBeats() });

    return phrase;
}

std::vector<te::MidiNote*> pasteNotes (te::MidiClip& c, const Phrase& phrase, te::BeatPosition at, int* skipped)
{
    std::vector<te::MidiNote*> added;

    for (auto& n : phrase.notes)
    {
        // Sopra una nota uguale: la nuova prende il suo posto, non se ne sentono due
        for (auto old : juce::Array<te::MidiNote*> (c.getSequence().getNotes()))
            if (old->getNoteNumber() == n.pitch && std::abs ((old->getStartBeat() - (at + n.start)).inBeats()) < 1.0e-3
                 && std::find (added.begin(), added.end(), old) == added.end())
                deleteNote (c, *old);

        if (auto note = addNote (c, n.pitch, at + n.start, n.length, n.velocity))
            added.push_back (note);
        else if (skipped != nullptr)
            ++*skipped;
    }

    return added;
}

//==============================================================================
juce::String noteName (int pitch)
{
    return juce::MidiMessage::getMidiNoteName (pitch, true, true, 3);
}

} // namespace sonora::notes
