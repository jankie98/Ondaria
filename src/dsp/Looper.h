/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

namespace sonora::dsp
{

/** Looper a strati: il primo giro decide la lunghezza, gli altri ci si sommano sopra.

    Tutti i metodi sono del thread audio, tranne quelli di Layer segnati a parte. La memoria degli
    strati la prepara e la libera chi lo usa: quando il looper ne ha finito uno lo dice con un
    evento, e solo allora si puo' leggere o buttare. Qui non si alloca niente.

    Chi suona sente il loop in ritardo e viene registrato in ritardo: latency e' la somma dei due,
    e quello che arriva si scrive di altrettanto piu' indietro. Per questo uno strato finisce un
    attimo dopo che lo si e' chiuso.
*/
class Looper
{
public:
    static constexpr int maxLayers = 4;
    static constexpr int peakChunk = 256;       ///< campioni per ogni valore di Layer::peaks

    enum class State { empty, waiting, recording, playing, overdubbing, stopped };

    /** Quando parte il primo giro. */
    enum class Begin { now, onBar, onSound };

    struct Layer
    {
        Layer (int layerID, size_t numSamples)
            : id (layerID), samples { std::vector<float> (numSamples), std::vector<float> (numSamples) },
              peaks (numSamples / (size_t) peakChunk + 1)
        {
        }

        size_t capacity() const         { return samples[0].size(); }

        const int id;
        std::array<std::vector<float>, 2> samples;
        std::vector<std::atomic<float>> peaks;      ///< da leggere da qualunque thread, anche mentre registra
        std::atomic<bool> muted { false };          ///< da scrivere da qualunque thread

    private:
        friend class Looper;
        float gain = 0.0f;
        bool removing = false;
    };

    /** Il tempo del progetto all'inizio del blocco. */
    struct Clock
    {
        bool playing = false;
        double beat = 0.0, beatsPerSample = 0.0, beatsPerBar = 4.0;
    };

    struct Event
    {
        enum class Kind
        {
            ready,          ///< lo strato e' completo, e non cambiera' piu'
            released        ///< il looper non lo usera' piu'
        };

        Kind kind;
        Layer* layer;
    };

    //==============================================================================
    void prepare (double sampleRate)
    {
        fade = std::max (1, (int) std::lround (sampleRate * 0.005));
        shortest = std::max (4 * fade, (int) std::lround (sampleRate * 0.2));
    }

    void setLevel (float gain)          { levelTarget = gain; }

    State getState() const              { return state; }
    int64_t getLength() const           { return length; }
    double getLengthInBeats() const     { return loopBeats; }
    double getOrigin() const            { return origin; }

    /** Dove si e' arrivati: nel loop, o nel primo giro che si sta registrando. Da fermo all'inizio, da dove riparte. */
    int64_t getPosition() const         { return state == State::recording ? recorded : state == State::stopped ? 0 : position; }

    //==============================================================================
    /** Registra il primo giro. Con bars a zero dura finche' non si chiama close, altrimenti si chiude
        da solo. Con next, chiuso il giro si continua subito ad aggiungere in quello strato. */
    void start (Layer& layer, Begin when, double bars, int latencySamples, Layer* next)
    {
        releaseAll();
        length = 0;
        loopBeats = origin = 0.0;
        position = recorded = 0;
        first = &layer;
        nextLayer = next;
        begin = when;
        wantedBars = bars;
        latency = std::max (0, latencySamples);
        state = State::waiting;
    }

    /** Chiude il primo giro: quello libero adesso, quello a battute alla fine della battuta in corso. */
    void close()
    {
        if (state == State::waiting)
            return cancel (*first);

        if (state != State::recording)
            return;

        if (wantedBars > 0.0)
        {
            const double bar = (double) length / wantedBars;
            const double bars = std::clamp (std::ceil ((double) recorded / bar), 1.0, wantedBars);
            loopBeats *= bars / wantedBars;
            wantedBars = bars;
            setFirstLength ((int64_t) std::llround (bar * bars));

            if (recorded >= length)
                finishFirst();
        }
        else if (recorded >= shortest)
        {
            setFirstLength (recorded);
            finishFirst();
        }
        else
        {
            cancel (*first);
        }
    }

    /** Aggiunge quello che si suona in uno strato nuovo, lungo come il loop. */
    void overdub (Layer& layer, int latencySamples)
    {
        if (state != State::playing || length <= 0 || (int64_t) layer.capacity() < length || ! insert (layer))
            return emit (Event::Kind::released, layer);

        latency = (int) std::clamp ((int64_t) latencySamples, (int64_t) 0, length / 2);
        layer.gain = 1.0f;
        open ({ &layer, position - latency, position, std::numeric_limits<int64_t>::max(), false });
        state = State::overdubbing;
    }

