/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <juce_core/juce_core.h>

#include <optional>

/** Ondaria che si aggiorna da sola: chiede a GitHub l'ultima versione pubblicata, la scarica,
    la controlla e la mette al posto di quella installata. Vale dalla prossima apertura.

    Le versioni le pubblica la CI a ogni modifica unita in main (vedi .github/workflows/ci.yml),
    con un'etichetta "build-<numero>-<commit>". Progetti e impostazioni non si toccano.
*/
namespace sonora::updater
{

/** Una versione: numero della build, sempre crescente, e i primi sette caratteri del commit. */
struct Version
{
    juce::int64 build = 0;
    juce::String commit;

    bool isValid() const            { return build > 0; }
    juce::String toString() const   { return juce::String (build) + "-" + commit; }

    /** Legge "<numero>-<commit>"; non valida se il testo e' fatto diversamente. */
    static Version parse (const juce::String&);
};

/** La versione in esecuzione. Non valida se Ondaria e' compilata a mano. */
Version getCurrentVersion();

struct Release
{
    Version version;
    juce::String url, fileName, sha256;
    juce::int64 size = 0;
};

/** Legge la risposta di GitHub e sceglie il pacchetto di questo sistema.
    Niente se manca, o se manca l'impronta con cui controllarlo. */
std::optional<Release> readRelease (const juce::String& json);

/** Dov'e' installata Ondaria. */
struct Place
{
    juce::File folder;      ///< quella del programma
    juce::File root;        ///< se c'e', tiene "versioni/<versione>" e il collegamento "attuale"

    juce::File getProgram() const;
    bool canWrite() const;
};

Place findPlace (const juce::File& executable);

/** Dice se il programma appena scaricato funziona su questo computer. */
using Check = std::function<bool (const juce::File& program)>;

/** Installa un pacchetto gia' scaricato. Se fallisce, resta la versione di prima. */
juce::Result install (const juce::File& package, const Release&, const Place&, const Check&);

/** Toglie i file della versione di prima, che durante l'aggiornamento erano in uso. */
void removeLeftovers (const Place&);

/** Fa partire il programma dopo che questo si e' chiuso del tutto: la scheda audio,
    le porte di rete e le impostazioni devono essere libere. */
void restartAfterQuit (const juce::File& program);
void launchIfAsked();

//==============================================================================
/** Il lavoro in corso, su un suo thread. */
class Updater final : private juce::Thread
{
public:
    enum class Step { idle, searching, downloading, installing, upToDate, installed, failed };

    struct State
    {
        Step step = Step::idle;
        double progress = 0.0;      ///< del download, da 0 a 1
        Version version;            ///< quella trovata
        bool newerComing = false;   ///< c'e' una modifica piu' recente, non ancora pubblicata
        juce::String error;
    };

    Updater();
    ~Updater() override;

    /** Cerca e installa. Non fa niente se sta gia' lavorando o se ha gia' installato. */
    void start();
    void cancel();

    State getState() const;
    bool isWorking() const;
    Place getPlace() const          { return place; }

private:
    void run() override;
    void work();
    void set (State);
    int fetch (const juce::String& address, juce::OutputStream&, juce::int64 largest,
               const std::function<void (juce::int64)>& progress = {});

    const Place place;
    juce::CriticalSection lock;
    State state;
    juce::WebInputStream* stream = nullptr;
};

} // namespace sonora::updater
