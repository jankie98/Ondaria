/*
    Sonora - test degli ingressi audio singoli: elenco, ascolto, registrazione, cattura.

    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include <tracktion_engine/tracktion_engine.h>

#include "session/AudioCards.h"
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

    static juce::StringArray channelNames (int num)
    {
        juce::StringArray names;

        for (int i = 0; i < num; ++i)
            names.add ("channel " + juce::String (i + 1));

        return names;
    }

    static juce::String describe (int channels, bool isInput)      { return describe (channelNames (channels), isInput); }

    static juce::String describe (const juce::StringArray& names, bool isInput)
    {
        std::vector<te::WaveDeviceDescription> list;
        sonora::recording::describeAudioDevice (list, names, isInput);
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

    /** I nodi JACK di una UMC404HD con PipeWire, profilo HiFi, come li elenca jack_lsp. */
    static std::vector<sonora::audiocards::Endpoint> pipeWireNodes()
    {
        const juce::StringArray monitors { "monitor_AUX0", "monitor_AUX1", "monitor_AUX2", "monitor_AUX3" }, stereoMonitors { "monitor_FL", "monitor_FR" };
        const juce::StringArray stereo { "playback_FL", "playback_FR" };
        juce::StringArray raw { "capture_AUX0", "capture_AUX1", "capture_AUX2", "capture_AUX3" };
        raw.addArray (monitors);

        return { { "UMC404HD 192k Input 1", { "capture_MONO" }, {} },
                 { "UMC404HD 192k Input 2", { "capture_MONO" }, {} },
                 { "UMC404HD 192k 0", raw, { "playback_AUX0", "playback_AUX1", "playback_AUX2", "playback_AUX3" } },
                 { "UMC404HD 192k Line A", stereoMonitors, stereo },
                 { "UMC404HD 192k Line B", stereoMonitors, stereo },
                 { "Split UMC404HD 192k Input 1", monitors, { "input_AUX0", "input_AUX1" } },
                 { "Split UMC404HD 192k Line A", { "output_AUX0", "output_AUX1" }, {} },
                 { "Casse XPS (equalizzate)", stereoMonitors, stereo },
                 { "Microfono 2", { "capture_FL", "capture_FR" }, {} },
                 { "Firefox", { "output_FL", "output_FR" }, {} } };
    }

    static juce::String join (const std::vector<sonora::audiocards::Choice>& list)
    {
        juce::StringArray s;

        for (auto& c : list)
            s.add (c.label + "=" + c.device);

        return s.joinIntoString (", ");
    }

    void testCards()
    {
        beginTest ("Schede: con PipeWire la UMC404HD e' una sola, con tutti i canali");
        auto nodes = pipeWireNodes();
        auto cards = sonora::audiocards::group (nodes);
        expectEquals (join (cards.inputs), juce::String ("UMC404HD 192k=UMC404HD 192k 0, Microfono 2=Microfono 2"));
        expectEquals (join (cards.outputs), juce::String ("UMC404HD 192k=UMC404HD 192k 0, Casse XPS (equalizzate)=Casse XPS (equalizzate)"));

        beginTest ("Schede: senza il nodo intero restano i pezzi");
        nodes.erase (nodes.begin() + 2);
        cards = sonora::audiocards::group (nodes);
        expectEquals (join (cards.inputs), juce::String ("UMC404HD 192k Input 1=UMC404HD 192k Input 1, UMC404HD 192k Input 2=UMC404HD 192k Input 2, Microfono 2=Microfono 2"));

        beginTest ("Schede: un server JACK classico");
        cards = sonora::audiocards::group ({ { "system", { "capture_1", "capture_2" }, { "playback_1", "playback_2" } } });
        expectEquals (join (cards.inputs) + "; " + join (cards.outputs), juce::String ("system=system; system=system"));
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

        beginTest ("Elenco: niente monitor di PipeWire, e due canali dai dispositivi virtuali di ALSA");
        {
            expectEquals (describe ({ "capture_AUX0", "capture_AUX1", "capture_AUX2", "capture_AUX3", "monitor_AUX0", "monitor_AUX1" }, true),
                          juce::String ("1+2 1 2 3+4 3 4"));
            expectEquals (describe ({ "monitor_FL", "monitor_FR" }, true), juce::String());
            expectEquals (describe (128, true), juce::String ("1+2 1 2"));
            expectEquals (describe (128, false), juce::String ("1+2"));
            expectEquals (describe (64, false).upToFirstOccurrenceOf (" ", false, false), juce::String ("1+2"));
        }

        beginTest ("Elenco: cambiando scheda gli ingressi di quella di prima non restano");
        {
            std::vector<te::WaveDeviceDescription> list;
            rec::describeAudioDevice (list, channelNames (128), true);
            rec::describeAudioDevice (list, { "capture_MONO" }, true);
            expectEquals ((int) list.size(), 1);
        }

        testCards();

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

        auto menu = [&edit]
        {
            juce::StringArray s;

            for (auto& c : rec::getInputChoices (*edit))
                if (rec::isAudioInputID (c.id))
                    s.add (c.name + " " + c.id);

            return s.joinIntoString (", ");
        };

        const auto savedLayout = rec::AudioLayout::load (engine);
        const juce::StringArray ids { "audio:#1+2", "audio:#1", "audio:#2" };

        beginTest ("Il menu offre una voce per ingresso, e la coppia solo se e' unita");
        {
            auto layout = savedLayout;
            layout.setStereo (0, false);
            layout.setInputOn (0, true);
            layout.setInputOn (1, true);
            layout.setInputName (0, false, "Chitarra");
            layout.setInputName (1, false, {});
            layout.save (engine);
            expectEquals (menu(), juce::String ("Chitarra audio:#1, Ingresso 2 audio:#2"));

            layout.setInputOn (1, false);
            layout.save (engine);
            expectEquals (menu(), juce::String ("Chitarra audio:#1"));

            layout.setStereo (0, true);
            layout.setInputName (0, true, "Tastiera");
            layout.save (engine);
            expectEquals (menu(), juce::String ("Tastiera audio:#1+2"));

            layout.setStereo (0, false);
            layout.setInputOn (1, true);
            layout.save (engine);
        }

        beginTest ("I progetti salvati con il nome della porta ritrovano il loro ingresso");
        {
            auto pair = rec::findAudioInput (engine, "audio:" + oldPairName);
            expect (pair != nullptr && rec::getAudioInputID (*pair) == ids[0]);
            expect (rec::findAudioInput (engine, "audio:non esiste") == nullptr);
            expect (rec::findAudioInput (engine, "audio:#3") == nullptr);

            for (auto& id : ids)
            {
                auto d = rec::findAudioInput (engine, id);
                expect (d != nullptr && rec::getAudioInputID (*d) == id, id);
            }
        }

        beginTest ("Una traccia non puo' ascoltare se stessa, nemmeno passando da un'altra");
        {
            expect (! rec::canListenTo (t1, t1));
            expect (rec::canListenTo (t1, t2));
            rec::setInputToOutputOf (t2, t1);
            expect (! rec::canListenTo (t1, t2));
            rec::setInput (t2, {});
        }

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

        savedLayout.save (engine);
        edit->getTransport().stop (false, true);
        player.pump();
    }
};

AudioInputTests audioInputTests;
} // namespace
