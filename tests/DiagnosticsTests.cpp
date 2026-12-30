/*
    Sonora - test della diagnostica audio.

    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include <tracktion_engine/tracktion_engine.h>

#include "session/Diagnostics.h"

namespace te = tracktion;

namespace
{

namespace dg = sonora::diagnostics;

/** Una scheda finta che, come JACK, puo' cambiare buffer o fermarsi da sola. */
struct FakeServer
{
    int bufferSize = 256, xruns = 0, timesOpened = 0;
    bool alive = true, unplugged = false;
};

class FakeDevice final : public juce::AudioIODevice
{
public:
    explicit FakeDevice (FakeServer& s) : juce::AudioIODevice ("Scheda finta", "Finto"), server (s) { server.xruns = 0; }
    ~FakeDevice() override                                      { close(); }

    juce::StringArray getOutputChannelNames() override          { return { "Sinistra", "Destra" }; }
    juce::StringArray getInputChannelNames() override           { return { "Sinistra", "Destra" }; }
    juce::Array<double> getAvailableSampleRates() override      { return { 48000.0 }; }
    juce::Array<int> getAvailableBufferSizes() override         { return { server.bufferSize }; }
    int getDefaultBufferSize() override                         { return server.bufferSize; }

    juce::String open (const juce::BigInteger& ins, const juce::BigInteger& outs, double, int) override
    {
        if (! server.alive)
            return "Il server e' spento";

        inputs = ins;
        outputs = outs;
        opened = true;
        ++server.timesOpened;
        return {};
    }

    void close() override                                       { stop(); opened = false; }
    bool isOpen() override                                      { return opened && server.alive; }

    void start (juce::AudioIODeviceCallback* c) override
    {
        if (c != nullptr)
            c->audioDeviceAboutToStart (this);

        callback = c;
    }

    void stop() override
    {
        if (auto* c = std::exchange (callback, nullptr))
            c->audioDeviceStopped();
    }

    bool isPlaying() override                                   { return callback != nullptr; }
    juce::String getLastError() override                        { return {}; }
    int getCurrentBufferSizeSamples() override                  { return server.bufferSize; }
    double getCurrentSampleRate() override                      { return 48000.0; }
    int getCurrentBitDepth() override                           { return 32; }
    juce::BigInteger getActiveOutputChannels() const override   { return server.unplugged ? juce::BigInteger() : outputs; }
    juce::BigInteger getActiveInputChannels() const override    { return server.unplugged ? juce::BigInteger() : inputs; }
    int getOutputLatencyInSamples() override                    { return 480; }
    int getInputLatencyInSamples() override                     { return 240; }
    int getXRunCount() const noexcept override                  { return server.xruns; }

private:
    FakeServer& server;
    juce::BigInteger inputs, outputs;
    juce::AudioIODeviceCallback* callback = nullptr;
    bool opened = false;
};

class FakeType final : public juce::AudioIODeviceType
{
public:
    explicit FakeType (FakeServer& s) : juce::AudioIODeviceType ("Finto"), server (s) {}

    void scanForDevices() override                                      {}
    juce::StringArray getDeviceNames (bool) const override              { return { "Scheda finta" }; }
    int getDefaultDeviceIndex (bool) const override                     { return 0; }
    int getIndexOfDevice (juce::AudioIODevice* d, bool) const override  { return d != nullptr ? 0 : -1; }
    bool hasSeparateInputsAndOutputs() const override                   { return false; }

    juce::AudioIODevice* createDevice (const juce::String&, const juce::String&) override   { return new FakeDevice (server); }

private:
    FakeServer& server;
};

class DiagnosticsTests : public juce::UnitTest
{
public:
    DiagnosticsTests() : juce::UnitTest ("Diagnostica", "Sonora") {}

