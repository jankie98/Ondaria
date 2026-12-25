/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "Dots.h"

#include <map>
#include <tuple>

namespace sonora
{

namespace
{
    /** Un carattere: colonne da sinistra, bit 0 in alto; il bit 7 e' la riga sotto, per g, p, q. */
    struct Glyph
    {
        juce::juce_wchar character;
        int numColumns;
        juce::uint8 columns[5];
    };

    constexpr Glyph glyphs[]
    {
        { 0x21, 1, { 0x5f, 0x00, 0x00, 0x00, 0x00 } }, { 0x22, 3, { 0x07, 0x00, 0x07, 0x00, 0x00 } }, { 0x23, 5, { 0x14, 0x7f, 0x14, 0x7f, 0x14 } },
        { 0x25, 5, { 0x23, 0x13, 0x08, 0x64, 0x62 } }, { 0x26, 5, { 0x36, 0x49, 0x56, 0x20, 0x50 } }, { 0x27, 3, { 0x08, 0x07, 0x03, 0x00, 0x00 } },
        { 0x28, 3, { 0x1c, 0x22, 0x41, 0x00, 0x00 } }, { 0x29, 3, { 0x41, 0x22, 0x1c, 0x00, 0x00 } }, { 0x2a, 5, { 0x2a, 0x1c, 0x7f, 0x1c, 0x2a } },
        { 0x2b, 5, { 0x08, 0x08, 0x3e, 0x08, 0x08 } }, { 0x2c, 3, { 0x80, 0x70, 0x30, 0x00, 0x00 } }, { 0x2d, 5, { 0x08, 0x08, 0x08, 0x08, 0x08 } },
        { 0x2e, 2, { 0x60, 0x60, 0x00, 0x00, 0x00 } }, { 0x2f, 5, { 0x20, 0x10, 0x08, 0x04, 0x02 } }, { 0x30, 5, { 0x3e, 0x51, 0x49, 0x45, 0x3e } },
        { 0x31, 5, { 0x00, 0x42, 0x7f, 0x40, 0x00 } }, { 0x32, 5, { 0x42, 0x61, 0x51, 0x49, 0x46 } }, { 0x33, 5, { 0x21, 0x41, 0x45, 0x4b, 0x31 } },
        { 0x34, 5, { 0x18, 0x14, 0x12, 0x7f, 0x10 } }, { 0x35, 5, { 0x27, 0x45, 0x45, 0x45, 0x39 } }, { 0x36, 5, { 0x3c, 0x4a, 0x49, 0x49, 0x30 } },
        { 0x37, 5, { 0x01, 0x71, 0x09, 0x05, 0x03 } }, { 0x38, 5, { 0x36, 0x49, 0x49, 0x49, 0x36 } }, { 0x39, 5, { 0x06, 0x49, 0x49, 0x29, 0x1e } },
        { 0x3a, 2, { 0x36, 0x36, 0x00, 0x00, 0x00 } }, { 0x3d, 5, { 0x14, 0x14, 0x14, 0x14, 0x14 } }, { 0x3f, 5, { 0x02, 0x01, 0x59, 0x09, 0x06 } },
        { 0x41, 5, { 0x7c, 0x12, 0x11, 0x12, 0x7c } }, { 0x42, 5, { 0x7f, 0x49, 0x49, 0x49, 0x36 } }, { 0x43, 5, { 0x3e, 0x41, 0x41, 0x41, 0x22 } },
        { 0x44, 5, { 0x7f, 0x41, 0x41, 0x41, 0x3e } }, { 0x45, 5, { 0x7f, 0x49, 0x49, 0x49, 0x41 } }, { 0x46, 5, { 0x7f, 0x09, 0x09, 0x09, 0x01 } },
        { 0x47, 5, { 0x3e, 0x41, 0x41, 0x51, 0x73 } }, { 0x48, 5, { 0x7f, 0x08, 0x08, 0x08, 0x7f } }, { 0x49, 3, { 0x41, 0x7f, 0x41, 0x00, 0x00 } },
        { 0x4a, 5, { 0x20, 0x40, 0x41, 0x3f, 0x01 } }, { 0x4b, 5, { 0x7f, 0x08, 0x14, 0x22, 0x41 } }, { 0x4c, 5, { 0x7f, 0x40, 0x40, 0x40, 0x40 } },
        { 0x4d, 5, { 0x7f, 0x02, 0x1c, 0x02, 0x7f } }, { 0x4e, 5, { 0x7f, 0x04, 0x08, 0x10, 0x7f } }, { 0x4f, 5, { 0x3e, 0x41, 0x41, 0x41, 0x3e } },
        { 0x50, 5, { 0x7f, 0x09, 0x09, 0x09, 0x06 } }, { 0x51, 5, { 0x3e, 0x41, 0x51, 0x21, 0x5e } }, { 0x52, 5, { 0x7f, 0x09, 0x19, 0x29, 0x46 } },
        { 0x53, 5, { 0x26, 0x49, 0x49, 0x49, 0x32 } }, { 0x54, 5, { 0x03, 0x01, 0x7f, 0x01, 0x03 } }, { 0x55, 5, { 0x3f, 0x40, 0x40, 0x40, 0x3f } },
        { 0x56, 5, { 0x1f, 0x20, 0x40, 0x20, 0x1f } }, { 0x57, 5, { 0x3f, 0x40, 0x38, 0x40, 0x3f } }, { 0x58, 5, { 0x63, 0x14, 0x08, 0x14, 0x63 } },
        { 0x59, 5, { 0x03, 0x04, 0x78, 0x04, 0x03 } }, { 0x5a, 5, { 0x61, 0x59, 0x49, 0x4d, 0x43 } }, { 0x5b, 4, { 0x7f, 0x41, 0x41, 0x41, 0x00 } },
        { 0x5d, 4, { 0x41, 0x41, 0x41, 0x7f, 0x00 } }, { 0x5f, 5, { 0x40, 0x40, 0x40, 0x40, 0x40 } }, { 0x61, 5, { 0x20, 0x54, 0x54, 0x78, 0x40 } },
        { 0x62, 5, { 0x7f, 0x28, 0x44, 0x44, 0x38 } }, { 0x63, 5, { 0x38, 0x44, 0x44, 0x44, 0x28 } }, { 0x64, 5, { 0x38, 0x44, 0x44, 0x28, 0x7f } },
        { 0x65, 5, { 0x38, 0x54, 0x54, 0x54, 0x18 } }, { 0x66, 4, { 0x08, 0x7e, 0x09, 0x02, 0x00 } }, { 0x67, 5, { 0x18, 0xa4, 0xa4, 0x9c, 0x78 } },
        { 0x68, 5, { 0x7f, 0x08, 0x04, 0x04, 0x78 } }, { 0x69, 3, { 0x44, 0x7d, 0x40, 0x00, 0x00 } }, { 0x6a, 4, { 0x20, 0x40, 0x40, 0x3d, 0x00 } },
        { 0x6b, 4, { 0x7f, 0x10, 0x28, 0x44, 0x00 } }, { 0x6c, 3, { 0x41, 0x7f, 0x40, 0x00, 0x00 } }, { 0x6d, 5, { 0x7c, 0x04, 0x78, 0x04, 0x78 } },
        { 0x6e, 5, { 0x7c, 0x08, 0x04, 0x04, 0x78 } }, { 0x6f, 5, { 0x38, 0x44, 0x44, 0x44, 0x38 } }, { 0x70, 5, { 0xfc, 0x18, 0x24, 0x24, 0x18 } },
        { 0x71, 5, { 0x18, 0x24, 0x24, 0x18, 0xfc } }, { 0x72, 5, { 0x7c, 0x08, 0x04, 0x04, 0x08 } }, { 0x73, 5, { 0x48, 0x54, 0x54, 0x54, 0x24 } },
        { 0x74, 5, { 0x04, 0x04, 0x3f, 0x44, 0x24 } }, { 0x75, 5, { 0x3c, 0x40, 0x40, 0x20, 0x7c } }, { 0x76, 5, { 0x1c, 0x20, 0x40, 0x20, 0x1c } },
        { 0x77, 5, { 0x3c, 0x40, 0x30, 0x40, 0x3c } }, { 0x78, 5, { 0x44, 0x28, 0x10, 0x28, 0x44 } }, { 0x79, 5, { 0x4c, 0x90, 0x90, 0x90, 0x7c } },
        { 0x7a, 5, { 0x44, 0x64, 0x54, 0x4c, 0x44 } }, { 0xb0, 4, { 0x06, 0x09, 0x09, 0x06, 0x00 } }, { 0xc0, 5, { 0x78, 0x11, 0x12, 0x14, 0x78 } },
        { 0xc8, 5, { 0x7c, 0x55, 0x56, 0x54, 0x44 } }, { 0xe0, 5, { 0x20, 0x55, 0x56, 0x78, 0x40 } }, { 0xe8, 5, { 0x38, 0x55, 0x56, 0x54, 0x18 } },
        { 0xe9, 5, { 0x38, 0x54, 0x56, 0x55, 0x18 } }, { 0xec, 3, { 0x45, 0x7e, 0x40, 0x00, 0x00 } }, { 0xf2, 5, { 0x38, 0x45, 0x46, 0x44, 0x38 } },
        { 0xf9, 5, { 0x3c, 0x41, 0x42, 0x20, 0x7c } },
    };

