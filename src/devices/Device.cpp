/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "Device.h"

namespace te = tracktion;

namespace sonora::devices
{

namespace
{
    juce::NormalisableRange<float> rangeFor (const ParameterSpec& s)
    {
        juce::NormalisableRange<float> r (s.minimum, s.maximum, s.kind == ParameterSpec::Kind::continuous ? 0.0f : 1.0f);

        if (s.kind == ParameterSpec::Kind::continuous && s.centre > s.minimum && s.centre < s.maximum)
            r.setSkewForCentre (s.centre);

        return r;
    }
}

ParameterSpec ParameterSpec::continuous (const char* id, const juce::String& name, float minimum, float maximum,
                                         float defaultValue, float centre, const juce::String& unit, int decimals)
{
    ParameterSpec s;
    s.id = id;
    s.name = name;
    s.minimum = minimum;
    s.maximum = maximum;
    s.defaultValue = defaultValue;
    s.centre = centre;
    s.unit = unit;
    s.decimals = decimals;
    return s;
}

ParameterSpec ParameterSpec::toggle (const char* id, const juce::String& name, const juce::String& symbol, bool silences)
{
    ParameterSpec s;
    s.id = id;
    s.name = name;
    s.kind = Kind::toggle;
    s.symbol = symbol;
    s.silences = silences;
    return s;
}

ParameterSpec ParameterSpec::choice (const char* id, const juce::String& name, const juce::StringArray& choices)
{
    ParameterSpec s;
    s.id = id;
    s.name = name;
    s.kind = Kind::choice;
    s.choices = choices;
    s.maximum = (float) juce::jmax (1, choices.size() - 1);
    return s;
}

//==============================================================================
DeviceParameter::DeviceParameter (const ParameterSpec& s, te::AutomatableEditItem& owner)
    : te::AutomatableParameter (s.id.toString(), s.name, owner, rangeFor (s)), spec (s)
{
}

juce::String DeviceParameter::valueToString (float v)
{
    switch (spec.kind)
    {
        case ParameterSpec::Kind::toggle:   return v >= 0.5f ? juce::String::fromUTF8 ("S\xc3\xac") : juce::String ("No");
        case ParameterSpec::Kind::choice:   return getLabelForValue (v);
        case ParameterSpec::Kind::continuous: break;
    }

    auto text = spec.decimals > 0 ? juce::String (v, spec.decimals) : juce::String (juce::roundToInt (v));

    if (juce::exactlyEqual (text.getDoubleValue(), 0.0))
        text = text.trimCharactersAtStart ("-");
    else if (spec.showPlus && v > 0.0f)
        text = "+" + text;

    return spec.unit.isEmpty() ? text : text + " " + spec.unit;
}

float DeviceParameter::stringToValue (const juce::String& s)
{
    if (spec.kind == ParameterSpec::Kind::choice)
        return (float) juce::jmax (0, spec.choices.indexOf (s.trim(), true));

    if (spec.kind == ParameterSpec::Kind::toggle)
        return s.trim().startsWithIgnoreCase ("s") || s.getIntValue() != 0 ? 1.0f : 0.0f;

    return juce::jlimit (spec.minimum, spec.maximum, s.replaceCharacter (',', '.').getFloatValue());
}

//==============================================================================
Device::Device (te::PluginCreationInfo info) : te::Plugin (info)
{
}

Device::~Device()
{
    for (auto* p : parameters)
        p->detachFromCurrentValue();
}

DeviceParameter& Device::add (const ParameterSpec& spec)
{
    auto value = std::make_unique<juce::CachedValue<float>>();
    value->referTo (state, spec.id, getUndoManager(), spec.defaultValue);

    DeviceParameter::Ptr p (new DeviceParameter (spec, *this));
    addAutomatableParameter (*p);
    p->attachToCurrentValue (*value);

    values.push_back (std::move (value));
    parameters.add (static_cast<DeviceParameter*> (p.get()));
    return *parameters.getLast();
}

DeviceParameter* Device::findParameter (const juce::Identifier& id) const
{
    for (auto* p : parameters)
        if (p->spec.id == id)
            return p;

    return nullptr;
}

void Device::applyToBuffer (const te::PluginRenderContext& context)
{
    if (context.destBuffer == nullptr || context.bufferNumSamples <= 0)
        return;

    auto& buffer = *context.destBuffer;

    if (buffer.getNumChannels() == 0)
        return;

    te::clearChannels (buffer, 2, -1, context.bufferStartSample, context.bufferNumSamples);

    if (clearRequested.exchange (false))
        clear();

    prepareBlock (context);
    process (buffer.getWritePointer (0, context.bufferStartSample),
             buffer.getNumChannels() > 1 ? buffer.getWritePointer (1, context.bufferStartSample) : nullptr,
             context.bufferNumSamples);

    blockCount.fetch_add (1, std::memory_order_relaxed);
}

void Device::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    for (int i = 0; i < parameters.size(); ++i)
    {
        te::copyPropertiesToCachedValues (v, *values[(size_t) i]);
        parameters.getObjectPointerUnchecked (i)->updateFromAttachedValue();
    }

    for (auto& id : extraData)
    {
        if (v.hasProperty (id))
            state.setProperty (id, v[id], getUndoManager());
        else
            state.removeProperty (id, getUndoManager());
    }
}

} // namespace sonora::devices
