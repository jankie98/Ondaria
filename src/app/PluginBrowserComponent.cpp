/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "PluginBrowserComponent.h"
#include "Surface.h"
#include "DeviceDrag.h"
#include "Settings.h"
#include "PluginManagerPanel.h"
#include "devices/AmpDevices.h"
#include "devices/NamDevice.h"
#include "devices/GuitarDevices.h"

namespace te = tracktion;

namespace sonora
{

namespace
{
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
    constexpr const char* sectionKey = "browserSezione";
    constexpr const char* byMakerKey = "browserPluginPerProduttore";
    constexpr int maxRecents = 5;
    constexpr int indent = 34;              // le voci stanno sotto il testo del titolo
    constexpr int previewHeight = 98;
    constexpr int starWidth = 26;

    // L'ordine dei gruppi e' quello di una catena: prima chi suona, poi come si trasforma
    struct Category { const char* name; Icon (*icon)(); juce::uint32 colour; };

    const Category categories[] { { "Strumenti", icons::keyboard, 0xff7c9cff }, { "Ampli e casse", icons::amp, 0xfff2a93b },
                                  { "Distorsione", icons::distortion, 0xfffb7a4a }, { "Dinamica", icons::dynamics, 0xfff87171 },
                                  { "Equalizzazione", icons::equaliser, 0xff22d3ee }, { "Modulazione", icons::modulation, 0xffc084fc },
                                  { "Spazio", icons::space, 0xff4ade80 }, { "Utilit\xc3\xa0", icons::knob, 0xffa8adb6 } };

    const char* const otherEffects = "Altri effetti";

    /** La categoria di Ondaria per un effetto esterno, dalle parole che dichiara: "Fx|Reverb"
        nei VST3, "Reverb Plugin" negli LV2, "audio-effect" e "reverb" nei CLAP. */
    juce::String effectCategory (const juce::String& declared)
    {
        static const std::pair<const char*, std::vector<const char*>> words[] {
            { "Ampli e casse", { "simulator", "cabinet", "guitar" } },
            { "Distorsione", { "distort", "waveshap", "saturat" } },
            { "Dinamica", { "compress", "limiter", "gate", "expander", "dynamic", "envelope", "amplifier", "transient", "de-esser", "mastering" } },
            { "Equalizzazione", { "eq", "filter", "highpass", "lowpass", "bandpass" } },
            { "Modulazione", { "chorus", "flanger", "phaser", "modul", "tremolo", "pitch", "frequency-shifter" } },
            { "Spazio", { "reverb", "delay", "echo", "spatial" } },
            { "Utilit\xc3\xa0", { "util", "analy", "tool", "meter", "mixer", "mixing", "tuner", "converter" } } };

        for (auto& token : juce::StringArray::fromTokens (declared.toLowerCase(), " |,;/", {}))
            for (auto& [name, starts] : words)
                for (auto* start : starts)
                    if (token.startsWith (start))
                        return juce::String::fromUTF8 (name);

        return otherEffects;
    }

    juce::Path starShape()
    {
        juce::Path p;
        p.addStar ({ 0.0f, 0.0f }, 5, 4.6f, 10.0f, 0.0f);
        return p;
    }

    std::unique_ptr<juce::PropertiesFile> openSettings (te::Engine& e)    { return openUiSettings (e); }

    bool isBuiltIn (const juce::PluginDescription& d)     { return d.pluginFormatName == PluginBrowserComponent::builtInFormat; }