    void endOverdub()
    {
        if (state != State::overdubbing)
            return;

        for (auto& w : writers)
            if (w.layer != nullptr && ! w.isFirst && w.end == std::numeric_limits<int64_t>::max())
                w.end = w.index + latency + fade;

        state = State::playing;
    }

    void play()
    {
        if (state != State::stopped || length <= 0)
            return;

        state = State::playing;
        resumeWithTransport = false;

        if (envelope <= 0.0f)
            position = 0;

        // Con il brano in corso si riparte dal punto giusto
        aligning = clock.playing && isInTime();
    }

    void stop()
    {
        resumeWithTransport = false;

        if (state == State::waiting)
            return cancel (*first);

        if (state == State::recording)
        {
            // Quello che c'e' non si butta: resta un loop con le battute gia' cominciate
            if (wantedBars > 0.0)
            {
                close();

                if (state == State::recording)
                {
                    stopWhenClosed = true;
                    return;
                }
            }
            else
            {
                close();
            }
        }

        endOverdub();

        if (state == State::playing)
            state = State::stopped;
    }

    /** Toglie uno strato, anche se si sta registrando: allora la registrazione si annulla. */
    void remove (Layer& layer)
    {
        if (&layer == first && (state == State::waiting || state == State::recording))
            return cancel (layer);

        for (auto& w : writers)
        {
            if (w.layer != &layer)
                continue;

            if (state == State::overdubbing && w.end == std::numeric_limits<int64_t>::max())
                state = State::playing;

            w.layer = nullptr;
        }

        for (auto* l : layers)
            if (l == &layer)
                l->removing = true;

        if (countLayers() == 0)
            state = State::empty;

        // Fermo non si sente: via subito
        if (envelope <= 0.0f)
            dropRemoved();
    }

    /** Un loop gia' pronto, letto dal progetto: prima la lunghezza, poi gli strati. */
    void setLoop (int64_t numSamples, double beats, double originBeat)
    {
        if (state != State::empty)
            return;

        releaseAll();
        length = numSamples;
        loopBeats = beats;
        origin = originBeat;
        position = 0;
    }

    void add (Layer& layer)
    {
        if (length <= 0 || (int64_t) layer.capacity() < length || ! insert (layer))
            return emit (Event::Kind::released, layer);

        if (state == State::empty)
            state = State::stopped;
    }

    /** Lega al tempo del progetto un loop nato libero. */
    void setGrid (double beats, double originBeat)
    {
        loopBeats = beats;
        origin = originBeat;
    }

    //==============================================================================
    /** Il suono in ingresso passa intatto, e ci si somma il loop. right puo' essere nullptr. */
    void process (float* left, float* right, int numSamples, const Clock& now)
    {
        const bool started = now.playing && ! clock.playing;
        const bool halted = clock.playing && ! now.playing;
        const bool jumped = now.playing && clock.playing && std::abs (now.beat - expectedBeat) > 1.0e-3;
        clock = now;
        expectedBeat = now.beat + numSamples * now.beatsPerSample;

        // Il loop si ferma e riparte con il brano
        if (halted)
        {
            const bool sounding = isSounding();
            stop();
            resumeWithTransport = sounding;
        }
        else if (started && resumeWithTransport)
        {
            play();
        }

        if ((started || jumped) && isSounding() && isInTime())
        {
            const auto distance = std::abs (positionAt (0) - position);
            aligning = std::min (distance, length - distance) > 32;

            // Quello che si stava aggiungendo e' rimasto indietro nel punto di prima
            if (aligning)
                endOverdub();
        }

        const int startAt = state == State::waiting ? findStart (numSamples) : -1;

        for (int i = 0; i < numSamples; ++i)
        {
            const std::array<float, 2> in { left[i], right != nullptr ? right[i] : left[i] };

            if (state == State::waiting && (i == startAt || (begin == Begin::onSound && std::max (std::abs (in[0]), std::abs (in[1])) > threshold)))
                beginFirst (i);

            // Prima si legge: quello che si suona adesso si sente dal prossimo giro
            const auto out = read (i);

            for (auto& w : writers)
                if (w.layer != nullptr)
                    write (w, in);

            left[i] += out[0];

            if (right != nullptr)
                right[i] += out[1];

            if (state == State::recording && ++recorded >= (length > 0 ? length : (int64_t) first->capacity()))
            {
                if (length == 0)
                    setFirstLength (recorded);

                finishFirst();
            }
        }
    }

