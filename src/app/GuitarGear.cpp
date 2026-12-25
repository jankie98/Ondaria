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

    bool isLight()      { return theme::current() == theme::Kind::light; }

    const juce::Image& clothTile()
    {
        const auto make = [] (juce::Colour ink)
        {
            juce::Image i (juce::Image::ARGB, 14, 14, true);
            juce::Graphics g (i);
            g.setColour (ink.withAlpha (0.075f));

            for (float x : { -14.0f, 0.0f, 14.0f })
            {
                g.drawLine (x, 0.0f, x + 14.0f, 14.0f, 1.6f);
                g.drawLine (x + 14.0f, 0.0f, x, 14.0f, 1.6f);
            }

            return i;
        };
        static const auto onDark = make (juce::Colours::white), onLight = make (juce::Colours::black);
        return isLight() ? onLight : onDark;
    }

    const juce::Image& coveringTile()
    {
        const auto make = [] (juce::Colour ink)
        {
            juce::Image i (juce::Image::ARGB, 8, 8, true);
            juce::Graphics g (i);
            g.setColour (ink.withAlpha (0.075f));
            g.fillEllipse (3.0f, 3.0f, 2.4f, 2.4f);
            return i;
        };
        static const auto onDark = make (juce::Colours::white), onLight = make (juce::Colours::black);
        return isLight() ? onLight : onDark;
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
    g.setColour (juce::Colours::black.withAlpha (isLight() ? 0.2f : 0.35f));
    g.fillRoundedRectangle (r.translated (0.0f, 2.0f), radius);
    isLight() ? vertical (g, r, juce::Colour (0xfffbfbfc), juce::Colour (0xffeeeff0)) : vertical (g, r, juce::Colour (0xff232428), juce::Colour (0xff18191c));
    g.fillRoundedRectangle (r, radius);
    fillWithTile (g, r, radius, coveringTile());
    bevel (g, r, radius, isLight() ? 0.9f : 0.14f, isLight() ? 0.12f : 0.25f);
}

void gear::cloth (juce::Graphics& g, juce::Rectangle<float> r, float radius, bool roundBottom)
{
    juce::Graphics::ScopedSaveState s (g);
    juce::Path shape;
    shape.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), r.getHeight(), radius, radius, true, true, roundBottom, roundBottom);
    g.reduceClipRegion (shape);
    g.fillAll (isLight() ? juce::Colour (0xffe4e5e7) : juce::Colour (0xff101114));
    fillWithTile (g, r, 0.0f, clothTile());
    vertical (g, r.withHeight (12.0f), juce::Colours::black.withAlpha (isLight() ? 0.12f : 0.7f), juce::Colours::transparentBlack);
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

    if (isLight())
    {
        disc (1.0f, juce::Colour (0xffc9cbce));
        disc (0.96f, juce::Colour (0xfffafafb));
        disc (0.76f, juce::Colour (0xffeceded));
        disc (0.58f, juce::Colour (0xfff6f6f7));
        disc (0.24f, juce::Colour (0xffd3d5d8));
    }
    else
    {
        disc (1.0f, juce::Colour (0xff17181c));
        disc (0.96f, juce::Colour (0xff26282e));
        disc (0.76f, juce::Colour (0xff1a1c20));
        disc (0.58f, juce::Colour (0xff202227));
        disc (0.24f, juce::Colour (0xff3a3d45));
    }

    g.setColour ((isLight() ? juce::Colours::black : juce::Colours::white).withAlpha (dimmed ? 0.05f : 0.12f));
    g.drawEllipse (r.reduced (0.5f), 1.0f);
    g.drawEllipse (r.withSizeKeepingCentre (size * 0.76f, size * 0.76f), 1.0f);
}

void gear::jewel (juce::Graphics& g, juce::Point<float> centre, float diameter, bool on)
{
    const auto r = juce::Rectangle<float> (diameter, diameter).withCentre (centre);

    if (on)
    {
        g.setGradientFill ({ amber.withAlpha (0.6f), centre, amber.withAlpha (0.0f), centre.translated (diameter * 1.1f, 0.0f), true });
        g.fillEllipse (r.expanded (diameter * 0.6f));
    }

    g.setColour (colours::outline);
    g.fillEllipse (r.expanded (2.5f));
    const auto light = on ? juce::Colour (0xffffe0b8) : juce::Colour (0xff8a6a48), dark = on ? juce::Colour (0xffc56a18) : juce::Colour (0xff4a3420);
    g.setGradientFill ({ light, r.getRelativePoint (0.4f, 0.3f), dark, r.getBottomRight(), true });
    g.fillEllipse (r);
}

void gear::toggle (juce::Graphics& g, juce::Rectangle<float> r, bool on)
{
    g.setColour (colours::outline);
    g.fillRoundedRectangle (r.expanded (2.5f), 5.0f);
    g.setColour (juce::Colour (0xff34322d));
    g.fillRoundedRectangle (r, 3.5f);
    const auto lever = (on ? r.withTrimmedBottom (r.getHeight() * 0.36f) : r.withTrimmedTop (r.getHeight() * 0.36f)).reduced (1.0f);
    vertical (g, lever, juce::Colour (0xfff4f5f6), juce::Colour (0xff8b9099));
    g.fillRoundedRectangle (lever, 3.0f);
}

