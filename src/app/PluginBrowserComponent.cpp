/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "PluginBrowserComponent.h"
#include "DeviceDrag.h"
#include "Settings.h"
#include "devices/AmpDevices.h"
#include "devices/NamDevice.h"
#include "devices/GuitarDevices.h"

namespace te = tracktion;

namespace sonora
{

namespace
{
    const juce::Colour instrumentColour { 0xfff2a93b }, effectColour { 0xff4ade80 },
                       pluginColour { 0xff7c9cff }, sampleColour { 0xffc084fc };

    juce::PluginDescription makeBuiltIn (const juce::String& xmlType, const juce::String& name,
                                         const juce::String& category, bool isInstrument)
    {
        juce::PluginDescription d;
        d.name = name;
        d.pluginFormatName = PluginBrowserComponent::builtInFormat;
        d.fileOrIdentifier = xmlType;
        d.category = category;
        d.isInstrument = isInstrument;
        d.manufacturerName = "Ondaria";
        return d;
    }

    constexpr const char* sampleFolderKey = "cartellaCampioni";
    constexpr const char* favouritesKey = "browserPreferiti";
    constexpr const char* recentsKey = "browserRecenti";
    constexpr const char* closedKey = "browserGruppiChiusi";
    constexpr int maxRecents = 5;
    constexpr int starWidth = 26;

    // L'ordine dei gruppi e' quello di una catena: prima chi suona, poi come si trasforma
    const char* const favouritesGroup = "Preferiti";
    const char* const recentsGroup = "Usati di recente";
    const char* const groups[] { "Strumenti", "Ampli e casse", "Distorsione", "Dinamica", "Equalizzazione",
                                 "Modulazione", "Spazio", "Utilit\xc3\xa0", "Plugin: strumenti", "Plugin: effetti" };

    juce::Path starShape()
    {
        juce::Path p;
        p.addStar ({ 0.0f, 0.0f }, 5, 4.6f, 10.0f, 0.0f);
        return p;
    }

    std::unique_ptr<juce::PropertiesFile> openSettings (te::Engine& e)    { return openUiSettings (e); }
}

PluginBrowserComponent::PluginBrowserComponent (te::Engine& e) : engine (e)
{
    search.setTextToShowWhenEmpty ("Cerca nel browser", colours::textDim);
    search.setFont (fonts::ui (13.0f));
    search.setIndents (30, 8);
    search.onTextChange = [this] { rebuildRows(); };
    search.onReturnKey = [this]
    {
        // Senza una ricerca Invio non aggiunge niente per sbaglio
        if (search.getText().trim().isNotEmpty())
            returnKeyPressed (juce::jmax (0, list.getSelectedRow()));
    };
    addAndMakeVisible (search);

    const std::pair<const char*, Filter> filters[] = { { "Tutto", Filter::all }, { "Strumenti", Filter::instruments },
                                                       { "Effetti", Filter::effects }, { "Plugin", Filter::plugins },
                                                       { "Campioni", Filter::samples } };

    for (auto [label, f] : filters)
    {
        auto* chip = chips.add (new FlatButton (label, 11.5f));
        chip->setBaseColour (colours::panelLight);
        chip->setOnColours (colours::accent, colours::ink);
        chip->onClick = [this, f = f] { setFilter (f); };
        addAndMakeVisible (chip);
    }

    manageButton.setBaseColour (colours::panel);
    manageButton.onClick = [this] { openPluginManager(); };
    addAndMakeVisible (manageButton);

    folderButton.setBaseColour (colours::panel);
    folderButton.onClick = [this] { chooseSampleFolder(); };
    addChildComponent (folderButton);

    list.setModel (this);
    list.setRowHeight (28);
    list.addMouseListener (this, true);
    addAndMakeVisible (list);
    lookAndFeelChanged();

    sampleFolder = juce::File (openSettings (engine)->getValue (sampleFolderKey));

    if (auto settings = openSettings (engine))
    {
        favourites = juce::StringArray::fromLines (settings->getValue (favouritesKey));
        recents = juce::StringArray::fromLines (settings->getValue (recentsKey));
        closedGroups = juce::StringArray::fromLines (settings->getValue (closedKey));

        for (auto* a : { &favourites, &recents, &closedGroups })
            a->removeEmptyStrings();
    }

    if (! sampleFolder.isDirectory())
        sampleFolder = juce::File::getSpecialLocation (juce::File::userMusicDirectory);

    engine.getPluginManager().knownPluginList.addChangeListener (this);
    rebuildDevices();
    setFilter (Filter::all);
}

PluginBrowserComponent::~PluginBrowserComponent()
{
    engine.getPluginManager().knownPluginList.removeChangeListener (this);
}

void PluginBrowserComponent::paint (juce::Graphics& g)
{
    g.fillAll (colours::sidebar);
    g.setColour (colours::divider);
    g.fillRect (getLocalBounds().removeFromRight (1));
}

void PluginBrowserComponent::paintOverChildren (juce::Graphics& g)
{
    icons::draw (g, icons::search(), search.getBounds().removeFromLeft (30).withSizeKeepingCentre (13, 13).toFloat(),
                 colours::textDim);
}

void PluginBrowserComponent::resized()
{
    auto r = getLocalBounds().reduced (12, 14);
    search.setBounds (r.removeFromTop (32));
    r.removeFromTop (10);

    // Etichette su piu' righe se non ci stanno.
    int x = r.getX(), y = r.getY();

    for (auto* chip : chips)
    {
        const int w = (int) juce::GlyphArrangement::getStringWidth (fonts::ui (11.5f), chip->getButtonText()) + 22;

        if (x + w > r.getRight())
        {
            x = r.getX();
            y += 28;
        }

        chip->setBounds (x, y, w, 24);
        x += w + 6;
    }

    r.setTop (y + 24 + 10);
    auto bottom = r.removeFromBottom (30);
    manageButton.setBounds (bottom);
    folderButton.setBounds (bottom);
    r.removeFromBottom (8);
    list.setBounds (r);
}

void PluginBrowserComponent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    rebuildDevices();
    rebuildRows();
}

