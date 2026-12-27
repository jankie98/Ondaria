/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "MidiMap.h"
#include "Groups.h"

#include "Chain.h"
#include "GuitarRig.h"
#include "Names.h"
#include "ParameterEdit.h"
#include "Racks.h"
#include "Session.h"

namespace te = tracktion;

namespace sonora::midimap
{

namespace
{
    const juce::Identifier listTree ("ONDARIAMIDI"), bindingTree ("ASSOCIAZIONE");
    const juce::Identifier idProperty ("id"), deviceProperty ("device"), channelProperty ("channel"), kindProperty ("kind"), numberProperty ("number"),
                           targetProperty ("target"), nameProperty ("name"), modeProperty ("mode"), curveProperty ("curve"), minimumProperty ("minimum"),
                           maximumProperty ("maximum"), takeoverProperty ("takeover");
    const juce::String settingsKey ("ondariaAssociazioniMidi");
    const juce::String dot = juce::String::fromUTF8 (" \xc2\xb7 ");

    // Nei progetti finiscono questi nomi, non i numeri degli enum
    const juce::StringArray sourceKinds { "cc", "note", "program", "bend" };
    const juce::StringArray modeKeys { "absolute", "toggle", "hold", "encoder127", "encoder63", "encoder65" };
    const juce::StringArray curveKeys { "linear", "gentle", "quick" };

    constexpr juce::uint32 gestureMs = 600;         ///< fermo da tanto: il movimento e' finito
    constexpr juce::uint32 bankMs = 80;             ///< il programma segue la scelta del banco
    constexpr float reached = 0.02f;                ///< abbastanza vicino da agganciare
    constexpr float unmoved = 0.004f;

    template <typename Enum>
    Enum enumFrom (const juce::StringArray& keys, const juce::var& v)
    {
        return (Enum) juce::jmax (0, keys.indexOf (v.toString()));
    }

    Binding read (const juce::ValueTree& v)
    {
        Binding b;
        b.id = v[idProperty];
        b.source = { v[deviceProperty].toString(), v[channelProperty], enumFrom<Source::Kind> (sourceKinds, v[kindProperty]), v[numberProperty] };
        b.target = v[targetProperty].toString();
        b.name = v[nameProperty].toString();
        b.mode = enumFrom<Mode> (modeKeys, v[modeProperty]);
        b.curve = enumFrom<Curve> (curveKeys, v[curveProperty]);
        b.minimum = juce::jlimit (0.0f, 1.0f, (float) v.getProperty (minimumProperty, 0.0f));
        b.maximum = juce::jlimit (0.0f, 1.0f, (float) v.getProperty (maximumProperty, 1.0f));
        b.takeover = v.getProperty (takeoverProperty, true);
        return b;
    }

    void write (juce::ValueTree v, const Binding& b, juce::UndoManager* um)
    {
        v.setProperty (idProperty, b.id, um);
        v.setProperty (deviceProperty, b.source.device, um);
        v.setProperty (channelProperty, b.source.channel, um);
        v.setProperty (kindProperty, sourceKinds[(int) b.source.kind], um);
        v.setProperty (numberProperty, b.source.number, um);
        v.setProperty (targetProperty, b.target, um);
        v.setProperty (nameProperty, b.name, um);
        v.setProperty (modeProperty, modeKeys[(int) b.mode], um);
        v.setProperty (curveProperty, curveKeys[(int) b.curve], um);
        v.setProperty (minimumProperty, b.minimum, um);
        v.setProperty (maximumProperty, b.maximum, um);
        v.setProperty (takeoverProperty, b.takeover, um);
    }

    /** Quello che manda il comando, da 0 a 1. */
    float normalised (const Source& s, int value)
    {
        return juce::jlimit (0.0f, 1.0f, (float) value / (s.kind == Source::Kind::pitchBend ? 16383.0f : 127.0f));
    }

    bool isEncoder (Mode m)     { return m == Mode::encoder127 || m == Mode::encoder63 || m == Mode::encoder65; }

    /** La traccia, o il rack, in cui si trova un device. */
    juce::String placeName (te::Plugin& p)
    {
        if (auto rack = racks::getContainingRack (p))
            return rack->rackName.get();

        if (auto t = p.getOwnerTrack())
            return t->getName();

        return {};
    }

    juce::String join (const juce::String& a, const juce::String& b)
    {
        return a.isEmpty() ? b : b.isEmpty() ? a : a + dot + b;
    }

