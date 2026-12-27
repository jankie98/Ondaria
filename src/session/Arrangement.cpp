/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "Arrangement.h"
#include "Warp.h"
#include "Session.h"
#include "Freeze.h"
#include "Groups.h"

namespace te = tracktion;
using namespace tracktion::literals;

namespace sonora::arrangement
{

juce::Array<te::Clip*> getClips (te::AudioTrack& t)
{
    juce::Array<te::Clip*> result;

    for (auto c : t.getClips())
        result.add (c);

    return result;
}

te::BeatDuration barLength (te::Edit& e)
{
    return te::BeatDuration::fromBeats ((double) e.tempoSequence.getTimeSigAt (0_tp).numerator.get());
}

double adaptiveGridBeats (double pixelsPerBeat, double beatsPerBar, double minPixels)
{
    if (pixelsPerBeat <= 0.0)
        return beatsPerBar;

    // Dal 1/32 in su: suddivisioni del beat, poi beat, battuta e gruppi di battute
    for (double beats : { 0.125, 0.25, 0.5, 1.0 })
        if (beats * pixelsPerBeat >= minPixels)
            return beats;

    for (double bars = 1.0; bars < 1024.0; bars *= 2.0)
        if (bars * beatsPerBar * pixelsPerBeat >= minPixels)
            return bars * beatsPerBar;

    return 1024.0 * beatsPerBar;
}

juce::String gridName (double beats, double beatsPerBar)
{
    if (beats >= beatsPerBar - 1.0e-9)
    {
        const int bars = juce::roundToInt (beats / beatsPerBar);
        return bars == 1 ? juce::String ("1 battuta") : juce::String (bars) + " battute";
    }

    // Un beat e' un quarto: 1 beat = 1/4, mezzo beat = 1/8...
    const int denominator = juce::roundToInt (4.0 / beats);
    return "1/" + juce::String (denominator);
}

te::MidiClip* createMidiClip (te::AudioTrack& t, te::BeatPosition start, int lengthInBars)
{
    auto& ts = t.edit.tempoSequence;
    start = juce::jmax (0_bp, start);
    const auto length = barLength (t.edit) * (double) juce::jmax (1, lengthInBars);
    auto clip = te::insertMIDIClip (t, "Clip MIDI", ts.toTime (te::BeatRange (start, length)));

    if (clip == nullptr)
        return nullptr;

    clip->setColour (t.getColour());
    return clip.get();
}

te::Clip* createClipFromFile (te::AudioTrack& t, te::BeatPosition start, const juce::File& file)
{
    auto& e = t.edit;
    auto& ts = e.tempoSequence;
    start = juce::jmax (0_bp, start);
    const auto startTime = ts.toTime (start);

    if (file.hasFileExtension (te::soundFileExtensions))
    {
        te::AudioFile audioFile (e.engine, file);

        if (! audioFile.isValid())
            return nullptr;

        auto clip = te::insertWaveClip (t, file.getFileNameWithoutExtension(), file,
                                        { { startTime, te::TimeDuration::fromSeconds (audioFile.getLength()) } },
                                        te::DeleteExistingClips::no);

        if (clip == nullptr)
            return nullptr;

        warp::prepareImported (*clip);
        clip->setColour (t.getColour());
        return clip.get();
    }

    if (file.hasFileExtension (te::midiFileExtensions))
    {
        if (auto clip = te::createClipFromFile (file, t, te::MidiList::looksLikeMPEData (file)))
        {
            clip->setName (file.getFileNameWithoutExtension());
            clip->setStart (startTime, false, true);
            clip->setColour (t.getColour());
            return clip.get();
        }
    }

    return nullptr;
}

void moveClip (te::Clip& c, te::BeatPosition newStart, te::AudioTrack* newTrack)
{
    auto& ts = c.edit.tempoSequence;
    newStart = juce::jmax (0_bp, newStart);

    if (newTrack != nullptr && newTrack != c.getTrack())
        c.moveTo (*newTrack);

    if (newStart != c.getStartBeat())
        c.setStart (ts.toTime (newStart), false, true);
}

void resizeClip (te::Clip& c, te::BeatDuration newLength, te::BeatDuration minLength)
{
    auto& ts = c.edit.tempoSequence;
    newLength = juce::jmax (minLength, newLength);
    c.setEnd (ts.toTime (c.getStartBeat() + newLength), true);
}

te::Clip* duplicateClip (te::Clip& c)
{
    auto track = dynamic_cast<te::AudioTrack*> (c.getTrack());

    if (track == nullptr)
        return nullptr;

    auto state = c.state.createCopy();
    te::EditItemID::remapIDs (state, nullptr, c.edit);

    auto copy = te::insertClipWithState (*track, state);

    if (copy != nullptr)
        copy->setStart (c.edit.tempoSequence.toTime (c.getEndBeat()), false, true);

    return copy;
}

void deleteClip (te::Clip& c)
{
    c.removeFromParent();
}

//==============================================================================
namespace
{
    te::BeatDuration offsetInBeats (const te::Clip& c)      { return c.getOffsetInBeats(); }

