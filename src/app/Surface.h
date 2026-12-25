/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "Theme.h"

#include <functional>

namespace sonora
{

/** Le superfici dell'interfaccia, tutte piatte: tre livelli di grigio (sfondo, scheda, comando)
    e il display per quello che la macchina mostra. L'ombra c'e' solo sotto cio' che galleggia
    sopra l'app (sheet). Un solo punto, cosi' ogni vista ha lo stesso materiale. */
namespace surface
{
    /** Pulsante o tasto. Con fill si colora: un pulsante acceso. */
    void raised (juce::Graphics&, juce::Rectangle<float>, float radius = metrics::radius,
                 bool highlighted = false, bool down = false, juce::Colour fill = {});

    /** Pannello, scheda, intestazione. */
    void panel (juce::Graphics&, juce::Rectangle<float>, float radius = 8.0f);

    /** Velo sull'app quando si apre un pannello sopra. */
    void veil (juce::Graphics&);

    /** Pannello che galleggia sopra l'app: l'unico con l'ombra. */
    void sheet (juce::Graphics&, juce::Rectangle<float>, float radius = 16.0f);

    /** Fondo: contenitore di schede, campo di testo, slot vuoto. */
    void well (juce::Graphics&, juce::Rectangle<float>, float radius = metrics::radius, juce::Colour fill = {});

    /** Display: quello che la macchina mostra. Sopra si disegna con colours::displayText e theme::lit. */
    void display (juce::Graphics&, juce::Rectangle<float>, float radius = metrics::radius);

    /** Contorno sottile: cio' che e' selezionato o suona. */
    void ring (juce::Graphics&, juce::Rectangle<float>, float radius, juce::Colour, float thickness = 1.5f);

    /** Spia rotonda: piena se accesa, un anello vuoto se spenta. */
    void led (juce::Graphics&, juce::Point<float> centre, float diameter, juce::Colour, bool on);

    /** Manopola: cappuccio con la lancetta, un arco che si colora da from a to (0..1).
        E' l'unica di tutta l'app, come faderCap e rail per i fader. */
    void dial (juce::Graphics&, juce::Rectangle<float>, float startAngle, float endAngle, float from, float to, juce::Colour, bool hot);

    /** Righe diagonali: qui non c'e' ancora niente, e si puo' aggiungere. */
    void stripes (juce::Graphics&, juce::Rectangle<float>, float radius, bool highlighted = false);

    /** Onda simmetrica e piena: level (0..1) dell'area da x0 a x1, due proporzioni della larghezza.
        lit dice fin dove e' accesa a pieno (per l'ascolto); 1 = tutta. */
    void wave (juce::Graphics&, juce::Rectangle<float>, juce::Colour, const std::function<float (float x0, float x1)>& level, float lit = 1.0f);

    /** Curva di un grafico, piena e sfumata fino al livello fillTo (negativo: niente riempimento). */
    void curve (juce::Graphics&, juce::Rectangle<float>, juce::Colour, const std::function<float (float x)>& yAt, float fillTo = 0.0f);

    /** Cursore di un fader, con la riga del colore dato. */
    void faderCap (juce::Graphics&, juce::Rectangle<float>, juce::Colour line, bool vertical, bool hot = false);

    /** La guida di un fader; position e' il centro del cursore. Con fill si colora la parte percorsa. */
    void rail (juce::Graphics&, juce::Rectangle<float>, float position, bool vertical, juce::Colour fill = {});
}

} // namespace sonora
