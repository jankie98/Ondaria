/*
    Sonora - test del sidechain del compressore.

    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include <tracktion_engine/tracktion_engine.h>

#include "session/Chain.h"
#include "session/Freeze.h"
#include "session/Racks.h"
#include "session/Session.h"
#include "session/Sidechain.h"
#include "session/Tasks.h"
#include "HostedPlayer.h"

namespace te = tracktion;
using namespace tracktion::literals;

namespace
{

namespace sidechain = sonora::sidechain;
namespace racks = sonora::racks;
namespace chain = sonora::chain;

/** Un seno, muto fuori dall'intervallo in secondi. */
juce::File writeTone (const juce::File& f, float level, float hz, double from, double to)
{
    f.deleteFile();
    juce::WavAudioFormat wav;
    auto stream = std::unique_ptr<juce::OutputStream> (f.createOutputStream().release());
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (44100.0)
                                                                              .withNumChannels (2)
                                                                              .withBitsPerSample (24));
    juce::AudioBuffer<float> buffer (2, 2 * 44100);
    buffer.clear();

    for (int i = (int) (from * 44100.0); i < (int) (to * 44100.0); ++i)
        for (int ch = 0; ch < 2; ++ch)
            buffer.setSample (ch, i, level * std::sin (juce::MathConstants<float>::twoPi * hz * (float) i / 44100.0f));

    writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
    return f;
}

struct SidechainTests final : public juce::UnitTest
{
    SidechainTests() : UnitTest ("Sidechain", "Sonora") {}

