/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "GuitarRig.h"
#include "AudioInputs.h"
#include "Presets.h"
#include "ParameterEdit.h"
#include "Racks.h"
#include "Recording.h"
#include "Session.h"
#include "devices/AmpDevices.h"
#include "devices/LooperDevice.h"

#include <map>

namespace te = tracktion;

namespace sonora::guitar
{

namespace
{
    const juce::Identifier recordModeProperty ("ondariaRecordMode");
    const juce::Identifier guitarProperty ("ondariaGuitar"), soundProperty ("ondariaSound"), signatureProperty ("ondariaSoundSignature");
    constexpr int formatVersion = 1;
    const char* const fileSuffix = ".ondasuono";
    const char* const rootTag = "ONDARIASUONO";
    const juce::Identifier variantsTree ("ONDARIAVARIANTI"), variantTree ("VARIANTE"), currentProperty ("current"),
                           indexProperty ("index"), nameProperty ("name"), modifiedProperty ("modified"), contentProperty ("content");
    const char* const moduleTag = "MODULO";

    bool isEndOfChain (const te::Plugin* p)
    {
        return dynamic_cast<const te::VolumeAndPanPlugin*> (p) != nullptr
            || dynamic_cast<const te::LevelMeterPlugin*> (p) != nullptr
            || dynamic_cast<const te::FreezePointPlugin*> (p) != nullptr;
    }

    /** Posizione nella lista dei plugin dopo l'ultimo modulo. */
    int endOfModules (te::AudioTrack& t)
    {
        int index = 0;

        for (auto p : t.pluginList.getPlugins())
        {
            if (isEndOfChain (p))
                break;

            ++index;
        }

        return index;
    }

    /** I pedali si collegano tra la chitarra e l'ampli. */
    bool goesBeforeAmp (const juce::String& type)
    {
        return type == devices::OverdriveDevice::xmlTypeName || type == devices::NoiseGateDevice::xmlTypeName
            || type == devices::GainDevice::xmlTypeName || type == te::CompressorPlugin::xmlTypeName
            || type == te::PhaserPlugin::xmlTypeName;
    }

    /** Un modulo in un suono: valori per i device, stato intero per i plugin esterni. */
    std::unique_ptr<juce::XmlElement> describe (te::Plugin& p)
    {
        auto e = std::make_unique<juce::XmlElement> (moduleTag);
        e->setAttribute ("type", p.getPluginType());
        e->setAttribute ("enabled", p.isEnabled());

        if (dynamic_cast<te::ExternalPlugin*> (&p) != nullptr)
        {
            p.flushPluginStateToValueTree();
            auto state = p.state.createCopy();
            te::EditItemID::remapIDs (state, nullptr, p.edit);
            e->addChildElement (state.createXml().release());
        }
        else
        {
            presets::write (p, *e);
        }

        return e;
    }

    /** Impronta della catena, per accorgersi che il suono e' stato modificato. */
    juce::String signatureOf (te::AudioTrack& t)
    {
        juce::String text;

        for (auto p : getModules (t))
        {
            text << p->getPluginType() << (p->isEnabled() ? "+" : "-");

            for (auto param : p->getAutomatableParameters())
                text << juce::String (param->getCurrentNormalisedValue(), 3) << ' ';

            if (auto device = dynamic_cast<devices::Device*> (p))
                for (auto& id : device->getExtraData())
                {
                    const auto& value = device->state[id];
                    text << (value.isBinaryData() ? juce::String (value.getBinaryData()->getSize()) : value.toString()) << ' ';
                }
        }

        return juce::String::toHexString (text.hashCode64());
    }

    void markSound (te::AudioTrack& t, const juce::String& name)
    {
        auto um = &t.edit.getUndoManager();
        t.state.setProperty (soundProperty, name, um);
        t.state.setProperty (signatureProperty, signatureOf (t), um);
    }

    juce::String characterOf (const juce::XmlElement& sound)
    {
        for (auto module : sound.getChildWithTagNameIterator (moduleTag))
        {
            if (! module->getBoolAttribute ("enabled", true))
                continue;

            if (module->getStringAttribute ("type") == devices::NamDevice::xmlTypeName)
            {
                auto gear = module->getChildByAttribute ("id", "namGear");

                if (gear == nullptr || ! dsp::NamInfo::isPedal (gear->getStringAttribute ("text").toStdString()))
                    return "NAM";
            }

            if (module->getStringAttribute ("type") != devices::AmpDevice::xmlTypeName)
                continue;

            auto voice = module->getChildByAttribute ("id", "voice");
            const juce::StringArray names { "Pulito", "Crunch", "Alto gain" };
            return names[voice != nullptr ? juce::roundToInt (voice->getDoubleAttribute ("value")) : 1];
        }

        return "Senza ampli";
    }

