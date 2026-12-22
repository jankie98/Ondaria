/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace sonora::dsp
{

/** Guadagno, inversione di fase, muto e scelta dei canali.

    E' tutto un'unica matrice 2x2 (da ingresso a uscita) che raggiunge i valori nuovi
    con una rampa: nessun cambio produce click. Senza allocazioni ne' latenza.
*/
class GainStage
{
public:
    enum class Channels { stereo, mono, left, right };

    struct Settings
    {
        float gainDb = 0.0f;
        Channels channels = Channels::stereo;
        bool invert = false, mute = false;
    };

    void prepare (double sampleRate, double rampSeconds = 0.02)
    {
        rampLength = std::max (1, (int) std::lround (sampleRate * rampSeconds));
        remaining = 0;
        first = true;
    }

    void set (const Settings& s)
    {
        const float g = s.mute ? 0.0f : std::pow (10.0f, s.gainDb / 20.0f) * (s.invert ? -1.0f : 1.0f);
        Matrix next {};   // sinistra da (S, D), destra da (S, D)

        switch (s.channels)
        {
            case Channels::stereo:  next = { g, 0.0f, 0.0f, g }; break;
            case Channels::mono:    next = { g * 0.5f, g * 0.5f, g * 0.5f, g * 0.5f }; break;
            case Channels::left:    next = { g, 0.0f, g, 0.0f }; break;
            case Channels::right:   next = { 0.0f, g, 0.0f, g }; break;
        }

        if (first)
        {
            current = target = next;
            first = false;
            return;
        }

        if (next == target)
            return;

        target = next;
        remaining = rampLength;

        for (size_t i = 0; i < 4; ++i)
            step[i] = (target[i] - current[i]) / (float) rampLength;
    }

    /** right puo' essere nullptr: un canale solo prende guadagno, fase e muto. */
    void process (float* left, float* right, int numSamples)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            if (remaining > 0)
            {
                if (--remaining == 0)
                    current = target;
                else
                    for (size_t k = 0; k < 4; ++k)
                        current[k] += step[k];
            }

            const float l = left[i], r = right != nullptr ? right[i] : left[i];
            left[i] = l * current[0] + r * current[1];

            if (right != nullptr)
                right[i] = l * current[2] + r * current[3];
        }
    }

private:
    using Matrix = std::array<float, 4>;

    Matrix current {}, target {}, step {};
    int rampLength = 1, remaining = 0;
    bool first = true;
};

} // namespace sonora::dsp
