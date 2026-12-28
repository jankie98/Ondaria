/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

/** Salute dell'audio: scheda, latenza, carico e interruzioni (XRUN), con l'ora.

    Le interruzioni hanno tre origini, contate a parte perche' si curano in modo diverso:
    - il driver ha segnalato un XRUN (JACK e ALSA): anche altri programmi o il sistema;
    - un blocco e' stato elaborato in piu' tempo di quanto dura: il progetto pesa
      troppo per quel buffer, o il sistema non da' la precedenza all'audio;
    - un plugin isolato non ha consegnato in tempo: al suo posto c'e' stato silenzio.
*/
namespace sonora::diagnostics
{
    namespace te = tracktion;

    /** Una lettura dei contatori del motore (che possono ripartire da zero). */
    struct Reading
    {
        bool running = false;
        bool unplugged = false;                     ///< aperta, ma staccata da ogni canale: la scheda e' sparita
        juce::String driver, device;
        double sampleRate = 0.0;
        int bufferSize = 0;
        int openedBufferSize = 0;                   ///< quello per cui il motore e' preparato
        int inputLatency = 0, outputLatency = 0;    ///< campioni, come li dichiara la scheda
        int driverXruns = -1;                       ///< -1: il driver non li conta
        int slowBlocks = 0;
        int lateIsolated = 0, isolatedPlugins = 0;
        double cpu = 0.0;                           ///< 0..1

        bool sameDevice (const Reading&) const;
        double latencyMs (int samples) const        { return sampleRate > 0.0 ? 1000.0 * samples / sampleRate : 0.0; }

        /** Stima del ritardo tra suonare e sentirsi. Il driver spesso non conta tutto (PipeWire via
            JACK dichiara anche zero): sotto un minimo di blocchi non si va. */
        double roundTripMs() const                  { return roundTripMs (driver, bufferSize, sampleRate, inputLatency + outputLatency); }
        static double roundTripMs (const juce::String& driver, int bufferSize, double sampleRate, int declared = 0);
    };

    Reading read (te::DeviceManager&, te::Edit*);

    /** Il sistema lascia usare la priorita' in tempo reale (su Linux: RLIMIT_RTPRIO). */
    bool isRealtimeAllowed();

    enum class Kind { driverXrun, slowBlock, lateIsolated, overload, deviceChanged, deviceStopped };

    struct Event
    {
        Kind kind;
        juce::Time first, last;
        int count = 1;
        juce::String detail;
    };

    juce::String describe (const Event&);

    /** Confronta le letture e tiene totali e ultimi eventi. Solo thread dei messaggi.
        Nei primi secondi dopo l'apertura della scheda non conta: avviare l'audio fa saltare
        qualche blocco da solo, e non dice niente su come si suona. */
    class Monitor
    {
    public:
        void update (const Reading&, juce::Time now);
        void reset();

        const Reading& getReading() const           { return current; }
        const std::vector<Event>& getEvents() const { return events; }      ///< dal piu' vecchio
        int getTotal (Kind) const;
        int getTotalInterruptions() const;
        double getPeakCpu() const                   { return peakCpu; }

        /** C'e' stata un'interruzione negli ultimi secondi. */
        bool hadRecentInterruption (juce::Time now, double seconds = 10.0) const;

        /** Il blocco da provare se l'audio salta piu' volte in due minuti, 0 se va bene cosi'. */
        int getSuggestedBuffer (juce::Time now) const;

        /** Tutto in testo, da copiare in una segnalazione. */
        juce::String createReport (juce::Time now) const;

    private:
        void add (Kind, int count, juce::Time, const juce::String& detail = {});

        Reading current;
        bool hasReading = false;
        std::vector<Event> events;
        std::array<int, 6> totals {};
        double peakCpu = 0.0;
        juce::Time since { juce::Time::getCurrentTime() }, lastInterruption, openedAt;
    };

    /** Riapre la scheda audio com'era. Se le impostazioni non si aprono JUCE le dimentica,
        quindi le ultime che hanno funzionato si tengono qui: si puo' riprovare. */
    class DeviceRestarter
    {
    public:
        /** Da chiamare mentre la scheda gira. */
        void remember (te::DeviceManager&);

        /** Il driver ha cambiato buffer da solo (JACK e PipeWire lo fanno). Il motore suona
            lo stesso, ma calcola le latenze sul buffer vecchio: la scheda va riaperta.
            Riaprirla ferma il trasporto, quindi mentre si suona (busy) si aspetta. */
        bool shouldRestart (const Reading&, bool busy);

        /** Vuoto se e' andata bene, altrimenti il motivo. */
        juce::String restart (te::DeviceManager&);

    private:
        juce::String type;
        juce::AudioDeviceManager::AudioDeviceSetup setup;
        int triedBufferSize = 0;
    };
}