    std::optional<Sound> readSound (const juce::File& file)
    {
        std::shared_ptr<const juce::XmlElement> xml (juce::parseXML (file));

        if (xml == nullptr || ! xml->hasTagName (rootTag))
            return {};

        return Sound { file.getFileNameWithoutExtension(), characterOf (*xml), file, xml };
    }

    //==============================================================================
    /** Modulo di un suono di partenza: i valori non nominati sono quelli iniziali. */
    struct FactoryModule
    {
        const char* type;
        bool enabled;
        std::vector<std::pair<const char*, double>> values;
    };

    Sound makeFactory (const juce::String& name, const std::vector<FactoryModule>& modules)
    {
        auto xml = std::make_shared<juce::XmlElement> (rootTag);
        xml->setAttribute ("version", formatVersion);

        for (auto& m : modules)
        {
            auto e = xml->createNewChildElement (moduleTag);
            e->setAttribute ("type", m.type);
            e->setAttribute ("enabled", m.enabled);

            for (auto& [id, value] : m.values)
            {
                auto p = e->createNewChildElement ("PARAM");
                p->setAttribute ("id", id);
                p->setAttribute ("value", value);
            }
        }

        return { name, characterOf (*xml), {}, xml };
    }

    struct Recipe
    {
        juce::String name;
        double gate;
        bool compressor;
        double drive;               // 0 = pedale spento
        double driveTone;
        int voice;                  // -1 = ampli e cabinet spenti
        double gain, bass, mid, treble, presence, master;
        int cabinet;
        double mic, highCut;
        double lowGain, midGain, highGain;      // EQ, tutti zero = spento
        double chorus, delayMs, delay, reverb;  // 0 = spento
        double level;                           // dB, perche' i suoni stiano allo stesso volume
    };