void PluginBrowserComponent::rebuildDevices()
{
    allItems.clearQuick();

    // La categoria e' anche il gruppo in cui compaiono
    auto add = [this] (const char* type, const char* name, const char* category, bool instrument = false)
    {
        allItems.add (makeBuiltIn (type, juce::String::fromUTF8 (name), juce::String::fromUTF8 (category), instrument));
    };

    add (te::FourOscPlugin::xmlTypeName, "Sintetizzatore 4OSC", "Strumenti", true);
    add (te::SamplerPlugin::xmlTypeName, "Campionatore", "Strumenti", true);
    add (devices::AmpDevice::xmlTypeName, "Ampli", "Ampli e casse");
    add (devices::NamDevice::xmlTypeName, "Ampli NAM", "Ampli e casse");
    add (devices::CabinetDevice::xmlTypeName, "Cabinet", "Ampli e casse");
    add (devices::OverdriveDevice::xmlTypeName, "Overdrive", "Distorsione");
    add (te::CompressorPlugin::xmlTypeName, "Compressore", "Dinamica");
    add (devices::NoiseGateDevice::xmlTypeName, "Noise Gate", "Dinamica");
    add (te::EqualiserPlugin::xmlTypeName, "EQ", "Equalizzazione");
    add (te::LowPassPlugin::xmlTypeName, "Filtro", "Equalizzazione");

    // Il chorus e il delay del motore non compaiono: fanno meno dei nostri. Nei progetti
    // che li usano gia' continuano a suonare ("Chorus semplice", "Delay semplice")
    add (devices::ChorusDevice::xmlTypeName, "Chorus stereo", "Modulazione");
    add (te::PhaserPlugin::xmlTypeName, "Phaser", "Modulazione");
    add (devices::EchoDevice::xmlTypeName, "Delay stereo", "Spazio");
    add (te::ReverbPlugin::xmlTypeName, "Riverbero", "Spazio");
    add (devices::TunerDevice::xmlTypeName, "Accordatore", "Utilit\xc3\xa0");
    add (devices::GainDevice::xmlTypeName, "Gain", "Utilit\xc3\xa0");
    add (rackType, "Rack", "Utilit\xc3\xa0");

    auto types = engine.getPluginManager().knownPluginList.getTypes();
    std::sort (types.begin(), types.end(), [] (const auto& a, const auto& b)
    {
        return a.name.compareIgnoreCase (b.name) < 0;
    });

    allItems.addArray (types);
}

void PluginBrowserComponent::setFilter (Filter f)
{
    filter = f;

    for (int i = 0; i < chips.size(); ++i)
        chips[i]->setToggleState (i == (int) f, juce::dontSendNotification);

    manageButton.setVisible (f != Filter::samples);
    folderButton.setVisible (f == Filter::samples);
    rebuildRows();
}

