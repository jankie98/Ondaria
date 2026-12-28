/*
    Sonora - test degli ingressi MIDI, con una tastiera finta che si collega e si scollega.

    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include <tracktion_engine/tracktion_engine.h>

#include "session/MidiInputs.h"
#include "session/Recording.h"
#include "session/Session.h"
#include "FakeAlsaSeq.h"
#include "HostedPlayer.h"

#if JUCE_LINUX

namespace te = tracktion;

namespace
{

namespace keyboard = sonora::test::fakealsa;
namespace rec = sonora::recording;

struct MidiInputTests final : public juce::UnitTest
{
    MidiInputTests() : UnitTest ("Ingressi MIDI", "Sonora") {}

    /** Conta quello che arriva alla traccia, da qualunque ingresso. */
    struct Counter final : public te::InputDeviceInstance::Consumer
    {
        void handleIncomingMidiMessage (const juce::MidiMessage& m, te::MPESourceID) override
        {
            if (m.isNoteOn())   ++on;
            if (m.isNoteOff())  ++off;
        }

        std::atomic<int> on { 0 }, off { 0 };
    };

    static std::shared_ptr<te::MidiInputDevice> findKeyboard (te::Engine& engine)
    {
        for (auto& d : engine.getDeviceManager().getMidiInDevices())
            if (d->getDeviceType() == te::InputDevice::physicalMidiDevice)
                return d;

        return {};
    }

    static bool waitFor (std::function<bool()> done)
    {
        for (int i = 0; i < 200; ++i)
        {
            if (done())
                return true;

            juce::MessageManager::getInstance()->runDispatchLoopUntil (25);
        }

        return false;
    }

    void runTest() override
    {
        te::Engine engine ("SonoraMidiInputTests", nullptr, nullptr);
        sonora::test::HostedPlayer player (engine, true);
        auto& dm = engine.getDeviceManager();
        dm.setMidiDeviceScanIntervalSeconds (1);

        auto edit = te::createEmptyEdit (engine, juce::File::createTempFile (".tracktionedit"));
        edit->ensureNumberOfAudioTracks (1);
        edit->getTransport().ensureContextAllocated();
        edit->dispatchPendingUpdatesSynchronously();
        auto& track = *te::getAudioTracks (*edit)[0];
        rec::Recorder recorder (*edit);
        recorder.setSelectedTrack (&track);

        // Una nota suonata e lasciata: quante volte arriva
        auto notesHeard = [&] (bool release = true)
        {
            midiSync (engine, recorder);
            Counter counter;
            std::vector<te::InputDeviceInstance*> listened;

            for (auto inst : edit->getAllInputDevices())
                if (inst->getTargets().contains (track.itemID))
                {
                    inst->addConsumer (&counter);
                    listened.push_back (inst);
                }

            keyboard::play (60, true);

            if (release)
                keyboard::play (60, false);
            else
                keyboard::unplug();

            juce::MessageManager::getInstance()->runDispatchLoopUntil (150);

            for (auto inst : listened)
                inst->removeConsumer (&counter);

            expectEquals (counter.off.load(), counter.on.load());
            return counter.on.load();
        };

        beginTest ("Ogni nota arriva alla traccia una volta sola");
        {
            keyboard::plug();

            if (! waitFor ([&] { return findKeyboard (engine) != nullptr; }))
                return expect (false, "La tastiera finta non compare");

            expectEquals (notesHeard(), 1);

            sonora::midiinputs::enable (dm, { "Tastiera finta" });
            waitFor ([&] { return ! findKeyboard (engine)->isEnabled(); });
            expect (! findKeyboard (engine)->isEnabled());
        }

        beginTest ("La tastiera che cade e torna subito riprende a suonare");
        {
            midiSync (engine, recorder);
            const auto before = findKeyboard (engine);
            expectEquals (notesHeard (false), 1);       // il tasto era giu': la nota si spegne da sola
            keyboard::plug();
            juce::MessageManager::getInstance()->runDispatchLoopUntil (1500);
            expect (findKeyboard (engine) == before);
            expectEquals (notesHeard(), 1);
        }

        beginTest ("La tastiera che torna piu' tardi suona anche se qualcuno teneva quella di prima");
        {
            const auto before = findKeyboard (engine);
            keyboard::unplug();
            expect (waitFor ([&] { return findKeyboard (engine) == nullptr; }));
            keyboard::plug();
            expect (waitFor ([&] { return findKeyboard (engine) != nullptr; }));
            expect (findKeyboard (engine) != before);
            expectEquals (notesHeard(), 1);
        }

        beginTest ("Se il collegamento non riesce al primo colpo si riprova");
        {
            keyboard::unplug();
            expect (waitFor ([&] { return findKeyboard (engine) == nullptr; }));
            keyboard::refuseNextConnection();
            keyboard::plug();
            expect (waitFor ([&] { return findKeyboard (engine) != nullptr; }));
            juce::MessageManager::getInstance()->runDispatchLoopUntil (1500);
            expectEquals (notesHeard(), 1);
        }

        keyboard::unplug();
        waitFor ([&] { return findKeyboard (engine) == nullptr; });
    }

    /** Quello che fa la finestra principale quando l'elenco cambia. */
    static void midiSync (te::Engine& engine, rec::Recorder& recorder)
    {
        sonora::midiinputs::enable (engine.getDeviceManager(), {});
        juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
        recorder.syncInputs();
    }
};

MidiInputTests midiInputTests;

} // namespace

#endif
