/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "AmpDevices.h"
#include "NamDevice.h"
#include "session/ParameterEdit.h"

namespace te = tracktion;

namespace sonora::devices
{

namespace
{
    ParameterSpec knob (const char* id, const juce::String& name, float initial = 5.0f)
    {
        return ParameterSpec::continuous (id, name, 0.0f, 10.0f, initial, 0.0f, {}, 1);
    }

    ParameterSpec percent (const char* id, const juce::String& name, float initial, float maximum = 100.0f)
    {
        return ParameterSpec::continuous (id, name, 0.0f, maximum, initial, 0.0f, "%", 0);
    }

    ParameterSpec levelSpec()
    {
        auto s = ParameterSpec::continuous ("level", "Livello", -24.0f, 12.0f, 0.0f, 0.0f, "dB", 1);
        s.showPlus = true;
        return s;
    }

    const juce::Identifier impulseData ("irData"), impulseName ("irName"), impulseSource ("irSource");
    constexpr int importedModel = 4;
}

void registerAmpDevices (te::Engine& engine)
{
    auto& pm = engine.getPluginManager();
    pm.createBuiltInType<OverdriveDevice>();
    pm.createBuiltInType<AmpDevice>();
    pm.createBuiltInType<NamDevice>();
    pm.createBuiltInType<CabinetDevice>();
    pm.createBuiltInType<ChorusDevice>();
    pm.createBuiltInType<EchoDevice>();
}

//==============================================================================
void Oversampler::prepare (double sampleRate, int maxBlockSize)
{
    using Type = juce::dsp::Oversampling<float>;

    const size_t factor = sampleRate < 60000.0 ? 2 : 1;     // potenza di due
    maxBlock = juce::jmax (1, maxBlockSize);
    oversampling = std::make_unique<Type> (2, factor, Type::filterHalfBandPolyphaseIIR, true, true);
    oversampling->initProcessing ((size_t) maxBlock);
    highRate = sampleRate * (double) oversampling->getOversamplingFactor();
    latency = oversampling->getLatencyInSamples() / sampleRate;
}

void Oversampler::reset()
{
    if (oversampling != nullptr)
        oversampling->reset();
}

//==============================================================================
const char* OverdriveDevice::xmlTypeName = "ondariaOverdrive";

OverdriveDevice::OverdriveDevice (te::PluginCreationInfo info)
    : Device (info),
      drive (add (knob ("drive", "Drive", 4.0f))),
      tone (add (knob ("tone", "Tono"))),
      level (add (levelSpec()))
{
}

OverdriveDevice::~OverdriveDevice()
{
    notifyListenersOfDeletion();
}

dsp::Overdrive::Settings OverdriveDevice::settings() const
{
    return { drive.getCurrentValue(), tone.getCurrentValue(), level.getCurrentValue() };
}

void OverdriveDevice::initialise (const te::PluginInitialisationInfo& info)
{
    oversampler.prepare (info.sampleRate, info.blockSizeSamples);
    effect.set (settings());
    effect.prepare (oversampler.getSampleRate());
}

void OverdriveDevice::clear()
{
    oversampler.reset();
    effect.reset();
}

void OverdriveDevice::process (float* left, float* right, int num)
{
    const auto range = juce::FloatVectorOperations::findMinAndMax (left, num);
    inputPeak.push (juce::jmax (-range.getStart(), range.getEnd()));
    effect.set (settings());
    oversampler.process (effect, left, right, num);
}

//==============================================================================
const char* AmpDevice::xmlTypeName = "ondariaAmp";

AmpDevice::AmpDevice (te::PluginCreationInfo info)
    : Device (info),
      voice (add ([] { auto s = ParameterSpec::choice ("voice", "Voce", { "Pulito", "Crunch", "Alto gain" }); s.defaultValue = 1.0f; return s; }())),
      gain (add (knob ("gain", "Gain"))),
      bass (add (knob ("bass", "Bassi"))),
      mid (add (knob ("mid", "Medi"))),
      treble (add (knob ("treble", "Alti"))),
      presence (add (knob ("presence", "Presenza"))),
      master (add (knob ("master", "Master")))
{
}

AmpDevice::~AmpDevice()
{
    notifyListenersOfDeletion();
}

dsp::GuitarAmp::Settings AmpDevice::settings() const
{
    return { (dsp::GuitarAmp::Voice) voice.getChoice(), gain.getCurrentValue(), bass.getCurrentValue(), mid.getCurrentValue(),
             treble.getCurrentValue(), presence.getCurrentValue(), master.getCurrentValue() };
}

void AmpDevice::initialise (const te::PluginInitialisationInfo& info)
{
    oversampler.prepare (info.sampleRate, info.blockSizeSamples);
    effect.set (settings());
    effect.prepare (oversampler.getSampleRate());
}

void AmpDevice::clear()
{
    oversampler.reset();
    effect.reset();
}

void AmpDevice::process (float* left, float* right, int num)
{
    effect.set (settings());
    oversampler.process (effect, left, right, num);
}

//==============================================================================
const char* CabinetDevice::xmlTypeName = "ondariaCabinet";

CabinetDevice::CabinetDevice (te::PluginCreationInfo info)
    : Device (info),
      model (add ([]
      {
          auto s = ParameterSpec::choice ("model", "Cassa", { "1x12 aperta", "2x12 aperta", "4x12 chiusa", "1x15 basso", "File IR" });
          s.defaultValue = 2.0f;
          return s;
      }())),
      mic (add (knob ("mic", "Microfono", 3.0f))),
      lowCut (add (ParameterSpec::continuous ("lowCut", "Taglia bassi", 20.0f, 400.0f, 60.0f, 100.0f, "Hz", 0))),
      highCut (add (ParameterSpec::continuous ("highCut", "Taglia alti", 2000.0f, 18000.0f, 9000.0f, 7000.0f, "Hz", 0))),
      level (add (levelSpec()))
{
    addExtraData (impulseData);
    addExtraData (impulseName);
    addExtraData (impulseSource);
    startTimerHz (15);
}

CabinetDevice::~CabinetDevice()
{
    stopTimer();
    notifyListenersOfDeletion();
}

dsp::CabinetTone::Settings CabinetDevice::settings() const
{
    return { mic.getCurrentValue(), lowCut.getCurrentValue(), highCut.getCurrentValue(), level.getCurrentValue() };
}

void CabinetDevice::initialise (const te::PluginInitialisationInfo& info)
{
    // Caricata prima di prepare, la cassa e' pronta gia' dal primo blocco (serve all'export)
    loadIfNeeded();
    convolution.prepare ({ info.sampleRate, (juce::uint32) juce::jmax (1, info.blockSizeSamples), 2 });
    tone.set (settings());
    tone.prepare (info.sampleRate);
}

void CabinetDevice::clear()
{
    convolution.reset();
    tone.reset();
}

void CabinetDevice::process (float* left, float* right, int num)
{
    if (bypass.load (std::memory_order_relaxed))
        return;

    float* channels[] = { left, right };
    juce::dsp::AudioBlock<float> block (channels, right != nullptr ? 2u : 1u, (size_t) num);
    convolution.process (juce::dsp::ProcessContextReplacing<float> (block));
    tone.set (settings());
    tone.process (left, right, num);
}

bool CabinetDevice::usesImported() const            { return model.getChoice() == importedModel; }
juce::String CabinetDevice::getImportedName() const { return state[impulseName].toString(); }
juce::String CabinetDevice::getSource() const       { return state[impulseSource].toString(); }

void CabinetDevice::valueTreePropertyChanged (juce::ValueTree& v, const juce::Identifier& id)
{
    if (v == state && id == impulseData)
        impulseChanged = true;

    Device::valueTreePropertyChanged (v, id);
}

void CabinetDevice::loadIfNeeded()
{
    const juce::ScopedLock sl (loadLock);
    const bool changed = impulseChanged.exchange (false);
    const int wanted = model.getChoice();

    if (wanted == loadedModel && ! (changed && wanted == importedModel))
        return;

    loadedModel = wanted;
    ++loadCount;
    std::vector<float> left, right;
    double rate = 48000.0;

    if (wanted != importedModel)
    {
        left = dsp::CabinetModel::make ((dsp::CabinetModel::Type) wanted, rate);
    }
    else if (auto data = state[impulseData].getBinaryData())
    {
        std::unique_ptr<juce::AudioFormatReader> reader (juce::FlacAudioFormat().createReaderFor (new juce::MemoryInputStream (*data, false), true));

        if (reader != nullptr && reader->lengthInSamples > 0)
        {
            const auto num = (int) reader->lengthInSamples;
            juce::AudioBuffer<float> audio ((int) reader->numChannels, num);
            reader->read (&audio, 0, num, 0, true, true);
            rate = reader->sampleRate;
            left.assign (audio.getReadPointer (0), audio.getReadPointer (0) + num);

            if (audio.getNumChannels() > 1)
                right.assign (audio.getReadPointer (1), audio.getReadPointer (1) + num);

            dsp::CabinetModel::normalise (left, right.empty() ? nullptr : &right, rate);
        }
    }

    bypass = left.empty();
    response = left;
    responseRate = rate;

    if (left.empty())
        return;

    juce::AudioBuffer<float> audio (right.empty() ? 1 : 2, (int) left.size());
    audio.copyFrom (0, 0, left.data(), (int) left.size());

    if (! right.empty())
        audio.copyFrom (1, 0, right.data(), (int) right.size());

    using Conv = juce::dsp::Convolution;
    convolution.loadImpulseResponse (std::move (audio), rate, right.empty() ? Conv::Stereo::no : Conv::Stereo::yes,
                                     Conv::Trim::no, Conv::Normalise::no);
}

juce::Result CabinetDevice::importImpulse (const juce::File& file, const juce::String& source)
{
    std::unique_ptr<juce::AudioFormatReader> reader (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (file));

    if (reader == nullptr || reader->lengthInSamples < 1 || reader->sampleRate < 8000.0)
        return juce::Result::fail ("Non riesco a leggere " + file.getFileName() + " come file audio");

    // La cassa di una chitarra finisce in pochi decimi di secondo: file molto piu' lunghi sono canzoni
    if (reader->lengthInSamples / reader->sampleRate > 10.0)
        return juce::Result::fail (file.getFileName() + juce::String::fromUTF8 (" \xc3\xa8 troppo lungo per essere l'IR di una cassa"));

    const auto num = (int) reader->lengthInSamples;
    juce::AudioBuffer<float> audio (juce::jmin (2, (int) reader->numChannels), num);
    reader->read (&audio, 0, num, 0, true, true);
    const float peak = audio.getMagnitude (0, num);

    if (peak < 1.0e-6f || ! std::isfinite (peak))
        return juce::Result::fail (file.getFileName() + juce::String::fromUTF8 (" \xc3\xa8 vuoto"));

    // Il silenzio all'inizio sarebbe ritardo mentre si suona
    int start = 0;

    while (start < num - 1 && audio.getMagnitude (start, 1) < peak * 0.003f)
        ++start;

    start = juce::jmax (0, start - 4);
    const int length = juce::jmin (num - start, (int) reader->sampleRate);
    juce::AudioBuffer<float> trimmed (audio.getNumChannels(), length);

    for (int c = 0; c < audio.getNumChannels(); ++c)
        trimmed.copyFrom (c, 0, audio, c, start, length);

    trimmed.applyGain (0.9f / peak);
    trimmed.applyGainRamp (length - juce::jmin (length, 64), juce::jmin (length, 64), 1.0f, 0.0f);

    juce::MemoryBlock data;
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::MemoryOutputStream> (data, false);
    auto writer = juce::FlacAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions()
                                                                       .withSampleRate (reader->sampleRate)
                                                                       .withNumChannels (trimmed.getNumChannels())
                                                                       .withBitsPerSample (24));

