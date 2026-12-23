/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

#include "ExportPanel.h"
#include "session/AudioCards.h"
#include "session/AudioInputs.h"

namespace sonora
{

/** MIDI spenti dall'utente: Ondaria accende gli altri da sola. */
juce::StringArray loadMidiInputsOff (tracktion::Engine&);

/** Impostazioni audio e MIDI: scheda e ritardo, ingressi, uscite, controller. */
class AudioSettingsPanel final : public juce::Component,
                                 private juce::Timer,
                                 private juce::ChangeListener
{
public:
    enum class Page { card, inputs, outputs, midi };

    explicit AudioSettingsPanel (tracktion::Engine&);
    ~AudioSettingsPanel() override;

    void show (Page = Page::card);
    void dismiss();

    std::function<void()> onShowDiagnostics;
    std::function<void()> onLayoutChanged;                  ///< nomi o ingressi accesi diversi
    std::function<void()> onBeforeDeviceChange;             ///< ferma il trasporto
    std::function<void (const juce::String&)> onStatus;
    std::function<int()> getSuggestedBuffer;                ///< 0 se l'audio non salta

    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;
    void mouseDown (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    class NavButton;
    class SelectButton;
    class InputRow;
    class OutputRow;
    class MidiRow;

    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;

    /** Rilegge le schede dal sistema. */
    void scan();
    void setPage (Page);
    /** Rifa' la pagina aperta con lo stato di adesso. */
    void refresh();
    /** Per chi sta su una riga: rifare la pagina la distrugge. */
    void refreshLater();
    void refreshCard();
    void rebuildRows();
    void layoutEdited();
    void apply (audiocards::Config);
    void chooseCard (bool input);

    juce::Rectangle<int> panelArea() const;
    juce::Rectangle<int> contentArea() const;
    juce::String labelFor (const std::vector<audiocards::Choice>&, const juce::String& device) const;

    tracktion::Engine& engine;
    Page page = Page::card;
    recording::AudioLayout layout;
    audiocards::Cards cards;
    std::vector<audiocards::Mode> modes;
    audiocards::Config config;
    juce::Array<int> buffers;
    juce::Array<double> rates;
    juce::String error;

    std::vector<std::unique_ptr<NavButton>> nav;
    std::unique_ptr<SelectButton> inputCard, outputCard;
    Segmented buffer, rate, mode;
    juce::Viewport viewport;
    juce::Component rowHolder;
    std::vector<std::unique_ptr<juce::Component>> rows;
    FlatButton diagnosticsButton { "Diagnostica", 12.5f }, closeButton { "Chiudi", 12.5f };

    juce::Rectangle<int> delayArea, warningArea;
};

} // namespace sonora
