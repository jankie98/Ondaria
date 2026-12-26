/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <cmath>
#include <cstddef>
#include <numbers>
#include <vector>

namespace sonora::dsp
{

/** Quanto suona forte un pezzo di audio, in LUFS (ITU-R BS.1770: filtro K, blocchi da 400 ms,
    soglie a -70 LUFS e a -10 LU). Fuori dal thread audio: tiene da parte i blocchi. */
class Loudness
{
public:
    static constexpr double silence = -70.0;

    explicit Loudness (double sampleRate)
        : step (static_cast<std::size_t> (sampleRate * 0.1))
    {
        for (auto& c : channels)
        {
            c.shelf = shelf (sampleRate);
            c.highPass = highPass (sampleRate);
        }
    }

    void process (const float* left, const float* right, std::size_t num)
    {
        for (std::size_t i = 0; i < num; ++i)
        {
            const double l = channels[0].process (left[i]), r = channels[1].process (right[i]);
            sum += l * l + r * r;

            if (++count == step)
            {
                steps.push_back (sum / static_cast<double> (step));
                sum = 0.0;
                count = 0;
            }
        }
    }

    /** silence se non c'e' niente da misurare. */
    double getLufs() const
    {
        std::vector<double> blocks;

        // Blocchi da 400 ms che si coprono per tre quarti; un pezzo piu' corto e' un blocco solo
        for (std::size_t i = 0; i + 4 <= steps.size(); ++i)
            blocks.push_back ((steps[i] + steps[i + 1] + steps[i + 2] + steps[i + 3]) / 4.0);

        if (blocks.empty())
        {
            double total = sum;

            for (auto s : steps)
                total += s * static_cast<double> (step);

            if (const auto n = steps.size() * step + count; n > 0)
                blocks.push_back (total / static_cast<double> (n));
        }

        const double all = averageAbove (blocks, silence);
        return all <= silence ? silence : averageAbove (blocks, all - 10.0);
    }

private:
    struct Biquad
    {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0, z1 = 0.0, z2 = 0.0;

        double process (double x)
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };

    struct Channel
    {
        Biquad shelf, highPass;
        double process (double x)       { return highPass.process (shelf.process (x)); }
    };

    // I due filtri della norma, ricalcolati per ogni frequenza di campionamento
    static Biquad shelf (double rate)
    {
        const double k = std::tan (std::numbers::pi * 1681.974450955533 / rate), q = 0.7071752369554196;
        const double vh = std::pow (10.0, 3.999843853973347 / 20.0), vb = std::pow (vh, 0.4996667741545416), a0 = 1.0 + k / q + k * k;
        return { (vh + vb * k / q + k * k) / a0, 2.0 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0 };
    }

    static Biquad highPass (double rate)
    {
        const double k = std::tan (std::numbers::pi * 38.13547087602444 / rate), q = 0.5003270373238773, a0 = 1.0 + k / q + k * k;
        return { 1.0, -2.0, 1.0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0 };
    }

    static double averageAbove (const std::vector<double>& blocks, double threshold)
    {
        double total = 0.0;
        int n = 0;

        for (auto b : blocks)
            if (toLufs (b) > threshold)
            {
                total += b;
                ++n;
            }

        return n > 0 ? toLufs (total / n) : silence;
    }

    static double toLufs (double power)     { return power > 0.0 ? -0.691 + 10.0 * std::log10 (power) : silence; }

    Channel channels[2];
    std::size_t step, count = 0;
    double sum = 0.0;
    std::vector<double> steps;
};

} // namespace sonora::dsp