    juce::String makerOf (const juce::PluginDescription& d)
    {
        const auto maker = d.manufacturerName.trim();
        return maker.isEmpty() ? juce::String ("Produttore sconosciuto") : maker;
    }
}

//==============================================================================
/** Una sezione del menu: icona sopra, nome sotto. */
class PluginBrowserComponent::SectionButton final : public juce::Button
{
public:
    SectionButton (const juce::String& name, Icon i) : juce::Button (name), icon (std::move (i))
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    void paintButton (juce::Graphics& g, bool highlighted, bool) override
    {
        const bool on = getToggleState();
        auto r = getLocalBounds();

        if (on)
        {
            surface::raised (g, r.toFloat());
        }
        else if (highlighted)
        {
            g.setColour (colours::hover.withAlpha (0.5f));
            g.fillRoundedRectangle (r.toFloat(), metrics::radius);
        }

        const auto colour = on ? colours::accent : highlighted ? colours::text : colours::textMid;

        // Libreria chiusa: resta l'icona
        if (r.getWidth() < 44)
            return icons::draw (g, icon, r.withSizeKeepingCentre (16, 16).toFloat(), colour);

        icons::draw (g, icon, r.removeFromTop (28).withTrimmedTop (6).withSizeKeepingCentre (16, 16).toFloat(), colour);
        g.setColour (on || highlighted ? colours::text : colours::textMid);
        g.setFont (fonts::ui (11.0f, on ? fonts::Weight::medium : fonts::Weight::regular));
        g.drawText (getButtonText(), r.withTrimmedBottom (3), juce::Justification::centred, false);
    }

private:
    Icon icon;
};

PluginBrowserComponent::PluginBrowserComponent (te::Engine& e) : engine (e)
{
    search.setFont (fonts::ui (13.0f));
    search.setIndents (30, 8);
    search.onTextChange = [this] { rebuildRows(); };
    search.onEscapeKey = [this] { search.setText ({}); };
    search.onReturnKey = [this]
    {
        // Senza una ricerca Invio non aggiunge niente per sbaglio
        if (search.getText().trim().isNotEmpty())
        {
            // Senza una scelta vale il primo risultato, sotto il suo titolo
            int row = list.getSelectedRow();

            if (row < 0)
                while (++row < (int) rows.size() && rows[(size_t) row].isHeader()) {}

            returnKeyPressed (row);
        }
    };
    addAndMakeVisible (search);

    clearButton.onClick = [this] { search.setText ({}); search.grabKeyboardFocus(); };
    addChildComponent (clearButton);

    const std::tuple<const char*, Icon, const char*> tabs[] {
        { "Preferiti", icons::star(), "I device con la stella e gli ultimi usati" },
        { "Device", icons::devices(), "Strumenti ed effetti di Ondaria" },
        { "Plugin", icons::plug(), "I plugin installati: CLAP, VST3, LV2..." },
        { "Campioni", icons::samples(), "File audio e MIDI da trascinare nel brano" } };

    for (auto& [name, icon, tip] : tabs)
    {
        auto* b = sections.add (new SectionButton (name, icon));
        b->setTooltip (tip);
        b->onClick = [this, s = (Section) (sections.size() - 1)]
        {
            setSection (s);

            if (collapsed && onOpenChanged != nullptr)
                onOpenChanged (true);
        };
        addAndMakeVisible (b);
    }

    openButton.setDrawsBackground (true);
    openButton.onClick = [this] { if (onOpenChanged) onOpenChanged (collapsed); };
    addAndMakeVisible (openButton);

    preview.getEdit = [this] { return getEdit != nullptr ? getEdit() : nullptr; };
    preview.onProblem = [this] (const juce::String& s) { if (onProblem) onProblem (s); };
    addChildComponent (preview);

    manageButton.setBaseColour (colours::panel);
    manageButton.onClick = [this] { openPluginManager(); };
    addAndMakeVisible (manageButton);

    groupingButton.setBaseColour (colours::panel);
    groupingButton.setTooltip ("Come dividere i plugin in gruppi");
    groupingButton.onClick = [this] { showPluginGrouping(); };
    addChildComponent (groupingButton);

    folderButton.setBaseColour (colours::panel);
    folderButton.onClick = [this] { chooseSampleFolder(); };
    addChildComponent (folderButton);

    list.setModel (this);
    list.setRowHeight (30);
    list.addMouseListener (this, true);
    addAndMakeVisible (list);
    lookAndFeelChanged();

    sampleFolder = juce::File (openSettings (engine)->getValue (sampleFolderKey));

    if (auto settings = openSettings (engine))
    {
        favourites = juce::StringArray::fromLines (settings->getValue (favouritesKey));
        recents = juce::StringArray::fromLines (settings->getValue (recentsKey));
        closedGroups = juce::StringArray::fromLines (settings->getValue (closedKey));

        section = (Section) juce::jlimit (0, 3, settings->getIntValue (sectionKey, (int) Section::devices));
        pluginsByMaker = settings->getBoolValue (byMakerKey);

        for (auto* a : { &favourites, &recents, &closedGroups })
            a->removeEmptyStrings();
    }

    if (! sampleFolder.isDirectory())
        sampleFolder = juce::File::getSpecialLocation (juce::File::userMusicDirectory);

    engine.getPluginManager().knownPluginList.addChangeListener (this);
    rebuildDevices();
    setSection (section);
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

    if (! collapsed)
        surface::well (g, tabArea.toFloat(), 9.0f);
}

void PluginBrowserComponent::paintOverChildren (juce::Graphics& g)
{
    if (collapsed)
        return;

    icons::draw (g, icons::search(), search.getBounds().removeFromLeft (30).withSizeKeepingCentre (13, 13).toFloat(),
                 colours::textDim);

    if (search.isEmpty() && ! search.hasKeyboardFocus (true))
    {
        g.setColour (colours::textDim);
        g.setFont (fonts::mono (10.5f));
        g.drawText ("Ctrl F", search.getBounds().withTrimmedRight (9), juce::Justification::centredRight);
    }

    if (rows.empty() && emptyText.isNotEmpty())
    {
        g.setColour (colours::textDim);
        g.setFont (fonts::ui (12.0f));
        g.drawFittedText (emptyText, list.getBounds().reduced (12, 16), juce::Justification::centredTop, 6);
    }
}

void PluginBrowserComponent::setCollapsed (bool shouldCollapse)
{
    collapsed = shouldCollapse;
    openButton.setTooltip (collapsed ? "Apri la libreria (Ctrl+B)" : "Chiudi la libreria (Ctrl+B)");

    if (collapsed)
        preview.stop();

    setSection (section);
}

void PluginBrowserComponent::resized()
{
    for (auto* c : std::initializer_list<juce::Component*> { &search, &list })
        c->setVisible (! collapsed);

    if (collapsed)
    {
        // Una striscia con le quattro sezioni: un clic riapre quella
        auto r = getLocalBounds().reduced (6, 14);
        openButton.setBounds (r.removeFromTop (32));
        r.removeFromTop (10);

        for (auto* b : sections)
        {
            b->setBounds (r.removeFromTop (34));
            r.removeFromTop (2);
        }

        return;
    }

    auto r = getLocalBounds().reduced (11, 12);
    auto top = r.removeFromTop (32);
    openButton.setBounds (top.removeFromRight (32));
    top.removeFromRight (6);
    search.setBounds (top);
    clearButton.setBounds (top.removeFromRight (30).reduced (3));
    r.removeFromTop (10);

    auto tabs = r.removeFromTop (52);
    tabArea = tabs;
    tabs.reduce (3, 3);

    for (int i = 0; i < sections.size(); ++i)
        sections[i]->setBounds (tabs.removeFromLeft (tabs.getWidth() / (sections.size() - i)));

    r.removeFromTop (10);

    // In fondo solo i comandi che servono alla sezione aperta
    if (manageButton.isVisible() || folderButton.isVisible())
    {
        auto bottom = r.removeFromBottom (30);
        folderButton.setBounds (bottom);
        groupingButton.setBounds (bottom.removeFromRight (92));
        bottom.removeFromRight (6);
        manageButton.setBounds (bottom);
        r.removeFromBottom (8);
    }

    if (preview.isVisible())
    {
        preview.setBounds (r.removeFromBottom (previewHeight));
        r.removeFromBottom (8);
    }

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

void PluginBrowserComponent::setSection (Section next)
{
    if (next != section)
    {
        section = next;

        if (auto settings = openSettings (engine))
        {
            settings->setValue (sectionKey, (int) section);
            settings->saveIfNeeded();
        }

        // La ricerca guarda dappertutto: scegliere una sezione la chiude
        search.setText ({}, false);
        list.getViewport()->setViewPosition (0, 0);
    }
    else if (search.getText().isNotEmpty())
    {
        search.setText ({}, false);
    }

    manageButton.setVisible (! collapsed && section == Section::plugins);
    groupingButton.setVisible (! collapsed && section == Section::plugins);
    groupingButton.setButtonText (pluginsByMaker ? "Per marca" : "Per tipo");
    folderButton.setVisible (! collapsed && section == Section::samples);
    folderButton.setTooltip (sampleFolder.getFullPathName());
    resized();
    rebuildRows();
}

void PluginBrowserComponent::showPluginGrouping()
{
    juce::PopupMenu m;
    juce::Component::SafePointer<PluginBrowserComponent> safe (this);

    for (const bool byMaker : { false, true })
        m.addItem (byMaker ? "Per marca" : "Per tipo", true, pluginsByMaker == byMaker, [safe, byMaker]
        {
            if (safe == nullptr)
                return;

            safe->pluginsByMaker = byMaker;

            if (auto settings = openSettings (safe->engine))
            {
                settings->setValue (byMakerKey, byMaker);
                settings->saveIfNeeded();
            }

            safe->setSection (Section::plugins);
        });

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&groupingButton));
}