    void runTest() override
    {
        const juce::Time start (2026, 11, 22, 10, 0, 0);
        auto at = [start] (double seconds) { return start + juce::RelativeTime::seconds (seconds); };

        dg::Reading r;
        r.running = true;
        r.driver = "JACK";
        r.device = "system";
        r.sampleRate = 48000.0;
        r.bufferSize = r.openedBufferSize = 128;
        r.driverXruns = 0;

        beginTest ("Le interruzioni si contano per origine, con l'ora");
        {
            dg::Monitor m;
            m.update (r, at (0));
            r.driverXruns = 1;          // mentre l'audio parte: non conta
            m.update (r, at (1));
            expectEquals (m.getTotalInterruptions(), 0);
            r.driverXruns = 0;
            m.update (r, at (2));
            expect (! m.hadRecentInterruption (at (0)));

            r.driverXruns = 2;
            m.update (r, at (5));
            expectEquals (m.getTotal (dg::Kind::driverXrun), 2);
            expect (m.getEvents().back().first == at (5));
            expect (m.hadRecentInterruption (at (6)) && ! m.hadRecentInterruption (at (20)));

            // La raffica resta in una riga, una nuova dopo una pausa no
            const auto lines = m.getEvents().size();
            r.driverXruns = 5;
            m.update (r, at (6));
            expect (m.getEvents().size() == lines);
            expectEquals (m.getEvents().back().count, 5);
            r.driverXruns = 6;
            m.update (r, at (30));
            expect (m.getEvents().size() == lines + 1);

            r.slowBlocks = 1;
            r.lateIsolated = 3;
            m.update (r, at (40));
            expectEquals (m.getTotal (dg::Kind::driverXrun), 6);
            expectEquals (m.getTotal (dg::Kind::slowBlock), 1);
            expectEquals (m.getTotal (dg::Kind::lateIsolated), 3);
            expectEquals (m.getTotalInterruptions(), 10);

            // Stessa lettura: niente di nuovo. Un plugin tolto non e' un ritardo
            m.update (r, at (41));
            r.lateIsolated = 0;
            m.update (r, at (42));
            expectEquals (m.getTotalInterruptions(), 10);

            m.reset();
            m.update (r, at (43));
            expectEquals (m.getTotalInterruptions(), 0);
            expect (m.getEvents().empty());
        }

        beginTest ("Contatori che ripartono, driver che non contano, carico");
        {
            dg::Monitor m;
            r.driverXruns = 6;
            r.slowBlocks = 0;
            m.update (r, at (0));
            m.reset();

            r.driverXruns = 0;          // la scheda si e' riaperta
            m.update (r, at (3));
            expectEquals (m.getTotalInterruptions(), 0);
            r.driverXruns = 1;
            m.update (r, at (4));
            expectEquals (m.getTotal (dg::Kind::driverXrun), 1);

            r.driverXruns = -1;
            m.update (r, at (5));
            expectEquals (m.getTotal (dg::Kind::driverXrun), 1);
            expect (m.createReport (at (3)).contains ("non contati"));

            r.cpu = 1.0;
            m.update (r, at (6));
            m.update (r, at (7));       // ancora lo stesso sovraccarico
            r.cpu = 0.2;
            m.update (r, at (8));
            expectEquals (m.getTotal (dg::Kind::overload), 1);
            expectEquals (m.getPeakCpu(), 1.0);
        }

        beginTest ("Il ritardo stimato segue le misure: 13 ms a 128 campioni, 76 ms a 1024");
        {
            expectWithinAbsoluteError (dg::Reading::roundTripMs ("JACK", 128, 48000.0), 13.0, 0.5);
            expectWithinAbsoluteError (dg::Reading::roundTripMs ("JACK", 1024, 48000.0), 76.0, 0.5);
            expectEquals (dg::Reading::roundTripMs ("ASIO", 128, 48000.0, 960), 20.0, "Se il driver dichiara di piu', vale lui");
            expectEquals (dg::Reading::roundTripMs ("JACK", 128, 0.0), 0.0);
        }

        beginTest ("Se l'audio salta piu' volte si consiglia il blocco dopo");
        {
            dg::Monitor m;
            r.driverXruns = r.slowBlocks = 0;
            m.update (r, at (0));
            r.driverXruns = 3;
            m.update (r, at (10));
            expectEquals (m.getSuggestedBuffer (at (11)), 0, "Un salto solo puo' capitare");
            r.driverXruns = 6;
            m.update (r, at (40));
            expectEquals (m.getSuggestedBuffer (at (41)), 256);
            expectEquals (m.getSuggestedBuffer (at (400)), 0, "Dopo un po' di calma non serve piu'");

            r.bufferSize = r.openedBufferSize = 256;
            m.update (r, at (50));
            expectEquals (m.getSuggestedBuffer (at (51)), 0, "Col blocco nuovo si riparte da capo");
            r.bufferSize = r.openedBufferSize = 128;
            r.driverXruns = 0;
        }

        beginTest ("Gli eventi non crescono all'infinito");
        {
            dg::Monitor m;
            r.driverXruns = 0;

            for (int i = 0; i < 500; ++i)
            {
                ++r.driverXruns;
                m.update (r, at (10.0 * i));
            }

            expect (m.getEvents().size() <= 100);
            expectEquals (m.getTotal (dg::Kind::driverXrun), 499);   // la prima lettura e' l'apertura
        }

        beginTest ("Il driver cambia buffer o si ferma da solo: il motore si riprepara");
        {
            FakeServer server;
            te::Engine engine { "SonoraDiagnosticsTests" };
            auto& dm = engine.getDeviceManager();
            dm.initialise (0, 2);
            dm.deviceManager.addAudioDeviceType (std::make_unique<FakeType> (server));
            dm.deviceManager.setCurrentAudioDeviceType ("Finto", true);

            juce::AudioDeviceManager::AudioDeviceSetup setup;
            setup.inputDeviceName = setup.outputDeviceName = "Scheda finta";
            expectEquals (dm.deviceManager.setAudioDeviceSetup (setup, true), juce::String());

            dg::Monitor m;
            dg::DeviceRestarter restarter;
            restarter.remember (dm);
            m.update (dg::read (dm, nullptr), at (0));
            const auto& now = m.getReading();
            expect (now.running);
            expectEquals (now.driver, juce::String ("Finto"));
            expectEquals (now.bufferSize, 256);
            expectWithinAbsoluteError (now.latencyMs (now.outputLatency), 10.0, 0.001);
            expect (! restarter.shouldRestart (now, false));

            server.xruns = 2;
            m.update (dg::read (dm, nullptr), at (3));
            expectEquals (m.getTotal (dg::Kind::driverXrun), 2);
            expectEquals (m.getTotal (dg::Kind::slowBlock), 0);

            const int opened = server.timesOpened;
            server.bufferSize = 1024;
            m.update (dg::read (dm, nullptr), at (6));
            expect (! restarter.shouldRestart (now, true));     // mentre si suona si aspetta
            expect (restarter.shouldRestart (now, false));
            expect (! restarter.shouldRestart (now, false));    // non all'infinito
            expectEquals (restarter.restart (dm), juce::String());
            expectEquals (server.timesOpened, opened + 1);
            m.update (dg::read (dm, nullptr), at (9));
            expect (m.getReading().running && ! restarter.shouldRestart (now, false));
            expectEquals (m.getReading().openedBufferSize, 1024);

            // La scheda sparisce ma il driver resta aperto, come fa JACK
            server.unplugged = true;
            m.update (dg::read (dm, nullptr), at (10));
            expect (now.unplugged && ! now.running && ! restarter.shouldRestart (now, false));
            server.unplugged = false;
            m.update (dg::read (dm, nullptr), at (11));
            expect (now.running && ! now.unplugged);

            server.alive = false;
            m.update (dg::read (dm, nullptr), at (12));
            expect (! m.getReading().running && ! restarter.shouldRestart (now, false));
            expect (m.getEvents().back().kind == dg::Kind::deviceStopped);
            expect (restarter.restart (dm).isNotEmpty());   // ancora spento: si potra' riprovare
            m.update (dg::read (dm, nullptr), at (15));
            expect (! m.getReading().running);

            server.alive = true;
            expectEquals (restarter.restart (dm), juce::String());
            m.update (dg::read (dm, nullptr), at (18));
            expect (m.getReading().running);

            const auto report = m.createReport (at (21));
            expect (report.contains ("Scheda finta") && report.contains ("1024 campioni") && report.contains ("XRUN del driver 2"), report);
            dm.deviceManager.closeAudioDevice();
        }
    }
};

DiagnosticsTests diagnosticsTests;

} // namespace
