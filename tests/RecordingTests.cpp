/*
    Sonora - test della registrazione.

    Il motore gira su un dispositivo audio "ospitato": i blocchi li elaboriamo
    noi, con il MIDI e l'audio in ingresso che vogliamo, quindi la
    registrazione avviene davvero anche senza scheda audio.

    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include <tracktion_engine/tracktion_engine.h>

#include "session/Arrangement.h"
#include "session/ProjectFile.h"
#include "session/Recording.h"
#include "session/Session.h"
#include "HostedPlayer.h"

namespace te = tracktion;
using namespace tracktion::literals;

namespace
{

using sonora::test::HostedPlayer;

int countNotes (te::Clip* c)
{
    if (auto mc = dynamic_cast<te::MidiClip*> (c))
        return mc->getSequence().getNumNotes();

    return 0;
}

te::InputDeviceInstance* findMidiInput (te::Edit& e)
{
    for (auto inst : e.getAllInputDevices())
        if (inst->getInputDevice().getDeviceType() == te::InputDevice::physicalMidiDevice
             || inst->getInputDevice().getDeviceType() == te::InputDevice::virtualMidiDevice)
            return inst;

    return nullptr;
}

bool isTarget (te::InputDeviceInstance& inst, te::AudioTrack& t, bool armed)
{
    for (auto dest : inst.destinations)
        if (dest->targetID == t.itemID)
            return dest->recordEnabled.get() == armed;

    return false;
}

struct RecordingTests final : public juce::UnitTest
{
    RecordingTests() : UnitTest ("Registrazione", "Sonora") {}

    enum class Take { slot, midi, silent, shortAudio };

    void testCloseDuringRecording (te::Engine& engine, HostedPlayer& player, Take take)
    {
        namespace pf = sonora::projectfile;
        namespace rec = sonora::recording;
        const bool silent = take == Take::silent;
        switch (take)
        {
            case Take::shortAudio: beginTest ("Una presa audio troppo breve blocca il cambio progetto"); break;
            case Take::slot:   beginTest ("Chiusura durante una presa audio in uno slot"); break;
            case Take::midi:   beginTest ("Chiusura durante una presa MIDI nell'arrangement"); break;
            case Take::silent: beginTest ("Salva con nome durante una presa DI senza ascolto"); break;
        }

        juce::TemporaryFile folder;
        expect (folder.getFile().createDirectory().wasOk());
        const auto file = folder.getFile().getChildFile (juce::String ("Presa") + pf::extension);
        const auto copy = file.getSiblingFile (juce::String ("Copia") + pf::extension);
        juce::File source;
        {
            auto edit = pf::create (engine, file);
            sonora::session::ensureGrid (*edit);
            auto& transport = edit->getTransport();
            transport.ensureContextAllocated();
            edit->dispatchPendingUpdatesSynchronously();
            player.pump();
            auto& track = *te::getAudioTracks (*edit)[0];
            rec::Recorder recorder (*edit);
            if (take != Take::midi)
            {
                juce::String input;
                for (auto& choice : rec::getInputChoices (*edit))
                    if (choice.id.startsWith ("audio:"))
                        input = choice.id;

                expect (input.isNotEmpty());
                rec::setInput (track, input);
            }

            recorder.setArmed (track, ! silent);
            edit->dispatchPendingUpdatesSynchronously();
            player.pump();
            expect (pf::save (*edit).wasOk());
            if (take == Take::shortAudio)
            {
                const auto started = recorder.toggleArrangementRecording();
                expect (started.wasOk(), started.getErrorMessage());
                // Il primo blocco avvia il trasporto. I successivi scrivono audio,
                // ma sotto i 10 ms Tracktion rifiuta la presa con un errore.
                for (int i = 0; i < 3; ++i)
                    player.process (0.003, {}, true);

                expect (recorder.isRecording());
                const auto finished = recorder.finishForProjectChange();
                expect (finished.failed(), "Errore di finalizzazione non restituito");
                expect (! recorder.isRecording());
                expect (track.getClips().isEmpty());
                expect (recorder.finishForProjectChange().wasOk(), "Lo stop precedente non deve bloccare un nuovo tentativo");
                return;
            }

            if (silent)
            {
                recorder.startSilentTake (track, [this] (juce::Result r) { expect (r.wasOk(), r.getErrorMessage()); });
                expect (recorder.finishForProjectChange().failed(), "Avvio ancora in coda");
                player.pump();
            }
            else
            {
                auto slot = sonora::session::getSlot (track, 0);
                if (slot == nullptr)
                {
                    expect (false, "Slot iniziale mancante");
                    return;
                }

                const auto started = take == Take::midi ? recorder.toggleArrangementRecording()
                                                        : recorder.startSlotRecording (*slot);
                expect (started.wasOk(), started.getErrorMessage());
            }

            player.process (1.0, { { 0.1, 60, true }, { 0.5, 60, false } }, true);
            expect (recorder.isRecording());

            // Ctrl+S non interrompe la presa. La successiva chiusura deve salvarla.
            if (take == Take::slot)
            {
                expect (pf::save (*edit).wasOk());
                expect (recorder.isRecording());
            }

            const auto finished = recorder.finishForProjectChange();
            expect (finished.wasOk(), finished.getErrorMessage());
            expect (! recorder.isRecording());
            expect (pf::isModified (*edit));
            if (silent)
            {
                expect (! recorder.isArmed (track));
                auto wave = dynamic_cast<te::WaveAudioClip*> (track.getClips().getFirst());
                if (wave != nullptr)
                    source = wave->getSourceFileReference().getFile();

                // Un errore non deve perdere la presa, neppure se si ritenta la chiusura.
                expect (pf::saveCopy (*edit, file.getChildFile ("impossibile")).failed());
                expect (pf::isModified (*edit));
                expect (recorder.finishForProjectChange().wasOk());
                expect (pf::saveCopy (*edit, copy).wasOk());
            }
            else
            {
                expect (pf::save (*edit).wasOk());
            }

            transport.stop (false, true);
        }

        auto reopened = pf::open (engine, silent ? copy : file);
        expect (reopened.edit != nullptr, reopened.error);
        if (! reopened.edit)
            return;

        auto& track = *te::getAudioTracks (*reopened.edit)[0];
        if (take == Take::midi)
        {
            auto clips = sonora::arrangement::getClips (track);
            expectEquals (clips.size(), 1);
            expectEquals (countNotes (clips.getFirst()), 1);
            return;
        }

        auto slot = sonora::session::getSlot (track, 0);
        auto clip = silent ? track.getClips().getFirst() : (slot != nullptr ? slot->getClip() : nullptr);
        auto wave = dynamic_cast<te::WaveAudioClip*> (clip);
        expect (wave != nullptr, "La presa audio manca dopo la riapertura");
        if (wave != nullptr)
        {
            expect (wave->getSourceFileReference().getFile().existsAsFile());
            if (silent)
                expect (wave->getSourceFileReference().getFile() == source);
            expectWithinAbsoluteError (wave->getPosition().getLength().inSeconds(), 1.0, 0.1);
        }
    }

    void runTest() override
    {
        namespace rec = sonora::recording;
        // Una regressione deve fallire anche senza display, senza aprire finestre.
        struct TestUI final : te::UIBehaviour
        {
            void showWarningAlert (const juce::String&, const juce::String& message) override
            {
                warnings.add (message);
            }

            juce::StringArray warnings;
        };

        te::Engine engine ("SonoraRecordingTests", std::make_unique<TestUI>(), nullptr);
        HostedPlayer player (engine);

        for (auto& m : engine.getDeviceManager().getMidiInDevices())
        {
            m->setEnabled (true);
            m->setMonitorMode (te::InputDevice::MonitorMode::on);
        }

        engine.getDeviceManager().dispatchPendingUpdates();

        testCloseDuringRecording (engine, player, Take::slot);
        testCloseDuringRecording (engine, player, Take::midi);
        testCloseDuringRecording (engine, player, Take::silent);
        auto& warnings = static_cast<TestUI&> (engine.getUIBehaviour()).warnings;
        warnings.clear();
        testCloseDuringRecording (engine, player, Take::shortAudio);
        expect (warnings.isEmpty(), "Avviso duplicato dal motore: " + warnings.joinIntoString (" "));

        auto edit = te::createEmptyEdit (engine, juce::File::createTempFile (".tracktionedit"));
        sonora::session::setUpFilePaths (*edit);
        edit->ensureNumberOfAudioTracks (2);
        sonora::session::ensureGrid (*edit);
        edit->getTransport().ensureContextAllocated();
        edit->dispatchPendingUpdatesSynchronously();
        player.pump();

        auto tracks = te::getAudioTracks (*edit);
        auto& t1 = *tracks[0];
        auto& t2 = *tracks[1];
        rec::Recorder recorder (*edit);
        auto midiIn = findMidiInput (*edit);

        beginTest ("Ingressi e armamento");
        {
            expect (midiIn != nullptr);

            if (midiIn == nullptr)
                return;

            expect (rec::getInput (t1) == rec::midiInputID);
            expect (! recorder.isArmed (t1));

            // La traccia selezionata con ingresso MIDI e' armata in automatico
            recorder.setSelectedTrack (&t1);
            expect (recorder.isArmed (t1) && recorder.isAutoArmed (t1));
            expect (isTarget (*midiIn, t1, true));
            expect (! isTarget (*midiIn, t2, false) && ! isTarget (*midiIn, t2, true));

            // Armata con il pulsante riceve il MIDI anche se non e' selezionata
            recorder.setArmed (t2, true);
            expect (rec::isExplicitlyArmed (t2));
            expect (isTarget (*midiIn, t2, true));

            // Senza ingresso non e' armata
            rec::setInput (t2, {});
            recorder.syncInputs();
            expect (! recorder.isArmed (t2));
            expect (! isTarget (*midiIn, t2, true) && ! isTarget (*midiIn, t2, false));

            rec::setInput (t2, rec::midiInputID);
            recorder.setArmed (t2, false);
            expect (! isTarget (*midiIn, t2, false) && ! isTarget (*midiIn, t2, true));

            expect (rec::getInputChoices (*edit).size() >= 2);
            expect (rec::getInputName (t1) == "MIDI");
        }

        beginTest ("Senza tracce armate l'arrangement non registra");
        {
            recorder.setSelectedTrack (nullptr);
            expect (recorder.toggleArrangementRecording().failed());
            expect (! edit->getTransport().isRecording());
            recorder.setSelectedTrack (&t1);
            edit->dispatchPendingUpdatesSynchronously();
            player.pump();
        }

        beginTest ("Registrazione MIDI nell'arrangement");
        {
            auto& transport = edit->getTransport();
            transport.setPosition (0_tp);

            expect (recorder.toggleArrangementRecording().wasOk());
            expect (transport.isRecording());

            player.process (1.0, { { 0.2, 60, true }, { 0.4, 60, false }, { 0.5, 64, true }, { 0.7, 64, false } });
            expect (recorder.isRecordingInto (t1));

            // Anteprima dal vivo: la presa esiste e raccoglie le note man mano
            player.pump (50);
            const auto* take = recorder.getLiveTake (t1);
            expect (take != nullptr);
            expect (recorder.getLiveTake (t2) == nullptr);

            if (take != nullptr)
            {
                expectWithinAbsoluteError (take->start.inSeconds(), 0.0, 0.05);
                recorder.notesReceived (t1, { 67 }, {});
                player.process (0.25);
                player.pump (50);
                recorder.notesReceived (t1, {}, { 67 });
                take = recorder.getLiveTake (t1);
                expect (take != nullptr && take->notes.size() == 1);

                if (take != nullptr && take->notes.size() == 1)
                {
                    const auto& n = take->notes.front();
                    expectEquals (n.pitch, 67);
                    expect (! n.held);
                    expectWithinAbsoluteError ((n.end - n.start).inSeconds(), 0.25, 0.08);
                }
            }

            expect (recorder.toggleArrangementRecording().wasOk());
            player.pump();
            expect (! transport.isRecording());
            expect (recorder.getLiveTake (t1) == nullptr);
            transport.stop (false, false);
            player.process (0.2);
            player.pump();
            expect (! transport.isPlaying(), "Il trasporto deve restare fermo dopo una registrazione");

            auto clips = sonora::arrangement::getClips (t1);
            expectEquals (clips.size(), 1);
            expectEquals (countNotes (clips.getFirst()), 2);
            expect (sonora::session::getSlot (t1, 0)->getClip() == nullptr);
        }

        beginTest ("Registrazione MIDI in uno slot, a tempo");
        {
            auto& transport = edit->getTransport();
            transport.setPosition (0_tp);
            auto slot = sonora::session::getSlot (t1, 1);
            expect (recorder.canRecordInto (*slot));

            // 120 bpm: una battuta = 2 secondi, quantizzazione del lancio di una battuta
            expect (recorder.startSlotRecording (*slot).wasOk());
            expect (transport.isPlaying());
            expect (recorder.getSlotRecordState (*slot) == rec::Recorder::SlotRecordState::recording);

            player.process (1.0, { { 0.1, 67, true }, { 0.3, 67, false }, { 0.6, 69, true }, { 0.8, 69, false } });

            // Si ferma alla fine della battuta e la clip parte in loop da li'
            recorder.stopSlotRecording (*slot);
            expect (recorder.getSlotRecordState (*slot) == rec::Recorder::SlotRecordState::stopping);
            player.process (1.5);
            player.pump (100);
            player.process (0.2);

            auto clip = slot->getClip();
            expect (clip != nullptr);
            expectEquals (countNotes (clip), 2);
            expect (recorder.getSlotRecordState (*slot) == rec::Recorder::SlotRecordState::none);

            if (clip != nullptr)
            {
                expectWithinAbsoluteError (clip->getLengthInBeats().inBeats(), 4.0, 0.1);
                expect (clip->isLooping());
                expect (sonora::session::getSlotState (*slot) == sonora::session::SlotState::playing);
            }

            // Nessuna clip nuova nell'arrangement, e lo slot non resta come destinazione
            expectEquals (sonora::arrangement::getClips (t1).size(), 1);
            player.process (0.1);

            for (auto target : midiIn->getTargets())
                expect (target != slot->itemID);

            recorder.stopAllSlotRecordings();
            transport.stop (false, false);
            sonora::session::stopAllClips (*edit);
            player.pump();
        }

        beginTest ("Stop durante la registrazione dell'arrangement");
        {
            auto& transport = edit->getTransport();
            transport.setPosition (4_tp);
            expect (recorder.toggleArrangementRecording().wasOk());
            player.process (0.5, { { 0.1, 62, true }, { 0.3, 62, false } });

            // Lo stop chiude la registrazione e ferma tutto
            transport.stop (false, false);
            player.process (0.3);
            player.pump (100);
            player.process (0.1);
            expect (! transport.isRecording());
            expect (! transport.isPlaying(), "Il trasporto deve fermarsi");
            expectEquals (sonora::arrangement::getClips (t1).size(), 2);
        }

        beginTest ("Fermare il trasporto chiude la registrazione dello slot");
        {
            auto& transport = edit->getTransport();
            transport.setPosition (0_tp);
            auto slot = sonora::session::getSlot (t1, 2);

            expect (recorder.startSlotRecording (*slot).wasOk());
            player.process (0.8, { { 0.1, 72, true }, { 0.5, 72, false } });

            recorder.stopAllSlotRecordings();
            transport.stop (false, false);
            player.pump();

            expect (slot->getClip() != nullptr);
            expectEquals (countNotes (slot->getClip()), 1);
            expect (recorder.getSlotRecordState (*slot) == rec::Recorder::SlotRecordState::none);
        }

        beginTest ("Registrazione audio in uno slot");
        {
            auto choices = rec::getInputChoices (*edit);
            juce::String audioInput;

            for (auto& c : choices)
                if (c.id.startsWith ("audio:"))
                    audioInput = c.id;

            expect (audioInput.isNotEmpty());

            if (audioInput.isNotEmpty())
            {
                rec::setInput (t2, audioInput);
                recorder.setArmed (t2, true);
                edit->dispatchPendingUpdatesSynchronously();
                player.pump();

                auto& transport = edit->getTransport();
                transport.setPosition (0_tp);
                auto slot = sonora::session::getSlot (t2, 0);
                expect (recorder.startSlotRecording (*slot).wasOk());

                player.process (1.0, {}, true);
                player.pump (50);

                // La forma d'onda cresce mentre si registra
                const auto* take = recorder.getLiveTake (t2);
                expect (take != nullptr && take->audio != nullptr);

                if (take != nullptr && take->audio != nullptr)
                    expect (take->audio->thumb->getTotalLength() > 0.5, juce::String (take->audio->thumb->getTotalLength()));

                recorder.stopAllSlotRecordings();
                transport.stop (false, false);
                player.pump (200);

                auto wave = dynamic_cast<te::WaveAudioClip*> (slot->getClip());
                expect (wave != nullptr);

                if (wave != nullptr)
                {
                    const auto f = wave->getSourceFileReference().getFile();
                    expect (f.existsAsFile(), "File registrato mancante: " + f.getFullPathName() + " src=" + wave->getSourceFileReference().source);
                    expectWithinAbsoluteError (wave->getPosition().getLength().inSeconds(), 1.0, 0.1);
                }

                recorder.setArmed (t2, false);
            }
        }

        edit->getTransport().stop (false, true);
        player.pump();
    }
};

RecordingTests recordingTests;
} // namespace