juce::String PluginBrowserComponent::keyOf (const juce::PluginDescription& d)
{
    return isBuiltIn (d) ? "Integrato:" + d.fileOrIdentifier : d.createIdentifierString();
}

juce::String PluginBrowserComponent::categoryOf (const juce::PluginDescription& d)
{
    if (isBuiltIn (d))
        return d.category;

    return d.isInstrument ? juce::String ("Strumenti") : effectCategory (d.category);
}

PluginBrowserComponent::Row PluginBrowserComponent::rowFor (const juce::PluginDescription& d) const
{
    return { d.name, isBuiltIn (d) ? juce::String() : d.pluginFormatName, d, {}, false, {}, {}, {} };
}

//==============================================================================
void PluginBrowserComponent::addHeader (const juce::String& name, const juce::String& group, Icon icon, int count)
{
    auto colour = juce::Colour (0xff9db4ff);

    for (auto& c : categories)
        if (name == juce::String::fromUTF8 (c.name))
            colour = juce::Colour (c.colour);

    rows.push_back ({ name, juce::String (count), {}, {}, true, group, std::move (icon), colour });
}

void PluginBrowserComponent::addGroup (const juce::String& name, Icon icon, const juce::Array<juce::PluginDescription>& items)
{
    if (items.isEmpty())
        return;

    // Lo stesso nome in due sezioni sono due gruppi
    const auto group = (section == Section::plugins ? "Plugin: " : "") + name;
    addHeader (name, group, std::move (icon), items.size());

    if (! closedGroups.contains (group))
        for (auto& d : items)
            rows.push_back (rowFor (d));
}

