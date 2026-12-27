/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "Groups.h"
#include "Sidechain.h"

namespace te = tracktion;

namespace sonora::groups
{

namespace
{
    const juce::Identifier closedProperty ("sonoraGroupClosed");
}

std::vector<te::FolderTrack*> getGroups (te::Edit& e)
{
    std::vector<te::FolderTrack*> result;

    for (auto t : te::getTopLevelTracks (e))
        if (auto g = dynamic_cast<te::FolderTrack*> (t))
            result.push_back (g);

    return result;
}

te::FolderTrack* getGroupOf (const te::Track& t)
{
    return t.getParentFolderTrack();
}

std::vector<te::AudioTrack*> getTracks (const te::FolderTrack& g)
{
    std::vector<te::AudioTrack*> result;

    for (auto t : g.getAllAudioSubTracks (true))
        result.push_back (t);

    return result;
}

std::vector<te::Track*> getVisibleTracks (te::Edit& e)
{
    std::vector<te::Track*> result;

    for (auto t : te::getTopLevelTracks (e))
    {
        if (t->isAudioTrack())
            result.push_back (t);

        if (auto g = dynamic_cast<te::FolderTrack*> (t))
        {
            result.push_back (g);

            if (isOpen (*g))
                for (auto child : getTracks (*g))
                    result.push_back (child);
        }
    }

    return result;
}

bool isOpen (const te::FolderTrack& g)
{
    return ! (bool) g.state[closedProperty];
}

void setOpen (te::FolderTrack& g, bool open)
{
    if (open)
        g.state.removeProperty (closedProperty, nullptr);
    else
        g.state.setProperty (closedProperty, true, nullptr);
}

bool canGroup (const std::vector<te::AudioTrack*>& tracks, juce::String* why)
{
    const auto fail = [why] (const char* reason)
    {
        if (why != nullptr)
            *why = juce::String::fromUTF8 (reason);

        return false;
    };

    if (tracks.empty())
        return fail ("Scegli prima le tracce da raggruppare");

    for (auto t : tracks)
    {
        if (session::getReturnBus (*t))
            return fail ("Un ritorno non entra in un gruppo: riceve le mandate di tutte le tracce");

        if (getGroupOf (*t) != nullptr)
            return fail ("Una di queste tracce \xc3\xa8 gi\xc3\xa0 in un gruppo");
    }

    return true;
}

te::FolderTrack* group (const std::vector<te::AudioTrack*>& tracks, const juce::String& name)
{
    if (! canGroup (tracks))
        return nullptr;

    // Nell'ordine del progetto, non in quello in cui sono state scelte
    auto& e = tracks.front()->edit;
    std::vector<te::AudioTrack::Ptr> ordered;

    for (auto t : te::getAudioTracks (e))
        if (std::find (tracks.begin(), tracks.end(), t) != tracks.end())
            ordered.push_back (t);

    const auto number = getGroups (e).size() + 1;
    auto g = e.insertNewFolderTrack (te::TrackInsertPoint (*ordered.front(), true), nullptr, true);

    if (g == nullptr)
        return nullptr;

    g->setName (name.isNotEmpty() ? name : "Gruppo " + juce::String (number));
    g->setColour (ordered.front()->getColour());

    for (auto& t : ordered)
        addTrack (*g, *t);

    return g.get();
}

void ungroup (te::FolderTrack& g)
{
    te::FolderTrack::Ptr keepAlive (&g);
    te::Track::Ptr previous (&g);

    for (auto t : getTracks (g))
    {
        te::Track::Ptr track (t);
        g.edit.moveTrack (track, te::TrackInsertPoint (nullptr, previous.get()));
        previous = track;
    }

    g.edit.deleteTrack (&g);
}

bool addTrack (te::FolderTrack& g, te::AudioTrack& track)
{
    auto old = getGroupOf (track);

    if (&track.edit != &g.edit || old == &g || session::getReturnBus (track))
        return false;

    te::FolderTrack::Ptr previousGroup (old);
    const auto inside = getTracks (g);
    g.edit.moveTrack (&track, te::TrackInsertPoint (&g, inside.empty() ? nullptr : inside.back()));

    if (previousGroup != nullptr && getTracks (*previousGroup).empty())
        g.edit.deleteTrack (previousGroup.get());

    return getGroupOf (track) == &g;
}

void removeTrack (te::AudioTrack& track)
{
    te::FolderTrack::Ptr g (getGroupOf (track));

    if (g == nullptr)
        return;

    track.edit.moveTrack (&track, te::TrackInsertPoint (nullptr, g.get()));

    if (getTracks (*g).empty())
        track.edit.deleteTrack (g.get());
}

void deleteGroup (te::FolderTrack& g)
{
    stop (g);

    for (auto t : getTracks (g))
        sidechain::forgetTrack (*t);

    g.edit.deleteTrack (&g);
}

//==============================================================================
void launchScene (te::FolderTrack& g, int sceneIndex)
{
    session::launchScene (g.edit, getTracks (g), sceneIndex);
}

void stop (te::FolderTrack& g)
{
    for (auto t : getTracks (g))
        session::stopTrack (*t);
}

session::SceneState getSceneState (const te::FolderTrack& g, int sceneIndex)
{
    return session::getSceneState (g.edit, getTracks (g), sceneIndex);
}

//==============================================================================
ScopedUnmute::ScopedUnmute (const te::Track& t)
{
    if (auto g = getGroupOf (t); g != nullptr && g->isMuted (false))
    {
        group = g;
        group->setMute (false);
    }
}

ScopedUnmute::~ScopedUnmute()
{
    if (group != nullptr)
        group->setMute (true);
}

} // namespace sonora::groups
