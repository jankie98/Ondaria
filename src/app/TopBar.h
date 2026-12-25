/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

#include "Widgets.h"
#include "session/TapTempo.h"

namespace sonora
{

/** Barra superiore: menu, viste, annulla, trasporto, display con posizione e tempo,
    quantizzazione del lancio e palette comandi.

    Quando la finestra e' stretta niente sparisce: quello che non ci sta passa nel menu "...".
*/
class TopBar final : public juce::Component,
                     private juce::Timer
{
public:
    explicit TopBar (tracktion::Engine&);
    ~TopBar() override;

    void setEdit (tracktion::Edit*);

    enum class View { session, arrangement, guitar };
    void setView (View);

    std::function<void (View)> onViewChanged;
    std::function<void()> onShowMenu, onShowCommandPalette;

    /** Trasporto: li gestisce chi possiede il registratore, che deve chiudere le registrazioni. */
    std::function<void()> onTogglePlay, onStop, onRecord, onCapture;
    std::function<bool()> isRecording, canCapture;

    /** Dove finisce la prossima registrazione, scritto sul pulsante REC. */
    std::function<juce::String()> getRecordTarget, getRecordHint;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class RecordButton;

    void timerCallback() override;
    void showTimeSigMenu();
    juce::PopupMenu quantisationMenu();
    void showHiddenMenu();
    void toggleAutomation();
    void tap();

    tracktion::Engine& engine;
    tracktion::Edit* edit = nullptr;

    IconButton menuButton { "Menu", icons::menu() };
    FlatButton sessionButton { "Session" }, arrangementButton { "Arrangement" }, guitarButton { "Guitar Studio" };
    IconButton undoButton { "Annulla (Ctrl+Z)", icons::undo() }, redoButton { "Ripeti (Ctrl+Shift+Z)", icons::redo() };
    IconButton playButton { "Riproduci (Spazio)", icons::play() }, stopButton { "Stop (di nuovo: torna all'inizio)", icons::stop() },
               captureButton { "Cattura quello che hai appena suonato (Ctrl+Shift+C)", icons::capture() },
               automationButton { "Scrivi automazioni: i movimenti delle manopole mentre il brano suona diventano punti", icons::automation() },
               loopButton { "Loop: ripete il tratto segnato sul righello", icons::loop() }, metronomeButton { "Metronomo", icons::metronome() };
    std::unique_ptr<RecordButton> recordButton;
    DragNumber tempo { 20.0, 999.0, 0.01, 2 };
    FlatButton timeSigButton { "4/4", 11.0f }, quantisationButton { "1 battuta", 12.0f };
    FlatButton tapButton { "TAP", 11.0f };
    FlatButton paletteButton { "Ctrl K", 11.5f };
    IconButton moreButton { "Altri comandi della barra", icons::more() };
    TapTempo taps;

    // Display
    juce::Rectangle<int> displayArea, positionArea, clockArea, separatorArea, bpmArea;
    juce::String positionText, clockText;
    int beat = -1, beatsPerBar = 4;             ///< beat: quello che suona, -1 da fermo
};

} // namespace sonora
