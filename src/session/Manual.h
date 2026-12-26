/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <juce_core/juce_core.h>

#include <optional>
#include <vector>

/** Il manuale: legge resources/manuale/manuale.xml, lo stesso testo del PDF, e ci cerca dentro.
    Come si disegna lo decide ManualPanel. */
namespace sonora::manual
{

/** Un pezzo di testo con lo stesso aspetto. */
struct Span
{
    enum class Style { plain, bold, label, key, code };

    juce::String text;
    Style style = Style::plain;
    juce::String link;                          ///< il capitolo a cui porta, o vuoto
};

using Text = std::vector<Span>;

struct Block
{
    enum class Kind { lead, paragraph, section, subsection, bullet, numbered, row, headerRow, tip, warning, figure };

    struct Point { float x = 0.0f, y = 0.0f; juce::String text; };       ///< x e y in percento della figura

    Kind kind = Kind::paragraph;
    std::vector<Text> cells;                    ///< una sola, tranne che nelle righe delle tabelle
    int number = 0;                             ///< dell'elenco numerato, o della figura
    juce::String figure;                        ///< il nome del file, senza cartella ne' estensione
    float figureWidth = 1.0f;                   ///< quanto occupa della pagina, 0..1
    std::vector<Point> points;
    bool shortcuts = false;                     ///< tabella di tasti: due colonne uguali

    juce::String plainText() const;
};

struct Chapter
{
    juce::String id, title;
    std::vector<Block> blocks;
};

/** Un punto del manuale: block -1 e' l'inizio del capitolo. */
struct Place
{
    int chapter = 0, block = -1;

    bool operator== (const Place& o) const      { return chapter == o.chapter && block == o.block; }
};

struct Hit
{
    Place place;
    juce::String section;                       ///< il titolo piu' vicino sopra il punto
    juce::String excerpt;
};

struct Book
{
    std::vector<Chapter> chapters;

    /** Vuoto se il testo non si legge. */
    static Book parse (const juce::String& xml);

    std::optional<int> find (const juce::String& chapterId) const;

    /** I punti che contengono tutte le parole, anche a meta' e senza badare a maiuscole e accenti.
        Prima i titoli, poi il testo, nell'ordine del manuale. */
    std::vector<Hit> search (const juce::String& query, int most = 60) const;
};

} // namespace sonora::manual
