/*
    Sonora - test della catena di device e delle mandate.

    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include <tracktion_engine/tracktion_engine.h>

#include "session/Chain.h"
#include "session/ParameterEdit.h"
#include "session/Racks.h"
#include "session/Session.h"
#include "session/Tasks.h"
#include "devices/AmpDevices.h"
#include "devices/GuitarDevices.h"

namespace te = tracktion;
using namespace tracktion::literals;

namespace
{

namespace chain = sonora::chain;
namespace racks = sonora::racks;
namespace session = sonora::session;

juce::File writeSine (const juce::File& f)
{
    juce::WavAudioFormat wav;
    auto stream = std::unique_ptr<juce::OutputStream> (f.createOutputStream().release());
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (44100.0)
                                                                              .withNumChannels (2)
                                                                              .withBitsPerSample (24));
    juce::AudioBuffer<float> buffer (2, 88200);

    for (int i = 0; i < buffer.getNumSamples(); ++i)
        for (int ch = 0; ch < 2; ++ch)
            buffer.setSample (ch, i, 0.25f * std::sin (juce::MathConstants<float>::twoPi * 220.0f * (float) i / 44100.0f));

    writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
    return f;
}

struct ChainTests final : public juce::UnitTest
{
    ChainTests() : UnitTest ("Catena", "Sonora") {}

    void runTest() override
    {
        te::Engine engine ("SonoraChainTests", std::make_unique<sonora::tasks::HeadlessUIBehaviour>(), nullptr);
        sonora::devices::registerAll (engine);

        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("sonora-chain-test");
        dir.deleteRecursively();
        dir.createDirectory();

        auto edit = te::createEmptyEdit (engine, dir.getChildFile ("Catena.tracktionedit"));
        edit->ensureNumberOfAudioTracks (2);
        session::ensureGrid (*edit);
        session::setUpFilePaths (*edit);
        auto& um = edit->getUndoManager();
        auto& track = *te::getAudioTracks (*edit)[0];
        auto& other = *te::getAudioTracks (*edit)[1];

        auto create = [&] (const char* type) { return edit->getPluginCache().createNewPlugin (type, {}); };

        // I tipi dei device, in ordine: "eq comp rack"
        auto order = [] (const te::Plugin::Array& list)
        {
            juce::StringArray s;

            for (auto p : list)
                s.add (racks::isRack (*p) ? "rack" : p->getPluginType());

            return s.joinIntoString (" ");
        };

        const juce::String eq (te::EqualiserPlugin::xmlTypeName), comp (te::CompressorPlugin::xmlTypeName),
                           reverb (te::ReverbPlugin::xmlTypeName);

        beginTest ("Inserire in un punto della catena");
        {
            um.beginNewTransaction();
            expect (chain::insert (track, create (te::EqualiserPlugin::xmlTypeName), {}));
            expect (chain::insert (track, create (te::ReverbPlugin::xmlTypeName), {}));
            expect (chain::insert (track, create (te::CompressorPlugin::xmlTypeName), { nullptr, 0, 1 }));
            expectEquals (order (chain::getDevices (track)), eq + " " + comp + " " + reverb);

            // Sempre prima del fader
            expect (track.pluginList.indexOf (track.getVolumePlugin()) > track.pluginList.indexOf (chain::getDevices (track).getLast().get()));
        }

        beginTest ("Spostare sulla traccia, con annulla");
        {
            auto device = [&] (int i) { return chain::getDevices (track)[i]; };

            um.beginNewTransaction();
            expect (chain::move (track, *device (0), { nullptr, 0, 3 }), "in fondo");
            expectEquals (order (chain::getDevices (track)), comp + " " + reverb + " " + eq);

            expect (um.undo());
            expectEquals (order (chain::getDevices (track)), eq + " " + comp + " " + reverb);

            um.beginNewTransaction();
            expect (chain::move (track, *device (2), { nullptr, 0, 0 }), "in cima");
            expectEquals (order (chain::getDevices (track)), reverb + " " + eq + " " + comp);
            expect (um.undo());

            um.beginNewTransaction();
            expect (chain::move (track, *device (0), { nullptr, 0, 2 }), "fra gli altri due");
            expectEquals (order (chain::getDevices (track)), comp + " " + eq + " " + reverb);
            expect (um.undo());

            expect (! chain::move (track, *device (1), { nullptr, 0, 1 }), "subito prima di se stesso");
            expect (! chain::move (track, *device (1), { nullptr, 0, 2 }), "subito dopo se stesso");
            expect (! chain::move (track, *device (2), {}), "gia' in fondo");
            expect (! chain::move (track, *track.getVolumePlugin(), { nullptr, 0, 0 }), "il fader non si sposta");
        }

        beginTest ("Spostare su un'altra traccia");
        {
            um.beginNewTransaction();
            te::Plugin::Ptr p = chain::getDevices (track)[1];
            p->setEnabled (false);
            expect (chain::move (other, *p, {}));
            expectEquals (order (chain::getDevices (track)), eq + " " + reverb);
            expectEquals (order (chain::getDevices (other)), comp);
            expect (! chain::getDevices (other)[0]->isEnabled(), "le impostazioni restano");
            expect (um.undo());
            expectEquals (order (chain::getDevices (track)), eq + " " + comp + " " + reverb);
            expect (chain::getDevices (other).isEmpty());
        }

        beginTest ("Dentro e fuori da un rack");
        {
            um.beginNewTransaction();
            auto instance = racks::createRack (track, 0);
            auto rack = racks::getRackType (*instance);
            racks::addChain (*rack);

            um.beginNewTransaction();
            expect (chain::move (track, *chain::getDevices (track)[1], { rack, 1, 0 }));
            expect (chain::move (track, *chain::getDevices (track)[1], { rack, 1, 0 }));
            expectEquals (order (chain::getDevices (track)), "rack " + reverb);
            expectEquals (order (racks::getChainPlugins (*rack, 1)), comp + " " + eq);

            um.beginNewTransaction();
            expect (chain::move (track, *racks::getChainPlugins (*rack, 1)[0], { rack, 1, 2 }), "dentro la catena");
            expectEquals (order (racks::getChainPlugins (*rack, 1)), eq + " " + comp);
            expect (chain::move (track, *racks::getChainPlugins (*rack, 1)[0], { rack, 0, -1 }), "su un'altra catena");
            expectEquals (order (racks::getChainPlugins (*rack, 0)), eq);
            expectEquals (order (racks::getChainPlugins (*rack, 1)), comp);

            auto params = racks::getChainPlugins (*rack, 0)[0]->getAutomatableParameters();
            expect (racks::map (*rack, 0, *params[0]));

            um.beginNewTransaction();
            expect (chain::move (track, *racks::getChainPlugins (*rack, 0)[0], {}), "fuori dal rack");
            expectEquals (order (chain::getDevices (track)), "rack " + reverb + " " + eq);
            expect (racks::getChainPlugins (*rack, 0).isEmpty());
            expect (racks::getMappings (*rack, 0).empty(), "la macro lascia il device");

            expect (um.undo());
            expectEquals (order (chain::getDevices (track)), "rack " + reverb);
            expectEquals (order (racks::getChainPlugins (*rack, 0)), eq);
            expectEquals ((int) racks::getMappings (*rack, 0).size(), 1);

            expect (! chain::move (track, *instance, { rack, 0, 0 }), "un rack non entra in un rack");
        }

        for (auto p : chain::getDevices (track))
            p->deleteFromParent();

        track.insertWaveClip ("seno", writeSine (dir.getChildFile ("seno.wav")), { { 0_tp, 2_tp } }, false);

        auto render = [&]
        {
            auto out = dir.getNonexistentChildFile ("render", ".wav");
            edit->dispatchPendingUpdatesSynchronously();
            te::Renderer::renderToFile ("Catena", out, *edit, { 0_tp, 2_tp }, te::toBitSet (te::getAllTracks (*edit)), true, false, {}, false);
            std::unique_ptr<juce::AudioFormatReader> reader (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (out));

            if (reader == nullptr)
                return -1.0f;

            juce::AudioBuffer<float> b ((int) reader->numChannels, (int) reader->sampleRate);
            reader->read (&b, 0, b.getNumSamples(), (juce::int64) (0.5 * reader->sampleRate), true, true);
            return b.getMagnitude (0, b.getNumSamples());
        };

        beginTest ("Ritorni e mandate");
        {
            const float dry = render();
            um.beginNewTransaction();
            auto room = chain::addReturn (*edit, chain::ReturnKind::reverb);
            auto echo = chain::addReturn (*edit, chain::ReturnKind::delay);
            auto flat = chain::addReturn (*edit, chain::ReturnKind::empty);
            expect (room != nullptr && echo != nullptr && flat != nullptr);

            if (room == nullptr || echo == nullptr || flat == nullptr)
                return;

            expectEquals (*session::getReturnBus (*room), 0);
            expectEquals (*session::getReturnBus (*echo), 1);
            expectEquals (*session::getReturnBus (*flat), 2);
            expectEquals ((int) chain::getReturnTracks (*edit).size(), 3);
            expect (room->isSoloIsolate (false));

            auto delay = echo->pluginList.findFirstPluginOfType<sonora::devices::EchoDevice>();
            expect (delay != nullptr && juce::approximatelyEqual (delay->mix.getCurrentExplicitValue(), 100.0f), "solo ripetizioni, niente segnale diretto");
            expect (! chain::canSend (*room));

            // La traccia nuova va prima dei ritorni
            auto added = session::addTrack (*edit);
            expectEquals (te::getAudioTracks (*edit).indexOf (added), 2);
            session::deleteTrack (*added);

            um.beginNewTransaction();
            expectEquals (chain::getSendDb (track, 2), chain::silentSendDb);
            chain::setSendDb (track, 2, -100.0f);
            expect (chain::getSend (track, 2) == nullptr, "una mandata chiusa non si crea");
            expectWithinAbsoluteError (render(), dry, 0.001f);

            chain::setSendDb (track, 2, 0.0f);
            expectWithinAbsoluteError (chain::getSendDb (track, 2), 0.0f, 0.05f);
            expect (chain::getDevices (track).isEmpty(), "la mandata non e' un device");

            // Il ritorno vuoto passa il segnale uguale: insieme fanno sei dB in piu', a meno del suo fader
            const float both = render();
            expect (both > dry * 1.5f, "dry " + juce::String (dry) + ", con la mandata " + juce::String (both));

            // Dopo il fader: abbassando la traccia si abbassa anche la mandata
            const float before = track.getVolumePlugin()->getVolumeDb();
            track.getVolumePlugin()->setVolumeDb (before - 20.0f);
            expectWithinAbsoluteError (render(), both * 0.1f, both * 0.02f);
            track.getVolumePlugin()->setVolumeDb (before);

            chain::setSendDb (track, 2, chain::silentSendDb);
            expectWithinAbsoluteError (render(), dry, 0.001f);
        }

        beginTest ("Annulla una mandata, elimina un ritorno");
        {
            um.beginNewTransaction();
            chain::setSendDb (other, 1, -100.0f);
            chain::setSendDb (other, 1, -12.0f);
            expectWithinAbsoluteError (chain::getSendDb (other, 1), -12.0f, 0.05f);
            expect (um.undo());
            expect (chain::getSend (other, 1) == nullptr);
            expect (um.redo());

            auto send = chain::getSend (other, 1);
            expect (send != nullptr);

            if (send == nullptr)
                return;

            um.beginNewTransaction();
            const float start = send->gain->getCurrentExplicitValue();
            chain::setSendDb (other, 1, -3.0f);
            sonora::parameters::recordChange (*send->gain, start);
            expect (um.undo());
            expectWithinAbsoluteError (chain::getSendDb (other, 1), -12.0f, 0.05f);

            session::deleteTrack (*chain::getReturnTracks (*edit)[1]);
            expect (chain::getSend (other, 1) == nullptr);
            expect (um.undo());
            expect (chain::getSend (other, 1) != nullptr);
            expectEquals ((int) chain::getReturnTracks (*edit).size(), 3);

            um.beginNewTransaction();
            session::deleteTrack (*chain::getReturnTracks (*edit)[1]);
            auto again = chain::addReturn (*edit, chain::ReturnKind::empty);
            expect (again != nullptr && *session::getReturnBus (*again) == 1, "riusa il bus libero");
        }

        um.clearUndoHistory();
        edit = nullptr;
        dir.deleteRecursively();
    }
};

static ChainTests chainTests;

} // namespace
