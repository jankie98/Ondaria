/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "Endurance.h"

#if JUCE_WINDOWS
 #define WIN32_LEAN_AND_MEAN 1
 #define NOMINMAX 1
 #include <windows.h>
 #include <psapi.h>
#elif JUCE_LINUX
 #include <unistd.h>
#endif

namespace sonora::endurance
{

namespace
{
    constexpr double settlingSeconds = 60.0;    // la memoria si confronta da qui: all'inizio cresce per forza

    juce::String utf8 (const char* text)        { return juce::String::fromUTF8 (text); }
    juce::String megabytes (juce::int64 b)      { return juce::String (juce::roundToInt ((double) b / (1024.0 * 1024.0))) + " MB"; }
    juce::String percent (double v)             { return juce::String (juce::roundToInt (v * 100.0)) + "%"; }
}

void SampleClock::audioDeviceIOCallbackWithContext (const float* const*, int, float* const* outputs, int numOutputs,
                                                    int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    // JUCE somma le uscite di tutti: questa e' silenzio
    for (int ch = 0; ch < numOutputs; ++ch)
        if (outputs[ch] != nullptr)
            juce::FloatVectorOperations::clear (outputs[ch], numSamples);

    samples.fetch_add (numSamples, std::memory_order_relaxed);
}

juce::int64 getMemoryInUse()
{
   #if JUCE_WINDOWS
    PROCESS_MEMORY_COUNTERS counters {};
    return K32GetProcessMemoryInfo (GetCurrentProcess(), &counters, sizeof (counters)) ? (juce::int64) counters.WorkingSetSize : 0;
   #elif JUCE_LINUX
    // Il secondo numero sono le pagine residenti
    const auto fields = juce::StringArray::fromTokens (juce::File ("/proc/self/statm").loadFileAsString(), false);
    return fields[1].getLargeIntValue() * (juce::int64) sysconf (_SC_PAGESIZE);
   #else
    return 0;
   #endif
}

juce::String formatDuration (double seconds)
{
    const auto total = (int) seconds;
    const int h = total / 3600, m = (total / 60) % 60, s = total % 60;
    const auto two = [] (int n) { return juce::String (n).paddedLeft ('0', 2); };
    return h > 0 ? juce::String (h) + ":" + two (m) + ":" + two (s) : juce::String (m) + ":" + two (s);
}

//==============================================================================
Test::Test (juce::String projectName, double secondsToRun, const Sample& start, juce::Time startTime)
    : project (std::move (projectName)), duration (secondsToRun), first (start), last (start), startedAt (startTime)
{
    if (! start.reading.running)
        outcome = Outcome::deviceStopped;
}

void Test::update (const Sample& s)
{
    if (! isRunning())
        return;

    longestGap = juce::jmax (longestGap, s.seconds - last.seconds);
    last = s;
    ++updates;
    cpuSum += s.reading.cpu;
    peakCpu = juce::jmax (peakCpu, s.reading.cpu);
    peakMemory = juce::jmax (peakMemory, s.memory);

    if (settledMemory == 0 && getElapsed() >= settlingSeconds)
        settledMemory = s.memory;

    const auto& a = first.reading;
    const auto& b = s.reading;

    if (! b.running)
        outcome = Outcome::deviceStopped;
    else if (! b.sameDevice (a) || b.bufferSize != a.bufferSize || b.sampleRate != a.sampleRate)
        outcome = Outcome::deviceChanged;
    else if (getElapsed() >= duration)
        outcome = getInterruptions() == 0 && getMissingAudio() < 1.0 ? Outcome::passed : Outcome::interruptions;
    else if (! s.playing)
        outcome = Outcome::stopped;
}

int Test::getInterruptions() const
{
    int n = 0;

    for (size_t i = 0; i < first.interruptions.size(); ++i)
        n += last.interruptions[i] - first.interruptions[i];

    return n;
}

double Test::getMissingAudio() const
{
    if (first.reading.sampleRate <= 0.0)
        return 0.0;

    // Il quarzo della scheda e quello del computer non vanno mai proprio uguali: un per mille e' normale
    const double played = (double) (last.samplesPlayed - first.samplesPlayed) / first.reading.sampleRate;
    return juce::jmax (0.0, getElapsed() * 0.999 - played);
}

bool Test::reachesTarget() const
{
    return outcome == Outcome::passed && duration >= targetSeconds
            && first.reading.sampleRate == targetRate && first.reading.bufferSize <= targetBuffer;
}

juce::String Test::getVerdict() const
{
    const auto elapsed = formatDuration (getElapsed());

    switch (outcome)
    {
        case Outcome::running:          return "In corso: " + elapsed + " di " + formatDuration (duration);
        case Outcome::passed:           return "Superata: " + elapsed + " senza interruzioni";
        case Outcome::stopped:          return "Fermata dopo " + elapsed + " di " + formatDuration (duration) + ": non vale come prova";
        case Outcome::deviceStopped:    return "Non superata: la scheda audio si " + utf8 ("\xc3\xa8") + " fermata dopo " + elapsed;
        case Outcome::deviceChanged:    return "Non valida: scheda, frequenza o buffer sono cambiati dopo " + elapsed;
        case Outcome::interruptions:    break;
    }

    const int n = getInterruptions();

    if (n == 0)
        return "Non superata: mancano " + juce::String (getMissingAudio(), 1) + " secondi di audio";

    return "Non superata: " + juce::String (n) + (n == 1 ? " interruzione" : " interruzioni") + " in " + elapsed;
}

juce::String Test::createReport() const
{
    const auto& r = first.reading;
    auto grown = [this] (size_t i) { return juce::String (last.interruptions[i] - first.interruptions[i]); };

    juce::StringArray s;
    s.add ("Prova di durata: " + getVerdict());
    s.add ("Obiettivo (un'ora a 48000 Hz, " + juce::String (targetBuffer) + " campioni o meno): "
            + (reachesTarget() ? "raggiunto" : "non dimostrato da questa prova"));
    s.add ("Progetto: " + project);
    s.add ("Inizio: " + startedAt.formatted ("%d/%m/%Y %H:%M:%S"));
    s.add ("Scheda: " + r.driver + ", " + r.device + ", " + juce::String (juce::roundToInt (r.sampleRate)) + " Hz, "
            + juce::String (r.bufferSize) + " campioni");
    s.add ("XRUN del driver: " + (r.driverXruns < 0 ? juce::String ("non contati") : grown (0))
            + ", blocchi troppo lenti: " + grown (1) + ", ritardi dei plugin isolati: " + grown (2)
            + ", uscita silenziata: " + grown (3));

    if (getMissingAudio() >= 1.0)
        s.add ("Audio mancante rispetto all'orologio: " + juce::String (getMissingAudio(), 1) + " s");

    s.add ("CPU audio: media " + percent (updates > 0 ? cpuSum / updates : 0.0) + ", massimo " + percent (peakCpu));

    if (first.memory > 0)
        s.add ("Memoria: inizio " + megabytes (first.memory)
                + (settledMemory > 0 ? ", dopo un minuto " + megabytes (settledMemory) : juce::String())
                + ", fine " + megabytes (last.memory) + ", massimo " + megabytes (peakMemory));

    s.add ("Interfaccia: pausa " + utf8 ("pi\xc3\xb9") + " lunga tra due aggiornamenti "
            + juce::String (juce::roundToInt (longestGap * 1000.0)) + " ms (di solito 125)");
    return s.joinIntoString ("\n") + "\n";
}

} // namespace sonora::endurance
