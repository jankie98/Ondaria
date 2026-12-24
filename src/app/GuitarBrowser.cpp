/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "GuitarBrowser.h"
#include "devices/AmpDevices.h"
#include "session/ParameterEdit.h"
#include "session/Presets.h"

namespace te = tracktion;

namespace sonora
{

GuitarBrowser::GuitarBrowser (te::Engine& e) : engine (e)
{
    search.setFont (fonts::ui (13.0f));
    search.setIndents (30, 8);
    search.onTextChange = [this] { rebuildRows(); };
    search.onReturnKey = [this]
    {
        for (int i = 0; i < (int) rows.size(); ++i)
            if (! rows[(size_t) i].isHeader)
                return activate (i);
    };
    search.onEscapeKey = [this] { search.clear(); rebuildRows(); };
    addAndMakeVisible (search);

    const std::pair<const char*, Page> pages[] = { { "Suoni", Page::sounds }, { "Ampli", Page::amps },
                                                   { "Cabinet", Page::cabinets }, { "Pedali", Page::pedals } };

    for (auto [label, p] : pages)
    {
        auto* chip = chips.add (new FlatButton (label, 11.5f));
        chip->setBaseColour (colours::panelLight);
        chip->setOnColours (colours::accent, colours::ink);
        chip->onClick = [this, p = p] { setPage (p); };
        addAndMakeVisible (chip);
    }

    importButton.setBaseColour (colours::panel);
    importButton.onClick = [this]
    {
        if (auto& f = page == Page::amps || page == Page::pedals ? onImportModels : onImportCabinet)
            f();
    };
    addAndMakeVisible (importButton);

    tonesButton.setBaseColour (colours::panelLight);
    tonesButton.setTooltip (juce::String::fromUTF8 ("Ampli, pedali e casse catturati dalla comunit\xc3\xa0 di TONE3000"));
    tonesButton.onClick = [this]
    {
        if (onBrowseTones)
            onBrowseTones (page == Page::cabinets ? "ir" : "nam", page == Page::amps ? "amp_amp-cab" : page == Page::pedals ? "pedal" : "");
    };
    addChildComponent (tonesButton);
    addChildComponent (waiting);

    list.setModel (this);
    list.setRowHeight (32);
    addAndMakeVisible (list);
    lookAndFeelChanged();
    setPage (Page::sounds);
}

void GuitarBrowser::lookAndFeelChanged()
{
    list.setColour (juce::ListBox::backgroundColourId, colours::sidebar);
    search.setTextToShowWhenEmpty ("Cerca un suono", colours::textDim);
}

void GuitarBrowser::setTrack (te::AudioTrack* t)
{
    if (track == t)
        return;

    track = t;
    lastState.clear();

    // Le righe parlano della traccia: quando sparisce spariscono anche loro
    if (track != nullptr)
        rebuild();
    else
        rebuildRows();
}

void GuitarBrowser::setPage (Page p)
{
    page = p;

    for (int i = 0; i < chips.size(); ++i)
        chips[i]->setToggleState (i == (int) p, juce::dontSendNotification);

    const bool models = page == Page::amps || page == Page::pedals;
    importButton.setButtonText (models ? "Importa modelli NAM" : "Importa un cabinet (IR)");
    tonesButton.setVisible (tonesAvailable && page != Page::sounds);
    importButton.setTooltip (models ? "Aggiunge alla libreria ampli e pedali veri catturati con Neural Amp Modeler (file .nam o .zip)"
                                    : "Mette nel cabinet la risposta di una cassa vera (WAV, AIFF o FLAC)");

    resized();
    rebuild();
}

void GuitarBrowser::setTonesAvailable (bool b)
{
    tonesAvailable = b;
    setPage (page);
}

void GuitarBrowser::setWaiting (bool b)
{
    waiting.setVisible (b);
    resized();
}

void GuitarBrowser::rebuild()
{
    sounds = guitar::getUserSounds (engine);
    sounds.insert (sounds.end(), guitar::getFactorySounds().begin(), guitar::getFactorySounds().end());
    rebuildRows();
}

template <typename DeviceType>
DeviceType* GuitarBrowser::find() const
{
    if (auto t = dynamic_cast<te::AudioTrack*> (track.get()))
        for (auto p : guitar::getModules (*t))
            if (auto d = dynamic_cast<DeviceType*> (p))
                return d;

    return nullptr;
}

void GuitarBrowser::changeParameter (te::AutomatableParameter& p, float value, const juce::String& what)
{
    p.getEdit().getUndoManager().beginNewTransaction (what);
    const float before = p.getCurrentExplicitValue();
    p.setParameter (value, juce::sendNotification);
    parameters::recordChange (p, before);
}

void GuitarBrowser::addPresetRows (te::Plugin* plugin)
{
    if (plugin == nullptr)
        return;

    const auto saved = presets::getPresets (*plugin);

    if (! saved.empty())
        rows.push_back ({ "I miei preset", {}, true });

    for (auto& preset : saved)
        rows.push_back ({ preset.name, "Preset", false, -1, [this, ptr = te::Plugin::Ptr (plugin), preset]
        {
            ptr->edit.getUndoManager().beginNewTransaction ("Carica preset");
            const auto r = presets::load (*ptr, preset.file);

            if (onStatus)
                onStatus (r.wasOk() ? "Preset caricato: " + preset.name : r.getErrorMessage());
        } });
}

void GuitarBrowser::addModelRows (bool pedals)
{
    const auto models = namlibrary::getModels (engine);
    const bool any = std::any_of (models.begin(), models.end(), [pedals] (auto& m) { return m.isPedal == pedals; });

    if (any || ! pedals)
        rows.push_back ({ pedals ? "Pedali NAM" : "Ampli NAM", {}, true });

    for (auto& m : models)
        if (m.isPedal == pedals)
        {
            rows.push_back ({ m.name, m.detail, false, -1, [this, file = m.file] { if (onModelChosen) onModelChosen (file); }, [this, pedals, name = m.name]
            {
                if (auto t = dynamic_cast<te::AudioTrack*> (track.get()))
                    for (auto p : guitar::getModules (*t))
                        if (auto nam = dynamic_cast<devices::NamDevice*> (p))
                            if (nam->isPedal() == pedals && nam->isEnabled() && nam->getModelName() == name)
                                return true;

                return false;
            } });
            rows.back().model = m.file;
            rows.back().fromTone3000 = m.fromTone3000;
        }

    if (! any && ! pedals && ! tonesAvailable)
        rows.push_back ({ "Trovane su tone3000.com", "Web", false, -1, [] { juce::URL ("https://www.tone3000.com").launchInDefaultBrowser(); } });
}

void GuitarBrowser::rebuildRows()
{
    rows.clear();
    const auto query = search.getText().trim();

    if (page == Page::sounds)
    {
        for (bool factory : { false, true })
        {
            if (std::none_of (sounds.begin(), sounds.end(), [factory] (const guitar::Sound& s) { return s.isFactory() == factory; }))
                continue;

            rows.push_back ({ factory ? "Di partenza" : "I miei suoni", {}, true });

            for (int i = 0; i < (int) sounds.size(); ++i)
                if (auto& s = sounds[(size_t) i]; s.isFactory() == factory)
                    rows.push_back ({ s.name, s.character, false, i, [this, s] { if (onSoundChosen) onSoundChosen (s); }, [this, name = s.name]
                    {
                        auto t = dynamic_cast<te::AudioTrack*> (track.get());
                        return t != nullptr && guitar::getSoundName (*t) == name;
                    } });
        }
    }
    else if (page == Page::amps)
    {
        // Le voci ci sono anche se l'ampli di Ondaria e' stato tolto: sceglierne una lo rimette
        rows.push_back ({ "Ampli di Ondaria", {}, true });
        const std::pair<const char*, const char*> voices[] = { { "Pulito", "Trasparente" }, { "Crunch", "Al limite" }, { "Alto gain", "Saturo" } };

        for (int i = 0; i < (int) std::size (voices); ++i)
            rows.push_back ({ voices[i].first, voices[i].second, false, -1,
                              [this, i] { if (onVoiceChosen) onVoiceChosen (i); },
                              [this, i]
                              {
                                  auto t = dynamic_cast<te::AudioTrack*> (track.get());
                                  auto amp = t != nullptr ? dynamic_cast<devices::AmpDevice*> (guitar::getAmp (*t)) : nullptr;
                                  return amp != nullptr && amp->isEnabled() && amp->voice.getChoice() == i;
                              } });

        addModelRows (false);

        if (auto t = dynamic_cast<te::AudioTrack*> (track.get()))
            addPresetRows (guitar::getAmp (*t));
    }
    else if (page == Page::cabinets)
    {
        const auto downloaded = namlibrary::getCabinets (engine);

        if (auto cab = find<devices::CabinetDevice>())
        {
            rows.push_back ({ "Casse di Ondaria", {}, true });
            const int imported = cab->model.spec.choices.size() - 1;

            for (int i = 0; i <= imported; ++i)
            {
                if (i == imported)
                {
                    // Una scaricata e' gia' nell'elenco qui sotto
                    if (cab->getImportedName().isEmpty()
                         || std::any_of (downloaded.begin(), downloaded.end(), [cab] (auto& m) { return m.name == cab->getImportedName(); }))
                        break;

                    rows.push_back ({ "Importata", {}, true });
                }

                rows.push_back ({ i == imported ? cab->getImportedName() : cab->model.spec.choices[i], i == imported ? "IR" : "", false, -1,
                                  [this, cab = te::Plugin::Ptr (cab), i] { changeParameter (static_cast<devices::CabinetDevice&> (*cab).model, (float) i, "Cassa"); },
                                  [cab = te::Plugin::Ptr (cab), i] { return static_cast<devices::CabinetDevice&> (*cab).model.getChoice() == i; } });
            }

            addPresetRows (cab);
        }

        if (! downloaded.empty())
            rows.push_back ({ "Scaricate", {}, true });

        for (auto& m : downloaded)
        {
            rows.push_back ({ m.name, m.detail, false, -1, [this, file = m.file] { if (onCabinetChosen) onCabinetChosen (file); }, [this, name = m.name]
            {
                auto cab = find<devices::CabinetDevice>();
                return cab != nullptr && cab->usesImported() && cab->getImportedName() == name;
            } });
            rows.back().model = m.file;
            rows.back().fromTone3000 = m.fromTone3000;
        }
    }
    else
    {
        rows.push_back ({ "Aggiungi alla catena", {}, true });

        const std::tuple<const char*, const char*, const char*> pedals[] =
        {
            { "Noise Gate", devices::NoiseGateDevice::xmlTypeName, "Dinamica" },  { "Compressore", te::CompressorPlugin::xmlTypeName, "Dinamica" },
            { "Gain", devices::GainDevice::xmlTypeName, "Livello" },              { "Overdrive", devices::OverdriveDevice::xmlTypeName, "Distorsione" },
            { "EQ", te::EqualiserPlugin::xmlTypeName, "Tono" },                   { "Phaser", te::PhaserPlugin::xmlTypeName, "Modulazione" },
            { "Chorus", devices::ChorusDevice::xmlTypeName, "Modulazione" },      { "Delay", devices::EchoDevice::xmlTypeName, "Ambiente" },
            { "Riverbero", te::ReverbPlugin::xmlTypeName, "Ambiente" },           { "Ampli", devices::AmpDevice::xmlTypeName, "Ampli" },
            { "Cabinet", devices::CabinetDevice::xmlTypeName, "Ampli" }
        };

        for (auto& [name, type, kind] : pedals)
            rows.push_back ({ name, kind, false, -1, [this, type = juce::String (type)] { if (onAddModule) onAddModule (type); } });

        addModelRows (true);
    }

    if (query.isNotEmpty())
        std::erase_if (rows, [&query] (const Row& r)
        {
            return r.isHeader || ! (r.name.containsIgnoreCase (query) || r.detail.containsIgnoreCase (query));
        });

    list.updateContent();
    list.repaint();
}

void GuitarBrowser::refresh()
{
    // Cosa e' in uso, in una riga: se cambia si ridisegna (o si rifanno le righe)
    auto t = dynamic_cast<te::AudioTrack*> (track.get());

    if (t == nullptr)
        return;

    auto cab = find<devices::CabinetDevice>();
    auto amp = guitar::getAmp (*t);
    const auto items = juce::String::toHexString ((juce::pointer_sized_int) amp) + juce::String::toHexString ((juce::pointer_sized_int) cab)
                        + (cab != nullptr ? cab->getImportedName() : juce::String());
    const auto state = items + "|" + guitar::getSoundName (*t) + (amp != nullptr ? guitar::getModuleSummary (*amp) + (amp->isEnabled() ? "+" : "-") : juce::String())
                        + (cab != nullptr ? juce::String (cab->model.getChoice()) : juce::String());

    if (state == lastState)
        return;

    if (lastState.upToFirstOccurrenceOf ("|", false, false) != items)
        rebuildRows();

    lastState = state;
    list.repaint();
}

void GuitarBrowser::activate (int row)
{
    if (juce::isPositiveAndBelow (row, (int) rows.size()) && rows[(size_t) row].action != nullptr && track != nullptr)
    {
        // L'azione puo' rifare le righe: se ne tiene una copia
        const auto action = rows[(size_t) row].action;
        action();
    }
}

void GuitarBrowser::listBoxItemClicked (int row, const juce::MouseEvent& e)
{
    if (! juce::isPositiveAndBelow (row, (int) rows.size()))
        return;

    if (e.mods.isPopupMenu())
    {
        if (const int s = rows[(size_t) row].sound; s >= 0 && onSoundMenu)
            onSoundMenu (guitar::Sound (sounds[(size_t) s]), e.getScreenPosition());
        else if (const auto model = rows[(size_t) row].model; model != juce::File() && onModelMenu)
            onModelMenu (model, e.getScreenPosition());
    }
    else
    {
        activate (row);
    }
}

void GuitarBrowser::returnKeyPressed (int row)      { activate (row); }

juce::String GuitarBrowser::getTooltipForRow (int row)
{
    if (! juce::isPositiveAndBelow (row, (int) rows.size()) || rows[(size_t) row].isHeader)
        return {};

    if (const int s = rows[(size_t) row].sound; s >= 0)
        return sounds[(size_t) s].isFactory() ? "Clic per caricarlo" : "Clic per caricarlo, clic destro per le opzioni";

    if (rows[(size_t) row].model != juce::File())
        return rows[(size_t) row].name + ". Clic per usarlo, clic destro per le opzioni";

    return page == Page::pedals ? "Clic per aggiungerlo alla catena" : "Clic per usarlo";
}

void GuitarBrowser::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool)
{
    if (! juce::isPositiveAndBelow (row, (int) rows.size()))
        return;

    const auto& item = rows[(size_t) row];
    auto r = juce::Rectangle<int> (0, 0, width, height).reduced (10, 0);

    if (item.isHeader)
    {
        g.setColour (colours::textDim);
        g.setFont (fonts::ui (11.0f, fonts::Weight::medium));
        g.drawText (item.name, r.withTrimmedTop (8), juce::Justification::centredLeft);
        return;
    }

    const bool current = item.isCurrent != nullptr && item.isCurrent();

    if (current || list.getRowContainingPosition (list.getMouseXYRelative().x, list.getMouseXYRelative().y) == row)
    {
        g.setColour (current ? colours::selection : colours::panel);
        g.fillRoundedRectangle (juce::Rectangle<int> (0, 0, width, height).toFloat().reduced (0.0f, 1.0f), 7.0f);
    }

    g.setColour (current ? (track != nullptr ? track->getColour() : colours::accent) : colours::outline);
    g.fillEllipse (r.removeFromLeft (6).withSizeKeepingCentre (6, 6).toFloat());
    r.removeFromLeft (10);

    if (item.fromTone3000)
    {
        tones::drawMark (g, r.removeFromRight (tones::markWidth).withSizeKeepingCentre (tones::markWidth, tones::markHeight).toFloat());
        r.removeFromRight (6);
    }

    g.setColour (colours::textDim);
    g.setFont (fonts::ui (11.0f));
    const int w = juce::roundToInt (juce::GlyphArrangement::getStringWidth (fonts::ui (11.0f), item.fromTone3000 ? juce::String() : item.detail)) + 2;
    g.drawText (item.fromTone3000 ? juce::String() : item.detail, r.removeFromRight (w), juce::Justification::centredRight);
    r.removeFromRight (6);

    g.setColour (track != nullptr ? colours::text : colours::textDim);
    g.setFont (fonts::ui (13.0f, current ? fonts::Weight::medium : fonts::Weight::regular));
    g.drawText (item.name, r, juce::Justification::centredLeft, true);
}

