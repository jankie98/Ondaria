/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "ParameterControl.h"
#include "TunerReading.h"
#include "Widgets.h"
#include "session/GuitarRig.h"
#include "session/GuitarTakes.h"

namespace sonora
{

/** Quello che Guitar Studio ricorda da un progetto all'altro. */
struct GuitarPreferences
{
    juce::String input, sound;
    bool headphones = false;    ///< niente casse accese: l'ascolto parte a volume pieno, e riparte con il progetto
    bool ready = false;         ///< i tre passi sono gia' stati fatti

    static GuitarPreferences load (tracktion::Engine&);
    void save (tracktion::Engine&) const;
};

/** Legge il livello di un ingresso, anche se la scheda cambia sotto. */
class InputLevel
{
public:
    explicit InputLevel (tracktion::Engine& e) : engine (e) {}
    ~InputLevel()                               { connect (nullptr); }

    void connect (tracktion::WaveInputDevice*);
    tracktion::WaveInputDevice* getDevice() const   { return device; }

    /** Da chiamare a ogni fotogramma: sale subito, scende piano. */
    float update();

    float getLevel() const                      { return level; }

    /** Il piu' alto degli ultimi due secondi. */
    float getHighest() const                    { return highest; }

private:
    tracktion::Engine& engine;
    tracktion::WaveInputDevice* device = nullptr;
    tracktion::LevelMeasurer::Client client;
    float level = -100.0f, highest = -100.0f;
    juce::uint32 highestTime = 0;

    JUCE_DECLARE_NON_COPYABLE (InputLevel)
};

/** Livelli che contano per una chitarra, in dB. */
namespace guitarlevel
{
    inline constexpr float silent = -55.0f, low = -30.0f, high = -5.0f, clipping = -1.0f;
}

//==============================================================================
/** Nome del preset in uso, sul display; un clic apre l'elenco. */
class PresetDisplay final : public juce::Button
{
public:
    PresetDisplay();

    void set (const juce::String& newName, bool newModified);
    void paintButton (juce::Graphics&, bool, bool) override;

private:
    juce::String name;
    bool modified = false;
};

//==============================================================================
/** Accordatore sempre in vista: nota, scala in cent e scostamento. Un clic zittisce la chitarra
    e lo lascia acceso; finche' e' muta lo dice, su ogni schermo. */
class TunerStrip final : public juce::Component,
                         public juce::SettableTooltipClient
{
public:
    TunerStrip();

    /** Per leggerlo da lontano, sul palco. */
    void setLarge (bool b)                      { large = b; repaint(); }

    /** Dal timer della vista. */
    void refresh (tracktion::AudioTrack*);

    std::function<void()> onToggleMute;

    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    TunerReading reading;
    bool present = false, large = false, muted = false;
};

//==============================================================================
/** I passi del primo avvio: ingresso, livello, suono, cuffie o casse. Non tocca il progetto finche' non
    si preme Suona. */
class GuitarSetup final : public juce::Component
{
public:
    explicit GuitarSetup (tracktion::Engine&);
    ~GuitarSetup() override;

    void setEdit (tracktion::Edit*);

    /** Parte dalle scelte gia' fatte. */
    void begin (const GuitarPreferences&);

    /** Dal timer della vista. */
    void refresh();

    std::function<void (const GuitarPreferences&)> onPlay;
    std::function<void (const GuitarPreferences&)> onExplore;       ///< entra senza ingresso, per provare suoni e controlli
    std::function<void()> onShowAudioSettings;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class InputRow;
    class SoundCard;

    void updateInputs();
    void choose (const juce::String& inputID, bool byHand);
    void chooseListening (bool withHeadphones);
    bool hasInput() const           { return ! rows.empty(); }

    tracktion::Engine& engine;
    tracktion::Edit* edit = nullptr;
    GuitarPreferences choice;
    bool chosenByHand = false;
    int ticks = 0;

    juce::Viewport viewport;
    juce::Component rowHolder;
    std::vector<std::unique_ptr<InputRow>> rows;
    std::vector<std::unique_ptr<SoundCard>> sounds;
    std::unique_ptr<SoundCard> headphones, speakers;
    InputLevel level;
    float peak = -100.0f;
    KnobSlider trim;
    FlatButton settingsButton { "Impostazioni audio...", 12.0f }, playButton { "Suona", 14.0f },
               exploreButton { "Esplora senza suonare", 13.0f };
    juce::Rectangle<int> heading, inputCard, levelCard, soundCard, listenCard, messageArea, barArea, trimLabel, adviceArea;
};

//==============================================================================
/** Le quattro varianti del suono, A B C D. Quelle ancora vuote sono spente. */
class VariantStrip final : public juce::Component
{
public:
    VariantStrip();
    ~VariantStrip() override;

    void refresh (tracktion::AudioTrack*);

    std::function<void (int)> onChosen, onCleared;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class Letter;

    juce::Rectangle<int> well() const;

    std::vector<std::unique_ptr<Letter>> letters;
};

//==============================================================================
/** Registra, tempo e scelta delle prese, le due onde (pulita e col suono) e cosa registrare. */
class GuitarRecordBar final : public juce::Component
{
public:
    explicit GuitarRecordBar (tracktion::Engine&);
    ~GuitarRecordBar() override;

    void setTrack (tracktion::AudioTrack*, recording::Recorder*);

    /** Dal timer della vista. */
    void refresh();

    /** Senza ingresso non c'e' niente da registrare: lo dice, e spegne il pulsante. */
    void setHasInput (bool);

    /** Avvia o ferma la presa. */
    void toggle();
    bool isRecording() const                    { return recording; }

    std::function<void (const juce::String&)> onStatus, onProblem;

    /** I preset fra cui scegliere per risuonare una presa. */
    std::function<const std::vector<guitar::Sound>&()> getSounds;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class RecordButton;
    class Lane;
    class LaneLabel;

    void showCountInMenu();
    juce::String countInText() const;
    void findTakes();
    guitar::Take getShownTake() const;
    tracktion::Clip* findClip (tracktion::EditItemID) const;
    void listenTo (tracktion::Clip*);
    void showPresetMenu();
    void playThrough (const guitar::Sound&);
    void replay();
    void updateReplay (const tracktion::Clip* shown);

    tracktion::Engine& engine;
    tracktion::AudioTrack* track = nullptr;
    juce::WeakReference<recording::Recorder> recorder;

    std::unique_ptr<RecordButton> button;
    std::unique_ptr<Lane> di, sound;
    std::unique_ptr<LaneLabel> diLabel, soundLabel;
    IconButton previousTake { "Presa precedente", icons::chevron (-1) }, nextTake { "Presa successiva", icons::chevron (1) };
    FlatButton replayButton { "Riascolta", 12.0f }, countInButton { {}, 12.0f }, presetButton { {}, 12.0f };
    FlatButton modes[3] { FlatButton { "Solo DI", 12.0f }, FlatButton { "DI e suono", 12.0f }, FlatButton { "Solo suono", 12.0f } };
    std::vector<guitar::Take> takes;            ///< dalla prima all'ultima
    int chosen = 0;
    juce::Rectangle<int> timeArea, noteArea, modeArea;
    juce::String timeText { "00:00.0" }, noteText;
    bool recording = false, replaying = false;
};

} // namespace sonora