namespace
{
    const auto yellow = getBandColour (0).getARGB(), sky = getBandColour (1).getARGB(), pink = getBandColour (2).getARGB();
}

void gear::footswitch (juce::Graphics& g, juce::Rectangle<float> r, bool down)
{
    const float d = r.getWidth();
    g.setColour (colours::shadow.withMultipliedAlpha (0.3f));

    for (float drop : { 1.0f, 2.0f, 3.0f })
        g.fillEllipse (r.expanded (0.3f * drop).translated (0.0f, drop));

    // La ghiera di metallo, poi il pulsante
    vertical (g, r, isLight() ? juce::Colour (0xffd9d6d2) : juce::Colour (0xff8b8d93), isLight() ? juce::Colour (0xff9d9a96) : juce::Colour (0xff45474d));
    g.fillEllipse (r);
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.fillEllipse (r.reduced (d * 0.12f));
    const auto button = r.reduced (d * 0.15f);
    down ? vertical (g, button, colours::knobBottom, colours::knobTop) : vertical (g, button, colours::knobTop, colours::knobBottom);
    g.fillEllipse (button);
    g.setColour (juce::Colours::white.withAlpha (isLight() ? 0.8f : 0.12f));
    g.drawEllipse (button.reduced (0.75f), 1.0f);
}

void gear::jack (juce::Graphics& g, float x0, float x1, float y)
{
    if (x1 - x0 < 6.0f)
        return;

    const auto metal = [&] (juce::Rectangle<float> r, float radius)
    {
        vertical (g, r, isLight() ? juce::Colour (0xfff2f2f3) : juce::Colour (0xffa4a7ae), isLight() ? juce::Colour (0xff85878c) : juce::Colour (0xff3a3c42));
        g.fillRoundedRectangle (r, radius);
        g.setColour (juce::Colours::black.withAlpha (isLight() ? 0.3f : 0.6f));
        g.drawRoundedRectangle (r.reduced (0.5f), radius, 0.8f);
    };

    const float flange = juce::jmin (5.0f, (x1 - x0) * 0.36f);
    metal (juce::Rectangle<float>::leftTopRightBottom (x0, y - 4.0f, x1, y + 4.0f), 1.0f);
    metal ({ x0 + 1.0f, y - 9.0f, flange, 18.0f }, 1.5f);
    metal ({ x1 - 1.0f - flange, y - 9.0f, flange, 18.0f }, 1.5f);
}

