/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "Biquad.h"
#include "Saturation.h"

#include <array>
#include <vector>

namespace sonora::dsp
{

/** Linea di ritardo di un canale, letta anche tra un campione e l'altro. Alloca solo in prepare. */
class DelayLine
{
public:
    void prepare (int maxSamples)
    {
        buffer.assign ((size_t) std::max (4, maxSamples + 4), 0.0f);
        writePos = 0;
    }

    void reset()                { std::fill (buffer.begin(), buffer.end(), 0.0f); }

    void push (float v)
    {
        buffer[writePos] = v;
        writePos = writePos + 1 < buffer.size() ? writePos + 1 : 0;
    }

    /** Il campione di tanti campioni fa (1 = l'ultimo scritto). */
    float read (float delay) const
    {
        const float d = std::clamp (delay, 1.0f, (float) buffer.size() - 2.0f);
        const auto whole = (size_t) d;
        const float fraction = d - (float) whole;
        const float a = at (whole), b = at (whole + 1);
        return a + (b - a) * fraction;
    }

private:
    float at (size_t back) const    { return buffer[(writePos + buffer.size() - back) % buffer.size()]; }

    std::vector<float> buffer = std::vector<float> (4);
    size_t writePos = 0;
};

//==============================================================================
/** Chorus che allarga una chitarra mono: i due canali oscillano sfasati di un quarto di giro.

    juce::dsp::Chorus muove i due canali insieme, quindi da un segnale mono esce mono; quello
    di Tracktion non ha parametri automatizzabili. */
class Chorus
{
public:
    struct Settings
    {
        float rateHz = 0.8f, depth = 0.4f, mix = 0.4f;      ///< depth e mix da 0 a 1
        bool operator== (const Settings&) const = default;
    };

    void prepare (double newSampleRate)
    {
        sampleRate = newSampleRate;
        smoothing = 1.0f - std::exp (-1.0f / (float) (sampleRate * 0.02));

        for (auto& l : lines)
            l.prepare ((int) (sampleRate * 0.03));

        now = target;
        phase = 0.0;
    }

    void reset()                        { for (auto& l : lines) l.reset(); }
    void set (const Settings& s)        { target = s; }

    void process (float* left, float* right, int numSamples)
    {
        const double turn = 6.283185307179586 / sampleRate;

        for (int i = 0; i < numSamples; ++i)
        {
            now.rateHz += (target.rateHz - now.rateHz) * smoothing;
            now.depth += (target.depth - now.depth) * smoothing;
            now.mix += (target.mix - now.mix) * smoothing;
            phase += turn * now.rateHz;

            if (phase > 6.283185307179586)
                phase -= 6.283185307179586;

            left[i] = tick (lines[0], left[i], (float) std::sin (phase));

            if (right != nullptr)
                right[i] = tick (lines[1], right[i], (float) std::cos (phase));
        }
    }

private:
    float tick (DelayLine& line, float in, float lfo) const
    {
        line.push (in);
        const float ms = 9.0f + 6.0f * now.depth * lfo;
        const float wet = line.read (ms * (float) sampleRate / 1000.0f);
        return in * (1.0f - now.mix * 0.5f) + wet * now.mix;
    }

    Settings now, target;
    std::array<DelayLine, 2> lines;
    double sampleRate = 44100.0, phase = 0.0;
    float smoothing = 1.0f;
};

//==============================================================================
/** Delay con ripetizioni che si scuriscono, e a richiesta rimbalzano tra i due lati.
    Cambiando il tempo si sfuma dal vecchio al nuovo, senza il fischio di un nastro tirato. */
class Echo
{
public:
    static constexpr float maxMs = 2000.0f;

    struct Settings
    {
        float timeMs = 380.0f, feedback = 0.35f, toneHz = 4000.0f, mix = 0.25f;
        bool pingPong = false;
        bool operator== (const Settings&) const = default;
    };

    void prepare (double newSampleRate)
    {
        sampleRate = newSampleRate;
        smoothing = 1.0f - std::exp (-1.0f / (float) (sampleRate * 0.02));

        for (auto& l : lines)
            l.prepare ((int) (sampleRate * maxMs / 1000.0) + 1);

        now = target;
        time = nextTime = samples (target.timeMs);
        blend = 1.0f;
        updateTone();
        reset();
    }

    void reset()
    {
        for (auto& l : lines)
            l.reset();

        for (auto& f : tone)
            f.reset();
    }

    void set (const Settings& s)
    {
        const bool toneChanged = s.toneHz < target.toneHz || s.toneHz > target.toneHz;
        target = s;

        if (toneChanged)
            updateTone();
    }

    void process (float* left, float* right, int numSamples)
    {
        const float fadeStep = 1.0f / (float) (sampleRate * 0.05);

        for (int i = 0; i < numSamples; ++i)
        {
            now.feedback += (target.feedback - now.feedback) * smoothing;
            now.mix += (target.mix - now.mix) * smoothing;

            if (blend >= 1.0f)
            {
                time = nextTime;

                if (const float wanted = samples (target.timeMs); std::abs (wanted - time) > 0.5f)
                {
                    nextTime = wanted;
                    blend = 0.0f;
                }
            }
            else
            {
                blend = std::min (1.0f, blend + fadeStep);
            }

            float wetLeft = tone[0].process (read (lines[0]));

            if (right == nullptr)
            {
                lines[0].push (left[i] + wetLeft * now.feedback);
                left[i] += wetLeft * now.mix;
                continue;
            }

            const float wetRight = tone[1].process (read (lines[1]));

            if (target.pingPong)
            {
                lines[0].push ((left[i] + right[i]) * 0.5f + wetRight * now.feedback);
                lines[1].push (wetLeft);
            }
            else
            {
                lines[0].push (left[i] + wetLeft * now.feedback);
                lines[1].push (right[i] + wetRight * now.feedback);
            }

            left[i] += wetLeft * now.mix;
            right[i] += wetRight * now.mix;
        }
    }

private:
    float samples (float ms) const      { return std::max (1.0f, (float) (sampleRate * std::min (ms, maxMs) / 1000.0)); }

    float read (const DelayLine& l) const
    {
        const float old = l.read (time);
        return blend >= 1.0f && time >= nextTime && time <= nextTime ? old : old + (l.read (nextTime) - old) * blend;
    }

    void updateTone()
    {
        for (auto& f : tone)
            f.lowPass (sampleRate, target.toneHz, 0.6);
    }

    Settings now, target;
    std::array<DelayLine, 2> lines;
    std::array<Biquad, 2> tone;
    double sampleRate = 44100.0;
    float smoothing = 1.0f, time = 1.0f, nextTime = 1.0f, blend = 1.0f;
};

} // namespace sonora::dsp
