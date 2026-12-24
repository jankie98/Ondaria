/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

/** Aggiungere plugin da file o cartelle qualsiasi: li copia nella cartella dell'utente
    del loro formato e li analizza, cosi' non serve sapere dove vanno messi.

    Niente qui chiede qualcosa all'utente: find dice cosa c'e', add lo installa.
    Entrambe possono girare su un altro thread, e si fermano se il loro
    ThreadPoolJob deve uscire.
*/
namespace sonora::plugininstall
{

/** Un plugin trovato: un file, o un bundle (una cartella .vst3 o .lv2). */
struct Candidate
{
    juce::File source;
    juce::String format;        ///< come AudioPluginFormat::getName
};

struct Found
{
    std::vector<Candidate> plugins;
    juce::StringArray problems; ///< frasi pronte da mostrare
};

/** Cerca i plugin in quello che ha scelto l'utente. Un file dentro un bundle vale per
    tutto il bundle; nelle cartelle si cerca anche nelle sottocartelle. */
Found find (const juce::Array<juce::File>& chosen);

/** La cartella dell'utente per un formato (~/.vst3, ~/.clap...); puo' non esistere ancora. */
juce::File getUserFolder (const juce::String& format);

/** Dove finisce ogni plugin. Di norma getUserFolder; i test ne usano una loro. */
using FolderFor = std::function<juce::File (const juce::String& format)>;

/** Dove andrebbe copiato, o un file non valido se sta gia' dove il formato lo cerca. */
juce::File getDestination (const Candidate&, juce::AudioPluginFormatManager&, const FolderFor& = getUserFolder);

/** Copia file o bundle, sostituendo quello che c'e'. La copia nasce accanto con un altro nome
    e prende il posto solo quando e' completa: se fallisce, il plugin di prima resta. */
juce::Result copyInto (const juce::File& source, const juce::File& destination);

struct Report
{
    juce::StringArray added;    ///< nomi dei plugin
    juce::StringArray problems;
    bool cancelled = false;
};

/** Avanzamento da 0 a 1 e nome del file; chiamata sul thread di chi lavora. */
using Progress = std::function<void (double, const juce::String&)>;

/** Copia i plugin e li mette in lista. Se uno era nella lista di esclusione, ci riprova. */
Report add (const std::vector<Candidate>&, juce::KnownPluginList&, juce::AudioPluginFormatManager&,
            const Progress& = {}, const FolderFor& = getUserFolder);

/** Cerca i plugin nuovi o aggiornati di tutti i formati, nelle cartelle dove si installano. */
Report searchInstalled (juce::KnownPluginList&, juce::AudioPluginFormatManager&, const Progress& = {});

} // namespace sonora::plugininstall
