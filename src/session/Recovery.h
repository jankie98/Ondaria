/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

/** Recupero del lavoro non salvato. Mentre si lavora, le modifiche finiscono ogni tanto
    in un file a parte, fuori dalla cartella del progetto: il file del progetto cambia
    solo quando lo si salva davvero. Se Ondaria si chiude male quel file resta, e
    all'avvio successivo si puo' recuperare.
*/
namespace sonora::recovery
{

/** Dove stanno i file di recupero (accanto alle preferenze). */
juce::File getDefaultFolder (tracktion::Engine&);

/** Tiene il file di recupero di un progetto aperto. Distruggerlo NON cancella il file:
    lo fa solo clear(), quando il lavoro e' al sicuro o l'utente ha scelto di perderlo. */
class Autosaver
{
public:
    Autosaver (tracktion::Edit&, const juce::File& folder);
    ~Autosaver();

    static constexpr int intervalMs = 60000;

    /** Da chiamare spesso sul thread dei messaggi: una volta al minuto, se c'e' qualcosa
        di nuovo, fa partire la scrittura in sottofondo. */
    void tick();

    /** Come tick, ma subito. Ritorna false se non c'era niente di nuovo.
        Mentre il trasporto suona non chiede lo stato ai plugin, che potrebbe costare. */
    bool saveNow();

    /** Aspetta la scrittura in corso (per i test). */
    void waitForWrite();

    /** Il lavoro e' salvato, o scartato: toglie il file di recupero. */
    void clear();

    /** Vero una volta sola dopo la prima scrittura fallita di una serie. */
    bool takeFailure();

    juce::File getFile() const    { return file; }

private:
    tracktion::Edit& edit;
    const juce::String id;
    const juce::File file;
    juce::ThreadPool pool { juce::ThreadPoolOptions().withThreadName ("Recupero").withNumberOfThreads (1) };
    juce::Time lastChangeWritten;
    juce::uint32 lastAttempt = juce::Time::getMillisecondCounter();
    std::atomic<bool> failed { false };
    bool failureTold = false;

    JUCE_DECLARE_NON_COPYABLE (Autosaver)
};

/** Un file di recupero lasciato da una sessione finita male. */
struct Orphan
{
    juce::File file;        ///< il file di recupero
    juce::File original;    ///< il progetto a cui appartiene (puo' non essere mai stato salvato)
    juce::Time time;        ///< quando e' stato scritto
};

/** I file di recupero senza piu' un processo che li usa, dal piu' recente.
    Quelli di un'altra finestra di Ondaria ancora aperta non ci sono. */
juce::Array<Orphan> findOrphans (const juce::File& folder);

/** Ne fa un progetto "Nome (recuperato)" accanto all'originale, che non viene toccato, o in
    fallbackFolder se quella cartella non si puo' usare. Solo se riesce toglie il file di recupero. */
juce::Result restore (tracktion::Engine&, const Orphan&, const juce::File& fallbackFolder, juce::File& restored);

} // namespace sonora::recovery
