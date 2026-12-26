/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

#include "Dots.h"

namespace sonora
{

/** Disegno dal vivo di un device integrato dentro la sua scheda: curva dell'EQ
    e del filtro (con i punti da trascinare), curva del compressore, inviluppo del
    synth. Chi non ha una curva vera mostra solo un valore: tempo del delay, stanza, velocita'.

    Sta su un display, scuro in tutti i temi: si disegna con display::..., non con i colori
    dell'interfaccia.
*/
class DeviceVisualiser : public juce::Component,
                         public juce::SettableTooltipClient
{
public:
    /** nullptr se il device non ha un disegno (per esempio un plugin esterno). */
    static std::unique_ptr<DeviceVisualiser> create (tracktion::Plugin&, juce::Colour);

    explicit DeviceVisualiser (juce::Colour c) : colour (theme::lit (c)), tint (c) {}

    /** Chiamato a ogni fotogramma della catena: ridisegna se qualcosa e' cambiato. */
    virtual void refresh() = 0;

    /** Disegno piccolo, senza numeri: i valori stanno gia' sotto le manopole. */
    void setCompact (bool b)                                                { compact = b; repaint(); }

    /** Larghezza nella scheda. */
    virtual int getWantedWidth() const                                      { return 212; }

    /** I parametri con una manopola accanto al disegno: di solito i primi otto. Un device che
        ne ha di piu' puo' mostrarli a gruppi, e avvisa con onControlsChanged. */
    virtual int getMaxControls() const                                      { return 8; }
    virtual bool offersControl (tracktion::AutomatableParameter&) const     { return true; }     ///< false: mai una manopola
    virtual bool showsControl (tracktion::AutomatableParameter&) const      { return true; }
    virtual juce::String controlName (tracktion::AutomatableParameter&) const   { return {}; }    ///< vuoto: il suo
    std::function<void()> onControlsChanged;

    /** Un messaggio per la barra di stato (per esempio un campione che non si legge). */
    std::function<void (const juce::String&)> onStatus;

protected:
    bool compact = false;
    juce::Colour colour, tint;      ///< per linee e testi, e per riempire

    /** Fondo scuro arrotondato su cui disegnare. */
    void paintBackground (juce::Graphics&) const;

    /** Area utile del disegno, dentro al bordo. */
    juce::Rectangle<float> plotArea() const     { return getLocalBounds().toFloat().reduced (6.0f, 6.0f); }
};

/** I colori di un disegno sopra un display. */
namespace display
{
    inline juce::Colour text()          { return colours::displayText; }
    inline juce::Colour dim()           { return colours::displayDim; }
    inline juce::Colour grid()          { return colours::displayGrid; }
    inline juce::Colour good()          { return theme::lit (colours::play); }
    inline juce::Colour warning()       { return theme::lit (colours::warning); }
    inline juce::Colour alarm()         { return theme::lit (colours::record); }

}

/** Il colore di una banda dell'EQ, da 0 (bassi) a 3 (alti): lo stesso sul punto e sulla sua manopola. */
juce::Colour getBandColour (int band);

/** Voci di menu per scegliere la traccia che comanda un compressore. */
void addSidechainItems (juce::PopupMenu&, tracktion::Plugin&);

/** I campioni del Campionatore: caricarli, sceglierli e regolarli (nullptr per gli altri device). */
std::unique_ptr<DeviceVisualiser> createSamplerVisualiser (tracktion::Plugin&, juce::Colour);

/** I disegni di gain, accordatore e noise gate (nullptr per gli altri device). */
std::unique_ptr<DeviceVisualiser> createGuitarVisualiser (tracktion::Plugin&, juce::Colour);

/** Lo stesso per overdrive, ampli e cabinet. */
std::unique_ptr<DeviceVisualiser> createAmpVisualiser (tracktion::Plugin&, juce::Colour);

} // namespace sonora
