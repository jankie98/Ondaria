/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "GuitarTakes.h"
#include "Groups.h"
#include "dsp/Loudness.h"

namespace te = tracktion;

namespace sonora::guitar
{

namespace
{
    /** Le prese calcolate da una DI, e non registrate con lei. */
    const juce::Identifier playedThroughProperty ("ondariaPlayedThrough");

    /** Le note di una clip rifatta: da quale DI viene, e con quale preset. */
    const juce::Identifier presetProperty ("ondariaPreset");

    /** La catena con cui e' stata fatta, per rimetterla sulla chitarra. */
    const juce::Identifier chainProperty ("ondariaChain");

    /** "Stesso volume": acceso sulla traccia della chitarra, e di quanto ha spostato ogni clip. */
    const juce::Identifier sameVolumeProperty ("ondariaSameVolume"), matchProperty ("ondariaMatchDb");

    /** Quanto suona forte la parte di file che la clip usa, senza il suo volume. */
    double loudnessOf (te::WaveAudioClip& c)
    {
        std::unique_ptr<juce::AudioFormatReader> reader (c.edit.engine.getAudioFileFormatManager().readFormatManager
                                                             .createReaderFor (c.getSourceFileReference().getFile()));

        if (reader == nullptr || reader->sampleRate <= 0.0)
            return dsp::Loudness::silence;

        const auto position = c.getPosition();
        const auto start = std::clamp ((juce::int64) (position.getOffset().inSeconds() * reader->sampleRate), (juce::int64) 0, reader->lengthInSamples);
        const auto end = std::clamp (start + (juce::int64) (position.getLength().inSeconds() * reader->sampleRate), start, reader->lengthInSamples);
        dsp::Loudness loudness (reader->sampleRate);
        juce::AudioBuffer<float> block (2, 32768);

        for (auto at = start; at < end; at += block.getNumSamples())
        {
            const int num = (int) std::min ((juce::int64) block.getNumSamples(), end - at);
            reader->read (&block, 0, num, at, true, true);
            loudness.process (block.getReadPointer (0), block.getReadPointer (1), (size_t) num);
        }

        return loudness.getLufs();
    }

    void setMatch (te::WaveAudioClip& c, float db)
    {
        const float before = c.state[matchProperty];

        if (std::abs (before - db) < 0.05f)
            return;

        auto um = &c.edit.getUndoManager();
        // Il volume che uno ha dato alla clip resta sotto
        c.setGainDB (c.getGainDB() - before + db);
        c.state.setProperty (matchProperty, db, um);
    }

    te::WaveAudioClip* findWave (te::AudioTrack& guitar, te::EditItemID id)
    {
        return dynamic_cast<te::WaveAudioClip*> (te::findClipForID (guitar.edit, id));
    }

    void matchVersions (te::AudioTrack& guitar, te::EditItemID di)
    {
        const bool on = hasSameVolume (guitar);
        std::optional<double> target;

        for (auto& v : getVersions (guitar, di))
        {
            auto c = v.kind != Version::Kind::now ? findWave (guitar, v.clip) : nullptr;

            if (c == nullptr)
                continue;

            const auto loudness = on ? loudnessOf (*c) : dsp::Loudness::silence;

            if (loudness <= dsp::Loudness::silence)
                setMatch (*c, 0.0f);
            else if (! target)
            {
                target = loudness;
                setMatch (*c, 0.0f);
            }
            else
                setMatch (*c, juce::jlimit (-24.0f, 18.0f, (float) (*target - loudness)));
        }
    }

    /** Suona la DI nella catena, con un altro suono se c'e', e scrive il risultato in dest. Annullando
        torna tutto com'era, automazioni comprese. */
    juce::Result renderTo (const juce::File& dest, te::AudioTrack& guitar, te::WaveAudioClip& di, const Sound* sound, const juce::String& title)
    {
        auto& edit = guitar.edit;
        auto& engine = edit.engine;
        auto& um = edit.getUndoManager();
        const juce::String temporary ("Preset di passaggio");
        um.beginNewTransaction (temporary);
        auto applied = sound != nullptr ? applySound (guitar, *sound) : juce::Result::ok();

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
            p.time = di.getEditTimeRange();
            p.usePlugins = true;
            p.useMasterPlugins = false;
            p.checkNodesForAudio = false;
            p.canRenderInMono = false;
            p.tracksToDo.setBit (te::getAllTracks (edit).indexOf (&guitar));
            p.allowedClips.add (&di);

            te::Track::Array only;
            only.add (&guitar);
            const groups::ScopedUnmute groupHeard (guitar);
            const te::FreezePointPlugin::ScopedTrackSoloIsolator isolator (edit, only);
            const te::Renderer::ScopedClipSlotDisabler noSlots (edit, only);
            te::Renderer::renderToFile (title, p);
        }

        // Durante il calcolo il motore puo' aprire altre voci: si torna fino alla nostra compresa
        while (um.getUndoDescriptions().contains (temporary))
            if (const bool last = um.getUndoDescription() == temporary; ! um.undo() || last)
                break;

        edit.dispatchPendingUpdatesSynchronously();
        edit.getTransport().ensureContextAllocated();

        if (applied.failed())
            return applied;

        if (! te::AudioFile (engine, dest).isValid())
        {
            dest.deleteFile();
            return juce::Result::fail ("Non riesco a calcolare la presa");
        }

        return juce::Result::ok();
    }

