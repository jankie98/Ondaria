/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "Device.h"
#include "dsp/CabinetModel.h"
#include "dsp/Delays.h"
#include "dsp/GuitarAmp.h"
#include "dsp/Overdrive.h"

namespace sonora::devices
{

/** Chiamato da registerAll. */
void registerAmpDevices (tracktion::Engine&);

/** Fa girare un effetto che satura a quattro volte la frequenza (due se e' gia' alta), con
    i filtri di juce::dsp::Oversampling. Il ritardo dei filtri e' di pochi campioni. */
class Oversampler
{
public:
    void prepare (double sampleRate, int maxBlockSize);
    void reset();

    double getSampleRate() const        { return highRate; }
    double getLatencySeconds() const    { return latency; }

    template <typename Effect>
    void process (Effect& effect, float* left, float* right, int numSamples)
    {
        if (oversampling == nullptr)
            return;

        for (int done = 0; done < numSamples;)
        {
            const int num = juce::jmin (maxBlock, numSamples - done);
            float* channels[] = { left + done, right != nullptr ? right + done : nullptr };
            juce::dsp::AudioBlock<float> block (channels, right != nullptr ? 2u : 1u, (size_t) num);
            auto up = oversampling->processSamplesUp (block);
            effect.process (up.getChannelPointer (0), right != nullptr ? up.getChannelPointer (1) : nullptr, (int) up.getNumSamples());
            oversampling->processSamplesDown (block);
            done += num;
        }
    }

private:
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    int maxBlock = 0;
    double highRate = 0.0, latency = 0.0;
};

//==============================================================================
/** Pedale overdrive. */
class OverdriveDevice final : public Device
{
public:
    explicit OverdriveDevice (tracktion::PluginCreationInfo);
    ~OverdriveDevice() override;

    static const char* xmlTypeName;

    juce::String getName() const override               { return "Overdrive"; }
    juce::String getPluginType() override               { return xmlTypeName; }
    void initialise (const tracktion::PluginInitialisationInfo&) override;
    double getLatencySeconds() override                 { return oversampler.getLatencySeconds(); }

    DeviceParameter &drive, &tone, &level;
    PeakValue inputPeak;

private:
    void process (float*, float*, int) override;
    void clear() override;
    dsp::Overdrive::Settings settings() const;

    Oversampler oversampler;
    dsp::Overdrive effect;
};

//==============================================================================
/** Amplificatore senza cassa: dopo va un Cabinet. */
class AmpDevice final : public Device
{
public:
    explicit AmpDevice (tracktion::PluginCreationInfo);
    ~AmpDevice() override;

    static const char* xmlTypeName;

    juce::String getName() const override               { return "Ampli"; }
    juce::String getPluginType() override               { return xmlTypeName; }
    void initialise (const tracktion::PluginInitialisationInfo&) override;
    double getLatencySeconds() override                 { return oversampler.getLatencySeconds(); }

    DeviceParameter &voice, &gain, &bass, &mid, &treble, &presence, &master;
    dsp::GuitarAmp::Settings settings() const;

private:
    void process (float*, float*, int) override;
    void clear() override;

    Oversampler oversampler;
    dsp::GuitarAmp effect;
};

//==============================================================================
/** Cassa e microfono: convoluzione con una cassa calcolata da Ondaria o con un file IR.

    Il file importato entra nel progetto (e nei preset), quindi non puo' andare perso. La
    convoluzione e' quella di juce::dsp, senza latenza aggiunta.
*/
class CabinetDevice final : public Device,
                            private juce::Timer
{
public:
    explicit CabinetDevice (tracktion::PluginCreationInfo);
    ~CabinetDevice() override;

    static const char* xmlTypeName;

    juce::String getName() const override               { return "Cabinet"; }
    juce::String getPluginType() override               { return xmlTypeName; }
    void initialise (const tracktion::PluginInitialisationInfo&) override;

    /** Mette nel device un file IR (WAV, AIFF, FLAC) e lo sceglie, dentro la voce di annulla
        corrente. Se il file non va bene non cambia niente. source e' l'origine del file
        (session/Tone3000.h). */
    juce::Result importImpulse (const juce::File&, const juce::String& source = {});

    /** Nome del file importato, vuoto se non c'e'. */
    juce::String getImportedName() const;

    /** L'origine data a importImpulse. */
    juce::String getSource() const;

    /** Vero se e' scelto il file importato: senza un file il suono passa senza cassa. */
    bool usesImported() const;

    /** Quanto amplifica una frequenza la cassa scelta, microfono e tagli compresi.
        Per disegnarne la curva: va chiamato dal thread dei messaggi. */
    double getMagnitude (double hz) const;

    /** Cresce a ogni cassa caricata: la curva va ridisegnata. */
    int getLoadCount() const                            { return loadCount; }

    dsp::CabinetTone::Settings settings() const;

    DeviceParameter &model, &mic, &lowCut, &highCut, &level;

private:
    void process (float*, float*, int) override;
    void clear() override;
    void timerCallback() override                       { loadIfNeeded(); }
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
    void loadIfNeeded();

    juce::CriticalSection loadLock;                     // mai preso dal thread audio
    juce::dsp::Convolution convolution;
    dsp::CabinetTone tone;
    std::vector<float> response;                        // la cassa caricata, per la curva
    double responseRate = 44100.0;
    int loadedModel = -1, loadCount = 0;
    std::atomic<bool> impulseChanged { false }, bypass { false };
};

//==============================================================================
/** Chorus che allarga una chitarra mono. */
class ChorusDevice final : public Device
{
public:
    explicit ChorusDevice (tracktion::PluginCreationInfo);
    ~ChorusDevice() override;

    static const char* xmlTypeName;

    juce::String getName() const override               { return "Chorus stereo"; }
    juce::String getPluginType() override               { return xmlTypeName; }
    void initialise (const tracktion::PluginInitialisationInfo&) override;

    DeviceParameter &rate, &depth, &mix;

private:
    void process (float*, float*, int) override;
    void clear() override                               { effect.reset(); }
    dsp::Chorus::Settings settings() const;

    dsp::Chorus effect;
};

//==============================================================================
/** Delay con ripetizioni che si scuriscono, anche da un lato all'altro. */
class EchoDevice final : public Device
{
public:
    explicit EchoDevice (tracktion::PluginCreationInfo);
    ~EchoDevice() override;

    static const char* xmlTypeName;

    juce::String getName() const override               { return "Delay stereo"; }
    juce::String getPluginType() override               { return xmlTypeName; }
    void initialise (const tracktion::PluginInitialisationInfo&) override;
    double getTailLength() const override;

    DeviceParameter &time, &feedback, &tone, &mix, &pingPong;

private:
    void process (float*, float*, int) override;
    void clear() override                               { effect.reset(); }
    dsp::Echo::Settings settings() const;

    dsp::Echo effect;
};

} // namespace sonora::devices
