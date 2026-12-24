/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "Widgets.h"

namespace te = tracktion;

namespace sonora
{

//==============================================================================
namespace icons
{
    Icon play()
    {
        juce::Path p;
        p.addTriangle (0.2f, 0.1f, 0.9f, 0.5f, 0.2f, 0.9f);
        return { p, true };
    }

    Icon stop()
    {
        juce::Path p;
        p.addRoundedRectangle (0.15f, 0.15f, 0.7f, 0.7f, 0.1f);
        return { p, true };
    }

    Icon record()
    {
        juce::Path p;
        p.addEllipse (0.12f, 0.12f, 0.76f, 0.76f);
        return { p, true };
    }

    Icon search()
    {
        juce::Path p;
        p.addEllipse (0.08f, 0.08f, 0.62f, 0.62f);
        p.startNewSubPath (0.62f, 0.62f);
        p.lineTo (0.92f, 0.92f);
        return { p, false };
    }

    Icon plus()
    {
        juce::Path p;
        p.startNewSubPath (0.5f, 0.15f); p.lineTo (0.5f, 0.85f);
        p.startNewSubPath (0.15f, 0.5f); p.lineTo (0.85f, 0.5f);
        return { p, false };
    }

    Icon undo()
    {
        juce::Path p;
        p.startNewSubPath (0.3f, 0.2f);
        p.lineTo (0.1f, 0.4f);
        p.lineTo (0.3f, 0.6f);
        p.startNewSubPath (0.1f, 0.4f);
        p.lineTo (0.62f, 0.4f);
        p.quadraticTo (0.92f, 0.4f, 0.92f, 0.65f);
        p.quadraticTo (0.92f, 0.88f, 0.62f, 0.88f);
        p.lineTo (0.4f, 0.88f);
        return { p, false };
    }

    Icon redo()
    {
        auto i = undo();
        i.path.applyTransform (juce::AffineTransform::scale (-1.0f, 1.0f).translated (1.0f, 0.0f));
        return i;
    }

    Icon metronome()
    {
        juce::Path p;
        p.startNewSubPath (0.38f, 0.1f);
        p.lineTo (0.62f, 0.1f);
        p.lineTo (0.82f, 0.9f);
        p.lineTo (0.18f, 0.9f);
        p.closeSubPath();
        p.startNewSubPath (0.5f, 0.72f);
        p.lineTo (0.78f, 0.28f);
        return { p, false };
    }

    Icon keyboard()
    {
        juce::Path p;
        p.addRoundedRectangle (0.05f, 0.22f, 0.9f, 0.56f, 0.08f);

        for (float x : { 0.275f, 0.5f, 0.725f })
        {
            p.startNewSubPath (x, 0.22f);
            p.lineTo (x, 0.78f);
        }

        return { p, false };
    }

    Icon menu()
    {
        juce::Path p;

        for (float y : { 0.25f, 0.5f, 0.75f })
        {
            p.startNewSubPath (0.15f, y);
            p.lineTo (0.85f, y);
        }

        return { p, false };
    }

    Icon close()
    {
        juce::Path p;
        p.startNewSubPath (0.22f, 0.22f); p.lineTo (0.78f, 0.78f);
        p.startNewSubPath (0.78f, 0.22f); p.lineTo (0.22f, 0.78f);
        return { p, false };
    }

    Icon power()
    {
        juce::Path p;
        p.addCentredArc (0.5f, 0.55f, 0.36f, 0.36f, 0.0f,
                         juce::MathConstants<float>::pi * 0.22f, juce::MathConstants<float>::pi * 1.78f, true);
        p.startNewSubPath (0.5f, 0.08f);
        p.lineTo (0.5f, 0.5f);
        return { p, false };
    }

    Icon folder()
    {
        juce::Path p;
        p.startNewSubPath (0.08f, 0.2f);
        p.lineTo (0.4f, 0.2f);
        p.lineTo (0.5f, 0.32f);
        p.lineTo (0.92f, 0.32f);
        p.lineTo (0.92f, 0.82f);
        p.lineTo (0.08f, 0.82f);
        p.closeSubPath();
        return { p, false };
    }

