/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "DeviceChainComponent.h"
#include "Surface.h"
#include "DeviceDrag.h"
#include "DeviceVisualiser.h"
#include "FreezeUI.h"
#include "GuitarGear.h"
#include "MidiMapView.h"
#include "ParameterControl.h"
#include "PluginIsolation.h"
#include "Settings.h"
#include "Widgets.h"
#include "session/ParameterEdit.h"
#include "session/Presets.h"
#include "session/Racks.h"
#include "session/Sidechain.h"

namespace te = tracktion;

namespace sonora
{

namespace
{
    juce::Font titleFont()      { return fonts::ui (13.5f, fonts::Weight::semibold).withExtraKerningFactor (0.03f); }

    /** Titolo al centro della scheda, o al centro dello spazio che resta se e' lungo. */
    void drawTitle (juce::Graphics& g, const juce::String& text, juce::Rectangle<int> space, int cardWidth)
    {
        const int w = juce::GlyphArrangement::getStringWidthInt (titleFont(), text) + 4;
        const auto centred = juce::Rectangle<int> (cardWidth / 2 - w / 2, space.getY(), w, space.getHeight());
        g.drawText (text, space.contains (centred) ? centred : space, juce::Justification::centred, true);
    }

    constexpr int boxWidth = 244;
    constexpr int knobsPerRow = 4;
    constexpr int frozenBannerHeight = 34;
    constexpr int rackBoxWidth = 468;
    constexpr int chainListWidth = 226;
    constexpr int chainRowHeight = 24;
    constexpr int emptyChainWidth = 210;
    constexpr int gap = 12;

    /** Le schede si aggiornano dal timer del pannello. */
    struct Refreshable
    {
        virtual ~Refreshable() = default;
        virtual void refresh() = 0;
    };

    juce::String parameterLabel (te::AutomatableParameter& p)
    {
        auto plugin = p.getPlugin();
        return (plugin != nullptr ? names::of (*plugin) : p.automatableEditElement.getName()) + ": " + p.getParameterName();
    }

    juce::String percent (float v)
    {
        return juce::String (juce::roundToInt (v * 100.0f)) + "%";
    }

    /** Solo i plugin esterni hanno una finestra: i device integrati si regolano nella scheda. */
    bool hasWindow (te::Plugin& p)
    {
        return dynamic_cast<te::ExternalPlugin*> (&p) != nullptr;
    }

    void undoable (te::Edit& edit, const juce::String& name, std::function<void()> f)
    {
        edit.getUndoManager().beginNewTransaction (name);
        f();
    }
}

namespace
{
    /** Trascina la scheda di un device: si vede la sua fascia del titolo. */
    void startDeviceDrag (juce::Component& box, te::Plugin& plugin, const juce::MouseEvent& e)
    {
        auto container = juce::DragAndDropContainer::findParentDragContainerFor (&box);

        if (container == nullptr || container->isDragAndDropActive() || e.mods.isPopupMenu() || e.getDistanceFromDragStart() < 6)
            return;

        const auto title = box.getLocalBounds().removeFromTop (44);
        auto image = box.createComponentSnapshot (title);
        image.multiplyAllAlphas (0.8f);
        container->startDragging (new DeviceDrag (plugin), &box, juce::ScaledImage (image), false, nullptr, &e.source);
    }