    /** L'offset e' scritto in secondi: si converte al tempo dell'inizio della clip. */
    void setOffsetInBeats (te::Clip& c, te::BeatDuration offset)
    {
        const auto beatsPerSecond = c.edit.tempoSequence.getBeatsPerSecondAt (c.getPosition().getStart());
        c.setOffset (te::TimeDuration::fromSeconds (offset.inBeats() / beatsPerSecond));
    }

    bool followsTempo (te::Clip& c)
    {
        auto audio = dynamic_cast<te::AudioClipBase*> (&c);
        return audio == nullptr || audio->getAutoTempo();
    }

    /** Mette una clip appena inserita al suo posto, anche se li' il tempo e' diverso. */
    void place (te::Clip& c, te::BeatPosition start, te::BeatDuration length, te::BeatDuration offset, bool inBeats)
    {
        auto& ts = c.edit.tempoSequence;
        c.setStart (ts.toTime (start), false, true);

        if (inBeats)
        {
            c.setEnd (ts.toTime (start + length), true);
            setOffsetInBeats (c, offset);
        }
    }

    te::Clip* insertCopy (te::AudioTrack& track, juce::ValueTree state)
    {
        te::EditItemID::remapIDs (state, nullptr, track.edit);
        return te::insertClipWithState (track, state);
    }

    juce::File joinFolder (te::Edit& e)
    {
        auto editFile = te::EditFileOperations (e).getEditFile();
        auto folder = editFile != juce::File() && editFile.getParentDirectory().isDirectory()
                        ? editFile.getParentDirectory().getChildFile ("Unite")
                        : e.engine.getTemporaryFileManager().getTempDirectory().getChildFile ("Unite");
        folder.createDirectory();
        return folder;
    }

