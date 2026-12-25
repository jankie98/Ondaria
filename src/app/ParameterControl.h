/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

#include "Theme.h"
#include "devices/Device.h"

namespace sonora
{

/** Manopola rotante con gli stessi gesti ovunque: trascinamento (Maiusc = fine), rotella,
    doppio clic per il valore iniziale, clic destro per il menu. Si puo' bloccare
    (parametro mosso da una macro). Di partenza il valore va da 0 a 1. */
class KnobSlider final : public juce::Slider
{
public:
    KnobSlider();

    std::function<void()> onPopupMenu, onReset;
    std::function<void (double newValue)> onWheel;     ///< se manca, la rotella e' un gesto normale
    std::function<bool()> isLocked;

    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    bool locked() const     { return isLocked != nullptr && isLocked(); }

    bool ignoreDrag = false;
    juce::Point<float> lastDrag;
    double dragValue = 0.0;             ///< in proporzione alla corsa
};

//==============================================================================
/** Un valore di un device del motore che non e' un parametro automatizzabile (la velocita' del
    phaser). Si regola con la stessa manopola, senza automazione ne' macro. */
struct PlainValue
{
    juce::String name;
    juce::CachedValue<float>* value = nullptr;      ///< vive quanto owner
    tracktion::Plugin::Ptr owner;
    juce::NormalisableRange<float> range;
    float defaultValue = 0.0f;
    juce::String unit;
    float displayScale = 1.0f;                      ///< 100 per scrivere una frazione in percento
    int decimals = 1;

    juce::String text() const       { return juce::String (*value * displayScale, decimals); }
};

//==============================================================================
/** Controllo di un parametro automatizzabile, uguale per i device di Ondaria, quelli del
    motore e i plugin esterni: nome, valore da scrivere con un clic, annulla.

    I parametri dei device di Ondaria che sono acceso/spento o una scelta diventano un
    pulsante o un menu; gli altri sono manopole. Dentro un rack, col clic destro si
    assegnano a una macro.
*/
class ParameterControl final : public juce::Component
{
public:
    ParameterControl (tracktion::AutomatableParameter::Ptr, tracktion::RackType::Ptr);
    explicit ParameterControl (PlainValue);
    ~ParameterControl() override;

    void setColour (juce::Colour);

    /** Nome mostrato al posto di quello del parametro. */
    void setTitle (const juce::String& s)       { title = s; repaint(); }

    /** Manopola e scritte grandi, per i pannelli con spazio e per il tocco. */
    void setLarge (bool);

    /** Una riga sola sotto il controllo: il nome, che lascia il posto al valore quando ci si passa sopra. */
    void setNameOnly (bool);

    /** Un cursore verticale al posto della manopola. */
    void setFader (bool);

    /** Dal timer del pannello: riprende valore e macro dal parametro. */
    void refresh();

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;

private:
    class SwitchButton;

    /** Nome e valore occupano due righe; la manopola prende il resto, fino a 46 (o 72). */
    int lineHeight() const                      { return large ? 19 : 14; }
    int knobHeight() const
    {
        const int room = getHeight() - (nameOnly ? 1 : 2) * lineHeight();
        return slider.isVertical() ? juce::jmax (24, room) : juce::jlimit (24, juce::jmax (24, juce::jmin (getWidth(), large || nameOnly ? 72 : 46)), room);
    }

    juce::Rectangle<int> valueArea() const      { return { 0, knobHeight() + (nameOnly ? 0 : lineHeight()), getWidth(), lineHeight() }; }
    void setUpSlider();
    void beginGesture (bool newUndoStep);
    void moveTo (float proportion);
    juce::String getParameterName() const       { return param != nullptr ? param->getParameterName() : plain.name; }
    juce::String getValueText() const           { return param != nullptr ? param->getCurrentValueAsString() : plain.text(); }
    void endGesture();
    void change (float newValue);
    void resetToDefault();
    void showMenu();
    void showChoices();
    void editValue();
    bool canTypeValue() const;
    void drawValue (juce::Graphics&) const;

    tracktion::AutomatableParameter::Ptr param;     ///< nullptr: e' un PlainValue
    PlainValue plain;
    const devices::ParameterSpec* spec = nullptr;   ///< nullptr: non e' un device di Ondaria
    tracktion::RackType::Ptr rack;
    juce::String title;
    KnobSlider slider;
    std::unique_ptr<SwitchButton> button;
    std::unique_ptr<juce::TextEditor> editor;
    juce::String valueText;
    juce::Colour colour { colours::accent };
    std::optional<float> defaultPosition;
    bool typeable = false, large = false, nameOnly = false, hot = false;
    int macro = -2;
    float valueBefore = 0.0f;       ///< all'inizio del gesto, per annulla
    juce::uint32 lastWheel = 0;
};

} // namespace sonora