    /** Voci per spostare un device senza trascinarlo. */
    void addMoveItems (juce::PopupMenu& m, te::Plugin& p, std::function<void (int)> shift)
    {
        const auto place = chain::placeOf (p);
        int last = -1;

        if (place.rack != nullptr)
            last = racks::getChainPlugins (*place.rack, place.chain).size() - 1;
        else if (auto t = p.getOwnerTrack())
            last = chain::getDevices (*t).size() - 1;

        m.addItem ("Sposta a sinistra", place.position > 0, false, [shift] { shift (-1); });
        m.addItem ("Sposta a destra", place.position < last, false, [shift] { shift (1); });
    }
}

//==============================================================================
class DeviceChainComponent::DeviceBox final : public juce::Component,
                                              public juce::SettableTooltipClient,
                                              public Refreshable
{
public:
    DeviceBox (te::Plugin::Ptr p, juce::Colour c, te::RackType::Ptr containingRack)
        : plugin (std::move (p)), rack (std::move (containingRack)), colour (c)
    {
        powerButton.setLed (true);
        powerButton.setActiveColour (colour);
        powerButton.setLed (true);
        midiui::mark (powerButton, midimap::targets::power (*plugin));
        powerButton.onClick = [this]
        {
            undoable (plugin->edit, "Attiva/disattiva device", [this] { plugin->setEnabled (! plugin->isEnabled()); });
            refresh();
        };

        openButton.setBaseColour (colours::panelLight);
        openButton.onClick = [this] { plugin->showWindowExplicitly(); };
        openButton.setVisible (hasWindow (*plugin));

        presetButton.setIconColour (colours::textDim);
        presetButton.setTooltip ("Preset: salva e richiama le impostazioni di questo device");
        presetButton.onClick = [this]
        {
            if (onPresets != nullptr)
                onPresets (presetButton);
        };
        presetButton.setVisible (presets::canHavePresets (*plugin));

        removeButton.setIconColour (colours::textDim);
        removeButton.onClick = [this]
        {
            juce::MessageManager::callAsync ([p = plugin, r = rack]
            {
                undoable (p->edit, "Rimuovi device", [&]
                {
                    if (r != nullptr)
                        racks::removePlugin (*r, *p);
                    else
                        p->deleteFromParent();
                });
            });
        };

        addAndMakeVisible (powerButton);
        addAndMakeVisible (removeButton);
        addChildComponent (openButton);
        addChildComponent (presetButton);

        if (auto external = dynamic_cast<te::ExternalPlugin*> (plugin.get()))
        {
            format = external->desc.pluginFormatName;

            if (isolation::isLeftOff (*plugin))
            {
                error = "Spento: non parte nel processo separato.\nTasto destro per riprovare.";
                setTooltip (external->getLoadError() + juce::String::fromUTF8 (". Il plugin doveva girare in un processo separato, quindi "
                                                                               "Ondaria non lo ha caricato al suo interno. "
                                                                               "Le sue impostazioni restano nel progetto."));
            }
            else if (external->getAudioPluginInstance() == nullptr)
                error = "Non caricato: " + external->getLoadError();
            else if (isolation::hasCrashed (*plugin))
                error = juce::String::fromUTF8 ("Si \xc3\xa8 fermato nel suo processo e ora tace. Il progetto non ne risente: "
                                                "riavvialo dal menu (tasto destro).");

            isolated = isolation::isIsolated (*plugin);

            if (isolated)
                setTooltip ("Gira in un processo separato: se va in crash, Ondaria continua a suonare");
        }

        if ((visualiser = DeviceVisualiser::create (*plugin, colour)))
            addAndMakeVisible (*visualiser);

        if (visualiser != nullptr)
        {
            visualiser->onControlsChanged = [this]
            {
                resized();

                if (onWidthChanged != nullptr)
                    onWidthChanged();
            };
            visualiser->onStatus = [this] (const juce::String& s) { if (onStatus != nullptr) onStatus (s); };
        }

        // Le prime otto manopole: per tutti i parametri di un plugin esterno c'e' la sua finestra.
        for (auto* param : plugin->getAutomatableParameters())
        {
            if (knobs.size() >= (visualiser != nullptr ? visualiser->getMaxControls() : 8))
                break;

            if (visualiser != nullptr && ! visualiser->offersControl (*param))
                continue;

            auto* k = knobs.add (new ParameterControl (param, rack));
            knobParams.push_back (param);

            if (visualiser != nullptr)
                k->setTitle (visualiser->controlName (*param));

            addAndMakeVisible (k);
        }

        for (auto& v : gear::plainValuesOf (*plugin))
        {
            addAndMakeVisible (knobs.add (new ParameterControl (v)));
            knobParams.push_back (nullptr);
        }

        // Ogni manopola il suo colore, lo stesso che ha in Guitar Studio
        const auto knobColours = gear::coloursFor (*plugin, knobParams);

        for (int i = 0; i < knobs.size(); ++i)
            knobs[i]->setColour (knobColours[(size_t) i]);

        refresh();
    }

    std::function<void (const juce::ModifierKeys&)> onClick;
    std::function<void()> onMenu;
    std::function<void (juce::Component&)> onPresets;
    std::function<void (const juce::String&)> onStatus;
    std::function<void()> onWidthChanged;       ///< le manopole mostrate sono cambiate

    void setSelected (bool s)
    {
        if (selected != s)
        {
            selected = s;
            repaint();
        }
    }

    void refresh() override
    {
        powerButton.setToggleState (plugin->isEnabled(), juce::dontSendNotification);

        for (auto* k : knobs)
        {
            k->refresh();
            k->setAlpha (plugin->isEnabled() ? 1.0f : 0.45f);
        }

        if (visualiser != nullptr)
        {
            visualiser->refresh();
            visualiser->setAlpha (plugin->isEnabled() ? 1.0f : 0.45f);
        }
    }

    /** Larghezza con cui, a quell'altezza, si vedono tutte le manopole. */
    int getPreferredWidth (int height) const
    {
        const int columns = getColumns (height);

        if (visualiser == nullptr)
            return juce::jmax (boxWidth, 24 + columns * (boxWidth - 24) / knobsPerRow);

        if (knobs.isEmpty())
            return 24 + visualiser->getWantedWidth();

        // Col disegno, la scheda e' larga quanto le manopole che mostra davvero
        return 24 + visualiser->getWantedWidth() + 10 + columns * (boxWidth - 24) / knobsPerRow;
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
        {
            if (onMenu != nullptr)
                onMenu();
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        startDeviceDrag (*this, *plugin, e);
    }

    // La selezione arriva al rilascio: durante il trascinamento la catena resta com'e'
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! e.mods.isPopupMenu() && ! e.mouseWasDraggedSinceMouseDown() && onClick != nullptr)
            onClick (e.mods);
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        surface::panel (g, r, 10.0f);

        if (selected)
        {
            g.setColour (colours::accent);
            g.drawRoundedRectangle (r.reduced (0.75f), 10.0f, 1.5f);
        }

        auto header = getLocalBounds().reduced (12, 10).removeFromTop (24);
        header.removeFromLeft (32);
        header.removeFromRight (26 + (openButton.isVisible() ? 50 + 6 : 4) + (presetButton.isVisible() ? 24 : 0));

        if (format.isNotEmpty())
        {
            const int badgeWidth = (int) juce::GlyphArrangement::getStringWidth (fonts::mono (10.5f), format) + 12;
            const auto badge = header.removeFromRight (badgeWidth).withSizeKeepingCentre (badgeWidth, 18);
            g.setColour (colours::panelLight);
            g.fillRoundedRectangle (badge.toFloat(), 4.0f);
            g.setColour (colours::textDim);
            g.setFont (fonts::mono (10.5f));
            g.drawText (format, badge, juce::Justification::centred);
        }

        // Gira in un processo suo: un punto accanto al formato (rosso se e' morto)
        if (isolated)
        {
            header.removeFromRight (4);
            auto dot = header.removeFromRight (8).withSizeKeepingCentre (6, 6).toFloat();
            g.setColour (error.isNotEmpty() ? colours::record : colours::accent);
            g.fillEllipse (dot);
        }

        g.setColour (plugin->isEnabled() ? colours::text : colours::textDim);
        g.setFont (titleFont());
        drawTitle (g, names::of (*plugin), header.withTrimmedRight (6), getWidth());

        if (error.isNotEmpty())
        {
            g.setColour (colours::record);
            g.setFont (fonts::ui (11.5f));
            g.drawFittedText (error, getLocalBounds().reduced (12).withTrimmedTop (36), juce::Justification::topLeft, 4);
        }
        else if (knobs.isEmpty() && visualiser == nullptr)
        {
            g.setColour (colours::textDim);
            g.setFont (fonts::ui (11.5f));
            g.drawFittedText (openButton.isVisible() ? "Apri il device per vederne i controlli" : "Questo device non ha controlli", getLocalBounds().reduced (12).withTrimmedTop (36),
                              juce::Justification::topLeft, 2);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12, 10);
        auto header = r.removeFromTop (24);
        powerButton.setBounds (header.removeFromLeft (24));
        removeButton.setBounds (header.removeFromRight (24));

        if (presetButton.isVisible())
            presetButton.setBounds (header.removeFromRight (24));

        header.removeFromRight (4);
        openButton.setBounds (header.removeFromRight (50).withSizeKeepingCentre (50, 22));

        r.removeFromTop (10);

        if (visualiser != nullptr)
        {
            visualiser->setBounds (r.removeFromLeft (visualiser->getWantedWidth()).withTrimmedBottom (2));
            r.removeFromLeft (10);
        }

        const int knobW = (boxWidth - 24) / knobsPerRow, columns = getColumns (getHeight());
        // Due righe devono starci anche nel pannello all'altezza normale
        const int knobH = juce::jlimit (minKnobHeight, 70, (r.getHeight() - 2) / 2);

        int shown = 0;

        for (int i = 0; i < knobs.size(); ++i)
        {
            if (! isShown (i))
            {
                knobs[i]->setVisible (false);
                continue;
            }

            const int row = shown / columns, col = shown % columns;
            ++shown;
            auto area = juce::Rectangle<int> (r.getX() + col * knobW, r.getY() + row * (knobH + 2), knobW, knobH);
            knobs[i]->setBounds (area);
            knobs[i]->setVisible (area.getBottom() <= getHeight() - 4);
        }
    }

    te::Plugin::Ptr plugin;

private:
    bool isOndariaDevice() const    { return dynamic_cast<devices::Device*> (plugin.get()) != nullptr; }

    static constexpr int minKnobHeight = 58, knobsTop = 44, knobsBottom = 4;

    /** Manopole per riga: accanto a un disegno stanno su due righe pari, nel pannello basso su una sola. */
    int getColumns (int height) const
    {
        int count = 0;

        for (int i = 0; i < knobs.size(); ++i)
            count += isShown (i) ? 1 : 0;

        if (height > 0 && height < knobsTop + 2 * minKnobHeight + 2 + knobsBottom)
            return juce::jmax (1, count);

        if (visualiser == nullptr && ! isOndariaDevice())
            return knobsPerRow;

        return juce::jmax (isOndariaDevice() ? 2 : 1, (count + 1) / 2);
    }

    bool isShown (int knob) const
    {
        return visualiser == nullptr || knobParams[(size_t) knob] == nullptr || visualiser->showsControl (*knobParams[(size_t) knob]);
    }

    te::RackType::Ptr rack;
    juce::Colour colour;
    juce::String format, error;
    bool selected = false, isolated = false;
    IconButton powerButton { "Acceso o escluso", icons::power() };
    FlatButton openButton { "Apri", 11.5f };
    IconButton presetButton { "Preset", icons::folder() };
    IconButton removeButton { "Rimuovi", icons::close() };
    juce::OwnedArray<ParameterControl> knobs;
    std::vector<te::AutomatableParameter::Ptr> knobParams;      ///< uno per manopola
    std::unique_ptr<DeviceVisualiser> visualiser;
};

//==============================================================================
/** Le mappature di una macro: per ogni parametro, il valore con la macro a 0 e a 1. */
class MappingPanel final : public juce::Component
{
public:
    MappingPanel (te::RackType::Ptr r, int m) : rack (std::move (r)), macro (m)
    {
        rebuild();
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (colours::text);
        g.setFont (fonts::ui (12.5f, fonts::Weight::medium));
        g.drawText (racks::getMacroName (*rack, macro), 12, 8, getWidth() - 24, 18, juce::Justification::centredLeft);

        if (rows.isEmpty())
        {
            g.setColour (colours::textDim);
            g.setFont (fonts::ui (11.5f));
            g.drawFittedText ("Nessun parametro. Clic destro su una manopola di un device del rack, "
                              "poi \"Assegna alla macro\".", getLocalBounds().reduced (12).withTrimmedTop (24),
                              juce::Justification::topLeft, 3);
            return;
        }

        g.setColour (colours::textDim);
        g.setFont (fonts::ui (11.0f));
        g.drawText ("Macro a 0", getWidth() - 12 - 24 - 2 * 74, 28, 70, 14, juce::Justification::centred);
        g.drawText ("Macro a 1", getWidth() - 12 - 24 - 74, 28, 70, 14, juce::Justification::centred);
    }

