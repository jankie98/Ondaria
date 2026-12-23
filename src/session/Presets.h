/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

/** Preset dei device: i valori di tutti i parametri di un device in un piccolo file XML,
    uguale per ogni progetto. Il nome del preset e' il nome del file, quindi i preset si
    copiano e si rinominano anche dal gestore dei file.

    Valgono per i device di Ondaria e per quelli del motore, che si regolano solo dai
    parametri. I plugin esterni hanno i loro preset e uno stato proprio: qui non entrano.
*/
namespace sonora::presets
{

struct Preset
{
    juce::String name;
    juce::File file;
};

bool canHavePresets (const tracktion::Plugin&);

/** La cartella dei preset di un tipo di device (non e' detto che esista). */
juce::File getFolder (const tracktion::Plugin&);

/** I preset del device, in ordine alfabetico. */
std::vector<Preset> getPresets (const tracktion::Plugin&);

/** Il file che avrebbe un preset con questo nome; non valido se il nome non va bene. */
juce::File getFileFor (const tracktion::Plugin&, const juce::String& name);

/** Salva i valori attuali. Se il file c'e' gia' lo sostituisce, e se qualcosa va storto
    quello di prima resta com'era. */
juce::Result save (const tracktion::Plugin&, const juce::String& name);

/** Applica un preset, dentro la voce di annulla corrente. Se il file non va bene non
    cambia niente. I parametri che il preset non nomina tornano al valore iniziale; quelli
    mossi da una macro restano alla macro. */
juce::Result load (tracktion::Plugin&, const juce::File&);

/** Scrive dentro un elemento i valori di un device, e li riprende da li' con le regole di
    load. Per chi salva piu' device insieme (i suoni di Guitar Studio). */
void write (const tracktion::Plugin&, juce::XmlElement&);
void apply (tracktion::Plugin&, const juce::XmlElement&);

/** Riporta i parametri al valore iniziale, con le stesse regole di load. */
void reset (tracktion::Plugin&);

} // namespace sonora::presets
