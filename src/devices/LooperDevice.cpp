/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "LooperDevice.h"

#include <future>

namespace te = tracktion;

namespace sonora::devices
{

namespace
{
    using dsp::Looper;

    const juce::Identifier loopTree ("LOOP"), layerTree ("LOOPLAYER"),      // LOOPLAYER e' anche in ProjectFile.cpp
                           idProperty ("id"), lengthProperty ("length"), rateProperty ("rate"), beatsProperty ("beats"),
                           originProperty ("origin"), mutedProperty ("muted");

    constexpr double longestFreeLoop = 120.0;   // secondi

    ParameterSpec levelSpec()
    {
        auto s = ParameterSpec::continuous ("level", "Volume del loop", -60.0f, 6.0f, 0.0f, -12.0f, "dB", 1);
        s.showPlus = true;
        return s;
    }

    float gainOf (const DeviceParameter& level)
    {
        return juce::Decibels::decibelsToGain (level.getCurrentValue(), level.spec.minimum);
    }

    juce::Result writeWav (const juce::File& file, const std::array<const float*, 2>& channels, int numSamples, double rate)
    {
        const auto failed = juce::Result::fail ("Non riesco a scrivere " + file.getFullPathName());

        if (file.getParentDirectory().createDirectory().failed())
            return failed;

        // In virgola mobile: tanti giri sommati possono superare il massimo, e abbassando il volume tornano puliti
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        auto writer = stream == nullptr ? nullptr
                                        : juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions()
                                                                                              .withSampleRate (rate)
                                                                                              .withNumChannels (2)
                                                                                              .withBitsPerSample (32));

        if (writer == nullptr || ! writer->writeFromFloatArrays (channels.data(), 2, numSamples) || ! writer->flush())
            return failed;

        return juce::Result::ok();
    }

    juce::File loopFolder (te::Edit& edit)
    {
        const auto project = te::EditFileOperations (edit).getEditFile();
        const auto parent = project != juce::File() && project.getParentDirectory().isDirectory()
                                ? project.getParentDirectory() : edit.engine.getTemporaryFileManager().getTempDirectory();
        return parent.getChildFile ("Loop");
    }

    /** Come gli altri file del progetto: relativo se gli sta accanto, cosi' la cartella si sposta intera. */
    juce::String pathFor (te::Edit& edit, const juce::File& file)
    {
        const auto project = te::EditFileOperations (edit).getEditFile();
        return project != juce::File() && file.isAChildOf (project.getParentDirectory()) ? file.getRelativePathFrom (project)
                                                                                         : file.getFullPathName();
    }
}

