/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "GuitarTakes.h"

namespace te = tracktion;

namespace sonora::guitar
{

namespace
{
    /** Le prese calcolate da una DI, e non registrate con lei. */
    const juce::Identifier playedThroughProperty ("ondariaPlayedThrough");

    /** Le note di una clip rifatta: da quale DI viene, e con quale preset. */
    const juce::Identifier presetProperty ("ondariaPreset");
}

std::vector<Take> getTakes (te::AudioTrack& guitar)
{
    std::vector<Take> found;

    for (auto c : guitar.getClips())
        if (dynamic_cast<te::WaveAudioClip*> (c) != nullptr)
            found.push_back ({ c->getPosition().getStart(), c->itemID, {} });

    // Solo le prese registrate insieme si accoppiano: quelle rifatte con un altro preset hanno
    // lo stesso inizio, ma la DI ha gia' la sua compagna
    if (auto soundTrack = findSoundTrack (guitar))
        for (auto c : soundTrack->getClips())
        {
            if (dynamic_cast<te::WaveAudioClip*> (c) == nullptr)
                continue;

            const auto start = c->getPosition().getStart();
            auto same = std::find_if (found.begin(), found.end(), [start, c] (const Take& t)
            {
                return t.di.isValid() && ! t.sound.isValid() && ! c->state.hasProperty (playedThroughProperty)
                        && std::abs ((t.start - start).inSeconds()) < 0.05;
            });

            if (same != found.end())
                same->sound = c->itemID;
            else
                found.push_back ({ start, {}, c->itemID });
        }

    std::sort (found.begin(), found.end(), [] (const Take& a, const Take& b) { return a.order() < b.order(); });
    return found;
}

te::EditItemID getDiOf (te::AudioTrack& guitar, const Take& take)
{
    if (take.di.isValid())
        return take.di;

    if (auto c = te::findClipForID (guitar.edit, take.sound); c != nullptr && c->state.hasProperty (playedThroughProperty))
        if (const auto di = te::EditItemID::fromProperty (c->state, playedThroughProperty); te::findClipForID (guitar, di) != nullptr)
            return di;

    return {};
}

juce::String getPresetOf (te::AudioTrack& guitar, te::EditItemID sound)
{
    auto c = te::findClipForID (guitar.edit, sound);
    return c != nullptr ? c->state[presetProperty].toString() : juce::String();
}

bool listenTo (te::AudioTrack& guitar, te::Clip& chosen)
{
    bool changed = false;
    const auto range = chosen.getEditTimeRange();

    const auto set = [&changed] (te::Clip& c, bool muted)
    {
        if (c.isMuted() != muted)
        {
            c.setMuted (muted);
            changed = true;
        }
    };

    for (auto t : { &guitar, findSoundTrack (guitar) })
        if (t != nullptr)
            for (auto c : t->getClips())
                if (c == &chosen || c->getEditTimeRange().overlaps (range))
                    set (*c, c != &chosen);

    return changed;
}

juce::Result playThrough (te::AudioTrack& guitar, te::WaveAudioClip& di, const Sound& sound, te::Clip** created)
{
    auto& edit = guitar.edit;
    auto& engine = edit.engine;
    auto& um = edit.getUndoManager();

    if (edit.getTransport().isRecording())
        return juce::Result::fail ("Ferma prima la registrazione");

    if (guitar.isFrozen (te::Track::anyFreeze))
        return juce::Result::fail (juce::String::fromUTF8 ("La chitarra \xc3\xa8 congelata: scongelala per provare un altro preset"));

    const auto source = di.getSourceFileReference().getFile();
    const auto name = juce::File::createLegalFileName (source.getFileNameWithoutExtension() + " - " + sound.name);
    const auto dest = source.getParentDirectory().getNonexistentChildFile (name, ".wav", false);
    const auto range = di.getEditTimeRange();

    // Il preset si mette sulla catena solo per il calcolo: annullando torna tutto com'era,
    // automazioni comprese
    const juce::String temporary ("Preset di passaggio");
    um.beginNewTransaction (temporary);
    auto applied = applySound (guitar, sound);

    if (applied.wasOk())
    {
        listenTo (guitar, di);
        edit.dispatchPendingUpdatesSynchronously();

        auto& transport = edit.getTransport();
        transport.stop (false, true);
        transport.freePlaybackContext();

        te::Renderer::Parameters p (edit);
        p.destFile = dest;
        p.audioFormat = engine.getAudioFileFormatManager().getWavFormat();
        p.bitDepth = 24;
        p.sampleRateForAudio = engine.getDeviceManager().getSampleRate();
        p.blockSizeForAudio = engine.getDeviceManager().getBlockSize();
        p.time = range;
        p.usePlugins = true;
        p.useMasterPlugins = false;
        p.checkNodesForAudio = false;
        p.canRenderInMono = false;
        p.tracksToDo.setBit (te::getAllTracks (edit).indexOf (&guitar));
        p.allowedClips.add (&di);

        {
            te::Track::Array only;
            only.add (&guitar);
            const te::FreezePointPlugin::ScopedTrackSoloIsolator isolator (edit, only);
            const te::Renderer::ScopedClipSlotDisabler noSlots (edit, only);
            te::Renderer::renderToFile ("Suono la DI con " + sound.name, p);
        }
    }

    // Durante il calcolo il motore puo' aprire altre voci: si torna fino alla nostra compresa
    while (um.getUndoDescriptions().contains (temporary))
        if (const bool last = um.getUndoDescription() == temporary; ! um.undo() || last)
            break;

    edit.dispatchPendingUpdatesSynchronously();
    edit.getTransport().ensureContextAllocated();

    if (applied.failed())
        return applied;

    const te::AudioFile audio (engine, dest);

    if (! audio.isValid())
    {
        dest.deleteFile();
        return juce::Result::fail ("Non riesco a calcolare la presa con " + sound.name);
    }

    um.beginNewTransaction ("DI con " + sound.name);
    auto track = ensureSoundTrack (guitar);
    auto clip = track != nullptr ? te::insertWaveClip (*track, sound.name, dest, { range, {} }, te::DeleteExistingClips::no) : nullptr;

    if (clip == nullptr)
        return juce::Result::fail ("Non riesco a mettere la presa nel progetto");

    clip->state.setProperty (playedThroughProperty, di.itemID, &um);
    clip->state.setProperty (presetProperty, sound.name, &um);
    listenTo (guitar, *clip);

    if (created != nullptr)
        *created = clip.get();

    return juce::Result::ok();
}

} // namespace sonora::guitar