    void resized() override
    {
        int y = 46;

        for (auto* row : rows)
        {
            row->setBounds (12, y, getWidth() - 24, 26);
            y += 30;
        }
    }

private:
    struct Row final : public juce::Component
    {
        Row (MappingPanel& o, const racks::Mapping& mapping) : owner (o), param (mapping.parameter)
        {
            minimum.setValue (mapping.minimum * 100.0, juce::dontSendNotification);
            maximum.setValue (mapping.maximum * 100.0, juce::dontSendNotification);
            minimum.onChange = maximum.onChange = [this] (double) { apply(); };

            remove.setIconColour (colours::textDim);
            remove.onClick = [this]
            {
                auto& o2 = owner;
                auto r = o2.rack;
                auto p = param;
                undoable (r->edit, "Togli dalla macro", [&] { racks::unmap (*r, o2.macro, *p); });
                juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MappingPanel> (&o2)]
                {
                    if (safe != nullptr)
                        safe->rebuild();
                });
            };

            for (auto* c : std::initializer_list<juce::Component*> { &minimum, &maximum, &remove })
                addAndMakeVisible (c);
        }

        void apply()
        {
            undoable (owner.rack->edit, "Intervallo della macro", [this]
            {
                racks::setMappingRange (*owner.rack, owner.macro, *param,
                                        (float) minimum.getValue() / 100.0f, (float) maximum.getValue() / 100.0f);
            });
        }

        void paint (juce::Graphics& g) override
        {
            g.setColour (colours::textMid);
            g.setFont (fonts::ui (11.5f));
            g.drawText (parameterLabel (*param), getLocalBounds().withTrimmedRight (24 + 2 * 74), juce::Justification::centredLeft, true);
        }

        void resized() override
        {
            auto r = getLocalBounds();
            remove.setBounds (r.removeFromRight (24).withSizeKeepingCentre (22, 22));
            maximum.setBounds (r.removeFromRight (74).reduced (2, 1));
            minimum.setBounds (r.removeFromRight (74).reduced (2, 1));
        }

        MappingPanel& owner;
        te::AutomatableParameter::Ptr param;
        DragNumber minimum { 0.0, 100.0, 1.0, 0, "%" }, maximum { 0.0, 100.0, 1.0, 0, "%" };
        IconButton remove { "Togli dalla macro", icons::close() };
    };

    void rebuild()
    {
        rows.clear();

        for (auto& mapping : racks::getMappings (*rack, macro))
            addAndMakeVisible (rows.add (new Row (*this, mapping)));

        setSize (420, rows.isEmpty() ? 78 : 52 + rows.size() * 30);
        resized();
        repaint();
    }

    te::RackType::Ptr rack;
    int macro;
    juce::OwnedArray<Row> rows;
};

//==============================================================================
/** Scheda del rack: catene a sinistra, otto macro a destra. */
class DeviceChainComponent::RackBox final : public juce::Component,
                                            public Refreshable
{
public:
    RackBox (te::Plugin::Ptr p, juce::Colour c, bool isTarget)
        : instance (std::move (p)), rack (racks::getRackType (*instance)), colour (c), targeted (isTarget)
    {
        powerButton.setActiveColour (colour);
        powerButton.setLed (true);
        midiui::mark (powerButton, midimap::targets::power (*instance));
        powerButton.onClick = [this]
        {
            undoable (instance->edit, "Attiva/disattiva rack", [this] { instance->setEnabled (! instance->isEnabled()); });
            refresh();
        };

        removeButton.setIconColour (colours::textDim);
        removeButton.onClick = [this]
        {
            juce::MessageManager::callAsync ([p = instance]
            {
                undoable (p->edit, "Rimuovi rack", [&] { racks::deleteRack (*p); });
            });
        };

        addChainButton.setBaseColour (colours::panelLight);
        addChainButton.setTooltip ("Aggiungi una catena in parallelo");
        addChainButton.onClick = [this]
        {
            undoable (instance->edit, "Aggiungi catena", [this]
            {
                const int chain = racks::addChain (*rack);

                if (onChainClicked != nullptr)
                    onChainClicked (chain);
            });
        };

        for (auto* b : std::initializer_list<juce::Component*> { &powerButton, &removeButton, &addChainButton, &chainViewport })
            addAndMakeVisible (b);

        chainViewport.setViewedComponent (&chainList, false);
        chainViewport.setScrollBarsShown (true, false);
        chainViewport.setScrollBarThickness (6);

        for (int i = 0; i < racks::getNumChains (*rack); ++i)
            chainList.addAndMakeVisible (rows.add (new ChainRow (*this, i)));

        for (int i = 0; i < racks::numMacros; ++i)
            addAndMakeVisible (macros.add (new MacroKnob (*this, i)));

        refresh();
    }

    std::function<void (int)> onChainClicked;
    std::function<void()> onMenu;

    void refresh() override
    {
        powerButton.setToggleState (instance->isEnabled(), juce::dontSendNotification);

        for (auto* r : rows)
            r->refresh();

        for (auto* m : macros)
            m->refresh();
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() && onMenu != nullptr)
            onMenu();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.getMouseDownY() < 34)
            startDeviceDrag (*this, *instance, e);
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (e.y < 34)
            rename();
    }

    void rename()
    {
        showRenameBox (*this, getLocalBounds().reduced (38, 8).removeFromTop (26).withTrimmedRight (20), rack->rackName.get(),
                       [r = rack] (const juce::String& n)
                       {
                           undoable (r->edit, "Rinomina rack", [&] { r->rackName = n; });
                       });
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        surface::panel (g, r, 10.0f);

        auto header = getLocalBounds().reduced (12, 10).removeFromTop (24);
        header.removeFromLeft (26);
        header.removeFromRight (30);

        auto badge = header.removeFromRight (44).withSizeKeepingCentre (44, 18);
        g.setColour (colour.withAlpha (0.18f));
        g.fillRoundedRectangle (badge.toFloat(), 4.0f);
        g.setColour (colours::textMid);
        g.setFont (fonts::mono (10.5f));
        g.drawText ("RACK", badge, juce::Justification::centred);

        g.setColour (instance->isEnabled() ? colours::text : colours::textDim);
        g.setFont (titleFont());
        drawTitle (g, rack->rackName.get(), header.withTrimmedRight (6), getWidth());

        auto body = bodyArea();
        g.setColour (colours::textDim);
        g.setFont (fonts::ui (11.0f));
        g.drawText ("CATENE", body.getX(), body.getY(), 80, 14, juce::Justification::centredLeft);
        g.drawText ("MACRO", body.getX() + chainListWidth + 14, body.getY(), 80, 14, juce::Justification::centredLeft);

        g.setColour (colours::outline);
        g.drawVerticalLine (body.getX() + chainListWidth + 6, (float) body.getY(), (float) body.getBottom());
    }

    void resized() override
    {
        auto header = getLocalBounds().reduced (12, 10).removeFromTop (24);
        powerButton.setBounds (header.removeFromLeft (24));
        removeButton.setBounds (header.removeFromRight (24));

        auto body = bodyArea();
        auto chains = body.removeFromLeft (chainListWidth).withTrimmedTop (18);
        addChainButton.setBounds (chains.removeFromBottom (22).removeFromLeft (90));
        chains.removeFromBottom (4);
        chainViewport.setBounds (chains);

        chainList.setSize (chains.getWidth() - (rows.size() * chainRowHeight > chains.getHeight() ? 8 : 0),
                           rows.size() * chainRowHeight);

        for (int i = 0; i < rows.size(); ++i)
            rows[i]->setBounds (0, i * chainRowHeight, chainList.getWidth(), chainRowHeight - 2);

        auto macroArea = body.withTrimmedLeft (14).withTrimmedTop (18);
        const int w = macroArea.getWidth() / 4, h = juce::jmin (74, macroArea.getHeight() / 2);

        for (int i = 0; i < macros.size(); ++i)
            macros[i]->setBounds (macroArea.getX() + (i % 4) * w, macroArea.getY() + (i / 4) * h, w, h);
    }