    if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (trimmed, 0, length))
        return juce::Result::fail ("Non riesco a convertire " + file.getFileName());

    writer.reset();     // scrive gli ultimi dati nel blocco
    state.setProperty (impulseData, juce::var (std::move (data)), getUndoManager());
    state.setProperty (impulseName, file.getFileNameWithoutExtension(), getUndoManager());
    state.setProperty (impulseSource, source, getUndoManager());

    const float before = model.getCurrentExplicitValue();
    model.setParameter ((float) importedModel, juce::sendNotification);
    parameters::recordChange (model, before);
    return juce::Result::ok();
}

double CabinetDevice::getMagnitude (double hz) const
{
    const juce::ScopedLock sl (loadLock);
    return response.empty() ? 1.0 : dsp::CabinetModel::magnitude (response, responseRate, hz) * dsp::CabinetTone::magnitude (settings(), hz);
}

//==============================================================================
const char* ChorusDevice::xmlTypeName = "ondariaChorus";

ChorusDevice::ChorusDevice (te::PluginCreationInfo info)
    : Device (info),
      rate (add (ParameterSpec::continuous ("rate", juce::String::fromUTF8 ("Velocit\xc3\xa0"), 0.05f, 6.0f, 0.8f, 1.0f, "Hz", 2))),
      depth (add (percent ("depth", juce::String::fromUTF8 ("Profondit\xc3\xa0"), 40.0f))),
      mix (add (percent ("mix", "Mix", 40.0f)))
{
}

