/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "Reference.h"

#include "Automation.h"
#include "Session.h"

namespace te = tracktion;
using namespace tracktion::literals;

namespace sonora::reference
{

namespace
{
    constexpr double sampleRate = 48000.0;
    constexpr double beat = 60.0 / tempo;
    constexpr int materialBars = 8;             // i file durano meta' brano: ogni clip si ripete
    constexpr double materialSeconds = materialBars * 4 * beat;

    using Buffer = juce::AudioBuffer<float>;

    Buffer silence (int channels = 1, double seconds = materialSeconds)
    {
        Buffer b (channels, juce::roundToInt (seconds * sampleRate));
        b.clear();
        return b;
    }

    double hz (int note)        { return juce::MidiMessage::getMidiNoteInHertz (note); }

    //==============================================================================
    /** Una corda pizzicata (Karplus-Strong). Il caso ha un seme fisso: il risultato non cambia. */
    void pluck (Buffer& out, double start, double seconds, int note, float gain, float brightness, juce::Random& random)
    {
        const int period = juce::jmax (2, juce::roundToInt (sampleRate / hz (note)));
        std::vector<float> string ((size_t) period);

        for (auto& s : string)
            s = random.nextFloat() * 2.0f - 1.0f;

        auto* d = out.getWritePointer (0);
        const int from = juce::roundToInt (start * sampleRate);
        const int num = juce::jmin (juce::roundToInt (seconds * sampleRate), out.getNumSamples() - from);
        const int release = juce::roundToInt (0.02 * sampleRate);

        for (int i = 0; i < num; ++i)
        {
            auto& s = string[(size_t) (i % period)];
            const float next = string[(size_t) ((i + 1) % period)];
            const float fade = juce::jmin (1.0f, (float) (num - i) / (float) release);
            d[from + i] += s * gain * fade;
            s = 0.997f * (brightness * s + (1.0f - brightness) * next);
        }
    }

    /** Una voce sintetica: armoniche con due formanti e vibrato. */
    void sing (Buffer& out, double start, double seconds, int note, float gain)
    {
        auto* d = out.getWritePointer (0);
        const int from = juce::roundToInt (start * sampleRate);
        const int num = juce::jmin (juce::roundToInt (seconds * sampleRate), out.getNumSamples() - from);
        double phase = 0.0;

        for (int i = 0; i < num; ++i)
        {
            const double t = i / sampleRate;
            const double f = hz (note) * (1.0 + 0.006 * std::sin (juce::MathConstants<double>::twoPi * 5.2 * t));
            phase += juce::MathConstants<double>::twoPi * f / sampleRate;
            double s = 0.0;

            for (int h = 1; h <= 12; ++h)
            {
                const double a = std::exp (-std::pow ((f * h - 650.0) / 250.0, 2.0)) + 0.5 * std::exp (-std::pow ((f * h - 1100.0) / 300.0, 2.0)) + 0.05;
                s += a / h * std::sin (phase * h);
            }

            const double envelope = juce::jmin (1.0, t / 0.05, (num - i) / (0.08 * sampleRate));
            d[from + i] += (float) (s * envelope) * gain;
        }
    }

    // Do, Sol, La minore, Fa: due giri in otto battute
    const int chords[4][4] = { { 48, 52, 55, 60 }, { 43, 50, 55, 59 }, { 45, 52, 57, 60 }, { 41, 48, 53, 57 } };

    Buffer acousticGuitar (int seed, float brightness)
    {
        auto b = silence();
        juce::Random random (seed);
        const int pattern[] = { 0, 2, 3, 1, 2, 3, 1, 2 };

        for (int bar = 0; bar < materialBars; ++bar)
            for (int i = 0; i < 8; ++i)
                pluck (b, (bar * 4 + i * 0.5) * beat, 1.2, chords[bar % 4][pattern[i]], 0.35f, brightness, random);

        return b;
    }

    Buffer electricGuitar()
    {
        auto b = silence();
        juce::Random random (31);
        const double hits[] = { 0.0, 0.75, 1.5, 2.5, 3.0 };

        for (int bar = 0; bar < materialBars; ++bar)
            for (auto hit : hits)
                for (int n : { 0, 7, 12 })
                    pluck (b, (bar * 4 + hit) * beat, 0.4, chords[bar % 4][0] + n, 0.25f, 0.8f, random);

        return b;
    }

    Buffer bass()
    {
        auto b = silence();
        juce::Random random (7);

        for (int bar = 0; bar < materialBars; ++bar)
            for (int i = 0; i < 4; ++i)
                pluck (b, (bar * 4 + i) * beat, 0.55, chords[bar % 4][0] - 12, 0.5f, 0.3f, random);

        return b;
    }

