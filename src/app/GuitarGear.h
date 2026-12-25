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

/** L'attrezzatura di Guitar Studio. Testata e cassa sono disegnate come oggetti veri, senza marchi
    e con gli stessi colori in tutti i temi: sono cose, non parti dell'interfaccia. */
namespace gear
{
    const juce::Colour amber { 0xfff2a04a };        ///< valvole, spie e display dell'ampli
    const juce::Colour plate { 0xffd6cfc0 };        ///< pannello chiaro della testata
    const juce::Colour ink { 0xff14161a };          ///< scritte sopra il pannello

    /** Rivestimento di testata e cassa. */
    void covering (juce::Graphics&, juce::Rectangle<float>, float radius = 14.0f);

    /** Tela davanti agli altoparlanti; round dice quali angoli sono tondi. */
    void cloth (juce::Graphics&, juce::Rectangle<float>, float radius, bool roundBottom);

    /** Il display di un ampli vero: vetro scuro in tutti i temi. */
    void screen (juce::Graphics&, juce::Rectangle<float>, float radius);

    void speaker (juce::Graphics&, juce::Rectangle<float>, bool dimmed);
    void valve (juce::Graphics&, juce::Rectangle<float>, float heat);       ///< 0 = spenta
    void jewel (juce::Graphics&, juce::Point<float> centre, float diameter, bool on);
    void toggle (juce::Graphics&, juce::Rectangle<float>, bool on);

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
        struct Control { tracktion::AutomatableParameter::Ptr param; juce::String name; juce::Colour colour; };
        std::vector<Control> controls;
    };

    Effect effectFor (tracktion::Plugin&);
}

} // namespace sonora
