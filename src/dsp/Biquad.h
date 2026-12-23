/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <cmath>
#include <complex>

namespace sonora::dsp
{

/** Filtro del secondo ordine per un canale (formule di R. Bristow-Johnson).

    Lavora in double: a 192 kHz un filtro da 80 Hz in float perde precisione. Cambiare i
    coefficienti non tocca lo stato, quindi una manopola si muove mentre suona.
*/
class Biquad
{
public:
    void reset()                    { z1 = z2 = 0.0; }

    float process (float in)
    {
        const double x = in, y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return (float) y;
    }

    void lowPass (double rate, double hz, double q)
    {
        const auto w = angle (rate, hz, q);
        const double k = (1.0 - w.cos) / 2.0;
        set (k, 2.0 * k, k, 1.0 + w.alpha, -2.0 * w.cos, 1.0 - w.alpha);
    }

    void highPass (double rate, double hz, double q)
    {
        const auto w = angle (rate, hz, q);
        const double k = (1.0 + w.cos) / 2.0;
        set (k, -2.0 * k, k, 1.0 + w.alpha, -2.0 * w.cos, 1.0 - w.alpha);
    }

    void peak (double rate, double hz, double q, double db)
    {
        const auto w = angle (rate, hz, q);
        const double a = std::pow (10.0, db / 40.0);
        set (1.0 + w.alpha * a, -2.0 * w.cos, 1.0 - w.alpha * a,
             1.0 + w.alpha / a, -2.0 * w.cos, 1.0 - w.alpha / a);
    }

    void lowShelf (double rate, double hz, double db)       { shelf (rate, hz, db, 1.0); }
    void highShelf (double rate, double hz, double db)      { shelf (rate, hz, db, -1.0); }

    /** Quanto amplifica una frequenza, per disegnarne la curva. */
    double magnitude (double rate, double hz) const
    {
        const auto z = std::polar (1.0, -2.0 * pi * hz / rate);
        return std::abs ((b0 + b1 * z + b2 * z * z) / (1.0 + a1 * z + a2 * z * z));
    }

private:
    static constexpr double pi = 3.14159265358979323846;

    struct Angle { double cos, alpha; };

    static Angle angle (double rate, double hz, double q)
    {
        const double w = 2.0 * pi * std::fmin (hz, rate * 0.49) / rate;
        return { std::cos (w), std::sin (w) / (2.0 * q) };
    }

    /** direction: 1 per i bassi, -1 per gli alti (stessa formula, segno del coseno girato). */
    void shelf (double rate, double hz, double db, double direction)
    {
        const auto w = angle (rate, hz, 0.70710678);
        const double a = std::pow (10.0, db / 40.0), c = w.cos * direction, r = 2.0 * std::sqrt (a) * w.alpha;
        set (a * ((a + 1.0) - (a - 1.0) * c + r),
             direction * 2.0 * a * ((a - 1.0) - (a + 1.0) * c),
             a * ((a + 1.0) - (a - 1.0) * c - r),
             (a + 1.0) + (a - 1.0) * c + r,
             direction * -2.0 * ((a - 1.0) + (a + 1.0) * c),
             (a + 1.0) + (a - 1.0) * c - r);
    }

    void set (double nb0, double nb1, double nb2, double a0, double na1, double na2)
    {
        b0 = nb0 / a0;
        b1 = nb1 / a0;
        b2 = nb2 / a0;
        a1 = na1 / a0;
        a2 = na2 / a0;
    }

    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0, z1 = 0.0, z2 = 0.0;
};

} // namespace sonora::dsp
