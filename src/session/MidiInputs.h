/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

/** Quali ingressi MIDI ascolta il motore. */
namespace sonora::midiinputs
{
    /** Accende tutti gli ingressi tranne quelli in off (per nome), e li fa sentire sempre.

        Resta spento anche "All MIDI Ins" di Tracktion, che ripete quello che arriva da ogni
        tastiera: le tracce le ascoltano gia' una per una, e ogni nota suonerebbe due volte. */
    void enable (tracktion::DeviceManager&, const juce::StringArray& off);
}
