/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "AudioCards.h"
#include "AudioInputs.h"

#if JUCE_LINUX
 #include <cstdlib>
#endif

namespace te = tracktion;

namespace sonora::audiocards
{

namespace
{
    const juce::String jackType ("JACK"), alsaType ("ALSA"), alsaDirectType ("ALSA HW");
    const juce::String splitPrefix ("Split ");
    const juce::String jackBufferKey ("ondariaJackBlocco"), jackRateKey ("ondariaJackFrequenza");
    constexpr int defaultJackBuffer = 128;
    constexpr double defaultJackRate = 48000.0;

    bool hasPort (const juce::StringArray& ports, const char* prefix)
    {
        return std::any_of (ports.begin(), ports.end(), [prefix] (auto& p) { return p.startsWith (prefix); });
    }

    /** "UMC404HD 192k" per "UMC404HD 192k 0", se PipeWire ne ha ricavato anche dei nodi "Split".
        Il nodo intero si riconosce dai canali numerati (AUX): i pezzi, come "Input 1", hanno MONO o FL e FR. */
    juce::String wholeCardName (const Endpoint& e, const std::vector<Endpoint>& all)
    {
        if (! hasPort (e.sources, "capture_AUX") && ! hasPort (e.destinations, "playback_AUX"))
            return {};

        const auto number = e.name.fromLastOccurrenceOf (" ", false, false);
        const auto base = e.name.upToLastOccurrenceOf (" ", false, false);

        if (base.isEmpty() || number.isEmpty() || ! number.containsOnly ("0123456789"))
            return {};

        const bool split = std::any_of (all.begin(), all.end(), [&] (auto& o) { return o.name.startsWith (splitPrefix + base + " "); });
        return split ? base : juce::String();
    }

    juce::AudioIODeviceType* findType (juce::AudioDeviceManager& dm, const juce::String& name)
    {
        for (auto t : dm.getAvailableDeviceTypes())
            if (t->getTypeName() == name)
                return t;

        return nullptr;
    }

    std::vector<Endpoint> readEndpoints (juce::AudioIODeviceType& type)
    {
        auto names = type.getDeviceNames (true);
        names.addArray (type.getDeviceNames (false));
        names.removeDuplicates (false);
        std::vector<Endpoint> endpoints;

        for (auto& name : names)
        {
            // Un'altra Ondaria aperta
            if (name.startsWith ("Ondaria"))
                continue;

            if (std::unique_ptr<juce::AudioIODevice> d { type.createDevice (name, name) })
                endpoints.push_back ({ name, d->getInputChannelNames(), d->getOutputChannelNames() });
        }

        return endpoints;
    }

    juce::BigInteger channelMask (const juce::StringArray& names)
    {
        // Dal primo all'ultimo canale vero, senza buchi: il motore conta la posizione tra quelli aperti
        juce::BigInteger mask;

        if (const auto channels = recording::getUsableChannels (names); ! channels.isEmpty())
            mask.setRange (0, channels.getLast() + 1, true);

        return mask;
    }

    struct JackRequest
    {
        int bufferSize = defaultJackBuffer;
        double sampleRate = defaultJackRate;
    };

    /** Quello scelto dal pannello; altrimenti quello chiesto da fuori (pw-jack -p); altrimenti il nostro. */
    JackRequest getJackRequest (juce::PropertiesFile& file)
    {
        JackRequest r;

        for (auto name : { "PIPEWIRE_LATENCY", "PIPEWIRE_QUANTUM" })
        {
            const auto value = juce::SystemStats::getEnvironmentVariable (name, {});

            if (const int size = value.upToFirstOccurrenceOf ("/", false, false).getIntValue(); size > 0)
                r.bufferSize = size;

            if (const double rate = value.fromFirstOccurrenceOf ("/", false, false).getDoubleValue(); rate > 0.0)
                r.sampleRate = rate;
        }

        return { file.getIntValue (jackBufferKey, r.bufferSize), file.getDoubleValue (jackRateKey, r.sampleRate) };
    }