private:
    juce::Rectangle<int> bodyArea() const      { return getLocalBounds().reduced (12, 10).withTrimmedTop (34); }

    //==============================================================================
    struct ChainRow final : public juce::Component
    {
        ChainRow (RackBox& o, int i) : owner (o), index (i)
        {
            mute.setActiveColour (owner.colour);
            mute.setLed (true);
            mute.setTooltip ("Accendi/spegni la catena");
            mute.onClick = [this]
            {
                undoable (owner.rack->edit, "Mute catena", [this]
                {
                    racks::setChainMuted (*owner.rack, index, ! racks::isChainMuted (*owner.rack, index));
                });
            };

            solo.setTooltip ("Solo: si sentono solo le catene in solo");
            solo.setOnColours (colours::accent, colours::ink);
            solo.onClick = [this]
            {
                undoable (owner.rack->edit, "Solo catena", [this]
                {
                    racks::setChainSoloed (*owner.rack, index, ! racks::isChainSoloed (*owner.rack, index));
                });
            };

            volume.onChange = [this] (double db)
            {
                if (auto fader = racks::getChainFader (*owner.rack, index))
                    undoable (owner.rack->edit, "Volume catena", [&] { fader->setVolumeDb ((float) db); });
            };

            for (auto* c : std::initializer_list<juce::Component*> { &mute, &solo, &volume })
                addAndMakeVisible (c);

            refresh();
        }

        void refresh()
        {
            auto& r = *owner.rack;
            mute.setToggleState (! racks::isChainMuted (r, index), juce::dontSendNotification);
            solo.setToggleState (racks::isChainSoloed (r, index), juce::dontSendNotification);

            if (auto fader = racks::getChainFader (r, index))
                volume.setValue (fader->getVolumeDb(), juce::dontSendNotification);

            const bool nowSelected = racks::getSelectedChain (r) == index;
            const bool nowAudible = racks::isChainAudible (r, index);
            auto nowName = racks::getChainName (r, index);

            if (nowSelected != selected || nowAudible != audible || nowName != name)
            {
                selected = nowSelected;
                audible = nowAudible;
                name = nowName;
                repaint();
            }
        }

        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds().toFloat();

            if (selected)
            {
                g.setColour (owner.targeted ? colours::accent.withAlpha (0.22f) : colours::hover);
                g.fillRoundedRectangle (r, 5.0f);
            }

            g.setColour (audible ? colours::text : colours::textDim);
            g.setFont (fonts::ui (12.0f, selected ? fonts::Weight::medium : fonts::Weight::regular));
            g.drawText (name, nameArea(), juce::Justification::centredLeft, true);
        }

        void resized() override
        {
            auto r = getLocalBounds();
            mute.setBounds (r.removeFromLeft (22).withSizeKeepingCentre (20, 20));
            volume.setBounds (r.removeFromRight (62).reduced (1, 1));
            r.removeFromRight (2);
            solo.setBounds (r.removeFromRight (22).withSizeKeepingCentre (20, 18));
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu())
            {
                showMenu();
                return;
            }

            if (owner.onChainClicked != nullptr)
                owner.onChainClicked (index);
        }

        void mouseDoubleClick (const juce::MouseEvent&) override    { rename(); }

        void rename()
        {
            showRenameBox (*this, nameArea(), name, [r = owner.rack, i = index] (const juce::String& n)
            {
                undoable (r->edit, "Rinomina catena", [&] { racks::setChainName (*r, i, n); });
            });
        }

        void showMenu()
        {
            juce::PopupMenu m;
            juce::Component::SafePointer<ChainRow> safe (this);
            auto r = owner.rack;
            const int i = index;

            m.addItem ("Rinomina", [safe] { if (safe != nullptr) safe->rename(); });
            m.addItem ("Duplica", [r, i] { undoable (r->edit, "Duplica catena", [&] { racks::duplicateChain (*r, i); }); });
            m.addSeparator();
            m.addItem ("Elimina", racks::getNumChains (*r) > 1, false, [r, i]
            {
                undoable (r->edit, "Elimina catena", [&] { racks::removeChain (*r, i); });
            });
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
        }

        juce::Rectangle<int> nameArea() const     { return getLocalBounds().withTrimmedLeft (26).withTrimmedRight (62 + 2 + 22 + 4); }

        RackBox& owner;
        const int index;
        IconButton mute { "Catena accesa", icons::power() };
        FlatButton solo { "S", 11.0f };
        DragNumber volume { -70.0, 6.0, 0.1, 1, "dB" };
        juce::String name;
        bool selected = false, audible = true;
    };

    //==============================================================================
    struct MacroKnob final : public juce::Component
    {
        MacroKnob (RackBox& o, int i) : owner (o), index (i)
        {
            slider.setColour (juce::Slider::rotarySliderFillColourId, owner.colour);
            slider.onDragStart = [this] { beginGesture (true); };
            slider.onDragEnd = [this] { endGesture(); };
            slider.onWheel = [this] (double v)
            {
                // Una serie di scatti ravvicinati si annulla tutta insieme
                const auto now = juce::Time::getMillisecondCounter();
                beginGesture (now - std::exchange (lastWheel, now) > 700);
                slider.setValue (v, juce::sendNotificationSync);
                endGesture();
            };
            slider.onValueChange = [this] { racks::setMacroValue (*owner.rack, index, (float) slider.getValue()); };
            slider.onPopupMenu = [this] { showMenu(); };
            addAndMakeVisible (slider);
            refresh();

            if (auto m = racks::getMacro (*owner.rack, index))
                midiui::mark (*this, midimap::targets::parameter (*m));
        }

        void refresh()
        {
            auto& r = *owner.rack;

            if (! slider.isMouseButtonDown())
                slider.setValue (racks::getMacroValue (r, index), juce::dontSendNotification);

            auto nowName = racks::getMacroName (r, index);
            auto nowValue = percent (racks::getMacroValue (r, index));
            const int nowCount = (int) racks::getMappings (r, index).size();
            const bool nowShowValue = slider.isMouseOverOrDragging();

            if (nowName != name || nowValue != valueText || nowCount != count || nowShowValue != showValue)
            {
                showValue = nowShowValue;
                name = nowName;
                valueText = nowValue;
                count = nowCount;
                slider.setTooltip (name + (count == 0 ? juce::String (": nessun parametro (clic destro per le opzioni)")
                                                      : ": muove " + juce::String (count) + (count == 1 ? " parametro" : " parametri")
                                                            + " (clic destro per gli intervalli)"));
                slider.setAlpha (count > 0 ? 1.0f : 0.55f);
                repaint();
            }
        }

        void paint (juce::Graphics& g) override
        {
            // Sotto la manopola il nome; col mouse sopra, il valore
            auto r = getLocalBounds().withTrimmedTop (38).removeFromTop (14);

            if (showValue)
            {
                g.setColour (colours::text);
                g.setFont (fonts::mono (10.5f));
                g.drawText (valueText, r, juce::Justification::centred, true);
                return;
            }

            g.setColour (count > 0 ? colours::text : colours::textDim);
            g.setFont (fonts::ui (11.0f));
            g.drawText (name, r, juce::Justification::centred, true);
        }

        void resized() override
        {
            slider.setBounds (getLocalBounds().removeFromTop (38).withSizeKeepingCentre (38, 38));
        }

        void showMenu()
        {
            juce::PopupMenu m;
            juce::Component::SafePointer<MacroKnob> safe (this);
            auto r = owner.rack;
            const int i = index;

            m.addItem ("Rinomina", [safe]
            {
                if (safe != nullptr)
                    showRenameBox (*safe, safe->getLocalBounds().withTrimmedTop (38).removeFromTop (18), safe->name,
                                   [r = safe->owner.rack, i = safe->index] (const juce::String& n)
                                   {
                                       undoable (r->edit, "Rinomina macro", [&] { racks::setMacroName (*r, i, n); });
                                   });
            });

            m.addItem ("Parametri e intervalli...", [safe, r, i]
            {
                if (safe != nullptr)
                    juce::CallOutBox::launchAsynchronously (std::make_unique<MappingPanel> (r, i),
                                                            safe->getScreenBounds(), nullptr);
            });

            m.addItem ("Togli tutti i parametri", count > 0, false, [r, i]
            {
                undoable (r->edit, "Togli dalla macro", [&]
                {
                    for (auto& mapping : racks::getMappings (*r, i))
                        racks::unmap (*r, i, *mapping.parameter);
                });
            });

            m.addSeparator();

            if (auto macro = racks::getMacro (*r, i))
                midiui::addMenuItems (m, midimap::targets::parameter (*macro));

            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
        }

        void beginGesture (bool newUndoStep)
        {
            if (newUndoStep)
                owner.rack->edit.getUndoManager().beginNewTransaction (racks::getMacroName (*owner.rack, index));

            if (auto m = racks::getMacro (*owner.rack, index))
            {
                valueBefore = m->getCurrentExplicitValue();
                m->parameterChangeGestureBegin();
            }
        }

        void endGesture()
        {
            if (auto m = racks::getMacro (*owner.rack, index))
            {
                m->parameterChangeGestureEnd();
                parameters::recordChange (*m, valueBefore);
            }
        }

        RackBox& owner;
        const int index;
        KnobSlider slider;
        float valueBefore = 0.0f;
        juce::uint32 lastWheel = 0;
        juce::String name, valueText;
        int count = -1;
        bool showValue = false;
    };

    te::Plugin::Ptr instance;
    te::RackType::Ptr rack;
    juce::Colour colour;
    const bool targeted;
    IconButton powerButton { "Rack acceso o escluso", icons::power() };
    IconButton removeButton { "Rimuovi il rack", icons::close() };
    FlatButton addChainButton { "+ Catena", 11.5f };
    juce::Viewport chainViewport;
    juce::Component chainList;
    juce::OwnedArray<ChainRow> rows;
    juce::OwnedArray<MacroKnob> macros;
};

