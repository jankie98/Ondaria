/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "ParameterControl.h"
#include "MidiMapView.h"
#include "Surface.h"
#include "session/ParameterEdit.h"
#include "session/Racks.h"

namespace te = tracktion;

namespace sonora
{

namespace
{
    constexpr float startAngle = juce::MathConstants<float>::pi * 1.25f, endAngle = juce::MathConstants<float>::pi * 2.75f;
}

//==============================================================================
KnobSlider::KnobSlider()
{
    setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    setRange (0.0, 1.0);
    setRotaryParameters (startAngle, endAngle, true);
    setPopupDisplayEnabled (false, false, nullptr);
}

void KnobSlider::mouseDown (const juce::MouseEvent& e)
{
    ignoreDrag = e.mods.isPopupMenu() || locked();

    if (e.mods.isPopupMenu())
    {
        if (onPopupMenu != nullptr)
            onPopupMenu();

        return;
    }

    if (! ignoreDrag)
    {
        lastDrag = e.position;
        dragValue = valueToProportionOfLength (getValue());
        juce::Slider::mouseDown (e);
    }
}

void KnobSlider::mouseDrag (const juce::MouseEvent& e)
{
    if (ignoreDrag)
        return;

    // A piccoli passi, cosi' premere o lasciare Maiusc a meta' corsa non fa saltare il valore
    const auto delta = e.position - lastDrag;
    lastDrag = e.position;
    dragValue = juce::jlimit (0.0, 1.0, dragValue + (delta.x - delta.y) * (isVertical() ? 1.0 / juce::jmax (24, getHeight() - 14) : 0.004) * (e.mods.isShiftDown() ? 0.1 : 1.0));
    setValue (proportionOfLengthToValue (dragValue), juce::sendNotificationSync);
}

void KnobSlider::mouseUp (const juce::MouseEvent& e)
{
    if (! ignoreDrag)
        juce::Slider::mouseUp (e);

    ignoreDrag = false;
}

void KnobSlider::mouseDoubleClick (const juce::MouseEvent& e)
{
    // Arriva dopo il mouseUp del secondo clic, quindi il gesto del trascinamento e' gia' chiuso
    if (! e.mods.isPopupMenu() && ! locked() && onReset != nullptr)
        onReset();
}

void KnobSlider::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    // Una rotella orizzontale fa scorrere la catena
    if (std::abs (w.deltaX) > std::abs (w.deltaY))
        return juce::Component::mouseWheelMove (e, w);

    if (locked() || ! isEnabled() || juce::exactlyEqual (w.deltaY, 0.0f))
        return;

    const double step = (e.mods.isShiftDown() ? 0.001 : 0.01) * (w.isReversed ? -1.0 : 1.0);
    // I touchpad mandano molti eventi piccoli: li si segue in proporzione
    const double amount = w.isSmooth ? w.deltaY * 10.0 * step : (w.deltaY > 0 ? step : -step);

    const double next = proportionOfLengthToValue (juce::jlimit (0.0, 1.0, valueToProportionOfLength (getValue()) + amount));

    if (onWheel != nullptr)
        return onWheel (next);

    if (onDragStart != nullptr)
        onDragStart();

    setValue (next, juce::sendNotificationSync);

    if (onDragEnd != nullptr)
        onDragEnd();
}

//==============================================================================
/** Pulsante acceso/spento o menu di scelte, al posto della manopola. */
class ParameterControl::SwitchButton final : public juce::Button
{
public:
    SwitchButton (const devices::ParameterSpec& s) : juce::Button (s.name), spec (s)
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setTriggeredOnMouseDown (spec.kind == devices::ParameterSpec::Kind::choice);
    }

    juce::Colour onColour;
    juce::String text;
    std::function<void()> onPopupMenu;

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
        {
            if (onPopupMenu != nullptr)
                onPopupMenu();
        }
        else
        {
            juce::Button::mouseDown (e);
        }
    }

    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        const bool isChoice = spec.kind == devices::ParameterSpec::Kind::choice;
        auto r = getLocalBounds().toFloat();
        const bool on = getToggleState();

        surface::raised (g, r, metrics::radius, highlighted, down, on ? onColour : juce::Colour());
        g.setColour (on ? theme::textOn (onColour) : (isChoice ? colours::text : colours::textMid));

        if (! isChoice)
        {
            g.setFont (fonts::ui (12.0f, fonts::Weight::semibold));
            g.drawText (spec.symbol, r, juce::Justification::centred);
            return;
        }

        auto arrow = r.removeFromRight (13.0f).withSizeKeepingCentre (6.0f, 3.0f).translated (-2.0f, 0.5f);
        g.setFont (fonts::ui (getHeight() > 26 ? 12.0f : 10.0f));
        g.drawText (text, r.withTrimmedLeft (3.0f), juce::Justification::centred, true);

        juce::Path p;
        p.startNewSubPath (arrow.getTopLeft());
        p.lineTo (arrow.getCentreX(), arrow.getBottom());
        p.lineTo (arrow.getTopRight());
        g.setColour (colours::textDim);
        g.strokePath (p, juce::PathStrokeType (1.3f));
    }

