/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

namespace sonora
{

/** Il tempo battuto a mano: media degli ultimi colpi. Dopo due secondi di pausa si ricomincia. */
class TapTempo
{
public:
    /** Un colpo all'istante dato, in secondi. Dal terzo colpo in poi restituisce i BPM: con
        due soli un clic doppio per sbaglio cambierebbe il tempo del brano. */
    std::optional<double> tap (double now)
    {
        if (! times.empty() && (now - times.back() > pause || now <= times.back()))
            times.clear();

        times.push_back (now);

        if (times.size() > maxTaps)
            times.erase (times.begin());

        if (times.size() < 3)
            return {};

        const double bpm = 60.0 * (double) (times.size() - 1) / (times.back() - times.front());

        // La mano non e' piu' precisa di cosi'
        return std::clamp (std::round (bpm), 20.0, 999.0);
    }

    int getNumTaps() const      { return (int) times.size(); }

private:
    static constexpr double pause = 2.0;
    static constexpr size_t maxTaps = 8;
    std::vector<double> times;
};

} // namespace sonora
