/*
    Sonora - test della logica dell'arrangement.
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include <tracktion_engine/tracktion_engine.h>

#include "session/Arrangement.h"
#include "session/Session.h"
#include "session/Tasks.h"

namespace te = tracktion;
using namespace tracktion::literals;

namespace
{

struct ArrangementTests final : public juce::UnitTest
{
    ArrangementTests() : UnitTest ("Arrangement", "Sonora") {}

    void runTest() override
    {
        namespace arr = sonora::arrangement;
        te::Engine engine ("SonoraArrangementTests", std::make_unique<sonora::tasks::HeadlessUIBehaviour>(), nullptr);
        auto edit = te::createEmptyEdit (engine, juce::File::createTempFile (".tracktionedit"));
        edit->ensureNumberOfAudioTracks (2);
        sonora::session::ensureGrid (*edit);
        sonora::session::setUpFilePaths (*edit);
        auto& um = edit->getUndoManager();
        auto tracks = te::getAudioTracks (*edit);
        auto& t1 = *tracks[0];
        auto& t2 = *tracks[1];

        beginTest ("Nuova clip MIDI sulla linea del tempo, separata dagli slot");
        {
            um.beginNewTransaction();
            auto c = arr::createMidiClip (t1, 8_bp, 2);
            expect (c != nullptr);
            expectWithinAbsoluteError (c->getStartBeat().inBeats(), 8.0, 1.0e-6);
            expectWithinAbsoluteError ((c->getEndBeat() - c->getStartBeat()).inBeats(), 8.0, 1.0e-6);
            expectEquals (arr::getClips (t1).size(), 1);
            expect (sonora::session::getSlot (t1, 0)->getClip() == nullptr);

            expect (arr::createMidiClip (t1, te::BeatPosition::fromBeats (-3.0), 1)->getStartBeat() == 0_bp);
            expectEquals (arr::getClips (t1).size(), 2);
        }

        beginTest ("Spostare tra le tracce e ridimensionare");
        {
            auto c = arr::getClips (t1).getFirst();

            if (c->getStartBeat() != 8_bp)
                c = arr::getClips (t1)[1];

            um.beginNewTransaction();
            arr::moveClip (*c, 16_bp, &t2);
            expectEquals (arr::getClips (t2).size(), 1);
            expectEquals (arr::getClips (t1).size(), 1);

            auto moved = arr::getClips (t2).getFirst();
            expectWithinAbsoluteError (moved->getStartBeat().inBeats(), 16.0, 1.0e-6);

            arr::resizeClip (*moved, 2_bd, 1_bd);
            expectWithinAbsoluteError ((moved->getEndBeat() - moved->getStartBeat()).inBeats(), 2.0, 1.0e-6);

            arr::resizeClip (*moved, 0_bd, 1_bd);
            expectWithinAbsoluteError ((moved->getEndBeat() - moved->getStartBeat()).inBeats(), 1.0, 1.0e-6);

            um.beginNewTransaction();
            edit->undo();
            expectEquals (arr::getClips (t1).size(), 2);
            expectEquals (arr::getClips (t2).size(), 0);
        }

        beginTest ("Duplicare ed eliminare");
        {
            auto c = arr::getClips (t1).getLast();
            um.beginNewTransaction();
            auto copy = arr::duplicateClip (*c);
            expect (copy != nullptr);
            expect (copy->itemID != c->itemID);
            expectWithinAbsoluteError (copy->getStartBeat().inBeats(), c->getEndBeat().inBeats(), 1.0e-6);
            expectEquals (arr::getClips (t1).size(), 3);

            um.beginNewTransaction();
            arr::deleteClip (*copy);
            expectEquals (arr::getClips (t1).size(), 2);
        }

        beginTest ("Fine del contenuto");
        {
            expectWithinAbsoluteError (arr::getEndOfContent (*edit, 1).inBeats(), 16.0, 1.0e-6);
            expectWithinAbsoluteError (arr::getEndOfContent (*edit, 16).inBeats(), 64.0, 1.0e-6);
        }

        beginTest ("Torna all'arrangement");
        {
            t1.playSlotClips = true;
            expect (arr::isAnyTrackPlayingSession (*edit));
            arr::backToArrangement (*edit);
            expect (! arr::isAnyTrackPlayingSession (*edit));
        }

        beginTest ("Import di un file MIDI nella linea del tempo");
        {
            juce::MidiMessageSequence seq;
            seq.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 0.0);
            seq.addEvent (juce::MidiMessage::noteOff (1, 64), 960.0);
            seq.updateMatchedPairs();
            juce::MidiFile mf;
            mf.setTicksPerQuarterNote (480);
            mf.addTrack (seq);
            juce::TemporaryFile tmp (".mid");
            {
                juce::FileOutputStream out (tmp.getFile());
                mf.writeTo (out);
            }

            um.beginNewTransaction();
            auto c = arr::createClipFromFile (t2, 4_bp, tmp.getFile());
            expect (c != nullptr);

            if (c != nullptr)
                expectWithinAbsoluteError (c->getStartBeat().inBeats(), 4.0, 1.0e-6);
        }

        beginTest ("Griglia adattiva allo zoom");
        {
            // Zoom normale (24 px per beat): un beat; ingrandendo si infittisce
            expectEquals (arr::adaptiveGridBeats (24.0, 4.0), 1.0);
            expectEquals (arr::adaptiveGridBeats (60.0, 4.0), 0.25);
            expectEquals (arr::adaptiveGridBeats (400.0, 4.0), 0.125);
            // Allontanando: battute intere, poi gruppi di battute
            expectEquals (arr::adaptiveGridBeats (6.0, 4.0), 4.0);
            expectEquals (arr::adaptiveGridBeats (2.0, 4.0), 8.0);
            expectEquals (arr::adaptiveGridBeats (2.0, 3.0), 12.0);

            expectEquals (arr::gridName (0.25, 4.0), juce::String ("1/16"));
            expectEquals (arr::gridName (1.0, 4.0), juce::String ("1/4"));
            expectEquals (arr::gridName (4.0, 4.0), juce::String ("1 battuta"));
            expectEquals (arr::gridName (16.0, 4.0), juce::String ("4 battute"));
        }

        const auto clear = [&]
        {
            for (auto t : tracks)
                for (auto c : arr::getClips (*t))
                    c->removeFromParent();
        };

        const auto near = [this] (te::BeatPosition p, double beats) { expectWithinAbsoluteError (p.inBeats(), beats, 1.0e-4); };

        beginTest ("Accorciare dall'inizio non sposta le note");
        {
            clear();
            um.beginNewTransaction();
            auto c = arr::createMidiClip (t1, 8_bp, 2);
            c->getSequence().addNote (60, 2_bp, 1_bd, 100, 0, &um);

            arr::trimClipStart (*c, 9_bp, 1_bd);
            near (c->getStartBeat(), 9.0);
            near (c->getEndBeat(), 16.0);
            expectWithinAbsoluteError (c->getOffsetInBeats().inBeats(), 1.0, 1.0e-4);

            // Oltre l'inizio originale: spazio vuoto, la nota suona sempre al beat 10
            arr::trimClipStart (*c, 4_bp, 1_bd);
            near (c->getStartBeat(), 4.0);
            near (c->getEndBeat(), 16.0);
            const auto note = c->getSequence().getNotes().getFirst();
            near (c->getStartBeat() + (note->getStartBeat() - te::toPosition (c->getOffsetInBeats())), 10.0);

            arr::trimClipStart (*c, 40_bp, 1_bd);
            near (c->getStartBeat(), 15.0);
        }

        beginTest ("Dividere alla testina");
        {
            clear();
            um.beginNewTransaction();
            auto a = arr::createMidiClip (t1, 0_bp, 2);
            auto b = arr::createMidiClip (t2, 8_bp, 1);
            a->getSequence().addNote (60, 5_bp, 1_bd, 100, 0, &um);

            um.beginNewTransaction();
            const auto right = arr::splitClips ({ a, b }, 4_bp);
            expectEquals (right.size(), 1);
            near (a->getEndBeat(), 4.0);
            near (right.getFirst()->getStartBeat(), 4.0);
            near (right.getFirst()->getEndBeat(), 8.0);
            expectWithinAbsoluteError (right.getFirst()->getOffsetInBeats().inBeats(), 4.0, 1.0e-4);

            um.beginNewTransaction();
            edit->undo();
            expectEquals (arr::getClips (t1).size(), 1);
            near (arr::getClips (t1).getFirst()->getEndBeat(), 8.0);
        }

        beginTest ("Duplicare un gruppo, silenziare");
        {
            clear();
            um.beginNewTransaction();
            auto a = arr::createMidiClip (t1, 0_bp, 1);
            auto b = arr::createMidiClip (t2, 4_bp, 1);
            const auto copies = arr::duplicateClips ({ a, b });
            expectEquals (copies.size(), 2);
            near (copies[0]->getStartBeat(), 8.0);
            near (copies[1]->getStartBeat(), 12.0);

            expect (arr::toggleMute ({ a, b }));
            expect (a->isMuted() && b->isMuted());
            b->setMuted (false);
            expect (arr::toggleMute ({ a, b }));
            expect (! arr::toggleMute ({ a, b }));
            expect (! a->isMuted() && ! b->isMuted());
        }

        beginTest ("Copiare e incollare, anche in un altro progetto");
        {
            clear();
            um.beginNewTransaction();
            auto a = arr::createMidiClip (t1, 4_bp, 1);
            auto b = arr::createMidiClip (t2, 8_bp, 1);
            a->getSequence().addNote (64, 1_bp, 1_bd, 100, 0, &um);

            arr::Clipboard board;
            expect (board.isEmpty());
            board.copy ({ a, b });
            expectEquals (board.size(), 2);

            const auto pasted = board.paste (t2, 16_bp);     // due tracce: il gruppo sale di una
            expectEquals (pasted.clips.size(), 2);
            expectEquals (pasted.skipped, 0);
            expect (pasted.clips[0]->getTrack() == &t1 && pasted.clips[1]->getTrack() == &t2);
            near (pasted.clips[0]->getStartBeat(), 16.0);
            near (pasted.clips[1]->getStartBeat(), 20.0);
            near (pasted.end, 24.0);
            expect (pasted.clips[0]->itemID != a->itemID);

            auto other = te::createEmptyEdit (engine, juce::File::createTempFile (".tracktionedit"));
            other->ensureNumberOfAudioTracks (1);
            other->tempoSequence.getTempo (0)->setBpm (60.0);
            const auto there = board.paste (*te::getAudioTracks (*other)[0], 2_bp);
            expectEquals (there.clips.size(), 1);
            expectEquals (there.skipped, 1);
            near (there.clips[0]->getStartBeat(), 2.0);
            near (there.clips[0]->getEndBeat(), 6.0);
        }

        beginTest ("Unire clip MIDI");
        {
            clear();
            um.beginNewTransaction();
            auto a = arr::createMidiClip (t1, 0_bp, 1);
            auto b = arr::createMidiClip (t1, 8_bp, 1);
            a->getSequence().addNote (60, 1_bp, 1_bd, 100, 0, &um);
            b->getSequence().addNote (62, 1_bp, 1_bd, 100, 0, &um);

            juce::Array<te::Clip*> joined;
            expect (arr::joinClips ({ a }, joined).failed());
            expect (arr::joinClips ({ b, a }, joined).wasOk());
            expectEquals (arr::getClips (t1).size(), 1);
            expectEquals (joined.size(), 1);
            near (joined[0]->getEndBeat(), 12.0);
            auto& notes = dynamic_cast<te::MidiClip*> (joined[0])->getSequence().getNotes();
            expectEquals (notes.size(), 2);
            near (notes[1]->getStartBeat(), 9.0);
        }

        beginTest ("Audio: dissolvenze, taglio, inizio del file e unione");
        {
            clear();
            um.beginNewTransaction();
            const auto file = juce::File::createTempFile (".wav");
            {
                // Quattro secondi a 0.5: a 120 BPM sono otto beat
                te::AudioFileWriter writer (te::AudioFile (engine, file), engine.getAudioFileFormatManager().getWavFormat(), 1, 44100.0, 32, {}, 0);
                juce::AudioBuffer<float> buffer (1, 44100 * 4);
                juce::FloatVectorOperations::fill (buffer.getWritePointer (0), 0.5f, buffer.getNumSamples());
                expect (writer.appendBuffer (buffer, buffer.getNumSamples()));
            }

            auto c = dynamic_cast<te::AudioClipBase*> (arr::createClipFromFile (t1, 4_bp, file));
            expect (c != nullptr);
            near (c->getEndBeat(), 12.0);

            // Prima dell'inizio del file non c'e' niente da scoprire
            arr::trimClipStart (*c, 6_bp, 1_bd);
            near (c->getStartBeat(), 6.0);
            arr::trimClipStart (*c, 0_bp, 1_bd);
            near (c->getStartBeat(), 4.0);

            arr::setFade (*c, arr::FadeEdge::start, 1_td);
            arr::setFade (*c, arr::FadeEdge::end, 100_td);
            expectWithinAbsoluteError (c->getFadeIn().inSeconds(), 1.0, 1.0e-6);
            expectWithinAbsoluteError (c->getFadeOut().inSeconds(), 3.0, 1.0e-4);
            arr::setFade (*c, arr::FadeEdge::end, 0_td);

            const auto right = arr::splitClips ({ c }, 8_bp);
            expectEquals (right.size(), 1);
            arr::moveClip (*right[0], 10_bp);       // due beat di silenzio in mezzo

            t1.setMute (true);
            juce::Array<te::Clip*> joined;
            const auto r = arr::joinClips ({ c, right[0] }, joined);
            expect (r.wasOk(), r.getErrorMessage());
            t1.setMute (false);
            expectEquals (joined.size(), 1);
            expectEquals (arr::getClips (t1).size(), 1);

            if (auto j = dynamic_cast<te::AudioClipBase*> (joined.getFirst()))
            {
                near (j->getStartBeat(), 4.0);
                near (j->getEndBeat(), 14.0);
                std::unique_ptr<juce::AudioFormatReader> reader (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (j->getOriginalFile()));
                expect (reader != nullptr);
                const auto levelAt = [&] (double seconds)
                {
                    juce::AudioBuffer<float> b ((int) reader->numChannels, 64);
                    reader->read (&b, 0, 64, (juce::int64) (seconds * reader->sampleRate), true, true);
                    return b.getMagnitude (0, 0, 64);
                };
                expectWithinAbsoluteError (reader->lengthInSamples / reader->sampleRate, 5.0, 0.01);
                expectWithinAbsoluteError (levelAt (0.5), 0.25f, 0.03f);     // a meta' della dissolvenza
                expectWithinAbsoluteError (levelAt (1.5), 0.5f, 0.03f);
                expectWithinAbsoluteError (levelAt (2.5), 0.0f, 0.001f);     // il silenzio
                expectWithinAbsoluteError (levelAt (4.0), 0.5f, 0.03f);
                reader.reset();
                engine.getAudioFileManager().releaseFile (te::AudioFile (engine, j->getOriginalFile()));
                const auto written = j->getOriginalFile();
                clear();
                written.deleteFile();
            }

            file.deleteFile();
        }
    }
};

ArrangementTests arrangementTests;

} // namespace
