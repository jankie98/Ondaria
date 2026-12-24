/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

#include "Widgets.h"

namespace sonora
{

/** Browser a sinistra con una sola ricerca e filtri a etichette.

    I device stanno in gruppi che si chiudono con un clic sul titolo: prima i preferiti
    (la stella a destra della riga) e gli ultimi usati, poi le categorie. Cercando, i
    gruppi spariscono e resta una lista sola.

    - Device: strumenti ed effetti integrati e tutti i plugin trovati dalla
      scansione (CLAP, VST3, LV2, ...). Doppio clic o Invio inseriscono il
      device nella traccia selezionata; trascinandolo va su una traccia o in un
      punto preciso della catena.
    - Campioni: file audio e MIDI di una cartella, da trascinare sugli slot.
*/
class PluginBrowserComponent final : public juce::Component,
                                     private juce::ListBoxModel,
                                     private juce::ChangeListener
{
public:
    explicit PluginBrowserComponent (tracktion::Engine&);
    ~PluginBrowserComponent() override;

    /** Formato usato per i device integrati di Tracktion. */
    static constexpr const char* builtInFormat = "Integrato";
    static constexpr const char* rackType = "sonoraRack";   ///< voce "Rack" tra i device integrati

    std::function<void (const juce::PluginDescription&)> onPluginChosen;

    /** Tutti i device disponibili (integrati e plugin), per la palette comandi. */
    juce::Array<juce::PluginDescription> getAllDevices() const     { return allItems; }

    void focusSearch()      { search.grabKeyboardFocus(); }
    void openPluginManager();

    void resized() override;
    void paint (juce::Graphics&) override;
    void lookAndFeelChanged() override
    {
        list.setColour (juce::ListBox::backgroundColourId, colours::sidebar);
        search.setTextToShowWhenEmpty ("Cerca nel browser", colours::textDim);
    }
    void paintOverChildren (juce::Graphics&) override;

private:
    enum class Filter { all, instruments, effects, plugins, samples };

    struct Row
    {
        juce::String name, detail;
        juce::Colour dot;
        juce::PluginDescription device;
        juce::File file;
        juce::String group;     ///< per i titoli: il gruppo che aprono e chiudono

        bool isHeader() const   { return group.isNotEmpty(); }
        bool isDevice() const   { return ! isHeader() && file == juce::File(); }
    };

    /** Preferiti, recenti e gruppi chiusi, salvati fra le impostazioni. */
    static juce::String keyOf (const juce::PluginDescription&);
    static juce::String categoryOf (const juce::PluginDescription&);
    bool passesFilter (const juce::PluginDescription&) const;
    Row rowFor (const juce::PluginDescription&) const;
    void toggleFavourite (const juce::PluginDescription&);
    void toggleGroup (const juce::String&);
    void noteUsed (const juce::PluginDescription&);
    void saveLists();
    void setHoverRow (int);

    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
    void listBoxItemClicked (int row, const juce::MouseEvent&) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void returnKeyPressed (int row) override;
    juce::String getTooltipForRow (int row) override;
    juce::var getDragSourceDescription (const juce::SparseSet<int>& rows) override;

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void rebuildDevices();
    void rebuildRows();
    void setFilter (Filter);
    void chooseSampleFolder();

    tracktion::Engine& engine;
    juce::TextEditor search;
    juce::OwnedArray<FlatButton> chips;
    FlatButton manageButton { "Gestisci plugin...", 12.0f }, folderButton { "Cartella...", 12.0f };
    juce::ListBox list;

    Filter filter = Filter::all;
    juce::File sampleFolder;
    juce::Array<juce::PluginDescription> allItems;
    std::vector<Row> rows;
    juce::StringArray favourites, recents, closedGroups;
    int hoverRow = -1;
    std::unique_ptr<juce::DialogWindow> managerWindow;
    std::unique_ptr<juce::FileChooser> chooser;
};

} // namespace sonora