    /** Gli eventi dall'ultima volta: vanno letti dopo ogni process e dopo ogni comando. */
    template <typename Callback>
    void takeEvents (Callback&& callback)
    {
        for (int i = 0; i < numEvents; ++i)
            callback (events[(size_t) i]);

        numEvents = 0;
    }

private:
    /** Chi scrive in uno strato. Gli indici crescono sempre: nel loop si contano in tondo. */
    struct Writer
    {
        Layer* layer = nullptr;
        int64_t index = 0, start = 0, end = 0;
        bool isFirst = false;
    };

    static constexpr float threshold = 0.02f;       // -34 dB

    bool isSounding() const         { return state == State::playing || state == State::overdubbing; }

    /** Vero se il loop dura ancora le sue battute: cambiando il tempo del progetto non e' piu' cosi'. */
    bool isInTime() const
    {
        return loopBeats > 0.0 && clock.beatsPerSample > 0.0
            && std::abs (loopBeats / clock.beatsPerSample - (double) length) < 0.001 * (double) length;
    }

    int64_t wrap (int64_t i) const
    {
        const auto m = i % length;
        return m < 0 ? m + length : m;
    }

    int64_t positionAt (int sample) const
    {
        const double turns = (clock.beat + sample * clock.beatsPerSample - origin) / loopBeats;
        return wrap ((int64_t) std::llround ((turns - std::floor (turns)) * (double) length));
    }

    int findStart (int numSamples) const
    {
        if (begin == Begin::now)
            return 0;

        if (begin != Begin::onBar || ! clock.playing || clock.beatsPerSample <= 0.0)
            return -1;

        // Un trasporto appena partito e' gia' sulla battuta
        const double bars = clock.beat / clock.beatsPerBar, nearest = std::round (bars);
        const double bar = std::abs (bars - nearest) * clock.beatsPerBar < 1.0e-3 ? nearest : std::ceil (bars);
        const auto offset = std::llround (std::max (0.0, (bar * clock.beatsPerBar - clock.beat) / clock.beatsPerSample));
        return offset < numSamples ? (int) offset : -1;
    }

    void beginFirst (int sample)
    {
        insert (*first);
        first->gain = 1.0f;
        recorded = 0;
        origin = clock.playing ? clock.beat + sample * clock.beatsPerSample : 0.0;

        // Senza un brano da seguire non c'e' niente rispetto a cui essere in ritardo
        const int shift = clock.playing ? latency : 0;
        open ({ first, -shift, 0, std::numeric_limits<int64_t>::max(), true });
        length = 0;

        if (wantedBars > 0.0 && clock.beatsPerSample > 0.0)
        {
            loopBeats = wantedBars * clock.beatsPerBar;
            const auto wanted = (int64_t) std::llround (loopBeats / clock.beatsPerSample);

            // Il tempo puo' essere rallentato dopo aver preparato lo strato
            if (wanted > (int64_t) first->capacity())
                loopBeats = 0.0;

            setFirstLength (std::min (wanted, (int64_t) first->capacity()));
        }

        state = State::recording;
    }

    void setFirstLength (int64_t numSamples)
    {
        length = numSamples;

        for (auto& w : writers)
            if (w.layer == first && w.isFirst)
                w.end = length + fade;
    }

    void finishFirst()
    {
        position = 0;
        envelope = 0.0f;
        state = std::exchange (stopWhenClosed, false) ? State::stopped : State::playing;

        if (auto* next = std::exchange (nextLayer, nullptr))
        {
            if (state == State::playing)
                overdub (*next, latency);
            else
                emit (Event::Kind::released, *next);
        }
    }

    void cancel (Layer& layer)
    {
        for (auto& w : writers)
            if (w.layer == &layer)
                w.layer = nullptr;

        for (auto& l : layers)
            if (l == &layer)
                l = nullptr;

        emit (Event::Kind::released, layer);

        if (auto* next = std::exchange (nextLayer, nullptr))
            emit (Event::Kind::released, *next);

        first = nullptr;
        stopWhenClosed = false;
        length = 0;
        state = State::empty;
    }

    void open (const Writer& w)
    {
        for (auto& slot : writers)
            if (slot.layer == nullptr)
            {
                slot = w;
                return;
            }

        // Tutti ancora sulla coda: il primo ha gia' scritto quasi tutto
        finish (writers[0]);
        writers[0] = w;
    }

    void finish (Writer& w)
    {
        emit (Event::Kind::ready, *w.layer);
        w.layer = nullptr;
    }