    constexpr Glyph blank { ' ', 2, {} };

    const Glyph& glyphFor (juce::juce_wchar c)
    {
        if (c == 0x2212 || c == 0x2013)     // meno e trattino tipografici
            c = '-';

        for (auto& g : glyphs)
            if (g.character == c)
                return g;

        return blank;
    }

    /** Un puntino nel suo riquadro, da ripetere. I colori sono quelli della palette e delle
        tracce, quindi pochi; se diventano troppi si riparte da capo. */
    juce::Image tile (int w, int h, float diameter, juce::Colour c)
    {
        static std::map<std::tuple<int, int, int, juce::uint32>, juce::Image> cache;

        if (cache.size() > 400)
            cache.clear();

        auto& image = cache[{ w, h, juce::roundToInt (diameter * 16.0f), c.getARGB() }];

        if (image.isNull())
        {
            image = juce::Image (juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
            juce::Graphics g (image);
            g.setColour (c);

            // Con un passo di 2 pixel il puntino al centro coprirebbe tutto in modo uguale
            const auto centre = w <= 2 ? juce::Point<float> (0.7f, 0.7f) : juce::Point<float> ((float) w, (float) h) * 0.5f;
            g.fillEllipse (juce::Rectangle<float> (diameter, diameter).withCentre (centre));
        }

        return image;
    }
}

//==============================================================================
dots::Grid::Grid (juce::Graphics& graphics, juce::Point<float> o, float cellW, float cellH, float d)
    : g (graphics), width (cellW), height (cellH), diameter (d),
      scale (juce::jmax (0.25f, graphics.getInternalContext().getPhysicalPixelScaleFactor()))
{
    snap (o);
}

dots::Grid::Grid (juce::Graphics& graphics, juce::Rectangle<float> area, float pitch, float ratio)
    : g (graphics), width (pitch), height (pitch), diameter (pitch * ratio),
      scale (juce::jmax (0.25f, graphics.getInternalContext().getPhysicalPixelScaleFactor()))
{
    snap ({});
    diameter = width * ratio;
    columns = juce::jmax (0, (int) (area.getWidth() / width + 0.01f));
    rows = juce::jmax (0, (int) (area.getHeight() / height + 0.01f));
    snap (area.getCentre() - juce::Point<float> ((float) columns * width, (float) rows * height) * 0.5f);
}

void dots::Grid::snap (juce::Point<float> o)
{
    // Un passo intero di pixel: cosi' nessun puntino viene piu' sfocato degli altri
    width = (float) juce::jmax (2, juce::roundToInt (width * scale)) / scale;
    height = (float) juce::jmax (2, juce::roundToInt (height * scale)) / scale;
    origin = { std::round (o.x * scale) / scale, std::round (o.y * scale) / scale };
}

void dots::Grid::add (int column, int row, int numColumns, int numRows)
{
    if (numColumns > 0 && numRows > 0)
        cells.addWithoutMerging ({ origin.x + (float) column * width, origin.y + (float) row * height,
                                   (float) numColumns * width, (float) numRows * height });
}

void dots::Grid::fill (juce::Colour c)
{
    if (! cells.isEmpty() && ! c.isTransparent())
    {
        const auto image = tile (juce::roundToInt (width * scale), juce::roundToInt (height * scale), diameter * scale, c);
        g.setFillType (juce::FillType (image, juce::AffineTransform::scale (1.0f / scale).translated (origin)));
        g.fillRectList (cells);
    }

    cells.clear();
}

//==============================================================================
int dots::columnsFor (const juce::String& s)
{
    int n = 0;

    for (auto c : s)
        n += glyphFor (c).numColumns + 1;

    return juce::jmax (0, n - 1);
}

float dots::textWidth (const juce::String& s, float pitch)
{
    return (float) columnsFor (s) * pitch;
}

juce::String dots::fit (const juce::String& s, float pitch, float width)
{
    if (textWidth (s, pitch) <= width)
        return s;

    auto shorter = s;

    while (shorter.isNotEmpty() && textWidth (shorter + "..", pitch) > width)
        shorter = shorter.dropLastCharacters (1).trimEnd();

    return shorter + "..";
}

void dots::text (juce::Graphics& g, const juce::String& s, juce::Rectangle<float> area, float pitch, juce::Colour colour,
                 juce::Justification justification, bool showUnlit)
{
    Grid probe (g, {}, pitch, pitch, pitch);
    const float step = probe.cellWidth();
    const int numColumns = columnsFor (s);
    const auto box = justification.appliedToRectangle (juce::Rectangle<float> ((float) numColumns * step, 7.0f * step), area);
    Grid grid (g, box.getTopLeft(), pitch, pitch, step * 0.8f);

    // A 2 pixel di passo i puntini spenti sarebbero solo una macchia
    if (showUnlit && step >= 2.4f)
    {
        int x = 0;

        for (auto c : s)
        {
            const auto& glyph = glyphFor (c);

            for (int i = 0; i < glyph.numColumns; ++i)
                for (int row = 0; row < 7; ++row)
                    if ((glyph.columns[i] >> row & 1) == 0)
                        grid.add (x + i, row);

            x += glyph.numColumns + 1;
        }

        grid.fill (colours::dotOff);
    }

    int x = 0;

    for (auto c : s)
    {
        const auto& glyph = glyphFor (c);

        for (int i = 0; i < glyph.numColumns; ++i)
            for (int row = 0; row < 8; ++row)
                if ((glyph.columns[i] >> row & 1) != 0)
                    grid.add (x + i, row);

        x += glyph.numColumns + 1;
    }

    grid.fill (colour);
}

//==============================================================================
void dots::background (juce::Graphics& g, juce::Rectangle<float> area, float pitch, juce::Colour c)
{
    Grid grid (g, area, pitch, 0.55f);
    grid.addAll();
    grid.fill (c);
}

void dots::wave (juce::Graphics& g, juce::Rectangle<float> area, float pitch, juce::Colour colour,
                 const std::function<float (float, float)>& level, float lit)
{
    Grid grid (g, area, pitch);

    if (grid.columns == 0 || grid.rows == 0)
        return;

    // Con righe dispari c'e' una riga centrale, che resta accesa anche nel silenzio
    const int rows = grid.rows - (grid.rows % 2 == 0 ? 1 : 0), half = rows / 2;
    const auto dim = colour.withMultipliedAlpha (0.4f);

    for (const bool bright : { true, false })
    {
        for (int i = 0; i < grid.columns; ++i)
        {
            const float x0 = (float) i / (float) grid.columns, x1 = (float) (i + 1) / (float) grid.columns;

            if ((x0 < lit) != bright)
                continue;

            const int n = juce::roundToInt ((float) half * juce::jlimit (0.0f, 1.0f, level (x0, x1)));
            grid.add (i, half - n, 1, 2 * n + 1);
        }

        grid.fill (bright ? colour : dim);
    }
}

void dots::ring (juce::Graphics& g, juce::Rectangle<float> bounds, float startAngle, float endAngle, float from, float to, juce::Colour colour)
{
    const float size = juce::jmin (bounds.getWidth(), bounds.getHeight());
    const int n = size >= 50.0f ? 19 : size >= 42.0f ? 17 : size >= 32.0f ? 13 : 11;
    const float dot = size >= 32.0f ? 3.0f : 2.4f, radius = size * 0.5f - dot * 0.5f;
    const float low = juce::jmin (from, to), high = juce::jmax (from, to), half = 0.5f / (float) (n - 1);
    juce::Path on, off;

    for (int i = 0; i < n; ++i)
    {
        const float q = (float) i / (float) (n - 1);
        const bool lit = high > 0.0f && q >= low - half && q <= high + half * 0.5f;
        const auto p = bounds.getCentre().getPointOnCircumference (radius, startAngle + q * (endAngle - startAngle));
        (lit ? on : off).addEllipse (juce::Rectangle<float> (dot, dot).withCentre (p));
    }

    g.setColour (colours::outline);
    g.fillPath (off);
    g.setColour (colour);
    g.fillPath (on);
}

void dots::curve (juce::Graphics& g, juce::Rectangle<float> area, float pitch, juce::Colour colour,
                  const std::function<float (float)>& yAt, float fillTo)
{
    Grid line (g, area, pitch), fill (g, area, pitch);

    if (line.columns < 2 || line.rows < 2)
        return;

    const int last = line.rows - 1;
    const auto rowFor = [last] (float y) { return (float) last * (1.0f - y); };
    const int base = juce::jlimit (0, last, juce::roundToInt (rowFor (fillTo)));
    int previous = -1;

    for (int i = 0; i < line.columns; ++i)
    {
        const float wanted = rowFor (yAt (((float) i + 0.5f) / (float) line.columns));
        const int row = juce::jlimit (0, last, juce::roundToInt (wanted));

        // Fuori dal riquadro la curva non c'e', ma il riempimento si'
        if (wanted > -0.6f && wanted < (float) last + 0.6f)
        {
            const int from = previous < 0 || std::abs (previous - row) < 2 ? row : previous < row ? previous + 1 : previous - 1;
            line.add (i, juce::jmin (from, row), 1, std::abs (from - row) + 1);
        }

        if (fillTo >= 0.0f && row != base)
            fill.add (i, juce::jmin (row, base), 1, std::abs (row - base));

        previous = row;
    }

    fill.fill (colour.withMultipliedAlpha (0.28f));
    line.fill (colour);
}

void dots::progress (juce::Graphics& g, juce::Rectangle<float> bounds, float proportion, juce::Colour colour)
{
    constexpr int n = 10;
    const float dot = bounds.getWidth() * 0.16f, radius = (bounds.getWidth() - dot) * 0.5f;
    const int lit = juce::jlimit (0, n, (int) (proportion * (float) n) + 1);

    for (int i = 0; i < n; ++i)
    {
        g.setColour (i < lit ? colour : colour.withMultipliedAlpha (0.28f));
        g.fillEllipse (juce::Rectangle<float> (dot, dot).withCentre (bounds.getCentre().getPointOnCircumference
                                                                       (radius, juce::MathConstants<float>::twoPi * (float) i / (float) n)));
    }
}

} // namespace sonora
