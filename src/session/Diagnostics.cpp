/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "Diagnostics.h"

#include "host/SandboxedPlugin.h"

#if JUCE_LINUX
 #include <sys/resource.h>
#endif

namespace sonora::diagnostics
{

namespace
{
    constexpr size_t maxEvents = 100;
    constexpr double settlingSeconds = 2.0;
    constexpr double overloadLimit = 0.98;   // sopra, il motore azzera l'uscita (DeviceManager)

    juce::String utf8 (const char* text)     { return juce::String::fromUTF8 (text); }

    bool isInterruption (Kind k)
    {
        return k == Kind::driverXrun || k == Kind::slowBlock || k == Kind::lateIsolated || k == Kind::overload;
    }

    /** Quanto e' cresciuto un contatore. Se e' sceso, e' ripartito da zero. */
    int growth (int before, int now)
    {
        if (now < 0)
            return 0;

        return now >= before ? now - juce::jmax (0, before) : now;
    }

    juce::String settingsOf (const Reading& r)
    {
        return r.driver + ", " + r.device + ", " + juce::String (juce::roundToInt (r.sampleRate)) + " Hz, "
                + juce::String (r.bufferSize) + " campioni";
    }
}

bool Reading::sameDevice (const Reading& other) const
{
    return driver == other.driver && device == other.device;
}

Reading read (te::DeviceManager& dm, te::Edit* edit)
{
    Reading r;
    r.cpu = dm.getCpuUsage();

    if (auto* device = dm.deviceManager.getCurrentAudioDevice())
    {
        // Con JACK la scheda che sparisce lascia Ondaria aperta e senza collegamenti
        const bool playing = device->isOpen() && device->isPlaying();
        r.unplugged = playing && device->getActiveInputChannels().isZero() && device->getActiveOutputChannels().isZero();
        r.running = playing && ! r.unplugged;
        r.driver = device->getTypeName();
        r.device = device->getName();
        r.driverXruns = device->getXRunCount();
        r.slowBlocks = dm.deviceManager.getXRunCount() - juce::jmax (0, r.driverXruns);

        if (r.running)
        {
            r.sampleRate = device->getCurrentSampleRate();
            r.bufferSize = device->getCurrentBufferSizeSamples();
            r.openedBufferSize = dm.deviceManager.getAudioDeviceSetup().bufferSize;
            r.inputLatency = device->getInputLatencyInSamples();
            r.outputLatency = device->getOutputLatencyInSamples();
        }
    }

    if (edit != nullptr)
        for (auto plugin : te::getAllPlugins (*edit, false))
            if (auto external = dynamic_cast<te::ExternalPlugin*> (plugin))
                if (auto* instance = external->getAudioPluginInstance(); sandbox::isIsolated (instance))
                {
                    ++r.isolatedPlugins;
                    r.lateIsolated += sandbox::getLateBlocks (instance);
                }

    return r;
}

double Reading::roundTripMs (const juce::String& driver, int bufferSize, double sampleRate, int declared)
{
    if (sampleRate <= 0.0)
        return 0.0;

    // Con JACK su PipeWire e una scheda USB si sono misurati 13 ms a 128 campioni e 76 ms a 1024
    // (48 kHz): una parte cresce col blocco, l'altra e' fissa (USB e convertitori)
    const bool jack = driver == "JACK";
    const double blockMs = 1000.0 * bufferSize / sampleRate;
    return juce::jmax (1000.0 * declared / sampleRate, jack ? 3.36 * blockMs + 4.4 : 2.0 * blockMs);
}

bool isRealtimeAllowed()
{
   #if JUCE_LINUX
    rlimit limit {};
    return getrlimit (RLIMIT_RTPRIO, &limit) == 0 && (limit.rlim_cur == RLIM_INFINITY || limit.rlim_cur > 0);
   #else
    return true;
   #endif
}

juce::String describe (const Event& e)
{
    const auto n = juce::String (e.count);
    const bool one = e.count == 1;

    switch (e.kind)
    {
        case Kind::driverXrun:      return n + (one ? " interruzione segnalata" : " interruzioni segnalate") + " dal driver (XRUN)";
        case Kind::slowBlock:       return n + (one ? " blocco elaborato" : " blocchi elaborati") + " troppo tardi per questo buffer";
        case Kind::lateIsolated:    return n + (one ? " blocco" : " blocchi") + " in ritardo da un plugin isolato: silenzio al suo posto";
        case Kind::overload:        return "Carico oltre il limite: uscita silenziata per un momento";
        case Kind::deviceChanged:   return "Scheda audio: " + e.detail;
        case Kind::deviceStopped:   return utf8 ("La scheda audio si \xc3\xa8 fermata");
    }

    return {};
}

//==============================================================================
void Monitor::add (Kind kind, int count, juce::Time now, const juce::String& detail)
{
    totals[(size_t) kind] += count;

    if (isInterruption (kind))
        lastInterruption = now;

    // Le raffiche stanno in una riga sola, anche quando due cause si alternano
    if (isInterruption (kind))
        for (auto e = events.rbegin(); e != events.rend() && isInterruption (e->kind); ++e)
            if (e->kind == kind)
            {
                if ((now - e->last).inSeconds() >= 2.0)
                    break;

                e->count += count;
                e->last = now;
                return;
            }

    if (events.size() >= maxEvents)
        events.erase (events.begin());

    events.push_back ({ kind, now, now, count, detail });
}

void Monitor::update (const Reading& r, juce::Time now)
{
    const auto before = current;
    const bool first = ! hasReading;
    current = r;
    hasReading = true;

    if (r.running && (first || ! before.running || ! r.sameDevice (before)))
    {
        openedAt = now;
        add (Kind::deviceChanged, 1, now, settingsOf (r));
    }
    else if (! r.running)
    {
        if (! first && before.running)
            add (Kind::deviceStopped, 1, now);
    }
    else if (r.bufferSize != before.bufferSize || r.sampleRate != before.sampleRate)
    {
        openedAt = now;
        add (Kind::deviceChanged, 1, now, settingsOf (r));
    }

    peakCpu = juce::jmax (peakCpu, r.cpu);

    if ((now - openedAt).inSeconds() < settlingSeconds)
        return;

    const bool sameDevice = ! first && r.sameDevice (before);

    if (const int n = growth (sameDevice ? before.driverXruns : 0, r.driverXruns); n > 0)
        add (Kind::driverXrun, n, now);

    if (const int n = growth (sameDevice ? before.slowBlocks : 0, r.slowBlocks); n > 0)
        add (Kind::slowBlock, n, now);

    // Qui un totale piu' basso vuol dire che un plugin e' stato tolto, non che si riparte
    if (! first && r.lateIsolated > before.lateIsolated)
        add (Kind::lateIsolated, r.lateIsolated - before.lateIsolated, now);

    if (r.cpu > overloadLimit && (first || before.cpu <= overloadLimit))
        add (Kind::overload, 1, now);
}

int Monitor::getSuggestedBuffer (juce::Time now) const
{
    constexpr int largest = 512;
    int bursts = 0;

    // Un salto isolato capita: contano le raffiche ripetute con le impostazioni di adesso
    for (auto e = events.rbegin(); e != events.rend() && e->kind != Kind::deviceChanged; ++e)
        if ((e->kind == Kind::driverXrun || e->kind == Kind::slowBlock) && (now - e->last).inSeconds() < 120.0)
            ++bursts;

    return bursts >= 2 && current.running && current.bufferSize > 0 && current.bufferSize < largest ? current.bufferSize * 2 : 0;
}

void Monitor::reset()
{
    events.clear();
    totals.fill (0);
    peakCpu = 0.0;
    since = juce::Time::getCurrentTime();
    lastInterruption = {};
}

int Monitor::getTotal (Kind k) const        { return totals[(size_t) k]; }

int Monitor::getTotalInterruptions() const
{
    return getTotal (Kind::driverXrun) + getTotal (Kind::slowBlock) + getTotal (Kind::lateIsolated) + getTotal (Kind::overload);
}

bool Monitor::hadRecentInterruption (juce::Time now, double seconds) const
{
    return lastInterruption != juce::Time() && (now - lastInterruption).inSeconds() < seconds;
}

juce::String Monitor::createReport (juce::Time now) const
{
    const auto& r = current;
    juce::StringArray s;
    s.add (juce::String ("Ondaria ") + SONORA_VERSION + " - diagnostica audio, " + now.formatted ("%d/%m/%Y %H:%M:%S"));
    s.add ("Sistema: " + juce::SystemStats::getOperatingSystemName() + ", " + juce::SystemStats::getCpuModel()
            + ", " + juce::String (juce::SystemStats::getNumCpus()) + " core");
    s.add (utf8 ("Priorit\xc3\xa0 in tempo reale: ") + (isRealtimeAllowed() ? "consentita" : "non consentita"));

    if (r.running)
    {
        s.add ("Scheda: " + settingsOf (r));
        s.add ("Latenza: ingresso " + juce::String (r.latencyMs (r.inputLatency), 1) + " ms, uscita "
                + juce::String (r.latencyMs (r.outputLatency), 1) + " ms");
    }
    else
    {
        s.add ("Scheda: ferma");
    }

    s.add ("CPU: " + juce::String (juce::roundToInt (r.cpu * 100.0)) + "%, massimo " + juce::String (juce::roundToInt (peakCpu * 100.0)) + "%");
    s.add ("Plugin isolati: " + juce::String (r.isolatedPlugins));
    s.add ("Dalle " + since.formatted ("%H:%M:%S") + ": XRUN del driver "
            + (r.driverXruns < 0 ? juce::String ("non contati") : juce::String (getTotal (Kind::driverXrun)))
            + ", blocchi troppo lenti " + juce::String (getTotal (Kind::slowBlock))
            + ", ritardi dei plugin isolati " + juce::String (getTotal (Kind::lateIsolated))
            + ", uscita silenziata " + juce::String (getTotal (Kind::overload)));

    for (auto& e : events)
        s.add (e.first.formatted ("%H:%M:%S") + "  " + describe (e));

    return s.joinIntoString ("\n") + "\n";
}

//==============================================================================
void DeviceRestarter::remember (te::DeviceManager& dm)
{
    if (dm.deviceManager.getCurrentAudioDevice() == nullptr)
        return;

    type = dm.deviceManager.getCurrentAudioDeviceType();
    setup = dm.deviceManager.getAudioDeviceSetup();
}

bool DeviceRestarter::shouldRestart (const Reading& r, bool busy)
{
    if (! r.running || r.bufferSize == r.openedBufferSize)
    {
        triedBufferSize = 0;
        return false;
    }

    // Una volta sola per ogni valore: se il driver insiste, si resta cosi'
    if (busy || r.bufferSize == triedBufferSize)
        return false;

    triedBufferSize = r.bufferSize;
    return true;
}

juce::String DeviceRestarter::restart (te::DeviceManager& dm)
{
    if (type.isEmpty())
        return "Nessuna scheda da riaprire: sceglila nelle impostazioni audio";

    if (dm.deviceManager.getCurrentAudioDeviceType() != type)
        dm.deviceManager.setCurrentAudioDeviceType (type, false);

    dm.deviceManager.closeAudioDevice();
    return dm.deviceManager.setAudioDeviceSetup (setup, false);
}

} // namespace sonora::diagnostics
