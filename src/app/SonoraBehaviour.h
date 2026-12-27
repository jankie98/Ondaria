/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>
#include "PluginWindow.h"
#include "TaskOverlay.h"
#include "session/AudioInputs.h"
#include "session/MidiMap.h"

namespace sonora
{

/** Comportamento dell'interfaccia richiesto da Tracktion Engine: qui
    decidiamo come si aprono le finestre dei plugin.
*/
class SonoraUIBehaviour final : public tracktion::UIBehaviour
{
public:
    std::unique_ptr<juce::Component> createPluginWindow (tracktion::PluginWindowState& state) override
    {
        if (auto ws = dynamic_cast<tracktion::Plugin::WindowState*> (&state))
            return PluginWindow::create (ws->plugin);

        return {};
    }

    void recreatePluginWindowContentAsync (tracktion::Plugin& p) override
    {
        if (auto* w = dynamic_cast<PluginWindow*> (p.windowState->pluginWindow.get()))
            return w->recreateEditorAsync();

        UIBehaviour::recreatePluginWindowContentAsync (p);
    }

    // Il render del freeze: gira in sottofondo con un velo e la barra di avanzamento
    void runTaskWithProgressBar (tracktion::ThreadPoolJobWithProgress& job) override
    {
        TaskOverlay::run (job);
    }
};

class SonoraEngineBehaviour final : public recording::AudioInputBehaviour
{
public:
    // Il motore si fermerebbe a quattro device sul Master
    tracktion::EditLimits getEditLimits() override
    {
        auto limits = AudioInputBehaviour::getEditLimits();
        limits.maxNumMasterPlugins = limits.maxPluginsOnTrack;
        return limits;
    }

    // La scansione fuori processo la fa il nostro IsolatedPluginScanner.
    bool canScanPluginsOutOfProcess() override  { return false; }

    /** Quanti thread calcolano l'audio, compreso quello della scheda. Il motore ne userebbe uno per
        ogni CPU, e con buffer piccoli svegliarli tutti a ogni blocco costa piu' del calcolo: su 20
        CPU, a 128 campioni, Ondaria passa dal 40% al 15%. ONDARIA_THREAD_AUDIO cambia il numero,
        per i progetti molto pesanti e per i confronti. */
    int getNumberOfCPUsToUseForAudio() override
    {
        static const int wanted = juce::SystemStats::getEnvironmentVariable ("ONDARIA_THREAD_AUDIO", {}).getIntValue();
        const int available = juce::jmax (1, juce::SystemStats::getNumCpus());
        return juce::jlimit (1, available, wanted > 0 ? wanted : 4);
    }

    /** I comandi fisici associati muovono Ondaria e non arrivano agli strumenti. */
    bool interceptPhysicalMidiMessage (tracktion::MidiInputDevice& device, const juce::MidiMessage& m) override
    {
        return midimap::intercept (device.getName(), m);
    }
};

} // namespace sonora