//==============================================================================
struct LooperDevice::Impl final : juce::Timer,
                                  juce::AsyncUpdater,
                                  juce::ValueTree::Listener
{
    explicit Impl (LooperDevice& d) : owner (d), tempoPosition (te::createPosition (d.edit.tempoSequence)), state (d.state)
    {
        state.addListener (this);
    }

    ~Impl() override
    {
        state.removeListener (this);
        cancelPendingUpdate();
        stopTimer();
        waitForFiles();
    }

    //==============================================================================
    using LayerPtr = std::shared_ptr<Looper::Layer>;

    /** Uno strato che il looper sta usando. */
    struct Live
    {
        LayerPtr layer;
        juce::String id;            ///< nel progetto; vuoto se non e' ancora finito
        bool removing = false;
    };

    struct Command
    {
        enum class Kind { start, close, overdub, endOverdub, play, stop, remove, setLoop, add, setGrid };

        Kind kind = Kind::stop;
        Looper::Layer* layer = nullptr;
        Looper::Layer* next = nullptr;
        Begin begin = Begin::now;
        double bars = 0.0;
        int latency = 0;
        int64_t length = 0;
        double beats = 0.0, origin = 0.0;
    };

    struct Event
    {
        Looper::Event event {};
        int64_t length = 0;
        double beats = 0.0, origin = 0.0;
        bool playing = false;       ///< il brano andava
    };

    /** Coda da un thread all'altro. */
    template <typename Item, int size>
    struct Queue
    {
        bool push (const Item& item)
        {
            const auto scope = fifo.write (1);

            if (scope.blockSize1 + scope.blockSize2 == 0)
                return false;

            items[(size_t) (scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2)] = item;
            return true;
        }

        std::optional<Item> pop()
        {
            const auto scope = fifo.read (1);

            if (scope.blockSize1 + scope.blockSize2 == 0)
                return {};

            return items[(size_t) (scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2)];
        }

        juce::AbstractFifo fifo { size };
        std::array<Item, size> items;
    };

    //==============================================================================
    // Thread audio
    void prepareBlock (const te::PluginRenderContext& c)
    {
        rendering = c.isRendering;

        if (rendering)
            return;

        const auto start = c.editTime.getStart();
        tempoPosition.set (start);
        const auto beat = tempoPosition.getBeats();
        const auto beatsPerBar = tempoPosition.getTimeSignature().numerator;
        tempoPosition.set (start + te::TimeDuration::fromSeconds (c.bufferNumSamples / rate));
        clock = { c.isPlaying, beat.inBeats(), (tempoPosition.getBeats() - beat).inBeats() / c.bufferNumSamples,
                  (double) juce::jmax (1, beatsPerBar) };

        while (auto command = commands.pop())
        {
            execute (*command);
            passEvents();
        }

        looper.setLevel (gainOf (owner.level));
    }

    void process (float* left, float* right, int num)
    {
        if (rendering)
            return;

        looper.process (left, right, num, clock);
        passEvents();
        publish();
    }

    void execute (const Command& c)
    {
        switch (c.kind)
        {
            case Command::Kind::start:      return looper.start (*c.layer, c.begin, c.bars, c.latency, c.next);
            case Command::Kind::close:      return looper.close();
            case Command::Kind::overdub:    return looper.overdub (*c.layer, c.latency);
            case Command::Kind::endOverdub: return looper.endOverdub();
            case Command::Kind::play:       return looper.play();
            case Command::Kind::stop:       return looper.stop();
            case Command::Kind::remove:     return looper.remove (*c.layer);
            case Command::Kind::setLoop:    return looper.setLoop (c.length, c.beats, c.origin);
            case Command::Kind::add:        return looper.add (*c.layer);
            case Command::Kind::setGrid:    return looper.setGrid (c.beats, c.origin);
        }
    }

    void passEvents()
    {
        looper.takeEvents ([this] (const Looper::Event& e)
        {
            events.push ({ e, looper.getLength(), looper.getLengthInBeats(), looper.getOrigin(), clock.playing });
        });
    }

    void publish()
    {
        shownState.store (looper.getState(), std::memory_order_relaxed);
        shownPosition.store (looper.getPosition(), std::memory_order_relaxed);
        shownLength.store (looper.getLength(), std::memory_order_relaxed);
        shownBeats.store (looper.getLengthInBeats(), std::memory_order_relaxed);
    }

    //==============================================================================
    // Thread dei messaggi
    void prepare (double newRate)
    {
        if (juce::exactlyEqual (newRate, rate))
            return;

        // Gli strati di prima hanno un'altra frequenza: si rileggono dai file. Il motore qui e' fermo
        waitForFiles();
        looper = {};
        looper.prepare (newRate);
        commands.fifo.reset();
        events.fifo.reset();
        live.clear();
        currentLoop.clear();
        clock = {};
        publish();
        rate = newRate;
        triggerAsyncUpdate();
    }

    void send (const Command& c)
    {
        commands.push (c);
        startTimer (30);
    }

    void sendRemove (Live& l)
    {
        l.removing = true;
        Command c { Command::Kind::remove };
        c.layer = l.layer.get();
        send (c);
    }

    Looper::Layer* addLive (LayerPtr layer, const juce::String& id)
    {
        live.push_back ({ layer, id, false });
        return live.back().layer.get();
    }

    LayerPtr makeLayer (double seconds)
    {
        return std::make_shared<Looper::Layer> (++lastLayer, (size_t) std::ceil (seconds * rate));
    }

    /** L'ultimo strato che resta, finito o no. */
    Live* findLast()
    {
        for (auto l = live.rbegin(); l != live.rend(); ++l)
            if (! l->removing)
                return &*l;

        return nullptr;
    }

    int countLayers() const
    {
        return (int) std::count_if (live.begin(), live.end(), [] (const Live& l) { return ! l.removing; });
    }

    /** Quanto dopo arriva quello che si suona ascoltando il loop: scheda audio e moduli prima di qui. */
    int getLatency() const
    {
        auto& dm = owner.edit.engine.getDeviceManager();
        double samples = 0.0;

        if (auto device = dm.deviceManager.getCurrentAudioDevice())
            samples = juce::jmax (2 * device->getCurrentBufferSizeSamples(), device->getInputLatencyInSamples() + device->getOutputLatencyInSamples());

        if (auto track = owner.getOwnerTrack())
            for (auto p : track->pluginList.getPlugins())
            {
                if (p == &owner)
                    break;

                if (p->isEnabled())
                    samples += p->getLatencySeconds() * rate;
            }

        return juce::roundToInt (samples);
    }

    //==============================================================================
    void timerCallback() override
    {
        collect();

        if (pedalDown && releaseSeen && juce::Time::getMillisecondCounter() - lastTap >= (juce::uint32) holdMs)
        {
            pedalDown = false;
            hold();
        }

        std::erase_if (writing, [this] (auto& w)
        {
            if (w.wait_for (std::chrono::seconds (0)) != std::future_status::ready)
                return false;

            check (w.get());
            return true;
        });

        if (live.empty() && writing.empty() && ! pedalDown)
            stopTimer();
    }

    void check (const juce::Result& r)
    {
        if (r.failed())
            problem = r.getErrorMessage();
    }

    void waitForFiles()
    {
        for (auto& w : writing)
            check (w.get());

        writing.clear();
    }

    /** Gli strati finiti entrano nel progetto, quelli tolti liberano la memoria. */
    void collect()
    {
        while (auto e = events.pop())
        {
            auto found = std::find_if (live.begin(), live.end(), [&e] (const Live& l) { return l.layer.get() == e->event.layer; });

            if (found == live.end())
                continue;

            if (e->event.kind == Looper::Event::Kind::released)
                live.erase (found);
            else if (! found->removing && found->id.isEmpty())
                commit (*found, *e);
        }
    }

    void commit (Live& l, Event e)
    {
        auto& edit = owner.edit;
        auto um = owner.getUndoManager();
        um->beginNewTransaction ("Strato del looper");
        auto loop = state.getChildWithName (loopTree);

        if (loop.isValid() && loop[idProperty].toString() != currentLoop)
        {
            state.removeChild (loop, um);
            loop = {};
        }

        if (! loop.isValid())
        {
            if (e.beats <= 0.0 && ! e.playing && owner.givesTempo() && ! hasClips())
            {
                e.beats = adoptTempo (e.length);
                Command c { Command::Kind::setGrid };
                c.beats = e.beats;
                send (c);
            }

            currentLoop = juce::Uuid().toString();
            loop = juce::ValueTree (loopTree, { { idProperty, currentLoop }, { lengthProperty, (juce::int64) e.length }, { rateProperty, rate },
                                                { beatsProperty, e.beats }, { originProperty, e.origin } });
            state.appendChild (loop, um);
        }

        const auto folder = loopFolder (edit);
        // Il nome si sceglie adesso, il file si scrive intanto che si suona
        const auto file = folder.getChildFile (juce::Time::getCurrentTime().formatted ("Loop %Y-%m-%d %H.%M.%S ")
                                                 + juce::String (loop.getNumChildren() + 1) + " " + currentLoop.substring (0, 4) + ".wav");
        l.id = juce::Uuid().toString();
        loop.appendChild (juce::ValueTree (layerTree, { { idProperty, l.id }, { te::IDs::source, pathFor (edit, file) },
                                                        { mutedProperty, l.layer->muted.load() } }), um);

        writing.push_back (std::async (std::launch::async, [layer = l.layer, file, length = e.length, r = rate]
        {
            return writeWav (file, { layer->samples[0].data(), layer->samples[1].data() }, (int) length, r);
        }));
    }

    bool hasClips() const
    {
        for (auto t : te::getAudioTracks (owner.edit))
        {
            if (! t->getClips().isEmpty())
                return true;

            for (auto slot : t->getClipSlotList().getClipSlots())
                if (slot != nullptr && slot->getClip() != nullptr)
                    return true;
        }

        return false;
    }

    /** Il tempo piu' vicino a quello di adesso con cui il loop dura un numero tondo di battute.
        Restituisce quanto dura in battiti. */
    double adoptTempo (int64_t length)
    {
        auto& sequence = owner.edit.tempoSequence;
        auto tempoSetting = sequence.getTempos()[0];
        const double beatsPerBar = sequence.getTimeSigAt (te::TimePosition()).numerator.get();
        const double now = tempoSetting->getBpm(), minutes = (double) length / rate / 60.0;
        double best = now, beats = 0.0;

        for (const double numBars : { 1.0, 2.0, 4.0, 8.0, 16.0, 32.0 })
        {
            const double bpm = numBars * beatsPerBar / minutes;

            if (bpm >= 40.0 && bpm <= 240.0 && (beats <= 0.0 || std::abs (std::log (bpm / now)) < std::abs (std::log (best / now))))
            {
                best = bpm;
                beats = numBars * beatsPerBar;
            }
        }

        if (beats > 0.0)
            tempoSetting->setBpm (best);

        return beats;
    }

    //==============================================================================
    /** Mette il looper d'accordo con il progetto: aperto adesso, o cambiato da annulla. */
    void reconcile()
    {
        if (rate <= 0.0)
            return;

        collect();
        const auto loop = state.getChildWithName (loopTree);
        const auto wanted = loop[idProperty].toString();
        const bool changed = loop.isValid() && wanted != currentLoop;

        for (auto& l : live)
            if (! l.removing && (changed || (l.id.isNotEmpty() && ! loop.getChildWithProperty (idProperty, l.id).isValid())))
                sendRemove (l);

        if (! loop.isValid())
            return;

        const double ratio = (double) loop[rateProperty] / rate;
        const auto length = (int64_t) std::llround ((double) loop[lengthProperty] / ratio);

        if (length <= 0)
            return;

        if (changed)
        {
            currentLoop = wanted;
            Command c { Command::Kind::setLoop };
            c.length = length;
            c.beats = loop[beatsProperty];
            c.origin = loop[originProperty];
            send (c);
        }

        for (auto child : loop)
        {
            const auto id = child[idProperty].toString();
            auto found = std::find_if (live.begin(), live.end(), [&id] (const Live& l) { return ! l.removing && l.id == id; });

            if (found != live.end())
            {
                found->layer->muted = child[mutedProperty];
                continue;
            }

            if (unreadable.contains (id))
                continue;

            if (auto layer = read (child, (int) length, ratio))
            {
                layer->muted = child[mutedProperty];
                Command c { Command::Kind::add };
                c.layer = addLive (layer, id);
                send (c);
            }
            else
            {
                unreadable.add (id);
                problem = "Non riesco a leggere uno strato del loop: " + child[te::IDs::source].toString();
            }
        }
    }

    LayerPtr read (const juce::ValueTree& child, int length, double ratio)
    {
        // Appena tolto e gia' rivoluto: il suo file potrebbe non essere ancora finito
        waitForFiles();

        const auto path = child[te::IDs::source].toString();
        const auto file = owner.edit.filePathResolver ? owner.edit.filePathResolver (path) : juce::File (path);
        std::unique_ptr<juce::AudioFormatReader> reader (owner.edit.engine.getAudioFileFormatManager().readFormatManager.createReaderFor (file));

        if (reader == nullptr || reader->lengthInSamples <= 0)
            return {};

        juce::AudioBuffer<float> audio (2, (int) reader->lengthInSamples);
        reader->read (&audio, 0, audio.getNumSamples(), 0, true, true);
        auto layer = std::make_shared<Looper::Layer> (++lastLayer, (size_t) length);

        for (int ch = 0; ch < 2; ++ch)
        {
            auto& dest = layer->samples[(size_t) ch];
            const auto* source = audio.getReadPointer (ch);
            const int num = audio.getNumSamples();

            if (juce::approximatelyEqual (ratio, 1.0))
            {
                std::copy (source, source + juce::jmin (length, num), dest.begin());
            }
            else
            {
                // Il loop e' tondo: l'interpolatore, che ritarda, trova l'inizio dopo la fine
                juce::WindowedSincInterpolator interpolator;
                const int delay = (int) interpolator.getBaseLatency();
                std::vector<float> made ((size_t) length + (size_t) std::ceil (2 * delay / ratio));
                std::vector<float> turning ((size_t) std::ceil ((double) made.size() * ratio) + 8);

                for (size_t i = 0; i < turning.size(); ++i)
                    turning[i] = source[i % (size_t) num];

                interpolator.process (ratio, turning.data(), made.data(), (int) made.size());
                std::copy_n (made.begin() + juce::roundToInt (delay / ratio), length, dest.begin());
            }

            for (size_t i = 0; i < dest.size(); ++i)
                if (auto& peak = layer->peaks[i / (size_t) Looper::peakChunk]; std::abs (dest[i]) > peak)
                    peak = std::abs (dest[i]);
        }

        return layer;
    }

    void handleAsyncUpdate() override
    {
        reconcile();
    }

    void valueTreePropertyChanged (juce::ValueTree& v, const juce::Identifier&) override
    {
        if (v.hasType (layerTree) || v.hasType (loopTree))
            triggerAsyncUpdate();
    }

    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree& child) override
    {
        if (child.hasType (layerTree) || child.hasType (loopTree))
            triggerAsyncUpdate();
    }

    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree& child, int) override
    {
        if (child.hasType (layerTree) || child.hasType (loopTree))
            triggerAsyncUpdate();
    }

    //==============================================================================
    void hold()
    {
        undoTap();

        if (before == State::stopped)
        {
            owner.stop();
            owner.removeAll();
        }
        else if (before != State::empty)
        {
            owner.removeLast();
        }
    }

    /** Quello che il colpo ha cominciato a registrare non serviva. */
    void undoTap()
    {
        if (before == State::empty || before == State::playing)
            for (auto& l : live)
                if (! l.removing && l.id.isEmpty())
                    sendRemove (l);
    }

    LooperDevice& owner;

    // Thread audio
    Looper looper;
    Looper::Clock clock;
    te::tempo::Sequence::Position tempoPosition;
    bool rendering = false;

    // Condivisi
    Queue<Command, 128> commands;
    Queue<Event, 128> events;
    std::atomic<State> shownState { State::empty };
    std::atomic<int64_t> shownPosition { 0 }, shownLength { 0 };
    std::atomic<double> shownBeats { 0.0 };

    // Thread dei messaggi
    juce::ValueTree state;
    double rate = 0.0;                      // cambia solo a motore fermo: lo legge anche il thread audio
    std::vector<Live> live;
    juce::String currentLoop;               // il LOOP del progetto a cui appartengono gli strati
    juce::StringArray unreadable;
    std::vector<std::future<juce::Result>> writing;
    juce::String problem;
    int lastLayer = 0;

    State before = State::empty;            // prima dell'ultimo colpo di pedale
    juce::uint32 lastTap = 0;
    bool pedalDown = false, releaseSeen = false;
};

