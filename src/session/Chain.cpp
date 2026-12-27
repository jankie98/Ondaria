/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "Chain.h"
#include "Racks.h"
#include "Session.h"
#include "Sidechain.h"
#include "devices/AmpDevices.h"
#include "devices/LooperDevice.h"

namespace te = tracktion;

namespace sonora::chain
{

namespace
{
    bool isFaderOrMeter (const te::Plugin* p)
    {
        return dynamic_cast<const te::VolumeAndPanPlugin*> (p) != nullptr
            || dynamic_cast<const te::LevelMeterPlugin*> (p) != nullptr
            || dynamic_cast<const te::FreezePointPlugin*> (p) != nullptr;
    }

    /** Posizione nella lista del motore del device numero position. */
    int listIndex (te::Track& t, int position)
    {
        const auto devices = getDevices (t);

        if (juce::isPositiveAndBelow (position, devices.size()))
            return t.pluginList.indexOf (devices[position].get());

        return endOfDevices (t);
    }

    /** Toglie il device dal rack, ma lo tiene vivo. */
    void takeOutOf (te::RackType& rack, te::Plugin& p)
    {
        // Una macro non puo' muovere un device fuori dal suo rack
        for (int m = 0; m < racks::numMacros; ++m)
            for (auto& mapping : racks::getMappings (rack, m))
                if (mapping.parameter->getPlugin() == &p)
                    racks::unmap (rack, m, *mapping.parameter);

        racks::releasePlugin (rack, p);
    }
}

bool isMixerPlugin (const te::Plugin* p)
{
    return isFaderOrMeter (p)
        || dynamic_cast<const te::AuxSendPlugin*> (p) != nullptr
        || dynamic_cast<const te::AuxReturnPlugin*> (p) != nullptr
        || dynamic_cast<const devices::LooperDevice*> (p) != nullptr;
}

te::VolumeAndPanPlugin* getFader (te::Track& t)
{
    if (t.isMasterTrack())
        return t.edit.getMasterVolumePlugin().get();

    if (auto audio = dynamic_cast<te::AudioTrack*> (&t))
        return audio->getVolumePlugin();

    if (auto folder = dynamic_cast<te::FolderTrack*> (&t))
        return folder->getVolumePlugin();

    return nullptr;
}

te::Plugin::Array getDevices (te::Track& t)
{
    te::Plugin::Array result;

    for (auto p : t.pluginList.getPlugins())
        if (! isMixerPlugin (p))
            result.add (p);

    return result;
}

int endOfDevices (te::Track& t)
{
    int index = 0;

    for (auto p : t.pluginList.getPlugins())
    {
        if (isFaderOrMeter (p))
            break;

        ++index;
    }

    return index;
}

bool insert (te::Track& t, const te::Plugin::Ptr& p, const Place& place)
{
    if (p == nullptr)
        return false;

    if (place.rack != nullptr)
        return racks::insertPlugin (*place.rack, place.chain, p, place.position);

    // Il compressore puo' arrivare da un'altra traccia, magari proprio da quella che ora lo comanda
    sidechain::dropIfImpossible (*p, t);
    t.pluginList.insertPlugin (p, listIndex (t, place.position), nullptr);
    return t.pluginList.contains (p.get());
}

Place placeOf (te::Plugin& p)
{
    if (auto rack = racks::getContainingRack (p))
    {
        const int index = racks::findChainOf (*rack, p);
        return { rack, index, racks::getChainPlugins (*rack, index).indexOf (&p) };
    }

    if (auto t = p.getOwnerTrack())
        return { nullptr, 0, getDevices (*t).indexOf (&p) };

    return {};
}

bool move (te::Track& t, te::Plugin& p, const Place& place)
{
    te::Plugin::Ptr keepAlive (&p);
    const auto from = placeOf (p);
    te::RackType::Ptr oldRack (racks::getContainingRack (p));
    const bool sameChain = oldRack == place.rack && (oldRack != nullptr ? from.chain == place.chain : p.getOwnerTrack() == &t);

    if (isMixerPlugin (&p) || (place.rack != nullptr && ! te::RackType::isPluginAllowed (&p)))
        return false;

    auto target = place;

    if (sameChain)
    {
        const int count = oldRack != nullptr ? racks::getChainPlugins (*oldRack, from.chain).size() : getDevices (t).size();

        if (target.position < 0 || target.position > count)
            target.position = count;

        // Tolto il device, quelli che lo seguivano arretrano di uno
        if (target.position > from.position)
            --target.position;

        if (target.position == from.position)
            return false;
    }

    if (oldRack != nullptr)
    {
        // Fra catene dello stesso rack le macro restano assegnate
        if (oldRack == place.rack)
            return racks::insertPlugin (*oldRack, target.chain, &p, target.position);

        takeOutOf (*oldRack, p);
    }
    else
    {
        p.removeFromParent();
    }

    return insert (t, &p, target);
}

//==============================================================================
std::vector<te::AudioTrack*> getReturnTracks (te::Edit& e)
{
    std::vector<te::AudioTrack*> result;

    for (auto t : te::getAudioTracks (e))
        if (session::getReturnBus (*t))
            result.push_back (t);

    std::stable_sort (result.begin(), result.end(), [] (auto a, auto b)
    {
        return *session::getReturnBus (*a) < *session::getReturnBus (*b);
    });

    return result;
}

te::AudioTrack* addReturn (te::Edit& e, ReturnKind kind)
{
    juce::BigInteger used;

    for (auto t : getReturnTracks (e))
        used.setBit (*session::getReturnBus (*t));

    const int bus = used.findNextClearBit (0);

    if (bus >= maxReturns)
        return nullptr;

    // Mandate rimaste da un ritorno che non c'e' piu': il nuovo parte da zero
    removeSends (e, bus);

    auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);

