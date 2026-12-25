/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "ParameterControl.h"

namespace sonora
{

/** L'attrezzatura di Guitar Studio come oggetti veri: testata, cassa, pedali. Disegni originali,
    senza marchi, e con gli stessi colori in tutti i temi: sono cose, non parti dell'interfaccia.
    Quello che un oggetto mostra (nome, tempo del delay) sta su un display a puntini. */
namespace gear
{
    const juce::Colour amber { 0xfff2a04a };        ///< valvole, spie e display dell'ampli
    const juce::Colour plate { 0xffd6cfc0 };        ///< pannello chiaro della testata
    const juce::Colour ink { 0xff14161a };          ///< scritte sopra il pannello e i pedali chiari

    /** Rivestimento di testata e cassa. */
    void covering (juce::Graphics&, juce::Rectangle<float>, float radius = 14.0f);

    /** Tela davanti agli altoparlanti; round dice quali angoli sono tondi. */
    void cloth (juce::Graphics&, juce::Rectangle<float>, float radius, bool roundBottom);

    void speaker (juce::Graphics&, juce::Rectangle<float>, bool dimmed);
    void valve (juce::Graphics&, juce::Rectangle<float>, float heat);       ///< 0 = spenta
    void jewel (juce::Graphics&, juce::Point<float> centre, float diameter, bool on);
    void toggle (juce::Graphics&, juce::Rectangle<float>, bool on);

    void pedal (juce::Graphics&, juce::Rectangle<float>, juce::Colour, bool on);
    void footswitch (juce::Graphics&, juce::Point<float> centre, float diameter, bool down);
    void jack (juce::Graphics&, juce::Rectangle<float>);
    void cable (juce::Graphics&, float x0, float x1, float y);

    /** Il colore del pedale acceso o spento, e quello delle sue scritte. */
    juce::Colour bodyColour (juce::Colour, bool on);
    juce::Colour inkFor (juce::Colour body);

    /** Come e' fatto il pedale di un modulo. */
    struct Pedal
    {
        juce::Colour colour;
        int width = 126;
        bool faders = false;                ///< cursori al posto delle manopole
        std::vector<std::pair<tracktion::AutomatableParameter::Ptr, juce::String>> controls;
        std::function<juce::String()> display;          ///< cosa scrivere sul display, se ce l'ha
    };

    Pedal pedalFor (tracktion::Plugin&);

    //==============================================================================
    /** Cursore verticale di un EQ a pedale. Doppio clic per il centro. */
    class Fader final : public juce::Component,
                        public juce::SettableTooltipClient
    {
    public:
        Fader (tracktion::AutomatableParameter::Ptr, const juce::String& label, juce::Colour ink);
        ~Fader() override               { endGesture(); }

        void refresh();

        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override             { endGesture(); }
        void mouseDoubleClick (const juce::MouseEvent&) override;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
        void mouseEnter (const juce::MouseEvent&) override          { repaint(); }
        void mouseExit (const juce::MouseEvent&) override           { repaint(); }

    private:
        juce::Rectangle<float> slot() const;
        void begin();
        void endGesture();

        tracktion::AutomatableParameter::Ptr param;
        juce::String label;
        juce::Colour ink;
        float shown = -1.0f, before = 0.0f, start = 0.0f;
        bool dragging = false;
        juce::uint32 lastWheel = 0;
    };
}

} // namespace sonora
