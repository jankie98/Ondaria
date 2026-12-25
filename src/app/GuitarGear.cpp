/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "GuitarGear.h"
#include "devices/AmpDevices.h"
#include "devices/GuitarDevices.h"
#include "devices/NamDevice.h"
#include "session/GuitarRig.h"
#include "session/ParameterEdit.h"

namespace te = tracktion;

namespace sonora
{

namespace
{
    /** Un motivo ripetuto, disegnato al doppio: costa un solo riempimento. */
    void fillWithTile (juce::Graphics& g, juce::Rectangle<float> r, float radius, const juce::Image& tile)
    {
        juce::Graphics::ScopedSaveState s (g);
        juce::Path shape;
        shape.addRoundedRectangle (r, radius);
        g.setFillType (juce::FillType (tile, juce::AffineTransform::scale (0.5f).translated (r.getX(), r.getY())));
        g.fillPath (shape);
    }

    const juce::Image& clothTile()
    {
        static const auto tile = []
        {
            juce::Image i (juce::Image::ARGB, 14, 14, true);
            juce::Graphics g (i);
            g.setColour (juce::Colours::white.withAlpha (0.075f));

            for (float x : { -14.0f, 0.0f, 14.0f })
            {
                g.drawLine (x, 0.0f, x + 14.0f, 14.0f, 1.6f);
                g.drawLine (x + 14.0f, 0.0f, x, 14.0f, 1.6f);
            }

            return i;
        }();
        return tile;
    }

    const juce::Image& coveringTile()
    {
        static const auto tile = []
        {
            juce::Image i (juce::Image::ARGB, 8, 8, true);
            juce::Graphics g (i);
            g.setColour (juce::Colours::white.withAlpha (0.075f));
            g.fillEllipse (3.0f, 3.0f, 2.4f, 2.4f);
            return i;
        }();
        return tile;
    }

    void vertical (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour top, juce::Colour bottom)
    {
        g.setGradientFill (juce::ColourGradient::vertical (top, r.getY(), bottom, r.getBottom()));
    }

    /** Luce sul bordo alto e ombra su quello basso di un oggetto con gli angoli tondi. */
    void bevel (juce::Graphics& g, juce::Rectangle<float> r, float radius, float light, float dark)
    {
        juce::Graphics::ScopedSaveState s (g);
        vertical (g, r, juce::Colours::white.withAlpha (light), juce::Colours::black.withAlpha (dark));
        g.drawRoundedRectangle (r.reduced (0.75f), radius, 1.5f);
    }
}

//==============================================================================
void gear::covering (juce::Graphics& g, juce::Rectangle<float> r, float radius)
{
    r = r.withTrimmedBottom (2.0f);
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillRoundedRectangle (r.translated (0.0f, 2.0f), radius);
    vertical (g, r, juce::Colour (0xff31343b), juce::Colour (0xff26282e));
    g.fillRoundedRectangle (r, radius);
    fillWithTile (g, r, radius, coveringTile());
    bevel (g, r, radius, 0.14f, 0.25f);
}

void gear::cloth (juce::Graphics& g, juce::Rectangle<float> r, float radius, bool roundBottom)
{
    juce::Graphics::ScopedSaveState s (g);
    juce::Path shape;
    shape.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), r.getHeight(), radius, radius, true, true, roundBottom, roundBottom);
    g.reduceClipRegion (shape);
    g.fillAll (juce::Colour (0xff101114));
    fillWithTile (g, r, 0.0f, clothTile());
    vertical (g, r.withHeight (12.0f), juce::Colours::black.withAlpha (0.7f), juce::Colours::transparentBlack);
    g.fillRect (r.withHeight (12.0f));
}

void gear::speaker (juce::Graphics& g, juce::Rectangle<float> r, bool dimmed)
{
    const float size = r.getWidth();
    const auto disc = [&] (float proportion, juce::Colour c)
    {
        g.setColour (dimmed ? c.withMultipliedAlpha (0.6f) : c);
        g.fillEllipse (r.withSizeKeepingCentre (size * proportion, size * proportion));
    };

    disc (1.0f, juce::Colour (0xff17181c));
    disc (0.96f, juce::Colour (0xff26282e));
    disc (0.76f, juce::Colour (0xff1a1c20));
    disc (0.58f, juce::Colour (0xff202227));
    disc (0.24f, juce::Colour (0xff3a3d45));
    g.setColour (juce::Colours::white.withAlpha (dimmed ? 0.05f : 0.12f));
    g.drawEllipse (r.reduced (0.5f), 1.0f);
    g.drawEllipse (r.withSizeKeepingCentre (size * 0.76f, size * 0.76f), 1.0f);
}