juce::String PluginBrowserComponent::keyOf (const juce::PluginDescription& d)
{
    return d.pluginFormatName == builtInFormat ? "Integrato:" + d.fileOrIdentifier : d.createIdentifierString();
}

juce::String PluginBrowserComponent::categoryOf (const juce::PluginDescription& d)
{
    if (d.pluginFormatName == builtInFormat)
        return d.category;

    return d.isInstrument ? "Plugin: strumenti" : "Plugin: effetti";
}

bool PluginBrowserComponent::passesFilter (const juce::PluginDescription& d) const
{
    switch (filter)
    {
        case Filter::instruments:   return d.isInstrument;
        case Filter::effects:       return ! d.isInstrument;
        case Filter::plugins:       return d.pluginFormatName != builtInFormat;
        case Filter::all:           return true;
        case Filter::samples:       break;
    }

    return false;
}

PluginBrowserComponent::Row PluginBrowserComponent::rowFor (const juce::PluginDescription& d) const
{
    const bool builtIn = d.pluginFormatName == builtInFormat;
    return { d.name, builtIn ? juce::String() : d.pluginFormatName,
             builtIn ? (d.isInstrument ? instrumentColour : effectColour) : pluginColour, d, {}, {} };
}

void PluginBrowserComponent::rebuildRows()
{
    rows.clear();
    hoverRow = -1;
    const auto query = search.getText().trim();

    auto matches = [&query] (const juce::String& a, const juce::String& b)
    {
        return query.isEmpty() || a.containsIgnoreCase (query) || b.containsIgnoreCase (query);
    };

    if (filter != Filter::samples && query.isNotEmpty())
    {
        // Una lista sola: prima i nomi che cominciano cosi', poi gli altri
        for (const bool atStart : { true, false })
            for (auto& d : allItems)
                if (passesFilter (d) && d.name.startsWithIgnoreCase (query) == atStart
                     && matches (d.name, d.manufacturerName + " " + d.pluginFormatName + " " + categoryOf (d)))
                    rows.push_back (rowFor (d));
    }
    else if (filter != Filter::samples)
    {
        auto addGroup = [this] (const juce::String& name, const juce::Array<juce::PluginDescription>& items)
        {
            if (items.isEmpty())
                return;

            rows.push_back ({ name, juce::String (items.size()), {}, {}, {}, name });

            if (! closedGroups.contains (name))
                for (auto& d : items)
                    rows.push_back (rowFor (d));
        };

        // I salvati restano nell'ordine della loro lista; quelli che non ci sono piu' si saltano
        auto fromKeys = [this] (const juce::StringArray& keys)
        {
            juce::Array<juce::PluginDescription> items;

            for (auto& key : keys)
                for (auto& d : allItems)
                    if (keyOf (d) == key && passesFilter (d))
                    {
                        items.add (d);
                        break;
                    }

            return items;
        };

        addGroup (favouritesGroup, fromKeys (favourites));
        addGroup (recentsGroup, fromKeys (recents));

        for (auto* group : groups)
        {
            const auto name = juce::String::fromUTF8 (group);
            juce::Array<juce::PluginDescription> items;

            for (auto& d : allItems)
                if (passesFilter (d) && categoryOf (d) == name)
                    items.add (d);

            addGroup (name, items);
        }
    }

    if (filter == Filter::samples || (filter == Filter::all && query.isNotEmpty()))
    {
        // In "Tutto" i campioni compaiono solo cercando, per non affollare la lista.
        // Le estensioni del motore sono "wav;aiff;...": per la ricerca servono "*.wav;*.aiff;..."
        juce::StringArray patterns;
        patterns.addTokens (juce::String (te::soundFileExtensions) + ";" + te::midiFileExtensions, ";", {});

        for (auto& p : patterns)
            p = "*." + p;

        auto files = sampleFolder.findChildFiles (juce::File::findFiles, true, patterns.joinIntoString (";"));
        files.sort();

        for (auto& f : files)
        {
            if (rows.size() > 2000)
                break;

            if (matches (f.getFileName(), {}))
                rows.push_back ({ f.getFileName(), f.getFileExtension().substring (1).toUpperCase(), sampleColour, {}, f, {} });
        }
    }

    list.deselectAllRows();
    list.updateContent();
    list.repaint();
}

