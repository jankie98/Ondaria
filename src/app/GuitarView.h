/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "GuitarBrowser.h"
#include "GuitarPanels.h"
#include "TunerReading.h"
#include "session/Recording.h"

namespace sonora
{

/** Guitar Studio: tutto quello che serve per suonare la chitarra in una schermata. A
    sinistra i suoni, in alto suono e accordatore, al centro il modulo scelto tra ingresso e
    uscita, sotto la catena.

    Lavora sulla traccia della chitarra (session/GuitarRig.h): quello che si fa qui si
    ritrova in session e arrangement, e viceversa. */
class GuitarView final : public juce::Component,
                         private juce::Timer
{
public:
    explicit GuitarView (tracktion::Engine&);
    ~GuitarView() override;

    void setEdit (tracktion::Edit*);
    void setRecorder (recording::Recorder*);

    std::function<void (const juce::String&)> onStatus;
    std::function<void()> onShowAudioSettings;

    /** Registra la chitarra o ferma la presa. False se la chitarra non e' ancora pronta. */
    bool toggleRecording();

    /** Quando la traccia della chitarra nasce o la vista compare: la sceglie anche altrove. */
    std::function<void (tracktion::AudioTrack*)> onTrackShown;

    /** Latenza dichiarata dalla scheda, ingresso piu' uscita, in millisecondi (0 = spenta). */
    std::function<double()> getDeviceLatencyMs;

    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;

private:
    class TunerStrip;
    class SoundTitle;
    class InputColumn;
    class OutputColumn;
    class ModulePanel;
    class ChainStrip;

    void timerCallback() override;
    void play (const GuitarPreferences&);
    void showSetup (bool);
    void trackChanged();
    void chooseSound (const guitar::Sound&);
    void stepSound (int direction);
    void showSoundsMenu();
    void showSaveMenu();
    void showSoundMenu (const guitar::Sound&, juce::Point<int>);
    void askSoundName();
    void saveSound (const juce::String& name, bool replace);
    void importCabinet();
    void addModule (const juce::String& type);
    void select (tracktion::Plugin*);
    void status (const juce::String&);
    bool canEdit();
    void ask (const juce::String& title, const juce::String& message, const juce::String& action, std::function<void()> onYes);

    tracktion::Engine& engine;
    tracktion::Edit* edit = nullptr;
    recording::Recorder* recorder = nullptr;
    tracktion::Track::Ptr trackPtr;
    tracktion::AudioTrack* track = nullptr;         ///< lo stesso di trackPtr

    GuitarBrowser browser;
    IconButton previousButton, nextButton, saveButton;
    std::unique_ptr<SoundTitle> title;
    std::unique_ptr<TunerStrip> tuner;
    std::unique_ptr<InputColumn> input;
    std::unique_ptr<OutputColumn> output;
    std::unique_ptr<ModulePanel> panel;
    std::unique_ptr<ChainStrip> chain;
    GuitarSetup setup;
    GuitarRecordBar recordBar;
    bool settingUp = false;                         ///< i tre passi, chiesti dal menu dell'ingresso
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> latencyArea;
    juce::String latencyText;
    int tick = 0;
};

} // namespace sonora