void gear::valve (juce::Graphics& g, juce::Rectangle<float> r, float heat)
{
    const float corner = r.getWidth() * 0.45f;

    if (heat > 0.0f)
    {
        const float glow = r.getHeight() * (0.6f + 0.25f * heat);
        juce::ColourGradient halo (amber.withAlpha (0.1f + 0.22f * heat), r.getCentre(), amber.withAlpha (0.0f), r.getCentre().translated (glow, 0.0f), true);
        halo.addColour (0.5, amber.withAlpha (0.03f + 0.07f * heat));
        g.setGradientFill (halo);
        g.fillEllipse (juce::Rectangle<float> (glow * 2.0f, glow * 2.0f).withCentre (r.getCentre()));
    }

    juce::Path glass;
    glass.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), r.getHeight(), corner, corner, true, true, false, false);
    vertical (g, r, juce::Colours::white.withAlpha (0.14f), amber.withAlpha (heat > 0.0f ? 0.12f + 0.12f * heat : 0.03f));
    g.fillPath (glass);
    g.setColour (juce::Colours::white.withAlpha (0.18f));
    g.strokePath (glass, juce::PathStrokeType (1.0f));

    const auto filament = r.withSizeKeepingCentre (r.getWidth() * 0.3f, r.getHeight() * 0.56f).translated (0.0f, r.getHeight() * 0.07f);
    g.setColour (heat > 0.0f ? juce::Colour (0xffffb765).withAlpha (0.5f + 0.5f * heat) : juce::Colour (0xff3a3d45));
    g.fillRoundedRectangle (filament, filament.getWidth() * 0.5f);
}

void gear::jewel (juce::Graphics& g, juce::Point<float> centre, float diameter, bool on)
{
    const auto r = juce::Rectangle<float> (diameter, diameter).withCentre (centre);

    if (on)
    {
        g.setGradientFill ({ amber.withAlpha (0.6f), centre, amber.withAlpha (0.0f), centre.translated (diameter * 1.1f, 0.0f), true });
        g.fillEllipse (r.expanded (diameter * 0.6f));
    }

    g.setColour (juce::Colour (0xff8b8576));
    g.fillEllipse (r.expanded (2.5f));
    const auto light = on ? juce::Colour (0xffffe0b8) : juce::Colour (0xff8a6a48), dark = on ? juce::Colour (0xffc56a18) : juce::Colour (0xff4a3420);
    g.setGradientFill ({ light, r.getRelativePoint (0.4f, 0.3f), dark, r.getBottomRight(), true });
    g.fillEllipse (r);
}

void gear::toggle (juce::Graphics& g, juce::Rectangle<float> r, bool on)
{
    g.setColour (juce::Colour (0xff8b8576));
    g.fillRoundedRectangle (r.expanded (2.5f), 5.0f);
    g.setColour (juce::Colour (0xff34322d));
    g.fillRoundedRectangle (r, 3.5f);
    const auto lever = (on ? r.withTrimmedBottom (r.getHeight() * 0.36f) : r.withTrimmedTop (r.getHeight() * 0.36f)).reduced (1.0f);
    vertical (g, lever, juce::Colour (0xfff4f5f6), juce::Colour (0xff8b9099));
    g.fillRoundedRectangle (lever, 3.0f);
}

//==============================================================================
juce::Colour gear::bodyColour (juce::Colour c, bool on)
{
    return on ? c : c.interpolatedWith (juce::Colour (0xff5c6068), 0.55f).withMultipliedBrightness (0.86f);
}

juce::Colour gear::inkFor (juce::Colour body)
{
    return body.getPerceivedBrightness() > 0.48f ? ink : juce::Colours::white;
}

