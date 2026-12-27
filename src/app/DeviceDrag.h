/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "FreezeUI.h"
#include "PluginBrowserComponent.h"
#include "session/Chain.h"
#include "session/Names.h"
#include "session/Racks.h"

/** Trascinare un device: nuovo, dal browser, o gia' in una catena, dalla sua scheda. */
namespace sonora
{

/** Quello che viaggia col mouse: sta nella descrizione del trascinamento. */
struct DeviceDrag final : public juce::ReferenceCountedObject
{
    explicit DeviceDrag (const juce::PluginDescription& d) : description (d) {}
    explicit DeviceDrag (tracktion::Plugin& p) : plugin (&p) {}

    /** nullptr se non si sta trascinando un device. */
    static DeviceDrag* from (const juce::DragAndDropTarget::SourceDetails& d)
    {
        return dynamic_cast<DeviceDrag*> (d.description.getObject());
    }

    bool isRack() const
    {
        return plugin != nullptr ? racks::isRack (*plugin)
                                 : description.pluginFormatName == PluginBrowserComponent::builtInFormat
                                       && description.fileOrIdentifier == PluginBrowserComponent::rackType;
    }

    bool isInstrument() const       { return plugin != nullptr ? plugin->isSynth() : description.isInstrument; }

    juce::String getName() const    { return plugin != nullptr ? names::of (*plugin) : description.name; }

    /** Mette il device nel punto indicato, con una sola voce di annulla (aperta da qui se
        openTransaction). Il testo per la barra di stato dice com'e' andata. */
    juce::String dropOn (tracktion::Track& track, const chain::Place& place, bool openTransaction = true) const
    {
        if (freeze::isFrozen (track))
            return freezeui::frozenNotice (track);

        if (place.rack != nullptr && isRack())
            return "Un rack non entra in un altro rack";

        // Uno strumento suona le note di una traccia: su un gruppo o sul Master resterebbe muto
        if (isInstrument() && dynamic_cast<tracktion::AudioTrack*> (&track) == nullptr)
            return getName() + " suona le note di una traccia: qui vanno solo gli effetti";

        auto& edit = track.edit;
        const auto name = getName();

        if (plugin != nullptr)
        {
            if (&plugin->edit != &edit)
                return {};

            if (auto from = plugin->getOwnerTrack(); from != nullptr && freeze::isFrozen (*from))
                return freezeui::frozenNotice (*from);

            if (openTransaction)
                edit.getUndoManager().beginNewTransaction ("Sposta " + name);

            return chain::move (track, *plugin, place) ? name + " spostato" : juce::String();
        }

        if (openTransaction)
            edit.getUndoManager().beginNewTransaction ("Aggiungi " + name);

        if (isRack())
        {
            // Nasce in fondo, poi va al suo posto
            auto rack = racks::createRack (track, chain::endOfDevices (track));

            if (rack == nullptr)
                return "Impossibile creare " + name;

            chain::move (track, *rack, place);
            added();
            return "Rack aggiunto a " + track.getName();
        }

        auto& cache = edit.getPluginCache();
        auto created = description.pluginFormatName == PluginBrowserComponent::builtInFormat
                            ? cache.createNewPlugin (description.fileOrIdentifier, {})
                            : cache.createNewPlugin (tracktion::ExternalPlugin::xmlTypeName, description);

        if (created == nullptr || ! chain::insert (track, created, place))
            return "Impossibile creare " + name;

        added();
        return name + " aggiunto a " + track.getName();
    }

    /** Rilasciato su una traccia intera: gli strumenti in testa, gli effetti in fondo. */
    juce::String dropOn (tracktion::Track& track, bool openTransaction = true) const
    {
        return dropOn (track, chain::Place { nullptr, 0, isInstrument() ? 0 : -1 }, openTransaction);
    }

    juce::PluginDescription description;
    tracktion::Plugin::Ptr plugin;
    std::function<void()> onAdded;      ///< chiamata quando un device nuovo e' entrato in una catena

private:
    void added() const
    {
        if (onAdded != nullptr)
            onAdded();
    }
};

} // namespace sonora
