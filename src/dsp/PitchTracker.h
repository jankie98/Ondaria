/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <optional>

namespace sonora::dsp
{

/** Nota piu' vicina a una frequenza. */
struct Note
{
    int midi = 69;         ///< 69 = La sopra il Do centrale
    float cents = 0.0f;    ///< da -50 a +50: negativo = calante

    static Note fromFrequency (double hz, double referenceA = 440.0);
};

/** Riconosce l'altezza di una nota singola (metodo McLeod: autocorrelazione normalizzata).

    Il thread audio chiama push, che filtra, riduce la frequenza di campionamento e scrive
    in un anello senza lock. Il calcolo lo fa analyse, su un altro thread (uno solo).
    Va bene per una corda alla volta, da circa 30 Hz a 1300 Hz: gli accordi non li riconosce,
    e nelle ultime note acute puo' sbagliare ottava se le armoniche coprono la fondamentale.
*/
class PitchTracker
{
public:
    /** Da chiamare con l'audio fermo. */
    void prepare (double sampleRate);

    /** Thread audio. right puo' essere nullptr. */
    void push (const float* left, const float* right, int numSamples);

    struct Result
    {
        double frequency = 0.0;
        float clarity = 0.0f;    ///< 0..1: quanto il suono e' periodico
    };

    /** Vuoto se il segnale e' troppo debole o non ha un'altezza chiara. */
    std::optional<Result> analyse();

    /** Cresce mentre arriva audio: se resta fermo, il motore non sta elaborando. */
    uint32_t getPosition() const    { return written.load (std::memory_order_acquire); }

private:
    static constexpr uint32_t ringSize = 4096;
    static constexpr int windowSize = 1600;      // circa 130 ms

    struct Biquad
    {
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

        void setLowPass (double sampleRate, double frequency, double q);

        float process (float x)
        {
            const float y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };

    std::array<Biquad, 2> filters;
    int decimation = 1, phase = 0;
    std::atomic<double> rate { 11025.0 };
    std::array<std::atomic<float>, ringSize> ring {};
    std::atomic<uint32_t> written { 0 };

    std::array<float, windowSize> window {};
    std::array<float, windowSize> correlation {};
};

} // namespace sonora::dsp
