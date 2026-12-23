/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

/** Le schede audio come le vede chi suona: una voce per scheda, anche quando il sistema la
    presenta a pezzi, e un modo solo per aprirle. */
namespace sonora::audiocards
{

/** Quello che un server JACK mostra con un nome solo: porte da cui arriva audio e porte a cui mandarlo. */
struct Endpoint
{
    juce::String name;
    juce::StringArray sources, destinations;
};

struct Choice
{
    juce::String label;     ///< da mostrare
    juce::String device;    ///< nome del dispositivo per JUCE; vuoto: nessuno
};

struct Cards
{
    std::vector<Choice> inputs, outputs;
};

/** Le schede tra i nodi di JACK o PipeWire. Restano fuori i programmi, i "monitor" delle uscite e
    i nodi "Split". Se PipeWire divide una scheda in piu' nodi (uno per ingresso, uno per coppia
    di uscite) resta solo quello con tutti i canali. */
Cards group (const std::vector<Endpoint>&);

/** Le schede disponibili con questo tipo di driver. Rilegge l'elenco del sistema. */
Cards list (juce::AudioDeviceManager&, const juce::String& typeName);

//==============================================================================
/** Come si divide la scheda con gli altri programmi: un driver, detto a parole. */
struct Mode
{
    juce::String typeName, label, hint;
};

std::vector<Mode> getModes (juce::AudioDeviceManager&);

//==============================================================================
struct Config
{
    juce::String typeName, input, output;
    double sampleRate = 48000.0;
    int bufferSize = 128;
};

Config getCurrent (juce::AudioDeviceManager&);

/** Apre la scheda con i soli canali veri. Se non riesce riapre quella di prima e dice perche'. */
juce::Result open (tracktion::Engine&, const Config&);

/** Blocchi e frequenze da offrire per la scheda aperta. */
juce::Array<int> getBufferSizes (juce::AudioDeviceManager&);
juce::Array<double> getSampleRates (juce::AudioDeviceManager&);

/** Riapre la scheda JACK se le mancano dei canali. Quando i collegamenti cadono (scheda staccata,
    server riavviato) JUCE salva "nessun canale", e senza questo resterebbe muta anche dopo il riavvio.
    Va chiamata all'avvio e dopo una riapertura. */
void restoreChannels (tracktion::Engine&);

/** Con JACK il blocco lo decide il server. A PipeWire si puo' chiedere, ma prima di aprire la
    scheda: questa va chiamata prima di creare il motore, e chiede quello scelto l'ultima volta. */
void requestJackBuffer (tracktion::PropertyStorage&);

} // namespace sonora::audiocards