    void write (Writer& w, const std::array<float, 2>& in)
    {
        const auto i = w.index++;

        if (i < w.start)
            return;

        if (i >= w.end)
            return finish (w);

        auto& layer = *w.layer;

        if (w.isFirst)
        {
            if (length == 0 || i < length)
            {
                if (i < (int64_t) layer.capacity())
                    for (size_t ch = 0; ch < 2; ++ch)
                        put (layer, ch, i, in[ch]);

                return;
            }

            // Quello che suonava ancora alla chiusura sfuma dentro l'inizio: la giuntura non si sente
            const auto k = i - length;
            const float mix = (float) k / (float) fade;

            for (size_t ch = 0; ch < 2; ++ch)
                put (layer, ch, k, layer.samples[ch][(size_t) k] * mix + in[ch] * (1.0f - mix));

            return;
        }

        const auto edge = std::min (i - w.start, w.end - 1 - i);
        const float gain = edge >= fade ? 1.0f : (float) edge / (float) fade;
        const auto at = wrap (i);

        for (size_t ch = 0; ch < 2; ++ch)
            put (layer, ch, at, layer.samples[ch][(size_t) at] + in[ch] * gain);
    }

    static void put (Layer& layer, size_t channel, int64_t i, float value)
    {
        layer.samples[channel][(size_t) i] = value;
        auto& peak = layer.peaks[(size_t) (i / peakChunk)];

        if (std::abs (value) > peak.load (std::memory_order_relaxed))
            peak.store (std::abs (value), std::memory_order_relaxed);
    }

    std::array<float, 2> read (int sample)
    {
        const float step = 1.0f / (float) fade;
        const bool wanted = isSounding() && ! aligning;

        if (envelope <= 0.0f && ! wanted)
        {
            if (aligning)
            {
                position = positionAt (sample);
                aligning = false;
            }

            dropRemoved();

            if (! isSounding())
                return {};
        }

        if (length <= 0)
            return {};

        envelope = std::clamp (envelope + (isSounding() && ! aligning ? step : -step), 0.0f, 1.0f);
        level += std::clamp (levelTarget - level, -step, step);
        std::array<float, 2> out {};
        bool drop = false;

        for (auto* l : layers)
        {
            if (l == nullptr || (state == State::recording && l == first))
                continue;

            const float target = l->removing || l->muted.load (std::memory_order_relaxed) ? 0.0f : 1.0f;
            l->gain += std::clamp (target - l->gain, -step, step);
            drop = drop || (l->removing && l->gain <= 0.0f);

            for (size_t ch = 0; ch < 2; ++ch)
                out[ch] += l->samples[ch][(size_t) position] * l->gain;
        }

        if (drop)
            dropRemoved();

        if (++position >= length)
            position = 0;

        for (auto& s : out)
            s *= envelope * level;

        return out;
    }

    bool insert (Layer& layer)
    {
        for (auto& l : layers)
            if (l == nullptr)
            {
                layer.gain = 0.0f;
                layer.removing = false;
                l = &layer;
                return true;
            }

        return false;
    }

    int countLayers() const
    {
        return (int) std::count_if (layers.begin(), layers.end(), [] (auto* l) { return l != nullptr && ! l->removing; });
    }

    void dropRemoved()
    {
        for (auto& l : layers)
            if (l != nullptr && l->removing)
                emit (Event::Kind::released, *std::exchange (l, nullptr));
    }

    void releaseAll()
    {
        for (auto& w : writers)
            w.layer = nullptr;

        for (auto& l : layers)
            if (l != nullptr)
                emit (Event::Kind::released, *std::exchange (l, nullptr));

        if (auto* next = std::exchange (nextLayer, nullptr))
            emit (Event::Kind::released, *next);

        envelope = 0.0f;
        aligning = stopWhenClosed = resumeWithTransport = false;
    }

    void emit (Event::Kind kind, Layer& layer)
    {
        if (numEvents < (int) events.size())
            events[(size_t) numEvents++] = { kind, &layer };
    }

    State state = State::empty;
    std::array<Layer*, maxLayers + 1> layers {};        // uno in piu': mentre uno sfuma via ne puo' arrivare un altro
    std::array<Writer, 2> writers {};
    Layer* first = nullptr;
    Layer* nextLayer = nullptr;
    Begin begin = Begin::now;
    double wantedBars = 0.0;
    int latency = 0, fade = 240, shortest = 9600;
    int64_t length = 0, position = 0, recorded = 0;
    double loopBeats = 0.0, origin = 0.0;
    float envelope = 0.0f, level = 1.0f, levelTarget = 1.0f;
    bool aligning = false, stopWhenClosed = false, resumeWithTransport = false;
    Clock clock;
    double expectedBeat = 0.0;
    std::array<Event, 32> events;
    int numEvents = 0;
};

} // namespace sonora::dsp
