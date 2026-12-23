/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "Biquad.h"
#include "Saturation.h"

#include <algorithm>
#include <array>
#include <vector>

namespace sonora::dsp
{

/** Casse per chitarra calcolate dal codice: risposta all'impulso di una catena di filtri,
    disegnata sull'andamento tipico di quel tipo di cassa.

    Non sono misure di casse vere e non copiano un modello: servono per avere un suono
    completo senza cercare file. Per una cassa precisa si importa la sua IR.
*/
struct CabinetModel
{
    enum class Type { open1x12, open2x12, closed4x12, bass1x15 };

    /** La risposta all'impulso, gia' portata a volume uno (vedi normalise). */
    static std::vector<float> make (Type type, double sampleRate)
    {
        struct Shape
        {
            double lowHz, lowQ, resonanceHz, resonanceDb, bodyHz, bodyDb, scoopHz, scoopDb;
            double edgeHz, edgeQ, edgeDb, highHz, notchHz, notchDb;
            double reflectionMs, reflection;    ///< il retro aperto o il secondo cono, che arriva dopo
        };

        static constexpr Shape shapes[] = {
            { 85.0, 0.8, 110.0, 3.0, 240.0, 1.5, 600.0, -2.5, 2700.0, 1.2, 6.0, 5000.0, 6300.0, -9.0, 1.10, -0.18 },
            { 75.0, 0.8, 100.0, 3.5, 220.0, 2.0, 520.0, -3.0, 3000.0, 1.0, 6.5, 5300.0, 6800.0, -8.0, 0.62, -0.22 },
            { 70.0, 1.0,  95.0, 5.5, 180.0, 2.0, 430.0, -3.5, 2500.0, 1.1, 6.0, 4500.0, 5600.0, -10.0, 0.38, 0.20 },
            { 40.0, 0.9,  60.0, 4.0, 130.0, 2.5, 450.0, -3.0, 1900.0, 0.9, 3.0, 3400.0, 4600.0, -8.0, 0.90, 0.12 },
        };

        const auto& s = shapes[(size_t) type];
        Biquad f[9];
        f[0].highPass (sampleRate, s.lowHz, s.lowQ);
        f[1].peak (sampleRate, s.resonanceHz, 1.6, s.resonanceDb);
        f[2].peak (sampleRate, s.bodyHz, 0.8, s.bodyDb);
        f[3].peak (sampleRate, s.scoopHz, 0.8, s.scoopDb);
        f[4].peak (sampleRate, s.edgeHz, s.edgeQ, s.edgeDb);
        f[5].lowPass (sampleRate, s.highHz, 0.54);      // insieme al prossimo: quarto ordine
        f[6].lowPass (sampleRate, s.highHz, 1.31);
        f[7].peak (sampleRate, s.notchHz, 3.0, s.notchDb);
        f[8].highPass (sampleRate, s.lowHz * 0.6, 0.707);

        std::vector<float> ir ((size_t) (sampleRate * 0.08));
        const auto reflection = (size_t) (sampleRate * s.reflectionMs / 1000.0);

        for (size_t i = 0; i < ir.size(); ++i)
        {
            float x = i == 0 ? 1.0f : 0.0f;

            if (i == reflection)
                x += (float) s.reflection;

            for (auto& filter : f)
                x = filter.process (x);

            // Le code spariscono dolcemente nell'ultimo quarto
            const auto left = (float) (ir.size() - i) / ((float) ir.size() * 0.25f);
            ir[i] = x * std::min (1.0f, left);
        }

        normalise (ir, nullptr, sampleRate);
        return ir;
    }

    /** Volume uno nella zona dove suona una chitarra (media tra 100 Hz e 4 kHz), cosi'
        cambiando cassa o importando un file non si salta di livello. */
    static void normalise (std::vector<float>& left, std::vector<float>* right, double sampleRate)
    {
        double energy = 0.0;
        int count = 0;

        for (auto ir : { &left, right })
            if (ir != nullptr)
                for (double hz = 100.0; hz < 4000.0; hz *= 1.122)
                {
                    const double m = magnitude (*ir, sampleRate, hz);
                    energy += m * m;
                    ++count;
                }

        const double level = std::sqrt (energy / std::max (1, count));

        if (level < 1.0e-9)
            return;

        for (auto ir : { &left, right })
            if (ir != nullptr)
                for (auto& v : *ir)
                    v = (float) (v / level);
    }

    /** Quanto amplifica una frequenza una risposta all'impulso. */
    static double magnitude (const std::vector<float>& ir, double sampleRate, double hz)
    {
        const auto turn = std::polar (1.0, -2.0 * 3.14159265358979323846 * hz / sampleRate);
        std::complex<double> phase (1.0, 0.0), sum;

        for (float v : ir)
        {
            sum += phase * (double) v;
            phase *= turn;
        }

        return std::abs (sum);
    }
};

//==============================================================================
/** Il microfono davanti al cono e i tagli dopo la cassa. */
class CabinetTone
{
public:
    struct Settings
    {
        float mic = 3.0f;               ///< 0 al centro del cono (brillante), 10 sul bordo (scuro)
        float lowCutHz = 60.0f, highCutHz = 9000.0f, levelDb = 0.0f;
    };

    void prepare (double newSampleRate)
    {
        sampleRate = newSampleRate;
        smoothing = 1.0f - std::exp (-(float) step / (float) (sampleRate * 0.01));
        now = target;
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

            left[i] = tick (channels[0], left[i]);

            if (right != nullptr)
                right[i] = tick (channels[1], right[i]);
        }
    }

    /** Quanto amplifica una frequenza, per disegnarne la curva. */
    static double magnitude (const Settings& s, double hz)
    {
        constexpr double rate = 192000.0;
        Channel c;
        setUp (c, s, rate);
        double gain = toGain (s.levelDb);

        for (auto& f : c)
            gain *= f.magnitude (rate, hz);

        return gain;
    }

private:
    static constexpr int step = 32;
    using Channel = std::array<Biquad, 3>;

    static void setUp (Channel& c, const Settings& s, double rate)
    {
        c[0].highShelf (rate, 2400.0, 3.0 - s.mic);
        c[1].highPass (rate, s.lowCutHz, 0.707);
        c[2].lowPass (rate, s.highCutHz, 0.707);
    }

    float tick (Channel& c, float x) const
    {
        for (auto& f : c)
            x = f.process (x);

        return x * level;
    }

    void move()
    {
        bool moved = false;

        for (auto p : { &Settings::mic, &Settings::lowCutHz, &Settings::highCutHz, &Settings::levelDb })
            moved = approach (now.*p, target.*p, smoothing) || moved;

        if (moved)
            update();
    }

    void update()
    {
        level = toGain (now.levelDb);

        for (auto& c : channels)
            setUp (c, now, sampleRate);
    }

    Settings now, target;
    std::array<Channel, 2> channels;
    double sampleRate = 44100.0;
    float smoothing = 1.0f, level = 1.0f;
    int untilStep = 0;
};

} // namespace sonora::dsp
