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

    La regola in tutta l'app: a puntini e' quello che la macchina mostra (display, livelli,
    corone delle manopole, accordatore, anteprime); quello che si legge per capire o si
    preme resta testo normale. Le clip dell'arrangement tengono l'onda piena, per tagliare
    con precisione.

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
               juce::Justification = juce::Justification::centredLeft, bool showUnlit = true);

    /** Larghezza del testo con il passo dato (senza l'adattamento ai pixel). */
    float textWidth (const juce::String&, float pitch);
    int columnsFor (const juce::String&);

    /** Il testo accorciato con dei puntini perche' stia nella larghezza. */
    juce::String fit (const juce::String&, float pitch, float width);

    /** Fondo di un display: tutti i puntini spenti. */
    void background (juce::Graphics&, juce::Rectangle<float> area, float pitch, juce::Colour = colours::dotOff);

    /** Onda simmetrica: level (0..1) dell'area da x0 a x1, due proporzioni della larghezza.
        lit dice fin dove la colonna e' accesa a pieno (per l'ascolto); 1 = tutta. */
    void wave (juce::Graphics&, juce::Rectangle<float> area, float pitch, juce::Colour,
               const std::function<float (float x0, float x1)>& level, float lit = 1.0f);

    /** Una curva: yAt (0..1 da sinistra) risponde 0..1 dal basso. Le salite ripide restano unite.
        Sotto (fino a fillTo, dal basso) i puntini si accendono appena; fillTo negativo: niente. */
    void curve (juce::Graphics&, juce::Rectangle<float> area, float pitch, juce::Colour,
                const std::function<float (float x)>& yAt, float fillTo = 0.0f);

    /** Corona di puntini attorno a una manopola: accesi da from a to (0..1). */
    void ring (juce::Graphics&, juce::Rectangle<float> bounds, float startAngle, float endAngle,
               float from, float to, juce::Colour);

    /** Avanzamento in tondo: dieci puntini, accesi in proporzione. */
    void progress (juce::Graphics&, juce::Rectangle<float> bounds, float proportion, juce::Colour);
}

} // namespace sonora
