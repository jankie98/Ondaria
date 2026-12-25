/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "Surface.h"
#include "Theme.h"
#include "Widgets.h"
#include "session/AudioInputs.h"
#include "session/Recording.h"

/** Pezzi d'interfaccia della registrazione usati da piu' viste. */
namespace sonora::recordingui
{

/** Il numero dell'ingresso accanto al nome, se il nome non lo dice gia'. */
inline juce::String nameWithNumber (const recording::InputChoice& c)
{
    return c.name.startsWith ("Ingress") || c.detail.isEmpty() ? c.name : c.name + "  (" + c.detail + ")";
}

/** Sottomenu "Ingresso" di una traccia: gli ingressi accesi della scheda, il MIDI e le altre
    tracce. onManage apre le impostazioni sugli ingressi. */
inline juce::PopupMenu inputMenu (recording::Recorder& recorder, tracktion::AudioTrack& track, std::function<void()> onManage)
{
    juce::PopupMenu m;
    const auto current = recording::getInput (track);
    tracktion::AudioTrack::Ptr t (&track);
    juce::WeakReference<recording::Recorder> rec (&recorder);

    const auto choices = recording::getInputChoices (track.edit);
    auto device = recording::findAudioInput (track.edit.engine, current);
    const auto currentID = device != nullptr ? recording::getAudioInputID (*device) : current;

    auto choose = [t, rec] (const juce::String& id)
    {
        return [t, rec, id]
        {
            recording::setInput (*t, id);

            if (rec != nullptr)
                rec->syncInputs();
        };
    };

    bool listed = false;
    const auto card = recording::AudioLayout::load (track.edit.engine).getDeviceName();
    m.addSectionHeader (card.isEmpty() ? juce::String ("Audio") : card);

    for (auto& c : choices)
    {
        if (! recording::isAudioInputID (c.id))
            continue;

        listed = listed || c.id == currentID;
        m.addItem (nameWithNumber (c), true, c.id == currentID, choose (c.id));
    }

    // Quello in uso resta in vista anche se e' spento nelle impostazioni o la scheda non ce l'ha
    if (recording::isAudioInputID (current) && ! listed)
        m.addItem (recording::getInputName (track) + (device != nullptr ? " (spento)" : ""), false, true, nullptr);

    m.addSectionHeader ("MIDI");
    m.addItem ("Tutti i controller", true, current == recording::midiInputID, choose (recording::midiInputID));

    juce::PopupMenu others;
    auto source = recording::getInputTrack (track);

    for (auto other : tracktion::getAudioTracks (track.edit))
        if (recording::canListenTo (track, *other))
            others.addItem (other->getName(), true, other == source, [t, rec, o = tracktion::AudioTrack::Ptr (other)]
            {
                recording::setInputToOutputOf (*t, *o);

                if (rec != nullptr)
                    rec->syncInputs();
            });

    m.addSectionHeader ("Altro");
    m.addSubMenu ("Uscita di un'altra traccia", others, others.getNumItems() > 0, nullptr, source != nullptr);
    m.addItem ("Nessun ingresso", true, current.isEmpty(), choose ({}));

    if (onManage != nullptr)
    {
        m.addSeparator();
        m.addItem ("Rinomina e gestisci gli ingressi...", std::move (onManage));
    }

    return m;
}

/** A che punto e' una traccia rispetto alla registrazione. */
enum class ArmState { off, automatic, armed, recording };

inline ArmState armStateOf (const recording::Recorder& recorder, const tracktion::AudioTrack& t)
{
    return recorder.getLiveTake (t) != nullptr       ? ArmState::recording
         : ! recorder.isArmed (t)                    ? ArmState::off
         : ! recording::isExplicitlyArmed (t)        ? ArmState::automatic : ArmState::armed;
}

/** Acceso e spento ogni mezzo secondo, uguale in tutte le viste. */
inline bool blinkOn()       { return (juce::Time::getMillisecondCounter() / 500) % 2 == 0; }

/** Cerchio di armamento. Ogni stato ha una forma sua, non solo un colore: anello vuoto se spenta,
    anello col punto se armata perche' selezionata, disco pieno se armata, pulsante pieno mentre registra. */
inline void drawArmButton (juce::Graphics& g, juce::Rectangle<float> area, ArmState state, bool hover)
{
    const auto circle = area.withSizeKeepingCentre (12.0f, 12.0f);
    const auto red = theme::readable (colours::record);

    if (state == ArmState::recording)
    {
        g.setColour (theme::fill (colours::record));
        g.fillRoundedRectangle (area.withTrimmedBottom (1.5f).reduced (0.5f, 0.0f), metrics::radius);
        g.setColour (theme::textOn (colours::record).withAlpha (blinkOn() ? 1.0f : 0.35f));
        g.fillEllipse (circle);
        return;
    }

    if (state == ArmState::armed)
    {
        g.setColour (colours::record.withAlpha (0.22f));
        g.fillRoundedRectangle (area.withTrimmedBottom (1.5f).reduced (0.5f, 0.0f), metrics::radius);
        g.setColour (red);
        g.fillEllipse (circle);
        return;
    }

    g.setColour (state == ArmState::automatic || hover ? red : colours::textMid);
    g.drawEllipse (circle.reduced (0.75f), 1.5f);

    if (state == ArmState::automatic)
        g.fillEllipse (circle.reduced (4.0f));
}

/** Cuffie accanto al nome: l'ingresso di questa traccia si sta sentendo. */
inline void drawMonitoring (juce::Graphics& g, juce::Rectangle<float> area)
{
    icons::draw (g, icons::headphones(), area.withSizeKeepingCentre (13.0f, 13.0f), colours::text);
}

/** Anteprima di una registrazione in corso: forma d'onda dell'audio o note MIDI,
    disegnate nell'area che va dall'inizio della presa alla testina.
    xForTime converte un tempo dell'edit in x (nelle coordinate di area). */
inline void drawLiveTake (juce::Graphics& g, const recording::LiveTake& take, juce::Rectangle<float> area,
                          tracktion::TimePosition now, std::function<float (tracktion::TimePosition)> xForTime,
                          juce::Colour colour)
{
    if (area.getWidth() < 2.0f || area.getHeight() < 4.0f)
        return;

    juce::Graphics::ScopedSaveState s (g);
    g.reduceClipRegion (area.toNearestInt());

    if (take.audio != nullptr)
    {
        const auto length = (now - take.start).inSeconds();

        if (length > 0.0)
        {
            g.setColour (colour);
            take.audio->thumb->drawChannels (g, area.toNearestInt(), 0.0, length, 1.0f);
        }
    }

    if (take.notes.empty())
        return;

    int lo = 127, hi = 0;

    for (auto& n : take.notes)
    {
        lo = std::min (lo, n.pitch);
        hi = std::max (hi, n.pitch);
    }

    // Almeno un'ottava di altezza, cosi' poche note non riempiono tutta la corsia
    const int range = std::max (12, hi - lo + 1);
    const int bottom = lo - (range - (hi - lo + 1)) / 2;
    const float rowH = std::max (2.0f, area.getHeight() / (float) range);
    g.setColour (colour);

    for (auto& n : take.notes)
    {
        const float x1 = xForTime (n.start);
        const float x2 = std::max (x1 + 3.0f, xForTime (n.held ? now : n.end));
        const float y = area.getBottom() - area.getHeight() * (float) (n.pitch - bottom + 1) / (float) range;
        g.fillRoundedRectangle ({ x1, y, x2 - x1, std::min (rowH, 4.0f) }, 1.0f);
    }
}

inline juce::String armTooltip (recording::Recorder& recorder, tracktion::AudioTrack& t)
{
    if (recorder.getLiveTake (t) != nullptr)
        return "Sta registrando da " + recording::getInputName (t);

    juce::String s = recorder.isAutoArmed (t) && ! recording::isExplicitlyArmed (t)
                        ? juce::String::fromUTF8 ("Pronta perch\xc3\xa9 selezionata: un clic la arma e la tiene armata")
                        : juce::String (recorder.isArmed (t) ? "Armata: un clic la disarma" : "Arma per la registrazione");
    return s + " (ingresso: " + recording::getInputName (t) + ")";
}

/** Pulsante di armamento di una traccia (stessa forma di M e S nel mixer). */
class ArmButton final : public juce::Button
{
public:
    ArmButton() : juce::Button ("Arma") {}

    void setState (ArmState next)
    {
        // Mentre registra lampeggia
        if (std::exchange (state, next) != next || next == ArmState::recording)
            repaint();
    }

    void paintButton (juce::Graphics& g, bool highlighted, bool) override
    {
        auto r = getLocalBounds().toFloat();
        surface::raised (g, r, metrics::radius, highlighted);
        drawArmButton (g, r, state, highlighted);
    }

private:
    ArmState state = ArmState::off;
};

} // namespace sonora::recordingui
