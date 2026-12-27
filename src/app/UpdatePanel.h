/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "Widgets.h"
#include "session/Updater.h"

namespace sonora
{

/** Pannello "Aggiorna Ondaria": a che punto e' l'aggiornamento e, alla fine, il riavvio.
    Chiuderlo non lo ferma: continua da solo e l'esito arriva nella barra di stato. */
class UpdatePanel final : public juce::Component,
                          private juce::Timer
{
public:
    explicit UpdatePanel (updater::Updater&);

    void show();
    void dismiss();

    std::function<void (const juce::String&)> onStatus, onProblem;
    std::function<void()> onRestart;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    juce::Rectangle<int> panelArea() const;
    void timerCallback() override;
    void refresh();

    updater::Updater& job;
    updater::Updater::State state;
    FlatButton mainButton { {}, 12.5f }, otherButton { {}, 12.5f };
    IconButton closeButton { "Chiudi", icons::close() };
};

} // namespace sonora