void gear::pedal (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, bool on)
{
    const auto body = bodyColour (c, on);
    juce::ColourGradient fill (body.interpolatedWith (juce::Colours::white, 0.12f), 0.0f, r.getY(), body.interpolatedWith (juce::Colours::black, 0.16f), 0.0f, r.getBottom(), false);
    fill.addColour (0.3, body);
    g.setGradientFill (fill);
    g.fillRoundedRectangle (r, 11.0f);
    bevel (g, r, 11.0f, 0.35f, 0.3f);
}

void gear::footswitch (juce::Graphics& g, juce::Point<float> centre, float diameter, bool down)
{
    const auto r = juce::Rectangle<float> (diameter, diameter).withCentre (centre);
    g.setColour (juce::Colours::black.withAlpha (0.3f));
    g.fillEllipse (r.expanded (diameter * 0.11f));
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillEllipse (r.translated (0.0f, down ? 0.5f : 2.0f));
    juce::ColourGradient metal (juce::Colour (down ? 0xffd4d7dc : 0xfff2f3f5), r.getRelativePoint (0.5f, 0.35f), juce::Colour (0xff6d727c), r.getRelativePoint (0.5f, 1.05f), true);
    metal.addColour (0.62, juce::Colour (0xff9aa0a9));
    g.setGradientFill (metal);
    g.fillEllipse (r.reduced (down ? 1.0f : 0.0f));
}

void gear::jack (juce::Graphics& g, juce::Rectangle<float> r)
{
    vertical (g, r, juce::Colour (0xffc9ccd2), juce::Colour (0xff7b808a));
    g.fillRoundedRectangle (r, 2.0f);
}

void gear::cable (juce::Graphics& g, float x0, float x1, float y)
{
    if (x1 <= x0)
        return;

    const auto r = juce::Rectangle<float> (x0, y - 2.5f, x1 - x0, 5.0f);
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillRoundedRectangle (r.translated (0.0f, 3.0f), 2.5f);
    vertical (g, r, juce::Colour (0xff4a4e57), juce::Colour (0xff1a1b1f));
    g.fillRoundedRectangle (r, 2.5f);
}

//==============================================================================
gear::Pedal gear::pedalFor (te::Plugin& p)
{
    using Names = std::vector<std::pair<const char*, const char*>>;

    const auto make = [&p] (juce::uint32 colour, int width, const Names& ids)
    {
        Pedal d;
        d.colour = juce::Colour (colour);
        d.width = width;

        for (auto& [id, name] : ids)
            if (auto param = p.getAutomatableParameterByID (id))
                d.controls.emplace_back (param, name);

        return d;
    };

    const auto type = p.getPluginType();

    if (type == devices::NoiseGateDevice::xmlTypeName)      return make (0xff6b717c, 92, { { "threshold", "Soglia" } });
    if (type == te::CompressorPlugin::xmlTypeName)          return make (0xff5b83b0, 126, { { "threshold", "Soglia" }, { "output gain", "Uscita" } });
    if (type == devices::OverdriveDevice::xmlTypeName)      return make (0xffd0893a, 132, { { "drive", "Drive" }, { "tone", "Tono" }, { "level", "Livello" } });
    if (type == devices::ChorusDevice::xmlTypeName)         return make (0xff8f7bcb, 120, { { "rate", "Ritmo" }, { "mix", "Mix" } });
    if (type == devices::GainDevice::xmlTypeName)           return make (0xff8a8f99, 92, { { "gain", "Gain" } });

    if (type == te::ReverbPlugin::xmlTypeName)
        return make (0xff5266bd, 140, { { "room size", "Stanza" }, { "damping", "Smorza" }, { "wet level", "Mix" } });

    if (type == te::EqualiserPlugin::xmlTypeName)
    {
        auto d = make (0xffa6abb4, 120, { { "Low-pass gain", "B" }, { "Mid gain 1", "M1" }, { "Mid gain 2", "M2" }, { "High-pass gain", "A" } });
        d.faders = true;
        return d;
    }

    if (auto echo = dynamic_cast<devices::EchoDevice*> (&p))
    {
        auto d = make (0xff3f9f98, 132, { { "time", "Tempo" }, { "feedback", "Eco" }, { "mix", "Mix" } });
        d.display = [echo] { return juce::String (juce::roundToInt (echo->time.getCurrentValue())) + " ms"; };
        return d;
    }

    if (dynamic_cast<devices::NamDevice*> (&p) != nullptr)
    {
        auto d = make (0xff8c6248, 136, { { "input", "Ingresso" }, { "level", "Livello" } });
        d.display = [&p] { return guitar::getModuleSummary (p); };
        return d;
    }

    // Gli altri: i primi due parametri, il resto aprendolo
    const bool external = dynamic_cast<te::ExternalPlugin*> (&p) != nullptr;
    auto d = make (external ? 0xff4d515b : 0xffb0644c, 126, {});

    for (auto param : p.getAutomatableParameters())
        if (d.controls.size() < 2)
            d.controls.emplace_back (param, juce::String());

    return d;
}

