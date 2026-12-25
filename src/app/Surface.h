/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "Theme.h"

namespace sonora
{

/** Le superfici dell'interfaccia: quello che si preme e' in rilievo, quello che contiene
    e' incavato, quello che la macchina mostra sta su un display. Un solo punto per
    luci e ombre, cosi' ogni vista ha lo stesso materiale. */
namespace surface
{
    /** Pulsante o tasto. Con fill si colora: un pulsante acceso. */
    void raised (juce::Graphics&, juce::Rectangle<float>, float radius = metrics::radius,
                 bool highlighted = false, bool down = false, juce::Colour fill = {});

    /** Pannello, scheda, intestazione. */
    void panel (juce::Graphics&, juce::Rectangle<float>, float radius = 8.0f);

    /** Incavo: contenitore di schede, campo di testo, slot vuoto, corsa di un fader. */
    void well (juce::Graphics&, juce::Rectangle<float>, float radius = metrics::radius, juce::Colour fill = {});

    /** Display: scuro in tutti i temi. Sopra si disegna con colours::displayText e theme::lit. */
    void display (juce::Graphics&, juce::Rectangle<float>, float radius = metrics::radius);

    /** Contorno acceso, con un alone: cio' che e' selezionato o suona. */
    void ring (juce::Graphics&, juce::Rectangle<float>, float radius, juce::Colour, float thickness = 1.5f);

    /** Spia rotonda; accesa ha un alone. */
    void led (juce::Graphics&, juce::Point<float> centre, float diameter, juce::Colour, bool on);

    /** Corpo di una manopola, con la tacca all'angolo dato (0 = in alto, in senso orario). */
    void knob (juce::Graphics&, juce::Rectangle<float>, float angle, juce::Colour pointer);

    /** Cursore di un fader, con la riga del colore dato. */
    void faderCap (juce::Graphics&, juce::Rectangle<float>, juce::Colour line, bool vertical);
}

} // namespace sonora
