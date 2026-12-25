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
    r = r.withTrimmedBottom (1.5f).reduced (0.5f, 0.0f);
    drop (g, r, radius);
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
    innerShadow (g, r, radius, 6.0f, juce::Colours::black.withAlpha (0.5f));
}

void surface::ring (juce::Graphics& g, juce::Rectangle<float> r, float radius, juce::Colour c, float thickness)
{
    g.setColour (c.withMultipliedAlpha (0.18f));
    g.drawRoundedRectangle (r.reduced (thickness * 1.6f), radius, thickness * 2.0f);
    g.setColour (c);
    g.drawRoundedRectangle (r.reduced (thickness * 0.5f), radius, thickness);
}

void surface::led (juce::Graphics& g, juce::Point<float> centre, float diameter, juce::Colour c, bool on)
{
    const auto dot = juce::Rectangle<float> (diameter, diameter).withCentre (centre);

    if (on)
    {
        const float glow = diameter * 1.4f;
        g.setGradientFill ({ c.withAlpha (0.45f), centre, c.withAlpha (0.0f), centre.translated (glow, 0.0f), true });
        g.fillEllipse (juce::Rectangle<float> (glow * 2.0f, glow * 2.0f).withCentre (centre));
    }

    g.setColour (on ? c : colours::ledOff);
    g.fillEllipse (dot);
}

void surface::knob (juce::Graphics& g, juce::Rectangle<float> r, float angle, juce::Colour pointer)
{
    const auto centre = r.getCentre();
    const float radius = r.getWidth() * 0.5f;

    g.setColour (colours::shadow.withMultipliedAlpha (0.5f));
    g.fillEllipse (r.translated (0.0f, 1.0f));
    g.fillEllipse (r.expanded (0.5f).translated (0.0f, 2.0f));
    g.setGradientFill (juce::ColourGradient::vertical (colours::knobTop, r.getY(), colours::knobBottom, r.getBottom()));
    g.fillEllipse (r);

    // Luce sul bordo alto
    g.setGradientFill (juce::ColourGradient::vertical (colours::edge.withMultipliedAlpha (2.0f), r.getY(), colours::edge.withAlpha (0.0f), centre.y));
    g.drawEllipse (r.reduced (0.5f), 1.0f);

    g.setColour (pointer);
    g.drawLine ({ centre.getPointOnCircumference (radius * 0.42f, angle), centre.getPointOnCircumference (radius * 0.84f, angle) },
                juce::jmax (1.6f, radius * 0.15f));
}

void surface::faderCap (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour line, bool vertical)
{
    g.setColour (colours::shadow.withMultipliedAlpha (0.6f));
    g.fillRoundedRectangle (r.translated (0.0f, 1.0f), 3.0f);
    g.fillRoundedRectangle (r.expanded (0.5f, 0.0f).translated (0.0f, 2.0f), 3.0f);
    fillVertical (g, r, 3.0f, colours::capTop, colours::capBottom);
    topEdge (g, r, 3.0f, juce::Colours::white.withAlpha (0.25f));

    g.setColour (line);
    g.fillRoundedRectangle (vertical ? r.reduced (3.0f, 0.0f).withSizeKeepingCentre (r.getWidth() - 6.0f, 2.0f)
                                     : r.withSizeKeepingCentre (2.0f, r.getHeight() - 6.0f), 1.0f);
}

} // namespace sonora