    Sound cook (const Recipe& r)
    {
        const bool amp = r.voice >= 0;
        const bool eq = std::abs (r.lowGain) + std::abs (r.midGain) + std::abs (r.highGain) > 0.0;

        return makeFactory (r.name,
        {
            { devices::NoiseGateDevice::xmlTypeName, r.gate > -80.0, { { "threshold", juce::jmax (-80.0, r.gate) } } },
            // Nel compressore del motore soglia e rapporto sono lineari: 0.18 = -15 dB, 0.33 = 3 a 1
            { te::CompressorPlugin::xmlTypeName, r.compressor, { { "threshold", 0.18 }, { "ratio", 0.33 }, { "attack", 15.0 }, { "release", 150.0 }, { "output gain", amp ? 4.0 : r.level } } },
            { devices::OverdriveDevice::xmlTypeName, r.drive > 0.0, { { "drive", r.drive > 0.0 ? r.drive : 4.0 }, { "tone", r.driveTone } } },
            { devices::AmpDevice::xmlTypeName, amp, { { "voice", juce::jmax (0, r.voice) }, { "gain", r.gain }, { "bass", r.bass }, { "mid", r.mid },
                                                      { "treble", r.treble }, { "presence", r.presence }, { "master", r.master } } },
            { devices::CabinetDevice::xmlTypeName, amp, { { "model", r.cabinet }, { "mic", r.mic }, { "highCut", r.highCut },
                                                          { "level", amp ? r.level : 0.0 } } },
            { te::EqualiserPlugin::xmlTypeName, eq, { { "Low-pass freq", 120.0 }, { "Low-pass gain", r.lowGain }, { "Mid freq 1", 700.0 },
                                                      { "Mid gain 1", r.midGain }, { "High-pass freq", 5000.0 }, { "High-pass gain", r.highGain } } },
            { devices::ChorusDevice::xmlTypeName, r.chorus > 0.0, { { "mix", r.chorus > 0.0 ? r.chorus : 40.0 } } },
            { devices::EchoDevice::xmlTypeName, r.delay > 0.0, { { "time", r.delayMs }, { "mix", r.delay > 0.0 ? r.delay : 20.0 } } },
            { te::ReverbPlugin::xmlTypeName, r.reverb > 0.0, { { "room size", 0.45 }, { "damping", 0.5 }, { "wet level", r.reverb > 0.0 ? r.reverb : 0.12 },
                                                               { "dry level", 0.5 }, { "width", 1.0 }, { "mode", 0.0 } } },
        });
    }
}

//==============================================================================
te::AudioTrack* findTrack (te::Edit& edit)
{
    for (auto t : te::getAudioTracks (edit))
        if (t->state[guitarProperty])
            return t;

    return nullptr;
}

te::AudioTrack* ensureTrack (te::Edit& edit)
{
    if (auto t = findTrack (edit))
        return t;

    auto t = session::addTrack (edit);

    if (t == nullptr)
        return nullptr;

    t->state.setProperty (guitarProperty, true, &edit.getUndoManager());
    t->setName ("Chitarra");
    t->setColour (juce::Colour (0xfff2a04a));

    // La chitarra entra da un canale solo: il primo mono, o il primo che c'e'
    const auto choices = recording::getInputChoices (edit);
    juce::String input;

    for (auto& c : choices)
        if (recording::isAudioInputID (c.id) && (input.isEmpty() || ! c.stereo))
        {
            input = c.id;

            if (! c.stereo)
                break;
        }

    recording::setInput (*t, input);
    recording::setNewTakesReplaceOld (*t, true);

    if (auto tuner = edit.getPluginCache().createNewPlugin (devices::TunerDevice::xmlTypeName, {}))
        t->pluginList.insertPlugin (tuner, 0, nullptr);

    [[maybe_unused]] auto result = applySound (*t, getFactorySounds().front());
    return t;
}

te::Plugin::Array getModules (te::AudioTrack& t)
{
    te::Plugin::Array list;
    const auto tuner = getTuner (t);

    for (auto p : t.pluginList.getPlugins())
    {
        if (isEndOfChain (p))
            break;

        if (p != tuner && dynamic_cast<devices::LooperDevice*> (p) == nullptr)
            list.add (p);
    }

    return list;
}

devices::TunerDevice* getTuner (te::AudioTrack& t)
{
    for (auto p : t.pluginList.getPlugins())
    {
        if (isEndOfChain (p))
            break;

        if (auto tuner = dynamic_cast<devices::TunerDevice*> (p))
            return tuner;
    }

    return nullptr;
}

void moveModule (te::AudioTrack& t, te::Plugin& p, int position)
{
    const auto modules = getModules (t);
    const int from = modules.indexOf (&p);
    position = juce::jlimit (0, modules.size() - 1, position);

    if (from < 0 || from == position)
        return;

    // I plugin sono figli dello stato della traccia, insieme ad altro: si conta da li'
    auto parent = p.state.getParent();
    parent.moveChild (parent.indexOf (p.state), parent.indexOf (modules[position]->state), &t.edit.getUndoManager());
}

te::Plugin::Ptr addModule (te::AudioTrack& t, const juce::String& type)
{
    auto plugin = t.edit.getPluginCache().createNewPlugin (type, {});

    if (plugin == nullptr)
        return {};

    int index = endOfModules (t);

    if (goesBeforeAmp (type))
        for (auto p : t.pluginList.getPlugins())
            if (isAmp (*p))
            {
                index = t.pluginList.indexOf (p);
                break;
            }

    t.pluginList.insertPlugin (plugin, index, nullptr);
    return plugin;
}

//==============================================================================
bool isAmp (const te::Plugin& p)
{
    if (auto nam = dynamic_cast<const devices::NamDevice*> (&p))
        return ! nam->isPedal();

    return dynamic_cast<const devices::AmpDevice*> (&p) != nullptr;
}

te::Plugin* getAmp (te::AudioTrack& t)
{
    te::Plugin* first = nullptr;

    for (auto p : getModules (t))
    {
        if (! isAmp (*p))
            continue;

        if (p->isEnabled())
            return p;

        if (first == nullptr)
            first = p;
    }

    return first;
}

namespace
{
    template <typename Type>
    Type* findFirst (te::AudioTrack& t)
    {
        for (auto p : getModules (t))
            if (auto found = dynamic_cast<Type*> (p))
                return found;

        return nullptr;
    }

    void enable (te::Plugin& p, bool on)
    {
        if (p.isEnabled() != on)
            p.setEnabled (on);
    }