//==============================================================================
gear::Fader::Fader (te::AutomatableParameter::Ptr p, const juce::String& l, juce::Colour c) : param (std::move (p)), label (l), ink (c) {}

void gear::Fader::refresh()
{
    if (! juce::approximatelyEqual (shown, param->getCurrentNormalisedValue()))
        repaint();
}

juce::Rectangle<float> gear::Fader::slot() const
{
    return getLocalBounds().toFloat().withTrimmedBottom (15.0f).withSizeKeepingCentre (12.0f, (float) getHeight() - 15.0f);
}

void gear::Fader::paint (juce::Graphics& g)
{
    shown = param->getCurrentNormalisedValue();
    const auto r = slot();
    g.setColour (juce::Colour (0xff17181c));
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (juce::Colours::white.withAlpha (0.22f));
    g.fillRect (r.withSizeKeepingCentre (8.0f, 1.0f));

    const auto cap = juce::Rectangle<float> (16.0f, 9.0f).withCentre ({ r.getCentreX(), r.getBottom() - 5.0f - shown * (r.getHeight() - 10.0f) });
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.fillRoundedRectangle (cap.translated (0.0f, 2.0f), 2.0f);
    vertical (g, cap, juce::Colour (0xfff4f5f6), juce::Colour (0xffb0b5bd));
    g.fillRoundedRectangle (cap, 2.0f);

    // Mentre lo si tocca la sigla lascia il posto al valore
    const bool hot = dragging || isMouseOver();
    g.setColour (ink);
    g.setFont (hot ? fonts::mono (10.5f) : fonts::ui (11.0f, fonts::Weight::semibold));
    const float value = param->getCurrentValue();
    g.drawText (hot ? (value > 0.05f ? "+" : "") + juce::String (juce::roundToInt (value)) : label, getLocalBounds().removeFromBottom (14), juce::Justification::centred, false);
}

void gear::Fader::begin()
{
    param->getEdit().getUndoManager().beginNewTransaction (param->getParameterName());
    before = param->getCurrentExplicitValue();
    param->parameterChangeGestureBegin();
    dragging = true;
}

void gear::Fader::endGesture()
{
    if (std::exchange (dragging, false))
    {
        param->parameterChangeGestureEnd();
        parameters::recordChange (*param, before);
        repaint();
    }
}

void gear::Fader::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        return;

    start = param->getCurrentNormalisedValue();
    begin();
}

void gear::Fader::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging)
        return;

    const float travel = juce::jmax (1.0f, slot().getHeight() - 10.0f) * (e.mods.isShiftDown() ? 4.0f : 1.0f);
    param->setNormalisedParameter (juce::jlimit (0.0f, 1.0f, start - (float) e.getDistanceFromDragStartY() / travel), juce::sendNotification);
    refresh();
}

void gear::Fader::mouseDoubleClick (const juce::MouseEvent&)
{
    begin();
    param->setParameter (0.0f, juce::sendNotification);
    endGesture();
}

void gear::Fader::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    // Gli scatti ravvicinati si annullano insieme
    if (const auto now = juce::Time::getMillisecondCounter(); now - std::exchange (lastWheel, now) > 700)
        param->getEdit().getUndoManager().beginNewTransaction (param->getParameterName());

    const float old = param->getCurrentExplicitValue();
    param->parameterChangeGestureBegin();
    param->setNormalisedParameter (juce::jlimit (0.0f, 1.0f, param->getCurrentNormalisedValue() + (w.deltaY > 0 ? 0.02f : -0.02f)), juce::sendNotification);
    param->parameterChangeGestureEnd();
    parameters::recordChange (*param, old);
    refresh();
}

} // namespace sonora
