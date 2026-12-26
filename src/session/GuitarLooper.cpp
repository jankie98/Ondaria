/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "GuitarLooper.h"
#include "Arrangement.h"
#include "GuitarRig.h"
#include "Session.h"

namespace te = tracktion;

namespace sonora::guitar
{

namespace
{
    const juce::Identifier loopTrackProperty ("ondariaLoopTrack");

    /** Dopo l'accordatore, che col muto deve zittire la chitarra anche per il looper, o dopo il fader. */
    int placeFor (te::AudioTrack& t, LoopSource source)
    {
        if (source == LoopSource::clean)
        {
            auto tuner = getTuner (t);
            return tuner != nullptr ? t.pluginList.indexOf (tuner) + 1 : 0;
        }

        auto fader = t.getVolumePlugin();
        return fader != nullptr ? t.pluginList.indexOf (fader) + 1 : -1;
    }

    te::AudioTrack* ensureLoopTrack (te::AudioTrack& guitar)
    {
        for (auto t : te::getAudioTracks (guitar.edit))
            if (t->state[loopTrackProperty])
                return t;

        auto after = findSoundTrack (guitar);
        auto t = guitar.edit.insertNewAudioTrack (te::TrackInsertPoint (after != nullptr ? *after : guitar, false), nullptr);

        if (t == nullptr)
            return nullptr;

        t->state.setProperty (loopTrackProperty, true, &guitar.edit.getUndoManager());
        t->setName ("Loop");
        t->setColour (juce::Colour (0xff5fc9a8));
        session::ensureGrid (guitar.edit);
        return t.get();
    }

    te::ClipSlot* firstFreeSlot (te::AudioTrack& t)
    {
        session::ensureGrid (t.edit);

        for (int i = 0;; ++i)
        {
            auto slot = session::getSlot (t, i);

            if (slot == nullptr)
            {
                session::addScene (t.edit);
                return session::getSlot (t, i);
            }

            if (slot->getClip() == nullptr)
                return slot;
        }
    }
}

devices::LooperDevice* findLooper (te::AudioTrack& t)
{
    return t.pluginList.findFirstPluginOfType<devices::LooperDevice>();
}

devices::LooperDevice* ensureLooper (te::AudioTrack& t)
{
    if (auto looper = findLooper (t))
        return looper;

    if (auto plugin = t.edit.getPluginCache().createNewPlugin (devices::LooperDevice::xmlTypeName, {}))
        t.pluginList.insertPlugin (plugin, placeFor (t, LoopSource::finished), nullptr);

    return findLooper (t);
}

LoopSource getLoopSource (te::AudioTrack& t)
{
    auto looper = findLooper (t);
    auto fader = t.getVolumePlugin();
    return looper != nullptr && fader != nullptr && t.pluginList.indexOf (looper) < t.pluginList.indexOf (fader) ? LoopSource::clean
                                                                                                                 : LoopSource::finished;
}

juce::Result setLoopSource (te::AudioTrack& t, LoopSource source)
{
    auto looper = ensureLooper (t);

    if (looper == nullptr)
        return juce::Result::fail ("Non riesco a creare il looper");

    if (source == getLoopSource (t))
        return juce::Result::ok();

    if (looper->hasLoop() || looper->getStatus().state != devices::LooperDevice::State::empty)
        return juce::Result::fail ("Svuota prima il looper");

    te::Plugin::Ptr keepAlive (looper);
    looper->removeFromParent();
    t.pluginList.insertPlugin (keepAlive, placeFor (t, source), nullptr);
    return juce::Result::ok();
}

juce::Result saveLoop (te::AudioTrack& guitar, capture::Destination dest, te::Clip** created)
{
    auto looper = findLooper (guitar);

    if (looper == nullptr || ! looper->hasLoop())
        return juce::Result::fail (juce::String::fromUTF8 ("Non c'\xc3\xa8 un loop da salvare"));

    auto& e = guitar.edit;
    const auto project = te::EditFileOperations (e).getEditFile();
    const auto folder = (project != juce::File() && project.getParentDirectory().isDirectory()
                            ? project.getParentDirectory() : e.engine.getTemporaryFileManager().getTempDirectory()).getChildFile ("Loop");
    folder.createDirectory();
    const auto file = folder.getNonexistentChildFile ("Loop salvato", ".wav", false);

    if (auto r = looper->writeLoop (file); r.failed())
        return r;

    const auto status = looper->getStatus();
    const auto length = te::TimeDuration::fromSeconds ((double) status.length / status.sampleRate);
    const auto beats = te::BeatDuration::fromBeats (status.beats);
    const bool clean = getLoopSource (guitar) == LoopSource::clean;

    e.getUndoManager().beginNewTransaction ("Salva il loop");
    auto track = clean ? &guitar : ensureLoopTrack (guitar);

    if (track == nullptr)
        return juce::Result::fail ("Non riesco a creare la traccia del loop");

    te::WaveAudioClip::Ptr clip;

    if (dest == capture::Destination::session)
    {
        if (auto slot = firstFreeSlot (*track))
            clip = te::insertWaveClip (*slot, "Loop", file, { { te::TimePosition(), length } }, te::DeleteExistingClips::yes);
    }
    else
    {
        const double bar = arrangement::barLength (e).inBeats();
        const double playhead = e.tempoSequence.toBeats (e.getTransport().getPosition()).inBeats();
        const auto start = e.tempoSequence.toTime (te::BeatPosition::fromBeats (std::floor (playhead / bar + 1.0e-6) * bar));
        clip = te::insertWaveClip (*track, "Loop", file, { { start, start + length } }, te::DeleteExistingClips::no);
    }

    if (clip == nullptr)
        return juce::Result::fail ("Non riesco a mettere il loop nel progetto");

    clip->setColour (track->getColour());

    if (status.beats > 0.0)
    {
        clip->setUsesProxy (false);
        clip->getLoopInfo().setBpm (status.beats * 60.0 / length.inSeconds(), clip->getAudioFile().getInfo());
        clip->setAutoTempo (true);
        clip->setLoopRangeBeats ({ te::BeatPosition(), beats });
    }
    else
    {
        clip->setLoopRange ({ te::TimePosition(), length });
    }

    if (created != nullptr)
        *created = clip.get();

    return juce::Result::ok();
}

} // namespace sonora::guitar
