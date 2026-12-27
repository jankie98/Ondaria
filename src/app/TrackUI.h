/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "Surface.h"
#include "Widgets.h"
#include "session/Groups.h"
#include "session/GuitarRig.h"
#include "session/Recording.h"
#include "session/Session.h"

/** Pezzi delle intestazioni di traccia usati da session e arrangement. */
namespace sonora::trackui
{

/** Il Master non ha un colore: e' grigio chiaro ovunque. */
inline juce::Colour masterColour()      { return theme::readable (juce::Colour (0xffc9ccd2)); }

inline juce::Colour colourOf (tracktion::Track& t)
{
    if (t.isMasterTrack())
        return masterColour();

    auto c = t.getColour();
    return c.isTransparent() ? colours::accent : c.withMultipliedSaturation (0.80f);
}

inline juce::PopupMenu colourMenu (std::function<void (juce::Colour)> onPick)
{
    juce::PopupMenu m;

    for (int i = 0; i < 16; ++i)
    {
        auto c = session::colourForIndex (i);
        juce::PopupMenu::Item item ("   ");
        item.colour = c;
        item.action = [onPick, c] { onPick (c); };

        juce::Image swatch (juce::Image::ARGB, 28, 14, true);
        juce::Graphics g (swatch);
        g.setColour (c);
        g.fillRoundedRectangle (0.0f, 0.0f, 28.0f, 14.0f, 3.0f);
        item.image = std::make_unique<juce::DrawableImage> (swatch);
        m.addItem (std::move (item));
    }

    return m;
}

/** Che cosa c'e' sulla traccia: l'ingresso scelto, oppure il tipo quando l'ingresso non c'entra
    (tutte le tracce nascono con l'ingresso MIDI, anche quelle con dentro solo audio). */
inline juce::String describe (tracktion::AudioTrack& t)
{
    switch (session::getTrackKind (t))
    {
        case session::TrackKind::returns:   return "Ritorno " + session::busName (session::getReturnBus (t).value_or (0));
        case session::TrackKind::audio:     return recording::getInput (t) == recording::midiInputID ? juce::String ("Audio") : recording::getInputName (t);
        case session::TrackKind::midi:      break;
    }

    return recording::getInputName (t);
}

/** Per un gruppo dice quante tracce ha dentro. */
inline juce::String describe (tracktion::Track& t)
{
    if (auto audio = dynamic_cast<tracktion::AudioTrack*> (&t))
        return describe (*audio);

    if (auto group = dynamic_cast<tracktion::FolderTrack*> (&t))
    {
        const auto count = groups::getTracks (*group).size();
        return juce::String (count) + (count == 1 ? " traccia" : " tracce");
    }

    return {};
}

inline tracktion::LevelMeterPlugin* meterOf (tracktion::Track& t)
{
    return t.pluginList.findFirstPluginOfType<tracktion::LevelMeterPlugin>();
}

/** Il disegno che la fa riconoscere: chitarra se c'e' un ampli, poi ritorno, note, ingresso o file audio. */
inline Icon iconOf (tracktion::AudioTrack& t)
{
    if (guitar::getAmp (t) != nullptr)
        return icons::guitar();

    switch (session::getTrackKind (t))
    {
        case session::TrackKind::returns:   return icons::space();
        case session::TrackKind::audio:     return recording::getInput (t) == recording::midiInputID ? icons::samples() : icons::microphone();
        case session::TrackKind::midi:      break;
    }

    return icons::keyboard();
}

/** Intestazione di una traccia. Quella scelta si vede da lontano: sfondo e bordo del suo colore. */
inline void drawHeader (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour, bool selected)
{
    surface::panel (g, r, metrics::radius);

    if (! selected)
        return;

    const auto card = r.withTrimmedBottom (4.0f).reduced (1.5f, 0.0f);
    g.setColour (colours::raised);
    g.fillRoundedRectangle (card, metrics::radius + 2.0f);
    g.setColour (theme::fill (colour));
    g.drawRoundedRectangle (card.reduced (0.75f), metrics::radius + 2.0f, 1.5f);
}

/** Tassello del colore della traccia con la sua icona. */
inline void drawTile (juce::Graphics& g, juce::Rectangle<float> r, tracktion::Track& t)
{
    auto audio = dynamic_cast<tracktion::AudioTrack*> (&t);
    const auto colour = colourOf (t);
    g.setColour (colour.withAlpha (0.20f));
    g.fillRoundedRectangle (r, 7.0f);
    icons::draw (g, audio != nullptr ? iconOf (*audio) : icons::layers(), r.withSizeKeepingCentre (r.getWidth() * 0.6f, r.getHeight() * 0.6f), theme::readable (colour));
}

/** Da -60 a +6 dB lungo una corsa: a meta' circa -12 dB, come i fader del mixer. */
inline double positionForDb (double db)
{
    juce::NormalisableRange<double> range (-60.0, 6.0);
    range.setSkewForCentre (-12.0);
    return range.convertTo0to1 (juce::jlimit (-60.0, 6.0, db));
}

inline double dbForPosition (double position)
{
    juce::NormalisableRange<double> range (-60.0, 6.0);
    range.setSkewForCentre (-12.0);
    return range.convertFrom0to1 (juce::jlimit (0.0, 1.0, position));
}

inline juce::String dbText (double db)
{
    return db <= -59.95 ? juce::String ("-inf") : juce::String (db, 1);
}

} // namespace sonora::trackui
