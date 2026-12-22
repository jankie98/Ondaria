/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <algorithm>
#include <cmath>

namespace sonora::dsp
{

/** Noise gate per strumenti: soglia con isteresi, tenuta e riduzione regolabile.

    juce::dsp::NoiseGate e' un expander senza isteresi ne' tenuta, e sulla coda di una
    corda che si spegne si apre e chiude di continuo. I canali sono legati: lo stereo
    non si sposta. Senza allocazioni ne' latenza.
*/
class NoiseGate
{
public:
    struct Settings
    {
        float thresholdDb = -50.0f;   ///< sopra: si apre
        float reductionDb = -80.0f;   ///< livello quando e' chiuso
        float hysteresisDb = 6.0f;    ///< si chiude solo questi dB sotto la soglia
        float attackMs = 1.0f, holdMs = 50.0f, releaseMs = 120.0f;

        bool operator== (const Settings&) const = default;
    };

    void prepare (double newSampleRate)
    {
        sampleRate = newSampleRate;
        // Un Mi grave di basso ha un picco ogni 12 ms circa: il livello non deve crollare nel mezzo
        envelopeDecay = std::exp (-1.0f / (float) (sampleRate * 0.02));
        update();
        reset();
    }

    void reset()
    {
        envelope = 0.0f;
        gain = closedGain;
        holdLeft = 0;
        open = false;
    }

    void set (const Settings& s)
    {
        if (s == settings)
            return;

        settings = s;
        update();
    }

    void process (float* left, float* right, int numSamples)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            const float level = right != nullptr ? std::max (std::abs (left[i]), std::abs (right[i])) : std::abs (left[i]);
            envelope = std::max (level, envelope * envelopeDecay);

            if (envelope < 1.0e-9f)
                envelope = 0.0f;

            if (envelope >= openLevel)
            {
                open = true;
                holdLeft = holdSamples;
            }
            else if (open && envelope >= closeLevel)
            {
                holdLeft = holdSamples;
            }
            else if (open && --holdLeft < 0)
            {
                open = false;
            }

            // Si apre in linea retta e si chiude a dB costanti, come si spegne un suono
            gain = open ? std::min (1.0f, gain + attackStep)
                        : std::max (closedGain, gain * releaseFactor);

            left[i] *= gain;

            if (right != nullptr)
                right[i] *= gain;
        }
    }

    bool isOpen() const         { return open; }
    float getGain() const       { return gain; }

private:
    static float toGain (float db)      { return std::pow (10.0f, db / 20.0f); }

    float samples (float ms) const      { return std::max (1.0f, (float) (sampleRate * ms / 1000.0)); }

    void update()
    {
        openLevel = toGain (settings.thresholdDb);
        closeLevel = toGain (settings.thresholdDb - std::max (0.0f, settings.hysteresisDb));
        closedGain = toGain (std::min (0.0f, settings.reductionDb));
        attackStep = (1.0f - closedGain) / samples (settings.attackMs);
        releaseFactor = std::pow (closedGain, 1.0f / samples (settings.releaseMs));
        holdSamples = (int) (sampleRate * settings.holdMs / 1000.0);
    }

    Settings settings;
    double sampleRate = 44100.0;
    float envelope = 0.0f, gain = 1.0f, envelopeDecay = 0.999f;
    float openLevel = 0.0f, closeLevel = 0.0f, closedGain = 0.0f, attackStep = 1.0f, releaseFactor = 0.0f;
    int holdSamples = 0, holdLeft = 0;
    bool open = false;
};

} // namespace sonora::dsp