void GuitarBrowser::paint (juce::Graphics& g)
{
    g.fillAll (colours::sidebar);
    g.setColour (colours::divider);
    g.fillRect (getLocalBounds().removeFromRight (1));
}

void GuitarBrowser::paintOverChildren (juce::Graphics& g)
{
    icons::draw (g, icons::search(), search.getBounds().removeFromLeft (30).withSizeKeepingCentre (13, 13).toFloat(), colours::textDim);
}

void GuitarBrowser::resized()
{
    auto r = getLocalBounds().reduced (12, 12);
    search.setBounds (r.removeFromTop (32));
    r.removeFromTop (10);
    auto line = r.removeFromTop (28);

    for (auto* chip : chips)
    {
        chip->setBounds (line.removeFromLeft ((int) juce::GlyphArrangement::getStringWidth (fonts::ui (11.5f), chip->getButtonText()) + 18));
        line.removeFromLeft (5);
    }

    importButton.setBounds (r.removeFromBottom (36));
    r.removeFromBottom (8);

    if (tonesButton.isVisible())
    {
        tonesButton.setBounds (r.removeFromBottom (36));
        r.removeFromBottom (8);
    }

    if (waiting.isVisible())
    {
        waiting.setBounds (r.removeFromBottom (ToneWaiting::height));
        r.removeFromBottom (8);
    }

    list.setBounds (r);
}

} // namespace sonora