    Icon capture()
    {
        // Freccia che torna indietro attorno a un punto: "prendi quello che e' appena passato"
        juce::Path p;
        p.addCentredArc (0.5f, 0.5f, 0.34f, 0.34f, 0.0f, -2.2f, 2.2f, true);
        const juce::Point<float> tip (0.5f + 0.34f * std::sin (-2.2f), 0.5f - 0.34f * std::cos (-2.2f));
        p.startNewSubPath (tip.translated (-0.02f, -0.17f));
        p.lineTo (tip);
        p.lineTo (tip.translated (0.17f, -0.02f));
        p.addEllipse (0.44f, 0.44f, 0.12f, 0.12f);
        return { p, false };
    }

    Icon automation()
    {
        // Una spezzata con i suoi punti, come una curva di automazione
        const juce::Point<float> pts[] = { { 0.14f, 0.7f }, { 0.38f, 0.32f }, { 0.62f, 0.58f }, { 0.86f, 0.28f } };
        juce::Path p;
        p.startNewSubPath (pts[0]);

        for (int i = 1; i < 4; ++i)
            p.lineTo (pts[i]);

        for (auto pt : pts)
            p.addEllipse (pt.x - 0.06f, pt.y - 0.06f, 0.12f, 0.12f);

        return { p, false };
    }

    Icon chevron (int direction)
    {
        juce::Path p;

        if (direction == 0)
        {
            p.startNewSubPath (0.2f, 0.35f); p.lineTo (0.5f, 0.65f); p.lineTo (0.8f, 0.35f);
        }
        else
        {
            const float tip = direction < 0 ? 0.3f : 0.7f;
            p.startNewSubPath (1.0f - tip, 0.15f); p.lineTo (tip, 0.5f); p.lineTo (1.0f - tip, 0.85f);
        }

        return { p, false };
    }

    Icon chevronUp()
    {
        juce::Path p;
        p.startNewSubPath (0.2f, 0.65f); p.lineTo (0.5f, 0.35f); p.lineTo (0.8f, 0.65f);
        return { p, false };
    }

    Icon expand()
    {
        juce::Path p;

        for (int corner = 0; corner < 4; ++corner)
        {
            const float x = corner % 2 == 0 ? 0.08f : 0.92f, y = corner < 2 ? 0.08f : 0.92f;
            p.startNewSubPath (x, y + (corner < 2 ? 0.26f : -0.26f));
            p.lineTo (x, y);
            p.lineTo (x + (corner % 2 == 0 ? 0.26f : -0.26f), y);
        }

        return { p, false };
    }

    Icon miniWindow()
    {
        juce::Path p;
        p.addRoundedRectangle (0.04f, 0.14f, 0.92f, 0.72f, 0.1f);
        p.addRectangle (0.54f, 0.48f, 0.26f, 0.2f);
        return { p, false };
    }

    Icon pin()
    {
        juce::Path p;
        p.startNewSubPath (0.32f, 0.08f); p.lineTo (0.68f, 0.08f);
        p.startNewSubPath (0.38f, 0.08f); p.lineTo (0.36f, 0.42f); p.lineTo (0.22f, 0.6f); p.lineTo (0.78f, 0.6f); p.lineTo (0.64f, 0.42f); p.lineTo (0.62f, 0.08f);
        p.startNewSubPath (0.5f, 0.6f); p.lineTo (0.5f, 0.95f);
        return { p, false };
    }

    Icon session()
    {
        juce::Path p;

        for (float x : { 0.06f, 0.56f })
            for (float y : { 0.06f, 0.56f })
                p.addRoundedRectangle (x, y, 0.38f, 0.38f, 0.08f);

        return { p, false };
    }

    Icon arrangement()
    {
        juce::Path p;
        p.addRoundedRectangle (0.02f, 0.08f, 0.56f, 0.2f, 0.06f);
        p.addRoundedRectangle (0.3f, 0.4f, 0.68f, 0.2f, 0.06f);
        p.addRoundedRectangle (0.14f, 0.72f, 0.5f, 0.2f, 0.06f);
        return { p, false };
    }

    Icon guitar()
    {
        // Cassa a otto in basso a sinistra, manico verso l'alto a destra
        juce::Path p;
        p.startNewSubPath (0.56f, 0.34f);
        p.cubicTo (0.44f, 0.24f, 0.32f, 0.34f, 0.32f, 0.44f);
        p.cubicTo (0.32f, 0.52f, 0.02f, 0.5f, 0.04f, 0.74f);
        p.cubicTo (0.06f, 0.92f, 0.2f, 0.98f, 0.32f, 0.96f);
        p.cubicTo (0.5f, 0.94f, 0.48f, 0.68f, 0.56f, 0.68f);
        p.cubicTo (0.68f, 0.68f, 0.76f, 0.56f, 0.66f, 0.44f);
        p.startNewSubPath (0.36f, 0.64f); p.lineTo (0.86f, 0.14f);
        p.startNewSubPath (0.76f, 0.08f); p.lineTo (0.92f, 0.24f);
        return { p, false };
    }