//==============================================================================
const char* LooperDevice::xmlTypeName = "ondariaLooper";

LooperDevice::LooperDevice (te::PluginCreationInfo info)
    : Device (info), level (add (levelSpec()))
{
    auto um = getUndoManager();
    bars.referTo (state, "bars", um, 4);
    begin.referTo (state, "begin", um, (int) Begin::onBar);
    adding.referTo (state, "adding", um, false);
    tempo.referTo (state, "givesTempo", um, true);
    impl = std::make_unique<Impl> (*this);
}

LooperDevice::~LooperDevice()
{
    notifyListenersOfDeletion();
}

void LooperDevice::initialise (const te::PluginInitialisationInfo& info)
{
    impl->prepare (info.sampleRate);
}

void LooperDevice::flushPluginStateToValueTree()
{
    impl->collect();
    impl->waitForFiles();
    Device::flushPluginStateToValueTree();
}

void LooperDevice::prepareBlock (const te::PluginRenderContext& c)      { impl->prepareBlock (c); }
void LooperDevice::process (float* left, float* right, int num)         { impl->process (left, right, num); }

//==============================================================================
LooperDevice::Status LooperDevice::getStatus() const
{
    return { impl->shownState, impl->shownPosition, impl->shownLength, impl->shownBeats, impl->rate > 0.0 ? impl->rate : 44100.0 };
}

