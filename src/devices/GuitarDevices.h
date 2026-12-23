/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "Device.h"
#include "dsp/GainStage.h"
#include "dsp/NoiseGate.h"
#include "dsp/PitchTracker.h"

namespace sonora::devices
{

/** Aggiunge i device di Ondaria a quelli del motore. Va chiamato prima di aprire un
    progetto: un device sconosciuto resterebbe fuori dalla catena. */
void registerAll (tracktion::Engine&);

//==============================================================================
/** Livello d'ingresso: guadagno, canali, fase e muto, con i meter di ingresso e uscita. */
class GainDevice final : public Device
{
public:
    explicit GainDevice (tracktion::PluginCreationInfo);
    ~GainDevice() override;

    static const char* xmlTypeName;

    juce::String getName() const override               { return "Gain"; }
    juce::String getPluginType() override               { return xmlTypeName; }
    void initialise (const tracktion::PluginInitialisationInfo&) override;

    PeakValue inputPeak, outputPeak;

    /** Vero se il segnale ha superato 0 dBFS, finche' non si azzera. */
    std::atomic<bool> inputClipped { false }, outputClipped { false };

private:
    void process (float*, float*, int) override;
    dsp::GainStage::Settings settings() const;

    DeviceParameter &gain, &channels, &invert, &mute;
    dsp::GainStage stage;
};

//==============================================================================
/** Accordatore cromatico: il suono passa intatto, o tace con "Muto" mentre si accorda. */
class TunerDevice final : public Device
{
public:
    explicit TunerDevice (tracktion::PluginCreationInfo);
    ~TunerDevice() override;

    static const char* xmlTypeName;

    juce::String getName() const override               { return "Accordatore"; }
    juce::String getPluginType() override               { return xmlTypeName; }
    void initialise (const tracktion::PluginInitialisationInfo&) override;

    float getReference() const                          { return reference.getCurrentValue(); }

    /** Muto: l'accordatore ascolta, il resto della catena no. */
    bool isMuted() const                                { return mute.isOn(); }
    void setMuted (bool b)                              { mute.setParameter (b ? 1.0f : 0.0f, juce::sendNotification); }

    dsp::PitchTracker tracker;

private:
    void process (float*, float*, int) override;

    DeviceParameter &reference, &mute;
    dsp::GainStage stage;
};

//==============================================================================
/** Noise gate per chitarra e basso. */
class NoiseGateDevice final : public Device
{
public:
    explicit NoiseGateDevice (tracktion::PluginCreationInfo);
    ~NoiseGateDevice() override;

    static const char* xmlTypeName;

    juce::String getName() const override               { return "Noise Gate"; }
    juce::String getPluginType() override               { return xmlTypeName; }
    void initialise (const tracktion::PluginInitialisationInfo&) override;

    DeviceParameter &threshold, &reduction, &hysteresis, &attack, &hold, &release;

    PeakValue inputPeak;
    std::atomic<bool> open { false };
    std::atomic<float> currentGain { 1.0f };

private:
    void process (float*, float*, int) override;
    void clear() override                               { gate.reset(); }
    dsp::NoiseGate::Settings settings() const;

    dsp::NoiseGate gate;
};

} // namespace sonora::devices
