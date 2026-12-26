/*
    Sonora - test delle associazioni MIDI.

    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include <tracktion_engine/tracktion_engine.h>

#include "devices/Device.h"
#include "session/Chain.h"
#include "session/GuitarRig.h"
#include "session/MidiMap.h"
#include "session/Racks.h"
#include "session/Session.h"

namespace te = tracktion;

namespace
{

namespace midimap = sonora::midimap;
namespace targets = sonora::midimap::targets;
using Source = midimap::Source;
using Mode = midimap::Mode;

/** Come nell'app: ogni messaggio di una porta passa prima dalle associazioni. */
struct InterceptingBehaviour final : public te::EngineBehaviour
{
    bool interceptPhysicalMidiMessage (te::MidiInputDevice& d, const juce::MidiMessage& m) override
    {
        return midimap::intercept (d.getName(), m);
    }
};

struct MidiMapTests final : public juce::UnitTest
{
    MidiMapTests() : UnitTest ("Associazioni MIDI", "Sonora") {}

    static juce::MidiMessage cc (int number, int value)     { return juce::MidiMessage::controllerEvent (1, number, value); }

    void runTest() override
    {
        te::Engine engine ("SonoraEngineTests", nullptr, std::make_unique<InterceptingBehaviour>());
        sonora::devices::registerAll (engine);
        auto& settings = engine.getPropertyStorage().getPropertiesFile();
        settings.removeValue ("ondariaAssociazioniMidi");

        auto edit = te::Edit::createSingleTrackEdit (engine);
        edit->ensureNumberOfAudioTracks (2);
        auto& track = *te::getAudioTracks (*edit)[0];
        auto& other = *te::getAudioTracks (*edit)[1];
        auto volume = track.getVolumePlugin()->volParam;
        auto& um = edit->getUndoManager();
        const auto volumeID = targets::parameter (*volume);

        auto router = std::make_unique<midimap::Router> (engine);
        router->setEdit (edit.get());

        juce::String message;
        router->onMessage = [&] (const juce::String& m) { message = m; };

        const auto send = [&] (const juce::MidiMessage& m, const juce::String& device = "Nano")
        {
            const bool used = router->handleMessage (device, m);
            router->flush();
            return used;
        };

        const Source knob { "Nano", 1, Source::Kind::controller, 21 }, pad { "Nano", 1, Source::Kind::note, 36 };

        beginTest ("Imparare una manopola");

        expect (! send (cc (21, 10)), "un comando non associato deve suonare");
        router->learn (volumeID);
        expectEquals (router->getLearningTarget(), volumeID);
        expect (send (cc (21, 60)));
        expect (router->getBindings().empty(), "un tremolio solo non basta");
        expect (send (cc (22, 61)), "un'altra manopola ricomincia da capo");
        send (cc (21, 60));
        send (cc (21, 61));
        expect (router->getBindings().empty());
        send (cc (21, 63));

        {
            const auto all = router->getBindings();
            expectEquals ((int) all.size(), 1);
            expect (all[0].source == knob && all[0].target == volumeID && all[0].mode == Mode::absolute && all[0].takeover && ! all[0].isGlobal());
            expect (router->getLearningTarget().isEmpty());
            expectEquals (knob.getName(), juce::String ("CC 21"));
            expectEquals (pad.getName(), juce::String ("Nota C1"));
        }

        const int volumeBinding = router->getBindings()[0].id;

        beginTest ("Aggancio morbido: il valore non salta");

        volume->setNormalisedParameter (0.7f, juce::sendNotification);
        expect (send (cc (21, 20)));
        expectWithinAbsoluteError (volume->getCurrentNormalisedValue(), 0.7f, 0.001f);
        expect (message.contains ("alza"), message);
        send (cc (21, 60));
        expectWithinAbsoluteError (volume->getCurrentNormalisedValue(), 0.7f, 0.001f);
        send (cc (21, 100));
        expectWithinAbsoluteError (volume->getCurrentNormalisedValue(), 100.0f / 127.0f, 0.001f, "superato il valore, si aggancia");
        send (cc (21, 30));
        expectWithinAbsoluteError (volume->getCurrentNormalisedValue(), 30.0f / 127.0f, 0.001f);

        expect (! send (cc (21, 30), "Altro controller"), "un altro controller con lo stesso CC non c'entra");
        expect (! send (juce::MidiMessage::controllerEvent (2, 21, 30)), "un altro canale nemmeno");
        expect (! send (cc (123, 0)), "spegni tutte le note deve passare");

        beginTest ("Annulla: tutto il movimento in una volta");

        juce::MessageManager::getInstance()->runDispatchLoopUntil (1200);
        expect (um.canUndo());
        um.undo();
        expectWithinAbsoluteError (volume->getCurrentNormalisedValue(), 0.7f, 0.001f);

        send (cc (21, 31));
        expectWithinAbsoluteError (volume->getCurrentNormalisedValue(), 0.7f, 0.001f, "cambiato altrove: la manopola si sgancia");

        beginTest ("Intervallo, curva e verso");

        {
            auto b = router->getBindingsFor (volumeID)[0];
            b.takeover = false;
            b.minimum = 0.8f;
            b.maximum = 0.2f;
            router->update (b);
            send (cc (21, 0));
            expectWithinAbsoluteError (volume->getCurrentNormalisedValue(), 0.8f, 0.001f);
            send (cc (21, 127));
            expectWithinAbsoluteError (volume->getCurrentNormalisedValue(), 0.2f, 0.001f);

            b.minimum = 0.0f;
            b.maximum = 1.0f;
            b.curve = midimap::Curve::gentle;
            router->update (b);
            send (cc (21, 64));
            expectWithinAbsoluteError (volume->getCurrentNormalisedValue(), juce::square (64.0f / 127.0f), 0.001f);
        }

        beginTest ("Manopole senza fine");

        {
            expectEquals (midimap::getEncoderSteps (Mode::encoder127, 127), -1);
            expectEquals (midimap::getEncoderSteps (Mode::encoder127, 2), 2);
            expectEquals (midimap::getEncoderSteps (Mode::encoder63, 63), -1);
            expectEquals (midimap::getEncoderSteps (Mode::encoder65, 66), -2);

            auto b = router->getBindingsFor (volumeID)[0];
            b.mode = Mode::encoder127;
            router->update (b);
            volume->setNormalisedParameter (0.5f, juce::sendNotification);

            for (int i = 0; i < 10; ++i)
                send (cc (21, 1));

            expectWithinAbsoluteError (volume->getCurrentNormalisedValue(), 0.6f, 0.002f);
            send (cc (21, 127));
            expectWithinAbsoluteError (volume->getCurrentNormalisedValue(), 0.59f, 0.002f);
        }

        beginTest ("Pulsanti: cambia, tieni premuto, valori alti ripetuti");

        const auto muteID = targets::mute (track);
        const int muteBinding = router->bind (pad, muteID);
        expect (muteBinding != 0 && muteBinding != volumeBinding);
        expect (send (juce::MidiMessage::noteOn (1, 36, (juce::uint8) 90)));
        expect (track.isMuted (false));
        expect (send (juce::MidiMessage::noteOff (1, 36)), "anche il rilascio e' nostro");
        expect (track.isMuted (false));
        send (juce::MidiMessage::noteOn (1, 36, (juce::uint8) 90));
        send (juce::MidiMessage::noteOff (1, 36));
        expect (! track.isMuted (false));

        {
            auto b = router->getBindingsFor (muteID)[0];
            b.mode = Mode::hold;
            router->update (b);
            send (juce::MidiMessage::noteOn (1, 36, (juce::uint8) 20));
            expect (track.isMuted (false), "anche piano");
            send (juce::MidiMessage::noteOff (1, 36));
            expect (! track.isMuted (false));
        }

        router->bind ({ "Nano", 1, Source::Kind::controller, 64 }, targets::solo (track));
        send (cc (64, 127));
        expect (track.isSolo (false));
        send (cc (64, 0));
        expect (track.isSolo (false));
        send (cc (64, 127));
        expect (! track.isSolo (false));
        send (cc (64, 127));
        expect (track.isSolo (false), "un pedale che manda sempre 127");
        track.setSolo (false);

        beginTest ("Una nota suonata prima dell'associazione non resta appesa");

        expect (! send (juce::MidiMessage::noteOn (1, 40, (juce::uint8) 90)));
        router->bind ({ "Nano", 1, Source::Kind::note, 40 }, targets::mute (other));
        expect (! send (juce::MidiMessage::noteOff (1, 40)), "lo strumento deve sentire il rilascio");
        expect (! other.isMuted (false));

        beginTest ("Un comando fisico per piu' bersagli, un bersaglio per un comando fisico");

        router->bind (pad, targets::solo (other));
        expectEquals ((int) router->getBindingsFor (targets::solo (other)).size(), 1);
        send (juce::MidiMessage::noteOn (1, 36, (juce::uint8) 90));
        expect (track.isMuted (false) && other.isSolo (false));
        send (juce::MidiMessage::noteOff (1, 36));
        other.setSolo (false);

        router->bind ({ "Nano", 1, Source::Kind::note, 37 }, muteID);
        expectEquals ((int) router->getBindingsFor (muteID).size(), 1);
        expect (router->getBindingsFor (muteID)[0].mode == Mode::hold, "le scelte restano");
        um.undo();
        expect (router->getBindingsFor (muteID)[0].source == pad, "annulla rimette il comando di prima");

        beginTest ("Mandate, macro, device, scene");

        {
            auto& back = *sonora::chain::addReturn (*edit, sonora::chain::ReturnKind::empty);
            const int bus = *sonora::session::getReturnBus (back);
            const auto sendID = targets::send (track, bus);
            expect (sonora::chain::getSend (track, bus) == nullptr);
            const int id = router->bind ({ "Nano", 1, Source::Kind::controller, 30 }, sendID);
            expect (id != 0);
            auto b = router->getBindingsFor (sendID)[0];
            b.takeover = false;
            router->update (b);
            send (cc (30, 100));
            expect (sonora::chain::getSend (track, bus) != nullptr, "la mandata nasce al primo movimento");
            const auto first = sonora::chain::getSendDb (track, bus);
            send (cc (30, 120));
            expect (sonora::chain::getSendDb (track, bus) > first && first > sonora::chain::silentSendDb);
            expect (router->bind (knob, targets::send (track, bus + 5)) == 0, "un ritorno che non c'e'");

            auto device = edit->getPluginCache().createNewPlugin (te::CompressorPlugin::xmlTypeName, {});
            track.pluginList.insertPlugin (device, 0, nullptr);
            const auto powerID = targets::power (*device);
            router->bind ({ "Nano", 1, Source::Kind::program, 4 }, powerID);
            expect (send (juce::MidiMessage::programChange (1, 4)));
            expect (! device->isEnabled());
            send (juce::MidiMessage::programChange (1, 4));
            expect (device->isEnabled(), "un cambio di programma ripetuto e' una nuova pressione");

            te::Plugin::Array chosen;
            chosen.add (device);
            auto rack = sonora::racks::getRackType (*sonora::racks::group (track, chosen));
            expect (rack != nullptr);

            if (rack != nullptr)
            {
                auto macro = sonora::racks::getMacro (*rack, 0);
                const auto macroID = targets::parameter (*macro);
                router->bind ({ "Nano", 1, Source::Kind::controller, 31 }, macroID);
                auto m = router->getBindingsFor (macroID)[0];
                m.takeover = false;
                router->update (m);
                send (cc (31, 127));
                expectWithinAbsoluteError (sonora::racks::getMacroValue (*rack, 0), 1.0f, 0.001f);

                // Un parametro mosso da una macro non si muove da solo
                auto p = device->getAutomatableParameter (0);
                sonora::racks::map (*rack, 0, *p);
                const auto paramID = targets::parameter (*p);
                router->bind ({ "Nano", 1, Source::Kind::controller, 32 }, paramID);
                const float before = p->getCurrentNormalisedValue();
                message = {};
                expect (send (cc (32, 1)));
                expect (message.contains ("la muove"), message);
                expectWithinAbsoluteError (p->getCurrentNormalisedValue(), before, 0.001f);
            }

            sonora::session::ensureGrid (*edit);
            expect (router->find (targets::scene (2)).has_value());
            expect (! router->find (targets::scene (200)).has_value());
            expect (router->find (targets::slot (track, 1)).has_value());
        }

        beginTest ("Una traccia cancellata restituisce i suoi comandi");

        {
            const Source lost { "Nano", 1, Source::Kind::note, 50 };
            router->bind (lost, targets::arm (other));
            expect (router->getBindingsFor (targets::arm (other)).empty(), "senza chi registra non si arma");
            router->bind (lost, targets::stop (other));
            expect (send (juce::MidiMessage::noteOn (1, 50, (juce::uint8) 90)));
            send (juce::MidiMessage::noteOff (1, 50));
            um.beginNewTransaction();
            edit->deleteTrack (&other);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (400);
            expect (! send (juce::MidiMessage::noteOn (1, 50, (juce::uint8) 90)), "adesso la nota suona");
        }

        beginTest ("Comandi generali: in tutti i progetti");

        {
            int fired = 0, released = 0;
            midimap::Target play;
            play.name = "Play";
            play.fire = [&] { ++fired; };
            play.release = [&] { ++released; };
            router->addCommand ("play", play);
            const int id = router->bind ({ "Nano", 1, Source::Kind::note, 60 }, "cmd/play");
            expect (id < 0);
            send (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 90));
            send (juce::MidiMessage::noteOff (1, 60));
            expectEquals (fired, 1);
            expectEquals (released, 1);

            const auto inProject = edit->state.getChildWithName ("ONDARIAMIDI").getNumChildren();
            expect (inProject > 0);

            // Un altro progetto, un'altra sessione
            auto second = te::Edit::createSingleTrackEdit (engine);
            router->setEdit (second.get());
            expectEquals ((int) router->getBindings().size(), 1);
            router = std::make_unique<midimap::Router> (engine);
            router->addCommand ("play", play);
            router->setEdit (second.get());
            router->flush();
            send (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 90));
            send (juce::MidiMessage::noteOff (1, 60));
            expectEquals (fired, 2);

