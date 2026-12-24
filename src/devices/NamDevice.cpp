/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "NamDevice.h"

namespace te = tracktion;

namespace sonora::devices
{

namespace
{
    // Compresso con gzip: un modello comune scende da 400 a 130 KB
    const juce::Identifier modelData ("namData"), modelName ("namName"), modelGear ("namGear"), modelAbout ("namAbout"),
                           modelSource ("namSource");

    constexpr juce::int64 largestFile = 64 * 1024 * 1024;
    constexpr double referenceLoudness = -18.0;         // dB, lo stesso del plugin ufficiale
    constexpr double fadeSeconds = 0.008;

    ParameterSpec decibels (const char* id, const juce::String& name, float range)
    {
        auto s = ParameterSpec::continuous (id, name, -range, range, 0.0f, 0.0f, "dB", 1);
        s.showPlus = true;
        return s;
    }

    ParameterSpec toneKnob (const char* id, const juce::String& name)
    {
        return ParameterSpec::continuous (id, name, 0.0f, 10.0f, 5.0f, 0.0f, {}, 1);
    }

    ParameterSpec normaliseSpec()
    {
        auto s = ParameterSpec::toggle ("normalise", "Volume pari", "=");
        s.defaultValue = 1.0f;
        return s;
    }

    juce::MemoryBlock unzip (const juce::MemoryBlock& zipped)
    {
        juce::MemoryInputStream in (zipped, false);
        juce::GZIPDecompressorInputStream gzip (&in, false, juce::GZIPDecompressorInputStream::gzipFormat);
        juce::MemoryBlock out;
        gzip.readIntoMemoryBlock (out, (juce::pointer_sized_int) largestFile);
        return out;
    }

}

/** Un solo thread per tutti i device: i caricamenti sono rari e brevi. */
struct NamDevice::Loader
{
    juce::ThreadPool pool { juce::ThreadPoolOptions().withThreadName ("Modelli NAM").withNumberOfThreads (1) };
};

//==============================================================================
struct NamDevice::Loaded
{
    std::unique_ptr<dsp::NamModel> model;       ///< nullptr: il suono passa com'e'
    float normalisingGain = 1.0f;
    double latency = 0.0;
};

/** Dove il caricatore lascia i modelli pronti e il thread audio quelli finiti. Il thread audio
    fa solo scambi atomici: non aspetta e non distrugge niente. */
struct NamDevice::Mailbox
{
    ~Mailbox()
    {
        delete ready.load();
        delete finished.load();
    }

    static std::unique_ptr<Loaded> prepare (const juce::var& data, double rate, int block, juce::String& problem)
    {
        auto loaded = std::make_unique<Loaded>();

        if (auto zipped = data.getBinaryData())
        {
            const auto text = unzip (*zipped);
            std::string error;
            loaded->model = dsp::NamModel::load (text.getData(), text.getSize(), error);

            if (loaded->model == nullptr)
            {
                problem = juce::String::fromUTF8 (error.c_str());
                return loaded;
            }

            try
            {
                loaded->model->prepare (rate, block);
            }
            catch (const std::exception& e)
            {
                problem = juce::String::fromUTF8 (e.what());
                loaded->model.reset();
                return loaded;
            }

            loaded->latency = loaded->model->getLatencySamples() / rate;

            if (auto loudness = loaded->model->getInfo().loudness)
                loaded->normalisingGain = (float) juce::Decibels::decibelsToGain (juce::jlimit (-30.0, 30.0, referenceLoudness - *loudness));
        }

        return loaded;
    }

    /** Consegna un modello, se nel frattempo non ne e' stato chiesto un altro. */
    void deliver (std::unique_ptr<Loaded> loaded, const juce::String& newProblem, int version)
    {
        const juce::ScopedLock sl (lock);

        if (version != wantedVersion)
            return;

        problem = newProblem;
        latency = loaded->latency;
        deliveredVersion = version;
        delete ready.exchange (loaded.release());       // uno mai ritirato non l'ha visto nessuno
    }

    std::atomic<Loaded*> ready { nullptr }, finished { nullptr };

    juce::CriticalSection lock;                         // mai preso dal thread audio
    juce::String problem;
    double latency = 0.0;
    int wantedVersion = 0, deliveredVersion = -1;