std::vector<LooperDevice::LayerInfo> LooperDevice::getLayers() const
{
    std::vector<LayerInfo> list;
    const auto now = getStatus().state;

    for (auto& l : impl->live)
    {
        // Quello pronto per dopo il primo giro non e' ancora uno strato
        if (l.removing || (l.id.isEmpty() && ! list.empty() && now == State::recording))
            continue;

        list.push_back ({ l.layer, l.layer->muted, l.id.isEmpty() });
    }

    return list;
}

bool LooperDevice::hasLoop() const
{
    return state.getChildWithName (loopTree).getNumChildren() > 0;
}

//==============================================================================
juce::Result LooperDevice::press()
{
    using Command = Impl::Command;
    using Kind = Command::Kind;
    impl->collect();
    const double rate = impl->rate;

    if (rate <= 0.0)
        return juce::Result::fail (juce::String::fromUTF8 ("L'audio \xc3\xa8 fermo"));

    switch (getStatus().state)
    {
        case State::empty:
        {
            // Un comando gia' in viaggio
            if (impl->findLast() != nullptr)
                return juce::Result::ok();

            auto& transport = edit.getTransport();
            const bool playing = transport.isPlaying();
            Command c { Kind::start };
            c.bars = bars.get();
            c.begin = getBegin();
            c.latency = impl->getLatency();
            double seconds = longestFreeLoop;

            if (c.bars > 0.0)
            {
                auto& ts = edit.tempoSequence;
                const auto now = ts.toBeats (transport.getPosition());
                const auto beats = te::BeatDuration::fromBeats (c.bars * ts.getTimeSigAt (transport.getPosition()).numerator.get());
                seconds = (ts.toTime (now + beats) - ts.toTime (now)).inSeconds() * 1.2 + 0.1;
            }
            else if (c.begin == Begin::onBar && ! playing)
            {
                // Senza battute da contare e senza brano, si parte e basta
                c.begin = Begin::now;
            }

            impl->currentLoop.clear();
            c.layer = impl->addLive (impl->makeLayer (seconds), {});

            if (adding)
                c.next = impl->addLive (impl->makeLayer (seconds), {});

            impl->send (c);

            if (c.begin == Begin::onBar && ! playing)
                transport.play (false);

            return juce::Result::ok();
        }

        case State::waiting:
            stop();
            return juce::Result::ok();

        case State::recording:
            impl->send ({ Kind::close });
            return juce::Result::ok();

        case State::playing:
        {
            if (impl->countLayers() >= maxLayers)
                return juce::Result::fail (juce::String::fromUTF8 ("Gli strati sono gi\xc3\xa0 ") + juce::String (maxLayers) + ": togline uno per aggiungerne");

            Command c { Kind::overdub };
            c.latency = impl->getLatency();
            c.layer = impl->addLive (std::make_shared<Looper::Layer> (++impl->lastLayer, (size_t) getStatus().length), {});
            impl->send (c);
            return juce::Result::ok();
        }

        case State::overdubbing:
            impl->send ({ Kind::endOverdub });
            return juce::Result::ok();

        case State::stopped:
            impl->send ({ Kind::play });
            return juce::Result::ok();
    }

    return juce::Result::ok();
}

