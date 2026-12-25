/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

#include "Widgets.h"

namespace sonora
{

/** Ascolto di un campione della libreria, senza metterlo nel brano: forma d'onda (o note)
    a puntini, play e, a scelta, il tempo del brano.

    Suona in un progetto a parte del motore, collegato alla stessa scheda audio: quello
    aperto non cambia e non riceve modifiche. */
class SamplePreview final : public juce::Component,
                            public juce::SettableTooltipClient,
                            private juce::ChangeListener,
                            private juce::Timer
{
public:
    explicit SamplePreview (tracktion::Engine&);
    ~SamplePreview() override;

    /** Il brano aperto, per seguirne il tempo (puo' rispondere nullptr). */
    std::function<tracktion::Edit*()> getEdit;
    std::function<void (const juce::String&)> onProblem;

    /** Mostra il file; se "ascolta quando scelgo" e' acceso, lo suona. */
    void setFile (const juce::File&);
    void toggle();
    void stop();

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override     { repaint(); }
    void timerCallback() override;
    bool isPlaying() const;
    void play();
    void loadNotes();
    juce::String description() const;

    tracktion::Engine& engine;
    juce::File file;
    double length = 0.0;                                        ///< durata originale, in secondi
    std::unique_ptr<tracktion::SmartThumbnail> thumbnail;       ///< file audio
    std::vector<juce::Rectangle<float>> notes;                  ///< file MIDI, in proporzione (0..1)
    std::unique_ptr<tracktion::Edit> preview;
    tracktion::TimeDuration previewLength;

    juce::Rectangle<int> display;
    IconButton playButton { "Ascolta", icons::play() }, autoButton { "Ascolta quando scelgo", icons::headphones() },
               syncButton { "Al tempo del brano", icons::metronome() };
};

} // namespace sonora
