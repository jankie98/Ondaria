/*
    Sonora - test della registrazione di Guitar Studio: DI, suono finito, ascolto.

    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include <tracktion_engine/tracktion_engine.h>

#include "HostedPlayer.h"
#include "devices/AmpDevices.h"
#include "dsp/Loudness.h"
#include "session/AudioInputs.h"
#include "session/GuitarRig.h"
#include "session/GuitarTakes.h"
#include "session/Recording.h"
#include "session/Session.h"
#include "session/Tasks.h"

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

        te::Engine engine ("SonoraGuitarRecordingTests", std::make_unique<sonora::tasks::HeadlessUIBehaviour>(), std::make_unique<rec::AudioInputBehaviour>());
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

        beginTest ("La chitarra si sente davvero solo con ascolto acceso e ingresso presente");
        {
            expect (! guitar::isHeard (track));
            guitar::setListening (recorder, track, true);
            settle();
            expect (guitar::isHeard (track));

            // Ascolto chiesto, ma l'ingresso scelto non c'e' piu'
            const auto before = rec::getInput (track);
            rec::setInput (track, {});
            recorder.syncInputs();
            settle();
            expect (guitar::isListening (track));
            expect (! guitar::isHeard (track));

            rec::setInput (track, before);
            guitar::setListening (recorder, track, false);
            settle();
            expect (! guitar::isHeard (track));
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

        beginTest ("La DI con un altro preset diventa una presa nuova, e il resto torna com'era");
        {
            guitar::setRecordMode (recorder, track, Mode::both);
            settle();
            take();
            stop();
            auto di = dynamic_cast<te::WaveAudioClip*> (track.getClips().getFirst());
            expect (di != nullptr);

            if (di == nullptr)
                return;

            const auto original = sound->getClips().getFirst();
            const auto name = guitar::getSoundName (track);
            const auto gain = guitar::getModules (track)[3]->getAutomatableParameter (1)->getCurrentValue();
            const auto& other = guitar::getFactorySounds().back();     // senza ampli: altri valori, altri moduli accesi
            expect (other.name != name);

            std::vector<te::Clip*> all;
            const auto result = guitar::playThrough (track, *di, { other }, &all);
            expect (result.wasOk(), result.getErrorMessage());
            expectEquals ((int) all.size(), 1);
            auto made = all.empty() ? nullptr : all.front();
            settle();
            expectEquals (guitar::getSoundName (track), name);
            expect (! guitar::isSoundModified (track));
            expectEquals (guitar::getModules (track)[3]->getAutomatableParameter (1)->getCurrentValue(), gain);
            expectEquals (track.getClips().size(), 1);
            expectEquals (sound->getClips().size(), 2);

            if (made == nullptr)
                return;

            expectEquals (made->getName(), other.name);
            expectWithinAbsoluteError (made->getPosition().getLength().inSeconds(), di->getPosition().getLength().inSeconds(), 0.001);
            const auto dry = read (di), wet = read (made);
            logMessage ("Attacco: DI " + juce::String (dry.onset, 5) + " s, altro preset " + juce::String (wet.onset, 5) + " s, picco " + juce::String (wet.peak, 3));
            expectGreaterThan (wet.peak, 0.02f);
            expectWithinAbsoluteError (wet.onset, dry.onset, 0.003);
            expect (! made->isMuted() && di->isMuted() && original->isMuted());

            // La DI resta con il suono registrato insieme a lei, quella nuova e' una presa a parte
            auto takes = guitar::getTakes (track);
            expectEquals ((int) takes.size(), 2);
            expect (takes.front().di == di->itemID && takes.front().sound == original->itemID);
            expect (takes.back().sound == made->itemID && ! takes.back().di.isValid());
            expect (guitar::getDiOf (track, takes.back()) == di->itemID);
            expectEquals (guitar::getPresetOf (track, made->itemID), other.name);
            expect (guitar::getPresetOf (track, original->itemID).isEmpty());

            expect (guitar::listenTo (track, *di));
            expect (made->isMuted() && ! di->isMuted() && original->isMuted());
            expect (! guitar::listenTo (track, *di));

            // Un annulla toglie la presa, senza rimettere in giro il preset di passaggio
            guitar::listenTo (track, *made);
            edit->getUndoManager().undo();
            settle();
            expectEquals (sound->getClips().size(), 1);
            expect (! di->isMuted());
            expectEquals (guitar::getSoundName (track), name);
            clear();
        }

        beginTest ("Piu' preset insieme: tante versioni, allo stesso volume, e un annulla solo");
        {
            guitar::setRecordMode (recorder, track, Mode::both);
            settle();
            take (1.2);
            stop();
            auto di = dynamic_cast<te::WaveAudioClip*> (track.getClips().getFirst());
            expect (di != nullptr);

            if (di == nullptr)
                return;

            using Kind = guitar::Version::Kind;
            const auto& factory = guitar::getFactorySounds();
            const auto name = guitar::getSoundName (track);
            const auto versions = [&] { return guitar::getVersions (track, di->itemID); };
            expect (guitar::getCleanTakes (track) == std::vector { di->itemID });
            expectEquals ((int) versions().size(), 2);
            expect (guitar::hasSameVolume (track));

            const auto result = guitar::playThrough (track, *di, { factory[0], factory[3], factory[5] });
            expect (result.wasOk(), result.getErrorMessage());
            settle();
            auto all = versions();
            expectEquals ((int) all.size(), 5);

            if (all.size() != 5)
                return;

            expect (all[0].kind == Kind::now && all[1].kind == Kind::recorded && all[2].kind == Kind::made);
            expectEquals (all[2].name, factory[0].name);
            expectEquals (all[4].name, factory[5].name);
            expect (! te::findClipForID (*edit, all[2].clip)->isMuted(), "Si sente la prima");
            expect (te::findClipForID (*edit, all[3].clip)->isMuted() && di->isMuted());
            expectEquals (guitar::getSoundName (track), name);

            // Lo stesso volume si misura sui file, con il volume di ogni clip
            const auto level = [&] (const guitar::Version& v)
            {
                auto c = dynamic_cast<te::WaveAudioClip*> (te::findClipForID (*edit, v.clip));
                std::unique_ptr<juce::AudioFormatReader> reader (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (c->getSourceFileReference().getFile()));
                const auto start = (int) (c->getPosition().getOffset().inSeconds() * reader->sampleRate);
                juce::AudioBuffer<float> audio (2, juce::jmin ((int) reader->lengthInSamples - start, (int) (c->getPosition().getLength().inSeconds() * reader->sampleRate)));
                reader->read (&audio, 0, audio.getNumSamples(), start, true, true);
                sonora::dsp::Loudness loudness (reader->sampleRate);
                loudness.process (audio.getReadPointer (0), audio.getReadPointer (1), (size_t) audio.getNumSamples());
                return (float) loudness.getLufs() + c->getGainDB();
            };

            for (int i : { 2, 3, 4 })
                expectWithinAbsoluteError (level (all[(size_t) i]), level (all[1]), 0.2f);

            expect (std::abs (all[3].matchDb) > 0.1f || std::abs (all[4].matchDb) > 0.1f, "I preset suonavano gia' uguali: la prova non dice niente");
            expectEquals (all[1].matchDb, 0.0f);

            // Spegnendolo ognuna torna al suo volume, compreso quello dato a mano
            auto third = dynamic_cast<te::WaveAudioClip*> (te::findClipForID (*edit, all[3].clip));
            third->setGainDB (third->getGainDB() - 3.0f);
            edit->getUndoManager().beginNewTransaction();
            guitar::setSameVolume (track, false);
            expectWithinAbsoluteError (third->getGainDB(), -3.0f, 0.01f);
            expectEquals (versions()[3].matchDb, 0.0f);
            edit->getUndoManager().undo();
            expect (guitar::hasSameVolume (track));
            edit->getUndoManager().undo();
            settle();
            expectEquals ((int) versions().size(), 2, "Un annulla solo le toglie tutte");
            clear();
        }

        beginTest ("Tieni questo suono: la catena di adesso diventa una versione, e si puo' riprendere");
        {
            guitar::setRecordMode (recorder, track, Mode::di);
            settle();
            take();
            stop();
            auto di = dynamic_cast<te::WaveAudioClip*> (track.getClips().getFirst());
            expect (di != nullptr);

            if (di == nullptr)
                return;

            const auto name = guitar::getSoundName (track);
            auto gain = guitar::getModules (track)[3]->getAutomatableParameter (1);
            const auto original = gain->getCurrentValue();
            gain->setParameter (original + 1.5f, juce::sendNotificationSync);
            settle();
            const auto changed = gain->getCurrentValue();
            te::Clip* made = nullptr;
            const auto result = guitar::keepSound (track, *di, &made);
            expect (result.wasOk(), result.getErrorMessage());
            settle();
            expect (made != nullptr);

            if (made == nullptr)
                return;

            expectEquals (made->getName(), name + " (modificato)");
            expectGreaterThan (read (made).peak, 0.02f);
            expectEquals (guitar::getModules (track)[3]->getAutomatableParameter (1)->getCurrentValue(), changed);
            edit->getUndoManager().beginNewTransaction();
            expect (guitar::applySound (track, guitar::getFactorySounds().back()).wasOk());
            settle();
            expect (guitar::useSoundOf (track, made->itemID).wasOk());
            settle();
            expectWithinAbsoluteError (guitar::getModules (track)[3]->getAutomatableParameter (1)->getCurrentValue(), changed, 0.001f);
            expect (guitar::useSoundOf (track, di->itemID).failed());
            clear();
        }

        beginTest ("Il volume percepito segue la norma");
        {
            // BS.1770: un seno a 997 Hz a 0 dBFS su un canale solo vale -3.01 LUFS
            for (const double rate : { 44100.0, 48000.0, 96000.0 })
            {
                sonora::dsp::Loudness loudness (rate);
                std::vector<float> sine ((size_t) (rate * 2.0)), nothing (sine.size());

                for (size_t i = 0; i < sine.size(); ++i)
                    sine[i] = (float) std::sin (juce::MathConstants<double>::twoPi * 997.0 * (double) i / rate);

                loudness.process (sine.data(), nothing.data(), sine.size());
                expectWithinAbsoluteError (loudness.getLufs(), -3.01, 0.05);
                sonora::dsp::Loudness silent (rate);
                silent.process (nothing.data(), nothing.data(), nothing.size());
                expectEquals (silent.getLufs(), sonora::dsp::Loudness::silence);
            }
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