//==============================================================================
/** Al posto dei device di una catena vuota: dice come riempirla. */
class DeviceChainComponent::EmptyChainBox final : public juce::Component
{
public:
    EmptyChainBox (juce::String chain, bool isTarget) : chainName (std::move (chain)), targeted (isTarget) {}

    std::function<void()> onClick;

    void mouseDown (const juce::MouseEvent&) override
    {
        if (onClick != nullptr)
            onClick();
    }

    void paint (juce::Graphics& g) override
    {
        surface::stripes (g, getLocalBounds().toFloat().reduced (1.0f), 8.0f, targeted);
        g.setColour (colours::textDim);
        g.setFont (fonts::ui (12.0f));
        g.drawFittedText (chainName + juce::String::fromUTF8 (" \xc3\xa8 vuota: ")
                              + (targeted ? "trascina qui un device, o fai doppio clic nel browser"
                                          : "trascina qui un device dal browser"),
                          getLocalBounds().reduced (18), juce::Justification::centred, 4);
    }

private:
    juce::String chainName;
    bool targeted;
};

//==============================================================================
/** Contenuto scorrevole: sotto i device di un rack disegna la cornice che li raccoglie. */
class DeviceChainComponent::Content final : public juce::Component
{
public:
    struct Group
    {
        juce::Rectangle<int> area;
        bool targeted = false;
    };

    std::vector<Group> groups;
    std::function<void (const juce::MouseEvent&)> onBackgroundClick;
    std::optional<int> dropX;       ///< dove finira' il device che si sta trascinando

    void setDropX (std::optional<int> x)
    {
        if (x != dropX)
        {
            dropX = x;
            repaint();
        }
    }

    void paintOverChildren (juce::Graphics& g) override
    {
        if (dropX)
        {
            g.setColour (colours::accent);
            g.fillRoundedRectangle ((float) *dropX - 1.5f, 2.0f, 3.0f, (float) getHeight() - 4.0f, 1.5f);
        }
    }