    Icon star()
    {
        juce::Path p;
        p.addStar ({ 0.5f, 0.53f }, 5, 0.22f, 0.48f, 0.0f);
        return { p, false };
    }

    Icon clock()
    {
        juce::Path p;
        p.addEllipse (0.08f, 0.08f, 0.84f, 0.84f);
        p.startNewSubPath (0.5f, 0.26f); p.lineTo (0.5f, 0.52f); p.lineTo (0.68f, 0.62f);
        return { p, false };
    }

    Icon devices()
    {
        // Due moduli in fila, come nella catena
        juce::Path p;
        p.addRoundedRectangle (0.04f, 0.16f, 0.4f, 0.68f, 0.08f);
        p.addRoundedRectangle (0.56f, 0.16f, 0.4f, 0.68f, 0.08f);
        p.addEllipse (0.17f, 0.3f, 0.14f, 0.14f);
        p.addEllipse (0.69f, 0.3f, 0.14f, 0.14f);
        return { p, false };
    }

    Icon plug()
    {
        juce::Path p;
        p.startNewSubPath (0.34f, 0.04f); p.lineTo (0.34f, 0.3f);
        p.startNewSubPath (0.66f, 0.04f); p.lineTo (0.66f, 0.3f);
        p.startNewSubPath (0.18f, 0.3f); p.lineTo (0.82f, 0.3f); p.lineTo (0.82f, 0.46f);
        p.cubicTo (0.82f, 0.82f, 0.18f, 0.82f, 0.18f, 0.46f);
        p.closeSubPath();
        p.startNewSubPath (0.5f, 0.74f); p.lineTo (0.5f, 0.97f);
        return { p, false };
    }

    Icon samples()
    {
        juce::Path p;
        const float heights[] { 0.2f, 0.56f, 0.88f, 0.44f, 0.68f, 0.24f };

        for (int i = 0; i < 6; ++i)
        {
            const float x = 0.08f + 0.168f * (float) i;
            p.startNewSubPath (x, 0.5f - heights[i] * 0.5f); p.lineTo (x, 0.5f + heights[i] * 0.5f);
        }

        return { p, false };
    }

    Icon amp()
    {
        juce::Path p;
        p.addRoundedRectangle (0.06f, 0.1f, 0.88f, 0.8f, 0.1f);
        p.startNewSubPath (0.06f, 0.34f); p.lineTo (0.94f, 0.34f);
        p.addEllipse (0.34f, 0.45f, 0.32f, 0.32f);
        return { p, false };
    }

    Icon distortion()
    {
        // Fulmine: un'onda tagliata, cosi' piccola, somiglierebbe a quella della modulazione
        juce::Path p;
        p.startNewSubPath (0.6f, 0.04f); p.lineTo (0.2f, 0.56f); p.lineTo (0.5f, 0.56f);
        p.lineTo (0.4f, 0.96f); p.lineTo (0.8f, 0.42f); p.lineTo (0.5f, 0.42f);
        p.closeSubPath();
        return { p, false };
    }

    Icon dynamics()
    {
        // Curva di un compressore: sale, poi piega
        juce::Path p;
        p.startNewSubPath (0.08f, 0.06f); p.lineTo (0.08f, 0.92f); p.lineTo (0.94f, 0.92f);
        p.startNewSubPath (0.24f, 0.76f); p.lineTo (0.56f, 0.38f); p.lineTo (0.92f, 0.24f);
        return { p, false };
    }

    Icon equaliser()
    {
        juce::Path p;
        const float knobs[] { 0.62f, 0.3f, 0.52f };

        for (int i = 0; i < 3; ++i)
        {
            const float x = 0.18f + 0.32f * (float) i, y = knobs[i];
            p.startNewSubPath (x, 0.06f); p.lineTo (x, y - 0.1f);
            p.addEllipse (x - 0.1f, y - 0.1f, 0.2f, 0.2f);
            p.startNewSubPath (x, y + 0.1f); p.lineTo (x, 0.94f);
        }

        return { p, false };
    }

