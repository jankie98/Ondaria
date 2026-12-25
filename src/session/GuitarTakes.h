/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

#include "GuitarRig.h"

/** Le prese di Guitar Studio: quale si sente, e lo stesso DI suonato con un altro preset. */
namespace sonora::guitar
{

/** Una presa: la clip della chitarra pulita, quella del suono finito, o tutte e due se sono
    partite insieme. */
struct Take
{
    tracktion::TimePosition start;
    tracktion::EditItemID di, sound;

    /** Le prese piu' nuove hanno un numero piu' alto. */
    juce::uint64 order() const      { return juce::jmax (di.getRawID(), sound.getRawID()); }
};

/** Le prese sulla linea del tempo, dalla prima fatta all'ultima. */
std::vector<Take> getTakes (tracktion::AudioTrack& guitar);

/** La DI di una presa; per una rifatta con un altro preset, quella da cui viene (non valida se
    non c'e' piu'). */
tracktion::EditItemID getDiOf (tracktion::AudioTrack& guitar, const Take&);

/** Il preset con cui e' stata rifatta una clip della traccia del suono; vuoto se e' stata registrata. */
juce::String getPresetOf (tracktion::AudioTrack& guitar, tracktion::EditItemID sound);

/** Fa suonare questa clip e silenzia le altre prese che le stanno sopra, sulla traccia della
    chitarra e su quella del suono. Nella voce di annulla corrente; vero se qualcosa e' cambiato. */
bool listenTo (tracktion::AudioTrack& guitar, tracktion::Clip&);

/** Suona la chitarra pulita con un altro preset e ne fa una presa nuova sulla traccia del suono,
    che diventa quella che si sente. La catena, la DI e le prese di prima restano come sono. Ferma
    il trasporto e aspetta la fine del calcolo (l'interfaccia resta viva). E' una voce di annulla
    sua. */
juce::Result playThrough (tracktion::AudioTrack& guitar, tracktion::WaveAudioClip& di, const Sound&, tracktion::Clip** created = nullptr);

} // namespace sonora::guitar
