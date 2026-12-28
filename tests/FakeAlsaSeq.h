/*
    Sonora - una tastiera MIDI finta per i test, da collegare e scollegare.

    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#if defined (__linux__)

/** Prende il posto del sequencer di ALSA in tutto l'eseguibile dei test: ci si trova al massimo una
    tastiera, sempre allo stesso indirizzo, come succede staccando e riattaccando quella vera. */
namespace sonora::test::fakealsa
{
    void plug();
    void unplug();                              ///< il collegamento cade, e non torna con la tastiera
    void refuseNextConnection();                ///< come fa a volte una tastiera appena collegata
    void play (int note, bool on);              ///< arriva solo a chi e' collegato
}

#endif
