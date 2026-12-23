/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "Presets.h"
#include "ParameterEdit.h"
#include "Racks.h"
#include "devices/Device.h"

#include <map>

namespace te = tracktion;

namespace sonora::presets
{

namespace
{
    constexpr int formatVersion = 1;
    const char* const fileSuffix = ".ondapreset";
    const char* const rootTag = "ONDARIAPRESET";
    const char* const paramTag = "PARAM";
    const char* const dataTag = "DATA";

    /** I valori mancanti tornano a quello iniziale. */
    void applyValues (te::Plugin& plugin, const std::map<juce::String, float>& values)
    {
        auto rack = racks::getContainingRack (plugin);

        for (auto p : plugin.getAutomatableParameters())
        {
            if (rack != nullptr && racks::getMacroFor (*rack, *p) >= 0)
                continue;

            auto it = values.find (p->paramID);
            const auto target = it != values.end() ? std::optional<float> (it->second) : p->getDefaultValue();

            if (! target.has_value())
                continue;

            const float before = p->getCurrentExplicitValue();
            p->setParameter (p->valueRange.snapToLegalValue (*target), juce::sendNotification);
            parameters::recordChange (*p, before);
        }
    }

    /** I dati che il preset non nomina spariscono, come i valori tornano a quello iniziale. */
    void applyExtraData (te::Plugin& plugin, const juce::XmlElement* xml)
    {
        auto device = dynamic_cast<devices::Device*> (&plugin);

        if (device == nullptr)
            return;

        for (auto& id : device->getExtraData())
        {
            const auto e = xml != nullptr ? xml->getChildByAttribute ("id", id.toString()) : nullptr;
            juce::MemoryBlock binary;

            if (e == nullptr || ! e->hasTagName (dataTag))
                device->state.removeProperty (id, &plugin.edit.getUndoManager());
            else if (binary.fromBase64Encoding (e->getStringAttribute ("binary")) && ! binary.isEmpty())
                device->state.setProperty (id, juce::var (std::move (binary)), &plugin.edit.getUndoManager());
            else
                device->state.setProperty (id, e->getStringAttribute ("text"), &plugin.edit.getUndoManager());
        }
    }
}

bool canHavePresets (const te::Plugin& plugin)
{
    return dynamic_cast<const te::ExternalPlugin*> (&plugin) == nullptr
        && dynamic_cast<const te::RackInstance*> (&plugin) == nullptr
        && plugin.getNumAutomatableParameters() > 0;
}

juce::File getFolder (const te::Plugin& plugin)
{
    return plugin.edit.engine.getPropertyStorage().getAppPrefsFolder()
             .getChildFile ("Preset")
             .getChildFile (juce::File::createLegalFileName (const_cast<te::Plugin&> (plugin).getPluginType()));
}

std::vector<Preset> getPresets (const te::Plugin& plugin)
{
    std::vector<Preset> list;

    for (auto& f : getFolder (plugin).findChildFiles (juce::File::findFiles, false, "*" + juce::String (fileSuffix)))
        list.push_back ({ f.getFileNameWithoutExtension(), f });

    std::sort (list.begin(), list.end(), [] (const Preset& a, const Preset& b) { return a.name.compareNatural (b.name) < 0; });
    return list;
}

juce::File getFileFor (const te::Plugin& plugin, const juce::String& name)
{
    // I punti all'inizio nasconderebbero il file, quelli in fondo non piacciono a Windows
    const auto legal = juce::File::createLegalFileName (name.trim()).trimCharactersAtStart (". ").trimCharactersAtEnd (". ");
    return legal.isEmpty() ? juce::File() : getFolder (plugin).getChildFile (legal + fileSuffix);
}

void write (const te::Plugin& plugin, juce::XmlElement& xml)
{
    for (auto p : plugin.getAutomatableParameters())
    {
        auto e = xml.createNewChildElement (paramTag);
        e->setAttribute ("id", p->paramID);
        e->setAttribute ("value", (double) p->getCurrentExplicitValue());
    }

    if (auto device = dynamic_cast<const devices::Device*> (&plugin))
        for (auto& id : device->getExtraData())
            if (device->state.hasProperty (id))
            {
                auto e = xml.createNewChildElement (dataTag);
                const auto& value = device->state[id];
                e->setAttribute ("id", id.toString());

                if (auto binary = value.getBinaryData())
                    e->setAttribute ("binary", binary->toBase64Encoding());
                else
                    e->setAttribute ("text", value.toString());
            }
}

void apply (te::Plugin& plugin, const juce::XmlElement& xml)
{
    std::map<juce::String, float> values;

    for (auto e : xml.getChildWithTagNameIterator (paramTag))
        if (const auto v = (float) e->getDoubleAttribute ("value", std::numeric_limits<double>::quiet_NaN()); std::isfinite (v))
            values[e->getStringAttribute ("id")] = v;

    applyExtraData (plugin, &xml);
    applyValues (plugin, values);
}

juce::Result save (const te::Plugin& plugin, const juce::String& name)
{
    if (! canHavePresets (plugin))
        return juce::Result::fail ("Questo device non ha preset");

    const auto file = getFileFor (plugin, name);

    if (file == juce::File())
        return juce::Result::fail ("Scrivi un nome per il preset");

    if (auto r = file.getParentDirectory().createDirectory(); r.failed())
        return r;

    juce::XmlElement xml (rootTag);
    xml.setAttribute ("version", formatVersion);
    xml.setAttribute ("device", const_cast<te::Plugin&> (plugin).getPluginType());
    write (plugin, xml);

    // Passa da un file temporaneo: un errore a meta' non rovina il preset di prima
    if (! xml.writeTo (file))
        return juce::Result::fail ("Non riesco a scrivere " + file.getFullPathName());

    return juce::Result::ok();
}

juce::Result load (te::Plugin& plugin, const juce::File& file)
{
    const auto xml = juce::parseXML (file);

    if (xml == nullptr || ! xml->hasTagName (rootTag))
        return juce::Result::fail (juce::String::fromUTF8 ("Il file non \xc3\xa8 un preset di Ondaria"));

    if (xml->getIntAttribute ("version") > formatVersion)
        return juce::Result::fail (juce::String::fromUTF8 ("Il preset \xc3\xa8 stato salvato con una versione pi\xc3\xb9 recente di Ondaria"));

    if (! canHavePresets (plugin) || xml->getStringAttribute ("device") != plugin.getPluginType())
        return juce::Result::fail (juce::String::fromUTF8 ("Il preset \xc3\xa8 di un altro device"));

    apply (plugin, *xml);
    return juce::Result::ok();
}

void reset (te::Plugin& plugin)
{
    applyExtraData (plugin, nullptr);
    applyValues (plugin, {});
}

} // namespace sonora::presets