    /** Lascia acceso solo l'ampli scelto. */
    void enableOnly (te::AudioTrack& t, te::Plugin& amp)
    {
        for (auto p : getModules (t))
            if (isAmp (*p))
                enable (*p, p == &amp);
    }
}

juce::Result useNamModel (te::AudioTrack& t, const juce::File& file, te::Plugin::Ptr* module)
{
    // Il file si legge prima in un device nuovo: solo allora si sa se e' un ampli o un pedale
    te::Plugin::Ptr created = t.edit.getPluginCache().createNewPlugin (devices::NamDevice::xmlTypeName, {});
    auto fresh = dynamic_cast<devices::NamDevice*> (created.get());

    if (fresh == nullptr)
        return juce::Result::fail ("Non riesco a creare il modulo NAM");

    if (auto r = replaceFile (*fresh, file); r.failed())
        return r;

    const bool pedal = fresh->isPedal();
    devices::NamDevice* target = nullptr;

    for (auto p : getModules (t))
        if (auto nam = dynamic_cast<devices::NamDevice*> (p); nam != nullptr && nam->isPedal() == pedal && target == nullptr)
            target = nam;

    if (target != nullptr)
    {
        // Lo stesso modulo con un altro modello: manopole e automazioni restano, e il suono non si ferma
        target->copyModelFrom (*fresh);
    }
    else
    {
        target = fresh;
        auto old = getAmp (t);

        // Il pedale va prima di tutti gli ampli, anche di quelli spenti: cosi' resta al suo posto se si cambia
        if (pedal)
            for (auto p : getModules (t))
                if (isAmp (*p))
                {
                    old = p;
                    break;
                }

        const auto cabinet = findFirst<devices::CabinetDevice> (t);
        const int index = old != nullptr ? t.pluginList.indexOf (old) + (pedal ? 0 : 1)
                        : cabinet != nullptr ? t.pluginList.indexOf (cabinet) : endOfModules (t);
        t.pluginList.insertPlugin (created, index, nullptr);
    }

    if (module != nullptr)
        *module = target;

    if (pedal)
    {
        enable (*target, true);
        return juce::Result::ok();
    }

    enableOnly (t, *target);

    if (auto cabinet = findFirst<devices::CabinetDevice> (t))
    {
        if (target->includesCabinet())
            enable (*cabinet, false);
        else if (target->needsCabinet())
            enable (*cabinet, true);
    }

    return juce::Result::ok();
}

juce::Result useCabinetFile (te::AudioTrack& t, const juce::File& file, te::Plugin::Ptr* module)
{
    auto cabinet = findFirst<devices::CabinetDevice> (t);
    te::Plugin::Ptr created;

    if (cabinet == nullptr)
    {
        created = addModule (t, devices::CabinetDevice::xmlTypeName);
        cabinet = dynamic_cast<devices::CabinetDevice*> (created.get());

        if (cabinet == nullptr)
            return juce::Result::fail ("Non riesco a creare il cabinet");
    }

    if (auto r = replaceFile (*cabinet, file); r.failed())
    {
        if (created != nullptr)
            created->deleteFromParent();

        return r;
    }

    enable (*cabinet, true);

    if (module != nullptr)
        *module = cabinet;

    return juce::Result::ok();
}

juce::Result replaceFile (te::Plugin& p, const juce::File& file)
{
    const auto source = tone3000::readSource (file);

    if (auto nam = dynamic_cast<devices::NamDevice*> (&p))
        return nam->importModel (file, source, tone3000::Source::fromJson (source).getNamGear());

    if (auto cabinet = dynamic_cast<devices::CabinetDevice*> (&p))
        return cabinet->importImpulse (file, source);

    return juce::Result::fail ("Questo modulo non usa file");
}

const tone3000::Source& getSource (const te::Plugin& p)
{
    static std::map<juce::String, tone3000::Source> read;     // si chiede a ogni ridisegno
    juce::String json;

    if (auto nam = dynamic_cast<const devices::NamDevice*> (&p))
        json = nam->getSource();
    else if (auto cabinet = dynamic_cast<const devices::CabinetDevice*> (&p); cabinet != nullptr && cabinet->usesImported())
        json = cabinet->getSource();

    if (auto found = read.find (json); found != read.end())
        return found->second;

    if (read.size() > 100)
        read.clear();

    return read[json] = tone3000::Source::fromJson (json);
}

void useBuiltInAmp (te::AudioTrack& t, int voice)
{
    const auto old = getAmp (t);
    const auto nam = dynamic_cast<devices::NamDevice*> (old);
    auto amp = findFirst<devices::AmpDevice> (t);

    if (amp == nullptr)
    {
        auto created = t.edit.getPluginCache().createNewPlugin (devices::AmpDevice::xmlTypeName, {});
        const auto cabinet = findFirst<devices::CabinetDevice> (t);
        t.pluginList.insertPlugin (created, old != nullptr ? t.pluginList.indexOf (old)
                                          : cabinet != nullptr ? t.pluginList.indexOf (cabinet) : endOfModules (t), nullptr);
        amp = dynamic_cast<devices::AmpDevice*> (created.get());
    }

    if (amp == nullptr)
        return;

    // Un ampli senza cassa suona aspro: se l'aveva spenta il modello di prima, torna
    if (nam != nullptr && nam->isEnabled() && nam->includesCabinet())
        if (auto cabinet = findFirst<devices::CabinetDevice> (t))
            enable (*cabinet, true);

    enableOnly (t, *amp);
    const float before = amp->voice.getCurrentExplicitValue();
    amp->voice.setParameter ((float) voice, juce::sendNotification);
    parameters::recordChange (amp->voice, before);
}

//==============================================================================
juce::String getModuleName (te::Plugin& p)
{
    if (dynamic_cast<te::CompressorPlugin*> (&p) != nullptr)        return "Compressore";
    if (dynamic_cast<te::EqualiserPlugin*> (&p) != nullptr)         return "EQ";
    if (dynamic_cast<te::ReverbPlugin*> (&p) != nullptr)            return "Riverbero";
    if (dynamic_cast<te::DelayPlugin*> (&p) != nullptr)             return "Delay";
    if (dynamic_cast<te::LowPassPlugin*> (&p) != nullptr)           return "Filtro";
    if (dynamic_cast<devices::NoiseGateDevice*> (&p) != nullptr)    return "Gate";
    if (dynamic_cast<devices::ChorusDevice*> (&p) != nullptr)       return "Chorus";
    if (dynamic_cast<devices::EchoDevice*> (&p) != nullptr)         return "Delay";

    return p.getName();
}

te::AutomatableParameter::Ptr getMainParameter (te::Plugin& p)
{
    static const std::pair<const char*, const char*> mains[] =
    {
        { devices::NoiseGateDevice::xmlTypeName, "threshold" }, { devices::OverdriveDevice::xmlTypeName, "drive" },
        { devices::NamDevice::xmlTypeName, "input" },          { devices::AmpDevice::xmlTypeName, "gain" },            { devices::CabinetDevice::xmlTypeName, "mic" },
        { devices::ChorusDevice::xmlTypeName, "mix" },          { devices::EchoDevice::xmlTypeName, "mix" },
        { devices::GainDevice::xmlTypeName, "gain" },           { te::CompressorPlugin::xmlTypeName, "threshold" },
        { te::ReverbPlugin::xmlTypeName, "wet level" },         { te::EqualiserPlugin::xmlTypeName, "Mid gain 1" }
    };

    for (auto& [type, id] : mains)
        if (p.getPluginType() == type)
            return p.getAutomatableParameterByID (id);

    return p.getNumAutomatableParameters() > 0 ? p.getAutomatableParameter (0) : te::AutomatableParameter::Ptr();
}

juce::String getModuleSummary (te::Plugin& p)
{
    if (auto amp = dynamic_cast<devices::AmpDevice*> (&p))
        return amp->voice.getCurrentValueAsString();

    if (auto& source = getSource (p); source.isValid())
        return source.tone.title;

    if (auto nam = dynamic_cast<devices::NamDevice*> (&p))
        return nam->hasModel() ? nam->getModelName() : juce::String ("Nessun modello");

    if (auto cabinet = dynamic_cast<devices::CabinetDevice*> (&p))
        return cabinet->usesImported() && cabinet->getImportedName().isNotEmpty() ? cabinet->getImportedName()
                                                                                  : cabinet->model.getCurrentValueAsString();

    if (auto echo = dynamic_cast<devices::EchoDevice*> (&p))
        return echo->time.getCurrentValueAsString();

    if (auto eq = dynamic_cast<te::EqualiserPlugin*> (&p))
    {
        int active = 0;

        for (auto id : { "Low-pass gain", "Mid gain 1", "Mid gain 2", "High-pass gain" })
            if (auto param = eq->getAutomatableParameterByID (id); param != nullptr && std::abs (param->getCurrentValue()) > 0.05f)
                ++active;

        return active == 0 ? juce::String ("Piatto") : juce::String (active) + (active == 1 ? " banda" : " bande");
    }

    if (auto reverb = dynamic_cast<te::ReverbPlugin*> (&p))
        return juce::String (juce::roundToInt (reverb->wetParam->getCurrentValue() * 100.0f)) + "%";

    auto main = getMainParameter (p);
    return main != nullptr ? main->getCurrentValueAsStringWithLabel() : juce::String();
}

te::WaveInputDevice* getInputDevice (te::AudioTrack& t)
{
    return recording::findAudioInput (t.edit.engine, recording::getInput (t));
}

//==============================================================================
RecordMode getRecordMode (te::AudioTrack& t)
{
    const auto s = t.state.getProperty (recordModeProperty).toString();
    return s == "di" ? RecordMode::di : s == "sound" ? RecordMode::sound : RecordMode::both;
}

te::AudioTrack* findSoundTrack (te::AudioTrack& guitar)
{
    for (auto t : te::getAudioTracks (guitar.edit))
        if (recording::getInputTrack (*t) == &guitar)
            return t;

    return nullptr;
}

te::AudioTrack* ensureSoundTrack (te::AudioTrack& guitar)
{
    if (auto existing = findSoundTrack (guitar))
        return existing;

    te::AudioTrack::Ptr t = guitar.edit.insertNewAudioTrack (te::TrackInsertPoint (guitar, false), nullptr);

    if (t == nullptr)
        return nullptr;

    t->setName (guitar.getName() + " suono");
    t->setColour (juce::Colour (0xff7c9cff));
    recording::setInputToOutputOf (*t, guitar);
    recording::setNewTakesReplaceOld (*t, true);
    session::ensureGrid (guitar.edit);
    return t.get();
}

bool isListening (const te::AudioTrack& t)
{
    return recording::isExplicitlyArmed (t);
}

bool isHeard (te::AudioTrack& t)
{
    auto device = getInputDevice (t);
    auto context = t.edit.getCurrentPlaybackContext();

    if (device == nullptr || ! device->isEnabled() || ! isListening (t) || context == nullptr || ! context->isPlaybackGraphAllocated())
        return false;

    for (auto instance : t.edit.getAllInputDevices())
        if (&instance->getInputDevice() == device && instance->isLivePlayEnabled (t))
            return true;

    return false;
}

namespace
{
    /** Porta armamento e ascolto delle due tracce al modo scelto. */
    void syncTracks (recording::Recorder& recorder, te::AudioTrack& guitar)
    {
        const auto mode = getRecordMode (guitar);
        recording::setListenOnly (guitar, mode == RecordMode::sound);

        if (auto t = findSoundTrack (guitar))
            recorder.setArmed (*t, isListening (guitar) && mode != RecordMode::di);

        recorder.syncInputs();
    }
}

void setRecordMode (recording::Recorder& recorder, te::AudioTrack& guitar, RecordMode mode)
{
    guitar.state.setProperty (recordModeProperty, mode == RecordMode::di ? "di" : mode == RecordMode::sound ? "sound" : "both", nullptr);
    syncTracks (recorder, guitar);
}

void setListening (recording::Recorder& recorder, te::AudioTrack& guitar, bool on)
{
    recorder.setArmed (guitar, on);
    syncTracks (recorder, guitar);
}

void toggleRecording (recording::Recorder& recorder, te::AudioTrack& guitar, std::function<void (juce::Result)> onDone)
{
    auto& edit = guitar.edit;

    if (edit.getTransport().isRecording())
    {
        // Ci si ferma del tutto e si torna all'inizio: Play fa sentire la presa
        auto sound = findSoundTrack (guitar);
        const auto start = recorder.isRecordingInto (guitar) || sound == nullptr ? recorder.getPunchInTime (guitar) : recorder.getPunchInTime (*sound);
        const auto r = recorder.toggleArrangementRecording();
        edit.getTransport().stop (false, false);

        if (start)
            edit.getTransport().setPosition (*start);

        return onDone (r);
    }

    if (guitar.isFrozen (te::Track::anyFreeze))
        return onDone (juce::Result::fail (juce::String::fromUTF8 ("La chitarra \xc3\xa8 congelata: scongelala per registrare")));

    if (getInputDevice (guitar) == nullptr)
        return onDone (juce::Result::fail (juce::String::fromUTF8 ("Scegli prima l'ingresso della chitarra")));

    const auto mode = getRecordMode (guitar);

    if (! isListening (guitar))
    {
        if (mode == RecordMode::di)
            return recorder.startSilentTake (guitar, std::move (onDone));

        return onDone (juce::Result::fail ("Accendi Ascolto per registrare il suono finito, oppure scegli Solo DI"));
    }

    if (mode != RecordMode::di && findSoundTrack (guitar) == nullptr)
    {
        edit.getUndoManager().beginNewTransaction ("Traccia del suono finito");

        if (ensureSoundTrack (guitar) == nullptr)
            return onDone (juce::Result::fail ("Non riesco a creare la traccia del suono finito"));
    }

    syncTracks (recorder, guitar);
    recorder.startArrangementRecordingSoon (std::move (onDone));
}

//==============================================================================
const std::vector<Sound>& getFactorySounds()
{
    // nome, gate, compr., drive, tono, voce, gain, bassi, medi, alti, presenza, master, cassa, mic, taglio alti, EQ x3, chorus, ms, delay, riverbero, livello
    static const std::vector<Sound> sounds
    {
        cook ({ "Pulito trasparente", -65.0, false, 0.0, 5.0, 0, 3.0, 4.5, 5.0, 6.0, 5.5, 5.0, 1, 2.0, 11000.0, 0.0, 0.0, 0.0,  0.0, 380.0,  0.0, 0.12, 3.0 }),
        cook ({ "Pulito e coro",      -65.0, true,  0.0, 5.0, 0, 3.5, 4.5, 4.5, 6.5, 6.0, 5.0, 1, 2.0, 12000.0, 0.0, 0.0, 0.0, 45.0, 420.0, 18.0, 0.18, 0.0 }),
        cook ({ "Blues al limite",    -62.0, false, 2.5, 5.5, 1, 2.0, 5.0, 6.0, 5.0, 4.5, 5.0, 0, 3.0,  9000.0, 0.0, 0.0, 0.0,  0.0, 380.0,  0.0, 0.14, 0.0 }),
        cook ({ "Rock classico",      -55.0, false, 0.0, 5.0, 1, 6.0, 5.0, 6.5, 5.5, 5.0, 5.0, 2, 3.0,  9000.0, 0.0, 0.0, 0.0,  0.0, 380.0,  0.0, 0.08, -6.5 }),
        cook ({ "Solista lungo",      -58.0, false, 4.0, 6.0, 2, 5.0, 4.5, 6.5, 5.0, 5.0, 5.0, 2, 3.5,  8000.0, 0.0, 1.5, 0.0,  0.0, 420.0, 24.0, 0.16, -9.5 }),
        cook ({ "Metal compatto",     -48.0, false, 1.0, 7.0, 2, 6.5, 5.5, 4.0, 6.0, 6.0, 5.0, 2, 2.5,  8500.0, 0.0, 0.0, 0.0,  0.0, 380.0,  0.0, 0.0, -8.0 }),
        cook ({ "Acustica diretta",   -80.0, true,  0.0, 5.0, -1, 5.0, 5.0, 5.0, 5.0, 5.0, 5.0, 1, 3.0, 9000.0, -2.0, -3.0, 2.0, 0.0, 380.0, 0.0, 0.18, 5.0 })
    };

    return sounds;
}

juce::File getSoundsFolder (te::Engine& engine)
{
    return engine.getPropertyStorage().getAppPrefsFolder().getChildFile ("Suoni");
}

juce::File getSoundFile (te::Engine& engine, const juce::String& name)
{
    const auto legal = juce::File::createLegalFileName (name.trim()).trimCharactersAtStart (". ").trimCharactersAtEnd (". ");
    return legal.isEmpty() ? juce::File() : getSoundsFolder (engine).getChildFile (legal + fileSuffix);
}

std::vector<Sound> getUserSounds (te::Engine& engine)
{
    std::vector<Sound> list;

    for (auto& f : getSoundsFolder (engine).findChildFiles (juce::File::findFiles, false, "*" + juce::String (fileSuffix)))
        if (auto s = readSound (f))
            list.push_back (std::move (*s));

    std::sort (list.begin(), list.end(), [] (const Sound& a, const Sound& b) { return a.name.compareNatural (b.name) < 0; });
    return list;
}

juce::Result applySound (te::AudioTrack& t, const Sound& sound)
{
    if (sound.content == nullptr || ! sound.content->hasTagName (rootTag))
        return juce::Result::fail ("Questo preset non si legge");

    if (sound.content->getIntAttribute ("version") > formatVersion)
        return juce::Result::fail (juce::String::fromUTF8 ("Il preset \xc3\xa8 stato salvato con una versione pi\xc3\xb9 recente di Ondaria"));

    std::vector<const juce::XmlElement*> wanted;

    for (auto e : sound.content->getChildWithTagNameIterator (moduleTag))
        wanted.push_back (e);

    auto modules = getModules (t);
    bool same = modules.size() == (int) wanted.size();

    for (int i = 0; same && i < modules.size(); ++i)
        same = modules[i]->getPluginType() == wanted[(size_t) i]->getStringAttribute ("type") && presets::canHavePresets (*modules[i]);

    juce::StringArray missing;

    if (! same)
    {
        // Le automazioni e le macro dei moduli di prima se ne vanno con loro: annulla le riporta
        std::vector<te::Plugin::Ptr> old;

        for (auto p : modules)
            old.push_back (p);

        for (auto& p : old)
            p->deleteFromParent();

        std::vector<const juce::XmlElement*> created;

        for (auto e : wanted)
        {
            const auto type = e->getStringAttribute ("type");
            te::Plugin::Ptr p;

            if (auto stateXml = e->getChildByName (te::IDs::PLUGIN.toString()))
            {
                auto state = juce::ValueTree::fromXml (*stateXml);
                te::EditItemID::remapIDs (state, nullptr, t.edit);
                p = t.edit.getPluginCache().createNewPlugin (state);
            }
            else
            {
                p = t.edit.getPluginCache().createNewPlugin (type, {});
            }

            if (p == nullptr)
            {
                missing.add (type);
                continue;
            }

            if (auto external = dynamic_cast<te::ExternalPlugin*> (p.get()); external != nullptr && external->isMissing())
                missing.add (external->getName());

            t.pluginList.insertPlugin (p, endOfModules (t), nullptr);
            created.push_back (e);
        }

        wanted = created;
        modules = getModules (t);
    }

    for (int i = 0; i < modules.size() && i < (int) wanted.size(); ++i)
    {
        auto e = wanted[(size_t) i];

        if (presets::canHavePresets (*modules[i]))
            presets::apply (*modules[i], *e);

        if (const bool on = e->getBoolAttribute ("enabled", true); on != modules[i]->isEnabled())
            modules[i]->setEnabled (on);
    }

    markSound (t, sound.name);
    return missing.isEmpty() ? juce::Result::ok()
                             : juce::Result::fail ("\"" + sound.name + "\" caricato, ma manca: " + missing.joinIntoString (", "));
}

namespace
{
    /** La catena com'e' adesso, nel formato dei preset. */
    juce::Result capture (te::AudioTrack& t, juce::XmlElement& xml)
    {
        xml.setAttribute ("version", formatVersion);

        for (auto p : getModules (t))
        {
            if (racks::isRack (*p))
                return juce::Result::fail ("I rack non entrano nei preset: separa \"" + p->getName() + "\" prima di salvare");

            xml.addChildElement (describe (*p).release());
        }

        return juce::Result::ok();
    }
}

juce::Result captureSound (te::AudioTrack& t, const juce::String& name, Sound& sound)
{
    auto xml = std::make_shared<juce::XmlElement> (rootTag);

    if (auto r = capture (t, *xml); r.failed())
        return r;

    sound.name = name;
    sound.content = std::move (xml);
    return juce::Result::ok();
}

juce::Result saveSound (te::AudioTrack& t, const juce::String& name)
{
    const auto file = getSoundFile (t.edit.engine, name);

    if (file == juce::File())
        return juce::Result::fail ("Scrivi un nome per il preset");

    juce::XmlElement xml (rootTag);

    if (auto r = capture (t, xml); r.failed())
        return r;

    if (auto r = file.getParentDirectory().createDirectory(); r.failed())
        return r;

    if (! xml.writeTo (file))
        return juce::Result::fail ("Non riesco a scrivere " + file.getFullPathName());

    markSound (t, file.getFileNameWithoutExtension());
    return juce::Result::ok();
}

juce::String getSoundName (te::AudioTrack& t)
{
    return t.state[soundProperty].toString();
}

bool isSoundModified (te::AudioTrack& t)
{
    return t.state[signatureProperty].toString() != signatureOf (t);
}

//==============================================================================
int getVariant (te::AudioTrack& t)
{
    return juce::jlimit (0, numVariants - 1, (int) t.state.getChildWithName (variantsTree)[currentProperty]);
}

bool hasVariant (te::AudioTrack& t, int index)
{
    return index == getVariant (t) || t.state.getChildWithName (variantsTree).getChildWithProperty (indexProperty, index).isValid();
}

juce::String getVariantSound (te::AudioTrack& t, int index)
{
    return index == getVariant (t) ? getSoundName (t)
                                   : t.state.getChildWithName (variantsTree).getChildWithProperty (indexProperty, index)[nameProperty].toString();
}

juce::Result useVariant (te::AudioTrack& t, int index)
{
    const int current = getVariant (t);

    if (index == current || ! juce::isPositiveAndBelow (index, numVariants))
        return juce::Result::ok();

    // Prima si mette da parte quella in uso: se non si puo', non cambia niente
    juce::XmlElement xml (rootTag);

    if (auto r = capture (t, xml); r.failed())
        return juce::Result::fail (r.getErrorMessage().replace ("preset", "varianti").replace ("salvare", "cambiare"));

    auto um = &t.edit.getUndoManager();
    auto all = t.state.getOrCreateChildWithName (variantsTree, um);
    all.removeChild (all.getChildWithProperty (indexProperty, current), um);
    all.appendChild (juce::ValueTree (variantTree, { { indexProperty, current }, { nameProperty, getSoundName (t) }, { modifiedProperty, isSoundModified (t) },
                                                     { contentProperty, xml.toString (juce::XmlElement::TextFormat().singleLine().withoutHeader()) } }), um);
    all.setProperty (currentProperty, index, um);

    const auto next = all.getChildWithProperty (indexProperty, index);

    if (! next.isValid())
        return juce::Result::ok();

    Sound sound;
    sound.name = next[nameProperty].toString();
    sound.content = juce::parseXML (next[contentProperty].toString());
    const bool wasModified = next[modifiedProperty];
    all.removeChild (next, um);
    const auto result = applySound (t, sound);

    if (wasModified)
        t.state.setProperty (signatureProperty, "-", um);

    return result;
}

void clearVariant (te::AudioTrack& t, int index)
{
    if (auto all = t.state.getChildWithName (variantsTree); all.isValid() && index != getVariant (t))
        all.removeChild (all.getChildWithProperty (indexProperty, index), &t.edit.getUndoManager());
}

} // namespace sonora::guitar