    /** "guitar/<tipo>/<quale>" per i moduli di Ondaria sulla traccia della chitarra. Rack e plugin
        esterni non si riconoscono dal tipo: per loro vale l'identificativo. */
    juce::String guitarModuleID (te::Plugin& p)
    {
        auto track = dynamic_cast<te::AudioTrack*> (p.getOwnerTrack());

        if (track == nullptr || p.isInRack() || racks::isRack (p) || dynamic_cast<te::ExternalPlugin*> (&p) != nullptr
             || track != guitar::findTrack (p.edit))
            return {};

        // Il volume d'uscita, quello di un pedale di espressione
        if (&p == track->getVolumePlugin())
            return "guitar/" + p.getPluginType() + "/uscita";

        int index = 0;

        for (auto m : guitar::getModules (*track))
        {
            if (m == &p)
                return "guitar/" + p.getPluginType() + "/" + juce::String (index);

            if (m->getPluginType() == p.getPluginType())
                ++index;
        }

        return {};
    }

    te::Plugin::Ptr findGuitarModule (te::Edit& edit, const juce::String& type, const juce::String& which)
    {
        auto track = guitar::findTrack (edit);

        if (track != nullptr && which == "uscita")
            return track->getVolumePlugin();

        int index = which.getIntValue();

        if (track != nullptr)
            for (auto m : guitar::getModules (*track))
                if (m->getPluginType() == type && ! racks::isRack (*m) && --index < 0)
                    return m;

        return {};
    }

    /** Un parametro di un device, o la sua accensione se paramID e' vuoto. */
    std::optional<Target> findInPlugin (const te::Plugin::Ptr& plugin, const juce::String& paramID)
    {
        Target t;

        if (paramID.isEmpty())
        {
            t.kind = Kind::onOff;
            t.name = join (placeName (*plugin), names::of (*plugin) + " acceso");
            t.isOn = [plugin] { return plugin->isEnabled(); };
            t.setOn = [plugin] (bool on)
            {
                plugin->edit.getUndoManager().beginNewTransaction ("Accendi o spegni " + names::of (*plugin));
                plugin->setEnabled (on);
            };
            return t;
        }

        t.param = plugin->getAutomatableParameterByID (paramID);

        if (t.param == nullptr)
            return {};

        const bool mixer = dynamic_cast<te::VolumeAndPanPlugin*> (plugin.get()) != nullptr;
        t.kind = Kind::value;
        t.numStates = t.param->isDiscrete() ? t.param->getNumberOfStates() : 0;
        t.name = join (placeName (*plugin), mixer ? t.param->getParameterName() : names::of (*plugin) + ": " + t.param->getParameterName());

        if (te::RackType::Ptr rack = racks::getContainingRack (*plugin))
            t.blocked = [rack, p = t.param]
            {
                const int macro = racks::getMacroFor (*rack, *p);
                return macro >= 0 ? "la muove " + racks::getMacroName (*rack, macro) : juce::String();
            };

        return t;
    }

    // Il Router vivo: il motore non sa a chi consegnare i messaggi
    juce::CriticalSection& instanceLock()
    {
        static juce::CriticalSection l;
        return l;
    }

    Router* instance = nullptr;
}

bool intercept (const juce::String& device, const juce::MidiMessage& m)
{
    const juce::ScopedLock sl (instanceLock());
    return instance != nullptr && instance->handleMessage (device, m);
}

//==============================================================================
juce::String Source::getName() const
{
    switch (kind)
    {
        case Kind::controller:  return "CC " + juce::String (number);
        case Kind::note:        return "Nota " + juce::MidiMessage::getMidiNoteName (number, true, true, 3);
        case Kind::program:     return "Programma " + juce::String (number + 1);
        case Kind::pitchBend:   return "Pitch bend";
    }

    return {};
}

std::optional<Source> Source::from (const juce::String& device, const juce::MidiMessage& m)
{
    if (m.getChannel() == 0)
        return {};

    Source s { device, m.getChannel(), Kind::controller, 0 };

    if (m.isNoteOnOrOff())
    {
        s.kind = Kind::note;
        s.number = m.getNoteNumber();
        return s;
    }

    // Dal 120 in su non sono comandi fisici: "spegni tutte le note" e simili
    if (m.isController() && m.getControllerNumber() < 120)
    {
        s.number = m.getControllerNumber();
        return s;
    }

    if (m.isProgramChange())
    {
        s.kind = Kind::program;
        s.number = m.getProgramChangeNumber();
        return s;
    }

    if (m.isPitchWheel())
    {
        s.kind = Kind::pitchBend;
        return s;
    }

    return {};
}

//==============================================================================
float Target::getValue() const
{
    return param != nullptr ? param->getCurrentNormalisedValue() : get != nullptr ? get() : 0.0f;
}

juce::String Target::getText() const
{
    if (text != nullptr)
        return text();

    return param != nullptr ? param->getCurrentValueAsStringWithLabel() : juce::String (juce::roundToInt (getValue() * 100.0f)) + "%";
}

namespace targets
{
    juce::String command (const juce::String& name)             { return "cmd/" + name; }

