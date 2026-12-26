/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

namespace sonora::devices
{

/** Descrizione di un parametro di un device Ondaria: da qui nascono il parametro
    automatizzabile, il salvataggio nel progetto e il controllo nell'interfaccia. */
struct ParameterSpec
{
    enum class Kind { continuous, toggle, choice };

    juce::Identifier id;             ///< stabile: finisce nei progetti e nelle automazioni, non va cambiato
    juce::String name;
    Kind kind = Kind::continuous;
    float minimum = 0.0f, maximum = 1.0f, defaultValue = 0.0f;
    float centre = 0.0f;             ///< valore a meta' corsa; uguale a minimum = scala lineare
    juce::String unit;
    int decimals = 0;
    bool showPlus = false;           ///< "+3.0 dB" per i valori positivi
    juce::StringArray choices;       ///< solo per choice
    juce::String symbol;             ///< solo per toggle: cosa c'e' scritto sul pulsante
    bool silences = false;           ///< solo per toggle: acceso toglie il suono (colore di avviso)

    static ParameterSpec continuous (const char* id, const juce::String& name, float minimum, float maximum,
                                     float defaultValue, float centre, const juce::String& unit, int decimals);
    static ParameterSpec toggle (const char* id, const juce::String& name, const juce::String& symbol, bool silences = false);
    static ParameterSpec choice (const char* id, const juce::String& name, const juce::StringArray& choices);
};

/** Parametro nato da una ParameterSpec. */
class DeviceParameter final : public tracktion::AutomatableParameter
{
public:
    DeviceParameter (const ParameterSpec&, tracktion::AutomatableEditItem&);

    const ParameterSpec spec;

    bool isOn() const           { return getCurrentValue() >= 0.5f; }
    int getChoice() const       { return juce::roundToInt (getCurrentValue()); }

    juce::String valueToString (float) override;
    float stringToValue (const juce::String&) override;

    bool isDiscrete() const override                    { return spec.kind != ParameterSpec::Kind::continuous; }
    int getNumberOfStates() const override              { return isDiscrete() ? (int) spec.maximum + 1 : 0; }
    float getValueForState (int s) const override       { return (float) s; }
    int getStateForValue (float v) const override       { return juce::roundToInt (v); }
    float snapToState (float v) const override          { return isDiscrete() ? std::round (v) : v; }
    bool hasLabels() const override                     { return spec.kind == ParameterSpec::Kind::choice; }
    juce::String getLabelForValue (float v) const override { return spec.choices[juce::roundToInt (v)]; }
    juce::StringArray getAllLabels() const override     { return spec.choices; }
};

/** Base dei device di Ondaria: parametri, stato nel progetto, preset e bypass uguali per tutti.
    Il suono lo fanno le classi in src/dsp, che non dipendono da motore e interfaccia. */
class Device : public tracktion::Plugin
{
public:
    explicit Device (tracktion::PluginCreationInfo);
    ~Device() override;

    DeviceParameter* findParameter (const juce::Identifier&) const;

    /** Dati del device che non sono parametri (per esempio l'IR di un cabinet): stanno nello
        stato, e i preset li salvano insieme ai valori. */
    const std::vector<juce::Identifier>& getExtraData() const   { return extraData; }

    /** Cresce a ogni blocco elaborato: se resta fermo, il motore non sta passando di qui. */
    juce::uint32 getBlockCount() const                  { return blockCount.load (std::memory_order_relaxed); }

    //==============================================================================
    juce::String getVendor() override                   { return "Ondaria"; }
    juce::String getSelectableDescription() override    { return getName(); }
    void deinitialise() override                        {}
    void reset() override                               { clearRequested = true; }
    int getNumOutputChannelsGivenInputs (int n) override { return juce::jmin (n, 2); }
    BusLayout getBusses() const override                { return BusLayout::singleStereoInOut(); }
    void applyToBuffer (const tracktion::PluginRenderContext&) final;
    void restorePluginStateFromValueTree (const juce::ValueTree&) override;

protected:
    DeviceParameter& add (const ParameterSpec&);
    void addExtraData (const juce::Identifier& id)      { extraData.push_back (id); }

    /** Thread audio, prima di process: per chi segue il tempo del progetto. */
    virtual void prepareBlock (const tracktion::PluginRenderContext&) {}

    /** Thread audio: right e' nullptr se il canale e' uno solo. */
    virtual void process (float* left, float* right, int numSamples) = 0;

    /** Thread audio, prima di process: dimentica quello che stava suonando (code, inviluppi). */
    virtual void clear() {}

private:
    std::vector<std::unique_ptr<juce::CachedValue<float>>> values;
    juce::ReferenceCountedArray<DeviceParameter> parameters;
    std::vector<juce::Identifier> extraData;
    std::atomic<juce::uint32> blockCount { 0 };
    std::atomic<bool> clearRequested { false };     // reset arriva dal thread dei messaggi

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Device)
};

/** Picco passato dal thread audio all'interfaccia, senza lock. */
class PeakValue
{
public:
    void push (float level)
    {
        auto old = value.load (std::memory_order_relaxed);
        while (level > old && ! value.compare_exchange_weak (old, level, std::memory_order_relaxed)) {}
    }

    /** Il piu' alto dall'ultima lettura (chiama solo l'interfaccia). */
    float take()        { return value.exchange (0.0f, std::memory_order_relaxed); }

private:
    std::atomic<float> value { 0.0f };
};

} // namespace sonora::devices