    Buffer vocal()
    {
        auto b = silence();
        const int melody[] = { 64, 67, 62, 59, 60, 64, 57, 60 };

        for (int bar = 0; bar < materialBars; ++bar)
        {
            sing (b, bar * 4 * beat, 1.7 * beat, melody[bar], 0.3f);
            sing (b, (bar * 4 + 2) * beat, 1.5 * beat, melody[bar] - 2 * (bar % 2), 0.25f);
        }

        return b;
    }

    Buffer kick()
    {
        auto b = silence (1, 0.35);
        double phase = 0.0;

        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const double t = i / sampleRate;
            phase += juce::MathConstants<double>::twoPi * (45.0 + 120.0 * std::exp (-t * 35.0)) / sampleRate;
            b.setSample (0, i, (float) (0.8 * std::sin (phase) * std::exp (-t * 9.0) * juce::jmin (1.0, t / 0.001)));
        }

        return b;
    }

    Buffer noiseHit (int seed, double seconds, double decay, bool bright)
    {
        auto b = silence (1, seconds);
        juce::Random random (seed);
        float last = 0.0f;

        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const float n = random.nextFloat() * 2.0f - 1.0f;
            const float s = bright ? 0.5f * (n - last) : n;
            last = n;
            b.setSample (0, i, 0.5f * s * (float) std::exp (-i / sampleRate * decay));
        }

