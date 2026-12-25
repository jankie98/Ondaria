/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "GuitarGear.h"
#include "DeviceVisualiser.h"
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

void gear::screen (juce::Graphics& g, juce::Rectangle<float> r, float radius)
{
    g.setColour (juce::Colours::white.withAlpha (0.08f));
    g.fillRoundedRectangle (r, radius);
    g.setColour (juce::Colour (0xff0c0d0f));
    g.fillRoundedRectangle (r.withTrimmedBottom (1.0f), radius);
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
namespace
{
    struct Known
    {
        const char* type;
        juce::uint32 colour;
        Icon (*icon)();
        const char *role, *about;
        std::vector<std::pair<const char*, const char*>> controls;
    };

    const std::vector<Known>& knownModules()
    {
        static const std::vector<Known> all
        {
            { devices::NoiseGateDevice::xmlTypeName, 0xff8fb3c9, icons::mute, "Silenzia", "Chiude quando non suoni, e toglie il fruscio",
              { { "threshold", "Soglia" }, { "release", "Rilascio" } } },
            { te::CompressorPlugin::xmlTypeName, 0xff5fa8f5, icons::dynamics, "Livella", "Avvicina le note piano a quelle forti",
              { { "threshold", "Soglia" }, { "output gain", "Uscita" } } },
            { devices::OverdriveDevice::xmlTypeName, 0xfffaa52b, icons::distortion, "Satura", "Scalda e sporca il suono prima dell'ampli",
              { { "drive", "Drive" }, { "tone", "Tono" }, { "level", "Livello" } } },
            { devices::ChorusDevice::xmlTypeName, 0xffb98cf5, icons::modulation, "Allarga", "Raddoppia il suono con copie che ondeggiano",
              { { "rate", "Ritmo" }, { "depth", "Quanto" }, { "mix", "Mix" } } },
            { te::PhaserPlugin::xmlTypeName, 0xffe57cc8, icons::modulation, "Ruota", "Un filtro che gira dentro il suono", {} },
            { devices::GainDevice::xmlTypeName, 0xffa9b4c2, icons::knob, "Volume", "Alza o abbassa quello che passa", { { "gain", "Gain" } } },
            { te::ReverbPlugin::xmlTypeName, 0xff8290f7, icons::space, "Ambiente", "Mette la chitarra dentro una stanza",
              { { "room size", "Stanza" }, { "damping", "Smorza" }, { "wet level", "Mix" } } },
            { devices::EchoDevice::xmlTypeName, 0xff35c4b5, icons::clock, "Ripete", "Ripete quello che suoni",
              { { "time", "Tempo" }, { "feedback", "Eco" }, { "mix", "Mix" } } },
            { te::EqualiserPlugin::xmlTypeName, 0xff9ccf5a, icons::equaliser, "Tono", "Bassi, medi e alti: si trascinano anche i punti sul grafico",
              { { "Low-pass gain", "Bassi" }, { "Mid gain 1", "Medi 1" }, { "Mid gain 2", "Medi 2" }, { "High-pass gain", "Alti" } } },
            { devices::NamDevice::xmlTypeName, 0xffef8354, icons::distortion, "Modello NAM", "Un pedale vero, catturato",
              { { "input", "Ingresso" }, { "level", "Livello" } } },
            { devices::AmpDevice::xmlTypeName, 0xfff2a04a, icons::amp, "Ampli", "Il cuore del suono", {} },
            { devices::CabinetDevice::xmlTypeName, 0xfff2a04a, icons::space, "Cabinet", "La cassa e il suo microfono", {} }
        };

        return all;
    }

    const Known* findKnown (const juce::String& type)
    {
        for (auto& k : knownModules())
            if (type == k.type)
                return &k;

        return nullptr;
    }
}

gear::Look gear::lookOf (const juce::String& type)
{
    if (auto k = findKnown (type))
        return { juce::Colour (k->colour), k->icon(), k->role, k->about };

    if (type == te::ExternalPlugin::xmlTypeName)
        return { juce::Colour (0xffc3a6ff), icons::plug(), "Plugin", "Un plugin installato: il resto si apre con un clic" };

    return { juce::Colour (0xfff286a6), icons::devices(), "Effetto", "Un effetto di Ondaria" };
}

gear::Effect gear::effectFor (te::Plugin& p)
{
    const auto type = p.getPluginType();
    const auto look = lookOf (type);
    Effect e { look, {} };

    if (auto k = findKnown (type))
    {
        for (auto& [id, name] : k->controls)
            if (auto param = p.getAutomatableParameterByID (id))
                e.controls.push_back ({ param, name, e.colour });

        // Ogni manopola dell'EQ ha il colore del suo punto sul grafico
        if (type == te::EqualiserPlugin::xmlTypeName)
            for (size_t i = 0; i < e.controls.size(); ++i)
                e.controls[i].colour = getBandColour ((int) i);

        return e;
    }

    // Gli altri: i primi due parametri
    for (auto param : p.getAutomatableParameters())
        if (e.controls.size() < 2)
            e.controls.push_back ({ param, {}, e.colour });

    return e;
}

} // namespace sonora
