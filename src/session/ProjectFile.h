/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

/** Apertura e salvataggio del file di progetto. Ogni operazione dice se e' riuscita:
    chi la chiama non deve proseguire (cambiare progetto, uscire) dopo un errore.

    Un file che non si legge non viene mai sostituito da un progetto vuoto: potrebbe
    essere recuperabile.
*/
namespace sonora::projectfile
{

inline constexpr const char* extension = ".tracktionedit";

/** Il progetto aperto, oppure il motivo per cui non si apre. */
struct Opened
{
    std::unique_ptr<tracktion::Edit> edit;
    juce::String error;
};

/** Apre un progetto esistente. Non modifica il file, nemmeno se e' rovinato. */
Opened open (tracktion::Engine&, const juce::File&);

/** Un progetto nuovo con quattro tracce, che si salvera' in quel file. Non scrive niente. */
std::unique_ptr<tracktion::Edit> create (tracktion::Engine&, const juce::File&);

/** Apre "name" nella cartella, o lo crea se non c'e'. Se il file non si legge lo lascia
    dov'e' e passa a "name (2)", "name (3)"... I file saltati finiscono in unreadable. */
std::unique_ptr<tracktion::Edit> openOrCreate (tracktion::Engine&, const juce::File& folder, const juce::String& name,
                                               juce::Array<juce::File>& unreadable);

/** Ci sono modifiche da salvare? Conta anche quelle appena fatte, che il motore
    segnala in ritardo. */
bool isModified (tracktion::Edit&);

/** Salva nel file del progetto. Il file vecchio viene sostituito in un colpo solo, quando
    quello nuovo e' gia' completo sul disco: se qualcosa va storto resta com'era, e il
    progetto risulta ancora modificato. */
juce::Result save (tracktion::Edit&);

/** Scrive il progetto in un altro file, con le stesse garanzie. L'Edit resta legato al
    suo file: per lavorare sulla copia bisogna aprirla. */
juce::Result saveCopy (tracktion::Edit&, const juce::File&);

//==============================================================================
/** Una versione precedente, messa da parte da un salvataggio. */
struct Backup
{
    juce::File file;
    juce::Time time;    ///< quando quella versione era stata salvata
};

/** Prima di sostituire un progetto, save e saveCopy ne mettono da parte la versione vecchia
    nella cartella "Backup" accanto al file. Ne restano maxBackups, distanti almeno
    minBackupMinutes, cosi' tanti Ctrl+S di fila non cancellano la storia.
    Se la copia non riesce si salva lo stesso. */
inline constexpr int maxBackups = 20;
inline constexpr int minBackupMinutes = 5;

/** Le versioni precedenti di un progetto, dalla piu' recente. */
juce::Array<Backup> getBackups (const juce::File& project);

/** Riporta una versione precedente accanto al progetto, con un altro nome (cosi' ritrova i
    suoi file audio). Ne' il progetto ne' la copia vengono toccati. */
juce::Result restoreBackup (const juce::File& project, const Backup&, juce::File& restored);

} // namespace sonora::projectfile
