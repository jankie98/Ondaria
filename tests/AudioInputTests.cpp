/*
    Sonora - test degli ingressi audio singoli: elenco, ascolto, registrazione, cattura.

    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include <tracktion_engine/tracktion_engine.h>

#include "session/AudioInputs.h"
#include "session/Capture.h"
#include "session/Recording.h"
#include "session/Session.h"
#include "HostedPlayer.h"

namespace te = tracktion;
using namespace tracktion::literals;

namespace
{

struct AudioInputTests final : public juce::UnitTest
{
    AudioInputTests() : UnitTest ("Ingressi audio", "Sonora") {}

    static juce::String describe (int channels, bool isInput)
    {
        std::vector<te::WaveDeviceDescription> list;
        sonora::recording::describeAudioDevice (list, channels, isInput);
        juce::StringArray result;

        for (auto& d : list)
        {
            auto range = d.getDeviceChannelRange();
            result.add (juce::String (range.first + 1) + (range.second - range.first == 2 ? "+" + juce::String (range.second) : juce::String()));
        }

        return result.joinIntoString (" ");
    }

    struct Recorded
    {
        int channels = 0;
        float peak = 0.0f;
    };

    Recorded read (te::Engine& engine, te::Clip* clip)
    {
        if (auto wave = dynamic_cast<te::WaveAudioClip*> (clip))
        {
            const auto f = wave->getSourceFileReference().getFile();

            if (auto reader = std::unique_ptr<juce::AudioFormatReader> (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (f)))
            {
                juce::AudioBuffer<float> buffer ((int) reader->numChannels, (int) reader->lengthInSamples);
                reader->read (&buffer, 0, buffer.getNumSamples(), 0, true, true);
                return { (int) reader->numChannels, buffer.getMagnitude (0, buffer.getNumSamples()) };
            }
        }

        return {};
    }

    void runTest() override
    {
        namespace rec = sonora::recording;

        beginTest ("Elenco: la coppia per prima, poi i suoi canali da soli");
        {
            expectEquals (describe (2, true), juce::String ("1+2 1 2"));
            expectEquals (describe (1, true), juce::String ("1"));
            expectEquals (describe (5, true), juce::String ("1+2 1 2 3+4 3 4 5"));
            expectEquals (describe (0, true), juce::String());
            expectEquals (describe (5, false), juce::String ("1+2 3+4 5"), "Le uscite restano a coppie");
        }

        juce::String oldPairName;

        {
            te::Engine plain ("SonoraAudioInputTests", nullptr, nullptr);
            sonora::test::HostedPlayer player (plain);
            plain.getDeviceManager().setAllWaveInputsToNumChannels (2);

            if (auto d = plain.getDeviceManager().getWaveInputDevices(); ! d.empty())
                oldPairName = d.front()->getName();
        }

        te::Engine engine ("SonoraAudioInputTests", nullptr, std::make_unique<rec::AudioInputBehaviour>());
        sonora::test::HostedPlayer player (engine);

        // Il dispositivo ospitato impone ingressi mono: ripartendo, l'elenco e' il nostro
        engine.getDeviceManager().initialise (2, 2);
        engine.getDeviceManager().dispatchPendingUpdates();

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

        juce::StringArray ids, names;

        for (auto& c : rec::getInputChoices (*edit))
            if (c.id.startsWith ("audio:"))
            {
                ids.add (c.id);
                names.add (c.name);
            }

        beginTest ("Il menu offre la coppia e i due ingressi, senza cambiare nome alla coppia");
        expectEquals (ids.size(), 3, ids.joinIntoString (", "));

        if (ids.size() != 3)
            return;

        expectEquals (ids[0], "audio:" + oldPairName, "I progetti salvati devono ritrovare il loro ingresso");
        expect (names[0].endsWith ("(stereo)") && names[1].endsWith ("(mono)") && names[2].endsWith ("(mono)"), names.joinIntoString (", "));
        expect (ids[1] != ids[2]);

        auto choose = [&] (te::AudioTrack& t, const juce::String& id, bool armed)
        {
            rec::setInput (t, id);
            recorder.setArmed (t, armed);
            edit->dispatchPendingUpdatesSynchronously();
            player.pump();
        };

        auto listen = [&]
        {
            player.process (0.3, {}, true);     // il tempo di assestarsi
            player.channelPeaks = {};
            player.process (0.3, {}, true);
            return player.channelPeaks;
        };

        player.inputLevels = { 0.5f, 0.0f };

        beginTest ("Un ingresso solo si sente al centro, la coppia no");
        {
            const float level = 0.5f;
            t1.getVolumePlugin()->setVolumeDb (0.0f);
            edit->getMasterVolumePlugin()->setVolumeDb (0.0f);
            choose (t1, ids[1], true);
            auto peaks = listen();
            expectWithinAbsoluteError (peaks[0], level, 0.01f);
            expectWithinAbsoluteError (peaks[1], level, 0.01f);

            choose (t1, ids[2], true);
            peaks = listen();
            expect (peaks[0] < 0.001f && peaks[1] < 0.001f, "Il secondo ingresso e' muto");

            choose (t1, ids[0], true);
            peaks = listen();
            expectWithinAbsoluteError (peaks[0], level, 0.01f);
            expect (peaks[1] < 0.001f);
        }

        beginTest ("Il pan sposta un ingresso mono");
        {
            choose (t1, ids[1], true);
            t1.getVolumePlugin()->setPan (-1.0f);
            auto peaks = listen();
            expect (peaks[0] > 0.4f, juce::String (peaks[0]));
            expect (peaks[1] < 0.001f, juce::String (peaks[1]));
            t1.getVolumePlugin()->setPan (1.0f);
            peaks = listen();
            expect (peaks[0] < 0.001f, juce::String (peaks[0]));
            expect (peaks[1] > 0.4f, juce::String (peaks[1]));
            t1.getVolumePlugin()->setPan (0.0f);
        }

        beginTest ("Due tracce registrano insieme i due ingressi, in mono");
        {
            player.inputLevels = { 0.5f, 0.25f };
            choose (t1, ids[1], true);
            choose (t2, ids[2], true);

            auto& transport = edit->getTransport();
            transport.setPosition (0_tp);
            auto s1 = sonora::session::getSlot (t1, 0), s2 = sonora::session::getSlot (t2, 0);
            expect (recorder.startSlotRecording (*s1).wasOk());
            expect (recorder.startSlotRecording (*s2).wasOk());
            player.process (0.6, {}, true);
            recorder.stopAllSlotRecordings();
            transport.stop (false, false);
            player.pump (200);

            const auto r1 = read (engine, s1->getClip()), r2 = read (engine, s2->getClip());
            expectEquals (r1.channels, 1);
            expectEquals (r2.channels, 1);
            expectWithinAbsoluteError (r1.peak, 0.5f, 0.01f);
            expectWithinAbsoluteError (r2.peak, 0.25f, 0.01f);
        }

        beginTest ("La cattura retroattiva prende solo l'ingresso scelto");
        {
            namespace cap = sonora::capture;
            cap::Capturer capturer (engine);
            capturer.setEdit (edit.get());
            choose (t1, ids[1], true);
            choose (t2, ids[2], true);

            // Il dispositivo ospitato ha un solo buffer per ingressi e uscite, e la cattura lo
            // vede dopo il motore: col pan tutto a destra i due canali restano distinti
            t2.getVolumePlugin()->setPan (1.0f);
            player.inputLevels = { 0.0f, 0.25f };
            player.process (0.5);
            player.process (0.6, {}, true);
            player.process (0.3);
            expect (! capturer.hasSomethingFor (t1));
            expect (capturer.hasSomethingFor (t2));

            te::Clip* clip = nullptr;
            const auto res = capturer.captureTrack (t2, cap::Destination::session, &recorder, &clip);
            expect (res.wasOk(), res.getErrorMessage());
            const auto r = read (engine, clip);
            expectEquals (r.channels, 1);
            expect (r.peak > 0.2f, juce::String (r.peak));
        }

        beginTest ("Il progetto riaperto ritrova l'ingresso singolo");
        {
            choose (t1, ids[1], true);
            const auto copy = edit->state.createCopy();
            auto reopened = te::Edit::createEdit (te::Edit::Options { engine, copy, te::ProjectItemRef() });
            auto& t = *te::getAudioTracks (*reopened)[0];
            expectEquals (rec::getInput (t), ids[1]);
        }

        edit->getTransport().stop (false, true);
        player.pump();
    }
};

AudioInputTests audioInputTests;
} // namespace
