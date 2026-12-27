/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

/**
    La catena di device di una traccia e le mandate verso i ritorni.

    I device si contano come li vede l'utente: niente fader, misuratore, punto di
    congelamento, mandate e ritorno, che stanno nella stessa lista del motore ma si
    comandano dal mixer.

    Le mandate prendono il segnale dopo il fader: abbassando la traccia si abbassa anche
    il suo riverbero. Un ritorno e' una traccia che riceve un bus (A, B, ...).

    Le funzioni che modificano il progetto vanno chiamate dentro una transazione
    dell'undo (beginNewTransaction).
*/
namespace sonora::chain
{
    /** Fader, misuratore, punto di congelamento, mandata o ritorno: si comandano dal mixer. */
    bool isMixerPlugin (const tracktion::Plugin*);

    /** Il fader di una traccia, di un gruppo o del Master. */
    tracktion::VolumeAndPanPlugin* getFader (tracktion::Track&);

    /** I device della traccia, del gruppo o del Master, nell'ordine del segnale. */
    tracktion::Plugin::Array getDevices (tracktion::Track&);

    /** Indice, nella lista del motore, del posto in fondo ai device (prima del fader; quello
        del Master sta fuori dalla lista). */
    int endOfDevices (tracktion::Track&);

    /** Un punto della catena: prima del device numero position (-1: in fondo), sulla
        traccia oppure in una catena di un rack. */
    struct Place
    {
        tracktion::RackType::Ptr rack;
        int chain = 0;
        int position = -1;
    };

    /** Mette nella catena un device nuovo. */
    bool insert (tracktion::Track&, const tracktion::Plugin::Ptr&, const Place&);

    /** Sposta un device che c'e' gia', anche da un'altra traccia, dentro un rack o fuori.
        Le assegnazioni alle macro cadono quando il device lascia il rack. Restituisce
        false se non c'e' niente da spostare o il punto non va bene. */
    bool move (tracktion::Track&, tracktion::Plugin&, const Place&);

    /** Il punto in cui si trova un device adesso. */
    Place placeOf (tracktion::Plugin&);

    //==============================================================================
    constexpr float silentSendDb = -60.0f;      ///< da qui in giu' la mandata e' chiusa
    constexpr int maxReturns = 26;

    enum class ReturnKind { empty, reverb, delay };

    /** Le tracce di ritorno, in ordine di bus. */
    std::vector<tracktion::AudioTrack*> getReturnTracks (tracktion::Edit&);

    /** Un ritorno nuovo in fondo alle tracce, col suo effetto tutto bagnato. Si sente
        anche con un'altra traccia in solo. nullptr se i bus sono finiti. */
    tracktion::AudioTrack* addReturn (tracktion::Edit&, ReturnKind);

    /** Mandano le tracce e i gruppi; non i ritorni e non il Master. */
    bool canSend (tracktion::Track&);

    tracktion::AuxSendPlugin* getSend (tracktion::Track&, int bus);

    /** Livello della mandata, silentSendDb se e' chiusa o non c'e'. */
    float getSendDb (tracktion::Track&, int bus);

    /** Regola la mandata; la crea, dopo il fader, se serve. */
    void setSendDb (tracktion::Track&, int bus, float db);

    /** Toglie da tutte le tracce le mandate verso un bus. */
    void removeSends (tracktion::Edit&, int bus);
}