    Icon modulation()
    {
        juce::Path p;
        p.startNewSubPath (0.04f, 0.5f);
        p.cubicTo (0.2f, -0.06f, 0.34f, -0.06f, 0.5f, 0.5f);
        p.cubicTo (0.66f, 1.06f, 0.8f, 1.06f, 0.96f, 0.5f);
        return { p, false };
    }

    Icon space()
    {
        // Un suono che si allarga
        juce::Path p;
        p.addEllipse (0.06f, 0.42f, 0.16f, 0.16f);

        for (float radius : { 0.28f, 0.52f, 0.76f })
            p.addCentredArc (0.14f, 0.5f, radius, radius, 0.0f, 0.95f, 2.19f, true);

        return { p, false };
    }

    Icon knob()
    {
        juce::Path p;
        p.addEllipse (0.1f, 0.1f, 0.8f, 0.8f);
        p.startNewSubPath (0.5f, 0.5f); p.lineTo (0.72f, 0.24f);
        return { p, false };
    }

    Icon headphones()
    {
        juce::Path p;
        p.addCentredArc (0.5f, 0.55f, 0.4f, 0.4f, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
        p.addRoundedRectangle (0.05f, 0.55f, 0.2f, 0.36f, 0.08f);
        p.addRoundedRectangle (0.75f, 0.55f, 0.2f, 0.36f, 0.08f);
        return { p, false };
    }

    Icon loop()
    {
        juce::Path p;
        p.startNewSubPath (0.2f, 0.62f);
        p.lineTo (0.2f, 0.32f);
        p.lineTo (0.78f, 0.32f);
        p.startNewSubPath (0.66f, 0.2f);
        p.lineTo (0.78f, 0.32f);
        p.lineTo (0.66f, 0.44f);
        p.startNewSubPath (0.8f, 0.38f);
        p.lineTo (0.8f, 0.68f);
        p.lineTo (0.22f, 0.68f);
        p.startNewSubPath (0.34f, 0.56f);
        p.lineTo (0.22f, 0.68f);
        p.lineTo (0.34f, 0.8f);
        return { p, false };
    }
}

void icons::draw (juce::Graphics& g, const Icon& icon, juce::Rectangle<float> area, juce::Colour c)
{
    auto p = icon.path;
    p.applyTransform (juce::AffineTransform::scale (area.getWidth(), area.getHeight()).translated (area.getX(), area.getY()));
    g.setColour (c);

    if (icon.filled)
        g.fillPath (p);
    else
        g.strokePath (p, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void drawLogo (juce::Graphics& g, juce::Rectangle<float> area)
{
    // Coordinate e colori dell'icona, su un quadrato di 512
    const auto place = juce::AffineTransform::scale (area.getWidth() / 512.0f, area.getHeight() / 512.0f)
                                             .translated (area.getX(), area.getY());
    const float scale = area.getWidth() / 512.0f;
    // Piccolo com'e' nella barra, il tratto dell'icona sarebbe troppo sottile
    const float weight = area.getWidth() < 48.0f ? 1.3f : 1.0f;

    g.setGradientFill ({ juce::Colour (0xff1b1f2b), area.getTopLeft(), juce::Colour (0xff0e1016), area.getBottomRight(), false });
    g.fillRoundedRectangle (area, 112.0f * scale);

    g.setColour (juce::Colour (0xff7c9cff).withAlpha (0.18f * weight));
    g.drawEllipse (juce::Rectangle<float> (106.0f, 106.0f, 300.0f, 300.0f).transformedBy (place), 10.0f * scale * weight);

    juce::Path wave;
    wave.startNewSubPath (96.0f, 256.0f);
    wave.cubicTo (136.0f, 256.0f, 146.0f, 156.0f, 186.0f, 156.0f);
    wave.cubicTo (226.0f, 156.0f, 236.0f, 356.0f, 276.0f, 356.0f);
    wave.cubicTo (316.0f, 356.0f, 326.0f, 196.0f, 356.0f, 196.0f);
    wave.cubicTo (386.0f, 196.0f, 396.0f, 256.0f, 416.0f, 256.0f);
    wave.applyTransform (place);

    auto gradient = juce::ColourGradient::horizontal (juce::Colour (0xff5ee6d0), area.getX() + 96.0f * scale,
                                                      juce::Colour (0xffc08cff), area.getX() + 416.0f * scale);
    gradient.addColour (0.5, juce::Colour (0xff7c9cff));
    g.setGradientFill (gradient);
    g.strokePath (wave, juce::PathStrokeType (34.0f * scale * weight, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

//==============================================================================
ResizeHandle::ResizeHandle (Edge e) : edge (e)
{
    setMouseCursor (e == Edge::right ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::UpDownResizeCursor);
    setTooltip ("Trascina per ridimensionare, doppio clic per la misura di partenza");
}

void ResizeHandle::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    const bool active = isMouseOverOrDragging();
    const bool vertical = edge == Edge::right;

    if (active)
    {
        g.setColour (colours::accent);
        g.fillRect (vertical ? r.withSizeKeepingCentre (2.0f, r.getHeight()) : r.withSizeKeepingCentre (r.getWidth(), 2.0f));
    }

    // Presa al centro, visibile anche senza il mouse sopra
    g.setColour (active ? colours::accent : colours::textDim.withAlpha (0.6f));
    g.fillRoundedRectangle (vertical ? r.withSizeKeepingCentre (4.0f, 36.0f) : r.withSizeKeepingCentre (36.0f, 4.0f), 2.0f);
}

void ResizeHandle::mouseDown (const juce::MouseEvent&)
{
    sizeAtStart = getExtent();
    moved = false;
    repaint();
}

void ResizeHandle::mouseDrag (const juce::MouseEvent& e)
{
    // Sullo schermo: la presa si muove insieme al bordo
    const auto delta = e.getScreenPosition() - e.getMouseDownScreenPosition();

    if (! moved && ! e.mouseWasDraggedSinceMouseDown())
        return;

    moved = true;
    setExtent (juce::jmax (1, sizeAtStart + (edge == Edge::right ? delta.x : -delta.y)));
}

void ResizeHandle::mouseUp (const juce::MouseEvent&)
{
    if (moved)
        onFinished();

    repaint();
}

void ResizeHandle::mouseDoubleClick (const juce::MouseEvent&)
{
    setExtent (0);
    onFinished();
}

//==============================================================================
IconButton::IconButton (const juce::String& name, Icon i)
    : juce::Button (name), icon (std::move (i))
{
    setTooltip (name);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void IconButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    auto r = getLocalBounds().toFloat();

    if (drawsBackground || highlighted || down)
    {
        g.setColour (down ? colours::hover.brighter (0.08f) : (highlighted ? colours::hover : colours::panel));
        g.fillRoundedRectangle (r, metrics::radius);
    }

    if (getToggleState())
    {
        g.setColour (theme::follow (activeColour).withAlpha (0.16f));
        g.fillRoundedRectangle (r, metrics::radius);
    }

    const auto size = juce::jmin (r.getWidth(), r.getHeight()) * 0.42f;
    auto colour = getToggleState() ? theme::follow (activeColour) : (highlighted ? colours::text : theme::follow (iconColour));

    if (! isEnabled())
        colour = colour.withMultipliedAlpha (0.35f);

    icons::draw (g, icon, r.withSizeKeepingCentre (size, size), colour);
}

//==============================================================================
FlatButton::FlatButton (const juce::String& buttonText, float initialFontSize)
    : juce::Button (buttonText), fontSize (initialFontSize)
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void FlatButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    auto r = getLocalBounds().toFloat();
    auto bg = getToggleState() ? theme::follow (onBackground) : theme::follow (baseColour);

    if (down)
        bg = (bg.isTransparent() ? colours::hover : bg).brighter (0.1f);
    else if (highlighted && ! getToggleState())
        bg = colours::hover;

    if (! bg.isTransparent())
    {
        g.setColour (bg);
        g.fillRoundedRectangle (r, metrics::radius);
    }

    // Il testo scuro sta bene sui colori chiari del tema scuro; altrove diventa bianco
    const auto active = onText == colours::ink ? theme::textOn (bg) : theme::follow (onText);
    g.setColour (getToggleState() ? active : (highlighted ? colours::text : colours::textMid));

    if (! isEnabled())
        g.setColour (colours::textDim.withMultipliedAlpha (0.6f));

    const auto font = fonts::ui (fontSize, getToggleState() ? fonts::Weight::medium : fonts::Weight::regular);
    g.setFont (font);

    if (icon.path.isEmpty())
    {
        g.drawText (getButtonText(), getLocalBounds(), juce::Justification::centred, true);
        return;
    }

    constexpr float iconSize = 14.0f, iconGap = 7.0f;
    const float textWidth = juce::GlyphArrangement::getStringWidth (font, getButtonText()) + 2.0f;
    const bool showText = iconSize + iconGap + textWidth <= r.getWidth() - 8.0f;
    auto content = r.withSizeKeepingCentre (showText ? iconSize + iconGap + textWidth : iconSize, r.getHeight());
    const auto colour = ! isEnabled() ? colours::textDim.withMultipliedAlpha (0.6f)
                                      : getToggleState() ? active : (highlighted ? colours::text : colours::textMid);
    icons::draw (g, icon, content.removeFromLeft (iconSize).withSizeKeepingCentre (iconSize, iconSize), colour);

    if (showText)
    {
        g.setColour (colour);
        g.drawText (getButtonText(), content.withTrimmedLeft (iconGap), juce::Justification::centredLeft, false);
    }
}

//==============================================================================
DragNumber::DragNumber (double minV, double maxV, double s, int d, juce::String suf)
    : minValue (minV), maxValue (maxV), step (s), value (minV), decimals (d), suffix (std::move (suf))
{
    setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    setWantsKeyboardFocus (false);
}

void DragNumber::setValue (double v, juce::NotificationType n)
{
    v = juce::jlimit (minValue, maxValue, std::round (v / step) * step);

    if (juce::approximatelyEqual (v, value))
        return;

    value = v;
    repaint();

    if (n != juce::dontSendNotification && onChange)
        onChange (value);
}

void DragNumber::paint (juce::Graphics& g)
{
    g.setColour (colours::panel);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), metrics::radius);

    if (editor != nullptr)
        return;

    auto r = getLocalBounds().reduced (8, 0);
    const auto number = juce::String (value, decimals);
    auto numberFont = fonts::mono (13.0f);
    auto suffixFont = fonts::ui (11.0f);

    const float suffixWidth = suffix.isEmpty() ? 0.0f
                                               : juce::GlyphArrangement::getStringWidth (suffixFont, suffix) + 5.0f;
    const float numberWidth = juce::GlyphArrangement::getStringWidth (numberFont, number);
    auto x = (float) r.getX() + ((float) r.getWidth() - numberWidth - suffixWidth) / 2.0f;

    g.setColour (colours::text);
    g.setFont (numberFont);
    g.drawText (number, juce::Rectangle<float> (x, 0.0f, numberWidth + 1.0f, (float) getHeight()), juce::Justification::centredLeft);

    if (suffix.isNotEmpty())
    {
        g.setColour (colours::textDim);
        g.setFont (suffixFont);
        g.drawText (suffix, juce::Rectangle<float> (x + numberWidth + 5.0f, 0.0f, suffixWidth, (float) getHeight()),
                    juce::Justification::centredLeft);
    }
}

void DragNumber::resized()
{
    if (editor != nullptr)
        editor->setBounds (getLocalBounds());
}

void DragNumber::mouseDown (const juce::MouseEvent&)
{
    dragStartValue = value;
}

void DragNumber::mouseDrag (const juce::MouseEvent& e)
{
    const double sensitivity = e.mods.isShiftDown() ? step * 0.1 : step;
    setValue (dragStartValue - e.getDistanceFromDragStartY() * juce::jmax (sensitivity, (maxValue - minValue) / 2000.0));
}

void DragNumber::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    setValue (value + (w.deltaY > 0 ? step : -step) * (decimals > 0 ? 10.0 : 1.0));
}

void DragNumber::mouseDoubleClick (const juce::MouseEvent&)
{
    editor = std::make_unique<juce::TextEditor>();
    editor->setFont (fonts::mono (13.0f));
    editor->setJustification (juce::Justification::centred);
    editor->setText (juce::String (value, decimals), false);
    editor->selectAll();
    editor->setInputRestrictions (8, "0123456789.,");

    auto finish = [this] (bool apply)
    {
        if (editor == nullptr)
            return;

        if (apply)
            setValue (editor->getText().replaceCharacter (',', '.').getDoubleValue());

        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer (this)]
        {
            if (safe != nullptr)
            {
                safe->editor.reset();
                safe->repaint();
            }
        });
    };

