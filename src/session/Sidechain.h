/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

/**
    Il sidechain del compressore: un'altra traccia, per esempio la cassa, decide quando
    abbassare il suono di questa. Il compressore puo' stare anche su un gruppo o sul Master.

    Le funzioni che modificano qualcosa vanno chiamate dentro una transazione dell'undo.
*/
namespace sonora::sidechain
{
    /** Il device puo' seguire un'altra traccia: e' un compressore, e non sta in un rack. */
    bool isSupported (const tracktion::Plugin&);

    /** La traccia che lo comanda, nullptr se ascolta la sua. */
    tracktion::AudioTrack* getSource (const tracktion::Plugin&);

    /** Sceglie la traccia che lo comanda; nullptr per tornare alla propria. Una traccia che
        non si puo' usare viene ignorata. */
    void setSource (tracktion::Plugin&, tracktion::AudioTrack*);

    /** Le tracce tra cui scegliere. Mancano i ritorni e quelle che ascoltano gia' questa,
        anche passando da altre: il suono girerebbe in tondo. */
    std::vector<tracktion::AudioTrack*> getAvailableSources (const tracktion::Plugin&);

    /** Prima di mettere il device su quella traccia: toglie la sorgente se li' non puo' valere. */
    void dropIfImpossible (tracktion::Plugin&, tracktion::Track& destination);

    /** Prima di eliminare una traccia: i compressori che la seguivano tornano alla loro. */
    void forgetTrack (tracktion::AudioTrack&);

    /** La traccia seguita da un compressore acceso di questa traccia, nullptr se nessuna. */
    tracktion::AudioTrack* findActiveSource (tracktion::Track&);
}