    void runTest() override
    {
        te::Engine engine ("SonoraSidechainTests", std::make_unique<sonora::tasks::HeadlessUIBehaviour>(), nullptr);

        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("sonora-sidechain-test");
        dir.deleteRecursively();
        dir.createDirectory();

        auto edit = te::createEmptyEdit (engine, dir.getChildFile ("Sidechain.tracktionedit"));
        edit->ensureNumberOfAudioTracks (3);
        sonora::session::ensureGrid (*edit);
        sonora::session::setUpFilePaths (*edit);
        auto& um = edit->getUndoManager();

        auto tracks = te::getAudioTracks (*edit);
        auto& bass = *tracks[0];
        auto& kick = *tracks[1];
        auto& other = *tracks[2];
        kick.setName ("Cassa");

        // La cassa suona solo nel secondo secondo. Acuta, cosi' il livello misurato dal compressore sta fermo
        bass.insertWaveClip ("basso", writeTone (dir.getChildFile ("basso.wav"), 0.1f, 220.0f, 0.0, 2.0), { { 0_tp, 2_tp } }, false);
        kick.insertWaveClip ("cassa", writeTone (dir.getChildFile ("cassa.wav"), 0.9f, 3000.0f, 1.0, 2.0), { { 0_tp, 2_tp } }, false);

        auto addCompressor = [&] (te::AudioTrack& t)
        {
            auto p = edit->getPluginCache().createNewPlugin (te::CompressorPlugin::xmlTypeName, {});
            chain::insert (t, p, {});
            auto c = dynamic_cast<te::CompressorPlugin*> (p.get());
            // Soglia sopra il basso e sotto la cassa
            c->thresholdGain.setParameter (0.2f, juce::sendNotification);
            c->ratio.setParameter (0.0f, juce::sendNotification);
            c->attackMs.setParameter (1.0f, juce::sendNotification);
            return te::Plugin::Ptr (p);
        };

        auto comp = addCompressor (bass);

        // Quanto si abbassa il basso mentre suona la cassa: 1 = per niente
        auto ducking = [&]
        {
            auto out = dir.getChildFile ("render.wav");
            out.deleteFile();
            edit->dispatchPendingUpdatesSynchronously();

            te::RenderSpecification spec;
            spec.format = te::RenderFormat::wav;
            spec.destination = out;
            spec.sampleRate = 44100.0;
            spec.bitDepth = 24;
            spec.time = te::TimeRange (0_tp, 2_tp);
            spec.tracks.add (bass.itemID);
            spec.includeSourceTracks = true;
            auto job = te::createRenderJob (*edit, spec);
            expect (job.has_value());

            if (! job)
                return -1.0f;

            // Come fa la coda di export: le sorgenti restano mute
            const bool wasMuted = kick.isMuted (false);
            kick.setMute (true);
            te::Renderer::renderToFile ("Sidechain", job->params);
            kick.setMute (wasMuted);

            std::unique_ptr<juce::AudioFormatReader> reader (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (out));
            expect (reader != nullptr);

            if (reader == nullptr)
                return -1.0f;

            auto peak = [&] (double from)
            {
                juce::AudioBuffer<float> b (2, (int) (0.4 * reader->sampleRate));
                reader->read (&b, 0, b.getNumSamples(), (juce::int64) (from * reader->sampleRate), true, true);
                return b.getMagnitude (0, b.getNumSamples());
            };

            expectGreaterThan (peak (0.3), 0.01f);
            return peak (1.4) / peak (0.3);
        };

        beginTest ("Senza sorgente ascolta la sua traccia");
        {
            expect (sidechain::isSupported (*comp));
            expect (sidechain::getSource (*comp) == nullptr);
            expectWithinAbsoluteError (ducking(), 1.0f, 0.02f);
        }

        beginTest ("Con la cassa il basso si abbassa quando lei suona");
        {
            um.beginNewTransaction();
            sidechain::setSource (*comp, &kick);
            expect (sidechain::getSource (*comp) == &kick);
            const auto amount = ducking();
            expect (amount > 0.0f && amount < 0.6f, "rapporto " + juce::String (amount));
        }

        beginTest ("Dal vivo, anche con la cassa muta");
        {
            sonora::test::HostedPlayer player (engine);
            auto& transport = edit->getTransport();
            kick.setMute (true);
            transport.ensureContextAllocated();
            player.pump();
            transport.setPosition (0_tp);
            player.process (0.1);
            transport.play (false);

            auto play = [&] (int tenths)
            {
                player.outputPeak = 0.0f;

                for (int i = 0; i < tenths; ++i)
                {
                    player.process (0.1);
                    player.pump (10);
                }

                return player.outputPeak;
            };

            play (3);
            const auto before = play (5);
            play (5);
            const auto during = play (4);
            transport.stop (false, false);
            transport.freePlaybackContext();
            kick.setMute (false);

            expectGreaterThan (before, 0.01f);
            expect (during < 0.6f * before, juce::String (during) + " contro " + juce::String (before));
        }

        beginTest ("Annulla e ripeti");
        {
            expect (um.undo());
            expect (sidechain::getSource (*comp) == nullptr);
            expectWithinAbsoluteError (ducking(), 1.0f, 0.02f);
            expect (um.redo());
            expect (sidechain::getSource (*comp) == &kick);
            expectLessThan (ducking(), 0.6f);
        }

        beginTest ("Non si possono fare giri tra le tracce");
        {
            auto back = addCompressor (kick);
            auto sources = sidechain::getAvailableSources (*back);
            expectEquals ((int) sources.size(), 1);
            expect (! sources.empty() && sources.front() == &other);
            sidechain::setSource (*back, &bass);
            expect (sidechain::getSource (*back) == nullptr);

            // Nemmeno passando dalla terza
            sidechain::setSource (*back, &other);
            auto third = addCompressor (other);
            expect (sidechain::getAvailableSources (*third).empty());
            back->deleteFromParent();
            expectEquals ((int) sidechain::getAvailableSources (*third).size(), 2);
            third->deleteFromParent();

            auto ret = chain::addReturn (*edit, chain::ReturnKind::empty);
            expectEquals ((int) sidechain::getAvailableSources (*comp).size(), 2);
            sonora::session::deleteTrack (*ret);
        }

        beginTest ("Una traccia che segue un'altra non si congela");
        {
            juce::String why;
            expect (! sonora::freeze::canFreeze (bass, &why));
            expect (why.contains ("Cassa"));
            comp->setEnabled (false);
            expect (sonora::freeze::canFreeze (bass));
            comp->setEnabled (true);
        }

        beginTest ("Salvataggio e riapertura");
        {
            te::EditFileOperations (*edit).save (true, true, false);
            auto reloaded = sonora::session::loadEdit (engine, te::EditFileOperations (*edit).getEditFile());
            auto t = te::getAudioTracks (*reloaded);
            auto p = t[0]->pluginList.findFirstPluginOfType<te::CompressorPlugin>();
            expect (p != nullptr && sidechain::getSource (*p) == t[1]);
        }

        beginTest ("Spostato sulla traccia che lo comanda, o in un rack, torna ad ascoltare la sua");
        {
            um.beginNewTransaction();
            expect (chain::move (kick, *comp, {}));
            expect (sidechain::getSource (*comp) == nullptr);
            expect (! comp->getSidechainSourceID().isValid());
            expect (um.undo());

            comp = bass.pluginList.findFirstPluginOfType<te::CompressorPlugin>();
            expect (comp != nullptr && sidechain::getSource (*comp) == &kick);

            um.beginNewTransaction();
            te::Plugin::Array devices;
            devices.add (comp);
            auto rack = racks::group (bass, devices);
            devices.clear();
            expect (rack != nullptr);
            expect (! sidechain::isSupported (*comp));
            expect (! comp->getSidechainSourceID().isValid());
            rack = nullptr;
            expect (um.undo());
            comp = bass.pluginList.findFirstPluginOfType<te::CompressorPlugin>();
            expect (comp != nullptr && sidechain::getSource (*comp) == &kick);
        }

        beginTest ("Eliminata la sorgente, ascolta la sua traccia; annulla la riporta");
        {
            sonora::session::deleteTrack (kick);
            expect (! comp->getSidechainSourceID().isValid());
            expect (um.undo());
            auto source = sidechain::getSource (*comp);
            expect (source != nullptr && source->getName() == "Cassa");
        }

        comp = nullptr;
    }
};

static SidechainTests sidechainTests;

} // namespace