void PluginBrowserComponent::addFavouriteRows()
{
    // I salvati restano nell'ordine della loro lista; quelli che non ci sono piu' si saltano
    auto fromKeys = [this] (const juce::StringArray& keys)
    {
        juce::Array<juce::PluginDescription> items;

        for (auto& key : keys)
            for (auto& d : allItems)
                if (keyOf (d) == key)
                {
                    items.add (d);
                    break;
                }

        return items;
    };

    addGroup ("Preferiti", icons::star(), fromKeys (favourites));
    addGroup ("Usati di recente", icons::clock(), fromKeys (recents));
}

void PluginBrowserComponent::addDeviceRows()
{
    for (auto& category : categories)
    {
        const auto name = juce::String::fromUTF8 (category.name);
        juce::Array<juce::PluginDescription> items;

        for (auto& d : allItems)
            if (isBuiltIn (d) && categoryOf (d) == name)
                items.add (d);

        addGroup (name, category.icon(), items);
    }
}

void PluginBrowserComponent::addPluginRows()
{
    std::map<juce::String, juce::Array<juce::PluginDescription>> byName;

    for (auto& d : allItems)
        if (! isBuiltIn (d))
            byName[pluginsByMaker ? makerOf (d) : categoryOf (d)].add (d);

    if (pluginsByMaker)
    {
        juce::StringArray names;

        for (auto& entry : byName)
            names.add (entry.first);

        names.sortNatural();

        for (auto& name : names)
            addGroup (name, icons::plug(), byName[name]);

        return;
    }

    // Le stesse categorie dei device, e in fondo gli effetti che non dicono cosa fanno
    for (auto& category : categories)
        addGroup (juce::String::fromUTF8 (category.name), category.icon(), byName[juce::String::fromUTF8 (category.name)]);

    addGroup (otherEffects, icons::plug(), byName[otherEffects]);
}

