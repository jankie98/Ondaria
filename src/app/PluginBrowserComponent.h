/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

#include "SamplePreview.h"
#include "SidePeek.h"
#include "Widgets.h"

namespace sonora
{

/** Menu a sinistra: una ricerca e quattro sezioni, ognuna con i suoi gruppi.

    - Preferiti: quelli con la stella, e gli ultimi usati.
    - Device: strumenti ed effetti di Ondaria, per categoria.
    - Plugin: quelli trovati dalla scansione (CLAP, VST3, LV2, ...), per tipo o per produttore.
    - Campioni: file audio e MIDI di una cartella, divisi per sottocartella.

    I gruppi si chiudono con un clic sul titolo. La ricerca guarda in tutte le sezioni e
    divide i risultati per provenienza. Doppio clic o Invio inseriscono il device nella
    traccia selezionata; trascinandolo va su una traccia o in un punto della catena.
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

    void focusSearch()      { search.grabKeyboardFocus(); search.selectAll(); }

    /** Apre la sezione dei device: ci si arriva dalla catena vuota. */
    void showDevices()      { search.clear(); setSection (Section::devices); }

    /** Chiusa resta una striscia con le quattro sezioni, che si apre al passaggio del mouse. */
    void setState (SidePanel);
    std::function<void (bool shouldBeOpen)> onOpenChanged;
    std::function<void()> onPeek;               ///< clic su una sezione della striscia

    /** Il brano aperto: l'ascolto dei campioni ne segue il tempo. */
    std::function<tracktion::Edit*()> getEdit;
    std::function<void (const juce::String&)> onProblem;
    std::function<void()> onManagePlugins;

    void resized() override;
    void paint (juce::Graphics&) override;
    void lookAndFeelChanged() override
    {
        list.setColour (juce::ListBox::backgroundColourId, colours::sidebar);
        search.setTextToShowWhenEmpty (searchHint, colours::textDim);
    }
    void paintOverChildren (juce::Graphics&) override;

private:
    enum class Section { favourites, devices, plugins, samples };
    class SectionButton;
    static constexpr const char* searchHint = "Cerca";

    struct Row
    {
        juce::String name, detail;
        juce::PluginDescription device;
        juce::File file;
        bool header = false;
        juce::String group;     ///< per i titoli: il gruppo che aprono e chiudono (vuoto: sempre aperto)
        Icon icon;              ///< per i titoli
        juce::Colour colour;    ///< dell'icona

        bool isHeader() const   { return header; }
        bool isDevice() const   { return ! isHeader() && file == juce::File(); }
    };

    /** Preferiti, recenti e gruppi chiusi, salvati fra le impostazioni. */
    static juce::String keyOf (const juce::PluginDescription&);
    static juce::String categoryOf (const juce::PluginDescription&);
    Row rowFor (const juce::PluginDescription&) const;
    void toggleFavourite (const juce::PluginDescription&);
    void toggleGroup (const juce::String&);
    void noteUsed (const juce::PluginDescription&);
    void saveLists();
    void setHoverRow (int);

    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
    void selectedRowsChanged (int lastRow) override;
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
    void addHeader (const juce::String& name, const juce::String& group, Icon, int count);
    void addGroup (const juce::String& name, Icon, const juce::Array<juce::PluginDescription>&);
    void addFavouriteRows();
    void addDeviceRows();
    void addPluginRows();
    void addSampleRows();
    void addSearchRows (const juce::String& query);
    juce::Array<juce::File> findSamples (const juce::String& query) const;
    void updateEmptyText();
    void setSection (Section);
    void updateSection();
    void showPluginGrouping();
    void chooseSampleFolder();

    tracktion::Engine& engine;
    juce::TextEditor search;
    IconButton clearButton { "Cancella la ricerca", icons::close() };
    juce::OwnedArray<SectionButton> sections;
    FlatButton manageButton { "Gestisci plugin...", 12.0f }, groupingButton { "Per tipo", 12.0f }, folderButton { "Cambia cartella...", 12.0f };
    juce::ListBox list;
    IconButton openButton { "Chiudi la libreria", icons::sidePanel() };
    SamplePreview preview { engine };
    juce::Rectangle<int> tabArea;
    SidePanel state = SidePanel::open;
    bool isStrip() const    { return state == SidePanel::strip; }

    Section section = Section::devices;
    bool pluginsByMaker = false;
    juce::String emptyText;     ///< cosa fare quando la lista e' vuota
    juce::File sampleFolder;
    juce::Array<juce::PluginDescription> allItems;
    std::vector<Row> rows;
    juce::StringArray favourites, recents, closedGroups;
    int hoverRow = -1;
    std::unique_ptr<juce::FileChooser> chooser;
};

} // namespace sonora
