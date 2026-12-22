/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "PitchTracker.h"

#include <algorithm>
#include <cmath>

namespace sonora::dsp
{

namespace
{
    constexpr double pi = 3.14159265358979323846;
    constexpr double targetRate = 12000.0, lowestFrequency = 27.0, highestFrequency = 1400.0;
    constexpr float quietest = 0.0006f;     // circa -64 dB efficaci
    constexpr float minimumClarity = 0.8f;
}

Note Note::fromFrequency (double hz, double referenceA)
{
    const double semitones = 69.0 + 12.0 * std::log2 (hz / referenceA);
    Note n;
    n.midi = (int) std::lround (semitones);
    n.cents = (float) ((semitones - n.midi) * 100.0);
    return n;
}

void PitchTracker::Biquad::setLowPass (double sampleRate, double frequency, double q)
{
    const double w = 2.0 * pi * frequency / sampleRate, alpha = std::sin (w) / (2.0 * q), c = std::cos (w), a0 = 1.0 + alpha;
    b0 = b2 = (float) ((1.0 - c) / 2.0 / a0);
    b1 = (float) ((1.0 - c) / a0);
    a1 = (float) (-2.0 * c / a0);
    a2 = (float) ((1.0 - alpha) / a0);
    z1 = z2 = 0.0f;
}

void PitchTracker::prepare (double sampleRate)
{
    decimation = std::max (1, (int) std::lround (sampleRate / targetRate));
    phase = 0;
    rate = sampleRate / decimation;

    // Butterworth del quarto ordine: toglie le armoniche alte prima di scartare campioni
    filters[0].setLowPass (sampleRate, 2000.0, 0.5412);
    filters[1].setLowPass (sampleRate, 2000.0, 1.3066);

    for (auto& s : ring)
        s.store (0.0f, std::memory_order_relaxed);
}

void PitchTracker::push (const float* left, const float* right, int numSamples)
{
    auto position = written.load (std::memory_order_relaxed);

    for (int i = 0; i < numSamples; ++i)
    {
        const float x = right != nullptr ? 0.5f * (left[i] + right[i]) : left[i];
        // La costante minuscola evita i numeri denormali nel silenzio
        const float y = filters[1].process (filters[0].process (x + 1.0e-15f));

        if (++phase >= decimation)
        {
            phase = 0;
            ring[position++ % ringSize].store (std::isfinite (y) ? y : 0.0f, std::memory_order_relaxed);
        }
    }

    written.store (position, std::memory_order_release);
}

std::optional<PitchTracker::Result> PitchTracker::analyse()
{
    const auto end = written.load (std::memory_order_acquire);
    double mean = 0.0;

    for (uint32_t i = 0; i < windowSize; ++i)
        mean += window[i] = ring[(end - windowSize + i) % ringSize].load (std::memory_order_relaxed);

    mean /= windowSize;
    double energy = 0.0;

    for (auto& s : window)
    {
        s -= (float) mean;
        energy += (double) s * s;
    }

    if (std::sqrt (energy / windowSize) < quietest)
        return {};

    const double sampleRate = rate;
    const int maxLag = std::min (windowSize / 2, (int) std::ceil (sampleRate / lowestFrequency));
    const int length = windowSize - maxLag;

    // Autocorrelazione normalizzata: vale 1 dove il segnale si ripete identico
    double head = 0.0;

    for (int i = 0; i < length; ++i)
        head += (double) window[(size_t) i] * window[(size_t) i];

    double tail = head;

    for (int lag = 0; lag <= maxLag; ++lag)
    {
        float sum = 0.0f;

        for (int i = 0; i < length; ++i)
            sum += window[(size_t) i] * window[(size_t) (i + lag)];

        correlation[(size_t) lag] = (float) (2.0 * sum / std::max (1.0e-12, head + tail));

        const double leaving = window[(size_t) lag], entering = window[(size_t) std::min (windowSize - 1, length + lag)];
        tail += entering * entering - leaving * leaving;
    }

    auto isPeak = [&] (int lag)
    {
        return lag > 0 && lag < maxLag && correlation[(size_t) lag] >= correlation[(size_t) lag - 1]
                && correlation[(size_t) lag] > correlation[(size_t) lag + 1];
    };

    // Il punto piu' alto tra i campioni, con una parabola
    auto refine = [&] (int lag)
    {
        const double a = correlation[(size_t) lag - 1], b = correlation[(size_t) lag], c = correlation[(size_t) lag + 1];
        const double curvature = a - 2.0 * b + c;
        return lag + (std::abs (curvature) > 1.0e-12 ? 0.5 * (a - c) / curvature : 0.0);
    };

    int start = 1;

    while (start < maxLag && correlation[(size_t) start] > 0.0f)
        ++start;

    start = std::max (start, (int) (sampleRate / highestFrequency));
    float highest = 0.0f;

    for (int lag = start; lag < maxLag; ++lag)
        if (isPeak (lag))
            highest = std::max (highest, correlation[(size_t) lag]);

    if (highest < minimumClarity)
        return {};

    // Il primo picco quasi alto come il massimo: i successivi sono i multipli del periodo
    int first = 0;

    for (int lag = start; lag < maxLag && first == 0; ++lag)
        if (isPeak (lag) && correlation[(size_t) lag] >= 0.92f * highest)
            first = lag;

    if (first == 0)
        return {};

    double period = refine (first);

    // Sulle note acute un periodo sono pochi campioni: misurarne molti insieme divide l'errore
    for (int multiple = 2; period * multiple < maxLag - 2; ++multiple)
    {
        const int guess = (int) std::lround (period * multiple);
        int found = 0;

        for (int lag = guess - 1; lag <= guess + 1 && found == 0; ++lag)
            if (isPeak (lag))
                found = lag;

        if (found == 0 || correlation[(size_t) found] < 0.9f * correlation[(size_t) first])
            break;

        period = refine (found) / multiple;
    }

    return Result { sampleRate / period, correlation[(size_t) first] };
}

} // namespace sonora::dsp
