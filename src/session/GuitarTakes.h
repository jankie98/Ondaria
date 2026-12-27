/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

#include "GuitarRig.h"

/** Le prese di Guitar Studio: quale si sente, e la stessa DI suonata con altri preset. */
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

//==============================================================================
/** Un modo in cui si puo' sentire una DI: attraverso la catena di adesso (clip e' la DI stessa), o
    una clip gia' pronta sulla traccia del suono. */
struct Version
{
    enum class Kind { now, recorded, made };

    Kind kind = Kind::now;
    tracktion::EditItemID clip;
    juce::String name;              ///< il preset, per quelle fatte dopo
    float matchDb = 0.0f;           ///< quanto l'ha spostata "Stesso volume"
};

/** Le chitarre pulite registrate, dalla prima all'ultima. */
std::vector<tracktion::EditItemID> getCleanTakes (tracktion::AudioTrack& guitar);

/** Tutti i modi di sentire una DI: il suono di adesso, quello registrato con lei, e quelli fatti dopo. */
std::vector<Version> getVersions (tracktion::AudioTrack& guitar, tracktion::EditItemID di);

/** Suona la chitarra pulita con altri preset: ognuno diventa una versione sulla traccia del suono,
    e si sente la prima. La catena, la DI e le versioni di prima restano come sono. Ferma il
    trasporto e aspetta la fine del calcolo (l'interfaccia resta viva). E' una voce di annulla sola.
    Se qualcuno non riesce lo dice, ma tiene gli altri. */
juce::Result playThrough (tracktion::AudioTrack& guitar, tracktion::WaveAudioClip& di, const std::vector<Sound>&,
                          std::vector<tracktion::Clip*>* created = nullptr);

/** Fa una versione con la catena com'e' adesso. */
juce::Result keepSound (tracktion::AudioTrack& guitar, tracktion::WaveAudioClip& di, tracktion::Clip** created = nullptr);

/** Rimette sulla chitarra il suono con cui e' stata fatta una versione, nella voce di annulla corrente. */
juce::Result useSoundOf (tracktion::AudioTrack& guitar, tracktion::EditItemID version);

/** Porta le versioni di ogni DI al volume di quella registrata (o della prima, se manca), cosi' si
    confronta il suono e non chi e' piu' forte. Il suono di adesso resta com'e'. */
bool hasSameVolume (tracktion::AudioTrack& guitar);

/** Nella voce di annulla corrente. */
void setSameVolume (tracktion::AudioTrack& guitar, bool);

} // namespace sonora::guitar