    /** I suoni con content vengono messi sulla catena; keep dice di usare la catena com'e'. */
    juce::Result makeVersions (te::AudioTrack& guitar, te::WaveAudioClip& di, const std::vector<Sound>& sounds, bool keep, std::vector<te::Clip*>* created)
    {
        auto& edit = guitar.edit;
        auto& um = edit.getUndoManager();

        if (edit.getTransport().isRecording())
            return juce::Result::fail ("Ferma prima la registrazione");

        if (guitar.isFrozen (te::Track::anyFreeze))
            return juce::Result::fail (juce::String::fromUTF8 ("La chitarra \xc3\xa8 congelata: scongelala per provare altri suoni"));

        struct Made
        {
            const Sound* sound;
            juce::File file;
        };

        const auto source = di.getSourceFileReference().getFile();
        const auto range = di.getEditTimeRange();
        std::vector<Made> made;
        juce::StringArray problems;

        for (size_t i = 0; i < sounds.size(); ++i)
        {
            const auto& s = sounds[i];
            const auto dest = source.getParentDirectory().getNonexistentChildFile (juce::File::createLegalFileName (source.getFileNameWithoutExtension() + " - " + s.name), ".wav", false);
            const auto title = "Suono la DI con " + s.name + (sounds.size() > 1 ? " (" + juce::String (i + 1) + " di " + juce::String (sounds.size()) + ")" : juce::String());

            if (const auto r = renderTo (dest, guitar, di, keep ? nullptr : &s, title); r.wasOk())
                made.push_back ({ &s, dest });
            else
                problems.add (s.name + ": " + r.getErrorMessage());
        }

        if (! made.empty())
        {
            um.beginNewTransaction (made.size() == 1 ? "DI con " + made.front().sound->name : juce::String ("DI con ") + juce::String (made.size()) + " preset");
            auto track = ensureSoundTrack (guitar);
            te::Clip::Ptr first;

            for (auto& m : made)
            {
                auto clip = track != nullptr ? te::insertWaveClip (*track, m.sound->name, m.file, { range, {} }, te::DeleteExistingClips::no) : nullptr;

                if (clip == nullptr)
                {
                    problems.add (m.sound->name + ": non riesco a metterlo nel progetto");
                    continue;
                }

                clip->state.setProperty (playedThroughProperty, di.itemID, &um);
                clip->state.setProperty (presetProperty, m.sound->name, &um);

                if (m.sound->content != nullptr)
                    clip->state.setProperty (chainProperty, m.sound->content->toString (juce::XmlElement::TextFormat().singleLine().withoutHeader()), &um);

                if (first == nullptr)
                    first = clip;

                if (created != nullptr)
                    created->push_back (clip.get());
            }

            if (first != nullptr)
            {
                if (hasSameVolume (guitar))
                    matchVersions (guitar, di.itemID);

                listenTo (guitar, *first);
            }
        }

        return problems.isEmpty() ? juce::Result::ok() : juce::Result::fail (problems.joinIntoString (". "));
    }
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

//==============================================================================
std::vector<te::EditItemID> getCleanTakes (te::AudioTrack& guitar)
{
    std::vector<te::EditItemID> found;

    for (auto& t : getTakes (guitar))
        if (t.di.isValid())
            found.push_back (t.di);

    return found;
}

std::vector<Version> getVersions (te::AudioTrack& guitar, te::EditItemID di)
{
    std::vector<Version> found;

    if (te::findClipForID (guitar, di) == nullptr)
        return found;

    found.push_back ({ Version::Kind::now, di, {}, 0.0f });

    const auto add = [&] (Version::Kind kind, te::EditItemID id)
    {
        if (auto c = te::findClipForID (guitar.edit, id))
            found.push_back ({ kind, id, c->state[presetProperty].toString(), c->state[matchProperty] });
    };

    // Vanno nell'ordine in cui sono nate: quella registrata con la DI viene per forza prima
    for (auto& t : getTakes (guitar))
    {
        if (t.di == di && t.sound.isValid())
            add (Version::Kind::recorded, t.sound);
        else if (! t.di.isValid() && getDiOf (guitar, t) == di)
            add (Version::Kind::made, t.sound);
    }

    return found;
}

juce::Result playThrough (te::AudioTrack& guitar, te::WaveAudioClip& di, const std::vector<Sound>& sounds, std::vector<te::Clip*>* created)
{
    return makeVersions (guitar, di, sounds, false, created);
}

juce::Result keepSound (te::AudioTrack& guitar, te::WaveAudioClip& di, te::Clip** created)
{
    Sound sound;
    auto name = getSoundName (guitar);

    if (name.isEmpty())
        name = "Il mio suono";
    else if (isSoundModified (guitar))
        name << " (modificato)";

    if (auto r = captureSound (guitar, name, sound); r.failed())
        return r;

    std::vector<te::Clip*> made;
    auto r = makeVersions (guitar, di, { sound }, true, &made);

    if (created != nullptr && ! made.empty())
        *created = made.front();

    return r;
}

juce::Result useSoundOf (te::AudioTrack& guitar, te::EditItemID version)
{
    auto c = te::findClipForID (guitar.edit, version);
    auto xml = c != nullptr ? juce::parseXML (c->state[chainProperty].toString()) : nullptr;

    if (xml == nullptr)
        return juce::Result::fail (juce::String::fromUTF8 ("Di questa versione resta solo l'audio, non il suono con cui \xc3\xa8 stata fatta"));

    Sound sound;
    sound.name = c->state[presetProperty].toString();
    sound.content = std::move (xml);
    return applySound (guitar, sound);
}

bool hasSameVolume (te::AudioTrack& guitar)
{
    return guitar.state.getProperty (sameVolumeProperty, true);
}

void setSameVolume (te::AudioTrack& guitar, bool on)
{
    guitar.state.setProperty (sameVolumeProperty, on, &guitar.edit.getUndoManager());

    for (auto di : getCleanTakes (guitar))
        matchVersions (guitar, di);
}

} // namespace sonora::guitar
