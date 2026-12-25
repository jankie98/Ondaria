/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "Surface.h"

namespace sonora
{

namespace
{
    void fillVertical (juce::Graphics& g, juce::Rectangle<float> r, float radius, juce::Colour top, juce::Colour bottom)
    {
        g.setGradientFill (juce::ColourGradient::vertical (top, r.getY(), bottom, r.getBottom()));
        g.fillRoundedRectangle (r, radius);
    }

    /** Ombra corta sotto una superficie: due strati bastano e non serve sfocare un'immagine. */
    void drop (juce::Graphics& g, juce::Rectangle<float> r, float radius)
    {
        g.setColour (colours::shadow.withMultipliedAlpha (0.45f));
        g.fillRoundedRectangle (r.translated (0.0f, 1.0f), radius);
        g.fillRoundedRectangle (r.expanded (0.5f, 0.0f).translated (0.0f, 1.5f), radius);
    }

    /** Filo di luce sul bordo alto, che segue gli angoli. */
    void topEdge (juce::Graphics& g, juce::Rectangle<float> r, float radius, juce::Colour c)
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (r.toNearestInt().removeFromTop (juce::roundToInt (juce::jmax (2.0f, radius))));
        g.setGradientFill (juce::ColourGradient::vertical (c, r.getY(), c.withAlpha (0.0f), r.getY() + juce::jmax (2.0f, radius)));
        g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
    }

    /** Ombra che cade dentro un incavo dal bordo alto. */
    void innerShadow (juce::Graphics& g, juce::Rectangle<float> r, float radius, float depth, juce::Colour c)
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (r.toNearestInt().removeFromTop (juce::roundToInt (juce::jmax (depth, radius))));
        g.setGradientFill (juce::ColourGradient::vertical (c, r.getY(), c.withAlpha (0.0f), r.getY() + depth));
        g.fillRoundedRectangle (r, radius);
    }
}

void surface::raised (juce::Graphics& g, juce::Rectangle<float> r, float radius, bool highlighted, bool down, juce::Colour fill)
{
    fill = theme::fill (fill);

    // L'ombra resta dentro i confini: un pulsante si ridisegna da solo
    r = r.withTrimmedBottom (1.5f).reduced (0.5f, 0.0f);
    const bool coloured = ! fill.isTransparent();
    auto top = coloured ? fill.brighter (0.12f) : colours::raisedTop;
    auto bottom = coloured ? fill : colours::raisedBottom;

    if (down)
        std::swap (top, bottom);
    else if (highlighted)
        top = top.brighter (0.10f), bottom = bottom.brighter (0.10f);

    if (! down)
        drop (g, r, radius);

    fillVertical (g, r, radius, top, bottom);

    if (! down)
        topEdge (g, r, radius, coloured ? juce::Colours::white.withAlpha (0.25f) : colours::edge);
}

void surface::panel (juce::Graphics& g, juce::Rectangle<float> r, float radius)
{
    // Una scheda morbida: l'ombra si allarga verso il basso, la luce arriva dall'alto
    r = r.withTrimmedBottom (4.0f).reduced (1.5f, 0.0f);
    g.setColour (colours::shadow.withMultipliedAlpha (0.22f));

    for (float spread : { 1.5f, 1.0f, 0.5f, 0.0f })
        g.fillRoundedRectangle (r.expanded (spread, 0.0f).withTrimmedTop (3.0f).translated (0.0f, 1.0f + spread * 2.0f), radius + spread);

    fillVertical (g, r, radius, colours::panelTop, colours::panelBottom);
    topEdge (g, r, radius, colours::edge);
}

void surface::well (juce::Graphics& g, juce::Rectangle<float> r, float radius, juce::Colour fill)
{
    // Il filo di luce sotto fa sembrare il bordo piu' alto del fondo
    g.setColour (colours::edge);
    g.fillRoundedRectangle (r, radius);
    r = r.withTrimmedBottom (1.0f);
    g.setColour (fill.isTransparent() ? colours::emptySlot : fill);
    g.fillRoundedRectangle (r, radius);
    innerShadow (g, r, radius, 4.0f, colours::shadow.withMultipliedAlpha (0.8f));
}

void surface::display (juce::Graphics& g, juce::Rectangle<float> r, float radius)
{
    g.setColour (colours::edge);
    g.fillRoundedRectangle (r, radius);
    r = r.withTrimmedBottom (1.0f);
    g.setColour (colours::display);
    g.fillRoundedRectangle (r, radius);
    innerShadow (g, r, radius, 6.0f, colours::shadow.withMultipliedAlpha (0.9f));
}

void surface::ring (juce::Graphics& g, juce::Rectangle<float> r, float radius, juce::Colour c, float thickness)
{
    if (theme::current() == theme::Kind::light)
    {
        thickness *= 1.5f;
    }
    else
    {
        g.setColour (c.withMultipliedAlpha (0.18f));
        g.drawRoundedRectangle (r.reduced (thickness * 1.6f), radius, thickness * 2.0f);
    }

    g.setColour (c);
    g.drawRoundedRectangle (r.reduced (thickness * 0.5f), radius, thickness);
}