    static_assert (std::atomic<Loaded*>::is_always_lock_free);
};

//==============================================================================
const char* NamDevice::xmlTypeName = "ondariaNam";

NamDevice::NamDevice (te::PluginCreationInfo info)
    : Device (info),
      input (add (decibels ("input", "Ingresso", 20.0f))),
      bass (add (toneKnob ("bass", "Bassi"))),
      mid (add (toneKnob ("mid", "Medi"))),
      treble (add (toneKnob ("treble", "Alti"))),
      level (add (decibels ("level", "Livello", 24.0f))),
      normalise (add (normaliseSpec())),
      mailbox (std::make_shared<Mailbox>()), loader (std::make_unique<juce::SharedResourcePointer<Loader>>())
{
    for (auto& id : { modelData, modelName, modelGear, modelAbout, modelSource })
        addExtraData (id);

    startTimerHz (10);
}

NamDevice::~NamDevice()
{
    stopTimer();

    {
        const juce::ScopedLock sl (mailbox->lock);
        ++mailbox->wantedVersion;                       // chi sta caricando non consegna piu'
    }

    notifyListenersOfDeletion();
}

std::string NamDevice::getGear() const          { return state[modelGear].toString().toStdString(); }
bool NamDevice::hasModel() const                { return state.hasProperty (modelData); }
juce::String NamDevice::getModelName() const    { return state[modelName].toString(); }
juce::String NamDevice::getAbout() const        { return state[modelAbout].toString(); }
juce::String NamDevice::getSource() const       { return state[modelSource].toString(); }

bool NamDevice::isLoading() const
{
    const juce::ScopedLock sl (mailbox->lock);
    return sampleRate > 0.0 && mailbox->deliveredVersion != mailbox->wantedVersion;
}

juce::String NamDevice::getProblem() const
{
    const juce::ScopedLock sl (mailbox->lock);
    return mailbox->problem;
}

double NamDevice::getLatencySeconds()
{
    const juce::ScopedLock sl (mailbox->lock);
    return mailbox->latency;
}

//==============================================================================
void NamDevice::initialise (const te::PluginInitialisationInfo& info)
{
    const int block = juce::jmax (1, info.blockSizeSamples);
    int version = -1;

    // Un modello gia' pronto per questa frequenza resta: prepararne un altro costa
    if (const juce::ScopedLock sl (mailbox->lock); mailbox->deliveredVersion != mailbox->wantedVersion
                                                    || ! juce::exactlyEqual (info.sampleRate, sampleRate) || block > blockSize)
        version = ++mailbox->wantedVersion;             // un caricamento in corso non consegna piu'

    // Qui il thread audio e' fermo, e si aspetta: l'export deve avere l'ampli dal primo campione
    if (version >= 0)
    {
        sampleRate = info.sampleRate;
        blockSize = block;
        juce::String problem;
        auto loaded = Mailbox::prepare (state[modelData], sampleRate, blockSize, problem);
        mailbox->deliver (std::move (loaded), problem, version);
    }

    next.reset();

    if (auto ready = std::unique_ptr<Loaded> (mailbox->ready.exchange (nullptr)))
        current = std::move (ready);

    knownLatency = getLatencySeconds();
    mono.assign ((size_t) blockSize, 0.0f);
    fade.reset (sampleRate, fadeSeconds);
    fade.setCurrentAndTargetValue (1.0f);
    inputGain.reset (sampleRate, 0.02);
    outputGain.reset (sampleRate, 0.02);
    inputGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (input.getCurrentValue()));
    outputGain.setCurrentAndTargetValue (getOutputGain());
    shownTone = { -1.0f, -1.0f, -1.0f };
    filters[3].highPass (sampleRate, 5.0, 0.707);       // alcuni modelli hanno una componente continua
    clear();
}

void NamDevice::valueTreePropertyChanged (juce::ValueTree& v, const juce::Identifier& id)
{
    if (v == state && id == modelData)
        loadInBackground();

    Device::valueTreePropertyChanged (v, id);
}

void NamDevice::loadInBackground()
{
    int version;
    {
        const juce::ScopedLock sl (mailbox->lock);
        version = ++mailbox->wantedVersion;
    }

    // Prima di suonare ci pensa initialise
    if (sampleRate <= 0.0)
        return;

    (*loader)->pool.addJob ([box = mailbox, data = state[modelData], rate = sampleRate, block = blockSize, version]
    {
        {
            const juce::ScopedLock sl (box->lock);

            if (version != box->wantedVersion)
                return;
        }

        juce::String problem;
        auto loaded = Mailbox::prepare (data, rate, block, problem);
        box->deliver (std::move (loaded), problem, version);
    });
}

void NamDevice::timerCallback()
{
    delete mailbox->finished.exchange (nullptr);

    // Un modello con un'altra frequenza cambia il ritardo: il motore deve riallineare le tracce
    if (const double now = getLatencySeconds(); sampleRate > 0.0 && ! juce::approximatelyEqual (now, knownLatency))
    {
        knownLatency = now;
        edit.restartPlayback();
    }
}

//==============================================================================
void NamDevice::clear()
{
    // La memoria del modello e' di pochi millesimi, e si svuota da sola
    for (auto& f : filters)
        f.reset();
}

float NamDevice::getOutputGain() const
{
    return juce::Decibels::decibelsToGain (level.getCurrentValue()) * (normalise.isOn() && current != nullptr ? current->normalisingGain : 1.0f);
}

