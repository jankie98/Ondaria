/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "Widgets.h"

namespace sonora
{

/** Barra in fondo alla finestra: a sinistra messaggi e suggerimenti, a destra CPU, ritardo
    della scheda e nome del progetto.

    Un messaggio sparisce da solo dopo qualche secondo. Un problema resta finche' non lo si
    chiude o non arriva altro: chi suona guarda lo strumento, non la barra. */
class StatusBar final : public juce::Component
{
public:
    static constexpr int height = 26;

    StatusBar();

    void showMessage (const juce::String&);
    void showProblem (const juce::String&);
    bool isShowingProblem() const                   { return problem; }

    /** Cosa si puo' fare dove sta il mouse: compare quando non ci sono messaggi. */
    void setHint (const juce::String&);
    void setProject (const juce::String& name, bool modified);

    /** latencyMs 0 = scheda ferma. */
    void setAudio (float cpu, double latencyMs, bool warning, int interruptions);

    std::function<void()> onShowDiagnostics;

    /** Dal timer della finestra: fa sparire i messaggi vecchi. */
    void tick();

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    int projectWidth() const;

    juce::String text, hint, project;
    bool problem = false;
    juce::uint32 shownAt = 0;
    FlatButton audioButton { "CPU 0%", 11.5f };
    IconButton closeButton { "Chiudi il messaggio", icons::close() };
};

} // namespace sonora
