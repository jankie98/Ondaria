/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "GuitarCompareView.h"
#include "GuitarLooperView.h"
#include "GuitarPanels.h"

namespace sonora
{

/** Quello che gli schermi da suonare possono chiedere a Guitar Studio. */
struct GuitarRemote
{
    virtual ~GuitarRemote() = default;

    virtual tracktion::AudioTrack* getGuitar() = 0;                 ///< nullptr finche' non e' pronta
    virtual recording::Recorder* getRecorder() = 0;
    virtual const std::vector<guitar::Sound>& getSounds() = 0;
    virtual void chooseSound (const guitar::Sound&) = 0;
    virtual void stepSound (int direction) = 0;
    virtual void record() = 0;
    virtual void toggleMute() = 0;                                  ///< muto e accorda
    virtual devices::LooperDevice* getLooper (bool create = false) = 0;     ///< nullptr se non e' ancora servito
    virtual void pressLooper() = 0;                                 ///< il pulsante unico del looper
    virtual void saveLoop (capture::Destination) = 0;
    virtual void showMessage (const juce::String&) = 0;
    virtual void setLiveView (bool) = 0;
    virtual void setCompactView (bool) = 0;
};

//==============================================================================
/** Schermo da palco: suoni in pulsanti grandi, effetti da accendere e spegnere, accordatore
    che si legge da lontano. Numeri da 1 a 8 per i suoni, frecce per scorrere, Esc per uscire. */
class GuitarLive final : public juce::Component
{
public:
    explicit GuitarLive (GuitarRemote&);
    ~GuitarLive() override;

    /** Dal timer della vista. */
    void refresh();

    /** Resta qualche secondo: qui la barra di stato non si vede. */
    void showMessage (const juce::String&);

    /** La traccia e' cambiata: lascia andare tutto quello che le apparteneva. */
    void trackChanged();

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    class Pad;
    class EffectButton;

    static constexpr int padsPerPage = 8;
    void rebuildEffects();
    void showPage (int);
    void showLooper (bool);
    void updateFader();

    GuitarRemote& remote;
    std::vector<std::unique_ptr<Pad>> pads;
    std::vector<std::unique_ptr<EffectButton>> effects;     ///< in fondo Ascolto e Muto e accorda
    std::unique_ptr<ParameterFader> volume;                 ///< della chitarra, o del loop
    LevelMeter meter;
    TunerStrip tuner;
    FlatButton recordButton { "Registra", 16.0f };
    IconButton closeButton, previousPage, nextPage;
    juce::Rectangle<int> titleArea, volumeArea;
    juce::String soundName, position, message;
    juce::uint32 messageEnd = 0;
    int page = 0, ticks = 0;

    // La pagina del looper
    FlatButton pages[2] { FlatButton { "Preset", 15.0f }, FlatButton { "Looper", 15.0f } };
    LoopRing ring;
    LoopDisplay loopDisplay;
    LoopLanes lanes;
    FlatButton loopButtons[3] { FlatButton { "Ferma", 17.0f }, FlatButton { "Togli ultimo", 17.0f }, FlatButton { "Svuota", 17.0f } };
    juce::Rectangle<int> pagesArea, ringArea, lanesArea, loopInfoArea;
    juce::String loopInfo[2];
    bool looperShown = false;
};

//==============================================================================
/** Contenuto della finestra compatta: l'essenziale per suonare mentre si usa altro. */
class GuitarCompact final : public juce::Component
{
public:
    explicit GuitarCompact (GuitarRemote&);
    ~GuitarCompact() override;

    /** La finestra che lo contiene, gia' visibile. */
    static std::unique_ptr<juce::DocumentWindow> createWindow (GuitarRemote&);

    void refresh();
    void trackChanged();
    void showMessage (const juce::String&);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void rebuildControls();

    GuitarRemote& remote;
    IconButton previousButton, nextButton, pinButton, liveButton;
    PresetDisplay soundButton;
    FlatButton recordButton { "Registra", 13.5f }, listenButton { "Ascolto", 13.0f }, muteButton { "Muto e accorda", 12.5f };
    TunerStrip tuner;
    LevelMeter output;
    std::unique_ptr<InputLevel> input;
    std::vector<std::unique_ptr<ParameterControl>> controls;
    tracktion::Plugin::Array shownModules;
    tracktion::Plugin::Ptr shownAmp;            ///< quello delle manopole
    juce::Rectangle<int> panelArea, inputArea;
    juce::String message;
    juce::uint32 messageEnd = 0;
    int ticks = 0;
};

} // namespace sonora
