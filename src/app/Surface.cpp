/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "Surface.h"

namespace sonora
{

void surface::raised (juce::Graphics& g, juce::Rectangle<float> r, float radius, bool highlighted, bool down, juce::Colour fill)
{
    fill = theme::fill (fill);
    r = r.withTrimmedBottom (1.5f).reduced (0.5f, 0.0f);
    auto c = fill.isTransparent() ? colours::raised : fill;
    const bool light = theme::current() == theme::Kind::light;

    if (down)
        c = c.interpolatedWith (colours::text, 0.14f);
    else if (highlighted)
        c = c.interpolatedWith (light && fill.isTransparent() ? juce::Colours::white : colours::text, 0.07f);

    g.setColour (c);
    g.fillRoundedRectangle (r, radius + 2.0f);
}

void surface::panel (juce::Graphics& g, juce::Rectangle<float> r, float radius)
{
    g.setColour (colours::card);
    g.fillRoundedRectangle (r.withTrimmedBottom (4.0f).reduced (1.5f, 0.0f), radius + 2.0f);
}

void surface::veil (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black.withAlpha (theme::current() == theme::Kind::light ? 0.28f : 0.5f));
}

void surface::sheet (juce::Graphics& g, juce::Rectangle<float> r, float radius)
{
    juce::Path shape;
    shape.addRoundedRectangle (r, radius);
    juce::DropShadow (juce::Colours::black.withAlpha (0.35f), 36, { 0, 12 }).drawForPath (g, shape);
    g.setColour (colours::background);
    g.fillPath (shape);
}

void surface::well (juce::Graphics& g, juce::Rectangle<float> r, float radius, juce::Colour fill)
{
    g.setColour (fill.isTransparent() ? colours::emptySlot : fill);
    g.fillRoundedRectangle (r, radius + 2.0f);
}

void surface::display (juce::Graphics& g, juce::Rectangle<float> r, float radius)
{
    g.setColour (colours::display);
    g.fillRoundedRectangle (r, radius + 2.0f);
}

void surface::ring (juce::Graphics& g, juce::Rectangle<float> r, float radius, juce::Colour c, float thickness)
{
    thickness = juce::jmin (thickness, 1.5f);
    g.setColour (c);
    g.drawRoundedRectangle (r.reduced (thickness * 0.5f), radius + 2.0f, thickness);
}

void surface::led (juce::Graphics& g, juce::Point<float> centre, float diameter, juce::Colour c, bool on)
{
    // Accesa e' piena, spenta e' un anello vuoto: si distinguono anche senza vedere i colori
    const auto dot = juce::Rectangle<float> (diameter, diameter).withCentre (centre).reduced (diameter * 0.12f);

    if (on)
    {
        g.setColour (theme::fill (c));
        g.fillEllipse (dot);
        return;
    }

    g.setColour (colours::ledOff);
    g.drawEllipse (dot.reduced (0.7f), 1.4f);
}

void surface::dial (juce::Graphics& g, juce::Rectangle<float> r, float startAngle, float endAngle, float from, float to, juce::Colour c, bool hot)
{
    // Dal centro in fuori: il cappuccio con la lancetta, l'arco del valore che lo abbraccia, le tacche a punti
    const auto centre = r.getCentre().translated (0.0f, -0.5f);
    const float outer = r.getWidth() * 0.5f, cap = outer * 0.62f, band = juce::jmax (2.5f, outer * 0.13f), radius = cap + band * 1.35f;
    const auto angleFor = [&] (float v) { return startAngle + v * (endAngle - startAngle); };
    const auto arc = [&] (float a, float b, juce::Colour colour)
    {
        juce::Path p;
        p.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, angleFor (a), angleFor (b), true);
        g.setColour (colour);
        g.strokePath (p, juce::PathStrokeType (band, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };

    if (outer >= 24.0f)
    {
        constexpr int marks = 11;
        const float size = juce::jmax (1.3f, outer * 0.05f);
        g.setColour (colours::textDim.withMultipliedAlpha (0.7f));

        for (int i = 0; i < marks; ++i)
            g.fillEllipse (juce::Rectangle<float> (size, size).withCentre (centre.getPointOnCircumference (outer - size * 0.5f, angleFor ((float) i / (float) (marks - 1)))));
    }

    arc (0.0f, 1.0f, colours::ledOff.withMultipliedAlpha (0.35f));

    if (std::abs (to - from) > 0.002f)
        arc (juce::jmin (from, to), juce::jmax (from, to), hot ? c.brighter (0.15f) : c);

    const auto disc = juce::Rectangle<float> (cap * 2.0f, cap * 2.0f).withCentre (centre);
    g.setColour (hot ? colours::knob.brighter (0.1f) : colours::knob);
    g.fillEllipse (disc);

    const float angle = angleFor (to);
    juce::Path hand;
    hand.startNewSubPath (centre.getPointOnCircumference (cap * 0.12f, angle));
    hand.lineTo (centre.getPointOnCircumference (cap * 0.80f, angle));
    g.setColour (colours::text);
    g.strokePath (hand, juce::PathStrokeType (juce::jmax (1.8f, outer * 0.085f), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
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
    // Un filo dello sfondo intorno lo stacca dalla guida, senza ombre
    g.setColour (colours::card);
    g.fillRoundedRectangle (r.expanded (1.5f), 6.0f);
    g.setColour (hot ? colours::knob.brighter (0.12f) : colours::knob);
    g.fillRoundedRectangle (r, 4.5f);

    g.setColour (line);
    g.fillRoundedRectangle (vertical ? r.withSizeKeepingCentre (r.getWidth() - 7.0f, 3.0f) : r.withSizeKeepingCentre (3.5f, r.getHeight() - 6.0f), 1.5f);
}

} // namespace sonora
