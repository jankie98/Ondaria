/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "AudioInputs.h"

namespace te = tracktion;

namespace sonora::recording
{

namespace
{
    constexpr int virtualDeviceChannels = 128;
    const juce::String audioPrefix ("audio:"), numberPrefix ("audio:#");
    const juce::String layoutsKey ("ondariaSchede");

    int firstChannel (const te::WaveInputDevice& d)
    {
        const auto& channels = d.getChannels();
        return channels.size() > 0 ? channels[0].indexInDevice : -1;
    }

    bool isPair (const te::WaveInputDevice& d)      { return d.getChannels().size() > 1; }
}

juce::Array<int> getUsableChannels (const juce::StringArray& names)
{
    juce::Array<int> channels;
    const int limit = names.size() >= virtualDeviceChannels ? 2 : names.size();

    for (int i = 0; i < limit; ++i)
        if (! names[i].startsWith ("monitor_"))
            channels.add (i);

    return channels;
}

void describeAudioDevice (std::vector<te::WaveDeviceDescription>& list, const juce::StringArray& names, bool isInput)
{
    // Il motore passa l'elenco della scheda di prima: senza svuotarlo gli ingressi si sommano a ogni cambio
    list.clear();

    // Il nome lo mette il motore, partendo da quello dei canali
    auto add = [&list] (int first, int count)
    {
        list.push_back (te::WaveDeviceDescription::withNumChannels ({}, (uint32_t) first, (uint32_t) count, true));
    };

    const auto channels = getUsableChannels (names);

    for (int i = 0; i < channels.size(); ++i)
    {
        const int first = channels[i];

        if (i + 1 >= channels.size() || channels[i + 1] != first + 1)
        {
            add (first, 1);
            continue;
        }

        add (first, 2);

        if (isInput)
        {
            add (first, 1);
            add (first + 1, 1);
        }

        ++i;
    }
}

void AudioInputBehaviour::describeWaveDevices (std::vector<te::WaveDeviceDescription>& list, juce::AudioIODevice& device, bool isInput)
{
    describeAudioDevice (list, isInput ? device.getInputChannelNames() : device.getOutputChannelNames(), isInput);
}

//==============================================================================
juce::String getAudioInputID (const te::WaveInputDevice& d)
{
    const int first = firstChannel (d) + 1;
    return numberPrefix + juce::String (first) + (isPair (d) ? "+" + juce::String (first + 1) : juce::String());
}

bool isAudioInputID (const juce::String& id)
{
    return id.startsWith (audioPrefix);
}

te::WaveInputDevice* findAudioInput (te::Engine& engine, const juce::String& id)
{
    if (! isAudioInputID (id))
        return nullptr;

    const bool numbered = id.startsWith (numberPrefix);

    for (auto d : engine.getDeviceManager().getWaveInputDevices())
        if (d->isEnabled() && id == (numbered ? getAudioInputID (*d) : audioPrefix + d->getName()))
            return d;

    return nullptr;
}

//==============================================================================
AudioLayout AudioLayout::load (te::Engine& engine)
{
    AudioLayout layout;
    auto& manager = engine.getDeviceManager().deviceManager;
    layout.device = manager.getAudioDeviceSetup().inputDeviceName;

    if (layout.device.isEmpty())
        if (auto d = manager.getCurrentAudioDevice())
            layout.device = d->getName();

    if (auto all = engine.getPropertyStorage().getPropertiesFile().getXmlValue (layoutsKey))
    {
        if (auto xml = all->getChildByAttribute ("nome", layout.device))
        {
            layout.inputsOff.parseString (xml->getStringAttribute ("spenti"), 2);
            layout.stereo.parseString (xml->getStringAttribute ("stereo"), 2);

            for (auto n : xml->getChildWithTagNameIterator ("NOME"))
                layout.names.set (n->getStringAttribute ("canale"), n->getStringAttribute ("testo"));
        }
    }

    return layout;
}

void AudioLayout::save (te::Engine& engine) const
{
    auto& file = engine.getPropertyStorage().getPropertiesFile();
    auto all = file.getXmlValue (layoutsKey);

    if (all == nullptr)
        all = std::make_unique<juce::XmlElement> ("SCHEDE");

    if (auto old = all->getChildByAttribute ("nome", device))
        all->removeChildElement (old, true);

    auto xml = all->createNewChildElement ("SCHEDA");
    xml->setAttribute ("nome", device);
    xml->setAttribute ("spenti", inputsOff.toString (2));
    xml->setAttribute ("stereo", stereo.toString (2));

    for (auto& key : names.getAllKeys())
    {
        auto n = xml->createNewChildElement ("NOME");
        n->setAttribute ("canale", key);
        n->setAttribute ("testo", names[key]);
    }

    file.setValue (layoutsKey, all.get());
}

namespace
{
    juce::String inputKey (int channel, bool pair)      { return (pair ? "coppia" : "ingresso") + juce::String (channel + 1); }
    juce::String outputKey (int channel)                { return "uscita" + juce::String (channel + 1); }

    void setName (juce::StringPairArray& names, const juce::String& key, const juce::String& name)
    {
        // Senza nome torna quello di partenza
        if (name.trim().isEmpty())
            names.remove (juce::StringRef (key));
        else
            names.set (key, name.trim());
    }
}

juce::String AudioLayout::getInputName (int channel, bool pair) const
{
    const auto number = juce::String (channel + 1);
    return names.getValue (inputKey (channel, pair), pair ? "Ingressi " + number + " e " + juce::String (channel + 2) : "Ingresso " + number);
}

juce::String AudioLayout::getOutputName (int channel) const
{
    return names.getValue (outputKey (channel), "Uscite " + juce::String (channel + 1) + " e " + juce::String (channel + 2));
}

void AudioLayout::setInputName (int channel, bool pair, const juce::String& name)  { setName (names, inputKey (channel, pair), name); }
void AudioLayout::setOutputName (int channel, const juce::String& name)            { setName (names, outputKey (channel), name); }
void AudioLayout::setInputOn (int channel, bool on)                                { inputsOff.setBit (channel, ! on); }
void AudioLayout::setStereo (int channel, bool b)                                  { stereo.setBit (channel / 2, b); }

bool AudioLayout::shows (const te::WaveInputDevice& d) const
{
    const int first = firstChannel (d);

    if (first < 0 || ! isInputOn (first))
        return false;

    return isPair (d) == isStereo (first);
}

juce::String AudioLayout::getName (const te::WaveInputDevice& d) const
{
    return getInputName (juce::jmax (0, firstChannel (d)), isPair (d));
}

} // namespace sonora::recording
