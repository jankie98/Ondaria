/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <string>

namespace sonora::dsp
{

/** Cosa dice di se' un file .nam. I campi mancanti restano vuoti: sono tutti facoltativi. */
struct NamInfo
{
    std::string name, author, make, model;
    std::string gear;                       ///< "amp", "amp_cab", "pedal"... come lo scrive chi addestra il modello
    std::string tone;                       ///< "clean", "crunch", "hi_gain"...
    std::optional<double> loudness;         ///< dB

    static bool includesCabinet (const std::string& gear)   { return gear == "amp_cab" || gear == "amp_pedal_cab"; }
    static bool needsCabinet (const std::string& gear)      { return gear == "amp" || gear == "pedal_amp" || gear == "preamp"; }
    static bool isPedal (const std::string& gear)           { return gear == "pedal"; }
};

/** Modello di Neural Amp Modeler, con il motore di NeuralAmpModelerCore.

    Lavora in mono alla frequenza con cui e' stato addestrato (quasi sempre 48 kHz): se il
    progetto ne usa un'altra, si ricampiona in entrata e in uscita e nasce un po' di ritardo.
    Tutto tranne process alloca memoria e va chiamato fuori dal thread audio.
*/
class NamModel
{
public:
    /** Legge un file .nam gia' in memoria. nullptr se non va bene, col motivo in error. */
    static std::unique_ptr<NamModel> load (const void* data, size_t size, std::string& error);

    /** Solo le informazioni, senza costruire il modello. */
    static std::optional<NamInfo> readInfo (const void* data, size_t size);

    ~NamModel();

    const NamInfo& getInfo() const          { return info; }
    double getModelRate() const;

    void prepare (double sampleRate, int maxBlockSize);
    int getLatencySamples() const;

    /** Thread audio. Blocchi piu' lunghi di maxBlockSize passano a pezzi. */
    void process (float* samples, int numSamples);

private:
    struct Engine;
    explicit NamModel (std::unique_ptr<Engine>);

    std::unique_ptr<Engine> engine;
    NamInfo info;
};

} // namespace sonora::dsp