private:
    const devices::ParameterSpec& spec;
};

//==============================================================================
ParameterControl::ParameterControl (te::AutomatableParameter::Ptr p, te::RackType::Ptr r)
    : param (std::move (p)), rack (std::move (r))
{
    midiui::mark (*this, midimap::targets::parameter (*param));

    if (auto d = dynamic_cast<devices::DeviceParameter*> (param.get()))
        spec = &d->spec;

    if (auto d = param->getDefaultValue())
        defaultPosition = juce::jlimit (0.0f, 1.0f, param->valueRange.convertTo0to1 (param->getValueRange().clipValue (*d)));

    using Kind = devices::ParameterSpec::Kind;

    if (spec != nullptr && spec->kind != Kind::continuous)
    {
        button = std::make_unique<SwitchButton> (*spec);
        button->onPopupMenu = [this] { showMenu(); };
        button->onClick = [this]
        {
            if (macro >= 0)
                return;

            if (spec->kind == Kind::toggle)
                change (param->getCurrentValue() >= 0.5f ? 0.0f : 1.0f);
            else
                showChoices();
        };
        addAndMakeVisible (*button);
    }
    else
    {
        setUpSlider();
        typeable = canTypeValue();
    }

    refresh();
}

ParameterControl::ParameterControl (PlainValue v) : plain (std::move (v))
{
    defaultPosition = plain.range.convertTo0to1 (plain.defaultValue);
    typeable = true;
    setUpSlider();
    refresh();
}

ParameterControl::~ParameterControl() = default;

void ParameterControl::setUpSlider()
{
    slider.onDragStart = [this] { beginGesture (true); };
    slider.onDragEnd = [this] { endGesture(); };
    slider.onWheel = [this] (double v)
    {
        // Una serie di scatti ravvicinati si annulla tutta insieme
        const auto now = juce::Time::getMillisecondCounter();
        beginGesture (now - std::exchange (lastWheel, now) > 700);
        slider.setValue (v, juce::sendNotificationSync);
        endGesture();
    };
    slider.onValueChange = [this] { moveTo ((float) slider.getValue()); };
    slider.onReset = [this] { resetToDefault(); };
    slider.isLocked = [this] { return macro >= 0; };
    slider.onPopupMenu = [this] { showMenu(); };
    addAndMakeVisible (slider);

    // Con valori sopra e sotto zero l'arco parte dal centro
    if (spec != nullptr && spec->showPlus)
        slider.getProperties().set (bipolarKnob, true);

    if (defaultPosition.has_value())
        slider.getProperties().set (knobDefault, *defaultPosition);
}

void ParameterControl::moveTo (float proportion)
{
    if (param != nullptr)
        param->setNormalisedParameter (proportion, juce::sendNotification);
    else
        *plain.value = plain.range.convertFrom0to1 (proportion);
}

void ParameterControl::setColour (juce::Colour c)
{
    colour = c;
    macro = -2;     // riapplica i colori
    refresh();
}

void ParameterControl::setLarge (bool b)
{
    large = b;
    resized();
    repaint();
}

void ParameterControl::setNameOnly (bool b)
{
    nameOnly = b;
    resized();
    repaint();
}

