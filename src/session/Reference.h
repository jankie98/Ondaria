/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

/** Sessioni di riferimento: progetti sempre uguali per provare stabilita', carico,
    salvataggio e rendering. L'audio e' tutto sintetico, generato qui, quindi si puo'
    distribuire e ogni computer sente le stesse cose.

    Ci sono solo i device che Ondaria ha gia'. Accordatore, de-esser, gate, amplificatore,
    cabinet e limiter arriveranno con il Guitar Studio e andranno aggiunti qui.
*/
namespace sonora::reference
{
    enum class Kind { acoustic, electric };

    juce::String nameOf (Kind);

    inline constexpr double tempo = 100.0;
    inline constexpr int lengthInBars = 16;

    /** Riempie un progetto vuoto: tracce, clip, effetti, mandate, automazioni e il loop su
        tutto il brano. L'audio va in "Riferimento/", accanto al file del progetto. */
    juce::Result build (tracktion::Edit&, Kind);
}
