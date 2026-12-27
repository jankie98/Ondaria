/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "Sidechain.h"
#include "Session.h"

namespace te = tracktion;

namespace sonora::sidechain
{

namespace
{
    te::AudioTrack* findSource (const te::Plugin& p)
    {
        const auto id = p.getSidechainSourceID();
        return id.isValid() ? dynamic_cast<te::AudioTrack*> (te::findTrackForID (p.edit, id)) : nullptr;
    }

    /** Il suono di listener dipende da quello di target, anche passando da altre tracce? */
    bool dependsOn (te::AudioTrack& listener, te::AudioTrack& target)
    {
        juce::Array<te::AudioTrack*> toVisit { &listener }, visited;

        while (! toVisit.isEmpty())
        {
            auto t = toVisit.removeAndReturn (toVisit.size() - 1);

            if (t == &target)
                return true;

            if (! visited.addIfNotAlreadyThere (t))
                continue;

            for (auto p : t->pluginList)
                if (auto source = findSource (*p))
                    toVisit.add (source);

            for (auto other : te::getAudioTracks (t->edit))
                if (other->getOutput().getDestinationTrack() == t)
                    toVisit.add (other);
        }

        return false;
    }

    bool canFollow (te::Track& track, te::AudioTrack& source)
    {
        // Un gruppo e il Master stanno a valle di ogni traccia: seguirne una non puo' fare un giro
        auto listener = dynamic_cast<te::AudioTrack*> (&track);
        // Un ritorno riceve le mandate di tutte le tracce, quindi puo' dipendere da ognuna
        return &track.edit == &source.edit && ! session::getReturnBus (source) && (listener == nullptr || ! dependsOn (source, *listener));
    }

    void clear (te::Plugin& p)
    {
        if (p.getSidechainSourceID().isValid())
            p.setSidechainSourceID ({});

        if (auto comp = dynamic_cast<te::CompressorPlugin*> (&p); comp != nullptr && comp->useSidechainTrigger.get())
            comp->useSidechainTrigger = false;
    }
}

bool isSupported (const te::Plugin& p)
{
    return dynamic_cast<const te::CompressorPlugin*> (&p) != nullptr
        && p.getOwnerTrack() != nullptr
        && const_cast<te::Plugin&> (p).canSidechain();
}

te::AudioTrack* getSource (const te::Plugin& p)
{
    return isSupported (p) ? findSource (p) : nullptr;
}

void setSource (te::Plugin& p, te::AudioTrack* source)
{
    if (source == nullptr)
        return clear (p);

    auto comp = dynamic_cast<te::CompressorPlugin*> (&p);
    auto track = p.getOwnerTrack();

    if (comp == nullptr || track == nullptr || ! isSupported (p) || ! canFollow (*track, *source))
        return;

    if (p.getNumWires() == 0)
        p.guessSidechainRouting();

    p.setSidechainSourceID (source->itemID);
    comp->useSidechainTrigger = true;
}

std::vector<te::AudioTrack*> getAvailableSources (const te::Plugin& p)
{
    std::vector<te::AudioTrack*> result;
    auto track = p.getOwnerTrack();

    if (track != nullptr && isSupported (p))
        for (auto t : te::getAudioTracks (p.edit))
            if (canFollow (*track, *t))
                result.push_back (t);

    return result;
}

void dropIfImpossible (te::Plugin& p, te::Track& destination)
{
    if (auto source = findSource (p); source != nullptr && ! canFollow (destination, *source))
        clear (p);
}

void forgetTrack (te::AudioTrack& track)
{
    for (auto t : te::getAllTracks (track.edit))
        for (auto p : t->pluginList)
            if (findSource (*p) == &track)
                clear (*p);
}

te::AudioTrack* findActiveSource (te::Track& track)
{
    for (auto p : track.pluginList)
        if (p->isEnabled())
            if (auto source = getSource (*p))
                return source;

    return nullptr;
}

} // namespace sonora::sidechain