juce::Colour gear::knobColour (juce::Colour own, int index)
{
    static const juce::Colour all[] = { juce::Colour (yellow), juce::Colour (sky), juce::Colour (pink), juce::Colour (0xff56d392), getBandColour (3),
                                        juce::Colour (0xffff9a3c), juce::Colour (0xff2fc9b8), juce::Colour (0xffe57cd8), juce::Colour (0xffa9d84e), juce::Colour (0xff6f8cff), juce::Colour (0xffd98f62), juce::Colour (0xffa9b4c2) };

    if (index == 0)
        return own;

    // Si saltano le tinte vicine a quella dell'oggetto, che e' gia' la prima
    const auto near = [own] (juce::Colour c)
    {
        const float d = std::abs (c.getHue() - own.getHue());
        return own.getSaturation() > 0.3f && c.getSaturation() > 0.3f ? juce::jmin (d, 1.0f - d) < 0.045f : c.getSaturation() <= 0.3f && own.getSaturation() <= 0.3f;
    };

    juce::Array<juce::Colour> others;

    for (auto c : all)
        if (! near (c))
            others.add (c);

    return others[(index - 1) % others.size()];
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
        juce::uint32 firstKnob;             ///< il colore della prima manopola: le altre seguono
        std::vector<std::pair<const char*, const char*>> controls;
        const char* readout = nullptr;      ///< il parametro da leggere sul display del pedale
    };

    const std::vector<Known>& knownModules()
    {
        static const std::vector<Known> all
        {
            { devices::NoiseGateDevice::xmlTypeName, 0xff8fb3c9, icons::mute, "Silenzia", "Chiude quando non suoni, e toglie il fruscio", yellow,
              { { "threshold", "Soglia" } } },
            { te::CompressorPlugin::xmlTypeName, 0xff5fa8f5, icons::dynamics, "Livella", "Avvicina le note piano a quelle forti", yellow,
              { { "threshold", "Soglia" }, { "output gain", "Uscita" } } },
            { devices::OverdriveDevice::xmlTypeName, 0xfffaa52b, icons::distortion, "Satura", "Scalda e sporca il suono prima dell'ampli", pink,
              { { "drive", "Drive" }, { "tone", "Tono" }, { "level", "Livello" } } },
            { devices::ChorusDevice::xmlTypeName, 0xffb98cf5, icons::modulation, "Allarga", "Raddoppia il suono con copie che ondeggiano", yellow,
              { { "rate", "Ritmo" }, { "mix", "Mix" } } },
            { te::PhaserPlugin::xmlTypeName, 0xffe57cc8, icons::modulation, "Ruota", "Un filtro che gira dentro il suono", yellow, {} },
            { devices::GainDevice::xmlTypeName, 0xffa9b4c2, icons::knob, "Volume", "Alza o abbassa quello che passa", yellow, { { "gain", "Gain" } } },
            { te::ReverbPlugin::xmlTypeName, 0xff8290f7, icons::space, "Ambiente", "Mette la chitarra dentro una stanza", sky,
              { { "room size", "Stanza" }, { "wet level", "Mix" } } },
            { devices::EchoDevice::xmlTypeName, 0xff35c4b5, icons::clock, "Ripete", "Ripete quello che suoni", yellow,
              { { "time", "Tempo" }, { "mix", "Mix" } }, "time" },
            { te::EqualiserPlugin::xmlTypeName, 0xff9ccf5a, icons::equaliser, "Tono", "Bassi, due bande di medi e alti", yellow,
              { { "Low-pass gain", "B" }, { "Mid gain 1", "M1" }, { "Mid gain 2", "M2" }, { "High-pass gain", "A" } } },
            { devices::NamDevice::xmlTypeName, 0xffef8354, icons::distortion, "Modello NAM", "Un pedale vero, catturato", yellow,
              { { "input", "Ingresso" }, { "level", "Livello" } } },
            { devices::AmpDevice::xmlTypeName, 0xfff2a04a, icons::amp, "Ampli", "Il cuore del suono", yellow, {} },
            { devices::CabinetDevice::xmlTypeName, 0xfff2a04a, icons::space, "Cabinet", "La cassa e il suo microfono", yellow, {} }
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

    const auto k = findKnown (type);
    const auto first = juce::Colour (k != nullptr ? k->firstKnob : yellow);
    const auto add = [&] (te::AutomatableParameter::Ptr param, const juce::String& name)
    {
        e.controls.push_back ({ param, name, knobColour (first, (int) e.controls.size()), {} });
    };

    // Sul pedale le prime due, coi nomi corti: le altre si trovano aprendolo
    for (auto& v : plainValuesOf (p))
        if (e.controls.size() < 2)
            e.controls.push_back ({ nullptr, e.controls.empty() ? juce::String ("Ritmo") : v.name, knobColour (first, (int) e.controls.size()), v });

    if (k == nullptr)
    {
        // Gli altri: i primi due parametri
        for (auto param : p.getAutomatableParameters())
            if (e.controls.size() < 2)
                add (param, {});

        return e;
    }

    for (auto& [id, name] : k->controls)
        if (auto param = p.getAutomatableParameterByID (id))
            add (param, name);

    if (k->readout != nullptr)
        e.readout = p.getAutomatableParameterByID (k->readout);

    // I cursori dell'EQ hanno il colore del loro punto sul grafico
    if (type == te::EqualiserPlugin::xmlTypeName)
    {
        e.faders = true;

        for (size_t i = 0; i < e.controls.size(); ++i)
            e.controls[i].colour = getBandColour ((int) i);
    }

    return e;
}

std::unique_ptr<ParameterControl> gear::makeControl (const Effect::Control& c)
{
    return c.param != nullptr ? std::make_unique<ParameterControl> (c.param, te::RackType::Ptr()) : std::make_unique<ParameterControl> (c.plain);
}

std::vector<PlainValue> gear::plainValuesOf (te::Plugin& p)
{
    if (auto phaser = dynamic_cast<te::PhaserPlugin*> (&p))
    {
        juce::NormalisableRange<float> speed (0.05f, 5.0f);
        speed.setSkewForCentre (0.6f);

        // Sotto un'ottava il filtro non si muove; con una risonanza del 100% fischierebbe da solo
        return { { juce::String::fromUTF8 ("Velocit\xc3\xa0"), &phaser->rate, &p, speed, 0.4f, "Hz", 1.0f, 2 },
                 { juce::String::fromUTF8 ("Profondit\xc3\xa0"), &phaser->depth, &p, { 1.0f, 8.0f }, 5.0f, "ott", 1.0f, 1 },
                 { "Risonanza", &phaser->feedbackGain, &p, { 0.0f, 0.95f }, 0.7f, "%", 100.0f, 0 } };
    }

    return {};
}

std::vector<juce::Colour> gear::coloursFor (te::Plugin& p, const std::vector<te::AutomatableParameter::Ptr>& params)
{
    const auto known = effectFor (p).controls;
    const auto k = findKnown (p.getPluginType());
    const auto first = juce::Colour (k != nullptr ? k->firstKnob : yellow);
    int next = (int) known.size(), plain = 0;
    std::vector<juce::Colour> result;

    for (auto& param : params)
    {
        if (param == nullptr)
        {
            result.push_back (knobColour (first, plain++));
            continue;
        }

        const auto it = std::find_if (known.begin(), known.end(), [&param] (auto& c) { return c.param == param; });
        result.push_back (it != known.end() ? it->colour : knobColour (first, next++));
    }

    return result;
}

} // namespace sonora
