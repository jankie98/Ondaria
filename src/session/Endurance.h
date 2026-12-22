/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "Diagnostics.h"

/** Prova di durata: il progetto suona per un tempo dato e alla fine si sa se l'audio si
    e' mai interrotto. L'obiettivo di Ondaria e' un'ora a 48 kHz e 128 campioni.
*/
namespace sonora::endurance
{
    namespace te = tracktion;

    inline constexpr double targetRate = 48000.0;
    inline constexpr int targetBuffer = 128;
    inline constexpr double targetSeconds = 3600.0;

    /** Conta i campioni che la scheda chiede davvero. Se il driver si blocca senza segnalare
        niente, il conto resta indietro rispetto all'orologio. */
    class SampleClock final : public juce::AudioIODeviceCallback
    {
    public:
        explicit SampleClock (juce::AudioDeviceManager& m) : manager (m)     { manager.addAudioCallback (this); }
        ~SampleClock() override                                             { manager.removeAudioCallback (this); }

        juce::int64 getSamples() const              { return samples.load (std::memory_order_relaxed); }

        void audioDeviceIOCallbackWithContext (const float* const*, int, float* const* outputs, int numOutputs,
                                               int numSamples, const juce::AudioIODeviceCallbackContext&) override;
        void audioDeviceAboutToStart (juce::AudioIODevice*) override        {}
        void audioDeviceStopped() override                                  {}

    private:
        juce::AudioDeviceManager& manager;
        std::atomic<juce::int64> samples { 0 };
    };

    /** Memoria occupata da questo processo, in byte (0 se non si sa). I plugin isolati sono a parte. */
    juce::int64 getMemoryInUse();

    /** Lo stato in un istante. */
    struct Sample
    {
        double seconds = 0.0;               ///< orologio che non torna mai indietro
        diagnostics::Reading reading;
        std::array<int, 4> interruptions {};///< dal monitor: XRUN, blocchi lenti, plugin isolati, uscita silenziata
        juce::int64 samplesPlayed = 0;
        juce::int64 memory = 0;
        bool playing = false;
    };

    enum class Outcome
    {
        running,
        passed,             ///< tutto il tempo senza interruzioni
        interruptions,      ///< arrivata in fondo, ma l'audio si e' interrotto
        stopped,            ///< fermata prima della fine
        deviceStopped,
        deviceChanged       ///< buffer, frequenza o scheda diversi da quelli iniziali
    };

    class Test
    {
    public:
        Test (juce::String projectName, double secondsToRun, const Sample& start, juce::Time startTime);

        /** Da chiamare spesso. Dopo la fine non cambia piu' niente. */
        void update (const Sample&);

        Outcome getOutcome() const                  { return outcome; }
        bool isRunning() const                      { return outcome == Outcome::running; }
        double getElapsed() const                   { return last.seconds - first.seconds; }
        double getDuration() const                  { return duration; }
        int getInterruptions() const;

        /** Superata, e proprio con le condizioni dell'obiettivo (un'ora, 48 kHz, 128 campioni o meno). */
        bool reachesTarget() const;

        /** L'esito in una frase. */
        juce::String getVerdict() const;
        juce::String createReport() const;

    private:
        /** Secondi di audio che mancano rispetto all'orologio. */
        double getMissingAudio() const;

        juce::String project;
        double duration;
        Sample first, last;
        juce::Time startedAt;
        Outcome outcome = Outcome::running;
        double cpuSum = 0.0, peakCpu = 0.0, longestGap = 0.0;
        juce::int64 settledMemory = 0, peakMemory = 0;
        int updates = 0;
    };

    /** 3725 -> "1:02:05", 65 -> "1:05". */
    juce::String formatDuration (double seconds);
}