void ParameterControl::setFader (bool b)
{
    // Il cursore segue il trascinamento da dove si trova, senza saltare sotto il mouse
    slider.setSliderStyle (b ? juce::Slider::LinearVertical : juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setSliderSnapsToMousePosition (! b);
    slider.getProperties().set (filledFader, b);
    resized();
    repaint();
}

void ParameterControl::beginGesture (bool newUndoStep)
{
    if (newUndoStep)
        (param != nullptr ? param->getEdit() : plain.owner->edit).getUndoManager().beginNewTransaction (getParameterName());

    // Un valore semplice sta nello stato del device, che annulla da solo
    if (param == nullptr)
        return;

    valueBefore = param->getCurrentExplicitValue();
    param->parameterChangeGestureBegin();
}

void ParameterControl::endGesture()
{
    if (param == nullptr)
        return;

    param->parameterChangeGestureEnd();
    parameters::recordChange (*param, valueBefore);
}

void ParameterControl::change (float newValue)
{
    beginGesture (true);

    if (param != nullptr)
        param->setParameter (param->snapToState (param->getValueRange().clipValue (newValue)), juce::sendNotification);
    else
        *plain.value = plain.range.getRange().clipValue (newValue);

    endGesture();
    refresh();
}

void ParameterControl::resetToDefault()
{
    if (! defaultPosition.has_value() || macro >= 0)
        return;

    change (param != nullptr ? param->valueRange.convertFrom0to1 (*defaultPosition) : plain.defaultValue);
    slider.setValue (*defaultPosition, juce::dontSendNotification);
}

bool ParameterControl::canTypeValue() const
{
    // Alcuni plugin non sanno rileggere i propri testi: in quel caso il numero non si scrive.
    // valueToString non basta per i plugin esterni, che danno solo il testo del valore attuale.
    const auto range = param->getValueRange();

    if (range.isEmpty())
        return false;

    const auto back = param->stringToValue (param->getCurrentValueAsString());
    return std::isfinite (back) && std::abs (back - param->getCurrentValue()) <= range.getLength() * 0.02f;
}

void ParameterControl::refresh()
{
    if (button == nullptr && ! slider.isMouseButtonDown())
        slider.setValue (param != nullptr ? param->getCurrentNormalisedValue()
                                          : plain.range.convertTo0to1 (plain.range.getRange().clipValue (*plain.value)), juce::dontSendNotification);

    if (nameOnly && std::exchange (hot, isMouseOver (true) || slider.isMouseButtonDown()) != (isMouseOver (true) || slider.isMouseButtonDown()))
        repaint();

    auto text = param != nullptr ? param->getCurrentValueAsStringWithLabel() : plain.text() + " " + plain.unit;
    const int newMacro = rack != nullptr && param != nullptr ? racks::getMacroFor (*rack, *param) : -1;

    if (text == valueText && newMacro == macro)
        return;

    valueText = text;
    macro = newMacro;

    const auto name = getParameterName();
    auto tip = macro >= 0 ? name + ": la muove " + racks::getMacroName (*rack, macro) + " (clic destro per toglierla)"
                          : name + (button == nullptr ? ". Maiusc per regolare fine" + juce::String (defaultPosition ? ", doppio clic per il valore iniziale" : "")
                                                      : juce::String())
                                 + (rack != nullptr ? (button == nullptr ? ", clic destro: assegna a una macro" : ". Clic destro: assegna a una macro") : "");

    if (button != nullptr)
    {
        button->setTooltip (tip);
        button->onColour = macro >= 0 ? colours::accent : (spec->silences ? colours::warning : colour);
        button->text = valueText;
        button->setToggleState (spec->kind == devices::ParameterSpec::Kind::toggle && param->getCurrentValue() >= 0.5f,
                                juce::dontSendNotification);
        button->repaint();
    }
    else
    {
        slider.setTooltip (tip);
        slider.setColour (juce::Slider::rotarySliderFillColourId, macro >= 0 ? colours::accent : colour);
        slider.setColour (juce::Slider::trackColourId, macro >= 0 ? colours::accent : colour);
    }

    repaint();
}

void ParameterControl::drawValue (juce::Graphics& g) const
{
    // Se non ci sta tutto si rinuncia all'unita', mai alle cifre
    const bool fits = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), valueText) <= (float) getWidth();
    g.drawText (fits ? valueText : valueText.upToLastOccurrenceOf (" ", false, false), valueArea(), juce::Justification::centred, true);
}

void ParameterControl::paint (juce::Graphics& g)
{
    if (macro >= 0)
    {
        // Etichetta della macro sopra la manopola
        auto badge = juce::Rectangle<float> ((float) getWidth() - 24.0f, 0.0f, 22.0f, 14.0f);
        g.setColour (colours::accent.withAlpha (0.2f));
        g.fillRoundedRectangle (badge, 3.0f);
        g.setColour (colours::accent);
        g.setFont (fonts::mono (10.5f));
        g.drawText ("M" + juce::String (macro + 1), badge, juce::Justification::centred);
    }

    auto r = getLocalBounds().withTrimmedTop (knobHeight());

    const bool isChoice = spec != nullptr && spec->kind == devices::ParameterSpec::Kind::choice;

    if (nameOnly && hot && ! isChoice)
    {
        if (editor == nullptr)
        {
            g.setColour (colours::text);
            g.setFont (fonts::mono (10.5f));
            drawValue (g);
        }

        return;
    }

    g.setColour (macro >= 0 ? colours::accent : nameOnly ? colours::text : colours::textDim);
    g.setFont (fonts::ui (large ? 13.0f : 11.0f));
    g.drawFittedText (title.isNotEmpty() ? title : large || param == nullptr ? getParameterName() : param->getParameterShortName (10), r.removeFromTop (lineHeight()), juce::Justification::centred, 1, 0.72f);

    // Una scelta mostra gia' il valore sul pulsante
    if (editor == nullptr && ! nameOnly && ! isChoice)
    {
        g.setColour (colours::textMid);
        g.setFont (fonts::mono (large ? 12.0f : 10.5f));
        drawValue (g);
    }
}

