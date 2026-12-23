/*
    Sonora - test della registrazione di Guitar Studio: DI, suono finito, ascolto.

    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include <tracktion_engine/tracktion_engine.h>

#include "HostedPlayer.h"
#include "devices/AmpDevices.h"
#include "session/AudioInputs.h"
#include "session/GuitarRig.h"
#include "session/Recording.h"
#include "session/Session.h"

namespace te = tracktion;
using namespace tracktion::literals;

namespace
{

struct GuitarRecordingTests final : public juce::UnitTest
{
    GuitarRecordingTests() : UnitTest ("Registrazione chitarra", "Sonora") {}

    struct Take
    {
        float peak = 0.0f;
        double onset = -1.0;    ///< primo suono forte, in tempo dell'edit
    };

    static Take read (te::Clip* clip)
    {
        auto wave = dynamic_cast<te::WaveAudioClip*> (clip);

        if (wave == nullptr)
            return {};

        std::unique_ptr<juce::AudioFormatReader> reader (clip->edit.engine.getAudioFileFormatManager().readFormatManager
                                                             .createReaderFor (wave->getSourceFileReference().getFile()));

        if (reader == nullptr)
            return {};

        juce::AudioBuffer<float> audio ((int) reader->numChannels, (int) reader->lengthInSamples);
        reader->read (&audio, 0, audio.getNumSamples(), 0, true, true);
        Take t;
        t.peak = audio.getMagnitude (0, audio.getNumSamples());

        for (int i = 0; i < audio.getNumSamples(); ++i)
            if (std::abs (audio.getSample (0, i)) > t.peak * 0.2f)
            {
                t.onset = clip->getPosition().getStart().inSeconds() - clip->getPosition().getOffset().inSeconds() + i / reader->sampleRate;
                break;
            }

        return t;
    }

    void runTest() override
    {
        namespace rec = sonora::recording;
        namespace guitar = sonora::guitar;
        using Mode = guitar::RecordMode;
        using Monitor = te::InputDevice::MonitorMode;

        te::Engine engine ("SonoraGuitarRecordingTests", nullptr, std::make_unique<rec::AudioInputBehaviour>());
        sonora::devices::registerAll (engine);
        sonora::test::HostedPlayer player (engine);
        engine.getDeviceManager().initialise (2, 2);
        engine.getDeviceManager().dispatchPendingUpdates();

        auto edit = te::createEmptyEdit (engine, juce::File::createTempFile (".tracktionedit"));
        sonora::session::setUpFilePaths (*edit);
        edit->ensureNumberOfAudioTracks (1);
        sonora::session::ensureGrid (*edit);
        edit->getTransport().ensureContextAllocated();
        edit->dispatchPendingUpdatesSynchronously();
        player.pump();

        auto& transport = edit->getTransport();
        rec::Recorder recorder (*edit);
        auto& track = *guitar::ensureTrack (*edit);
        auto input = guitar::getInputDevice (track);
        beginTest ("Con l'ascolto spento il suono finito non si registra, e lo dice");
        expect (input != nullptr);

        if (input == nullptr)
            return;

        // Sempre blocchi interi, come una scheda vera: quelli tagliati sposterebbero le prese
        auto play = [&] (double seconds, bool guitarOn = false)
        {
            player.process (std::ceil (seconds * 44100.0 / 512.0) * 512.0 / 44100.0, {}, guitarOn);
        };

        auto settle = [&]
        {
            edit->dispatchPendingUpdatesSynchronously();
            player.pump();
            play (0.2);
        };

        // Una presa: mezzo secondo di silenzio, poi la chitarra
        auto take = [&] (double seconds = 0.6)
        {
            transport.setPosition (0_tp);
            play (0.05);      // il motore registra dalla posizione vista dall'ultimo blocco
            bool started = false;
            guitar::toggleRecording (recorder, track, [&] (juce::Result r) { started = r.wasOk(); expect (started, r.getErrorMessage()); });
            player.pump (20);
            expect (started);
            expect (transport.isRecording());
            play (0.5);
            player.channelPeaks = {};
            play (seconds, true);
        };

        auto stop = [&]
        {
            guitar::toggleRecording (recorder, track, [&] (juce::Result r) { expect (r.wasOk()); });
            transport.stop (false, false);
            player.pump (100);
        };

        auto clear = [&]
        {
            for (auto t : te::getAudioTracks (*edit))
                while (! t->getClips().isEmpty())
                    t->getClips().getFirst()->removeFromParent();

            settle();
        };

        settle();
        expect (guitar::getRecordMode (track) == Mode::both);
        expect (! guitar::isListening (track));
        guitar::toggleRecording (recorder, track, [&] (juce::Result r) { expect (r.failed()); });
        player.pump (20);
        expect (! transport.isRecording());
        expect (guitar::findSoundTrack (track) == nullptr);

        beginTest ("Solo DI con l'ascolto spento: registra senza farsi sentire, poi torna tutto com'era");
        {
            guitar::setRecordMode (recorder, track, Mode::di);
            take();
            expect (input->getMonitorMode() == Monitor::off);
            expect (recorder.isRecordingInto (track));
            expectLessThan (player.channelPeaks[0], 0.001f);
            stop();
            expect (input->getMonitorMode() == Monitor::automatic);
            expect (! guitar::isListening (track) && ! recorder.isArmed (track));
            expectEquals (track.getClips().size(), 1);
            expectWithinAbsoluteError (read (track.getClips().getFirst()).peak, 0.5f, 0.02f);
            clear();
        }

        beginTest ("Solo DI con l'ascolto acceso: si sente, e resta registrata la chitarra pulita");
        {
            guitar::setListening (recorder, track, true);
            settle();
            take();
            expectGreaterThan (player.channelPeaks[0], 0.02f);
            stop();
            expect (guitar::isListening (track));
            expectEquals (track.getClips().size(), 1);
            expectWithinAbsoluteError (read (track.getClips().getFirst()).peak, 0.5f, 0.02f);
            clear();
        }

        te::AudioTrack::Ptr sound;

        beginTest ("DI e suono: due prese allineate, e quella finita non raddoppia la prima");
        {
            guitar::setRecordMode (recorder, track, Mode::both);
            take();
            const float loud = player.channelPeaks[0];
            sound = guitar::findSoundTrack (track);
            expect (sound != nullptr);

            if (sound == nullptr)
                return;

            expectEquals (te::getAudioTracks (*edit).indexOf (sound.get()), te::getAudioTracks (*edit).indexOf (&track) + 1);
            expect (recorder.isRecordingInto (track) && recorder.isRecordingInto (*sound));
            player.pump (100);
            expect (recorder.getLiveTake (track) != nullptr && recorder.getLiveTake (*sound) != nullptr);
            stop();

            expectEquals (track.getClips().size(), 1);
            expectEquals (sound->getClips().size(), 1);

            if (sound->getClips().isEmpty() || track.getClips().isEmpty())
                return;

            const auto di = read (track.getClips().getFirst()), finished = read (sound->getClips().getFirst());
            expectWithinAbsoluteError (di.peak, 0.5f, 0.02f);
            expectGreaterThan (finished.peak, 0.02f);
            logMessage ("Attacco: DI " + juce::String (di.onset, 5) + " s, suono " + juce::String (finished.onset, 5) + " s");
            expectWithinAbsoluteError (finished.onset, di.onset, 0.002);
            expect (! track.getClips().getFirst()->isMuted());
            expect (sound->getClips().getFirst()->isMuted());

            // Riascoltando si sente la DI attraverso la catena, allo stesso volume di prima
            guitar::setListening (recorder, track, false);
            settle();
            transport.setPosition (0_tp);
            transport.play (false);
            play (0.5);
            player.channelPeaks = {};
            play (0.4);
            expectWithinAbsoluteError (player.channelPeaks[0], loud, loud * 0.35f);
            transport.stop (false, false);
            clear();
        }

        beginTest ("Solo suono: la chitarra si sente ma resta registrata solo l'uscita della catena");
        {
            guitar::setListening (recorder, track, true);
            guitar::setRecordMode (recorder, track, Mode::sound);
            settle();
            expect (input->getMonitorMode() == Monitor::on);
            take();
            expectGreaterThan (player.channelPeaks[0], 0.02f);
            stop();
            expectEquals (track.getClips().size(), 0);
            expectEquals (sound->getClips().size(), 1);

            if (auto c = sound->getClips().getFirst())
            {
                expect (! c->isMuted());
                expectGreaterThan (read (c).peak, 0.02f);
            }

            clear();
        }

        beginTest ("Rifare una presa silenzia quella di prima, anche passando da un modo all'altro");
        {
            guitar::setRecordMode (recorder, track, Mode::di);
            settle();
            take();
            stop();
            expect (std::abs (transport.getPosition().inSeconds()) < 0.001, "Fermando si torna all'inizio della presa");
            auto first = track.getClips().getFirst();
            take();
            expect (first != nullptr && first->isMuted());
            stop();
            expectEquals (track.getClips().size(), 2);
            expect (first->isMuted() && ! track.getClips().getLast()->isMuted());

            guitar::setRecordMode (recorder, track, Mode::sound);
            settle();
            take();
            stop();
            expectEquals (sound->getClips().size(), 1);
            expect (track.getClips().getLast()->isMuted(), "La DI suonerebbe sotto il suono finito");
            expect (sound->getClips().isEmpty() || ! sound->getClips().getFirst()->isMuted());
            clear();
        }

        beginTest ("Un'altra traccia sullo stesso ingresso, spenta, resta muta");
        {
            auto& other = *te::getAudioTracks (*edit)[0];
            rec::setInput (other, rec::getInput (track));
            track.setMute (true);
            recorder.syncInputs();
            settle();
            player.channelPeaks = {};
            play (0.3, true);
            expectLessThan (player.channelPeaks[0], 0.001f);
            track.setMute (false);
            rec::setInput (other, {});
        }

        beginTest ("Spegnere l'ascolto chiude l'ingresso in ogni modo");
        for (auto mode : { Mode::sound, Mode::both, Mode::di })
        {
            guitar::setRecordMode (recorder, track, mode);
            guitar::setListening (recorder, track, false);
            settle();
            play (1.5);       // la coda del riverbero
            player.channelPeaks = {};
            play (0.3, true);
            expectLessThan (player.channelPeaks[0], 0.001f);
            expect (input->getMonitorMode() == Monitor::automatic);
        }

        beginTest ("Senza la traccia della chitarra, quella del suono resta senza ingresso ma non rompe niente");
        {
            expect (rec::getInputName (*sound).startsWith ("Uscita di Chitarra"));
            expect (guitar::RecordMode::di == guitar::getRecordMode (track));
            edit->deleteTrack (&track);
            settle();
            expect (rec::getInputTrack (*sound) == nullptr);
            recorder.syncInputs();
        }

        sound = nullptr;
    }
};

GuitarRecordingTests guitarRecordingTests;

} // namespace