    /** Le clip audio di una traccia in un file solo, senza device ne' fader. */
    te::Clip* joinAudio (te::AudioTrack& track, const juce::Array<te::Clip*>& clips, juce::String& error)
    {
        auto& e = track.edit;
        auto& engine = e.engine;
        auto range = clips.getFirst()->getEditTimeRange();
        bool warped = false;

        for (auto c : clips)
        {
            range = range.getUnionWith (c->getEditTimeRange());
            warped = warped || followsTempo (*c);
        }

        auto& transport = e.getTransport();
        transport.stop (false, true);
        transport.freePlaybackContext();

        te::Renderer::Parameters p (e);
        p.destFile = joinFolder (e).getNonexistentChildFile (juce::File::createLegalFileName (clips.getFirst()->getName()), ".wav", false);
        p.audioFormat = engine.getAudioFileFormatManager().getWavFormat();
        p.bitDepth = 32;
        p.sampleRateForAudio = engine.getDeviceManager().getSampleRate();
        p.blockSizeForAudio = engine.getDeviceManager().getBlockSize();
        p.time = range;
        p.usePlugins = false;
        p.useMasterPlugins = false;
        p.checkNodesForAudio = false;
        p.tracksToDo.setBit (te::getAllTracks (e).indexOf (&track));
        p.allowedClips = clips;

        {
            // La traccia si sente anche se e' muta o se un'altra e' in solo
            te::Track::Array only;
            only.add (&track);
            const groups::ScopedUnmute groupHeard (track);
            const te::FreezePointPlugin::ScopedTrackSoloIsolator isolator (e, only);
            const te::Renderer::ScopedClipSlotDisabler noSlots (e, only);
            te::Renderer::renderToFile ("Unisci le clip", p);
        }

        transport.ensureContextAllocated();
        const te::AudioFile audio (engine, p.destFile);

        if (! audio.isValid())
        {
            p.destFile.deleteFile();
            error = "Non riesco a scrivere il file delle clip unite";
            return nullptr;
        }

        auto joined = te::insertWaveClip (track, clips.getFirst()->getName(), p.destFile, { range, {} }, te::DeleteExistingClips::no);

        if (joined == nullptr)
        {
            error = "Non riesco a creare la clip unita";
            return nullptr;
        }

        auto& ts = e.tempoSequence;
        auto loopInfo = joined->getLoopInfo();
        loopInfo.setNumBeats ((ts.toBeats (range.getEnd()) - ts.toBeats (range.getStart())).inBeats() * audio.getLength() / range.getLength().inSeconds());
        joined->setLoopInfo (loopInfo);
        warp::setWarped (*joined, warped);
        joined->setPosition ({ range, {} });
        return joined.get();
    }
}

void trimClipStart (te::Clip& c, te::BeatPosition newStart, te::BeatDuration minLength)
{
    auto& ts = c.edit.tempoSequence;
    newStart = juce::jlimit (0_bp, juce::jmax (0_bp, c.getEndBeat() - minLength), newStart);

    // Verso sinistra si riscopre al massimo quello che era nascosto
    if (const auto missing = (c.getStartBeat() - newStart) - offsetInBeats (c); missing > te::BeatDuration::fromBeats (1.0e-6))
    {
        if (auto mc = dynamic_cast<te::MidiClip*> (&c); mc != nullptr && ! mc->isLooping())
        {
            mc->getSequence().moveAllBeatPositions (missing, &c.edit.getUndoManager());
            setOffsetInBeats (c, offsetInBeats (c) + missing);
        }
        else
        {
            newStart = c.getStartBeat() - offsetInBeats (c);
        }
    }

    if (newStart != c.getStartBeat())
        c.setStart (ts.toTime (newStart), true, false);
}

juce::Array<te::Clip*> splitClips (const juce::Array<te::Clip*>& clips, te::BeatPosition at)
{
    juce::Array<te::Clip*> right;

    for (auto c : clips)
        if (auto t = dynamic_cast<te::AudioTrack*> (c->getTrack()))
            if (auto half = t->splitClip (*c, c->edit.tempoSequence.toTime (at)))
                right.add (half);

    return right;
}

te::Clip* copyInPlace (te::Clip& c)
{
    auto track = dynamic_cast<te::AudioTrack*> (c.getTrack());
    return track != nullptr ? insertCopy (*track, c.state.createCopy()) : nullptr;
}

juce::Array<te::Clip*> duplicateClips (const juce::Array<te::Clip*>& clips)
{
    juce::Array<te::Clip*> copies;

    if (clips.isEmpty())
        return copies;

    auto start = clips.getFirst()->getStartBeat(), end = clips.getFirst()->getEndBeat();

    for (auto c : clips)
    {
        start = juce::jmin (start, c->getStartBeat());
        end = juce::jmax (end, c->getEndBeat());
    }

    for (auto c : clips)
        if (auto copy = copyInPlace (*c))
        {
            place (*copy, c->getStartBeat() + (end - start), c->getEndBeat() - c->getStartBeat(), offsetInBeats (*c), followsTempo (*c));
            copies.add (copy);
        }

    return copies;
}

juce::Result joinClips (const juce::Array<te::Clip*>& clips, juce::Array<te::Clip*>& joined)
{
    std::vector<std::pair<te::AudioTrack*, juce::Array<te::Clip*>>> groups;

    for (auto c : clips)
        if (auto t = dynamic_cast<te::AudioTrack*> (c->getTrack()))
        {
            auto g = std::find_if (groups.begin(), groups.end(), [t] (auto& x) { return x.first == t; });

            if (g == groups.end())
                groups.push_back ({ t, { c } });
            else
                g->second.add (c);
        }

    std::erase_if (groups, [] (auto& g) { return g.second.size() < 2; });

    if (groups.empty())
        return juce::Result::fail (juce::String::fromUTF8 ("Per unire servono almeno due clip sulla stessa traccia"));

    // Prima i controlli, cosi' non si resta a meta'
    for (auto& [t, list] : groups)
    {
        if (freeze::isFrozen (*t))
            return juce::Result::fail (juce::String::fromUTF8 ("La traccia \xc3\xa8 congelata: scongelala per unire le clip"));

        const bool midi = list.getFirst()->isMidi();

        for (auto c : list)
            if (c->isMidi() != midi)
                return juce::Result::fail ("Le clip MIDI e quelle audio non si possono unire tra loro");
    }

    for (auto& [t, list] : groups)
    {
        te::TrackItem::sortByTime (list);
        const auto colour = list.getFirst()->getColour();
        te::Clip* result = nullptr;

        if (list.getFirst()->isMidi())
        {
            juce::Array<te::MidiClip*> midi;

            for (auto c : list)
                if (auto mc = dynamic_cast<te::MidiClip*> (c))
                    midi.add (mc);

            const juce::Array<te::Clip*> before (t->getClips());

            if (auto r = te::mergeMidiClips (midi); r.failed())
                return juce::Result::fail ("Non riesco a unire le clip MIDI");

            for (auto c : t->getClips())
                if (! before.contains (c))
                    result = c;
        }
        else
        {
            juce::String error;
            result = joinAudio (*t, list, error);

            if (result == nullptr)
                return juce::Result::fail (error);

            for (auto c : list)
                c->removeFromParent();
        }

        if (result != nullptr)
        {
            result->setColour (colour);
            joined.add (result);
        }
    }

    return juce::Result::ok();
}

bool toggleMute (const juce::Array<te::Clip*>& clips)
{
    const bool mute = std::any_of (clips.begin(), clips.end(), [] (auto c) { return ! c->isMuted(); });

    for (auto c : clips)
        c->setMuted (mute);

    return mute;
}

void setFade (te::AudioClipBase& c, FadeEdge edge, te::TimeDuration length)
{
    const auto other = edge == FadeEdge::start ? c.getFadeOut() : c.getFadeIn();
    length = juce::jlimit (te::TimeDuration(), juce::jmax (te::TimeDuration(), c.getPosition().getLength() - other), length);

    if (edge == FadeEdge::start)
        c.setFadeIn (length);
    else
        c.setFadeOut (length);
}

//==============================================================================
void Clipboard::copy (const juce::Array<te::Clip*>& clips)
{
    if (clips.isEmpty())
        return;

    items.clear();
    auto tracks = te::getAudioTracks (clips.getFirst()->edit);
    int first = tracks.size(), last = 0;
    auto start = clips.getFirst()->getStartBeat();

    for (auto c : clips)
    {
        const int index = tracks.indexOf (dynamic_cast<te::AudioTrack*> (c->getTrack()));
        first = juce::jmin (first, index);
        last = juce::jmax (last, index);
        start = juce::jmin (start, c->getStartBeat());
    }

    for (auto c : clips)
    {
        Item i;
        i.state = c->state.createCopy();
        i.track = tracks.indexOf (dynamic_cast<te::AudioTrack*> (c->getTrack())) - first;
        i.start = c->getStartBeat() - start;
        i.length = c->getEndBeat() - c->getStartBeat();
        i.offset = offsetInBeats (*c);
        i.followsTempo = followsTempo (*c);

        if (auto audio = dynamic_cast<te::AudioClipBase*> (c))
            i.source = audio->getOriginalFile();

        items.push_back (std::move (i));
    }

    numTracks = last - first + 1;
}

Clipboard::Pasted Clipboard::paste (te::AudioTrack& firstTrack, te::BeatPosition at) const
{
    Pasted result;
    auto& e = firstTrack.edit;
    auto tracks = te::getAudioTracks (e);
    const int first = juce::jmax (0, juce::jmin (tracks.indexOf (&firstTrack), tracks.size() - numTracks));
    result.end = at;

    for (auto& i : items)
    {
        auto track = tracks[first + i.track];

        if (track == nullptr || freeze::isFrozen (*track))
        {
            ++result.skipped;
            continue;
        }

        auto state = i.state.createCopy();

        // In un altro progetto il percorso relativo non varrebbe piu'
        if (i.source != juce::File())
            state.setProperty (te::IDs::source, te::SourceFileReference::findPathFromFile (e, i.source, true), nullptr);

        auto c = insertCopy (*track, state);

        if (c == nullptr)
        {
            ++result.skipped;
            continue;
        }

        place (*c, at + i.start, i.length, i.offset, i.followsTempo);
        result.clips.add (c);
        result.end = juce::jmax (result.end, c->getEndBeat());
    }

    return result;
}

bool isAnyTrackPlayingSession (te::Edit& e)
{
    for (auto t : te::getAudioTracks (e))
        if (t->playSlotClips.get())
            return true;

    return false;
}

void backToArrangement (te::Edit& e)
{
    session::stopAllClips (e);

    for (auto t : te::getAudioTracks (e))
        t->playSlotClips = false;
}

te::BeatPosition getEndOfContent (te::Edit& e, int minBars)
{
    auto end = te::BeatPosition() + barLength (e) * (double) minBars;

    for (auto t : te::getAudioTracks (e))
        for (auto c : t->getClips())
            end = juce::jmax (end, c->getEndBeat());

    return end;
}

} // namespace sonora::arrangement
