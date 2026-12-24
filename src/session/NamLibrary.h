/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

/** La libreria dei modelli NAM: una cartella con i file .nam, uguale per tutti i progetti.
    Chi mette i file nella cartella dal gestore dei file li ritrova qui, sottocartelle comprese.
    Ondaria non ne contiene di suoi: i modelli hanno la licenza di chi li ha fatti.
*/
namespace sonora::namlibrary
{

struct Model
{
    juce::File file;
    juce::String name;
    juce::String detail;            ///< "Ampli", "Ampli e cassa", "Pedale", o il tipo di suono
    bool isPedal = false;
    bool fromTone3000 = false;
};

juce::File getFolder (tracktion::Engine&);

/** I modelli in ordine alfabetico. I file che non sono modelli restano fuori. Ogni file si
    legge una volta sola, finche' non cambia. */
std::vector<Model> getModels (tracktion::Engine&);

struct ImportResult
{
    std::vector<juce::File> files;      ///< i modelli arrivati in libreria (o che c'erano gia')
    juce::StringArray rejected;         ///< i nomi dei file che non sono modelli
};

/** Le casse (IR) scaricate, in ordine alfabetico. Stanno in una cartella loro. */
juce::File getCabinetsFolder (tracktion::Engine&);
std::vector<Model> getCabinets (tracktion::Engine&);

/** Mette dei dati in una cartella: gli stessi non si copiano due volte, e dati diversi con lo
    stesso nome non sostituiscono quelli di prima. source, se c'e', resta accanto (vedi
    tone3000::readSource). File non valido se non riesce a scrivere. */
juce::File store (const juce::File& folder, const juce::String& name, const juce::String& extension,
                  const juce::MemoryBlock& data, const juce::String& source = {});

/** Elimina un file della libreria, con la sua origine. */
bool remove (const juce::File&);

/** Copia nella libreria dei file .nam, o quelli dentro a un archivio .zip. */
ImportResult import (tracktion::Engine&, const juce::Array<juce::File>&);

} // namespace sonora::namlibrary
