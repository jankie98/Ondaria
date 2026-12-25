/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "ParameterControl.h"
#include "Widgets.h"

namespace sonora
{

/** L'attrezzatura di Guitar Studio. Testata e cassa sono disegnate come oggetti veri, senza marchi:
    tutte nere nel tema scuro, tutte bianche in quello chiaro. */
namespace gear
{
    const juce::Colour amber { 0xfff2a04a };        ///< spie e scelte accese dell'ampli

    /** Rivestimento di testata e cassa. */
    void covering (juce::Graphics&, juce::Rectangle<float>, float radius = 14.0f);

    /** Tela davanti agli altoparlanti; round dice quali angoli sono tondi. */
    void cloth (juce::Graphics&, juce::Rectangle<float>, float radius, bool roundBottom);

    void speaker (juce::Graphics&, juce::Rectangle<float>, bool dimmed);
    void jewel (juce::Graphics&, juce::Point<float> centre, float diameter, bool on);
    void toggle (juce::Graphics&, juce::Rectangle<float>, bool on);

    /** I colori delle manopole di uno stesso oggetto: tutti diversi, e il primo e' il suo. */
    juce::Colour knobColour (juce::Colour own, int index);

    /** Come si presenta un modulo: ognuno ha il suo colore, il suo simbolo e una parola che dice
        cosa fa, cosi' si riconosce anche senza leggere il nome. */
    struct Look
    {
        juce::Colour colour;
        Icon icon;
        juce::String role, about;
    };

    Look lookOf (const juce::String& pluginType);

    /** Un effetto della catena, con le manopole che contano: le altre si trovano aprendolo. */
    struct Effect : Look
    {
        struct Control { tracktion::AutomatableParameter::Ptr param; juce::String name; juce::Colour colour; PlainValue plain; };
        std::vector<Control> controls;
        bool faders = false;                                    ///< cursori invece di manopole
        tracktion::AutomatableParameter::Ptr readout;           ///< il valore da leggere sul display
    };

    Effect effectFor (tracktion::Plugin&);

    /** Il controllo giusto per una manopola di un effetto. */
    std::unique_ptr<ParameterControl> makeControl (const Effect::Control&);

    /** Le manopole dei device del motore che non hanno parametri automatizzabili: il phaser. */
    std::vector<PlainValue> plainValuesOf (tracktion::Plugin&);

    /** I colori per i controlli di un device, nello stesso ordine: quelli che stanno anche sul
        pedale tengono il loro, e nessuno si ripete finche' ci sono tinte. Un PlainValue ha nullptr al suo posto. */
    std::vector<juce::Colour> coloursFor (tracktion::Plugin&, const std::vector<tracktion::AutomatableParameter::Ptr>&);

    /** Interruttore a pedale. */
    void footswitch (juce::Graphics&, juce::Rectangle<float>, bool down);

    /** Lo spinotto che unisce due pedali: riempie lo spazio tra x0 e x1. */
    void jack (juce::Graphics&, float x0, float x1, float y);
}

} // namespace sonora