    editor->onReturnKey = [finish] { finish (true); };
    editor->onFocusLost = [finish] { finish (true); };
    editor->onEscapeKey = [finish] { finish (false); };

    addAndMakeVisible (*editor);
    resized();
    editor->grabKeyboardFocus();
}

//==============================================================================
LevelMeter::LevelMeter()
{
    setInterceptsMouseClicks (false, false);
    startTimerHz (30);
}

LevelMeter::~LevelMeter()
{
    setMeasurer (nullptr);
}

void LevelMeter::setMeasurer (te::LevelMeasurer* m)
{
    if (measurer == m)
        return;

    if (measurer != nullptr)
        measurer->removeClient (client);

    measurer = m;

    if (measurer != nullptr)
        measurer->addClient (client);
}

void LevelMeter::timerCallback()
{
    bool changed = false;

    for (int ch = 0; ch < 2; ++ch)
    {
        const float target = measurer != nullptr ? client.getAndClearAudioLevel (ch).dB : -100.0f;
        // Salita immediata, discesa morbida.
        const float next = target > levels[ch] ? target : juce::jmax (-100.0f, levels[ch] - 1.6f);

        if (! juce::approximatelyEqual (next, levels[ch]))
        {
            levels[ch] = next;
            changed = true;
        }

        // Picco: resta fermo un attimo, poi scende piano
        if (next >= peaks[ch])
        {
            peaks[ch] = next;
            peakHold[ch] = 30;
        }
        else if (peakHold[ch] > 0)
        {
            --peakHold[ch];
        }
        else if (peaks[ch] > -100.0f)
        {
            peaks[ch] = juce::jmax (-100.0f, peaks[ch] - 0.8f);
            changed = true;
        }
    }

    if (changed)
        repaint();
}