    void setJackRequest ([[maybe_unused]] int bufferSize, [[maybe_unused]] double sampleRate)
    {
       #if JUCE_LINUX
        const auto value = juce::String (bufferSize) + "/" + juce::String (juce::roundToInt (sampleRate));
        ::setenv ("PIPEWIRE_QUANTUM", value.toRawUTF8(), 1);
       #endif
    }
}

//==============================================================================
Cards group (const std::vector<Endpoint>& all)
{
    juce::StringArray wholeInputs, wholeOutputs;

    for (auto& e : all)
    {
        if (const auto base = wholeCardName (e, all); base.isNotEmpty())
        {
            if (hasPort (e.sources, "capture"))         wholeInputs.add (base);
            if (hasPort (e.destinations, "playback"))   wholeOutputs.add (base);
        }
    }

    Cards cards;

    auto add = [&all] (std::vector<Choice>& list, const Endpoint& e, const juce::StringArray& whole)
    {
        if (const auto base = wholeCardName (e, all); base.isNotEmpty())
            return list.push_back ({ base, e.name });

        for (auto& card : whole)
            if (e.name.startsWith (card + " "))
                return;

        list.push_back ({ e.name, e.name });
    };

    for (auto& e : all)
    {
        if (e.name.startsWith (splitPrefix))
            continue;

        if (hasPort (e.sources, "capture"))         add (cards.inputs, e, wholeInputs);
        if (hasPort (e.destinations, "playback"))   add (cards.outputs, e, wholeOutputs);
    }

    return cards;
}

Cards list (juce::AudioDeviceManager& dm, const juce::String& typeName)
{
    Cards cards;
    auto type = findType (dm, typeName);

    if (type == nullptr)
        return cards;

    type->scanForDevices();

    if (typeName == jackType)
    {
        cards = group (readEndpoints (*type));
    }
    else
    {
        for (auto& n : type->getDeviceNames (true))    cards.inputs.push_back ({ n, n });
        for (auto& n : type->getDeviceNames (false))   cards.outputs.push_back ({ n, n });
    }

    // Quella in uso c'e' sempre, anche se di solito non si mostra
    if (dm.getCurrentAudioDeviceType() == typeName)
    {
        const auto setup = dm.getAudioDeviceSetup();

        auto keep = [] (std::vector<Choice>& list, const juce::String& name)
        {
            if (name.isNotEmpty() && std::none_of (list.begin(), list.end(), [&] (auto& c) { return c.device == name; }))
                list.push_back ({ name, name });
        };

        keep (cards.inputs, setup.inputDeviceName);
        keep (cards.outputs, setup.outputDeviceName);
    }

    return cards;
}

//==============================================================================
std::vector<Mode> getModes (juce::AudioDeviceManager& dm)
{
    const auto current = dm.getCurrentAudioDeviceType();
    const auto together = juce::String ("Suonano insieme"), alone = juce::String ("Solo Ondaria");
    const auto togetherHint = juce::String ("Browser e altri programmi continuano a sentirsi mentre usi Ondaria.");
    const auto aloneHint = juce::String::fromUTF8 ("Ondaria tiene la scheda tutta per s\xc3\xa9: gli altri programmi restano muti.");

    auto jack = findType (dm, jackType);

    if (jack != nullptr)
        jack->scanForDevices();

    const bool hasJack = jack != nullptr && ! jack->getDeviceNames (false).isEmpty();
    std::vector<Mode> modes;

    for (auto t : dm.getAvailableDeviceTypes())
    {
        const auto name = t->getTypeName();

        if (name == jackType)
        {
            if (hasJack || current == name)
                modes.push_back ({ name, together, togetherHint });
        }
        else if (name == alsaType)
        {
            // Passa comunque da PipeWire, ma con piu' ritardo: serve solo dove JACK non c'e'
            if (! hasJack)
                modes.push_back ({ name, together, togetherHint });
            else if (current == name)
                modes.push_back ({ name, "ALSA", juce::String::fromUTF8 ("Funziona, ma con pi\xc3\xb9 ritardo: con PipeWire conviene \"") + together + "\"." });
        }
        else if (name == alsaDirectType || name == "Windows Audio (Exclusive Mode)")    modes.push_back ({ name, alone, aloneHint });
        else if (name == "Windows Audio")                                               modes.push_back ({ name, together, togetherHint });
        else if (name == "Windows Audio (Low Latency Mode)")                            modes.push_back ({ name, "Insieme, veloce", togetherHint });
        else                                                                            modes.push_back ({ name, name, {} });
    }

    return modes;
}

//==============================================================================
Config getCurrent (juce::AudioDeviceManager& dm)
{
    const auto setup = dm.getAudioDeviceSetup();
    Config c { dm.getCurrentAudioDeviceType(), setup.inputDeviceName, setup.outputDeviceName, setup.sampleRate, setup.bufferSize };

    if (auto d = dm.getCurrentAudioDevice())
    {
        c.sampleRate = d->getCurrentSampleRate();
        c.bufferSize = d->getCurrentBufferSizeSamples();
    }

    return c;
}

static juce::Result openCard (te::Engine& engine, const Config& wanted, bool rememberRequest)
{
    auto& dm = engine.getDeviceManager().deviceManager;
    const auto before = getCurrent (dm);
    auto config = wanted;

    // Una scheda JACK senza collegamenti dichiara un blocco di 0
    if (config.typeName == jackType && config.bufferSize <= 0)
        config.bufferSize = getJackRequest (engine.getPropertyStorage().getPropertiesFile()).bufferSize;

    auto tryToOpen = [&dm] (const Config& c) -> juce::String
    {
        if (c.input.isEmpty() && c.output.isEmpty())
            return "Scegli una scheda";

        dm.closeAudioDevice();

        if (c.typeName == jackType)
            setJackRequest (c.bufferSize, c.sampleRate);

        if (dm.getCurrentAudioDeviceType() != c.typeName)
            dm.setCurrentAudioDeviceType (c.typeName, true);

        auto type = findType (dm, c.typeName);

        if (type == nullptr)
            return "Driver non disponibile: " + c.typeName;

        type->scanForDevices();
        juce::AudioDeviceManager::AudioDeviceSetup setup;
        setup.inputDeviceName = c.input;
        setup.outputDeviceName = c.output;
        setup.sampleRate = c.sampleRate;
        setup.bufferSize = c.bufferSize;
        setup.useDefaultInputChannels = setup.useDefaultOutputChannels = false;

        {
            const std::unique_ptr<juce::AudioIODevice> d { type->createDevice (c.output, c.input) };

            if (d == nullptr)
                return "La scheda non risponde: controlla che sia collegata";

            setup.inputChannels = channelMask (d->getInputChannelNames());
            setup.outputChannels = channelMask (d->getOutputChannelNames());
        }

        if (setup.inputChannels.isZero() && setup.outputChannels.isZero())
            return juce::String::fromUTF8 ("La scheda \xc3\xa8 occupata da un altro programma, oppure \xc3\xa8 scollegata");

        // setAudioDeviceSetup non fa niente se la richiesta e' uguale a quella di prima
        dm.closeAudioDevice();
        const auto error = dm.setAudioDeviceSetup (setup, true);

        if (error.isEmpty() && dm.getCurrentAudioDevice() == nullptr)
            return "La scheda non si apre";

        return error;
    };

    if (const auto error = tryToOpen (config); error.isNotEmpty())
    {
        tryToOpen (before);
        return juce::Result::fail (error);
    }

    if (rememberRequest && config.typeName == jackType)
    {
        auto& file = engine.getPropertyStorage().getPropertiesFile();
        file.setValue (jackBufferKey, config.bufferSize);
        file.setValue (jackRateKey, config.sampleRate);
    }

    return juce::Result::ok();
}

//==============================================================================
juce::Array<int> getBufferSizes (juce::AudioDeviceManager& dm)
{
    const juce::Array<int> usual { 64, 128, 256, 512, 1024 };
    auto d = dm.getCurrentAudioDevice();

    if (d == nullptr || d->getTypeName() == jackType)
        return usual;

    const auto available = d->getAvailableBufferSizes();
    juce::Array<int> sizes;

    for (auto s : usual)
        if (available.contains (s))
            sizes.add (s);

    // Alcuni driver vanno a passi loro, come 480
    if (sizes.size() < 2)
    {
        sizes = available;
        sizes.removeIf ([] (int s) { return s < 32 || s > 2048; });

        while (sizes.size() > 6)
            for (int i = sizes.size() - 2; i > 0 && sizes.size() > 6; i -= 2)
                sizes.remove (i);
    }

    return sizes;
}

juce::Array<double> getSampleRates (juce::AudioDeviceManager& dm)
{
    const juce::Array<double> usual { 44100.0, 48000.0, 96000.0 };
    auto d = dm.getCurrentAudioDevice();

    if (d == nullptr || d->getTypeName() == jackType)
        return usual;

    const auto available = d->getAvailableSampleRates();
    juce::Array<double> rates;

    for (auto r : usual)
        if (available.contains (r))
            rates.add (r);

    return rates.isEmpty() ? available : rates;
}

juce::Result open (te::Engine& engine, const Config& config)
{
    return openCard (engine, config, true);
}

void restoreChannels (te::Engine& engine)
{
    auto& dm = engine.getDeviceManager().deviceManager;
    auto type = findType (dm, jackType);

    if (type == nullptr || dm.getCurrentAudioDeviceType() != jackType || dm.getCurrentAudioDevice() == nullptr)
        return;

    const auto setup = dm.getAudioDeviceSetup();
    const std::unique_ptr<juce::AudioIODevice> d { type->createDevice (setup.outputDeviceName, setup.inputDeviceName) };

    if (d == nullptr)
        return;

    const auto inputs = channelMask (d->getInputChannelNames()), outputs = channelMask (d->getOutputChannelNames());

    if ((inputs.isZero() && outputs.isZero()) || (setup.inputChannels == inputs && setup.outputChannels == outputs))
        return;

    // Riapre da sola: non deve diventare una scelta salvata
    const auto request = getJackRequest (engine.getPropertyStorage().getPropertiesFile());
    auto config = getCurrent (dm);
    config.bufferSize = request.bufferSize;
    config.sampleRate = request.sampleRate;
    [[maybe_unused]] auto r = openCard (engine, config, false);
}

void requestJackBuffer (te::PropertyStorage& storage)
{
    auto& file = storage.getPropertiesFile();

   #if JUCE_LINUX
    // Chi lo imposta fuori da Ondaria sa cosa vuole, finche' non sceglie dal pannello
    if (! file.containsKey (jackBufferKey) && (std::getenv ("PIPEWIRE_QUANTUM") != nullptr || std::getenv ("PIPEWIRE_LATENCY") != nullptr))
        return;
   #endif

    const auto request = getJackRequest (file);
    setJackRequest (request.bufferSize, request.sampleRate);
}

} // namespace sonora::audiocards