ChorusDevice::~ChorusDevice()
{
    notifyListenersOfDeletion();
}

dsp::Chorus::Settings ChorusDevice::settings() const
{
    return { rate.getCurrentValue(), depth.getCurrentValue() / 100.0f, mix.getCurrentValue() / 100.0f };
}

void ChorusDevice::initialise (const te::PluginInitialisationInfo& info)
{
    effect.set (settings());
    effect.prepare (info.sampleRate);
}

void ChorusDevice::process (float* left, float* right, int num)
{
    effect.set (settings());
    effect.process (left, right, num);
}

//==============================================================================
const char* EchoDevice::xmlTypeName = "ondariaEcho";

EchoDevice::EchoDevice (te::PluginCreationInfo info)
    : Device (info),
      time (add (ParameterSpec::continuous ("time", "Tempo", 20.0f, dsp::Echo::maxMs, 380.0f, 400.0f, "ms", 0))),
      feedback (add (percent ("feedback", "Ripetizioni", 35.0f, 90.0f))),
      tone (add (ParameterSpec::continuous ("tone", "Tono", 800.0f, 12000.0f, 4000.0f, 3500.0f, "Hz", 0))),
      mix (add (percent ("mix", "Mix", 25.0f))),
      pingPong (add (ParameterSpec::toggle ("pingPong", "Rimbalzo", "S/D")))
{
}

EchoDevice::~EchoDevice()
{
    notifyListenersOfDeletion();
}

dsp::Echo::Settings EchoDevice::settings() const
{
    return { time.getCurrentValue(), feedback.getCurrentValue() / 100.0f, tone.getCurrentValue(),
             mix.getCurrentValue() / 100.0f, pingPong.isOn() };
}

double EchoDevice::getTailLength() const
{
    // Finche' le ripetizioni scendono sotto i 60 dB
    const double repeats = std::log (0.001) / std::log (juce::jlimit (0.01, 0.9, feedback.getCurrentValue() / 100.0));
    return juce::jmin (30.0, time.getCurrentValue() / 1000.0 * (repeats + 1.0));
}

void EchoDevice::initialise (const te::PluginInitialisationInfo& info)
{
    effect.set (settings());
    effect.prepare (info.sampleRate);
}

void EchoDevice::process (float* left, float* right, int num)
{
    effect.set (settings());
    effect.process (left, right, num);
}

} // namespace sonora::devices