void surface::led (juce::Graphics& g, juce::Point<float> centre, float diameter, juce::Colour c, bool on)
{
    // Accesa e' piena, spenta e' un anello vuoto: si distinguono anche senza vedere i colori
    const auto dot = juce::Rectangle<float> (diameter, diameter).withCentre (centre);
    const float line = juce::jmax (1.2f, diameter * 0.14f);

    if (on)
    {
        if (theme::current() == theme::Kind::dark)
        {
            const float glow = diameter * 0.95f;
            g.setGradientFill ({ c.withAlpha (0.55f), centre, c.withAlpha (0.0f), centre.translated (glow, 0.0f), true });
            g.fillEllipse (juce::Rectangle<float> (glow * 2.0f, glow * 2.0f).withCentre (centre));
        }

        g.setColour (colours::ink);
        g.fillEllipse (dot);
        g.setColour (theme::fill (c));
        g.fillEllipse (dot.reduced (line));
        return;
    }

    g.setColour (colours::textDim);
    g.drawEllipse (dot.reduced (line * 0.5f), line);
}

void surface::dial (juce::Graphics& g, juce::Rectangle<float> r, float startAngle, float endAngle, float from, float to, juce::Colour c, bool hot)
{
    // Dal centro in fuori: il cappuccio con la lancetta, l'arco del valore che lo abbraccia, le tacche a punti
    const auto centre = r.getCentre().translated (0.0f, -0.5f);
    const float outer = r.getWidth() * 0.5f, cap = outer * 0.68f, band = juce::jmax (2.5f, outer * 0.16f), radius = cap + band * 0.5f;
    const auto angleFor = [&] (float v) { return startAngle + v * (endAngle - startAngle); };
    const auto arc = [&] (float a, float b, juce::Colour colour)
    {
        juce::Path p;
        p.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, angleFor (a), angleFor (b), true);
        g.setColour (colour);
        g.strokePath (p, juce::PathStrokeType (band));
    };

    if (outer >= 13.0f)
    {
        constexpr int marks = 11;
        const float size = juce::jmax (1.4f, outer * 0.065f);
        g.setColour (colours::text.withMultipliedAlpha (0.75f));

        for (int i = 0; i < marks; ++i)
            g.fillEllipse (juce::Rectangle<float> (size, size).withCentre (centre.getPointOnCircumference (outer - size * 0.5f, angleFor ((float) i / (float) (marks - 1)))));
    }

    arc (0.0f, 1.0f, colours::ledOff.withMultipliedAlpha (0.22f));

    if (std::abs (to - from) > 0.002f)
        arc (juce::jmin (from, to), juce::jmax (from, to), hot ? c.brighter (0.15f) : c);

    // Il cappuccio, con l'ombra che lo stacca dalla scheda
    const auto disc = juce::Rectangle<float> (cap * 2.0f, cap * 2.0f).withCentre (centre);
    g.setColour (colours::shadow.withMultipliedAlpha (0.24f));

    for (float drop : { 1.0f, 2.0f, 3.2f })
        g.fillEllipse (disc.expanded (0.35f * drop).translated (0.0f, drop * juce::jmin (1.0f, outer / 20.0f)));

    g.setGradientFill (juce::ColourGradient::vertical (hot ? colours::knobTop.brighter (0.08f) : colours::knobTop, disc.getY(), colours::knobBottom, disc.getBottom()));
    g.fillEllipse (disc);
    g.setGradientFill (juce::ColourGradient::vertical (colours::edge, disc.getY(), colours::shadow.withMultipliedAlpha (0.35f), disc.getBottom()));
    g.drawEllipse (disc.reduced (0.5f), 1.0f);

    const float angle = angleFor (to);
    juce::Path hand;
    hand.startNewSubPath (centre.getPointOnCircumference (cap * 0.12f, angle));
    hand.lineTo (centre.getPointOnCircumference (cap * 0.80f, angle));
    g.setColour (colours::text);
    g.strokePath (hand, juce::PathStrokeType (juce::jmax (1.8f, outer * 0.085f), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void surface::dotted (juce::Graphics& g, float x0, float x1, float y)
{
    juce::RectangleList<float> marks;

    for (float x = std::round (x0); x < x1; x += 4.0f)
        marks.addWithoutMerging ({ x, std::round (y), 1.5f, 1.5f });

    g.setColour (colours::textDim.withMultipliedAlpha (0.55f));
    g.fillRectList (marks);
}

void surface::stripes (juce::Graphics& g, juce::Rectangle<float> r, float radius, bool highlighted)
{
    juce::Path shape;
    shape.addRoundedRectangle (r, radius);
    juce::Graphics::ScopedSaveState s (g);
    g.reduceClipRegion (shape);
    juce::Path lines;
    constexpr float pitch = 13.0f;

    for (float x = r.getX() - r.getHeight(); x < r.getRight(); x += pitch)
    {
        lines.startNewSubPath (x, r.getY());
        lines.lineTo (x + r.getHeight(), r.getBottom());
    }

    g.setColour (highlighted ? theme::fill (colours::accent).withAlpha (0.28f) : colours::textDim.withAlpha (0.13f));
    g.strokePath (lines, juce::PathStrokeType (5.0f));
}

void surface::wave (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour, const std::function<float (float, float)>& level, float lit)
{
    // Una colonna per punto: piu' fine di cosi' non si vedrebbe
    const int columns = juce::roundToInt (r.getWidth());
    juce::RectangleList<float> bright, dim;

    for (int i = 0; i < columns; ++i)
    {
        const float x0 = (float) i / (float) columns, x1 = (float) (i + 1) / (float) columns;
        const float h = juce::jmax (1.0f, r.getHeight() * juce::jlimit (0.0f, 1.0f, level (x0, x1)));
        (x0 < lit ? bright : dim).addWithoutMerging ({ r.getX() + (float) i, r.getCentreY() - h * 0.5f, 1.0f, h });
    }

    g.setColour (colour);
    g.fillRectList (bright);
    g.setColour (colour.withMultipliedAlpha (0.4f));
    g.fillRectList (dim);
}

void surface::curve (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, const std::function<float (float)>& yAt, float fillTo)
{
    if (r.getWidth() < 2.0f || r.getHeight() < 2.0f)
        return;

    juce::Graphics::ScopedSaveState s (g);
    g.reduceClipRegion (r.expanded (0.0f, 1.0f).toNearestInt());
    const auto toY = [&r] (float v) { return r.getBottom() - juce::jlimit (-0.1f, 1.1f, v) * r.getHeight(); };
    const float base = toY (juce::jlimit (0.0f, 1.0f, fillTo));
    juce::Path line, area;
    area.startNewSubPath (r.getX(), base);

    for (float x = 0.0f; x <= r.getWidth(); x += 1.0f)
    {
        const float y = toY (yAt (x / r.getWidth()));
        x > 0.0f ? line.lineTo (r.getX() + x, y) : line.startNewSubPath (r.getX(), y);
        area.lineTo (r.getX() + x, y);
    }

    if (fillTo >= 0.0f)
    {
        // Pieno vicino alla curva, svanisce verso la base
        area.lineTo (r.getRight(), base);
        area.closeSubPath();
        const bool centred = fillTo > 0.0f;
        juce::ColourGradient fade (c.withMultipliedAlpha (0.65f), 0.0f, r.getY(), c.withMultipliedAlpha (centred ? 0.65f : 0.08f), 0.0f, r.getBottom(), false);

        if (centred)
            fade.addColour (juce::jlimit (0.01, 0.99, (double) (1.0f - fillTo)), c.withMultipliedAlpha (0.08f));

        g.setGradientFill (fade);
        g.fillPath (area);
    }

    g.setColour (c);
    g.strokePath (line, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void surface::rail (juce::Graphics& g, juce::Rectangle<float> r, float position, bool vertical, juce::Colour fill)
{
    const float radius = juce::jmin (r.getWidth(), r.getHeight()) * 0.5f;
    g.setColour (colours::edge);
    g.fillRoundedRectangle (r.translated (0.0f, 1.0f), radius);

    // In piedi la guida e' tutta scura; sdraiata e' scura fino al cursore, e il resto e' grigio
    g.setColour (vertical ? colours::slot : colours::ledOff.withMultipliedAlpha (0.55f));
    g.fillRoundedRectangle (r, radius);

    if (vertical && fill.isTransparent())
        return;

    const auto done = vertical ? r.withTop (juce::jlimit (r.getY(), r.getBottom(), position)) : r.withRight (juce::jlimit (r.getX(), r.getRight(), position));
    g.setColour (fill.isTransparent() ? colours::slot : fill);
    g.fillRoundedRectangle (done, radius);
}

void surface::faderCap (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour line, bool vertical, bool hot)
{
    const float radius = 4.0f;
    g.setColour (colours::shadow.withMultipliedAlpha (0.35f));

    for (float drop : { 1.0f, 2.0f, 3.0f })
        g.fillRoundedRectangle (r.expanded (0.3f * drop, 0.0f).translated (0.0f, drop), radius);

    fillVertical (g, r, radius, hot ? colours::knobTop.brighter (0.08f) : colours::knobTop, colours::knobBottom);
    g.setGradientFill (juce::ColourGradient::vertical (colours::edge, r.getY(), colours::shadow.withMultipliedAlpha (0.4f), r.getBottom()));
    g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);

    g.setColour (line);
    g.fillRoundedRectangle (vertical ? r.withSizeKeepingCentre (r.getWidth() - 7.0f, 3.0f) : r.withSizeKeepingCentre (3.5f, r.getHeight() - 6.0f), 1.5f);
}

} // namespace sonora
