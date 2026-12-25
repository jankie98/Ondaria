/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

#include "Theme.h"

namespace sonora
{

/** Le note di una clip in miniatura, per l'arrangement e gli slot della session.
    detailed: note alte quanto lo spazio permette e chiare secondo la velocity. */
inline void drawNotePreview (juce::Graphics& g, tracktion::MidiClip& clip, juce::Rectangle<float> area, juce::Colour colour, bool detailed)
{
    auto& notes = clip.getSequence().getNotes();
    int lowest = 127, highest = 0;

    for (auto n : notes)
    {
        lowest = juce::jmin (lowest, n->getNoteNumber());
        highest = juce::jmax (highest, n->getNoteNumber());
    }

    if (lowest > highest)
        return;

    const int range = juce::jmax (12, highest - lowest + 1);
    const double length = juce::jmax (0.001, clip.getLengthInBeats().inBeats()), offset = clip.getOffsetInBeats().inBeats();
    const float height = detailed ? juce::jlimit (2.0f, 6.0f, area.getHeight() / (float) range) : 2.0f;

    for (auto n : notes)
    {
        const double start = (n->getStartBeat().inBeats() - offset) / length;
        const double end = (n->getEndBeat().inBeats() - offset) / length;

        if (end <= 0.0 || start >= 1.0)
            continue;

        const float x1 = area.getX() + area.getWidth() * (float) juce::jmax (0.0, start);
        const float x2 = area.getX() + area.getWidth() * (float) juce::jmin (1.0, end);
        const float y = area.getBottom() - area.getHeight() * (float) (n->getNoteNumber() - lowest + 1) / (float) range;

        g.setColour (detailed ? colour.withMultipliedAlpha (0.45f + 0.55f * (float) n->getVelocity() / 127.0f) : colour);

        if (detailed)
            g.fillRoundedRectangle (x1, y, juce::jmax (2.0f, x2 - x1 - 1.0f), height, 1.0f);
        else
            g.fillRect (x1, y, juce::jmax (1.5f, x2 - x1), height);
    }
}

} // namespace sonora