juce::Array<juce::File> PluginBrowserComponent::findSamples (const juce::String& query) const
{
    // Le estensioni del motore sono "wav;aiff;...": per la ricerca servono "*.wav;*.aiff;..."
    juce::StringArray patterns;
    patterns.addTokens (juce::String (te::soundFileExtensions) + ";" + te::midiFileExtensions, ";", {});

    for (auto& p : patterns)
        p = "*." + p;

    juce::Array<juce::File> found;

    for (auto& f : sampleFolder.findChildFiles (juce::File::findFiles, true, patterns.joinIntoString (";")))
        if (query.isEmpty() || f.getFileName().containsIgnoreCase (query))
            found.add (f);

    found.sort();
    found.removeRange (2000, found.size());
    return found;
}

void PluginBrowserComponent::addSampleRows()
{
    // Un gruppo per sottocartella; quelli sciolti stanno in cima, col nome della cartella scelta
    std::map<juce::String, juce::Array<juce::File>> folders;

    for (auto& f : findSamples ({}))
    {
        const auto parent = f.getParentDirectory();
        folders[parent == sampleFolder ? juce::String() : parent.getRelativePathFrom (sampleFolder)].add (f);
    }

    for (auto& [path, files] : folders)
    {
        const auto group = "Campioni: " + path;
        addHeader (path.isEmpty() ? sampleFolder.getFileName() : path, group, icons::folder(), files.size());

        if (! closedGroups.contains (group))
            for (auto& f : files)
                rows.push_back ({ f.getFileNameWithoutExtension(), f.getFileExtension().substring (1).toUpperCase(), {}, f, false, {}, {}, {} });
    }
}

void PluginBrowserComponent::addSearchRows (const juce::String& query)
{
    for (const bool builtIn : { true, false })
    {
        juce::Array<juce::PluginDescription> items;

        // Prima i nomi che cominciano cosi', poi gli altri
        for (const bool atStart : { true, false })
            for (auto& d : allItems)
                if (isBuiltIn (d) == builtIn && d.name.startsWithIgnoreCase (query) == atStart
                     && (d.name + " " + d.manufacturerName + " " + d.pluginFormatName + " " + categoryOf (d)).containsIgnoreCase (query))
                    items.add (d);

        if (items.isEmpty())
            continue;

        addHeader (builtIn ? "Device" : "Plugin", {}, builtIn ? icons::devices() : icons::plug(), items.size());

        for (auto& d : items)
            rows.push_back (rowFor (d));
    }

    if (const auto files = findSamples (query); ! files.isEmpty())
    {
        addHeader ("Campioni", {}, icons::samples(), files.size());

        for (auto& f : files)
            rows.push_back ({ f.getFileNameWithoutExtension(), f.getFileExtension().substring (1).toUpperCase(), {}, f, false, {}, {}, {} });
    }
}

void PluginBrowserComponent::updateEmptyText()
{
    if (search.getText().trim().isNotEmpty())
        emptyText = "Nessun risultato in device, plugin e campioni";
    else if (section == Section::favourites)
        emptyText = "Premi la stella accanto a un device o a un plugin per ritrovarlo qui";
    else if (section == Section::plugins)
        emptyText = "Nessun plugin trovato. Premi \"Gestisci plugin\" per cercarli nel computer";
    else if (section == Section::samples)
        emptyText = "Nessun file audio o MIDI in \"" + sampleFolder.getFileName() + "\". Scegli un'altra cartella qui sotto";
    else
        emptyText = {};
}

