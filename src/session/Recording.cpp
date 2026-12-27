/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "Recording.h"
#include "AudioInputs.h"
#include "Session.h"

namespace te = tracktion;
using namespace tracktion::literals;

namespace sonora::recording
{

namespace
{
    const juce::Identifier inputProperty ("sonoraInput");
    const juce::Identifier armedProperty ("sonoraArmed");
    const juce::Identifier listenOnlyProperty ("sonoraListenOnly"), replaceTakesProperty ("sonoraReplaceTakes");
    const juce::String trackPrefix ("track:");

    bool isMidi (const te::InputDevice& d)
    {
        return d.getDeviceType() == te::InputDevice::physicalMidiDevice
            || d.getDeviceType() == te::InputDevice::virtualMidiDevice;
    }

    bool isAudio (const te::InputDevice& d)
    {
        return d.getDeviceType() == te::InputDevice::waveDevice;
    }

    /** L'uscita di una traccia usata come ingresso. */
    bool isTrackOutput (const te::InputDevice& d)
    {
        return d.getDeviceType() == te::InputDevice::trackWaveDevice;
    }

    /** True se l'ingresso della traccia corrisponde al dispositivo. */
    bool inputMatches (const te::AudioTrack& track, const te::InputDevice& d)
    {
        const auto input = getInput (track);

        if (isTrackOutput (d))
        {
            auto source = getInputTrack (track);
            return source != nullptr && &source->getWaveInputDevice() == &d;
        }

        if (isMidi (d))
            return input == midiInputID;

        return isAudio (d) && findAudioInput (track.edit.engine, input) == &d;
    }

    bool hasTarget (te::InputDeviceInstance& inst, te::EditItemID id)
    {
        for (auto dest : inst.destinations)
            if (dest->targetID == id)
                return true;

        return false;
    }

