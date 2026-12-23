/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "Biquad.h"
#include "Saturation.h"

#include <array>

namespace sonora::dsp
{

/** Pedale overdrive, della famiglia "medi in avanti": il suono pulito passa sempre, e
    sopra si aggiunge una copia senza bassi, amplificata e schiacciata. Cosi' le corde
    gravi restano definite anche col drive alto.

    Va fatto girare a frequenza sovracampionata: la saturazione crea armoniche che
    altrimenti si ripiegano in fischi. Senza allocazioni ne' latenza.
*/
class Overdrive
{
public:
    struct Settings
    {
        float drive = 4.0f, tone = 5.0f;    ///< da 0 a 10
        float levelDb = 0.0f;

        bool operator== (const Settings&) const = default;
    };

    void prepare (double newSampleRate)
    {
        sampleRate = newSampleRate;
        smoothing = 1.0f - std::exp (-(float) step / (float) (sampleRate * 0.01));
        now = target;

        for (auto& c : channels)
        {
            c.clean.highPass (sampleRate, 30.0, 0.707);
            c.tight.highPass (sampleRate, 500.0, 0.5);
        }

        update();
        reset();
    }

    void reset()
    {
        for (auto& c : channels)
            for (auto f : { &c.clean, &c.tight, &c.tone })
                f->reset();

        untilStep = 0;
    }

    void set (const Settings& s)        { target = s; }

    void process (float* left, float* right, int numSamples)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            if (--untilStep < 0)
            {
                untilStep = step - 1;
                move();
            }

            left[i] = tick (channels[0], left[i]);

            if (right != nullptr)
                right[i] = tick (channels[1], right[i]);
        }
    }

    /** Cosa esce per un valore d'ingresso fermo, per disegnare la curva (senza filtri ne' livello). */
    static float curve (float in, float drive)
    {
        return (in + diodes * softClip (in * driveGain (drive) / diodes)) * makeUp (drive);
    }

private:
    static constexpr int step = 32;
    static constexpr float diodes = 0.35f;      ///< dove si fermano i diodi

    struct Channel { Biquad clean, tight, tone; };

    static float driveGain (float drive)        { return toGain (6.0f + drive * 3.6f); }

    /** Tiene il volume simile girando il drive, per una chitarra a livello normale. */
    static float makeUp (float drive)
    {
        constexpr float reference = 0.15f;
        return 1.4f * reference / (reference + diodes * softClip (reference * driveGain (drive) / diodes));
    }

    float tick (Channel& c, float in) const
    {
        const float clean = c.clean.process (in);
        const float dirt = diodes * softClip (c.tight.process (clean) * gain / diodes);
        return c.tone.process (clean + dirt) * output;
    }

    void move()
    {
        bool moved = approach (now.drive, target.drive, smoothing);
        moved = approach (now.tone, target.tone, smoothing) || moved;
        moved = approach (now.levelDb, target.levelDb, smoothing) || moved;

        if (moved)
            update();
    }

    void update()
    {
        gain = driveGain (now.drive);
        output = makeUp (now.drive) * toGain (now.levelDb);

        for (auto& c : channels)
            c.tone.lowPass (sampleRate, 900.0 * std::pow (2.0, now.tone * 0.32), 0.6);     // da 900 Hz a 8 kHz
    }

    Settings now, target;
    std::array<Channel, 2> channels;
    double sampleRate = 44100.0;
    float smoothing = 1.0f, gain = 1.0f, output = 1.0f;
    int untilStep = 0;
};

} // namespace sonora::dsp
