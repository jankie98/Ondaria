/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "GuitarBrowser.h"
#include "GuitarPanels.h"
#include "GuitarStage.h"
#include "TunerReading.h"
#include "session/Recording.h"

namespace sonora
{

/** Guitar Studio: tutto quello che serve per suonare la chitarra in una schermata. A
    sinistra i preset, in alto preset e accordatore, al centro la testata con la cassa (o il
    pedale aperto) tra ingresso e uscita, sotto la pedaliera e la barra per registrare.

    Lavora sulla traccia della chitarra (session/GuitarRig.h): quello che si fa qui si
    ritrova in session e arrangement, e viceversa. */
class GuitarView final : public juce::Component,
                         public GuitarRemote,
                         private juce::Timer
{
public:
    explicit GuitarView (tracktion::Engine&);
    ~GuitarView() override;

    void setEdit (tracktion::Edit*);
    void setRecorder (recording::Recorder*);

    std::function<void (const juce::String&)> onStatus;
    std::function<void (const juce::String&)> onProblem;    ///< resta scritto finche' non lo si chiude

    void focusSearch()                          { sidePeek.peek(); browser.focusSearch(); }

    /** L'elenco a sinistra si riduce insieme alla libreria delle altre viste. */
    void setBrowserCollapsed (bool b)           { sidePeek.setCollapsed (b); }
    std::function<void (bool)> onBrowserCollapsed;
    std::function<void()> onShowAudioSettings;

    /** Registra la chitarra o ferma la presa. False se la chitarra non e' ancora pronta. */
    bool toggleRecording();

    /** Schermo da palco: la finestra principale lo mostra sopra a tutto quando onLiveChanged lo chiede. */
    GuitarLive& getLiveView()                   { return live; }
    bool isLive() const                         { return live.isVisible(); }
    void setLive (bool);
    std::function<void (bool)> onLiveChanged;

    /** Finestra piccola che resta sopra alle altre. */
    void showCompactWindow (bool);
    bool isCompactWindowOpen() const            { return compact != nullptr; }
    std::function<void (bool)> onCompactChanged;

    // GuitarRemote
    tracktion::AudioTrack* getGuitar() override                 { return settingUp ? nullptr : track; }
    recording::Recorder* getRecorder() override                 { return recorder; }
    const std::vector<guitar::Sound>& getSounds() override      { return browser.getSounds(); }
    void chooseSound (const guitar::Sound&) override;
    void stepSound (int direction) override;
    void record() override                                      { toggleRecording(); }
    void toggleMute() override;
    void chooseVariant (int index);
    devices::LooperDevice* getLooper (bool create = false) override;
    void pressLooper() override;
    void pedalLooper (bool down);                               ///< un pedale solo per tutto il looper
    void saveLoop (capture::Destination) override;
    void playComparison();                                      ///< riascolta la presa del confronto, o la ferma
    void stepVersion();                                         ///< il suono successivo del confronto
    void showMessage (const juce::String& s) override           { notice (s); }
    void setLiveView (bool b) override                          { setLive (b); }
    void setCompactView (bool b) override                       { showCompactWindow (b); }

    /** Quando la traccia della chitarra nasce o la vista compare: la sceglie anche altrove. */
    std::function<void (tracktion::AudioTrack*)> onTrackShown;

    /** Latenza dichiarata dalla scheda, ingresso piu' uscita, in millisecondi (0 = spenta). */
    std::function<double()> getDeviceLatencyMs;

    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    class InputColumn;
    class OutputColumn;
    class AmpBar;
    class ModulePanel;
    class ChainStrip;

    void timerCallback() override;
    void play (const GuitarPreferences&, bool withInput);
    void confirmListening (const juce::String& success, int attempts = 10);     ///< controlla che la chitarra passi davvero, poi lo dice
    void showSetup (bool);
    void trackChanged();
    void updateTimer();
    void showSoundsMenu();
    void clearVariant (int index);
    void showSaveMenu();
    void addSaveItems (juce::PopupMenu&);
    void showSoundMenu (const guitar::Sound&, juce::Point<int>);
    void askSoundName();
    void saveSound (const juce::String& name, bool replace);
    void importCabinet();
    void importModels();
    void chooseModel (const juce::File&);
    void chooseCabinet (const juce::File&);
    void showModelMenu (const juce::File&, juce::Point<int>);
    void browseTones (const juce::String& format, const juce::String& gears);
    void chooseTone();
    void welcomeToTones();
    void showTones (bool);
    void loadTone (const tone3000::Tone&, const tone3000::Model&, tracktion::Plugin* replacing = nullptr);
    void toneFailed (const tone3000::Status&);
    void updateVisibility();
    enum class Page { record, looper, compare };
    void showPage (Page);
    bool canLoop();                                 ///< c'e' una chitarra da registrare nel loop; se no lo dice
    void addAmpItems (juce::PopupMenu&, tracktion::Plugin::Ptr amp);
    juce::String getModelInfo (tracktion::Plugin::Ptr) const;       ///< autore e marca di un modello NAM, se li dice
    void addModule (const juce::String& type);
    void removeModule (tracktion::Plugin::Ptr);
    void showPedalMenu (juce::Component& target);
    void showAmp();                                 ///< torna alla testata, se c'e'
    void select (tracktion::Plugin*);
    void status (const juce::String&);
    void problem (const juce::String&);

    /** Come status, ma si legge anche in modalita' live e nella finestra compatta. */
    void notice (const juce::String&);
    bool canEdit();
    void ask (const juce::String& title, const juce::String& message, const juce::String& action, std::function<void()> onYes);

    tracktion::Engine& engine;
    tracktion::Edit* edit = nullptr;
    recording::Recorder* recorder = nullptr;
    tracktion::Track::Ptr trackPtr;
    tracktion::AudioTrack* track = nullptr;         ///< lo stesso di trackPtr

    // Prima di chi li usa: si distruggono per ultimi
    tone3000::Client tones;
    ToneImages toneImages;
    juce::String toneFormat { "nam" }, toneGears;   ///< dell'ultima pagina da cui si e' sfogliato
    bool showingTones = false;

    GuitarBrowser browser;
    SidePeek sidePeek { browser, [this] { browser.setState (sidePeek.getState()); resized(); } };
    ToneList toneList;
    ToneWelcome toneWelcome;
    IconButton previousButton, nextButton, saveButton, compactButton, liveButton;
    std::unique_ptr<PresetDisplay> title;
    std::unique_ptr<AmpBar> ampBar;
    VariantStrip variants;
    std::unique_ptr<TunerStrip> tuner;
    std::unique_ptr<InputColumn> input;
    std::unique_ptr<OutputColumn> output;
    std::unique_ptr<ModulePanel> panel;
    std::unique_ptr<ChainStrip> chain;
    GuitarSetup setup;
    GuitarRecordBar recordBar;
    GuitarLooperBar looperBar;
    LooperOptions looperOptions;
    GuitarCompareBar compareBar;
    SoundPicker soundPicker;
    FlatButton pageButtons[3] { FlatButton { "Registra", 12.0f }, FlatButton { "Looper", 12.0f }, FlatButton { "Reamping", 12.0f } };
    juce::Rectangle<int> dockArea, pagesArea;       ///< il pannello in fondo, e le sue linguette
    Page page = Page::record;
    GuitarLive live;
    std::unique_ptr<juce::DocumentWindow> compact;
    bool settingUp = false;                         ///< i tre passi, chiesti dal menu dell'ingresso
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String latencyText;
    int tick = 0;
};

} // namespace sonora
