/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

#include "ArrangementView.h"
#include "CommandPalette.h"
#include "ExportPanel.h"
#include "GuitarView.h"
#include "DiagnosticsPanel.h"
#include "session/Endurance.h"
#include "session/Reference.h"
#include "DeviceChainComponent.h"
#include "AudioClipEditor.h"
#include "AudioSettingsPanel.h"
#include "PianoRoll.h"
#include "PluginBrowserComponent.h"
#include "ManualPanel.h"
#include "MidiMapView.h"
#include "PluginManagerPanel.h"
#include "TabletPanel.h"
#include "UpdatePanel.h"
#include "SessionView.h"
#include "StatusBar.h"
#include "TopBar.h"
#include "host/SandboxedPlugin.h"
#include "session/Automation.h"
#include "session/Capture.h"
#include "session/Recording.h"
#include "session/Recovery.h"

namespace sonora
{

/** Finestra principale: barra superiore, browser a sinistra, session view al
    centro, pannello dettaglio (catena di device o tastiera) in basso.
*/
class MainComponent final : public juce::Component,
                            public juce::DragAndDropContainer,
                            private juce::MidiKeyboardState::Listener,
                            private juce::Timer
{
public:
    explicit MainComponent (tracktion::Engine&);
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    /** Salva il progetto corrente nel suo file. */
    void save();

    /** Prima di uscire o cambiare progetto: salva se ci sono modifiche, poi chiama next.
        Se il salvataggio non riesce chiede cosa fare, e next parte solo se il progetto e'
        al sicuro o si e' scelto discardText. */
    void saveThen (const juce::String& discardText, std::function<void()> next);

private:
    void handleNoteOn (juce::MidiKeyboardState*, int channel, int note, float velocity) override;
    void handleNoteOff (juce::MidiKeyboardState*, int channel, int note, float velocity) override;
    void timerCallback() override;

    void setEdit (std::unique_ptr<tracktion::Edit>);
    void newProject();
    void openProject();
    void openProject (const juce::File&);
    void saveAs (std::function<void()> next = {});
    void saveAs (const juce::File&, std::function<void()> next);
    void projectOpened (std::unique_ptr<tracktion::Edit>);
    void offerRecovery();
    juce::PopupMenu backupsMenu();

    /** Domanda con piu' pulsanti; answer riceve l'indice di quello premuto. Esc vale l'ultimo. */
    void ask (const juce::String& title, const juce::String& message, const juce::StringArray& buttons,
              std::function<void (int)> answer);
    static juce::File getProjectsFolder();

    void insertDevice (const juce::PluginDescription&);
    void showAudioSettings (AudioSettingsPanel::Page = AudioSettingsPanel::Page::card);
    void showMainMenu();
    void showUpdate();
    void toggleTheme();
    void togglePerformance();
    int browserWidth() const;               ///< lo spazio che toglie alle viste
    int openBrowserWidth() const;
    void setBrowserCollapsed (bool);
    void groupSelection();
    void ungroupSelection();
    juce::PopupMenu scaleMenu();
    juce::PopupMenu isolationMenu();
    void setIsolationPolicy (sandbox::Policy);
    juce::String leftOffText() const;
    void setUiScale (float);
    void showCommandPalette();
    void setView (TopBar::View);

    enum class Detail { devices, clip, keyboard };
    void setDetail (Detail);
    void openDetail (Detail);                   ///< come setDetail, e riapre il pannello se e' ridotto
    void setDetailCollapsed (bool);
    void chooseDetailCollapsed (bool);
    void updateAutomaticDetail();
    void startDetailAnimation();
    void updateCollapseButton();
    void loadPanelSizes();
    void savePanelSizes();
    void setUpHandles();
    std::function<void (tracktion::Clip*)> showClip;
    int getDetailHeight() const;
    int targetDetailHeight() const;
    void animateDetail();
    void togglePlay();
    void stopTransport (bool returnToStartIfStopped);
    void toggleRecord();
    void captureNow();
    void showExport();
    void showDiagnostics();
    void showPluginManager();
    void updateMidiInputs();
    void showTablet();
    void setUpMidiMapping();                    ///< i comandi generali da associare (MidiCommands.cpp)
    void setMidiMapping (bool);
    void updateMidiMapping();
    void showManual();                          ///< sul punto sotto il mouse; se e' gia' li', chiude
    std::pair<juce::String, juce::String> manualTopicUnderMouse() const;
    juce::Rectangle<int> placeSideColumn (juce::Rectangle<int>);
    void updateTablet();
    void updateDiagnostics();

    /** Sessioni di riferimento e prova di durata. */
    void createReference (reference::Kind);
    void startEnduranceTest (double seconds);
    void updateEnduranceTest();
    std::unique_ptr<endurance::Test> endEnduranceTest();
    endurance::Sample takeSample() const;
    void status (const juce::String&);

    /** Come status, ma resta scritto finche' non lo si chiude. */
    void problem (const juce::String&);
    void focusSearch();
    juce::String recordTarget() const;
    juce::String recordHint() const;         ///< cosa fa REC adesso
    juce::String armedTracks() const;

    tracktion::Engine& engine;
    std::unique_ptr<capture::Capturer> capturer;      // ascolta sempre, anche cambiando progetto
    std::unique_ptr<tracktion::Edit> edit;
    std::unique_ptr<recording::Recorder> recorder;   // dopo edit: va distrutto prima
    std::unique_ptr<recovery::Autosaver> autosaver;  // anche questo
    std::vector<const void*> midiInputsSeen;         // solo per accorgersi che l'elenco e' cambiato
    std::unique_ptr<juce::FileChooser> chooser;

    TopBar topBar;
    StatusBar statusBar;
    PluginBrowserComponent browser;
    SessionView sessionView;
    ArrangementView arrangement;
    GuitarView guitarView;
    DeviceChainComponent deviceChain;
    PianoRoll pianoRoll;
    AudioClipEditor audioEditor;
    double lastTempo = 0.0;
    Detail detail = Detail::devices;
    FlatButton devicesTab { "Device", 12.0f }, clipTab { "Clip", 12.0f };
    CommandPalette palette;
    ExportPanel exportPanel;
    diagnostics::Monitor monitor;
    int suggestedBuffer = 0;                    ///< l'ultimo consigliato nella barra di stato
    diagnostics::DeviceRestarter restarter;
    std::unique_ptr<endurance::SampleClock> sampleClock;    // solo durante la prova
    std::unique_ptr<endurance::Test> enduranceTest;
    bool enduranceWasLooping = false;
    tracktion::TimeRange enduranceOldLoop;
    DiagnosticsPanel diagnosticsPanel { monitor };
    AudioSettingsPanel audioSettings { engine };
    std::unique_ptr<PluginManagerPanel> pluginManager;
    tablet::Server tabletServer;                ///< spento finche' non si apre il suo pannello
    TabletPanel tabletPanel { tabletServer };
    updater::Updater appUpdater;
    UpdatePanel updatePanel { appUpdater };
    ManualPanel manualPanel;
    midimap::Router midiMap { engine };
    MidiMapPanel midiMapPanel { midiMap };
    MidiMapOverlay midiMapOverlay { *this, midiMap };

    IconButton keyboardButton { "Tastiera MIDI su schermo", icons::keyboard() };
    FlatButton collapseButton { "Riduci", 12.0f };
    ResizeHandle browserHandle { ResizeHandle::Edge::right }, detailHandle { ResizeHandle::Edge::top };
    FlatButton addDeviceButton { "+ Aggiungi device", 12.0f };
    juce::MidiKeyboardState keyboardState;
    juce::MidiKeyboardComponent keyboard { keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard };

    juce::TooltipWindow tooltipWindow { this, 700 };
    bool asking = false;
    TopBar::View view = TopBar::View::session;

    // Misure scelte trascinando i bordi: 0 = quella di partenza
    int chosenBrowserWidth = 0, chosenDeviceHeight = 0, chosenClipHeight = 0;
    bool detailCollapsed = false, detailChosen = false, detailTouched = false;     // chosen: scelto col pulsante, e ricordato
    bool browserCollapsed = false;         ///< resta la striscia con le sezioni, anche in Guitar Studio
    SidePeek sidePeek { browser, [this] { browser.setState (sidePeek.getState()); resized(); repaint(); } };
    juce::String detailTitleShown;

    // Altezza del pannello dettaglio mentre scorre verso quella nuova
    float detailHeightNow = 0.0f;
    bool wasFullScreenBeforePerformance = false;
    bool detailAnimating = false;
    juce::VBlankAttachment vblank { this, [this] { animateDetail(); } };
};

} // namespace sonora