void LevelMeter::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    const float barWidth = mono ? r.getWidth() : (r.getWidth() - 2.0f) / 2.0f;

    for (int ch = 0; ch < (mono ? 1 : 2); ++ch)
    {
        auto bar = juce::Rectangle<float> (r.getX() + (float) ch * (barWidth + 2.0f), r.getY(), barWidth, r.getHeight());
        g.setColour (colours::panelLight);
        g.fillRoundedRectangle (bar, 2.0f);

        // Scala da -60 a +6 dB.
        const float proportion = juce::jlimit (0.0f, 1.0f, (levels[ch] + 60.0f) / 66.0f);

        if (proportion > 0.0f)
        {
            auto filled = bar.withTop (bar.getBottom() - bar.getHeight() * proportion);
            g.setColour (levels[ch] > 0.0f ? colours::record : (levels[ch] > -6.0f ? colours::warning : colours::play));
            g.fillRoundedRectangle (filled, 2.0f);
        }

        const float peak = juce::jlimit (0.0f, 1.0f, (peaks[ch] + 60.0f) / 66.0f);

        if (peak > 0.0f)
        {
            const float y = bar.getBottom() - bar.getHeight() * peak;
            const float alpha = peakHold[ch] > 0 ? 0.9f : juce::jmap (peak, 0.0f, 1.0f, 0.2f, 0.7f);
            g.setColour ((peaks[ch] > 0.0f ? colours::record : colours::text).withAlpha (alpha));
            g.fillRect (bar.getX(), juce::jmax (bar.getY(), y - 1.0f), bar.getWidth(), 1.5f);
        }
    }
}

//==============================================================================
void showRenameBox (juce::Component& parent, juce::Rectangle<int> area, const juce::String& current,
                    std::function<void (const juce::String&)> onDone)
{
    auto* ed = new juce::TextEditor();
    ed->setFont (fonts::ui (12.5f, fonts::Weight::medium));
    ed->setText (current, false);
    ed->selectAll();
    ed->setBounds (area);
    parent.addAndMakeVisible (ed);
    ed->grabKeyboardFocus();

    auto finish = [ed, onDone] (bool apply)
    {
        if (apply && ed->getText().trim().isNotEmpty())
            onDone (ed->getText().trim());

        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<juce::TextEditor> (ed)]
        {
            delete safe.getComponent();
        });
    };

    ed->onReturnKey = [finish] { finish (true); };
    ed->onEscapeKey = [finish] { finish (false); };
    ed->onFocusLost = [finish] { finish (true); };
}

} // namespace sonora