    juce::String parameter (te::AutomatableParameter& p)
    {
        // Una macro non sta in un device: il suo identificativo basta
        if (dynamic_cast<te::MacroParameter*> (&p) != nullptr)
            return "macro/" + p.paramID;

        auto plugin = p.getPlugin();

        if (plugin == nullptr)
            return {};

        const auto module = guitarModuleID (*plugin);
        return (module.isNotEmpty() ? module : "param/" + plugin->itemID.toString()) + "/" + p.paramID;
    }

    juce::String send (te::Track& t, int bus)      { return "send/" + t.itemID.toString() + "/" + juce::String (bus); }
    juce::String mute (te::Track& t)               { return "mute/" + t.itemID.toString(); }
    juce::String solo (te::Track& t)               { return "solo/" + t.itemID.toString(); }
    juce::String arm (te::AudioTrack& t)                { return "arm/" + t.itemID.toString(); }
    juce::String stop (te::Track& t)               { return "stop/" + t.itemID.toString(); }

    juce::String power (te::Plugin& p)
    {
        const auto module = guitarModuleID (p);
        return module.isNotEmpty() ? module + "/#power" : "power/" + p.itemID.toString();
    }

    juce::String slot (te::Track& t, int scene)    { return "slot/" + t.itemID.toString() + "/" + juce::String (scene); }
    juce::String scene (int index)                      { return "scene/" + juce::String (index); }

    bool isGlobal (const juce::String& target)          { return target.startsWith ("cmd/") || target.startsWith ("guitar/"); }
}

//==============================================================================
std::vector<Mode> getModes (Kind k, Source::Kind s)
{
    const bool button = s == Source::Kind::note || s == Source::Kind::program;

    if (k == Kind::trigger)
        return { Mode::toggle };

    // Un cambio di programma non ha un rilascio
    if (s == Source::Kind::program)
        return { Mode::toggle };

    if (k == Kind::onOff || button)
        return { Mode::toggle, Mode::hold };

    if (s == Source::Kind::pitchBend)
        return { Mode::absolute };

    return { Mode::absolute, Mode::toggle, Mode::hold, Mode::encoder127, Mode::encoder63, Mode::encoder65 };
}

juce::String getModeName (Mode m)
{
    switch (m)
    {
        case Mode::absolute:    return "Manopola, fader o pedale";
        case Mode::toggle:      return "Pulsante: ogni pressione cambia";
        case Mode::hold:        return juce::String::fromUTF8 ("Pulsante: solo finch\xc3\xa9 \xc3\xa8 premuto");
        case Mode::encoder127:  return "Senza fine (1 / 127)";
        case Mode::encoder63:   return "Senza fine (65 / 63)";
        case Mode::encoder65:   return "Senza fine (1 / 65)";
    }

    return {};
}

juce::String getCurveName (Curve c)
{
    return c == Curve::linear ? "Lineare" : c == Curve::gentle ? "Lenta all'inizio" : "Veloce all'inizio";
}

float applyCurve (Curve c, float x)
{
    return c == Curve::linear ? x : c == Curve::gentle ? x * x : 1.0f - (1.0f - x) * (1.0f - x);
}

int getEncoderSteps (Mode m, int value)
{
    switch (m)
    {
        case Mode::encoder127:  return value < 64 ? value : value - 128;
        case Mode::encoder63:   return value - 64;
        case Mode::encoder65:   return value < 64 ? value : 64 - value;
        case Mode::absolute:
        case Mode::toggle:
        case Mode::hold:        break;
    }

    return 0;
}

//==============================================================================
/** Un'associazione col suo bersaglio trovato, e quello che serve ricordare tra un messaggio e l'altro. */
struct Router::Active
{
    Binding binding;
    Target target;

    std::optional<int> lastValue;               ///< l'ultimo arrivato
    std::optional<float> lastWanted;            ///< dove portava l'ultima posizione della manopola
    float lastSet = -1.0f;                      ///< dove l'abbiamo lasciato
    float position = 0.0f;                      ///< delle manopole senza fine, anche tra uno scatto e l'altro
    bool engaged = false;

