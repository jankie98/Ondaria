/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "GuitarDevices.h"

namespace te = tracktion;

namespace sonora::devices
{

namespace
{
    float peakOf (const float* left, const float* right, int num)
    {
        auto peak = [num] (const float* d)
        {
            const auto r = juce::FloatVectorOperations::findMinAndMax (d, num);
            return juce::jmax (-r.getStart(), r.getEnd());
        };

        return right != nullptr ? juce::jmax (peak (left), peak (right)) : peak (left);
    }

    ParameterSpec gainSpec()
    {
        auto s = ParameterSpec::continuous ("gain", "Guadagno", -36.0f, 36.0f, 0.0f, 0.0f, "dB", 1);
        s.showPlus = true;
        return s;
    }

    ParameterSpec muteSpec()    { return ParameterSpec::toggle ("mute", "Muto", "M", true); }
}

void registerAll (te::Engine& engine)
{
    auto& pm = engine.getPluginManager();
    pm.createBuiltInType<GainDevice>();
    pm.createBuiltInType<TunerDevice>();
    pm.createBuiltInType<NoiseGateDevice>();
}

//==============================================================================
const char* GainDevice::xmlTypeName = "ondariaGain";

GainDevice::GainDevice (te::PluginCreationInfo info)
    : Device (info),
      gain (add (gainSpec())),
      channels (add (ParameterSpec::choice ("channels", "Canali", { "Stereo", "Mono", "Sinistro", "Destro" }))),
      invert (add (ParameterSpec::toggle ("invert", "Fase", juce::String::fromUTF8 ("\xc3\x98")))),
      mute (add (muteSpec()))
{
}

GainDevice::~GainDevice()
{
    notifyListenersOfDeletion();
}

dsp::GainStage::Settings GainDevice::settings() const
{
    return { gain.getCurrentValue(), (dsp::GainStage::Channels) channels.getChoice(), invert.isOn(), mute.isOn() };
}

void GainDevice::initialise (const te::PluginInitialisationInfo& info)
{
    stage.prepare (info.sampleRate);
    stage.set (settings());
}

void GainDevice::process (float* left, float* right, int num)
{
    // Un soffio sotto 1: i convertitori a 24 bit si fermano appena prima
    constexpr float clip = 0.9999f;

    const float in = peakOf (left, right, num);
    stage.set (settings());
    stage.process (left, right, num);
    const float out = peakOf (left, right, num);

    inputPeak.push (in);
    outputPeak.push (out);

    if (in >= clip)
        inputClipped.store (true, std::memory_order_relaxed);

    if (out >= clip)
        outputClipped.store (true, std::memory_order_relaxed);
}

//==============================================================================
const char* TunerDevice::xmlTypeName = "ondariaTuner";

TunerDevice::TunerDevice (te::PluginCreationInfo info)
    : Device (info),
      reference (add (ParameterSpec::continuous ("reference", "La", 420.0f, 460.0f, 440.0f, 440.0f, "Hz", 0))),
      mute (add (muteSpec()))
{
}

TunerDevice::~TunerDevice()
{
    notifyListenersOfDeletion();
}

void TunerDevice::initialise (const te::PluginInitialisationInfo& info)
{
    tracker.prepare (info.sampleRate);
    stage.prepare (info.sampleRate);
    stage.set ({ .mute = mute.isOn() });
}

void TunerDevice::process (float* left, float* right, int num)
{
    tracker.push (left, right, num);
    stage.set ({ .mute = mute.isOn() });
    stage.process (left, right, num);
}

//==============================================================================
const char* NoiseGateDevice::xmlTypeName = "ondariaNoiseGate";

NoiseGateDevice::NoiseGateDevice (te::PluginCreationInfo info)
    : Device (info),
      threshold  (add (ParameterSpec::continuous ("threshold",  "Soglia",    -80.0f, 0.0f,    -50.0f, -80.0f, "dB", 1))),
      reduction  (add (ParameterSpec::continuous ("reduction",  "Riduzione", -80.0f, 0.0f,    -80.0f, -80.0f, "dB", 0))),
      hysteresis (add (ParameterSpec::continuous ("hysteresis", "Isteresi",    0.0f, 12.0f,     6.0f,   0.0f, "dB", 1))),
      attack     (add (ParameterSpec::continuous ("attack",     "Attacco",     0.1f, 50.0f,     1.0f,   5.0f, "ms", 1))),
      hold       (add (ParameterSpec::continuous ("hold",       "Tenuta",      0.0f, 500.0f,   50.0f, 100.0f, "ms", 0))),
      release    (add (ParameterSpec::continuous ("release",    "Rilascio",    5.0f, 1000.0f, 120.0f, 150.0f, "ms", 0)))
{
}

NoiseGateDevice::~NoiseGateDevice()
{
    notifyListenersOfDeletion();
}

dsp::NoiseGate::Settings NoiseGateDevice::settings() const
{
    return { threshold.getCurrentValue(), reduction.getCurrentValue(), hysteresis.getCurrentValue(),
             attack.getCurrentValue(), hold.getCurrentValue(), release.getCurrentValue() };
}

void NoiseGateDevice::initialise (const te::PluginInitialisationInfo& info)
{
    gate.set (settings());
    gate.prepare (info.sampleRate);
}

void NoiseGateDevice::reset()
{
    // Arriva dal thread dei messaggi: lo stato lo azzera il thread audio
    resetRequested = true;
}

void NoiseGateDevice::process (float* left, float* right, int num)
{
    if (resetRequested.exchange (false))
        gate.reset();

    inputPeak.push (peakOf (left, right, num));
    gate.set (settings());
    gate.process (left, right, num);
    open.store (gate.isOpen(), std::memory_order_relaxed);
    currentGain.store (gate.getGain(), std::memory_order_relaxed);
}

} // namespace sonora::devices
