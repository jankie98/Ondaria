/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

/**
    I campioni del Campionatore: caricarli, sostituirli e dividerli sui tasti.

    I file restano dove sono, come per le clip audio: il progetto ne tiene il percorso.
    Le funzioni che modificano qualcosa vanno chiamate dentro una transazione dell'undo.
*/
namespace sonora::sampler
{
    constexpr int maxSounds = 64;               ///< il limite del motore
    constexpr int firstPadNote = 36;            ///< il tasto del primo campione di una batteria

    struct Sound
    {
        juce::String name;
        juce::File file;
        int keyNote = 60;                       ///< il tasto che lo suona alla sua altezza
        int lowNote = 0, highNote = 127;
        float gainDb = 0.0f;
        bool playsToEnd = false;                ///< suona fino in fondo anche se il tasto si lascia prima
    };

    std::vector<Sound> getSounds (tracktion::SamplerPlugin&);

    /** Un file audio, dal nome. */
    bool isAudioFile (const juce::File&);

    struct Loaded
    {
        int added = 0;
        juce::StringArray unreadable;           ///< i nomi dei file che non si leggono
        bool full = false;                      ///< c'erano piu' file del posto rimasto
    };

    /** Aggiunge i file. Un campione solo si suona su tutta la tastiera; da due in su ognuno
        ha un tasto suo, da firstPadNote in poi, come in una batteria. */
    Loaded add (tracktion::SamplerPlugin&, const juce::Array<juce::File>&);

    /** Cambia il file di un campione; tasti e volume restano. false se il file non si legge. */
    bool replace (tracktion::SamplerPlugin&, int index, const juce::File&);

    void remove (tracktion::SamplerPlugin&, int index);

    /** I tasti che lo suonano, e quello che lo suona alla sua altezza. */
    void setNotes (tracktion::SamplerPlugin&, int index, int keyNote, int lowNote, int highNote);

    void setGainDb (tracktion::SamplerPlugin&, int index, float);
    void setPlaysToEnd (tracktion::SamplerPlugin&, int index, bool);
}