    if (t == nullptr)
        return nullptr;

    t->setName (kind == ReturnKind::reverb ? "Riverbero" : kind == ReturnKind::delay ? "Delay" : "Ritorno " + session::busName (bus));
    t->setColour (session::colourForIndex (te::getAudioTracks (e).size() - 1));
    t->getClipSlotList().ensureNumberOfSlots (e.getSceneList().getNumScenes());
    t->setSoloIsolate (true);

    auto& cache = e.getPluginCache();
    auto input = cache.createNewPlugin (te::AuxReturnPlugin::xmlTypeName, {});

    if (auto r = dynamic_cast<te::AuxReturnPlugin*> (input.get()))
        r->busNumber = bus;

    t->pluginList.insertPlugin (input, 0, nullptr);

    if (kind == ReturnKind::reverb)
    {
        auto p = cache.createNewPlugin (te::ReverbPlugin::xmlTypeName, {});

        if (auto reverb = dynamic_cast<te::ReverbPlugin*> (p.get()))
        {
            reverb->setRoomSize (0.6f);
            reverb->setWet (0.5f);
            reverb->setDry (0.0f);
        }

        insert (*t, p, {});
    }
    else if (kind == ReturnKind::delay)
    {
        auto p = cache.createNewPlugin (devices::EchoDevice::xmlTypeName, {});

        if (auto delay = dynamic_cast<devices::EchoDevice*> (p.get()))
        {
            // Un ottavo puntato al tempo dell'inizio
            const auto beatMs = 60000.0 / e.tempoSequence.getTempo (0)->getBpm();
            delay->time.setParameter ((float) juce::jlimit (20.0, (double) dsp::Echo::maxMs, beatMs * 0.75), juce::sendNotification);
            delay->mix.setParameter (100.0f, juce::sendNotification);
        }

        insert (*t, p, {});
    }

    return t.get();
}

bool canSend (te::Track& t)
{
    if (auto audio = dynamic_cast<te::AudioTrack*> (&t))
        return ! session::getReturnBus (*audio);

    return t.isFolderTrack();
}

te::AuxSendPlugin* getSend (te::Track& t, int bus)
{
    for (auto p : t.pluginList)
        if (auto send = dynamic_cast<te::AuxSendPlugin*> (p); send != nullptr && send->getBusNumber() == bus)
            return send;

    return nullptr;
}

float getSendDb (te::Track& t, int bus)
{
    auto send = getSend (t, bus);
    return send != nullptr && send->isEnabled() ? juce::jmax (silentSendDb, send->getGainDb()) : silentSendDb;
}

void setSendDb (te::Track& t, int bus, float db)
{
    if (! canSend (t))
        return;

    auto send = getSend (t, bus);

    if (send == nullptr)
    {
        if (db <= silentSendDb)
            return;

        auto state = te::AuxSendPlugin::create();
        state.setProperty (te::IDs::busNum, bus, nullptr);
        state.setProperty (te::IDs::auxSendSliderPos, te::decibelsToVolumeFaderPosition (-100.0f), nullptr);

        auto volume = getFader (t);
        t.pluginList.insertPlugin (state, volume != nullptr ? t.pluginList.indexOf (volume) + 1 : endOfDevices (t));
        send = getSend (t, bus);

        if (send == nullptr)
            return;
    }

    if (! send->isEnabled())
        send->setEnabled (true);

    send->setGainDb (db <= silentSendDb ? -100.0f : db);
}

void removeSends (te::Edit& e, int bus)
{
    for (auto t : te::getAllTracks (e))
        while (auto send = getSend (*t, bus))
            send->deleteFromParent();
}

} // namespace sonora::chain
