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

/** Curva di una valvola o di una coppia di diodi: dritta al centro, morbida ai bordi, mai
    oltre 1. Approssima tanh, e arriva a 1 con pendenza zero. */
inline float softClip (float x)
{
    x = std::clamp (x, -3.0f, 3.0f);
    return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
}

/** Come softClip ma spostata: le due meta' dell'onda si schiacciano in modo diverso, e
    nascono anche le armoniche pari. Lascia un po' di continua, da togliere dopo. */
inline float asymmetricClip (float x, float bias)
{
    return softClip (x + bias) - softClip (bias);
}

inline float toGain (float db)      { return std::pow (10.0f, db / 20.0f); }

/** Porta un valore verso la destinazione, un passo ogni gruppo di campioni.
    Torna vero finche' si muove. */
inline bool approach (float& value, float target, float amount)
{
    if (std::abs (target - value) < 1.0e-3f)
    {
        const bool moved = value < target || value > target;
        value = target;
        return moved;
    }

    value += (target - value) * amount;
    return true;
}

} // namespace sonora::dsp
