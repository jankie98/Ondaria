/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "Widgets.h"
#include "session/MidiMap.h"

namespace sonora
{

/** Quello che le viste devono dire perche' i loro comandi si possano associare a un controller. */
namespace midiui
{
    /** Questo componente muove il bersaglio dato (vedi midimap::targets). */
    void mark (juce::Component&, const juce::String& target);

    struct Zone
    {
        juce::Rectangle<int> area;
        juce::String target;

        bool operator== (const Zone& o) const       { return area == o.area && target == o.target; }
    };

    /** Per le viste che disegnano da sole i loro comandi: le zone, in coordinate del componente. */
    struct ZoneProvider
    {
        virtual ~ZoneProvider() = default;
        virtual std::vector<Zone> getMidiZones() = 0;
    };

    /** Le voci "Associa MIDI..." e "Togli CC 21" per il menu di un comando. */
    void addMenuItems (juce::PopupMenu&, const juce::String& target);
}

/** Il velo di "Associa MIDI": colora i comandi che si possono associare e scrive su ognuno che cosa
    lo muove. Un clic ne sceglie uno, il prossimo movimento del controller lo associa. Fuori dai
    comandi il mouse passa: si puo' scorrere, cambiare vista e scegliere tracce. */
class MidiMapOverlay final : public juce::Component,
                             public HintProvider,
                             private juce::Timer
{
public:
    /** root contiene le viste da colorare, e questo velo. */
    MidiMapOverlay (juce::Component& root, midimap::Router&);

    void setActive (bool);

    void paint (juce::Graphics&) override;
    bool hitTest (int x, int y) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    juce::String getHintAt (juce::Point<int>) override;

private:
    struct Place
    {
        midiui::Zone zone;
        juce::Component* owner = nullptr;       ///< valido fino al prossimo giro: si confronta solo
        juce::String label, shortLabel;

        bool operator== (const Place& o) const  { return zone == o.zone && owner == o.owner && label == o.label; }
    };

    void timerCallback() override;
    void collect (juce::Component&, juce::Rectangle<int> visible, std::vector<Place>&) const;
    int placeAt (juce::Point<int>) const;

    juce::Component& root;
    midimap::Router& router;
    std::vector<Place> places;
    juce::String learning;
    int hovered = -1;
};

/** La colonna a destra: che cosa fare adesso, l'ultimo comando arrivato e l'elenco delle associazioni,
    ognuna con il suo modo, intervallo e curva. */
class MidiMapPanel final : public juce::Component,
                           private juce::Timer
{
public:
    static constexpr int columnWidth = 340;

    explicit MidiMapPanel (midimap::Router&);
    ~MidiMapPanel() override;

    /** Chiama onClosed: chi lo mostra spegne tutta la modalita'. */
    std::function<void()> onClose, onShowMidiSettings;

    /** I controller collegati e accesi. */
    std::function<juce::StringArray()> getControllers;

    /** Rilegge le associazioni; se se ne da' una, la apre e la porta in vista. */
    void refresh (int reveal = 0);

    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;

private:
    class Row;
    struct List;

    void timerCallback() override;
    void layOutRows();
    void showCommands();

    midimap::Router& router;
    juce::Viewport viewport;
    std::unique_ptr<List> list;
    int openRow = 0;                            ///< l'associazione aperta, 0 se nessuna

    juce::String instruction, detail, activity;
    bool learning = false, connected = true;
    juce::uint32 activityCount = 0, activityTime = 0;
    juce::Rectangle<int> card, activityArea;

    IconButton closeButton { "Chiudi (Esc)", icons::close() };
    FlatButton cancelButton { "Lascia stare", 12.0f }, settingsButton { "Impostazioni MIDI", 12.0f }, commandsButton { "Altri comandi...", 12.5f };
};

} // namespace sonora