void LooperDevice::stop()
{
    impl->send ({ Impl::Command::Kind::stop });
}

void LooperDevice::removeLast()
{
    impl->collect();
    auto last = impl->findLast();

    if (last == nullptr)
        return;

    if (last->id.isEmpty())
    {
        impl->sendRemove (*last);
        return;
    }

    auto loop = state.getChildWithName (loopTree);

    if (loop.getNumChildren() <= 1)
        return removeAll();

    getUndoManager()->beginNewTransaction ("Togli l'ultimo strato del loop");
    loop.removeChild (loop.getChildWithProperty (idProperty, last->id), getUndoManager());
    impl->reconcile();
}

void LooperDevice::removeAll()
{
    impl->collect();

    for (auto& l : impl->live)
        if (! l.removing && l.id.isEmpty())
            impl->sendRemove (l);

    if (auto loop = state.getChildWithName (loopTree); loop.isValid())
    {
        getUndoManager()->beginNewTransaction ("Svuota il looper");
        state.removeChild (loop, getUndoManager());
        impl->reconcile();
    }
}

void LooperDevice::setMuted (int layer, bool shouldBeMuted)
{
    int index = 0;

    for (auto& l : impl->live)
    {
        if (l.removing || index++ != layer)
            continue;

        l.layer->muted = shouldBeMuted;

        if (auto child = state.getChildWithName (loopTree).getChildWithProperty (idProperty, l.id); child.isValid())
        {
            getUndoManager()->beginNewTransaction (shouldBeMuted ? "Silenzia uno strato del loop" : "Riaccendi uno strato del loop");
            child.setProperty (mutedProperty, shouldBeMuted, getUndoManager());
        }

        return;
    }
}