    bool moving = false;                        ///< dentro un gesto
    float before = 0.0f;                        ///< valore vero all'inizio del gesto
    juce::uint32 lastMove = 0;
};

Router::Router (te::Engine& e) : engine (e), global (listTree)
{
    if (auto xml = engine.getPropertyStorage().getPropertiesFile().getXmlValue (settingsKey))
        if (auto saved = juce::ValueTree::fromXml (*xml); saved.hasType (listTree))
            global = saved;

    global.addListener (this);
    startTimer (250);

    const juce::ScopedLock sl (instanceLock());
    instance = this;
}

Router::~Router()
{
    {
        const juce::ScopedLock sl (instanceLock());

        if (instance == this)
            instance = nullptr;
    }

    stopTimer();
    cancelPendingUpdate();
    setEdit (nullptr);
    global.removeListener (this);
}

void Router::setEdit (te::Edit* e)
{
    stopLearning();

    for (auto& a : active)
        endGesture (*a);

    active.clear();

    if (edit != nullptr)
        projectState.removeListener (this);

    edit = e;
    projectState = edit != nullptr ? edit->state : juce::ValueTree();

    if (edit != nullptr)
        projectState.addListener (this);

    changed();
}

//==============================================================================
void Router::addCommand (const juce::String& name, Target t)
{
    commands.emplace_back (targets::command (name), std::move (t));
    stale = true;
}

std::vector<Router::CommandInfo> Router::getCommands() const
{
    std::vector<CommandInfo> result;

    for (auto& [id, t] : commands)
        result.push_back ({ id, t.name });

    return result;
}

std::optional<Target> Router::find (const juce::String& id) const
{
    if (id.startsWith ("cmd/"))
    {
        for (auto& [name, command] : commands)
        {
            if (name != id)
                continue;

            auto t = command;

            if (const auto resolve = std::exchange (t.create, nullptr))
                t.param = resolve();

            return t;
        }

        return {};
    }

    if (edit == nullptr)
        return {};

    const auto kind = id.upToFirstOccurrenceOf ("/", false, false);
    const auto rest = id.fromFirstOccurrenceOf ("/", false, false);
    const auto owner = rest.upToFirstOccurrenceOf ("/", false, false);
    const auto detail = rest.fromFirstOccurrenceOf ("/", false, false);
    Target t;

    if (kind == "scene")
    {
        const int index = rest.getIntValue();
        auto scenes = edit->getSceneList().getScenes();

        if (! juce::isPositiveAndBelow (index, scenes.size()))
            return {};

        const auto name = scenes[index]->name.get();
        t.name = "Lancia " + (name.isNotEmpty() ? name : "Scena " + juce::String (index + 1));
        t.fire = [e = edit, index] { session::launchScene (*e, index); };
        return t;
    }

    if (kind == "guitar")
    {
        const auto parts = juce::StringArray::fromTokens (rest, "/", {});
        auto module = findGuitarModule (*edit, parts[0], parts[1]);
        const auto what = rest.fromFirstOccurrenceOf ("/", false, false).fromFirstOccurrenceOf ("/", false, false);
        return module != nullptr ? findInPlugin (module, what == "#power" ? juce::String() : what) : std::nullopt;
    }

    const auto itemID = te::EditItemID::fromString (owner);

    if (! itemID.isValid())
        return {};

    if (kind == "macro")
    {
        auto macro = te::getMacroParameterForID (*edit, itemID);

        if (macro == nullptr)
            return {};

        t.kind = Kind::value;
        t.param = macro.get();
        t.name = macro->macroName.get();

        for (auto rack : edit->getRackList().getTypes())
            if (rack->getMacroParameters().contains (macro.get()))
                t.name = join (rack->rackName.get(), t.name);

        return t;
    }

    if (kind == "param" || kind == "power")
    {
        auto plugin = edit->getPluginCache().getPluginFor (itemID);

        // Un device tolto resta vivo per annulla, ma non sta piu' da nessuna parte
        if (plugin == nullptr || ! plugin->state.isAChildOf (edit->state))
            return {};

        return findInPlugin (plugin, kind == "power" ? juce::String() : detail);
    }

    te::Track::Ptr track = te::findTrackForID (*edit, itemID);

    if (track == nullptr || ! (track->isAudioTrack() || track->isFolderTrack()))
        return {};

    if (kind == "send")
    {
        const int bus = detail.getIntValue();

        if (! chain::canSend (*track))
            return {};

        bool exists = false;

        for (auto r : chain::getReturnTracks (*edit))
            exists = exists || session::getReturnBus (*r) == bus;

        if (! exists)
            return {};

        t.kind = Kind::value;
        t.name = join (track->getName(), "Mandata " + session::busName (bus));

        if (auto send = chain::getSend (*track, bus))
            t.param = send->gain;
        else
            t.create = [track, bus]() -> te::AutomatableParameter::Ptr
            {
                // La mandata nasce appena si apre
                chain::setSendDb (*track, bus, chain::silentSendDb + 0.1f);
                auto s = chain::getSend (*track, bus);
                return s != nullptr ? s->gain : nullptr;
            };

        t.text = [track, bus]
        {
            const auto db = chain::getSendDb (*track, bus);
            return db <= chain::silentSendDb ? juce::String ("chiusa") : juce::String (db, 1) + " dB";
        };
        return t;
    }

    if (kind == "mute" || kind == "solo")
    {
        const bool mute = kind == "mute";
        t.kind = Kind::onOff;
        t.name = join (track->getName(), mute ? "Muto" : "Solo");
        t.isOn = [track, mute] { return mute ? track->isMuted (false) : track->isSolo (false); };
        t.setOn = [track, mute] (bool on) { mute ? track->setMute (on) : track->setSolo (on); };
        return t;
    }

    if (te::FolderTrack::Ptr group = dynamic_cast<te::FolderTrack*> (track.get()))
    {
        if (kind == "stop")
        {
            t.name = join (group->getName(), "Ferma le clip");
            t.fire = [group] { groups::stop (*group); };
            return t;
        }

        if (const int index = detail.getIntValue(); kind == "slot" && index < edit->getSceneList().getNumScenes())
        {
            t.name = join (group->getName(), "Scena " + juce::String (index + 1));
            t.fire = [group, index] { groups::launchScene (*group, index); };
            return t;
        }

        return {};
    }

    te::AudioTrack::Ptr audioTrack = dynamic_cast<te::AudioTrack*> (track.get());

    if (kind == "arm" && onArm != nullptr && isArmed != nullptr && ! session::getReturnBus (*audioTrack))
    {
        t.kind = Kind::onOff;
        t.name = join (track->getName(), "Arma");
        t.isOn = [this, audioTrack] { return isArmed (*audioTrack); };
        t.setOn = [this, audioTrack] (bool on) { onArm (*audioTrack, on); };
        return t;
    }

    if (kind == "stop")
    {
        t.name = join (track->getName(), "Ferma le clip");
        t.fire = [audioTrack] { session::stopTrack (*audioTrack); };
        return t;
    }

    if (kind == "slot")
    {
        const int index = detail.getIntValue();
        auto slot = session::getSlot (*audioTrack, index);

        if (slot == nullptr)
            return {};

        auto clip = slot->getClip();
        t.name = join (track->getName(), clip != nullptr ? clip->getName() : "Slot " + juce::String (index + 1));
        t.fire = [this, audioTrack, index]
        {
            if (onSlot != nullptr)
                return onSlot (*audioTrack, index);

            if (auto s = session::getSlot (*audioTrack, index); s != nullptr && s->getClip() != nullptr)
                session::launchClip (*s->getClip());
        };
        return t;
    }

    return {};
}

//==============================================================================
juce::ValueTree Router::listFor (bool isGlobal, bool create) const
{
    if (isGlobal)
        return global;

    if (edit == nullptr)
        return {};

    return create ? edit->state.getOrCreateChildWithName (listTree, undoFor (false)) : edit->state.getChildWithName (listTree);
}

juce::UndoManager* Router::undoFor (bool isGlobal) const
{
    return isGlobal || edit == nullptr ? nullptr : &edit->getUndoManager();
}

std::vector<Binding> Router::getBindings() const
{
    std::vector<Binding> result;

    for (const bool isGlobal : { false, true })
        for (auto v : listFor (isGlobal, false))
            result.push_back (read (v));

    return result;
}

std::vector<Binding> Router::getBindingsFor (const juce::String& target) const
{
    auto all = getBindings();
    all.erase (std::remove_if (all.begin(), all.end(), [&] (auto& b) { return b.target != target; }), all.end());
    return all;
}

int Router::bind (const Source& source, const juce::String& targetID)
{
    const auto target = find (targetID);

    if (! target.has_value())
        return 0;

    const bool isGlobal = targets::isGlobal (targetID);
    auto um = undoFor (isGlobal);

    if (um != nullptr)
        um->beginNewTransaction ("Associa MIDI: " + target->name);

    auto list = listFor (isGlobal, true);
    Binding b;
    int highest = 0;

    for (int i = list.getNumChildren(); --i >= 0;)
    {
        const auto old = read (list.getChild (i));
        highest = juce::jmax (highest, std::abs (old.id));

        if (old.target != targetID)
            continue;

        // Un altro comando fisico per lo stesso bersaglio: intervallo e curva restano quelli scelti
        b = old;
        list.removeChild (i, um);
    }

    const auto oldMode = b.id != 0 ? std::optional<Mode> (b.mode) : std::nullopt;
    const auto modes = getModes (target->kind, source.kind);
    b.id = (highest + 1) * (isGlobal ? -1 : 1);
    b.source = source;
    b.target = targetID;
    b.name = target->name;
    b.mode = oldMode.has_value() && std::find (modes.begin(), modes.end(), *oldMode) != modes.end() ? *oldMode : modes.front();

    juce::ValueTree v (bindingTree);
    write (v, b, nullptr);
    list.appendChild (v, um);
    rebuild();
    return b.id;
}

void Router::update (const Binding& b)
{
    auto v = listFor (b.isGlobal(), false).getChildWithProperty (idProperty, b.id);

    if (! v.isValid())
        return;

    auto um = undoFor (b.isGlobal());
    const auto now = juce::Time::getMillisecondCounter();
    const bool sameGesture = std::exchange (lastUpdated, b.id) == b.id && now - lastUpdateTime < gestureMs;
    lastUpdateTime = now;

    if (um != nullptr && ! sameGesture)
        um->beginNewTransaction ("Associazione MIDI");

    write (v, b, um);
    rebuild();
}

void Router::remove (int id)
{
    auto list = listFor (id < 0, false);
    auto v = list.getChildWithProperty (idProperty, id);

    if (! v.isValid())
        return;

    auto um = undoFor (id < 0);

    if (um != nullptr)
        um->beginNewTransaction ("Togli associazione MIDI");

    list.removeChild (v, um);
    rebuild();
}

//==============================================================================
void Router::changed()
{
    stale = true;
    triggerAsyncUpdate();
}

void Router::valueTreePropertyChanged (juce::ValueTree& v, const juce::Identifier&)
{
    if (v.hasType (bindingTree))
        changed();
}

void Router::valueTreeChildAdded (juce::ValueTree& parent, juce::ValueTree& child)
{
    if (parent.hasType (listTree) || child.hasType (listTree))
        changed();
}

void Router::valueTreeChildRemoved (juce::ValueTree& parent, juce::ValueTree& child, int)
{
    if (parent.hasType (listTree) || child.hasType (listTree))
        changed();
}

void Router::saveGlobal()
{
    if (auto xml = global.createXml())
        engine.getPropertyStorage().getPropertiesFile().setValue (settingsKey, xml.get());
}

/** Ritrova i bersagli. Tiene lo stato delle associazioni rimaste uguali: una manopola agganciata
    non si sgancia perche' ne e' cambiata un'altra. */
void Router::rebuild()
{
    const bool notify = std::exchange (stale, false);
    std::vector<std::unique_ptr<Active>> now;
    std::vector<Source> sources;

    for (auto& b : getBindings())
    {
        auto target = find (b.target);

        // Il bersaglio puo' tornare con annulla: l'associazione resta scritta, ma intanto il comando suona
        if (! target.has_value())
            continue;

        std::unique_ptr<Active> a;

        for (auto& old : active)
            if (old != nullptr && old->binding.id == b.id && old->binding.target == b.target)
                a = std::move (old);

        if (a == nullptr)
            a = std::make_unique<Active>();

        if (! (a->binding.source == b.source))
            a->lastValue.reset();

        a->binding = b;

        // Un gesto aperto finisce sul parametro con cui e' cominciato
        if (a->moving && a->target.param != target->param)
            endGesture (*a);

        a->target = std::move (*target);
        sources.push_back (b.source);
        now.push_back (std::move (a));
    }

    for (auto& old : active)
        if (old != nullptr)
            endGesture (*old);

    active = std::move (now);

    {
        const juce::ScopedLock sl (lock);
        mapped = std::move (sources);
    }

    if (notify)
    {
        saveGlobal();

        if (onChanged != nullptr)
            onChanged();
    }
}

//==============================================================================
void Router::learn (const juce::String& target)
{
    if (! find (target).has_value())
        return stopLearning();

    learning = target;
    firstHeard.reset();
    const juce::ScopedLock sl (lock);
    learningNow = true;
}

void Router::stopLearning()
{
    learning = {};
    firstHeard.reset();
    const juce::ScopedLock sl (lock);
    learningNow = false;
}

std::optional<Router::Activity> Router::getLastActivity() const
{
    const juce::ScopedLock sl (lock);
    return last;
}

bool Router::handleMessage (const juce::String& device, const juce::MidiMessage& m)
{
    const auto source = Source::from (device, m);

    if (! source.has_value())
        return false;

    const bool release = m.isNoteOff();
    const int value = release ? 0
                    : m.isNoteOn() ? m.getVelocity()
                    : m.isController() ? m.getControllerValue()
                    : m.isPitchWheel() ? m.getPitchWheelValue() : 127;

    {
        const juce::ScopedLock sl (lock);
        last = Activity { *source, value, last.has_value() ? last->count + 1 : 1 };

        if (release)
        {
            // Il rilascio va dove e' andata la pressione, anche se nel frattempo l'associazione e' cambiata
            const auto it = std::find (held.begin(), held.end(), *source);

            if (it == held.end())
                return false;

            held.erase (it);
        }
        else
        {
            if (! learningNow && std::find (mapped.begin(), mapped.end(), *source) == mapped.end())
                return false;

            if (m.isNoteOn() && std::find (held.begin(), held.end(), *source) == held.end())
                held.push_back (*source);
        }

        queue.push_back ({ *source, value, learningNow });
    }

    triggerAsyncUpdate();
    return true;
}

void Router::flush()
{
    cancelPendingUpdate();
    handleAsyncUpdate();
}

void Router::handleAsyncUpdate()
{
    if (stale)
        rebuild();

    std::vector<Event> events;

    {
        const juce::ScopedLock sl (lock);
        events.swap (queue);
    }

    for (auto& e : events)
    {
        if (e.learning)
        {
            learnFrom (e);
            continue;
        }

        // Un'azione puo' cambiare le associazioni (annulla): ogni volta si riparte dall'elenco vero
        for (size_t i = 0; i < active.size(); ++i)
            if (active[i]->binding.source == e.source)
                apply (*active[i], e);
    }
}

void Router::timerCallback()
{
    const auto now = juce::Time::getMillisecondCounter();

    // Con un gesto del mouse in corso si aspetta: chiuderlo aprirebbe un'altra voce di annulla a meta' del suo
    if (! juce::ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown())
        for (auto& a : active)
            if (a->moving && now - a->lastMove > gestureMs)
                endGesture (*a);

    if (learning.isNotEmpty() && firstHeard.has_value() && firstHeard->source.kind == Source::Kind::controller
         && (firstHeard->value == 0 || firstHeard->value == 127) && now - firstHeardTime > bankMs)
        finishLearning (firstHeard->source);

    // Tracce e device vanno e vengono: anche il pulsante di una clip cancellata deve tornare a suonare
    rebuild();
}

/** Decide quale comando si voleva associare. Un pulsante o una nota valgono subito; una manopola
    deve muoversi davvero, perche' certi pedali tremano di un valore anche da fermi. */
void Router::learnFrom (const Event& e)
{
    if (learning.isEmpty() || (e.source.kind == Source::Kind::note && e.value == 0))
        return;

    if (e.source.kind == Source::Kind::note || e.source.kind == Source::Kind::program)
        return finishLearning (e.source);

    if (! firstHeard.has_value() || ! (firstHeard->source == e.source))
    {
        firstHeard = e;
        firstHeardTime = juce::Time::getMillisecondCounter();
        return;
    }

    // Le manopole senza fine ripetono lo stesso valore a ogni scatto
    const int enough = e.source.kind == Source::Kind::pitchBend ? 256 : 2;

    if (e.value == firstHeard->value || std::abs (e.value - firstHeard->value) >= enough)
        finishLearning (e.source);
}

void Router::finishLearning (const Source& source)
{
    const auto target = learning;
    stopLearning();
    const int id = bind (source, target);

    for (auto& a : active)
    {
        if (a->binding.id != id)
            continue;

        if (onLearnt != nullptr)
            onLearnt (Binding (a->binding));

        break;
    }
}

//==============================================================================
void Router::apply (Active& a, const Event& e)
{
    const auto previous = std::exchange (a.lastValue, e.value);
    const auto kind = e.source.kind;
    const int half = kind == Source::Kind::pitchBend ? 8192 : 64;

    // Certi pedali mandano 127 a ogni pressione e mai il rilascio: un valore alto ripetuto e' una pressione
    const bool pressed = kind == Source::Kind::note      ? e.value > 0
                       : kind == Source::Kind::program   ? true
                       : kind == Source::Kind::pitchBend ? e.value > half && previous.value_or (0) <= half
                                                         : e.value >= half && (previous.value_or (0) < half || *previous == e.value);
    const bool high = kind == Source::Kind::note ? e.value > 0 : e.value >= half;

    if (a.target.blocked != nullptr)
        if (const auto why = a.target.blocked(); why.isNotEmpty())
        {
            if (onMessage != nullptr)
                onMessage (a.target.name + ": " + why);

            return;
        }

    // Copie: quello che si lancia puo' ricostruire l'elenco, e con lui a
    switch (a.target.kind)
    {
        case Kind::trigger:
            if (pressed)
            {
                if (const auto fire = a.target.fire)
                    fire();
            }
            else if (! high && previous.has_value())
            {
                if (const auto release = a.target.release)
                    release();
            }

            return;

        case Kind::onOff:
        {
            const auto setOn = a.target.setOn;
            const bool isOn = a.target.isOn();

            if (a.binding.mode == Mode::hold)
            {
                if (high != isOn)
                    setOn (high);
            }
            else if (pressed)
            {
                setOn (! isOn);
            }

            return;
        }

        case Kind::value:
            return applyValue (a, e, pressed);
    }
}

void Router::applyValue (Active& a, const Event& e, bool pressed)
{
    const auto& b = a.binding;
    const float now = a.target.getValue();
    const float low = juce::jmin (b.minimum, b.maximum), high = juce::jmax (b.minimum, b.maximum);

    if (b.mode == Mode::toggle)
    {
        if (! pressed)
            return;

        // Una scelta tra piu' voci passa alla prossima; il resto salta tra i due estremi
        if (a.target.numStates > 2)
        {
            const int highest = a.target.numStates - 1;
            const int from = juce::roundToInt (low * (float) highest), to = juce::roundToInt (high * (float) highest);
            const int next = juce::roundToInt (now * (float) highest) + 1;
            return moveTo (a, (float) (next > to || next < from ? from : next) / (float) highest);
        }

        return moveTo (a, std::abs (now - b.maximum) < std::abs (now - b.minimum) ? b.minimum : b.maximum);
    }

    if (b.mode == Mode::hold)
        return moveTo (a, e.value >= 64 || (e.source.kind == Source::Kind::note && e.value > 0) ? b.maximum : b.minimum);

    if (isEncoder (b.mode))
    {
        // Il valore e' cambiato da un'altra parte: si riparte da li'
        if (! a.moving || std::abs (now - a.lastSet) > unmoved)
            a.position = now;

        const float direction = b.maximum >= b.minimum ? 1.0f : -1.0f;
        a.position = juce::jlimit (low, high, a.position + direction * (high - low) * (float) getEncoderSteps (b.mode, e.value) / 100.0f);
        return moveTo (a, a.position);
    }

    const float wanted = b.minimum + (b.maximum - b.minimum) * applyCurve (b.curve, normalised (e.source, e.value));
    const auto before = std::exchange (a.lastWanted, wanted);

    // Durante il gesto il valore puo' cambiare da solo (un'automazione): non ci si sgancia
    if (! a.moving && std::abs (now - a.lastSet) > unmoved)
        a.engaged = false;

    if (b.takeover && ! a.engaged)
    {
        const float meeting = juce::jlimit (low, high, now);
        a.engaged = std::abs (wanted - meeting) <= reached || (before.has_value() && (*before - meeting) * (wanted - meeting) <= 0.0f);

        if (! a.engaged)
        {
            if (onMessage != nullptr)
                onMessage (a.target.name + juce::String::fromUTF8 (" \xc3\xa8 a ") + a.target.getText() + ": "
                             + ((wanted < meeting) == (b.maximum >= b.minimum) ? "alza" : "abbassa") + juce::String::fromUTF8 (" il controller finch\xc3\xa9 lo raggiunge"));

            return;
        }
    }

    a.engaged = true;
    moveTo (a, wanted);
}

void Router::moveTo (Active& a, float value)
{
    auto& t = a.target;
    a.lastMove = juce::Time::getMillisecondCounter();

    if (! std::exchange (a.moving, true))
    {
        if (edit != nullptr && (t.param == nullptr || t.create != nullptr))
            edit->getUndoManager().beginNewTransaction (t.name);

        if (t.param == nullptr && t.create != nullptr)
            t.param = t.create();

        if (t.param != nullptr)
        {
            a.before = t.param->getCurrentExplicitValue();
            t.param->parameterChangeGestureBegin();
        }
    }

    if (t.param != nullptr)
        t.param->setNormalisedParameter (value, juce::sendNotification);
    else if (t.set != nullptr)
        t.set (value);

    a.lastSet = t.getValue();
}

/** Tutto il movimento della manopola si annulla in una volta. */
void Router::endGesture (Active& a)
{
    if (! std::exchange (a.moving, false) || a.target.param == nullptr)
        return;

    auto& p = *a.target.param;
    p.parameterChangeGestureEnd();

    if (! juce::exactlyEqual (p.getCurrentExplicitValue(), a.before))
    {
        p.getEdit().getUndoManager().beginNewTransaction (a.target.name);
        parameters::recordChange (p, a.before);
    }
}

} // namespace sonora::midimap
