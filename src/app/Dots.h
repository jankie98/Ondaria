/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "Theme.h"

namespace sonora
{

/** Disegni a puntini, come su un display a matrice.

    La regola in tutta l'app: a puntini sono i display simulati (posizione e BPM, accordatore,
    ampli, effetti, volumi del mixer) e i livelli. Le tracce, le loro onde e le note sono piene, e
    quello che si legge per capire o si preme resta testo normale.

    I puntini stanno su una griglia allineata ai pixel dello schermo: sono tutti uguali e
    costano poco, perche' ogni passata e' un solo riempimento con un'immagine ripetuta. */
namespace dots
{
    /** Griglia di puntini. Si accendono le celle con add, poi fill le disegna in un colore. */
    class Grid
    {
    public:
        /** Il passo richiesto si adatta ai pixel: le misure vere sono in cellWidth e cellHeight.
            origin e' l'angolo della cella (0, 0). */
        Grid (juce::Graphics&, juce::Point<float> origin, float cellWidth, float cellHeight, float diameter);

        /** Griglia di celle quadrate centrata nell'area; columns e rows dicono quante ce ne stanno. */
        Grid (juce::Graphics&, juce::Rectangle<float> area, float pitch, float diameterRatio = 0.72f);

        float cellWidth() const                     { return width; }
        float cellHeight() const                    { return height; }
        juce::Point<float> getOrigin() const        { return origin; }

        int columns = 0, rows = 0;

        void add (int column, int row, int numColumns = 1, int numRows = 1);
        void addAll()                               { add (0, 0, columns, rows); }
        void fill (juce::Colour);                   ///< disegna le celle aggiunte, poi le dimentica

    private:
        void snap (juce::Point<float>);

        juce::Graphics& g;
        juce::Point<float> origin;
        float width, height, diameter, scale;
        juce::RectangleList<float> cells;
    };

    //==============================================================================
    /** Testo 5 x 7. Passi usati: 3 per i display grandi, 2 per i valori piccoli. */
    void text (juce::Graphics&, const juce::String&, juce::Rectangle<float> area, float pitch, juce::Colour,
               juce::Justification = juce::Justification::centredLeft, juce::Colour unlit = colours::dotOff);

    /** Larghezza del testo con il passo dato (senza l'adattamento ai pixel). */
    float textWidth (const juce::String&, float pitch);
    int columnsFor (const juce::String&);

    /** Il testo accorciato con dei puntini perche' stia nella larghezza. */
    juce::String fit (const juce::String&, float pitch, float width);

    /** Fondo di un display: tutti i puntini spenti. */
    void background (juce::Graphics&, juce::Rectangle<float> area, float pitch, juce::Colour = colours::dotOff);

    /** Avanzamento in tondo: dieci puntini, accesi in proporzione. */
    void progress (juce::Graphics&, juce::Rectangle<float> bounds, float proportion, juce::Colour);
}

} // namespace sonora
