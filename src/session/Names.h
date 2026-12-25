/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

/**
    I nomi in italiano dei device integrati del motore e delle loro manopole.

    Cambia solo quello che si legge: tipi, identificativi dei parametri, preset e progetti
    salvati restano gli stessi. I plugin esterni tengono i loro nomi.
*/
namespace sonora::names
{
    /** Traduce i testi del motore. Va chiamata prima di creare device: i parametri
        prendono il nome quando nascono. */
    void install();

    /** Il nome di un device da mostrare. */
    juce::String of (const tracktion::Plugin&);

    /** Un nome letto male, con le lettere accentate spezzate in due (succede con alcuni
        plugin LV2), torna com'era. Gli altri restano uguali. */
    juce::String repaired (const juce::String&);
}