    void paint (juce::Graphics& g) override
    {
        for (auto& group : groups)
        {
            auto r = group.area.toFloat();
            g.setColour (colours::panelLight.withAlpha (0.35f));
            g.fillRoundedRectangle (r, 12.0f);
            g.setColour (group.targeted ? colours::accent.withAlpha (0.6f) : colours::outline);
            g.drawRoundedRectangle (r.reduced (0.5f), 12.0f, 1.0f);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (onBackgroundClick != nullptr)
            onBackgroundClick (e);
    }
};

//==============================================================================
DeviceChainComponent::DeviceChainComponent() : content (std::make_unique<Content>())
{
    viewport.setViewedComponent (content.get(), false);
    viewport.setScrollBarsShown (false, true);
    addAndMakeVisible (viewport);
    addChildComponent (unfreezeButton);
    addChildComponent (addButton);
    addButton.setIcon (icons::plus());
    addButton.setBaseColour (colours::accent);
    addButton.onClick = [this]
    {
        if (onAddDevice != nullptr)
            onAddDevice();
    };
    unfreezeButton.onClick = [this]
    {
        if (track != nullptr)
            if (auto audio = dynamic_cast<te::AudioTrack*> (track.get()))
                freeze::unfreeze (*audio);

        rebuild();
    };

    content->onBackgroundClick = [this] (const juce::MouseEvent& e) { mouseDown (e.getEventRelativeTo (this)); };
    startTimerHz (30);
}

DeviceChainComponent::~DeviceChainComponent()
{
    items.clear();
}

void DeviceChainComponent::setTrack (te::Track* t)
{
    if (t != track.get())
    {
        selection.clear();
        targetRack = nullptr;
    }

    track = t;
    rebuild();
}

te::Plugin::Array DeviceChainComponent::getUserPlugins() const
{
    te::Plugin::Array result;

    if (track != nullptr)
        for (auto p : track->pluginList.getPlugins())
            if (! chain::isMixerPlugin (p))
                result.add (p);

    return result;
}

juce::Rectangle<int> DeviceChainComponent::emptyArea() const
{
    return getLocalBounds().withTrimmedTop (isTrackFrozen() ? frozenBannerHeight : 0).reduced (0, 2);
}

juce::String DeviceChainComponent::signature() const
{
    juce::String s;

    for (auto p : getUserPlugins())
    {
        s << p->itemID.toString() << (p->isFrozen() ? "f" : "") << isolation::tag (*p) << ";";

        if (auto rack = racks::getRackType (*p))
        {
            const int chain = racks::getSelectedChain (*rack);
            s << "[" << racks::getNumChains (*rack) << ":" << chain << ":";

            for (auto inside : racks::getChainPlugins (*rack, chain))
                s << inside->itemID.toString() << isolation::tag (*inside) << ",";

            s << (rack == targetRack.get() ? "T" : "") << "]";
        }
    }

    s << trackColour().toString() << (isTrackFrozen() ? "F" : "");
    return s;
}

void DeviceChainComponent::timerCallback()
{
    // Il rack scelto per i nuovi device non c'e' piu' su questa traccia
    if (targetRack != nullptr && targetRackInstance() == nullptr)
        targetRack = nullptr;

    // Mentre si trascina un device le schede non si toccano; ai bordi la catena scorre
    if (auto container = juce::DragAndDropContainer::findParentDragContainerFor (this);
        container != nullptr && container->isDragAndDropActive())
    {
        if (content->dropX)
        {
            const auto p = viewport.getMouseXYRelative();
            viewport.autoScroll (p.x, viewport.getHeight() / 2, 40, 12);
        }

        return;
    }

    if (signature() != shownSignature)
    {
        rebuild();
        return;
    }

    for (auto& item : items)
        if (auto r = dynamic_cast<Refreshable*> (item.component.get()))
            r->refresh();
}

void DeviceChainComponent::rebuild()
{
    items.clear();
    content->groups.clear();
    shownSignature = signature();

    const auto colour = trackColour();
    const bool frozen = isTrackFrozen();
    unfreezeButton.setVisible (frozen);

    auto addDevice = [&] (te::Plugin* p, te::RackType* rack)
    {
        auto box = std::make_unique<DeviceBox> (p, colour, rack);
        te::Plugin::Ptr ptr (p);
        te::RackType::Ptr rackPtr (rack);

        box->onClick = [this, ptr, rackPtr] (const juce::ModifierKeys& mods)
        {
            if (rackPtr != nullptr)
                chainClicked (*rackPtr, racks::getSelectedChain (*rackPtr));
            else
                deviceClicked (*ptr, mods);
        };
        box->onMenu = [this, ptr] { showDeviceMenu (*ptr); };
        box->onPresets = [this, ptr] (juce::Component& button)
        {
            presetMenu (*ptr).showMenuAsync (juce::PopupMenu::Options().withTargetComponent (button));
        };
        box->onWidthChanged = [this] { layoutItems(); };
        box->onStatus = [this] (const juce::String& s) { status (s); };
        box->setSelected (rack == nullptr && selection.contains (p->itemID));

        // I device congelati sono fermi: si vedono ma non si toccano
        box->setEnabled (! p->isFrozen());
        box->setAlpha (p->isFrozen() ? 0.4f : 1.0f);

        const int w = box->getPreferredWidth (viewport.getHeight());
        items.push_back ({ std::move (box), w, rack });
    };

    for (auto p : getUserPlugins())
    {
        auto rack = racks::getRackType (*p);

        if (rack == nullptr)
        {
            addDevice (p, nullptr);
            continue;
        }

        const bool targeted = rack == targetRack.get();
        auto box = std::make_unique<RackBox> (p, colour, targeted);
        te::Plugin::Ptr ptr (p);
        te::RackType::Ptr rackPtr (rack);
        box->onChainClicked = [this, rackPtr] (int chain) { chainClicked (*rackPtr, chain); };
        box->onMenu = [this, ptr] { showRackMenu (*ptr); };
        box->setEnabled (! p->isFrozen());
        box->setAlpha (p->isFrozen() ? 0.4f : 1.0f);
        items.push_back ({ std::move (box), rackBoxWidth, rack });

        const int chain = racks::getSelectedChain (*rack);
        auto inside = racks::getChainPlugins (*rack, chain);

        for (auto d : inside)
            addDevice (d, rack);

        if (inside.isEmpty())
        {
            auto empty = std::make_unique<EmptyChainBox> (racks::getChainName (*rack, chain), targeted);
            empty->onClick = [this, rackPtr, chain] { chainClicked (*rackPtr, chain); };
            items.push_back ({ std::move (empty), emptyChainWidth, rack });
        }
    }

    for (auto& item : items)
        content->addAndMakeVisible (*item.component);

    resized();
    repaint();
}

void DeviceChainComponent::layoutItems()
{
    content->groups.clear();

    const int h = juce::jmax (0, viewport.getHeight() - viewport.getScrollBarThickness());
    int x = 0;
    te::RackType* currentGroup = nullptr;

    auto closeGroup = [&]
    {
        if (currentGroup != nullptr)
        {
            content->groups.back().area.setRight (x - gap + 5);
            x += 6;
        }

        currentGroup = nullptr;
    };

    for (auto& item : items)
    {
        // Un rack e i device della sua catena stanno in una cornice
        const bool startsRack = dynamic_cast<RackBox*> (item.component.get()) != nullptr;

        if (startsRack || item.rack != currentGroup)
            closeGroup();

        if (startsRack)
        {
            currentGroup = item.rack;
            content->groups.push_back ({ { x, 0, 0, h }, item.rack == targetRack.get() });
            x += 5;
        }

        const int inset = currentGroup != nullptr ? 5 : 0;

        if (auto* box = dynamic_cast<DeviceBox*> (item.component.get()))
            item.width = box->getPreferredWidth (h - 2 * inset);

        item.component->setBounds (x, inset, item.width, h - 2 * inset);
        x += item.width + gap;
    }

    closeGroup();
    content->setSize (juce::jmax (getWidth(), x), h);
}

bool DeviceChainComponent::isTrackFrozen() const
{
    return track != nullptr && freeze::isFrozen (*track);
}

juce::Colour DeviceChainComponent::trackColour() const
{
    return track != nullptr && ! track->getColour().isTransparent() ? track->getColour() : colours::accent;
}

void DeviceChainComponent::status (const juce::String& s)
{
    if (onStatus != nullptr)
        onStatus (s);
}

bool DeviceChainComponent::canEdit()
{
    if (track == nullptr)
    {
        status ("Seleziona prima una traccia");
        return false;
    }

    if (isTrackFrozen())
    {
        status (freezeui::frozenNotice (*track));
        return false;
    }

    return true;
}

//==============================================================================
std::vector<DeviceChainComponent::Gap> DeviceChainComponent::getGaps (const DeviceDrag& drag) const
{
    std::vector<Gap> gaps;
    int position = 0;               // sulla traccia
    te::RackType* rack = nullptr;   // il rack di cui si scorre la catena
    int inside = 0, right = 0;
    const bool dragsRack = drag.isRack();

    auto place = [] (te::RackType* r, int p) { return chain::Place { r, r != nullptr ? racks::getSelectedChain (*r) : 0, p }; };

    auto closeRack = [&]
    {
        if (rack != nullptr && inside > 0 && ! dragsRack)
            gaps.push_back ({ right + 2, place (rack, inside) });

        rack = nullptr;
    };

    for (auto& item : items)
    {
        const auto b = item.component->getBounds();

        if (item.rack == nullptr || dynamic_cast<RackBox*> (item.component.get()) != nullptr)
        {
            closeRack();
            gaps.push_back ({ juce::jmax (2, b.getX() - (item.rack != nullptr ? gap / 2 + 5 : gap / 2)), place (nullptr, position++) });
            rack = item.rack;
            inside = 0;
        }
        else if (! dragsRack)
        {
            // Una catena vuota si riempie rilasciando in mezzo
            const bool empty = dynamic_cast<EmptyChainBox*> (item.component.get()) != nullptr;
            gaps.push_back ({ empty ? b.getCentreX() : b.getX() - gap / 2, place (rack, empty ? 0 : inside++) });
        }

        right = b.getRight();
    }

    const bool endsInRack = rack != nullptr;
    closeRack();
    gaps.push_back ({ items.empty() ? 2 : right + (endsInRack ? gap + 5 : gap / 2), place (nullptr, position) });
    return gaps;
}

bool DeviceChainComponent::isInterestedInDragSource (const SourceDetails& d)
{
    return track != nullptr && DeviceDrag::from (d) != nullptr;
}

const DeviceChainComponent::Gap* DeviceChainComponent::gapAt (const std::vector<Gap>& gaps, juce::Point<int> p) const
{
    const int x = content->getLocalPoint (this, p).x;
    const Gap* best = nullptr;

    for (auto& g : gaps)
        if (best == nullptr || std::abs (g.x - x) < std::abs (best->x - x))
            best = &g;

    return best;
}

void DeviceChainComponent::itemDragMove (const SourceDetails& d)
{
    const auto gaps = getGaps (*DeviceDrag::from (d));

    if (auto g = gapAt (gaps, d.localPosition))
        content->setDropX (g->x);
}

void DeviceChainComponent::itemDragExit (const SourceDetails&)
{
    content->setDropX ({});
}

void DeviceChainComponent::itemDropped (const SourceDetails& d)
{
    content->setDropX ({});
    auto drag = DeviceDrag::from (d);
    const auto gaps = getGaps (*drag);

    // Le schede si ricostruiscono dal timer, a trascinamento finito
    if (auto g = gapAt (gaps, d.localPosition); g != nullptr && track != nullptr)
        status (drag->dropOn (*track, g->place));
}

void DeviceChainComponent::shift (te::Plugin& p, int by)
{
    if (track == nullptr || ! canEdit())
        return;

    auto place = chain::placeOf (p);
    place.position += by > 0 ? 2 : -1;

    if (place.position >= 0)
        undoable (p.edit, "Sposta " + names::of (p), [&] { chain::move (*track, p, place); });
}

int DeviceChainComponent::insertionIndex() const
{
    return chain::endOfDevices (*track);
}

//==============================================================================
te::Plugin* DeviceChainComponent::targetRackInstance() const
{
    return track != nullptr && targetRack != nullptr ? racks::findRackInstance (*track, *targetRack) : nullptr;
}

void DeviceChainComponent::clearTarget()
{
    targetRack = nullptr;
}

bool DeviceChainComponent::insertIntoTarget (const te::Plugin::Ptr& plugin)
{
    if (targetRackInstance() == nullptr)
        return false;

    return racks::insertPlugin (*targetRack, racks::getSelectedChain (*targetRack), plugin);
}

juce::String DeviceChainComponent::getInsertTargetName() const
{
    if (targetRackInstance() == nullptr)
        return track != nullptr ? track->getName() : juce::String();

    return targetRack->rackName.get() + juce::String::fromUTF8 (" \xe2\x80\xba ")
            + racks::getChainName (*targetRack, racks::getSelectedChain (*targetRack));
}

void DeviceChainComponent::deviceClicked (te::Plugin& p, const juce::ModifierKeys& mods)
{
    clearTarget();

    if (mods.isShiftDown() || mods.isCommandDown())
    {
        if (selection.contains (p.itemID))
            selection.removeFirstMatchingValue (p.itemID);
        else
            selection.add (p.itemID);
    }
    else
    {
        selection.clearQuick();
        selection.add (p.itemID);
    }

    for (auto& item : items)
        if (auto box = dynamic_cast<DeviceBox*> (item.component.get()); box != nullptr && item.rack == nullptr)
            box->setSelected (selection.contains (box->plugin->itemID));
}

void DeviceChainComponent::chainClicked (te::RackType& rack, int chain)
{
    racks::setSelectedChain (rack, chain);
    targetRack = &rack;
    selection.clearQuick();

    // Il rack stesso risulta selezionato, per Ctrl+Maiusc+G
    if (auto instance = targetRackInstance())
        selection.add (instance->itemID);

    status ("I device aggiunti dal browser vanno in " + getInsertTargetName());
}

void DeviceChainComponent::mouseDown (const juce::MouseEvent& e)
{
    // Clic sullo sfondo: niente selezione, i nuovi device tornano sulla traccia
    if (e.mods.isPopupMenu())
    {
        if (track == nullptr)
            return;

        juce::PopupMenu m;
        m.addItem ("Aggiungi un rack vuoto", [this] { addEmptyRack(); });
        m.addItem ("Metti tutti i device in un rack", ! getUserPlugins().isEmpty(), false, [this]
        {
            selection.clearQuick();
            groupSelection();
        });
        m.showMenuAsync (juce::PopupMenu::Options());
        return;
    }

    selection.clearQuick();
    clearTarget();

    for (auto& item : items)
        if (auto box = dynamic_cast<DeviceBox*> (item.component.get()))
            box->setSelected (false);
}

namespace
{
    /** Voci per i plugin esterni: processo separato e riavvio. */
    void addIsolationItems (juce::PopupMenu& m, te::Plugin& p)
    {
        auto external = dynamic_cast<te::ExternalPlugin*> (&p);

        const bool leftOff = isolation::isLeftOff (p);

        if (external == nullptr || (external->getAudioPluginInstance() == nullptr && ! leftOff))
            return;

        te::Plugin::Ptr ptr (&p);
        const bool isolated = leftOff || isolation::isIsolated (p);
        const bool chosenMode = sandbox::getPolicy() == sandbox::Policy::chosen;

        m.addSeparator();

        if (leftOff || isolation::hasCrashed (p))
            m.addItem (leftOff ? "Riprova a caricare il plugin" : "Riavvia il plugin", [ptr]
            {
                if (auto e = dynamic_cast<te::ExternalPlugin*> (ptr.get()))
                    isolation::reload (*e);
            });

        m.addItem (chosenMode ? juce::String ("Esegui in un processo separato")
                              : "Processo separato: " + sandbox::policyName (sandbox::getPolicy()).toLowerCase() + " (menu principale)",
                   chosenMode, isolated, [ptr, isolated]
        {
            if (auto e = dynamic_cast<te::ExternalPlugin*> (ptr.get()))
            {
                sandbox::setChosen (e->desc, ! isolated);
                saveSandboxSettings (e->edit.engine);
                isolation::reload (*e);
            }
        });
    }
}

void DeviceChainComponent::showDeviceMenu (te::Plugin& p)
{
    juce::PopupMenu m;
    te::Plugin::Ptr ptr (&p);

    if (auto rack = racks::getContainingRack (p))
    {
        te::RackType::Ptr r (rack);
        if (hasWindow (p))
            m.addItem ("Apri", [ptr] { ptr->showWindowExplicitly(); });

        addIsolationItems (m, p);

        if (presets::canHavePresets (p))
            m.addSubMenu ("Preset", presetMenu (p));

        m.addSeparator();
        addMoveItems (m, p, [this, ptr] (int by) { shift (*ptr, by); });
        m.addItem ("Rimuovi dalla catena", [ptr, r]
        {
            undoable (ptr->edit, "Rimuovi device", [&] { racks::removePlugin (*r, *ptr); });
        });
    }
    else
    {
        if (! selection.contains (p.itemID))
            deviceClicked (p, {});

        const int count = selection.size();
        if (hasWindow (p))
            m.addItem ("Apri", [ptr] { ptr->showWindowExplicitly(); });

        m.addItem (count > 1 ? "Raggruppa i " + juce::String (count) + " device in un rack" : juce::String ("Metti in un rack"),
                   [this] { groupSelection(); });
        addIsolationItems (m, p);

        if (sidechain::isSupported (p))
        {
            juce::PopupMenu sources;
            addSidechainItems (sources, p);
            m.addSubMenu ("Sidechain", sources);
        }

        if (presets::canHavePresets (p))
            m.addSubMenu ("Preset", presetMenu (p));

        m.addSeparator();
        addMoveItems (m, p, [this, ptr] (int by) { shift (*ptr, by); });
        m.addItem ("Rimuovi", [ptr] { undoable (ptr->edit, "Rimuovi device", [&] { ptr->deleteFromParent(); }); });
    }

    m.showMenuAsync (juce::PopupMenu::Options());
}

//==============================================================================
juce::PopupMenu DeviceChainComponent::presetMenu (te::Plugin& p)
{
    juce::PopupMenu m, toDelete;
    te::Plugin::Ptr ptr (&p);
    const auto list = presets::getPresets (p);

    for (auto& preset : list)
    {
        m.addItem (preset.name, [this, ptr, preset]
        {
            if (! canEdit())
                return;

            juce::Result r = juce::Result::ok();
            undoable (ptr->edit, "Carica preset", [&] { r = presets::load (*ptr, preset.file); });
            status (r.wasOk() ? "Preset caricato: " + preset.name : r.getErrorMessage());
        });

        toDelete.addItem (preset.name, [this, preset]
        {
            ask ("Eliminare il preset?", "\"" + preset.name + juce::String::fromUTF8 ("\" non sar\xc3\xa0 pi\xc3\xb9 disponibile in nessun progetto. "
                                                                             "I device che lo hanno gi\xc3\xa0 caricato non cambiano."), "Elimina", [this, preset]
            {
                const bool done = preset.file.moveToTrash() || preset.file.deleteFile();
                status (done ? "Preset eliminato: " + preset.name : "Non riesco a eliminare " + preset.file.getFullPathName());
            });
        });
    }

    if (list.empty())
        m.addItem ("Nessun preset salvato", false, false, nullptr);

    m.addSeparator();
    m.addItem ("Salva come preset...", [this, ptr] { askPresetName (ptr); });
    m.addItem ("Valori iniziali", [this, ptr]
    {
        if (canEdit())
            undoable (ptr->edit, "Valori iniziali", [&] { presets::reset (*ptr); });
    });

    if (! list.empty())
    {
        m.addSubMenu ("Elimina un preset", toDelete);
        m.addItem ("Apri la cartella dei preset", [folder = presets::getFolder (p)] { folder.revealToUser(); });
    }

    return m;
}

void DeviceChainComponent::askPresetName (te::Plugin::Ptr plugin, const juce::String& initialName)
{
    auto* window = new juce::AlertWindow ("Salva preset", "Nome del preset per " + names::of (*plugin) + ":",
                                          juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("nome", initialName);
    window->addButton ("Salva", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Annulla", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    window->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe = juce::Component::SafePointer<DeviceChainComponent> (this), window, plugin] (int result)
    {
        if (safe != nullptr && result == 1)
            safe->savePreset (plugin, window->getTextEditorContents ("nome"), false);
    }), true);

    // Si scrive subito, senza cliccare nella casella
    if (auto* editor = window->getTextEditor ("nome"))
        editor->grabKeyboardFocus();
}

void DeviceChainComponent::savePreset (te::Plugin::Ptr plugin, const juce::String& name, bool replace)
{
    if (const auto file = presets::getFileFor (*plugin, name); ! replace && file.existsAsFile())
        return ask ("Sostituire il preset?", juce::String::fromUTF8 ("Esiste gi\xc3\xa0 un preset \"") + file.getFileNameWithoutExtension() + "\".", "Sostituisci",
                    [this, plugin, name] { savePreset (plugin, name, true); });

    const auto r = presets::save (*plugin, name);
    status (r.wasOk() ? "Preset salvato: " + presets::getFileFor (*plugin, name).getFileNameWithoutExtension() : r.getErrorMessage());
}

void DeviceChainComponent::ask (const juce::String& title, const juce::String& message, const juce::String& action,
                                std::function<void()> onYes)
{
    auto* window = new juce::AlertWindow (title, message, juce::MessageBoxIconType::NoIcon, this);
    window->addButton (action, 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Annulla", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    window->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe = juce::Component::SafePointer<DeviceChainComponent> (this), onYes] (int result)
    {
        if (safe != nullptr && result == 1)
            onYes();
    }), true);
}

