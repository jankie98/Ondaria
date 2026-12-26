/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "Widgets.h"
#include "session/GuitarLooper.h"

namespace sonora
{

struct GuitarRemote;

/** Fader di un parametro: conta lo spostamento, non il punto toccato, cosi' un tocco per sbaglio non
    fa saltare il volume. Doppio clic torna al valore iniziale. */
class ParameterFader final : public juce::Component,
                             public juce::SettableTooltipClient
{
public:
    ParameterFader (tracktion::Plugin&, tracktion::AutomatableParameter::Ptr, bool vertical);
    ~ParameterFader() override;

    /** Dal timer della vista. */
    void refresh();
    juce::String getText() const        { return param->getCurrentValueAsStringWithLabel(); }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override             { endGesture(); }
    void mouseDoubleClick (const juce::MouseEvent&) override;

    juce::Colour colour { colours::accent };

private:
    void endGesture();

    tracktion::Plugin::Ptr keepAlive;
    tracktion::AutomatableParameter::Ptr param;
    const bool vertical;
    float shown = -1.0f, before = 0.0f, start = 0.0f;
    bool dragging = false;
};

//==============================================================================
/** Il pulsante unico del looper: dice che cosa fara' il prossimo colpo, e intorno gira il loop. */
class LoopRing final : public juce::Button
{
public:
    LoopRing();

    void show (const devices::LooperDevice::Status&, bool full);
    void paintButton (juce::Graphics&, bool, bool) override;

private:
    devices::LooperDevice::State state = devices::LooperDevice::State::empty;
    float turn = 0.0f;
    bool full = false;
};

/** Il display a puntini: che cosa sta facendo il looper, e a che punto e'. */
class LoopDisplay final : public juce::Component
{
public:
    void show (const devices::LooperDevice::Status&, double beatsPerBar);
    void paint (juce::Graphics&) override;

private:
    juce::String name { "Vuoto" }, position;
    juce::Colour colour;
};

/** Gli strati, ognuno con il suo numero (un clic lo silenzia) e la sua onda. */
class LoopLanes final : public juce::Component
{
public:
    LoopLanes();
    ~LoopLanes() override;

    void setLarge (bool);
    void refresh (devices::LooperDevice*);

    std::function<void (int layer, bool)> onMute;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class Number;

    juce::Rectangle<int> laneArea (int index) const;
    double visibleLength() const;       ///< campioni su tutta la larghezza

    std::vector<std::unique_ptr<Number>> numbers;
    std::vector<devices::LooperDevice::LayerInfo> layers;
    devices::LooperDevice::Status status;
    bool large = false;
};

//==============================================================================
/** La pagina Looper in fondo a Guitar Studio. */
class GuitarLooperBar final : public juce::Component
{
public:
    explicit GuitarLooperBar (GuitarRemote&);
    ~GuitarLooperBar() override;

    /** Dal timer della vista. */
    void refresh();
    void trackChanged();

    std::function<void()> onShowOptions;

    void resized() override;

private:
    void showLengthMenu();
    void showSaveMenu();

    GuitarRemote& remote;
    LoopRing ring;
    LoopDisplay display;
    LoopLanes lanes;
    FlatButton stopButton { "Ferma", 12.0f }, removeButton { "Togli ultimo", 12.0f }, clearButton { "Svuota", 12.0f },
               lengthButton { {}, 12.0f }, saveButton { "Salva loop", 12.0f };
    IconButton optionsButton;
    std::unique_ptr<ParameterFader> level;
    juce::Label levelLabel;
};

/** Le opzioni del looper, sopra a Guitar Studio. */
class LooperOptions final : public juce::Component
{
public:
    explicit LooperOptions (GuitarRemote&);

    void show();
    void refresh();

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    struct Row
    {
        juce::String name;
        std::vector<std::unique_ptr<FlatButton>> choices;
        std::function<int()> get;
        juce::Rectangle<int> area;
    };

    void addRow (const juce::String& name, const juce::StringArray& choices, std::function<int (devices::LooperDevice&)> get,
                 std::function<void (devices::LooperDevice&, int)> set);
    juce::Rectangle<int> panelArea() const;

    GuitarRemote& remote;
    std::vector<Row> rows;
    FlatButton pedalButton { "Associa il pedale...", 12.5f }, doneButton { "Fatto", 13.0f };
    IconButton closeButton;
    juce::Rectangle<int> pedalArea;
};

} // namespace sonora