void ParameterControl::resized()
{
    auto top = getLocalBounds().removeFromTop (knobHeight());
    slider.setBounds (slider.isVertical() ? top.withSizeKeepingCentre (juce::jmin (26, getWidth()), top.getHeight()) : top.withSizeKeepingCentre (knobHeight(), knobHeight()));

    if (button != nullptr)
        button->setBounds (top.withSizeKeepingCentre (spec->kind == devices::ParameterSpec::Kind::toggle ? 34 : getWidth() - 2, large ? 30 : 24));

    if (editor != nullptr)
        editor->setBounds (valueArea().expanded (0, 1));
}

void ParameterControl::mouseMove (const juce::MouseEvent& e)
{
    setMouseCursor (typeable && macro < 0 && valueArea().contains (e.getPosition()) ? juce::MouseCursor::IBeamCursor
                                                                                  : juce::MouseCursor::NormalCursor);
}

void ParameterControl::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        showMenu();
    else if (typeable && macro < 0 && valueArea().contains (e.getPosition()))
        editValue();
}

void ParameterControl::editValue()
{
    editor = std::make_unique<juce::TextEditor>();
    editor->setFont (fonts::mono (large ? 12.0f : 10.5f));
    editor->setJustification (juce::Justification::centred);
    editor->setIndents (2, 1);
    editor->setBorder ({});
    editor->setText (getValueText(), false);
    editor->selectAll();

    auto finish = [this] (bool apply)
    {
        if (editor == nullptr)
            return;

        // Da qui in poi le altre notifiche della casella non fanno nulla; si distrugge
        // dopo, perche' siamo dentro una sua chiamata
        std::shared_ptr<juce::TextEditor> old (editor.release());

        // Solo se e' stato scritto qualcosa di diverso: rileggere il testo arrotonda il valore
        const auto text = old->getText().trim();

        if (apply && text.containsAnyOf ("0123456789") && text != getValueText() && macro < 0)
        {
            const auto number = text.replaceCharacter (',', '.');
            change (param != nullptr ? param->stringToValue (number) : number.getFloatValue() / plain.displayScale);
        }

        old->setVisible (false);
        juce::MessageManager::callAsync ([old] {});
        repaint();
    };

    editor->onReturnKey = [finish] { finish (true); };
    editor->onFocusLost = [finish] { finish (true); };
    editor->onEscapeKey = [finish] { finish (false); };

    addAndMakeVisible (*editor);
    resized();
    repaint();
    editor->grabKeyboardFocus();
}

void ParameterControl::showChoices()
{
    juce::PopupMenu m;
    const int current = juce::roundToInt (param->getCurrentValue());

    for (int i = 0; i < spec->choices.size(); ++i)
        m.addItem (spec->choices[i], true, i == current, [safe = juce::Component::SafePointer (this), i]
        {
            if (safe != nullptr)
                safe->change ((float) i);
        });

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (button.get()));
}

void ParameterControl::showMenu()
{
    if (param == nullptr)
        return;

    juce::PopupMenu m, assign;
    auto r = rack;
    auto p = param;

    m.addSectionHeader (param->getParameterName());
    midiui::addMenuItems (m, midimap::targets::parameter (*param));

    if (r == nullptr)
        return m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));

    m.addSeparator();

    for (int i = 0; i < racks::numMacros; ++i)
        assign.addItem (racks::getMacroName (*r, i), true, i == macro, [r, p, i]
        {
            r->edit.getUndoManager().beginNewTransaction ("Assegna alla macro");
            racks::map (*r, i, *p);
        });

    m.addSubMenu ("Assegna alla macro", assign);

    if (macro >= 0)
        m.addItem ("Togli da " + racks::getMacroName (*r, macro), [r, p, i = macro]
        {
            r->edit.getUndoManager().beginNewTransaction ("Togli dalla macro");
            racks::unmap (*r, i, *p);
        });

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
}

} // namespace sonora
