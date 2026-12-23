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

/** Amplificatore per chitarra: preamplificatore a piu' stadi, toni e finale.

    Tre voci originali, non copie di un modello in commercio: pulito, crunch e alto gain
    cambiano quanti stadi saturano, quanto si stringono i bassi prima di saturare e come
    parte l'equalizzazione. I toni a 5 lasciano la voce com'e'.

    La cassa non c'e': senza un cabinet dopo, il suono e' aspro, come da un'uscita di linea.
    Va fatto girare a frequenza sovracampionata. Senza allocazioni ne' latenza.
*/
class GuitarAmp
{
public:
    enum class Voice { clean, crunch, high };

    struct Settings
    {
        Voice voice = Voice::crunch;
        float gain = 5.0f, bass = 5.0f, mid = 5.0f, treble = 5.0f, presence = 5.0f, master = 5.0f;     ///< da 0 a 10

        bool operator== (const Settings&) const = default;
    };

    void prepare (double newSampleRate)
    {
        sampleRate = newSampleRate;
        smoothing = 1.0f - std::exp (-(float) step / (float) (sampleRate * 0.01));
        fadeStep = 1.0f / (float) (sampleRate * 0.005);
        now = target;
        fade = 1.0f;
        update();
        reset();
    }

    void reset()
    {
        for (auto& c : channels)
            for (auto& f : c)
                f.reset();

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

            // Cambiando voce il suono scende, cambia nel silenzio e risale
            if (now.voice != target.voice)
            {
                fade -= fadeStep;

                if (fade <= 0.0f)
                {
                    fade = 0.0f;
                    now.voice = target.voice;
                    update();
                    reset();
                }
            }
            else if (fade < 1.0f)
            {
                fade = std::min (1.0f, fade + fadeStep);
            }

            left[i] = tick (channels[0], left[i]) * fade;

            if (right != nullptr)
                right[i] = tick (channels[1], right[i]) * fade;
        }
    }

    /** La curva dei toni in dB, per disegnarla. */
    static double toneDb (const Settings& s, double hz)
    {
        constexpr double rate = 192000.0;
        std::array<Biquad, numFilters> f;
        setTone (f, s, rate);
        double gain = 1.0;

        for (int i = bass; i <= presence; ++i)
            gain *= f[(size_t) i].magnitude (rate, hz);

        return 20.0 * std::log10 (std::max (gain, 1.0e-6));
    }

private:
    static constexpr int step = 32;

    enum Filter { tight, between1, block1, between2, block2, bass, mid, treble, presence, air, blockOut, numFilters };

    using Channel = std::array<Biquad, numFilters>;

    struct Character
    {
        float quietDb, loudDb;      ///< guadagno del primo stadio con la manopola a 0 e a 10
        float second, third;        ///< guadagno degli altri stadi, 0 = spento
        float bias;
        double tightHz, betweenHz;
        double bassDb, midDb, trebleDb;
        double power;               ///< quanto lavora il finale
    };

    static const Character& character (Voice v)
    {
        static constexpr Character all[] = {
            { -6.0f, 20.0f, 0.0f, 0.0f, 0.12f,  40.0, 12000.0,  1.0, -3.0, 2.0, 0.7 },
            {  6.0f, 40.0f, 1.8f, 0.0f, 0.25f,  90.0,  8000.0,  0.0,  1.5, 1.0, 1.0 },
            { 20.0f, 52.0f, 3.5f, 2.5f, 0.20f, 140.0,  6500.0,  2.0, -2.0, 2.0, 0.9 },
        };

        return all[(size_t) v];
    }

    static void setTone (Channel& f, const Settings& s, double rate)
    {
        const auto& c = character (s.voice);
        f[bass].lowShelf (rate, 130.0, c.bassDb + (s.bass - 5.0) * 2.4);
        f[mid].peak (rate, 600.0, 0.6, c.midDb + (s.mid - 5.0) * 2.0);
        f[treble].highShelf (rate, 2200.0, c.trebleDb + (s.treble - 5.0) * 2.2);
        f[presence].peak (rate, 4200.0, 0.7, (s.presence - 5.0) * 1.8);
    }

    float preamp (float x, Channel* f) const
    {
        const auto& c = character (now.voice);
        auto filter = [f] (Filter i, float v) { return f != nullptr ? (*f)[i].process (v) : v; };

        x = asymmetricClip (filter (tight, x) * preGain, c.bias);
        x = filter (block1, filter (between1, x));

        if (c.second > 0.0f)
            x = filter (block2, filter (between2, asymmetricClip (x * c.second, -c.bias)));

        if (c.third > 0.0f)
            x = softClip (x * c.third);

        return x;
    }

    float tick (Channel& f, float in) const
    {
        float x = preamp (in, &f) * level;

        for (auto i : { bass, mid, treble, presence })
            x = f[i].process (x);

        // Il finale arrotonda solo i colpi piu' forti, di piu' col master alto
        x = softClip (x * power) / power;
        return f[blockOut].process (f[air].process (x)) * output;
    }

    void move()
    {
        bool moved = false;

        for (auto p : { &Settings::gain, &Settings::bass, &Settings::mid, &Settings::treble, &Settings::presence, &Settings::master })
            moved = approach (now.*p, target.*p, smoothing) || moved;

        if (moved)
            update();
    }

    void update()
    {
        const auto& c = character (now.voice);
        preGain = toGain (c.quietDb + (c.loudDb - c.quietDb) * now.gain / 10.0f);

        // Il volume segue poco il gain: cambiando sporco non si salta di livello
        constexpr float reference = 0.15f;
        level = 0.3f / std::max (0.05f, std::pow (std::abs (preamp (reference, nullptr)), 0.85f));

        // Master: 0 e' silenzio, 5 il volume di partenza, 10 dodici dB sopra
        const float m = now.master / 5.0f;
        output = m * m;
        power = (float) c.power * (0.8f + 0.08f * now.master);

        for (auto& f : channels)
        {
            f[tight].highPass (sampleRate, c.tightHz, 0.6);
            f[between1].lowPass (sampleRate, c.betweenHz, 0.6);
            f[between2].lowPass (sampleRate, c.betweenHz, 0.6);
            f[block1].highPass (sampleRate, 25.0, 0.707);
            f[block2].highPass (sampleRate, 25.0, 0.707);
            f[blockOut].highPass (sampleRate, 20.0, 0.707);
            f[air].lowPass (sampleRate, 14000.0, 0.6);
            setTone (f, now, sampleRate);
        }
    }

    Settings now, target;
    std::array<Channel, 2> channels;
    double sampleRate = 44100.0;
    float smoothing = 1.0f, fade = 1.0f, fadeStep = 1.0f;
    float preGain = 1.0f, level = 1.0f, power = 1.0f, output = 1.0f;
    int untilStep = 0;
};

} // namespace sonora::dsp