void PluginBrowserComponent::chooseSampleFolder()
{
    chooser = std::make_unique<juce::FileChooser> ("Cartella dei campioni", sampleFolder);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this] (const juce::FileChooser& fc)
    {
        if (fc.getResult().isDirectory())
        {
            sampleFolder = fc.getResult();
            auto settings = openSettings (engine);
            settings->setValue (sampleFolderKey, sampleFolder.getFullPathName());
            settings->saveIfNeeded();
            rebuildRows();
        }
    });
}

void PluginBrowserComponent::toggleFavourite (const juce::PluginDescription& d)
{
    const auto key = keyOf (d);

    if (favourites.contains (key))
        favourites.removeString (key);
    else
        favourites.add (key);

    saveLists();
    rebuildRows();
}

void PluginBrowserComponent::toggleGroup (const juce::String& name)
{
    if (closedGroups.contains (name))
        closedGroups.removeString (name);
    else
        closedGroups.add (name);

    saveLists();
    rebuildRows();
}

void PluginBrowserComponent::noteUsed (const juce::PluginDescription& d)
{
    const auto key = keyOf (d);
    recents.removeString (key);
    recents.insert (0, key);
    recents.removeRange (maxRecents, recents.size());
    saveLists();
    rebuildRows();
}

void PluginBrowserComponent::saveLists()
{
    if (auto settings = openSettings (engine))
    {
        settings->setValue (favouritesKey, favourites.joinIntoString ("\n"));
        settings->setValue (recentsKey, recents.joinIntoString ("\n"));
        settings->setValue (closedKey, closedGroups.joinIntoString ("\n"));
        settings->saveIfNeeded();
    }
}

void PluginBrowserComponent::setHoverRow (int row)
{
    if (row != hoverRow)
    {
        const int old = std::exchange (hoverRow, row);
        list.repaintRow (old);
        list.repaintRow (row);
    }
}

void PluginBrowserComponent::mouseMove (const juce::MouseEvent& e)
{
    const auto p = e.getEventRelativeTo (&list).getPosition();
    setHoverRow (list.getRowContainingPosition (p.x, p.y));
}

void PluginBrowserComponent::mouseExit (const juce::MouseEvent&)
{
    setHoverRow (-1);
}

int PluginBrowserComponent::getNumRows()
{
    return (int) rows.size();
}

void PluginBrowserComponent::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (! juce::isPositiveAndBelow (row, (int) rows.size()))
        return;

    const auto& item = rows[(size_t) row];
    auto r = juce::Rectangle<int> (0, 0, width, height);

    if (item.isHeader())
    {
        icons::draw (g, icons::chevron (closedGroups.contains (item.group) ? 1 : 0),
                     juce::Rectangle<float> (10.0f, 10.0f).withCentre ({ 12.0f, (float) height * 0.5f + 1.0f }),
                     row == hoverRow ? colours::text : colours::textDim);
        g.setColour (row == hoverRow ? colours::text : colours::textMid);
        g.setFont (fonts::ui (11.5f, fonts::Weight::medium));
        g.drawText (item.name, r.withTrimmedLeft (24).withTrimmedRight (starWidth + 8).translated (0, 1), juce::Justification::centredLeft, true);
        g.setColour (colours::textDim);
        g.setFont (fonts::mono (10.5f));
        g.drawText (item.detail, r.removeFromRight (starWidth), juce::Justification::centred);
        return;
    }

    if (selected || row == hoverRow)
    {
        g.setColour (selected ? colours::hover : colours::panelLight);
        g.fillRoundedRectangle (r.toFloat().reduced (0.0f, 1.0f), metrics::radius);
    }

    r.reduce (8, 0);

    if (item.isDevice())
    {
        const auto star = r.withTrimmedLeft (r.getWidth() - starWidth + 8);
        r.removeFromRight (starWidth - 4);
        const bool favourite = favourites.contains (keyOf (item.device));

        if (favourite || selected || row == hoverRow)
        {
            auto shape = starShape();
            shape.applyTransform (juce::AffineTransform::scale (0.62f).translated (star.toFloat().getCentre()));
            g.setColour (favourite ? colours::warning : colours::textDim);

            if (favourite)
                g.fillPath (shape);
            else
                g.strokePath (shape, juce::PathStrokeType (1.1f));
        }
    }

    g.setColour (item.dot);
    g.fillEllipse (r.removeFromLeft (6).withSizeKeepingCentre (6, 6).toFloat());
    r.removeFromLeft (10);

    if (item.detail.isNotEmpty())
    {
        g.setColour (colours::textDim);
        g.setFont (fonts::mono (10.5f));
        g.drawText (item.detail, r.removeFromRight (48), juce::Justification::centredRight, true);
    }

    g.setColour (colours::text);
    g.setFont (fonts::ui (12.5f));
    g.drawText (item.name, r, juce::Justification::centredLeft, true);
}

