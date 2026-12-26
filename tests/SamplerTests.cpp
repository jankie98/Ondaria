/*
    Sonora - test dei campioni del Campionatore.

    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include <tracktion_engine/tracktion_engine.h>

#include "session/Chain.h"
#include "session/Sampler.h"
#include "session/Session.h"
#include "session/Tasks.h"

namespace te = tracktion;
using namespace tracktion::literals;

namespace
{

namespace sampler = sonora::sampler;

juce::File writeTone (const juce::File& f)
{
    f.deleteFile();
    f.getParentDirectory().createDirectory();
    juce::WavAudioFormat wav;
    auto stream = std::unique_ptr<juce::OutputStream> (f.createOutputStream().release());
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (44100.0)
                                                                              .withNumChannels (1)
                                                                              .withBitsPerSample (24));
    juce::AudioBuffer<float> buffer (1, 44100);

    for (int i = 0; i < buffer.getNumSamples(); ++i)
        buffer.setSample (0, i, 0.5f * std::sin (juce::MathConstants<float>::twoPi * 220.0f * (float) i / 44100.0f));

    writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
    return f;
}

struct SamplerTests final : public juce::UnitTest
{
    SamplerTests() : UnitTest ("Campionatore", "Sonora") {}

    void runTest() override
    {
        te::Engine engine ("SonoraSamplerTests", std::make_unique<sonora::tasks::HeadlessUIBehaviour>(), nullptr);

        auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("sonora-sampler-test");
        root.deleteRecursively();
        auto dir = root.getChildFile ("Progetto");
        dir.createDirectory();

        auto edit = te::createEmptyEdit (engine, dir.getChildFile ("Campionatore.tracktionedit"));
        edit->ensureNumberOfAudioTracks (1);
        sonora::session::setUpFilePaths (*edit);
        auto& um = edit->getUndoManager();
        auto& track = *te::getAudioTracks (*edit)[0];

        auto inside = writeTone (dir.getChildFile ("Audio").getChildFile ("Dentro.wav"));
        auto outside = writeTone (root.getChildFile ("Libreria").getChildFile ("Fuori.wav"));
        auto broken = root.getChildFile ("Rotto.wav");
        broken.replaceWithText ("non e' audio");

        auto plugin = edit->getPluginCache().createNewPlugin (te::SamplerPlugin::xmlTypeName, {});
        sonora::chain::insert (track, plugin, {});
        auto& s = dynamic_cast<te::SamplerPlugin&> (*plugin);

        auto clip = track.insertMIDIClip ({ 0_tp, 1_tp }, nullptr);
        auto setNote = [&] (int note)
        {
            clip->getSequence().clear (nullptr);
            clip->getSequence().addNote (note, 0_bp, te::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
        };

        auto render = [&]
        {
            auto out = root.getChildFile ("render.wav");
            out.deleteFile();
            s.flushPendingUpdates();
            edit->dispatchPendingUpdatesSynchronously();
            te::Renderer::renderToFile ("Campionatore", out, *edit, { 0_tp, 1_tp }, te::toBitSet (te::getAllTracks (*edit)), true, false, {}, false);
            std::unique_ptr<juce::AudioFormatReader> reader (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (out));

            if (reader == nullptr)
                return 0.0f;

            juce::AudioBuffer<float> b ((int) reader->numChannels, (int) reader->lengthInSamples);
            reader->read (&b, 0, b.getNumSamples(), 0, true, true);
            return b.getMagnitude (0, b.getNumSamples());
        };

        beginTest ("Vuoto tace; con un campione suona su tutta la tastiera");
        {
            setNote (40);
            expectLessThan (render(), 0.001f);

            um.beginNewTransaction();
            const auto r = sampler::add (s, { inside });
            expectEquals (r.added, 1);
            expect (r.unreadable.isEmpty() && ! r.full);

            const auto sounds = sampler::getSounds (s);
            expectEquals ((int) sounds.size(), 1);
            expectEquals (sounds[0].name, juce::String ("Dentro"));
            expect (sounds[0].file == inside);
            expectEquals (sounds[0].lowNote, 0);
            expectEquals (sounds[0].highNote, 127);
            expectEquals (sounds[0].keyNote, 60);
            expectGreaterThan (render(), 0.05f);
        }

        beginTest ("Il file nella cartella del progetto ha un percorso relativo");
        expect (! juce::File::isAbsolutePath (s.state.getChildWithName (te::IDs::SOUND)[te::IDs::source].toString()));

        beginTest ("Col secondo ogni campione ha il suo tasto, e annulla riporta tutto");
        {
            um.beginNewTransaction();
            const auto r = sampler::add (s, { outside, broken });
            expectEquals (r.added, 1);
            expectEquals (r.unreadable.joinIntoString (","), juce::String ("Rotto.wav"));

            auto sounds = sampler::getSounds (s);
            expectEquals ((int) sounds.size(), 2);
            expectEquals (sounds[0].keyNote, 36);
            expectEquals (sounds[0].highNote, 36);
            expectEquals (sounds[1].lowNote, 37);
            expectEquals (sounds[1].highNote, 37);
            expect (sounds[1].playsToEnd);
            expect (sounds[1].file == outside);

            setNote (37);
            expectGreaterThan (render(), 0.05f);
            setNote (40);
            expectLessThan (render(), 0.001f);

            expect (um.undo());
            sounds = sampler::getSounds (s);
            expectEquals ((int) sounds.size(), 1);
            expectEquals (sounds[0].highNote, 127);
            expectGreaterThan (render(), 0.05f);
            expect (um.redo());
            expectEquals ((int) sampler::getSounds (s).size(), 2);
        }

        beginTest ("Sostituire, regolare e togliere");
        {
            um.beginNewTransaction();
            expect (! sampler::replace (s, 0, broken));
            expect (sampler::replace (s, 0, outside));
            sampler::setNotes (s, 0, 50, 48, 52);
            sampler::setGainDb (s, 0, -6.0f);
            sampler::setPlaysToEnd (s, 0, false);

            auto first = sampler::getSounds (s).front();
            expectEquals (first.name, juce::String ("Fuori"));
            expectEquals (first.keyNote, 50);
            expectEquals (first.lowNote, 48);
            expectEquals (first.highNote, 52);
            expectWithinAbsoluteError (first.gainDb, -6.0f, 0.01f);
            expect (! first.playsToEnd);

            setNote (52);
            expectGreaterThan (render(), 0.02f);

            sampler::remove (s, 0);
            auto left = sampler::getSounds (s);
            expectEquals ((int) left.size(), 1);
            expectEquals (left[0].keyNote, 37);
        }

        beginTest ("Oltre il limite del motore si ferma e lo dice");
        {
            um.beginNewTransaction();
            juce::Array<juce::File> many;
            many.insertMultiple (0, inside, sampler::maxSounds);
            const auto r = sampler::add (s, many);
            expect (r.full);
            expectEquals (r.added, sampler::maxSounds - 1);
            expect (um.undo());
        }

        beginTest ("Salvataggio e riapertura");
        {
            te::EditFileOperations (*edit).save (true, true, false);
            auto reloaded = sonora::session::loadEdit (engine, te::EditFileOperations (*edit).getEditFile());
            auto p = te::getAudioTracks (*reloaded)[0]->pluginList.findFirstPluginOfType<te::SamplerPlugin>();
            expect (p != nullptr);

            if (p != nullptr)
            {
                const auto sounds = sampler::getSounds (*p);
                expectEquals ((int) sounds.size(), 1);
                expect (! sounds.empty() && sounds[0].file == outside);
            }
        }

        plugin = nullptr;
    }
};

static SamplerTests samplerTests;

} // namespace