    te::InputDeviceInstance::Destination* destinationFor (te::InputDeviceInstance& inst, te::EditItemID id)
    {
        for (auto dest : inst.destinations)
            if (dest->targetID == id)
                return dest;

        return nullptr;
    }
}

//==============================================================================
std::vector<InputChoice> getInputChoices (te::Edit& e)
{
    std::vector<InputChoice> choices { { {}, "Nessun ingresso", {}, false }, { midiInputID, "Tutti gli ingressi MIDI", {}, false } };
    const auto layout = AudioLayout::load (e.engine);

    for (auto inst : e.getAllInputDevices())
        if (auto d = dynamic_cast<te::WaveInputDevice*> (&inst->getInputDevice()); d != nullptr && isAudio (*d) && d->isEnabled() && layout.shows (*d))
        {
            const auto id = getAudioInputID (*d);
            const bool stereo = d->getChannels().size() > 1;
            choices.push_back ({ id, layout.getName (*d), id.fromFirstOccurrenceOf ("#", false, false) + (stereo ? " stereo" : ""), stereo });
        }

    return choices;
}

juce::String getInput (const te::AudioTrack& t)
{
    return t.state.getProperty (inputProperty, midiInputID).toString();
}

juce::String getInputName (const te::AudioTrack& t)
{
    const auto input = getInput (t);

    if (input.isEmpty())
        return "Nessun ingresso";

    if (input == midiInputID)
        return "MIDI";

    if (input.startsWith (trackPrefix))
    {
        auto source = getInputTrack (t);
        return source != nullptr ? "Uscita di " + source->getName() : juce::String ("Traccia eliminata");
    }

    if (auto d = findAudioInput (t.edit.engine, input))
        return AudioLayout::load (t.edit.engine).getName (*d);

    return "Ingresso non disponibile";
}

void setInput (te::AudioTrack& t, const juce::String& inputID)
{
    t.state.setProperty (inputProperty, inputID, nullptr);
}

void setInputToOutputOf (te::AudioTrack& t, const te::AudioTrack& source)
{
    jassert (&t != &source && &t.edit == &source.edit);
    setInput (t, trackPrefix + source.itemID.toString());
}

bool canListenTo (const te::AudioTrack& t, const te::AudioTrack& source)
{
    if (&t.edit != &source.edit)
        return false;

    // Il numero di tracce limita i passi anche se un progetto contiene gia' un giro
    const te::AudioTrack* next = &source;

    for (int i = te::getAudioTracks (t.edit).size(); next != nullptr && i >= 0; --i)
    {
        if (next == &t)
            return false;

        next = getInputTrack (*next);
    }

    return next == nullptr;
}

te::AudioTrack* getInputTrack (const te::AudioTrack& t)
{
    const auto input = getInput (t);

    if (! input.startsWith (trackPrefix))
        return nullptr;

    auto source = te::findAudioTrackForID (t.edit, te::EditItemID::fromString (input.fromFirstOccurrenceOf (trackPrefix, false, false)));
    return source != &t ? source : nullptr;
}

bool isListenOnly (const te::AudioTrack& t)
{
    return t.state.getProperty (listenOnlyProperty, false);
}

void setListenOnly (te::AudioTrack& t, bool listenOnly)
{
    if (listenOnly)
        t.state.setProperty (listenOnlyProperty, true, nullptr);
    else
        t.state.removeProperty (listenOnlyProperty, nullptr);
}

void setNewTakesReplaceOld (te::AudioTrack& t, bool replace)
{
    t.state.setProperty (replaceTakesProperty, replace, nullptr);
}

bool isExplicitlyArmed (const te::AudioTrack& t)
{
    return t.state.getProperty (armedProperty, false);
}

//==============================================================================
Recorder::Recorder (te::Edit& e)
    : edit (e)
{
    keyDispatcher->listeners.add (this);
    startTimerHz (30);
}

Recorder::~Recorder()
{
    keyDispatcher->listeners.remove (this);
    stopTimer();
}

//==============================================================================
const LiveTake* Recorder::getLiveTake (const te::AudioTrack& t) const
{
    auto it = liveTakes.find (t.itemID);
    return it != liveTakes.end() ? &it->second : nullptr;
}

void Recorder::midiKeyStateChanged (te::AudioTrack* t, const juce::Array<int>& on, const juce::Array<int>&,
                                    const juce::Array<int>& off)
{
    if (t != nullptr && &t->edit == &edit)
        notesReceived (*t, on, off);
}

void Recorder::notesReceived (te::AudioTrack& t, const juce::Array<int>& on, const juce::Array<int>& off)
{
    auto it = liveTakes.find (t.itemID);

    if (it == liveTakes.end())
        return;

    // Il motore raccoglie i tasti ogni poche decine di millisecondi: il tempo e' quello
    // della testina adesso, abbastanza preciso per un'anteprima
    const auto now = edit.getTransport().getPosition();
    auto& notes = it->second.notes;

    for (auto pitch : on)
        notes.push_back ({ pitch, now, now, true });

    for (auto pitch : off)
        for (auto n = notes.rbegin(); n != notes.rend(); ++n)
            if (n->held && n->pitch == pitch)
            {
                n->held = false;
                n->end = std::max (now, n->start);
                break;
            }
}

void Recorder::updateLiveTakes()
{
    const auto now = edit.getTransport().getPosition();
    std::map<te::EditItemID, LiveTake> active;

    for (auto t : te::getAudioTracks (edit))
    {
        // Bersaglio della registrazione: la traccia (arrangement) o uno dei suoi slot
        juce::Array<te::EditItemID> targets { t->itemID };

        for (auto slot : t->getClipSlotList().getClipSlots())
            if (slot != nullptr)
                targets.add (slot->itemID);

        for (auto inst : edit.getAllInputDevices())
        {
            if (inst->getInputDevice().isTrackDevice() && ! isTrackOutput (inst->getInputDevice()))
                continue;

            for (auto target : targets)
            {
                if (! inst->isRecording (target))
                    continue;

                const bool first = active.find (t->itemID) == active.end();
                auto& take = active[t->itemID];

                if (first)
                {
                    if (auto old = liveTakes.find (t->itemID); old != liveTakes.end())
                        take = std::move (old->second);
                    else
                        take.start = inst->getPunchInTime (target);
                }

                if (take.audio == nullptr)
                    if (auto f = inst->getRecordingFile (target); f != juce::File())
                        take.audio = edit.engine.getRecordingThumbnailManager().getThumbnailFor (f);

                for (auto& n : take.notes)
                    if (n.held)
                        n.end = std::max (now, n.start);
            }
        }
    }

    liveTakes = std::move (active);
}

void Recorder::setSelectedTrack (te::AudioTrack* t)
{
    const auto id = t != nullptr ? t->itemID : te::EditItemID();

    if (id == selectedTrackID)
        return;

    selectedTrackID = id;
    syncInputs();
}

bool Recorder::isAutoArmed (const te::AudioTrack& t) const
{
    return t.itemID == selectedTrackID && getInput (t) == midiInputID;
}

bool Recorder::isArmed (const te::AudioTrack& t) const
{
    // Una traccia congelata suona il suo file: non registra finche' non si scongela
    return getInput (t).isNotEmpty() && (isExplicitlyArmed (t) || isAutoArmed (t))
            && ! t.isFrozen (te::Track::anyFreeze);
}

bool Recorder::willRecord (const te::AudioTrack& t) const
{
    return (isArmed (t) && ! isListenOnly (t)) || t.itemID == silentTrackID;
}

void Recorder::setArmed (te::AudioTrack& t, bool armed)
{
    t.state.setProperty (armedProperty, armed, nullptr);
    syncInputs();
}

void Recorder::syncInputs()
{
    bool changed = false;
    auto tracks = te::getAudioTracks (edit);
    connectTrackInputs (tracks);

    for (auto inst : edit.getAllInputDevices())
    {
        auto& device = inst->getInputDevice();

        if (! (isMidi (device) || isAudio (device) || isTrackOutput (device)))
            continue;

        if (isAudio (device))
        {
            // Di norma si sente chi e' armato. Due eccezioni: una traccia che si ascolta senza
            // registrare, e una che registra senza farsi sentire
            auto mode = te::InputDevice::MonitorMode::automatic;

            for (auto t : tracks)
                if (inputMatches (*t, device))
                {
                    if (t->itemID == silentTrackID)
                        mode = te::InputDevice::MonitorMode::off;
                    else if (isArmed (*t) && isListenOnly (*t))
                        mode = te::InputDevice::MonitorMode::on;
                }

            if (device.getMonitorMode() != mode && ! inst->isRecording())
            {
                device.setMonitorMode (mode);
                changed = true;
            }
        }

        // Le tracce che devono ricevere questo ingresso. Il MIDI va anche alla
        // traccia selezionata, per suonarla anche quando non e' armata.
        std::vector<std::pair<te::AudioTrack*, bool>> wanted;

        for (auto t : tracks)
        {
            if (! inputMatches (*t, device))
                continue;

            const bool armed = isArmed (*t);

            if (isMidi (device) && ! armed && t->itemID != selectedTrackID)
                continue;

            // Un ingresso sempre aperto si sentirebbe anche dalle tracce spente
            if (isAudio (device) && ! armed && device.getMonitorMode() == te::InputDevice::MonitorMode::on)
                continue;

            wanted.push_back ({ t, willRecord (*t) });
        }

        // Le destinazioni non si possono cambiare mentre l'ingresso registra.
        if (! inst->isRecording())
        {
            for (auto target : inst->getTargets())
            {
                if (te::findTrackForID (edit, target) == nullptr)
                    continue;

                const bool keep = std::any_of (wanted.begin(), wanted.end(),
                                               [target] (auto& w) { return w.first->itemID == target; });

                if (! keep)
                {
                    [[maybe_unused]] auto res = inst->removeTarget (target, nullptr);
                    changed = true;
                }
            }

            for (auto& [t, armed] : wanted)
            {
                if (! hasTarget (*inst, t->itemID))
                {
                    [[maybe_unused]] auto res = inst->setTarget (t->itemID, false, nullptr, 0);
                    changed = true;
                }
            }
        }

        for (auto& [t, armed] : wanted)
            if (auto dest = destinationFor (*inst, t->itemID); dest != nullptr && dest->recordEnabled.get() != armed)
                dest->recordEnabled = armed;
    }

    if (changed)
        edit.restartPlayback();
}

void Recorder::connectTrackInputs (const juce::Array<te::AudioTrack*>& tracks)
{
    juce::Array<te::AudioTrack*> sources;

    for (auto t : tracks)
        if (auto source = getInputTrack (*t))
            sources.addIfNotAlreadyThere (source);

    for (auto t : tracks)
    {
        auto& device = t->getWaveInputDevice();
        const bool used = sources.contains (t);

        if (device.isEnabled() != used && ! isRecording())
            device.setEnabled (used);

        if (! used)
            continue;

        if (device.getMonitorMode() != te::InputDevice::MonitorMode::off)
            device.setMonitorMode (te::InputDevice::MonitorMode::off);

        // Il motore allinea da solo le prese che arrivano dalla scheda, ma non quelle dall'uscita
        // di una traccia: chi suona dal vivo sente la base con il ritardo della scheda e del grafo,
        // e la presa va anticipata di altrettanto
        double ms = edit.engine.getDeviceManager().getRecordAdjustmentMs();

        if (auto context = edit.getTransport().getCurrentPlaybackContext())
            if (const double rate = context->getSampleRate(); rate > 0.0)
                ms += 1000.0 * context->getLatencySamples() / rate;

        if (std::abs (device.getRecordAdjustmentMs() - ms) > 0.01 && ! isRecording())
            device.setRecordAdjustmentMs (ms);

        edit.getEditInputDevices().getInstanceStateForInputDevice (device);
    }
}

juce::Array<te::InputDeviceInstance*> Recorder::inputsFor (const te::AudioTrack& t) const
{
    juce::Array<te::InputDeviceInstance*> result;

    for (auto inst : edit.getAllInputDevices())
        if ((! inst->getInputDevice().isTrackDevice() || isTrackOutput (inst->getInputDevice())) && hasTarget (*inst, t.itemID))
            result.add (inst);

    return result;
}

//==============================================================================
juce::Result Recorder::toggleArrangementRecording()
{
    auto& transport = edit.getTransport();

    if (transport.isRecording())
    {
        transport.stopRecording (false);
        finishArrangementTake();
        return juce::Result::ok();
    }

    juce::Array<te::AudioTrack*> armed;

    for (auto t : te::getAudioTracks (edit))
        if (willRecord (*t))
            armed.add (t);

    if (armed.isEmpty())
        return juce::Result::fail ("Arma una traccia con il pulsante di registrazione per registrare");

    // Una traccia che suona la session tornerebbe a registrare in uno slot:
    // la riportiamo sulla linea del tempo.
    for (auto t : armed)
    {
        if (t->playSlotClips.get())
        {
            session::stopTrack (*t);
            t->playSlotClips = false;
        }
    }

    syncInputs();
    edit.dispatchPendingUpdatesSynchronously();

    std::set<te::EditItemID> before;

    for (auto t : te::getAudioTracks (edit))
        for (auto c : t->getClips())
            before.insert (c->itemID);

    transport.record (false);

    if (! transport.isRecording())
        return juce::Result::fail ("La registrazione non e' partita: controlla gli ingressi");

    // La presa che si sta rifacendo non deve suonare sotto quella nuova
    const auto now = transport.getPosition(), start = getPunchInTime (*armed.getFirst()).value_or (now);

    for (auto t : armed)
        muteOldTakes (*t, { start, start + te::TimeDuration::fromSeconds (0.01) }, {});

    clipsBeforeTake = std::move (before);
    return juce::Result::ok();
}

void Recorder::startArrangementRecordingSoon (std::function<void (juce::Result)> onStarted)
{
    // I messaggi arrivano in ordine: due giri lasciano passare gli aggiornamenti in coda e
    // quelli che ne nascono
    ++pendingArrangementStarts;
    auto start = [weakThis = juce::WeakReference<Recorder> (this), onStarted = std::move (onStarted)]
    {
        if (weakThis == nullptr)
            return;

        --weakThis->pendingArrangementStarts;
        if (weakThis->isRecording())
        {
            onStarted (juce::Result::fail ("C'e' gia' una registrazione in corso"));
            return;
        }

        const auto r = weakThis->toggleArrangementRecording();

        if (r.failed() && std::exchange (weakThis->silentTrackID, {}).isValid())
            weakThis->syncInputs();

        onStarted (r);
    };

    juce::MessageManager::callAsync ([start = std::move (start)] { juce::MessageManager::callAsync (start); });
}

void Recorder::startSilentTake (te::AudioTrack& t, std::function<void (juce::Result)> onStarted)
{
    if (isRecording())
        return onStarted (juce::Result::fail ("C'e' gia' una registrazione in corso"));

    if (getInput (t).isEmpty() || t.isFrozen (te::Track::anyFreeze))
        return onStarted (juce::Result::fail ("La traccia non ha un ingresso, oppure e' congelata"));

    silentTrackID = t.itemID;
    syncInputs();
    startArrangementRecordingSoon (std::move (onStarted));
}

void Recorder::muteOldTakes (te::AudioTrack& track, te::TimeRange range, const std::set<te::EditItemID>& keep)
{
    if (! track.state[replaceTakesProperty])
        return;

    const auto source = getInputTrack (track);

    for (auto t : te::getAudioTracks (edit))
        if (t == &track || t == source || getInputTrack (*t) == &track)
            for (auto c : t->getClips())
                if (keep.count (c->itemID) == 0 && ! c->isMuted() && c->getEditTimeRange().overlaps (range))
                    c->setMuted (true);
}

void Recorder::finishArrangementTake()
{
    if (! clipsBeforeTake)
        return;

    const auto before = *std::exchange (clipsBeforeTake, std::nullopt);

    auto takes = [&before] (te::AudioTrack& t)
    {
        juce::Array<te::Clip*> list;

        for (auto c : t.getClips())
            if (before.count (c->itemID) == 0)
                list.add (c);

        return list;
    };

    std::set<te::EditItemID> newClips;

    for (auto t : te::getAudioTracks (edit))
        for (auto c : takes (*t))
            newClips.insert (c->itemID);

    for (auto t : te::getAudioTracks (edit))
        for (auto c : takes (*t))
            muteOldTakes (*t, c->getEditTimeRange(), newClips);

    // Registrate insieme, la presa pulita e quella finita suonerebbero doppie: la prima
    // passa di nuovo dalla catena, quindi la seconda resta li' silenziata
    for (auto t : te::getAudioTracks (edit))
        if (auto source = getInputTrack (*t); source != nullptr && ! takes (*source).isEmpty())
            for (auto c : takes (*t))
                c->setMuted (true);

    if (std::exchange (silentTrackID, {}).isValid())
        syncInputs();
}

bool Recorder::isRecordingInto (const te::AudioTrack& t) const
{
    for (auto inst : inputsFor (t))
        if (inst->isRecording (t.itemID))
            return true;

    return false;
}

std::optional<te::TimePosition> Recorder::getPunchInTime (const te::AudioTrack& t) const
{
    for (auto inst : inputsFor (t))
        if (inst->isRecording (t.itemID))
            return inst->getPunchInTime (t.itemID);

    return std::nullopt;
}

//==============================================================================
bool Recorder::canRecordInto (te::ClipSlot& slot) const
{
    auto t = dynamic_cast<te::AudioTrack*> (&slot.track);
    return t != nullptr && slot.getClip() == nullptr && isArmed (*t);
}

juce::Result Recorder::startSlotRecording (te::ClipSlot& slot)
{
    auto track = dynamic_cast<te::AudioTrack*> (&slot.track);

    if (track == nullptr)
        return juce::Result::fail ("Slot non valido");

    if (slot.getClip() != nullptr)
        return juce::Result::fail ("Lo slot contiene gia' una clip");

    if (getSlotRecordState (slot) != SlotRecordState::none)
        return juce::Result::ok();

    syncInputs();
    auto inputs = inputsFor (*track);

    if (inputs.isEmpty())
        return juce::Result::fail ("La traccia non ha un ingresso: sceglilo dal menu della traccia");

    auto& transport = edit.getTransport();
    te::TimePosition start;

    if (transport.isPlaying())
    {
        if (auto lp = session::nextLaunchPoint (edit))
            start = lp->unloopedTime;
        else
            start = transport.getPosition();
    }
    else
    {
        // Parte dall'inizio della battuta corrente, come il lancio di una clip.
        auto& ts = edit.tempoSequence;
        const auto barsBeats = ts.toBarsAndBeats (transport.getPosition());
        start = ts.toTime (te::tempo::BarsAndBeats { .bars = barsBeats.bars });
        session::startTransportFromBar (edit);
    }

    juce::StringArray errors;
    int started = 0;

    for (auto inst : inputs)
    {
        if (auto dest = inst->setTarget (slot.itemID, false, nullptr); ! dest)
        {
            errors.add (dest.error());
            continue;
        }

        te::InputDeviceInstance::RecordingParameters params;
        params.punchRange = { start, te::Edit::getMaximumEditTimeRange().getEnd() };
        params.targets = { slot.itemID };

        auto [contexts, prepareErrors] = te::extract (inst->prepareToRecord (params));
        errors.addArray (prepareErrors);

        if (! contexts.empty())
        {
            inst->startRecording (std::move (contexts));
            ++started;
        }
    }

    if (started == 0)
        return juce::Result::fail (errors.isEmpty() ? juce::String ("La registrazione non e' partita") : errors[0]);

    return juce::Result::ok();
}

void Recorder::stopSlotRecording (te::ClipSlot& slot)
{
    auto& transport = edit.getTransport();
    auto context = transport.getCurrentPlaybackContext();

    if (context == nullptr)
        return;

    const auto launchPoint = session::nextLaunchPoint (edit);
    const auto end = launchPoint ? launchPoint->unloopedTime : context->getUnloopedPosition();
    const auto launchAt = launchPoint ? std::optional (launchPoint->beat) : std::nullopt;

    for (auto inst : edit.getAllInputDevices())
    {
        if (! inst->isRecording (slot.itemID) || inst->isRecordingQueuedToStop (slot.itemID))
            continue;

        te::InputDeviceInstance::StopRecordingParameters params;
        params.targetsToStop = { slot.itemID };
        params.unloopedTimeToEndRecording = end;
        params.isLooping = false;
        params.markedRange = transport.getLoopRange();

        inst->stopRecording (params, [weakThis = juce::WeakReference<Recorder> (this), launchAt] (auto result)
        {
            if (weakThis == nullptr || ! result)
                return;

            for (auto clip : *result)
                if (clip != nullptr && clip->getClipSlot() != nullptr)
                    weakThis->finishSlotClip (*clip, launchAt, true);
        });
    }
}

Recorder::SlotRecordState Recorder::getSlotRecordState (te::ClipSlot& slot) const
{
    auto state = SlotRecordState::none;

    for (auto inst : edit.getAllInputDevices())
    {
        if (! inst->isRecording (slot.itemID))
            continue;

        if (inst->isRecordingQueuedToStop (slot.itemID))
            state = SlotRecordState::stopping;
        else
            return SlotRecordState::recording;
    }

    return state;
}

juce::Result Recorder::stopAllSlotRecordings()
{
    auto& transport = edit.getTransport();
    auto context = transport.getCurrentPlaybackContext();

    if (context == nullptr)
        return isRecording() ? juce::Result::fail ("Motore audio non disponibile durante la registrazione")
                             : juce::Result::ok();

    juce::StringArray errors;
    const auto end = context->getUnloopedPosition();

    for (auto inst : edit.getAllInputDevices())
    {
        for (auto target : inst->getTargets())
        {
            if (te::findClipSlotForID (edit, target) == nullptr || ! inst->isRecording (target))
                continue;

            inst->prepareToStopRecording ({ target });

            te::InputDeviceInstance::StopRecordingParameters params;
            params.targetsToStop = { target };
            params.unloopedTimeToEndRecording = end;
            params.isLooping = false;
            params.markedRange = transport.getLoopRange();

            if (auto result = inst->stopRecording (params))
            {
                for (auto clip : *result)
                    if (clip != nullptr && clip->getClipSlot() != nullptr)
                        finishSlotClip (*clip, std::nullopt, false);
            }
            else
            {
                errors.add (result.error());
            }
        }
    }

    removeIdleSlotTargets();
    return errors.isEmpty() ? juce::Result::ok() : juce::Result::fail (errors.joinIntoString ("\n"));
}

juce::Result Recorder::finishForProjectChange()
{
    // Un avvio differito deve arrivare al motore prima di poter chiudere la presa.
    if (pendingArrangementStarts > 0)
        return juce::Result::fail ("Avvio della registrazione in corso. Riprova tra poco.");

    if (! isRecording())
    {
        finishArrangementTake();
        return juce::Result::ok();
    }

    if (auto slots = stopAllSlotRecordings(); slots.failed())
        return slots;

    auto& transport = edit.getTransport();
    const auto stopped = transport.finishRecordingWithResult();

    // Non aspettare il timer: il salvataggio avviene nello stesso giro dei messaggi.
    if (isRecording())
        return juce::Result::fail ("Registrazione ancora in corso. Riprova tra poco.");

    // Anche se un ingresso fallisce, gli altri possono aver creato clip valide.
    finishArrangementTake();
    return stopped;
}

bool Recorder::isRecording() const
{
    if (edit.getTransport().isRecording())
        return true;

    for (auto inst : edit.getAllInputDevices())
        if (inst->isRecording())
            return true;

    return false;
}

//==============================================================================
void Recorder::finishSlotClip (te::Clip& clip, std::optional<te::MonotonicBeat> launchAt, bool launch)
{
    auto slot = clip.getClipSlot();
    auto track = slot != nullptr ? dynamic_cast<te::AudioTrack*> (&slot->track) : nullptr;

    if (track == nullptr)
        return;

    if (auto audio = dynamic_cast<te::AudioClipBase*> (&clip))
        audio->setUsesProxy (false);
    else if (auto midi = dynamic_cast<te::MidiClip*> (&clip))
        midi->setUsesProxy (false);

    clip.setColour (track->getColour());

    if (auto wave = dynamic_cast<te::WaveAudioClip*> (&clip))
        wave->setAutoTempo (true);

    // La clip registrata va in loop su tutta la sua lunghezza, come le altre della session.
    clip.setLoopRangeBeats ({ 0_bp, clip.getLengthInBeats() });

    if (launch && edit.getTransport().isPlaying())
    {
        if (auto lh = clip.getLaunchHandle())
        {
            session::stopTrack (*track);
            track->playSlotClips = true;
            lh->play (std::nullopt);

            // La registrazione finisce a tempo ma la clip arriva qualche millesimo dopo:
            // quando parte la spostiamo avanti come se fosse partita in quel punto.
            if (launchAt)
                pendingAligns.push_back ({ clip.itemID, *launchAt, 30 });
        }
    }

    if (onSlotRecorded)
        onSlotRecorded (clip);
}

void Recorder::launchInPhase (te::Clip& clip, te::MonotonicBeat clipZero)
{
    auto slot = clip.getClipSlot();
    auto track = slot != nullptr ? dynamic_cast<te::AudioTrack*> (&slot->track) : nullptr;
    auto lh = clip.getLaunchHandle();

    if (track == nullptr || lh == nullptr || ! edit.getTransport().isPlaying())
        return;

    session::stopTrack (*track);
    track->playSlotClips = true;
    lh->play (std::nullopt);
    pendingAligns.push_back ({ clip.itemID, clipZero, 30, clip.getLoopLengthBeats() });
}

void Recorder::removeIdleSlotTargets()
{
    for (auto inst : edit.getAllInputDevices())
    {
        if (inst->isRecording())
            continue;

        for (auto target : inst->getTargets())
            if (te::findClipSlotForID (edit, target) != nullptr)
                [[maybe_unused]] auto res = inst->removeTarget (target, nullptr);
    }
}

void Recorder::timerCallback()
{
    updateLiveTakes();

    // La presa puo' finire anche fermando il trasporto
    if (clipsBeforeTake && ! edit.getTransport().isRecording())
        finishArrangementTake();

    for (auto it = pendingAligns.begin(); it != pendingAligns.end();)
    {
        auto clip = te::findClipForID (edit, it->clipID);
        auto lh = clip != nullptr ? clip->getLaunchHandle() : nullptr;
        bool done = lh == nullptr || --it->ticksLeft <= 0;

        if (! done && lh->getPlayingStatus() == te::LaunchHandle::PlayState::playing)
        {
            if (auto played = lh->getPlayedMonotonicRange())
            {
                auto late = played->v.getStart() - it->beat.v;

                if (it->wrap > 0_bd)
                {
                    const double w = it->wrap.inBeats();
                    late = te::BeatDuration::fromBeats (std::fmod (std::fmod (late.inBeats(), w) + w, w));

                    if (late > 0_bd)
                        lh->nudge (late);
                }
                else if (late > 0_bd && late < 4_bd)
                {
                    lh->nudge (late);
                }
            }

            done = true;
        }

        it = done ? pendingAligns.erase (it) : it + 1;
    }

    // Tracce aggiunte o eliminate (anche con un undo): ricollega gli ingressi
    if (--ticksUntilSync <= 0)
    {
        ticksUntilSync = 15;
        syncInputs();
    }

    // Il trasporto si e' fermato mentre uno slot registrava
    if (! edit.getTransport().isPlaying())
        stopAllSlotRecordings();
    else
        removeIdleSlotTargets();
}

} // namespace sonora::recording