void DeviceChainComponent::showRackMenu (te::Plugin& p)
{
    juce::PopupMenu m;
    te::Plugin::Ptr ptr (&p);
    te::RackType::Ptr rack (racks::getRackType (p));

    if (rack == nullptr)
        return;

    m.addItem ("Rinomina", [this, ptr]
    {
        for (auto& item : items)
            if (auto box = dynamic_cast<RackBox*> (item.component.get()); box != nullptr && item.rack == racks::getRackType (*ptr))
                box->rename();
    });
    m.addItem ("Aggiungi una catena", [this, rack]
    {
        undoable (rack->edit, "Aggiungi catena", [&] { chainClicked (*rack, racks::addChain (*rack)); });
    });
    m.addItem ("Separa il rack", racks::canUngroup (p), false, [ptr]
    {
        undoable (ptr->edit, "Separa il rack", [&] { racks::ungroup (*ptr); });
    });
    m.addSeparator();
    m.addItem ("Rimuovi il rack", [ptr] { undoable (ptr->edit, "Rimuovi rack", [&] { racks::deleteRack (*ptr); }); });
    m.showMenuAsync (juce::PopupMenu::Options());
}

void DeviceChainComponent::groupSelection()
{
    if (! canEdit())
        return;

    te::Plugin::Array chosen;

    for (auto p : getUserPlugins())
        if (selection.isEmpty() || selection.contains (p->itemID))
            chosen.add (p);

    if (chosen.isEmpty())
    {
        status ("Non ci sono device da mettere in un rack");
        return;
    }

    for (auto p : chosen)
        if (racks::isRack (*p) || ! te::RackType::isPluginAllowed (p))
        {
            status ("\"" + names::of (*p) + juce::String::fromUTF8 ("\" non pu\xc3\xb2 andare dentro un rack"));
            return;
        }

    te::Plugin::Ptr instance;
    undoable (track->edit, "Raggruppa in un rack", [&] { instance = racks::group (*track, chosen); });

    if (instance == nullptr)
        return;

    selection.clearQuick();
    selection.add (instance->itemID);
    targetRack = racks::getRackType (*instance);
    status (juce::String (chosen.size()) + (chosen.size() == 1 ? " device messo" : " device messi")
             + " in un rack. Ctrl+Maiusc+G per separarlo");
}