            router->setEdit (edit.get());
            expectEquals ((int) router->getBindings().size(), inProject + 1);
            router->remove (router->getBindingsFor ("cmd/play")[0].id);
            expect (! send (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 90)));
            router->setEdit (nullptr);
        }

        beginTest ("La pedaliera segue i preset della chitarra, che rifanno la catena");

        {
            namespace guitar = sonora::guitar;
            auto rig = te::Edit::createSingleTrackEdit (engine);
            auto& t = *guitar::ensureTrack (*rig);
            router->setEdit (rig.get());
            const auto sounds = guitar::getFactorySounds();
            auto withAmp = guitar::getAmp (t);
            expect (withAmp != nullptr);
            auto gain = withAmp->getAutomatableParameter (0);
            const auto gainID = targets::parameter (*gain), powerID = targets::power (*withAmp);
            expect (gainID.startsWith ("guitar/"), gainID);
            const int id = router->bind (knob, gainID);
            expect (id < 0);
            router->bind (pad, powerID);
            const auto oldID = withAmp->itemID;
            const auto volumeOut = router->find (targets::parameter (*t.getVolumePlugin()->volParam));
            expect (volumeOut.has_value() && volumeOut->param == t.getVolumePlugin()->volParam);
            expect (targets::isGlobal (targets::parameter (*t.getVolumePlugin()->volParam)));
            gain = nullptr;

            // Senza ampli il comando resta libero; il preset poi ne crea uno nuovo
            withAmp->deleteFromParent();
            juce::MessageManager::getInstance()->runDispatchLoopUntil (400);
            expect (guitar::getAmp (t) == nullptr && ! send (cc (21, 5)));
            expect (guitar::applySound (t, sounds.front()).wasOk());
            juce::MessageManager::getInstance()->runDispatchLoopUntil (400);
            auto amp = guitar::getAmp (t);
            expect (amp != nullptr && amp->itemID != oldID);
            auto b = router->getBindingsFor (gainID)[0];
            b.takeover = false;
            router->update (b);
            send (cc (21, 127));
            expectWithinAbsoluteError (amp->getAutomatableParameter (0)->getCurrentNormalisedValue(), 1.0f, 0.001f);
            send (juce::MidiMessage::noteOn (1, 36, (juce::uint8) 90));
            expect (! amp->isEnabled());
            router->setEdit (nullptr);
            router->remove (id);
            router->remove (router->getBindingsFor (powerID)[0].id);
        }

        beginTest ("Le associazioni si salvano col progetto");

        {
            auto copy = te::Edit::createEdit ({ engine, edit->state.createCopy(), edit->getProjectItemRef() });
            router->setEdit (copy.get());
            const auto found = router->getBindingsFor (volumeID);
            expectEquals ((int) found.size(), 1);

            if (! found.empty())
                expect (found[0].source == knob && found[0].mode == Mode::encoder127 && found[0].curve == midimap::Curve::gentle && ! found[0].takeover);

            beginTest ("Una porta vera: il messaggio associato non arriva agli strumenti");

            te::PhysicalMidiInputDevice port (engine, juce::MidiDeviceInfo ("Nano", "nano-id"));
            const auto before = router->getLastActivity();
            port.handleIncomingMidiMessage (cc (21, 1), {});
            const auto after = router->getLastActivity();
            expect (after.has_value() && (! before.has_value() || after->count == before->count + 1));
            expect (after->source == knob, after->source.device);
            router->setEdit (nullptr);
        }

        router.reset();
        settings.removeValue ("ondariaAssociazioniMidi");
    }
};

static MidiMapTests midiMapTests;

} // namespace