        return b;
    }

    /** Una base stereo: basso al centro, chitarra a sinistra, voce a destra. */
    Buffer backingTrack()
    {
        auto b = silence (2);
        const auto low = bass(), guitar = acousticGuitar (5, 0.4f), voice = vocal();

        for (int ch = 0; ch < 2; ++ch)
        {
            b.addFrom (ch, 0, low, 0, 0, b.getNumSamples(), 0.6f);
            b.addFrom (ch, 0, guitar, 0, 0, b.getNumSamples(), ch == 0 ? 0.5f : 0.2f);
            b.addFrom (ch, 0, voice, 0, 0, b.getNumSamples(), ch == 0 ? 0.2f : 0.5f);
        }

        return b;
    }

    //==============================================================================
    /** Costruisce il progetto e tiene il primo errore. */
    struct Builder
    {
        te::Edit& edit;
        juce::File folder;
        juce::Result result = juce::Result::ok();

        juce::File write (const juce::String& name, const Buffer& audio)
        {
            auto file = folder.getChildFile (name + ".wav");

            if (result.failed())
                return file;

            // Un altro progetto di riferimento puo' usare gia' lo stesso file, che e' identico
            if (file.existsAsFile() && te::AudioFile (edit.engine, file).isValid())
                return file;

            juce::TemporaryFile temp (file);

            if (std::unique_ptr<juce::OutputStream> stream = temp.getFile().createOutputStream())
            {
                auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions()
                                                                                  .withSampleRate (sampleRate)
                                                                                  .withNumChannels (audio.getNumChannels())
                                                                                  .withBitsPerSample (24));

                const bool written = writer != nullptr && writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples())
                                      && writer->flush();
                writer.reset();

                if (written && temp.overwriteTargetFileWithTemporary())
                    return file;
            }

            result = juce::Result::fail (juce::String::fromUTF8 ("Non riesco a scrivere l'audio di prova in ") + folder.getFullPathName());
            return file;
        }

        te::AudioTrack& track (int index, const juce::String& name)
        {
            edit.ensureNumberOfAudioTracks (index + 1);
            auto& t = *te::getAudioTracks (edit)[index];
            t.setName (name);
            t.setColour (session::colourForIndex (index));
            return t;
        }

        void clips (te::AudioTrack& t, const juce::File& file)
        {
            const auto length = te::TimeDuration::fromSeconds (materialSeconds);

            for (int i = 0; i < lengthInBars / materialBars && result.wasOk(); ++i)
                if (auto c = te::insertWaveClip (t, t.getName(), file, { { te::TimePosition() + length * (double) i, length } }, te::DeleteExistingClips::no))
                    c->setColour (t.getColour());
                else
                    result = juce::Result::fail ("Clip non creata: " + file.getFullPathName());
        }

        template <typename Type>
        Type* effect (te::AudioTrack& t, int position = -1)
        {
            auto p = edit.getPluginCache().createNewPlugin (Type::xmlTypeName, {});
            auto typed = dynamic_cast<Type*> (p.get());

            if (typed == nullptr)
            {
                result = juce::Result::fail (juce::String ("Device non disponibile: ") + Type::xmlTypeName);
                return nullptr;
            }

            // In coda, ma prima di volume e meter della traccia
            if (position < 0)
            {
                position = 0;

                for (auto existing : t.pluginList)
                    if (existing == t.getVolumePlugin())
                        break;
                    else
                        ++position;
            }

            t.pluginList.insertPlugin (p, position, nullptr);
            return typed;
        }

        void highPass (te::AudioTrack& t, float frequency)
        {
            if (auto p = effect<te::LowPassPlugin> (t))
            {
                p->mode = "highpass";
                p->frequency->setParameter (frequency, juce::sendNotification);
            }
        }

        void eq (te::AudioTrack& t, float lowGain, float midFrequency, float midGain, float highGain)
        {
            if (auto p = effect<te::EqualiserPlugin> (t))
            {
                p->setLowGain (lowGain);
                p->setMidFreq1 (midFrequency);
                p->setMidGain1 (midGain);
                p->setHighGain (highGain);
            }
        }

        void compressor (te::AudioTrack& t, float thresholdDb, float ratio)
        {
            if (auto p = effect<te::CompressorPlugin> (t))
            {
                p->setThreshold (juce::Decibels::decibelsToGain (thresholdDb));
                p->setRatio (1.0f / ratio);      // il motore vuole l'inverso
            }
        }

        void send (te::AudioTrack& t, int bus, float db)
        {
            if (auto p = effect<te::AuxSendPlugin> (t))
            {
                p->busNumber = bus;
                p->setGainDb (db);
            }
        }

        void returns (int firstIndex)
        {
            auto& room = track (firstIndex, "A Riverbero");

            if (auto p = effect<te::AuxReturnPlugin> (room))
                p->busNumber = 0;

            if (auto p = effect<te::ReverbPlugin> (room))
            {
                p->setRoomSize (0.6f);
                p->setWet (0.5f);
                p->setDry (0.0f);
            }

            auto& echo = track (firstIndex + 1, "B Delay");

            if (auto p = effect<te::AuxReturnPlugin> (echo))
                p->busNumber = 1;

            delay (echo, 1.0f, -14.0f);
        }

        void delay (te::AudioTrack& t, float mix, float feedbackDb)
        {
            if (auto p = effect<te::DelayPlugin> (t))
            {
                p->lengthMs = juce::roundToInt (beat * 750.0);      // ottava puntata
                p->mixProportion->setParameter (mix, juce::sendNotification);
                p->feedbackDb->setParameter (feedbackDb, juce::sendNotification);
            }
        }

        /** Il volume sale e scende lungo il brano. */
        void moveVolume (te::AudioTrack& t)
        {
            if (auto v = t.getVolumePlugin())
            {
                const auto now = automation::toNormalised (*v->volParam, v->volParam->getCurrentValue());
                const auto end = te::TimeDuration::fromSeconds (materialSeconds * 2.0);
                automation::addPoint (*v->volParam, 0_tp, now);
                automation::addPoint (*v->volParam, te::TimePosition() + end * 0.5, now * 0.85f);
                automation::addPoint (*v->volParam, te::TimePosition() + end, now);
            }
        }

        te::MidiClip::Ptr midi (te::AudioTrack& t)
        {
            auto c = t.insertMIDIClip (t.getName(), { 0_tp, te::TimeDuration::fromSeconds (materialSeconds * 2.0) }, nullptr);

            if (c != nullptr)
                c->setColour (t.getColour());
            else
                result = juce::Result::fail ("Clip MIDI non creata");

            return c;
        }

        static void note (te::MidiClip& c, int pitch, double start, double length, int velocity)
        {
            c.getSequence().addNote (pitch, te::BeatPosition::fromBeats (start), te::BeatDuration::fromBeats (length), velocity, 0, nullptr);
        }

        void piano (te::AudioTrack& t)
        {
            effect<te::FourOscPlugin> (t);
            eq (t, -3.0f, 500.0f, -2.0f, 1.0f);

            if (auto c = midi (t))
                for (int bar = 0; bar < lengthInBars; ++bar)
                    for (int n : chords[bar % 4])
                        note (*c, n + 12, bar * 4, 3.5, 70);
        }

        void drums (te::AudioTrack& t)
        {
            struct Sound { const char* name; int note; Buffer audio; };
            const Sound sounds[] = { { "Cassa", 36, kick() },
                                     { "Rullante", 38, noiseHit (11, 0.25, 18.0, false) },
                                     { "Charleston", 42, noiseHit (13, 0.1, 60.0, true) } };

            if (auto sampler = effect<te::SamplerPlugin> (t))
            {
                const auto project = te::EditFileOperations (edit).getEditFile();

                for (auto& s : sounds)
                {
                    const auto file = write (s.name, s.audio);
                    const int index = sampler->getNumSounds();

                    if (auto error = sampler->addSound (file.getRelativePathFrom (project), s.name, 0.0, 0.0, 0.0f); error.isNotEmpty())
                        result = juce::Result::fail (error);

                    sampler->setSoundParams (index, s.note, s.note, s.note);
                    sampler->setSoundOpenEnded (index, true);
                }

                sampler->flushPendingUpdates();
            }

            if (auto c = midi (t))
                for (int bar = 0; bar < lengthInBars; ++bar)
                    for (int i = 0; i < 8; ++i)
                    {
                        note (*c, 42, bar * 4 + i * 0.5, 0.25, i % 2 == 0 ? 80 : 55);

                        if (i % 4 == 0)
                            note (*c, 36, bar * 4 + i * 0.5, 0.25, 110);

                        if (i % 4 == 2)
                            note (*c, 38, bar * 4 + i * 0.5, 0.25, 100);
                    }
        }

        void acoustic()
        {
            auto& direct = track (0, "Chitarra acustica DI");
            clips (direct, write ("Chitarra acustica DI", acousticGuitar (1, 0.7f)));
            highPass (direct, 80.0f);
            eq (direct, -2.0f, 800.0f, -3.0f, 2.0f);
            compressor (direct, -18.0f, 3.0f);
            send (direct, 0, -14.0f);

            auto& mic = track (1, "Chitarra acustica microfono");
            clips (mic, write ("Chitarra acustica microfono", acousticGuitar (2, 0.45f)));
            highPass (mic, 100.0f);
            eq (mic, 0.0f, 400.0f, -2.0f, 3.0f);
            compressor (mic, -16.0f, 2.5f);
            send (mic, 0, -10.0f);

            auto& voice = track (2, "Voce");
            clips (voice, write ("Voce", vocal()));
            eq (voice, -4.0f, 3000.0f, 2.0f, 1.5f);
            compressor (voice, -20.0f, 4.0f);
            send (voice, 0, -9.0f);
            send (voice, 1, -15.0f);
            moveVolume (voice);

            auto& low = track (3, "Basso");
            clips (low, write ("Basso", bass()));
            compressor (low, -16.0f, 4.0f);

            piano (track (4, "Piano"));
            drums (track (5, "Batteria"));
            returns (6);
        }

        void electric()
        {
            const auto played = write ("Chitarra elettrica DI", electricGuitar());

            auto& direct = track (0, "Chitarra DI");
            clips (direct, played);

            if (auto v = direct.getVolumePlugin())
                v->setVolumeDb (-18.0f);

            auto& processed = track (1, "Chitarra elaborata");
            clips (processed, played);

            if (auto v = processed.getVolumePlugin())
                v->setVolumeDb (-6.0f);

            compressor (processed, -20.0f, 4.0f);
            eq (processed, -3.0f, 900.0f, 4.0f, -2.0f);
            effect<te::ChorusPlugin> (processed);
            delay (processed, 0.25f, -16.0f);

            if (auto p = effect<te::ReverbPlugin> (processed))
                p->setWet (0.2f);

            send (processed, 0, -16.0f);
            moveVolume (processed);

            auto& backing = track (2, "Base");
            clips (backing, write ("Base", backingTrack()));

            auto& reamp = track (3, "Reamp");
            clips (reamp, played);

            if (auto v = reamp.getVolumePlugin())
                v->setVolumeDb (-12.0f);

            highPass (reamp, 120.0f);
            compressor (reamp, -24.0f, 6.0f);
            eq (reamp, 2.0f, 1600.0f, 5.0f, -4.0f);
            effect<te::PhaserPlugin> (reamp);
            send (reamp, 1, -14.0f);

            drums (track (4, "Batteria"));
            returns (5);
        }
    };
}

juce::String nameOf (Kind k)
{
    return k == Kind::acoustic ? "Riferimento acustico" : "Riferimento elettrico";
}

juce::Result build (te::Edit& edit, Kind kind)
{
    Builder b { edit, te::EditFileOperations (edit).getEditFile().getSiblingFile ("Riferimento") };

    if (auto r = b.folder.createDirectory(); r.failed())
        return r;

    edit.tempoSequence.getTempo (0)->setBpm (tempo);

    if (kind == Kind::acoustic)
        b.acoustic();
    else
        b.electric();

    // Un master prudente: la somma delle tracce non deve toccare lo zero
    if (auto master = edit.getMasterVolumePlugin())
        master->setVolumeDb (-6.0f);

    session::ensureGrid (edit);

    auto& transport = edit.getTransport();
    transport.setLoopRange ({ 0_tp, te::TimeDuration::fromSeconds (materialSeconds * 2.0) });
    transport.looping = true;
    return b.result;
}

} // namespace sonora::reference
