/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "TrackUI.h"
#include "session/Groups.h"

/** Quello che session e arrangement mostrano allo stesso modo dei gruppi: freccia, fascia e voci dei menu. */
namespace sonora::groupui
{

constexpr int foldWidth = 20;           ///< della freccia davanti al nome

/** Cosa fare dopo un comando: dirlo, e scegliere la traccia che ne esce. */
struct Actions
{
    std::function<void (const juce::String&)> status;
    std::function<void (tracktion::Track*)> select;
};

/** La fascia che tiene insieme un gruppo aperto e le sue tracce. */
inline void drawBand (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour groupColour)
{
    g.setColour (colours::background.interpolatedWith (groupColour, theme::current() == theme::Kind::dark ? 0.06f : 0.14f));
    g.fillRoundedRectangle (area, metrics::radius + 4.0f);
}

/** Freccia in giu' se si vedono le sue tracce, a destra se e' chiuso. */
inline void drawFold (juce::Graphics& g, juce::Rectangle<float> area, const tracktion::FolderTrack& group, bool over)
{
    icons::draw (g, icons::chevron (groups::isOpen (group) ? 0 : 1), area.withSizeKeepingCentre (11.0f, 11.0f), over ? colours::text : colours::textMid);
}

/** Le tracce scelte diventano un gruppo. */
inline void groupTracks (const std::vector<tracktion::AudioTrack*>& tracks, const Actions& actions)
{
    juce::String why;

    if (! groups::canGroup (tracks, &why))
        return actions.status (why);

    tracks.front()->edit.getUndoManager().beginNewTransaction ("Raggruppa tracce");

    if (auto g = groups::group (tracks))
    {
        actions.select (g);
        actions.status (g->getName() + ": " + trackui::describe (*g) + juce::String::fromUTF8 (", suonano insieme nei suoi effetti e nel suo fader. Ctrl+Maiusc+G per separarle"));
    }
}

inline void ungroup (tracktion::FolderTrack& group, const Actions& actions)
{
    const auto tracks = groups::getTracks (group);
    const auto name = group.getName();
    group.edit.getUndoManager().beginNewTransaction ("Separa " + name);
    groups::ungroup (group);
    actions.select (tracks.empty() ? nullptr : tracks.front());
    actions.status (name + " separato: le tracce sono di nuovo da sole");
}

inline void toggleOpen (tracktion::FolderTrack& group)       { groups::setOpen (group, ! groups::isOpen (group)); }

/** Le voci sui gruppi nel menu di una traccia. chosen: tutte quelle scelte, lei compresa. */
inline void addTrackItems (juce::PopupMenu& m, tracktion::AudioTrack& track, const std::vector<tracktion::AudioTrack*>& chosen, Actions actions)
{
    using namespace tracktion;

    if (session::getReturnBus (track))
        return;

    AudioTrack::Ptr t (&track);
    auto current = groups::getGroupOf (track);

    if (current == nullptr)
    {
        std::vector<AudioTrack::Ptr> tracks (chosen.begin(), chosen.end());
        juce::PopupMenu::Item item (tracks.size() > 1 ? "Raggruppa " + juce::String (tracks.size()) + " tracce" : juce::String ("Raggruppa traccia"));
        item.shortcutKeyDescription = tracks.size() > 1 ? "Ctrl+G" : "";
        item.setAction ([tracks, actions]
        {
            std::vector<AudioTrack*> still;

            for (auto& p : tracks)
                still.push_back (p.get());

            groupTracks (still, actions);
        });
        m.addItem (std::move (item));
    }
    else
    {
        m.addItem ("Togli da " + current->getName(), [t, actions]
        {
            t->edit.getUndoManager().beginNewTransaction ("Togli dal gruppo");
            groups::removeTrack (*t);
            actions.select (t.get());
        });
    }

    juce::PopupMenu others;

    for (auto g : groups::getGroups (track.edit))
        if (g != current)
            others.addItem (g->getName(), [t, group = FolderTrack::Ptr (g), actions]
            {
                t->edit.getUndoManager().beginNewTransaction ("Sposta nel gruppo");

                if (groups::addTrack (*group, *t))
                {
                    groups::setOpen (*group, true);
                    actions.select (t.get());
                    actions.status (t->getName() + " spostata in " + group->getName());
                }
            });

    if (others.getNumItems() > 0)
        m.addSubMenu ("Sposta nel gruppo", others);
}

/** Le voci in fondo al menu di un gruppo. */
inline void addGroupItems (juce::PopupMenu& m, tracktion::FolderTrack& group, Actions actions)
{
    tracktion::FolderTrack::Ptr g (&group);

    m.addItem (groups::isOpen (group) ? "Chiudi il gruppo" : "Apri il gruppo", [g, actions]
    {
        toggleOpen (*g);
        actions.select (g.get());
    });

    juce::PopupMenu::Item separate ("Separa le tracce");
    separate.shortcutKeyDescription = "Ctrl+Maiusc+G";
    separate.setAction ([g, actions] { ungroup (*g, actions); });
    m.addItem (std::move (separate));
    m.addSeparator();
    m.addItem ("Elimina il gruppo e le sue tracce", [g]
    {
        g->edit.getUndoManager().beginNewTransaction ("Elimina " + g->getName());
        groups::deleteGroup (*g);
    });
}

} // namespace sonora::groupui
