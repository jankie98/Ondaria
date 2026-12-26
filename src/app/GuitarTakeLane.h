/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "Surface.h"
#include "session/Recording.h"

namespace sonora
{

/** L'onda di una traccia: la presa in corso, o quella scelta. Un clic porta li' la testina. */
class TakeLane final : public juce::Component,
                       public juce::SettableTooltipClient
{
public:
    TakeLane()          { setTooltip ("Clic per ripartire da quel punto"); }

    void set (tracktion::AudioTrack* t, recording::Recorder* r)
    {
        track = t;
        recorder = r;

        if (t == nullptr)
        {
            clip = {};
            thumbnail.reset();
        }
    }

    void setUsed (bool b)
    {
        if (std::exchange (used, b) != b)
            repaint();
    }

    /** Una scritta in fondo alla corsia: il preset con cui la presa e' stata rifatta. */
    void setCaption (const juce::String& s)
    {
        if (caption != s)
        {
            caption = s;
            repaint();
        }
    }

    void refresh (tracktion::EditItemID wanted)
    {
        const bool live = track != nullptr && recorder != nullptr && recorder->getLiveTake (*track) != nullptr;

        if (live)
            wanted = {};

        if (wanted != clip)
        {
            clip = wanted;
            auto w = getClip();
            thumbnail = w != nullptr ? std::make_unique<tracktion::SmartThumbnail> (w->edit.engine, tracktion::AudioFile (w->edit.engine, w->getOriginalFile()), *this, &w->edit) : nullptr;
            repaint();
        }

        const int column = playedColumn();

        if (live || std::exchange (wasLive, live) != live || std::exchange (shownColumn, column) != column)
            repaint();

        wasLive = live;
    }

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat();
        surface::display (g, area, 5.0f);
        const auto wave = area.reduced (5.0f, 3.0f);
        const auto colour = track != nullptr ? theme::lit (track->getColour()).withMultipliedAlpha (used ? 1.0f : 0.4f) : colours::dotOff;

        if (auto take = track != nullptr && recorder != nullptr ? recorder->getLiveTake (*track) : nullptr; take != nullptr && take->audio != nullptr)
        {
            // La finestra raddoppia ogni volta che la presa la riempie
            const double length = juce::jmax (0.0, (track->edit.getTransport().getPosition() - take->start).inSeconds());
            double window = 10.0;

            while (length > window)
                window *= 2.0;

            surface::wave (g, wave, colour, [&] (float x0, float x1)
            {
                return (double) x0 * window < length ? peakOf (*take->audio->thumb, (double) x0 * window, juce::jmin (length, (double) x1 * window)) : 0.0f;
            }, (float) (length / window));
            g.setColour (theme::lit (colours::record));
            g.fillRect (wave.getX() + wave.getWidth() * (float) (length / window), area.getY() + 2.0f, 1.5f, area.getHeight() - 4.0f);
            return;
        }

        auto c = getClip();

        if (c == nullptr || thumbnail == nullptr || thumbnail->getTotalLength() <= 0.0)
        {
            if (used && c == nullptr)
            {
                g.setColour (colours::displayDim);
                g.setFont (fonts::ui (11.5f));
                g.drawText (emptyText, wave, juce::Justification::centred, true);
            }

            return;
        }

        const double length = c->getPosition().getLength().inSeconds(), ratio = c->getSpeedRatio(), offset = c->getPosition().getOffset().inSeconds();
        const auto level = [&] (double x0, double x1) { return peakOf (*thumbnail, (offset + x0 * length) * ratio, (offset + x1 * length) * ratio); };

        // Una chitarra pulita e' piano: si riempie comunque il display
        const float gain = 0.95f / juce::jmax (0.08f, level (0.0, 1.0));
        const int column = playedColumn();
        surface::wave (g, wave, colour, [&] (float x0, float x1) { return juce::jmin (1.0f, level (x0, x1) * gain); },
                    column < 0 ? 1.0f : (float) column * pitch / wave.getWidth());

        if (caption.isNotEmpty())
        {
            const auto font = fonts::ui (11.0f, fonts::Weight::medium);
            const auto box = area.withLeft (area.getRight() - juce::GlyphArrangement::getStringWidth (font, caption) - 16.0f).reduced (3.0f, juce::jmax (1.0f, area.getHeight() * 0.5f - 9.0f));
            g.setColour (colours::display.withAlpha (0.9f));
            g.fillRoundedRectangle (box, 4.0f);
            g.setColour (colours::displayText);
            g.setFont (font);
            g.drawText (caption, box, juce::Justification::centred, false);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (auto c = getClip(); c != nullptr && ! wasLive)
        {
            const auto wave = getLocalBounds().toFloat().reduced (5.0f, 3.0f);
            const auto position = c->getPosition();
            c->edit.getTransport().setPosition (position.getStart() + position.getLength() * juce::jlimit (0.0, 1.0, (double) ((e.position.x - wave.getX()) / wave.getWidth())));
        }
    }

    void setEmptyText (const juce::String& t)
    {
        if (std::exchange (emptyText, t) != t)
            repaint();
    }

    /** Il picco di un pezzo di onda, in secondi del file. */
    template <typename Thumbnail>
    static float peakOf (Thumbnail& t, double from, double to)
    {
        float peak = 0.0f;

        for (int channel = 0; channel < juce::jmin (2, t.getNumChannels()); ++channel)
        {
            float low = 0.0f, high = 0.0f;
            t.getApproximateMinMax (from, to, channel, low, high);
            peak = juce::jmax (peak, -low, high);
        }

        return peak;
    }

private:
    static constexpr float pitch = 3.0f;
    juce::String emptyText;

    tracktion::WaveAudioClip* getClip() const
    {
        return track != nullptr && clip.isValid() ? dynamic_cast<tracktion::WaveAudioClip*> (tracktion::findClipForID (track->edit, clip)) : nullptr;
    }

    /** Fin dove si e' ascoltato, in colonne; -1 se non sta suonando questa presa. */
    int playedColumn() const
    {
        auto c = getClip();

        if (c == nullptr || ! c->edit.getTransport().isPlaying())
            return -1;

        const auto position = c->getPosition();
        const double x = (c->edit.getTransport().getPosition() - position.getStart()).inSeconds() / juce::jmax (0.001, position.getLength().inSeconds());
        return x < 0.0 || x > 1.0 ? -1 : (int) (x * (double) (getWidth() - 10) / pitch);
    }

    tracktion::AudioTrack* track = nullptr;
    recording::Recorder* recorder = nullptr;
    tracktion::EditItemID clip;
    juce::String caption;
    std::unique_ptr<tracktion::SmartThumbnail> thumbnail;
    bool wasLive = false, used = true;
    int shownColumn = -1;
};

} // namespace sonora