void DeviceChainComponent::ungroupSelection()
{
    if (! canEdit())
        return;

    te::Plugin* chosen = targetRackInstance();

    for (auto p : getUserPlugins())
        if (chosen == nullptr && racks::isRack (*p) && (selection.contains (p->itemID) || selection.isEmpty()))
            chosen = p;

    if (chosen == nullptr)
    {
        status ("Seleziona un rack da separare");
        return;
    }

    if (! racks::canUngroup (*chosen))
    {
        status ("Si separa solo un rack con una catena: elimina prima le altre");
        return;
    }

    te::Plugin::Ptr keep (chosen);
    undoable (track->edit, "Separa il rack", [&] { racks::ungroup (*keep); });
    selection.clearQuick();
    clearTarget();
    status ("Rack separato: i device sono di nuovo sulla traccia");
}

void DeviceChainComponent::addEmptyRack()
{
    if (! canEdit())
        return;

    te::Plugin::Ptr instance;
    undoable (track->edit, "Aggiungi rack", [&] { instance = racks::createRack (*track, insertionIndex()); });

    if (auto rack = instance != nullptr ? racks::getRackType (*instance) : nullptr)
    {
        chainClicked (*rack, 0);
        status ("Rack aggiunto: fai doppio clic su un device nel browser per metterlo nella catena");
    }
}

//==============================================================================
juce::String DeviceChainComponent::getHintAt (juce::Point<int>)
{
    if (track == nullptr || items.empty())
        return {};

    return juce::String::fromUTF8 ("Clic sul titolo per selezionare un device (Maiusc per pi\xc3\xb9 di uno), trascinalo per spostarlo, "
                                   "Ctrl+G per metterli in un rack. Clic destro per le opzioni");
}

void DeviceChainComponent::paint (juce::Graphics& g)
{
    g.fillAll (colours::sidebar);
    const bool frozen = isTrackFrozen();

    if (frozen)
    {
        auto banner = getLocalBounds().removeFromTop (frozenBannerHeight).reduced (0, 4).toFloat();
        g.setColour (freezeui::iceColour().withAlpha (0.1f));
        g.fillRoundedRectangle (banner, 6.0f);
        freezeui::drawSnowflake (g, banner.removeFromLeft (30.0f).withSizeKeepingCentre (14.0f, 14.0f), freezeui::iceColour());
        g.setColour (colours::textMid);
        g.setFont (fonts::ui (12.0f));
        g.drawText (juce::String::fromUTF8 ("Traccia congelata: suona dal file e i device prima del fader sono fermi. "
                                            "Scongelala per modificarli."),
                    banner.withTrimmedRight (110.0f), juce::Justification::centredLeft, true);
    }

    if (track != nullptr && ! items.empty())
        return;

    surface::stripes (g, emptyArea().toFloat(), 8.0f, addButton.isOver());
    auto text = emptyArea().reduced (16, 6);
    g.setColour (colours::textMid);
    g.setFont (fonts::ui (12.5f));

    if (track == nullptr)
        g.drawText ("Seleziona una traccia", text, juce::Justification::centred, true);
    else if (const int below = text.getBottom() - addButton.getBottom(); below > 22)
        g.drawText (juce::String::fromUTF8 ("o trascina qui un device, un plugin o un preset dalla libreria"),
                    text.removeFromBottom (below).removeFromTop (28), juce::Justification::centred, true);
}

void DeviceChainComponent::resized()
{
    auto area = getLocalBounds();

    if (unfreezeButton.isVisible())
    {
        auto banner = area.removeFromTop (frozenBannerHeight).reduced (0, 4);
        unfreezeButton.setBounds (banner.removeFromRight (96).reduced (4, 3));
        area.removeFromTop (4);
    }

    viewport.setBounds (area);
    addButton.setVisible (track != nullptr && items.empty() && ! isTrackFrozen());
    addButton.setBounds (emptyArea().withSizeKeepingCentre (176, 34).translated (0, emptyArea().getHeight() > 90 ? -10 : 0));
    layoutItems();
}

} // namespace sonora
