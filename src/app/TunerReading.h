/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "devices/GuitarDevices.h"

namespace sonora
{

/** Il motore sta elaborando questo device? Vero finche' il contatore si muove. */
class Activity
{
public:
    bool update (juce::uint32 count)
    {
        const auto now = juce::Time::getMillisecondCounter();

        if (count != last)
        {
            last = count;
            lastChange = now;
            seen = true;
        }

        return seen && now - lastChange < 400;
    }

private:
    juce::uint32 last = 0, lastChange = 0;
    bool seen = false;
};

/** La nota da mostrare per un accordatore: aspetta che una nota si ripeta, ammorbidisce i
    cent e tiene la nota leggibile un attimo dopo che la corda si e' spenta. */
class TunerReading
{
public:
    std::optional<dsp::Note> note;
    double frequency = 0.0;
    bool faded = false;         ///< la corda non suona piu'
    bool running = false;       ///< all'accordatore arriva l'audio

    /** Analizza quello che e' arrivato; vero se c'e' qualcosa di nuovo da disegnare.
        Bastano una quindicina di chiamate al secondo. */
    bool update (devices::TunerDevice& device)
    {
        const auto now = juce::Time::getMillisecondCounter();
        const bool wasRunning = std::exchange (running, activity.update (device.getBlockCount()));
        bool changed = running != wasRunning;

        if (auto r = running ? device.tracker.analyse() : std::nullopt)
        {
            const auto n = dsp::Note::fromFrequency (r->frequency, device.getReference());

            // Una nota nuova deve ripetersi prima di comparire: cosi' il plettro non fa sfarfallare
            if (n.midi != candidate)
            {
                candidate = n.midi;
                repeats = 0;
            }
            else
            {
                ++repeats;
            }

            if (note && note->midi == n.midi)
            {
                note->cents += 0.35f * (n.cents - note->cents);
                frequency += 0.35 * (r->frequency - frequency);
            }
            else if (repeats >= 1)
            {
                note = n;
                frequency = r->frequency;
            }

            lastHeard = now;
            faded = false;
            return true;
        }

        if (note && now - lastHeard > 2500)
        {
            note.reset();
            changed = true;
        }
        else if (note && ! faded && now - lastHeard > 300)
        {
            faded = true;
            changed = true;
        }

        return changed;
    }

    static juce::String nameOf (const dsp::Note& n)
    {
        static const char* const names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        return names[((n.midi % 12) + 12) % 12];
    }

    static int octaveOf (const dsp::Note& n)        { return n.midi / 12 - 1; }

private:
    Activity activity;
    int candidate = -1, repeats = 0;
    juce::uint32 lastHeard = 0;
};

} // namespace sonora