juce::String PluginBrowserComponent::getTooltipForRow (int row)
{
    if (! juce::isPositiveAndBelow (row, (int) rows.size()))
        return {};

    const auto& item = rows[(size_t) row];

    if (item.isHeader())
        return {};

    if (item.file != juce::File())
        return item.file.getFullPathName() + "\nTrascinalo su uno slot per creare una clip";

    const auto& d = item.device;
    return d.name + " - " + d.manufacturerName + " (" + d.pluginFormatName + ")\nDoppio clic per aggiungerlo alla traccia, o trascinalo dove vuoi";
}

juce::var PluginBrowserComponent::getDragSourceDescription (const juce::SparseSet<int>& selected)
{
    if (selected.isEmpty())
        return {};

    const int row = selected[0];

    if (! juce::isPositiveAndBelow (row, (int) rows.size()))
        return {};

    const auto& item = rows[(size_t) row];

    if (item.file != juce::File())
        return "file:" + item.file.getFullPathName();

    if (item.isHeader())
        return {};

    auto drag = new DeviceDrag (item.device);
    drag->onAdded = [safe = juce::Component::SafePointer<PluginBrowserComponent> (this), d = item.device]
    {
        // A trascinamento finito: qui la lista e' ancora in uso
        juce::MessageManager::callAsync ([safe, d] { if (safe != nullptr) safe->noteUsed (d); });
    };
    return drag;
}

void PluginBrowserComponent::listBoxItemClicked (int row, const juce::MouseEvent& e)
{
    if (! juce::isPositiveAndBelow (row, (int) rows.size()))
        return;

    const auto item = rows[(size_t) row];

    if (item.isHeader())
    {
        toggleGroup (item.group);
    }
    else if (item.isDevice() && e.mods.isPopupMenu())
    {
        juce::PopupMenu m;
        juce::Component::SafePointer<PluginBrowserComponent> safe (this);
        const bool favourite = favourites.contains (keyOf (item.device));

        m.addItem ("Aggiungi alla traccia", [safe, row] { if (safe != nullptr) safe->returnKeyPressed (row); });
        m.addItem (favourite ? "Togli dai preferiti" : "Aggiungi ai preferiti",
                   [safe, d = item.device] { if (safe != nullptr) safe->toggleFavourite (d); });
        m.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
    }
    else if (item.isDevice() && e.getEventRelativeTo (&list).x >= list.getVisibleRowWidth() - starWidth - 4)
    {
        toggleFavourite (item.device);
    }
}

void PluginBrowserComponent::listBoxItemDoubleClicked (int row, const juce::MouseEvent& e)
{
    // Due clic sulla stella non aggiungono il device
    if (e.getEventRelativeTo (&list).x < list.getVisibleRowWidth() - starWidth - 4)
        returnKeyPressed (row);
}

void PluginBrowserComponent::returnKeyPressed (int row)
{
    if (! juce::isPositiveAndBelow (row, (int) rows.size()))
        return;

    const auto item = rows[(size_t) row];

    if (item.isHeader())
    {
        toggleGroup (item.group);
    }
    else if (item.isDevice() && onPluginChosen)
    {
        onPluginChosen (item.device);
        noteUsed (item.device);
    }
}

void PluginBrowserComponent::openPluginManager()
{
    auto& pm = engine.getPluginManager();
    auto deadMansPedal = engine.getPropertyStorage().getAppPrefsFolder().getChildFile ("plugin-scan-in-corso.txt");

    auto content = std::make_unique<juce::PluginListComponent> (pm.pluginFormatManager, pm.knownPluginList,
                                                                deadMansPedal, nullptr, true);
    content->setSize (760, 520);

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (content.release());
    options.dialogTitle = "Plugin: scansione e lista di esclusione";
    options.dialogBackgroundColour = colours::background;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = true;

    managerWindow.reset (options.create());
    managerWindow->setVisible (true);
}

} // namespace sonora