juce::Result LooperDevice::pedal (bool down)
{
    if (! down)
    {
        impl->pedalDown = false;
        impl->releaseSeen = true;
        return juce::Result::ok();
    }

    const auto now = juce::Time::getMillisecondCounter();

    if (now - impl->lastTap < (juce::uint32) doubleTapMs)
    {
        impl->lastTap = 0;
        impl->pedalDown = false;
        impl->undoTap();
        stop();
        return juce::Result::ok();
    }

    impl->lastTap = now;
    impl->before = getStatus().state;
    impl->pedalDown = true;
    impl->startTimer (30);
    return press();
}

//==============================================================================
void LooperDevice::setBars (int b)              { bars = b; }
LooperDevice::Begin LooperDevice::getBegin() const { return (Begin) juce::jlimit (0, 2, begin.get()); }
void LooperDevice::setBegin (Begin b)           { begin = (int) b; }
void LooperDevice::setKeepsAdding (bool b)      { adding = b; }
void LooperDevice::setGivesTempo (bool b)       { tempo = b; }

juce::Result LooperDevice::writeLoop (const juce::File& file) const
{
    const auto length = (int) getStatus().length;
    juce::AudioBuffer<float> mix (2, juce::jmax (1, length));
    mix.clear();
    const float gain = gainOf (level);
    bool any = false;

    for (auto& l : impl->live)
    {
        if (l.removing || l.id.isEmpty() || l.layer->muted || (int) l.layer->capacity() < length)
            continue;

        for (int ch = 0; ch < 2; ++ch)
            mix.addFrom (ch, 0, l.layer->samples[(size_t) ch].data(), length, gain);

        any = true;
    }

    if (! any || length <= 0)
        return juce::Result::fail (juce::String::fromUTF8 ("Non c'\xc3\xa8 un loop da salvare"));

    return writeWav (file, { mix.getReadPointer (0), mix.getReadPointer (1) }, length, impl->rate);
}

juce::String LooperDevice::takeProblem()        { return std::exchange (impl->problem, {}); }

void LooperDevice::update()
{
    impl->handleUpdateNowIfNeeded();
    impl->timerCallback();
}

} // namespace sonora::devices
