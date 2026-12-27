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

/** Barra superiore, in tre gruppi: menu, trasporto e display a sinistra; le viste al centro; a destra
    i comandi della vista aperta, metronomo e loop, annulla, gli altri comandi e la palette.

    Niente sparisce: quello che non serve alla vista o non ci sta e' nel menu "...".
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

    /** Un colpo per battere il tempo. */
    void tap();
    void toggleAutomation();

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
    class DisplayButton;

    void timerCallback() override;
    void showTimeSigMenu();
    juce::PopupMenu quantisationMenu();
    void showHiddenMenu();

    tracktion::Engine& engine;
    tracktion::Edit* edit = nullptr;

    IconButton menuButton { "Menu", icons::menu() };
    FlatButton sessionButton { "Session" }, arrangementButton { "Arrangement" }, guitarButton { "Guitar Studio" };
    IconButton undoButton { "Annulla (Ctrl+Z)", icons::undo() }, redoButton { "Ripeti (Ctrl+Shift+Z)", icons::redo() };
    IconButton playButton { "Riproduci (Spazio)", icons::play() }, stopButton { "Stop (di nuovo: torna all'inizio)", icons::stop() },
               captureButton { "Cattura quello che hai appena suonato (Ctrl+Shift+C)", icons::capture() },
               automationButton { "Scrivi automazioni: i movimenti delle manopole mentre il brano suona diventano punti", icons::automation() },
               loopButton { "Loop: ripete il tratto segnato sul righello", icons::loop() }, metronomeButton { "Metronomo", icons::metronome() },
               moreButton { "Altri comandi", icons::more() }, paletteButton { "Palette comandi: cerca azioni, device e plugin (Ctrl+K)", icons::command() };
    std::unique_ptr<RecordButton> recordButton;
    DragNumber tempo { 20.0, 999.0, 0.01, 2 };
    FlatButton quantisationButton { "1 battuta", 12.0f };
    TapTempo taps;

    View view = View::session;
    juce::String quantisation;
    bool capturable = false;
    bool moreHint = false;
    bool longQuantisation = false;              ///< c'e' posto per scrivere anche "Lancio"

    // Display
    std::unique_ptr<DisplayButton> positionButton, tapButton, timeSigButton;
    bool showClock = false;                     ///< minuti e secondi invece delle battute
    void layoutTempo();         ///< numero e "BPM" insieme, al centro della loro parte del display

    juce::Rectangle<int> displayArea, tempoArea, separators[2];
    int tempoColumns = 0;
};

} // namespace sonora
