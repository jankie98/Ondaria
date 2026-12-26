/*
    Sonora - test del looper dentro al progetto: strati salvati, annulla, tempo, clip.

    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include <tracktion_engine/tracktion_engine.h>

#include "HostedPlayer.h"
#include "session/AudioInputs.h"
#include "session/Chain.h"
#include "session/GuitarLooper.h"
#include "session/GuitarRig.h"
#include "session/ProjectFile.h"
#include "session/Session.h"
#include "session/Tasks.h"

namespace te = tracktion;
using namespace tracktion::literals;

namespace
{

struct GuitarLooperTests final : public juce::UnitTest
{
    GuitarLooperTests() : UnitTest ("Looper chitarra", "Sonora") {}

    void runTest() override
    {
        namespace guitar = sonora::guitar;
        using Looper = sonora::devices::LooperDevice;
        using State = Looper::State;
        using Destination = sonora::capture::Destination;

        te::Engine engine ("SonoraLooperTests", std::make_unique<sonora::tasks::HeadlessUIBehaviour>(), std::make_unique<sonora::recording::AudioInputBehaviour>());
        sonora::devices::registerAll (engine);
        sonora::test::HostedPlayer player (engine);
        engine.getDeviceManager().initialise (2, 2);
        engine.getDeviceManager().dispatchPendingUpdates();

        const auto folder = juce::File::createTempFile ("looper");
        folder.createDirectory();
        const auto file = folder.getChildFile ("Brano.tracktionedit");
        auto edit = sonora::projectfile::create (engine, file);
        sonora::session::ensureGrid (*edit);
        edit->getTransport().ensureContextAllocated();

        auto track = guitar::ensureTrack (*edit);
        sonora::recording::Recorder recorder (*edit);

        // Senza ampli il segnale e' facile da misurare
        for (auto p : guitar::getModules (*track))
            p->setEnabled (false);

        guitar::setListening (recorder, *track, true);
        auto looper = guitar::ensureLooper (*track);

        auto play = [&] (double seconds, bool guitarOn = false)
        {
            player.outputPeak = 0.0f;
            player.process (std::ceil (seconds * 44100.0 / 512.0) * 512.0 / 44100.0, {}, guitarOn);

            if (looper != nullptr)
                looper->update();

            return player.outputPeak;
        };

        auto settle = [&]
        {
            edit->dispatchPendingUpdatesSynchronously();
            player.pump();
            play (0.3);
        };

        auto press = [&]
        {
            const auto r = looper->press();
            expect (r.wasOk(), r.getErrorMessage());
        };

        auto state = [&] { return looper->getStatus().state; };

        beginTest ("Il looper sta dopo il fader, e non e' un modulo del preset");
        {
            expect (looper != nullptr);
            expect (guitar::ensureLooper (*track) == looper);
            expect (track->pluginList.indexOf (looper) > track->pluginList.indexOf (track->getVolumePlugin()));
            expect (! guitar::getModules (*track).contains (looper));
            expect (! sonora::chain::getDevices (*track).contains (looper));
            settle();
            expect (state() == State::empty);
        }

        beginTest ("Un giro libero suona, sta nel progetto e gli da' il tempo");
        {
            looper->setBars (0);
            press();
            expectGreaterThan (play (1.9, true), 0.1f);
            press();
            play (0.05);
            expect (state() == State::playing);
            expect (! edit->getTransport().isPlaying());
            expectGreaterThan (play (0.5), 0.1f);
            expect (looper->hasLoop());
            expectEquals ((int) looper->getLayers().size(), 1);

            // 1,9 secondi circa: una battuta intorno a 126 BPM
            const auto status = looper->getStatus();
            expectWithinAbsoluteError (status.beats, 4.0, 1.0e-9);
            expectWithinAbsoluteError (edit->tempoSequence.getTempos()[0]->getBpm(), 4.0 * 60.0 * status.sampleRate / (double) status.length, 1.0e-6);
        }

        beginTest ("Cambiare preset non tocca il loop");
        {
            edit->getUndoManager().beginNewTransaction();
            expect (guitar::applySound (*track, guitar::getFactorySounds()[2]).wasOk());
            settle();
            expect (guitar::findLooper (*track) == looper);
            expectGreaterThan (play (0.5), 0.1f);
            edit->undo();

            for (auto p : guitar::getModules (*track))
                p->setEnabled (false);

            settle();
        }

        beginTest ("Strati: aggiungi, silenzia, togli e annulla");
        {
            press();
            play (0.6, true);
            expect (state() == State::overdubbing);
            expect (looper->getLayers()[1].recording);
            press();
            play (0.3);
            expect (state() == State::playing);
            expectEquals ((int) looper->getLayers().size(), 2);
            expect (! looper->getLayers()[1].recording);

            looper->setMuted (0, true);
            looper->setMuted (1, true);
            play (0.1);
            expectLessThan (play (2.0), 1.0e-4f);
            edit->undo();
            looper->update();
            expect (! looper->getLayers()[1].muted);
            looper->setMuted (0, false);

            looper->removeLast();
            play (0.1);
            expectEquals ((int) looper->getLayers().size(), 1);
            edit->undo();
            looper->update();
            play (0.1);
            expectEquals ((int) looper->getLayers().size(), 2);

            // Il motore azzera i plugin quando si apre un progetto o si salta: il loop deve restare
            looper->reset();
            play (0.1);
            looper->update();
            expectEquals ((int) looper->getLayers().size(), 2);
            expect (looper->hasLoop());

            looper->removeAll();
            play (0.1);
            expect (state() == State::empty);
            expect (! looper->hasLoop());
            expectLessThan (play (2.0), 1.0e-4f);
            edit->undo();
            looper->update();
            play (0.1);
            expect (state() == State::stopped);
            expectEquals ((int) looper->getLayers().size(), 2);
            press();
            play (0.1);
            expect (state() == State::playing);
            expectGreaterThan (play (2.0), 0.1f);
        }

        beginTest ("Non piu' di quattro strati");
        {
            for (int i = 0; i < 2; ++i)
            {
                press();
                play (0.3, true);
                press();
                play (0.3);
            }

            expectEquals ((int) looper->getLayers().size(), 4);
            expect (looper->press().failed());
            looper->removeLast();
            looper->removeLast();
            play (0.1);
        }

        beginTest ("Salvare il loop: una clip a tempo, in Session e nell'Arrangement");
        {
            te::Clip* clip = nullptr;
            expect (guitar::saveLoop (*track, Destination::session, &clip).wasOk());
            auto wave = dynamic_cast<te::WaveAudioClip*> (clip);
            expect (wave != nullptr);

            if (wave != nullptr)
            {
                expect (wave->getAutoTempo());
                expectWithinAbsoluteError (wave->getLoopLengthBeats().inBeats(), looper->getStatus().beats, 1.0e-6);
                expectEquals (wave->getTrack()->getName(), juce::String ("Loop"));
                expectEquals ((int) wave->getAudioFile().getLengthInSamples(), (int) looper->getStatus().length);
            }

            expect (guitar::saveLoop (*track, Destination::arrangement, &clip).wasOk());
            expect (clip != nullptr && clip->getClipTrack() != nullptr && clip->getClipTrack()->getClips().contains (clip));

            // Una traccia "Loop" sola
            int tracks = 0;

            for (auto t : te::getAudioTracks (*edit))
                tracks += t->getName() == "Loop" ? 1 : 0;

            expectEquals (tracks, 1);
        }

        beginTest ("Il pedale: due colpi fermano e buttano quello che era cominciato, tenuto giu' toglie");
        {
            const auto hold = [&]
            {
                expect (looper->pedal (true).wasOk());
                play (0.1, true);
                juce::Thread::sleep (Looper::holdMs);
                play (0.1);
                looper->pedal (false);
                play (0.1);
            };

            const auto tap = [&] { looper->pedal (true); play (0.05); looper->pedal (false); };

            const auto count = [&] { return (int) looper->getLayers().size(); };
            expectEquals (count(), 2);
            expect (state() == State::playing);
            tap();
            tap();
            play (0.1);
            expect (state() == State::stopped);
            expectEquals (count(), 2);

            juce::Thread::sleep (Looper::doubleTapMs);
            tap();
            play (0.05);
            expect (state() == State::playing);
            juce::Thread::sleep (Looper::doubleTapMs);
            hold();
            expect (state() == State::playing);
            expectEquals (count(), 1);

            looper->stop();
            play (0.1);
            juce::Thread::sleep (Looper::doubleTapMs);
            hold();
            expect (state() == State::empty);
            expect (! looper->hasLoop());
            edit->undo();
            looper->update();
            play (0.1);
        }

        beginTest ("Salvato e riaperto, anche da un'altra cartella");
        {
            expect (looper->hasLoop());
            const auto samples = looper->getStatus().length;
            expect (sonora::projectfile::save (*edit).wasOk());
            const auto other = folder.getChildFile ("Altra");
            other.createDirectory();
            const auto copy = other.getChildFile ("Copia.tracktionedit");
            expect (sonora::projectfile::saveCopy (*edit, copy).wasOk());

            looper = nullptr;
            edit->getTransport().freePlaybackContext();

            for (auto& f : { file, copy })
            {
                auto opened = sonora::projectfile::open (engine, f);
                expect (opened.edit != nullptr, opened.error);

                if (opened.edit == nullptr)
                    continue;

                opened.edit->getTransport().ensureContextAllocated();
                opened.edit->dispatchPendingUpdatesSynchronously();
                player.pump();
                auto again = guitar::findLooper (*guitar::findTrack (*opened.edit));
                expect (again != nullptr);

                if (again == nullptr)
                    continue;

                play (0.2);
                again->update();
                play (0.1);
                expectEquals (again->takeProblem(), juce::String());
                expect (again->getStatus().state == State::stopped);
                expectEquals ((int) again->getStatus().length, (int) samples);
                expect (again->press().wasOk());
                expectGreaterThan (play (2.0), 0.1f);
                opened.edit->getTransport().freePlaybackContext();
            }

            edit->getTransport().ensureContextAllocated();
            looper = guitar::findLooper (*track);
            settle();
        }

        beginTest ("Prima dei moduli: solo a looper vuoto, e i preset non lo contano");
        {
            expect (guitar::setLoopSource (*track, guitar::LoopSource::clean).failed());
            looper->removeAll();
            play (0.1);
            expect (guitar::setLoopSource (*track, guitar::LoopSource::clean).wasOk());
            looper = guitar::findLooper (*track);
            settle();
            expect (guitar::getLoopSource (*track) == guitar::LoopSource::clean);
            expect (! guitar::getModules (*track).contains (looper));
            expect (track->pluginList.indexOf (looper) == track->pluginList.indexOf (guitar::getTuner (*track)) + 1);
            expect (guitar::setLoopSource (*track, guitar::LoopSource::finished).wasOk());
            looper = guitar::findLooper (*track);
            settle();
        }

        beginTest ("A battute: fa partire il brano e si chiude da solo");
        {
            edit->tempoSequence.getTempos()[0]->setBpm (240.0);
            edit->getTransport().setPosition (0_tp);
            settle();
            looper->setBars (1);
            press();
            play (0.1, true);
            expect (edit->getTransport().isPlaying());
            expect (state() == State::recording);
            play (1.1, true);
            expect (state() == State::playing);
            expectEquals ((int) looper->getStatus().length, 44100);

            // Il brano si ferma, e il loop con lui
            edit->getTransport().stop (false, false);
            play (0.2);
            expect (state() == State::stopped);
        }

        beginTest ("Nei file calcolati il loop non c'e'");
        {
            press();
            play (0.2);
            expect (state() == State::playing);
            const auto out = folder.getChildFile ("fuori.wav");
            juce::BigInteger tracks;
            tracks.setBit (te::getAllTracks (*edit).indexOf (track));
            edit->getTransport().stop (false, true);
            edit->getTransport().freePlaybackContext();
            te::Renderer::renderToFile ("Prova", out, *edit, { 0_tp, 2_tp }, tracks, true, false, {}, false);
            std::unique_ptr<juce::AudioFormatReader> reader (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (out));

            expect (reader != nullptr);

            if (reader != nullptr)
            {
                juce::AudioBuffer<float> audio ((int) reader->numChannels, (int) reader->lengthInSamples);
                reader->read (&audio, 0, audio.getNumSamples(), 0, true, true);
                expectLessThan (audio.getMagnitude (0, audio.getNumSamples()), 1.0e-4f);
            }

            edit->getTransport().ensureContextAllocated();
            settle();
        }

        looper = nullptr;
        edit = nullptr;
        folder.deleteRecursively();
    }
};

static GuitarLooperTests guitarLooperTests;

} // namespace