void NamDevice::updateTone()
{
    const std::array<float, 3> now { bass.getCurrentValue(), mid.getCurrentValue(), treble.getCurrentValue() };

    if (now == shownTone)
        return;

    shownTone = now;
    const auto db = [] (float knob) { return (double) (knob - 5.0f) * 2.4; };
    filters[0].lowShelf (sampleRate, 150.0, db (now[0]));
    filters[1].peak (sampleRate, 600.0, 0.7, db (now[1]));
    filters[2].highShelf (sampleRate, 2500.0, db (now[2]));
}

void NamDevice::process (float* left, float* right, int numSamples)
{
    if (mono.empty())
        return;

    for (int done = 0; done < numSamples;)
    {
        const int num = juce::jmin ((int) mono.size(), numSamples - done);
        float* const l = left + done;
        float* const r = right != nullptr ? right + done : nullptr;

        // Si ritira solo se quello di prima ha dove andare: finche' il thread dei messaggi e'
        // occupato si continua col vecchio, senza silenzi
        if (next == nullptr && mailbox->finished.load (std::memory_order_acquire) == nullptr)
            next.reset (mailbox->ready.exchange (nullptr, std::memory_order_acq_rel));

        // Col volume a zero si scambiano
        if (next != nullptr && ! fade.isSmoothing() && juce::exactlyEqual (fade.getCurrentValue(), 0.0f))
        {
            mailbox->finished.store (current.release(), std::memory_order_release);
            current = std::move (next);

            for (auto& f : filters)
                f.reset();
        }

        fade.setTargetValue (next != nullptr ? 0.0f : 1.0f);
        const bool playing = current != nullptr && current->model != nullptr;

        if (playing)
        {
            updateTone();
            inputGain.setTargetValue (juce::Decibels::decibelsToGain (input.getCurrentValue()));
            outputGain.setTargetValue (getOutputGain());

            for (int i = 0; i < num; ++i)
                mono[(size_t) i] = (r != nullptr ? 0.5f * (l[i] + r[i]) : l[i]) * inputGain.getNextValue();

            current->model->process (mono.data(), num);

            for (int i = 0; i < num; ++i)
            {
                float v = mono[(size_t) i];

                for (auto& f : filters)
                    v = f.process (v);

                l[i] = v * outputGain.getNextValue() * fade.getNextValue();
            }

            if (r != nullptr)
                std::copy (l, l + num, r);
        }
        else if (fade.isSmoothing() || fade.getTargetValue() < 1.0f)
        {
            for (int i = 0; i < num; ++i)
            {
                const float g = fade.getNextValue();
                l[i] *= g;

                if (r != nullptr)
                    r[i] *= g;
            }
        }

        done += num;
    }
}

//==============================================================================
void NamDevice::copyModelFrom (const NamDevice& other)
{
    for (auto& id : { modelName, modelGear, modelAbout, modelSource, modelData })
        state.setProperty (id, other.state[id], getUndoManager());
}

juce::Result NamDevice::importModel (const juce::File& file, const juce::String& source, const juce::String& gear)
{
    const auto fail = [&file] (const juce::String& why)
    {
        return juce::Result::fail (juce::String::fromUTF8 ("Non riesco a usare ") + file.getFileName() + ": " + why);
    };

    if (file.getSize() > largestFile)
        return fail (juce::String::fromUTF8 ("\xc3\xa8 troppo grande per essere un modello NAM"));

    juce::MemoryBlock text;

    if (! file.loadFileAsData (text))
        return fail ("non si legge");

    // Costruirlo davvero e' l'unico modo per sapere se funziona
    std::string error;
    const auto model = dsp::NamModel::load (text.getData(), text.getSize(), error);

    if (model == nullptr)
        return fail (juce::String::fromUTF8 (error.c_str()));

    juce::MemoryBlock zipped;
    {
        juce::MemoryOutputStream out (zipped, false);
        juce::GZIPCompressorOutputStream gzip (out, 6, juce::GZIPCompressorOutputStream::windowBitsGZIP);
        gzip.write (text.getData(), text.getSize());
    }

    const auto& info = model->getInfo();
    juce::StringArray about;
    about.add ((juce::String::fromUTF8 (info.make.c_str()) + " " + juce::String::fromUTF8 (info.model.c_str())).trim());

    if (! info.author.empty())
        about.add ("di " + juce::String::fromUTF8 (info.author.c_str()));

    about.removeEmptyStrings();

    auto um = getUndoManager();
    state.setProperty (modelName, file.getFileNameWithoutExtension(), um);
    state.setProperty (modelGear, gear.isNotEmpty() ? gear : juce::String::fromUTF8 (info.gear.c_str()), um);
    state.setProperty (modelAbout, about.joinIntoString (", "), um);
    state.setProperty (modelSource, source, um);
    state.setProperty (modelData, juce::var (std::move (zipped)), um);
    return juce::Result::ok();
}

} // namespace sonora::devices
