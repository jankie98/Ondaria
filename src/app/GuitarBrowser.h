/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "SidePeek.h"
#include "Tone3000View.h"
#include "Widgets.h"
#include "session/GuitarRig.h"
#include "session/NamLibrary.h"

namespace sonora
{

/** Colonna di sinistra di Guitar Studio: i suoni completi, e le voci pronte di ampli,
    cabinet e pedali. Un clic applica. */
class GuitarBrowser final : public juce::Component,
                            private juce::ListBoxModel
{
public:
    explicit GuitarBrowser (tracktion::Engine&);
    ~GuitarBrowser() override;

    /** La traccia della chitarra (nullptr se non c'e'). */
    void setTrack (tracktion::AudioTrack*);

    /** Rilegge suoni e preset dal disco e dalla catena. */
    void rebuild();

    void focusSearch()          { search.grabKeyboardFocus(); }
    void showPedals()           { setPage (Page::pedals); }

    /** Come la libreria delle altre viste: chiusa resta una striscia con le quattro pagine. */
    void setState (SidePanel);
    std::function<void (bool shouldBeOpen)> onOpenChanged;
    std::function<void()> onPeek;

    /** I moduli che si possono aggiungere alla catena. */
    struct PedalType { const char *name, *type, *kind; };
    static const std::vector<PedalType>& getPedalTypes();

    /** Dal timer della vista: segna il suono e i modelli in uso. */
    void refresh();

    std::function<void (const guitar::Sound&)> onSoundChosen;
    std::function<void (const guitar::Sound&, juce::Point<int> screenPosition)> onSoundMenu;
    std::function<void (const juce::String& type)> onAddModule;
    std::function<void()> onImportCabinet, onImportModels, onSetup;
    std::function<void (const juce::File&)> onModelChosen;
    std::function<void (const juce::File&, juce::Point<int> screenPosition)> onModelMenu;
    std::function<void (const juce::File&)> onCabinetChosen;
    std::function<void (int voice)> onVoiceChosen;

    /** "Sfoglia TONE3000", con il formato e i tipi che servono alla pagina aperta. Il pulsante
        c'e' solo se questa copia di Ondaria si puo' collegare. */
    std::function<void (const juce::String& format, const juce::String& gears)> onBrowseTones;
    void setTonesAvailable (bool);

    /** Mostra che si sta scegliendo nel browser. */
    void setWaiting (bool);
    ToneWaiting waiting;
    std::function<void (const juce::String&)> onStatus;

    /** Tutti i suoni nell'ordine della lista, senza il filtro della ricerca. */
    const std::vector<guitar::Sound>& getSounds() const     { return sounds; }

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void lookAndFeelChanged() override;

private:
    enum class Page { sounds, amps, cabinets, pedals };

    struct Row
    {
        juce::String name, detail;
        bool isHeader = false;
        int sound = -1;                         ///< indice in sounds
        std::function<void()> action {};
        std::function<bool()> isCurrent {};
        juce::File model {};
        bool fromTone3000 = false;
        juce::String module {};                 ///< che modulo aggiunge
    };

    int getNumRows() override                   { return (int) rows.size(); }
    void paintListBoxItem (int, juce::Graphics&, int width, int height, bool selected) override;
    void listBoxItemClicked (int, const juce::MouseEvent&) override;
    void returnKeyPressed (int) override;
    juce::String getTooltipForRow (int) override;
    void setPage (Page);
    void rebuildRows();
    void activate (int row);
    template <typename DeviceType> DeviceType* find() const;
    void addPresetRows (tracktion::Plugin*);
    void addModelRows (bool pedals);
    void changeParameter (tracktion::AutomatableParameter&, float value, const juce::String& what);

    tracktion::Engine& engine;
    tracktion::Track::Ptr track;
    Page page = Page::sounds;
    std::vector<guitar::Sound> sounds;
    std::vector<Row> rows;
    juce::TextEditor search;
    class Tab;
    juce::OwnedArray<Tab> chips;
    juce::Rectangle<int> tabsArea;
    juce::ListBox list;
    FlatButton importButton { {}, 12.0f }, tonesButton { "Sfoglia TONE3000", 13.0f };
    IconButton openButton { "Chiudi l'elenco", icons::sidePanel() };
    SidePanel state = SidePanel::open;
    bool tonesAvailable = false, isWaiting = false;
    juce::String lastState;
};

} // namespace sonora
