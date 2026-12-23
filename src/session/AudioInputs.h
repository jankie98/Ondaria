/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

namespace sonora::recording
{

/** I canali di una scheda che sono ingressi o uscite veri, come posizioni nell'elenco dei nomi.

    Con JACK e PipeWire una scheda espone anche i "monitor", cioe' quello che esce dalle casse.
    I dispositivi virtuali di ALSA ne dichiarano 128, ma ne portano due.
*/
juce::Array<int> getUsableChannels (const juce::StringArray& channelNames);

/** Descrive al motore gli ingressi o le uscite di una scheda audio.

    Le uscite sono le coppie stereo di sempre. Per gli ingressi, a ogni coppia si
    aggiungono i suoi due canali da soli: una chitarra occupa un ingresso solo, e cosi'
    si sente al centro e si registra in mono. Quali mostrare lo decide AudioLayout.
*/
void describeAudioDevice (std::vector<tracktion::WaveDeviceDescription>&, const juce::StringArray& channelNames, bool isInput);

/** Comportamento del motore comune all'applicazione e ai test. */
class AudioInputBehaviour : public tracktion::EngineBehaviour
{
public:
    bool isDescriptionOfWaveDevicesSupported() override   { return true; }
    void describeWaveDevices (std::vector<tracktion::WaveDeviceDescription>&, juce::AudioIODevice&, bool isInput) override;
};

//==============================================================================
/** Una traccia ricorda il numero dell'ingresso ("audio:#1", o "audio:#1+2" per una coppia), non
    il nome della porta: con PipeWire piu' ingressi della stessa scheda si chiamano allo stesso modo. */
juce::String getAudioInputID (const tracktion::WaveInputDevice&);
bool isAudioInputID (const juce::String& inputID);

/** L'ingresso con questo ID, o nullptr se la scheda non ce l'ha. Trova anche quelli scritti con il
    nome della porta ("audio:<nome>") dai progetti salvati prima. */
tracktion::WaveInputDevice* findAudioInput (tracktion::Engine&, const juce::String& inputID);

//==============================================================================
/** Nomi, ingressi in uso e coppie stereo che l'utente ha scelto per una scheda.
    Si salva con le impostazioni del motore, una voce per scheda. */
class AudioLayout
{
public:
    /** Quello della scheda aperta adesso. */
    static AudioLayout load (tracktion::Engine&);
    void save (tracktion::Engine&) const;

    juce::String getDeviceName() const                  { return device; }

    /** Il primo canale va da 0. Per una coppia, il primo dei due. */
    juce::String getInputName (int channel, bool pair) const;
    juce::String getOutputName (int channel) const;
    void setInputName (int channel, bool pair, const juce::String&);
    void setOutputName (int channel, const juce::String&);

    bool isInputOn (int channel) const                  { return ! inputsOff[channel]; }
    void setInputOn (int channel, bool);

    bool isStereo (int channel) const                   { return stereo[channel / 2]; }
    void setStereo (int channel, bool);

    /** Se questo ingresso va nei menu. */
    bool shows (const tracktion::WaveInputDevice&) const;
    juce::String getName (const tracktion::WaveInputDevice&) const;

private:
    juce::String device;
    juce::StringPairArray names;
    juce::BigInteger inputsOff, stereo;
};

} // namespace sonora::recording
