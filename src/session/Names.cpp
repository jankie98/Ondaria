/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "Names.h"
#include "Session.h"

namespace te = tracktion;

namespace sonora::names
{

namespace
{
    // Corti: sotto una manopola ci stanno circa undici lettere.
    // I nomi delle manopole seguono quelli dei device di Ondaria (Soglia, Ripetizioni...)
    constexpr std::pair<const char*, const char*> texts[]
    {
        // Device. I vecchi delay e chorus del motore restano per i progetti che li usano gia'
        { "4OSC", "Sintetizzatore 4OSC" },
        { "Sampler", "Campionatore" },
        { "4-Band Equaliser", "EQ" },
        { "Compressor", "Compressore" },
        { "Reverb", "Riverbero" },
        { "Delay", "Delay semplice" },
        { "Chorus", "Chorus semplice" },
        { "Pitch Shifter", "Intonazione" },

        // Mixer
        { "Volume", "Volume" },
        { "Send level", "Livello" },
        { "Master volume", "Volume master" },
        { "Master pan", "Pan master" },

        // EQ e filtro
        { "Low-shelf freq", "Bassi freq" },     { "Low-shelf gain", "Bassi gain" },     { "Low-shelf Q", "Bassi Q" },
        { "Mid freq 1", "Medi 1 freq" },        { "Mid gain 1", "Medi 1 gain" },        { "Mid Q 1", "Medi 1 Q" },
        { "Mid freq 2", "Medi 2 freq" },        { "Mid gain 2", "Medi 2 gain" },        { "Mid Q 2", "Medi 2 Q" },
        { "High-shelf freq", "Alti freq" },     { "High-shelf gain", "Alti gain" },     { "High-shelf Q", "Alti Q" },
        { "Frequency", "Frequenza" },

        // Compressore
        { "Threshold", "Soglia" },              { "Ratio", "Rapporto" },
        { "Attack", "Attacco" },                { "Release", "Rilascio" },
        { "Output gain", "Uscita" },            { "Sidechain gain", "Sidechain" },

        // Riverbero e delay
        { "Room Size", "Stanza" },              { "Damping", "Smorzamento" },
        { "Wet Level", "Effetto" },             { "Dry Level", "Diretto" },
        { "Width", "Ampiezza" },                { "Freeze", "Congela" },
        { "Feedback", "Ripetizioni" },          { "Mix proportion", "Mix" },
        { "Semitones", "Semitoni" },

        // Sintetizzatore: il numero dell'oscillatore lo aggiunge il motore
        { "Tune", "Semitoni" },                 { "Fine Tune", "Centesimi" },
        { "Level", "Livello" },                 { "Pulse Width", "Impulso" },
        { "Detune", "Scordatura" },             { "Spread", "Apertura" },
        { "Rate", "LFO veloc." },               { "Depth", "Profondit\xc3\xa0" },
        { "Mod Attack", "Mod att." },           { "Mod Decay", "Mod dec." },
        { "Mod Sustain", "Mod sost." },         { "Mod Release", "Mod ril." },
        { "Amp Attack", "Attacco" },            { "Amp Decay", "Decadimento" },
        { "Amp Sustain", "Sostegno" },          { "Amp Release", "Rilascio" },
        { "Amp Velocity", "Dinamica" },
        { "Filter Attack", "Filtro att." },     { "Filter Decay", "Filtro dec." },
        { "Filter Sustain", "Filtro sost." },   { "Filter Release", "Filtro ril." },
        { "Filter Freq", "Filtro freq" },       { "Filter Resonance", "Risonanza" },
        { "Filter Amount", "Filtro inv." },     { "Filter Key", "Filtro nota" },
        { "Filter Velocity", "Filtro din." },
        { "Distortion", "Distorsione" },        { "Size", "Stanza" },
        { "Crossfeed", "Incrocio" },            { "Speed", "Velocit\xc3\xa0" },

        // Finestra dei plugin e avvisi di JUCE
        { "Cancel", "Annulla" },
        { "Name", "Nome" },                     { "Format", "Formato" },
        { "Category", "Categoria" },            { "Manufacturer", "Produttore" },
        { "Description", "Descrizione" },       { "Options...", "Opzioni..." },
        { "Clear list", "Svuota la lista" },
        { "Remove selected plug-in from list", "Togli dalla lista il plugin selezionato" },
        { "Remove plug-in from list", "Togli il plugin dalla lista" },
        { "Remove any plug-ins whose files no longer exist", "Togli i plugin i cui file non esistono pi\xc3\xb9" },
        { "Remove all XFMTX plug-ins", "Togli tutti i plugin XFMTX" },
        { "Show folder containing plug-in", "Mostra la cartella del plugin" },
        { "Show folder containing selected plug-in", "Mostra la cartella del plugin selezionato" },
        { "Scan for new or updated XFMTX plug-ins", "Cerca plugin XFMTX nuovi o aggiornati" },
        { "Select folders to scan...", "Cartelle in cui cercare..." },
        { "Scan", "Cerca" },
        { "Scanning for plug-ins...", "Ricerca dei plugin..." },
        { "Searching for all possible plug-in files...", "Cerco i file dei plugin..." },
        { "Testing", "Provo" },
        { "Scan complete", "Ricerca finita" },
        { "Deactivated after failing to initialise correctly", "Disattivato: non si \xc3\xa8 avviato correttamente" },
    };
}

void install()
{
    juce::String file ("language: Italian\ncountries: it\n\n");

    for (auto [english, italian] : texts)
        file << juce::String (english).quoted() << " = " << juce::String::fromUTF8 (italian).quoted() << "\n";

    juce::LocalisedStrings::setCurrentMappings (new juce::LocalisedStrings (file, false));
}

juce::String of (const te::Plugin& p)
{
    // Il motore non traduce questo nome
    if (dynamic_cast<const te::LowPassPlugin*> (&p) != nullptr)
        return "Filtro";

    if (auto send = dynamic_cast<const te::AuxSendPlugin*> (&p))
        return "Mandata " + session::busName (send->getBusNumber());

    return p.getName();
}

juce::String repaired (const juce::String& s)
{
    // Ogni byte del testo UTF-8 e' diventato una lettera: rimessi insieme, si rileggono
    juce::MemoryBlock bytes;
    bool accents = false;

    for (auto p = s.getCharPointer(); ! p.isEmpty();)
    {
        const auto c = p.getAndAdvance();

        if (c > 0xff)
            return s;

        accents = accents || c > 0x7f;
        const auto b = (char) (juce::uint8) c;
        bytes.append (&b, 1);
    }

    const auto* data = static_cast<const char*> (bytes.getData());
    return accents && juce::CharPointer_UTF8::isValidString (data, (int) bytes.getSize()) ? juce::String::fromUTF8 (data, (int) bytes.getSize()) : s;
}

} // namespace sonora::names