void PluginBrowserComponent::rebuildRows()
{
    rows.clear();
    hoverRow = -1;
    const auto query = search.getText().trim();
    clearButton.setVisible (query.isNotEmpty());

    // Durante la ricerca nessuna sezione e' scelta: i risultati vengono da tutte
    for (int i = 0; i < sections.size(); ++i)
        sections[i]->setToggleState (query.isEmpty() && i == (int) section, juce::dontSendNotification);

    if (query.isNotEmpty())                         addSearchRows (query);
    else if (section == Section::favourites)        addFavouriteRows();
    else if (section == Section::devices)           addDeviceRows();
    else if (section == Section::plugins)           addPluginRows();
    else                                            addSampleRows();

    // L'ascolto serve dove ci sono campioni
    const bool hasSamples = ! collapsed && std::any_of (rows.begin(), rows.end(), [] (auto& row) { return row.file != juce::File(); });

    if (hasSamples != preview.isVisible())
    {
        preview.setVisible (hasSamples);

        if (! hasSamples)
            preview.stop();

        resized();
    }

    updateEmptyText();
    list.deselectAllRows();
    list.updateContent();
    list.repaint();
    repaint();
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
            setSection (Section::samples);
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
    if (name.isEmpty())
        return;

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
        const bool canClose = item.group.isNotEmpty();
        const bool hot = canClose && row == hoverRow;

        // L'icona sta su un tassello del colore della categoria, come le tracce e gli effetti
        const auto tile = juce::Rectangle<float> (24.0f, 24.0f).withCentre ({ 14.0f, (float) height * 0.5f });
        g.setColour (theme::fill (item.colour));
        g.fillRoundedRectangle (tile, 7.0f);
        icons::draw (g, item.icon, tile.withSizeKeepingCentre (14.0f, 14.0f), theme::textOn (item.colour));
        g.setColour (colours::text);
        g.setFont (fonts::ui (12.5f, fonts::Weight::semibold));
        auto right = r.removeFromRight (canClose ? 48 : starWidth);
        g.drawText (item.name, r.withTrimmedLeft (indent), juce::Justification::centredLeft, true);

        if (canClose)
            icons::draw (g, icons::chevron (closedGroups.contains (item.group) ? 1 : 0),
                         right.removeFromRight (22).withSizeKeepingCentre (10, 10).toFloat(), hot ? colours::text : colours::textDim);

        g.setColour (colours::textDim);
        g.setFont (fonts::mono (10.5f));
        g.drawText (item.detail, right, juce::Justification::centred);
        return;
    }

    if (selected || row == hoverRow)
    {
        g.setColour (selected ? colours::hover : colours::panelLight);
        g.fillRoundedRectangle (r.toFloat().reduced (0.0f, 1.0f), metrics::radius);
    }

    r = r.withTrimmedLeft (indent).withTrimmedRight (8);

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

    if (item.detail.isNotEmpty())
    {
        g.setColour (colours::textDim);
        g.setFont (fonts::mono (10.5f));
        g.drawText (item.detail, r.removeFromRight (48), juce::Justification::centredRight, true);
    }

    g.setColour (selected || row == hoverRow ? colours::text : colours::textMid);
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
        return item.file.getFullPathName() + "\nTrascinalo su uno slot o nell'arrangement. Doppio clic per ascoltarlo";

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

void PluginBrowserComponent::selectedRowsChanged (int row)
{
    if (juce::isPositiveAndBelow (row, (int) rows.size()) && rows[(size_t) row].file != juce::File())
        preview.setFile (rows[(size_t) row].file);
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
    else if (item.file != juce::File())
    {
        preview.toggle();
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

    auto content = std::make_unique<PluginManagerPanel> (pm.pluginFormatManager, pm.knownPluginList, deadMansPedal);
    content->setSize (760, 520);

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (content.release());
    options.dialogTitle = "Gestisci plugin";
    options.dialogBackgroundColour = colours::background;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = true;

    managerWindow.reset (options.create());
    managerWindow->setVisible (true);
}

} // namespace sonora
