/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "Widgets.h"
#include "Dots.h"
#include "Surface.h"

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

    Icon layers()
    {
        juce::Path p;
        p.startNewSubPath (0.5f, 0.12f); p.lineTo (0.92f, 0.36f); p.lineTo (0.5f, 0.60f); p.lineTo (0.08f, 0.36f); p.closeSubPath();
        p.startNewSubPath (0.08f, 0.62f); p.lineTo (0.5f, 0.86f); p.lineTo (0.92f, 0.62f);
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

    Icon command()
    {
        juce::Path p;
        p.startNewSubPath (0.1f, 0.22f); p.lineTo (0.42f, 0.5f); p.lineTo (0.1f, 0.78f);
        p.startNewSubPath (0.52f, 0.8f); p.lineTo (0.92f, 0.8f);
        return { p, false };
    }

    Icon microphone()
    {
        juce::Path p;
        p.addRoundedRectangle (0.36f, 0.05f, 0.28f, 0.52f, 0.14f);
        p.startNewSubPath (0.2f, 0.42f); p.cubicTo (0.2f, 0.85f, 0.8f, 0.85f, 0.8f, 0.42f);
        p.startNewSubPath (0.5f, 0.75f); p.lineTo (0.5f, 0.96f);
        return { p, false };
    }

    Icon split()
    {
        juce::Path p;
        p.startNewSubPath (0.5f, 0.05f); p.lineTo (0.5f, 0.95f);
        p.startNewSubPath (0.24f, 0.25f); p.lineTo (0.24f, 0.75f);
        p.startNewSubPath (0.76f, 0.25f); p.lineTo (0.76f, 0.75f);
        p.startNewSubPath (0.05f, 0.4f); p.lineTo (0.05f, 0.6f);
        p.startNewSubPath (0.95f, 0.4f); p.lineTo (0.95f, 0.6f);
        return { p, false };
    }

    Icon duplicate()
    {
        juce::Path p;
        p.addRoundedRectangle (0.06f, 0.06f, 0.56f, 0.56f, 0.08f);
        p.startNewSubPath (0.76f, 0.38f); p.lineTo (0.94f, 0.38f); p.lineTo (0.94f, 0.94f); p.lineTo (0.38f, 0.94f); p.lineTo (0.38f, 0.76f);
        return { p, false };
    }

    Icon swap()
    {
        juce::Path p;
        p.startNewSubPath (0.1f, 0.32f); p.lineTo (0.88f, 0.32f);
        p.startNewSubPath (0.7f, 0.14f); p.lineTo (0.88f, 0.32f); p.lineTo (0.7f, 0.5f);
        p.startNewSubPath (0.9f, 0.7f); p.lineTo (0.12f, 0.7f);
        p.startNewSubPath (0.3f, 0.52f); p.lineTo (0.12f, 0.7f); p.lineTo (0.3f, 0.88f);
        return { p, false };
    }

    Icon copy()
    {
        juce::Path p;
        p.addRoundedRectangle (0.32f, 0.26f, 0.58f, 0.68f, 0.08f);
        p.startNewSubPath (0.2f, 0.72f); p.lineTo (0.1f, 0.72f); p.lineTo (0.1f, 0.06f); p.lineTo (0.66f, 0.06f); p.lineTo (0.66f, 0.14f);
        return { p, false };
    }

    Icon paste()
    {
        juce::Path p;
        p.addRoundedRectangle (0.14f, 0.14f, 0.72f, 0.8f, 0.08f);
        p.addRoundedRectangle (0.34f, 0.04f, 0.32f, 0.18f, 0.05f);
        return { p, false };
    }

    Icon mute()
    {
        juce::Path p;
        p.startNewSubPath (0.05f, 0.36f); p.lineTo (0.22f, 0.36f); p.lineTo (0.48f, 0.12f); p.lineTo (0.48f, 0.88f);
        p.lineTo (0.22f, 0.64f); p.lineTo (0.05f, 0.64f); p.closeSubPath();
        p.startNewSubPath (0.65f, 0.36f); p.lineTo (0.95f, 0.66f);
        p.startNewSubPath (0.95f, 0.36f); p.lineTo (0.65f, 0.66f);
        return { p, false };
    }

    Icon trash()
    {
        juce::Path p;
        p.startNewSubPath (0.12f, 0.24f); p.lineTo (0.88f, 0.24f);
        p.startNewSubPath (0.38f, 0.24f); p.lineTo (0.38f, 0.08f); p.lineTo (0.62f, 0.08f); p.lineTo (0.62f, 0.24f);
        p.startNewSubPath (0.22f, 0.24f); p.lineTo (0.28f, 0.92f); p.lineTo (0.72f, 0.92f); p.lineTo (0.78f, 0.24f);
        return { p, false };
    }

    Icon save()
    {
        juce::Path p;
        p.startNewSubPath (0.5f, 0.08f); p.lineTo (0.5f, 0.66f);
        p.startNewSubPath (0.26f, 0.42f); p.lineTo (0.5f, 0.66f); p.lineTo (0.74f, 0.42f);
        p.startNewSubPath (0.12f, 0.92f); p.lineTo (0.88f, 0.92f);
        return { p, false };
    }

    Icon check()
    {
        juce::Path p;
        p.startNewSubPath (0.1f, 0.54f); p.lineTo (0.38f, 0.82f); p.lineTo (0.9f, 0.22f);
        return { p, false };
    }

    Icon settings()
    {
        juce::Path p;
        p.startNewSubPath (0.06f, 0.28f); p.lineTo (0.54f, 0.28f);
        p.addEllipse (0.54f, 0.14f, 0.28f, 0.28f);
        p.startNewSubPath (0.82f, 0.28f); p.lineTo (0.94f, 0.28f);
        p.startNewSubPath (0.06f, 0.72f); p.lineTo (0.18f, 0.72f);
        p.addEllipse (0.18f, 0.58f, 0.28f, 0.28f);
        p.startNewSubPath (0.46f, 0.72f); p.lineTo (0.94f, 0.72f);
        return { p, false };
    }

    Icon sidePanel()
    {
        juce::Path p;
        p.addRoundedRectangle (0.06f, 0.14f, 0.88f, 0.72f, 0.12f);
        p.startNewSubPath (0.38f, 0.14f); p.lineTo (0.38f, 0.86f);
        return { p, false };
    }

    Icon more()
    {
        juce::Path p;

        for (float x : { 0.14f, 0.5f, 0.86f })
            p.addEllipse (x - 0.1f, 0.4f, 0.2f, 0.2f);

        return { p, true };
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
    // Coordinate dell'icona, su un quadrato di 512. La piastrella segue il tema, e con lei l'onda:
    // chiara sul nero, piu' carica sul bianco
    const bool light = theme::current() == theme::Kind::light;
    const auto place = juce::AffineTransform::scale (area.getWidth() / 512.0f, area.getHeight() / 512.0f)
                                             .translated (area.getX(), area.getY());
    const float scale = area.getWidth() / 512.0f;
    // Piccolo com'e' nella barra, il tratto dell'icona sarebbe troppo sottile
    const float weight = area.getWidth() < 48.0f ? 1.3f : 1.0f;

    g.setGradientFill ({ juce::Colour (light ? 0xfffafafb : 0xff25262b), area.getTopLeft(), juce::Colour (light ? 0xffe4e5e7 : 0xff131417), area.getBottomRight(), false });
    g.fillRoundedRectangle (area, 112.0f * scale);

    g.setColour (juce::Colour (light ? 0xff3557d6 : 0xff7c9cff).withAlpha (0.18f * weight));
    g.drawEllipse (juce::Rectangle<float> (106.0f, 106.0f, 300.0f, 300.0f).transformedBy (place), 10.0f * scale * weight);

    juce::Path wave;
    wave.startNewSubPath (96.0f, 256.0f);
    wave.cubicTo (136.0f, 256.0f, 146.0f, 156.0f, 186.0f, 156.0f);
    wave.cubicTo (226.0f, 156.0f, 236.0f, 356.0f, 276.0f, 356.0f);
    wave.cubicTo (316.0f, 356.0f, 326.0f, 196.0f, 356.0f, 196.0f);
    wave.cubicTo (386.0f, 196.0f, 396.0f, 256.0f, 416.0f, 256.0f);
    wave.applyTransform (place);

    auto gradient = juce::ColourGradient::horizontal (juce::Colour (light ? 0xff0c9c8a : 0xff5ee6d0), area.getX() + 96.0f * scale,
                                                      juce::Colour (light ? 0xff8a45d6 : 0xffc08cff), area.getX() + 416.0f * scale);
    gradient.addColour (0.5, juce::Colour (light ? 0xff3557d6 : 0xff7c9cff));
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
    const auto r = getLocalBounds().toFloat();
    const auto active = theme::follow (activeColour);
    juce::Graphics::ScopedSaveState state (g);

    const bool on = getToggleState() && ! led;

    if (drawsBackground)
    {
        // Acceso prende una tinta del suo colore, spento e' grigio, disabilitato e' solo un contorno
        if (isEnabled())
        {
            surface::raised (g, r, radius, highlighted, down, on ? colours::background.interpolatedWith (theme::fill (active), 0.24f) : juce::Colour());
        }
        else
        {
            g.setColour (colours::outline.withAlpha (0.6f));
            g.drawRoundedRectangle (r.withTrimmedBottom (1.5f).reduced (1.0f, 0.5f), radius, 1.0f);
        }
    }
    else if ((highlighted || down || on) && isEnabled())
    {
        g.setColour (on ? colours::background.interpolatedWith (theme::fill (active), 0.24f) : down ? colours::hover.brighter (0.08f) : colours::hover);
        g.fillRoundedRectangle (r, radius);
    }

    if (led)
        return surface::led (g, r.getCentre(), 12.0f, activeColour, getToggleState());

    const auto size = iconSize > 0.0f ? iconSize : juce::jmin (r.getWidth(), r.getHeight()) * 0.42f;
    auto colour = on ? theme::readable (active) : highlighted && isEnabled() ? colours::text : theme::follow (iconColour);

    if (! isEnabled())
        colour = colour.withMultipliedAlpha (0.35f);

    icons::draw (g, icon, r.withTrimmedBottom (drawsBackground ? 1.0f : 0.0f).withSizeKeepingCentre (size, size), colour);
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
    const auto bg = getToggleState() ? theme::follow (onBackground) : theme::follow (baseColour);

    // I grigi sono materiale, i colori dicono uno stato: acceso, in registrazione...
    if (! bg.isTransparent())
    {
        // Disabilitato non sembra piu' una cosa da premere: resta solo il contorno
        if (isEnabled())
        {
            surface::raised (g, r, metrics::radius, highlighted, down, theme::isNeutral (bg) ? juce::Colour() : bg);
        }
        else
        {
            g.setColour (colours::outline.withAlpha (0.6f));
            g.drawRoundedRectangle (r.withTrimmedBottom (1.5f).reduced (1.0f, 0.5f), metrics::radius, 1.0f);
        }
    }
    else if ((highlighted || down) && isEnabled())
    {
        g.setColour (down ? colours::hover.brighter (0.1f) : colours::hover);
        g.fillRoundedRectangle (r, metrics::radius);
    }

    // Il testo scuro sta bene sui colori chiari del tema scuro; altrove diventa bianco
    const auto active = onText == colours::ink ? theme::textOn (bg) : theme::follow (onText);
    const bool coloured = ! bg.isTransparent() && ! theme::isNeutral (bg);
    const auto colour = ! isEnabled() ? (coloured ? theme::textOn (bg) : colours::textDim).withMultipliedAlpha (0.6f)
                      : getToggleState() ? active : coloured ? theme::textOn (bg)
                      : highlighted && offText != colours::displayText ? colours::text : theme::follow (offText);
    g.setColour (colour);

    const auto font = fonts::ui (fontSize, getToggleState() ? fonts::Weight::medium : fonts::Weight::regular);
    g.setFont (font);

    if (icon.path.isEmpty())
    {
        g.drawText (getButtonText(), getLocalBounds(), juce::Justification::centred, true);
        return;
    }

    constexpr float iconSize = 14.0f, iconGap = 7.0f;
    const float textWidth = juce::GlyphArrangement::getStringWidth (font, getButtonText()) + 2.0f;
    const bool showText = getButtonText().isNotEmpty() && iconSize + iconGap + textWidth <= r.getWidth() - 8.0f;
    auto content = r.withSizeKeepingCentre (showText ? iconSize + iconGap + textWidth : iconSize, r.getHeight());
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

juce::String DragNumber::getDisplayText() const
{
    if (toText != nullptr)
        return toText (value);

    // Le cifre dopo la virgola compaiono solo se contano
    const juce::String number (value, decimals);
    return decimals > 0 ? number.trimCharactersAtEnd ("0").trimCharactersAtEnd (".") : number;
}

void DragNumber::paint (juce::Graphics& g)
{
    if (! onDisplay)
        surface::well (g, getLocalBounds().toFloat());

    if (editor != nullptr)
        return;

    auto r = getLocalBounds().reduced (8, 0);
    auto number = toText != nullptr ? toText (value) : juce::String (value, decimals);

    if (onDisplay)
    {
        number = getDisplayText();

        if (isMouseOverOrDragging())
        {
            g.setColour (colours::displayText.withAlpha (0.07f));
            g.fillRoundedRectangle (getLocalBounds().toFloat(), 4.0f);
        }

        const float width = (float) getWidth();
        dots::text (g, number, getLocalBounds().toFloat(), dots::textWidth (number, 3.0f) <= width ? displayPitch : 2.0f,
                    colours::displayWarm, juce::Justification::centredRight, juce::Colour());
        return;
    }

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
    editor->setText (toText != nullptr ? toText (value) : juce::String (value, decimals), false);
    editor->selectAll();
    editor->setInputRestrictions (8, fromText != nullptr ? "" : "0123456789.,");

    auto finish = [this] (bool apply)
    {
        if (editor == nullptr)
            return;

        if (apply && fromText != nullptr)
        {
            if (const auto v = fromText (editor->getText()))
                setValue (*v);
        }
        else if (apply)
        {
            setValue (editor->getText().replaceCharacter (',', '.').getDoubleValue());
        }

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
    for (int ch = 0; ch < 2; ++ch)
    {
        const float target = measurer != nullptr ? client.getAndClearAudioLevel (ch).dB : -100.0f;
        // Salita immediata, discesa morbida.
        levels[ch] = target > levels[ch] ? target : juce::jmax (-100.0f, levels[ch] - 1.6f);

        // Picco: resta fermo un attimo, poi scende piano
        if (levels[ch] >= peaks[ch])
        {
            peaks[ch] = levels[ch];
            peakHold[ch] = 30;
        }
        else if (peakHold[ch] > 0)
        {
            --peakHold[ch];
        }
        else if (peaks[ch] > -100.0f)
        {
            peaks[ch] = juce::jmax (-100.0f, peaks[ch] - 0.8f);
        }
    }

    if (mono)
    {
        levels[0] = juce::jmax (levels[0], levels[1]);
        peaks[0] = juce::jmax (peaks[0], peaks[1]);
    }

    // Si ridisegna solo quando si accende o si spegne un puntino
    const std::array<int, 4> now { dotsFor (levels[0]), dotsFor (levels[1]), dotsFor (peaks[0]), dotsFor (peaks[1]) };

    if (now != shown)
    {
        shown = now;
        repaint();
    }
}

float LevelMeter::pitch() const
{
    const int length = horizontal ? getWidth() : getHeight();
    return length >= 110 ? 6.0f : 5.0f;
}

int LevelMeter::dotsFor (float db) const
{
    // Scala da -60 a +6 dB
    const float n = std::floor ((float) (horizontal ? getWidth() : getHeight()) / pitch());
    return juce::roundToInt (juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 66.0f) * n);
}

void LevelMeter::paint (juce::Graphics& g)
{
    const int numBars = mono ? 1 : 2;
    const auto r = getLocalBounds().toFloat();
    const float thickness = ((horizontal ? r.getHeight() : r.getWidth()) - (float) (numBars - 1) * 2.0f) / (float) numBars;
    const float step = pitch(), dot = juce::jmin (thickness, step - 1.2f);
    const int n = (int) ((horizontal ? r.getWidth() : r.getHeight()) / step);
    const int yellow = dotsFor (-12.0f), red = dotsFor (0.0f);

    if (horizontal && mono)
    {
        // Nell'intestazione delle tracce e' un filo pieno: a puntini sono solo i display
        const auto line = r.withSizeKeepingCentre (r.getWidth(), juce::jmin (3.0f, r.getHeight()));
        const auto part = [&] (int from, int to, juce::Colour c)
        {
            if (to <= from)
                return;

            g.setColour (c);
            g.fillRect (line.withLeft (line.getX() + line.getWidth() * (float) from / (float) n).withRight (line.getX() + line.getWidth() * (float) to / (float) n));
        };

        const int level = dotsFor (levels[0]);
        g.setColour (colours::ledOff.withMultipliedAlpha (0.6f));
        g.fillRoundedRectangle (line, 1.5f);
        part (0, juce::jmin (level, yellow), juce::Colour (0xff3ecf74));
        part (yellow, juce::jmin (level, red), juce::Colour (0xfff2c14b));
        part (red, level, juce::Colour (0xfff26a5e));
        return;
    }

    for (int ch = 0; ch < numBars; ++ch)
    {
        const float offset = (float) ch * (thickness + 2.0f);
        dots::Grid grid (g, horizontal ? juce::Point<float> (r.getX(), r.getY() + offset) : juce::Point<float> (r.getX() + offset, r.getY()),
                         horizontal ? step : thickness, horizontal ? thickness : step, dot);

        // Dal basso verso l'alto, o da sinistra a destra
        const auto add = [&] (int from, int to)
        {
            if (to > from)
                horizontal ? grid.add (from, 0, to - from) : grid.add (0, n - to, 1, to - from);
        };

        const int level = dotsFor (levels[ch]), peak = dotsFor (peaks[ch]);
        add (level, n);                                             grid.fill (colours::ledOff.withMultipliedAlpha (0.6f));
        add (0, juce::jmin (level, yellow));                        grid.fill (juce::Colour (0xff3ecf74));
        add (yellow, juce::jmin (level, red));                      grid.fill (juce::Colour (0xfff2c14b));
        add (red, level);                                           grid.fill (juce::Colour (0xfff26a5e));

        if (peak > level && peak > 0)
        {
            add (peak - 1, peak);
            grid.fill ((peaks[ch] > 0.0f ? colours::record : colours::text).withAlpha (peakHold[ch] > 0 ? 1.0f : 0.6f));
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
