/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "Device.h"
#include "dsp/Looper.h"

namespace sonora::devices
{

/** Il looper della chitarra: registra quello che gli passa dentro e ci suona sopra il loop.

    Gli strati finiti stanno nel progetto, ognuno con il suo file audio in "Loop" accanto al
    progetto: si salvano, si riaprono e si annullano come il resto. Quello che si sta registrando
    ancora no, e si perde chiudendo. Mentre il motore calcola un file (esportazione, congelamento)
    il looper lascia passare il suono e tace.

    Tutto dal thread dei messaggi: i comandi arrivano al thread audio in coda, senza lock. */
class LooperDevice final : public Device
{
public:
    explicit LooperDevice (tracktion::PluginCreationInfo);
    ~LooperDevice() override;

    static const char* xmlTypeName;

    using State = dsp::Looper::State;
    using Begin = dsp::Looper::Begin;
    static constexpr int maxLayers = dsp::Looper::maxLayers;

    juce::String getName() const override               { return "Looper"; }
    juce::String getPluginType() override               { return xmlTypeName; }
    void initialise (const tracktion::PluginInitialisationInfo&) override;
    void flushPluginStateToValueTree() override;        ///< aspetta che i file degli strati siano scritti
    bool producesAudioWhenNoAudioInput() override       { return true; }
    bool canBeAddedToRack() override                    { return false; }
    bool canBeAddedToClip() override                    { return false; }
    bool canBeMoved() override                          { return false; }

    //==============================================================================
    struct Status
    {
        State state = State::empty;
        int64_t position = 0, length = 0;       ///< campioni; durante il primo giro libero length e' zero
        double beats = 0.0;                     ///< quanto dura in battiti, zero se non segue il tempo
        double sampleRate = 44100.0;
    };

    Status getStatus() const;

    struct LayerInfo
    {
        std::shared_ptr<const dsp::Looper::Layer> audio;
        bool muted = false;
        bool recording = false;
    };

    /** Gli strati, dal primo registrato, compreso quello in corso. */
    std::vector<LayerInfo> getLayers() const;

    /** Vero se c'e' un loop finito. */
    bool hasLoop() const;

    //==============================================================================
    /** Il pulsante unico: registra, chiudi, aggiungi uno strato, fatto, riparti. Se serve fa
        partire il brano. */
    juce::Result press();
    void stop();

    /** Toglie l'ultimo strato, anche mentre si registra. Annulla lo riporta. */
    void removeLast();
    /** Svuota tutto. Non si chiama clear: quello di Device lo chiama il motore, dal thread audio. */
    void removeAll();
    void setMuted (int layer, bool);

    /** Un pedale solo per tutto. Un colpo vale press, e agisce subito. Due colpi fermano. Tenuto giu'
        toglie l'ultimo strato, o svuota se il loop e' fermo. Quello che il primo colpo aveva
        cominciato si annulla. La pressione lunga vale solo per i pedali che dicono anche quando
        si alzano. */
    juce::Result pedal (bool down);

    static constexpr int doubleTapMs = 350, holdMs = 600;

    //==============================================================================
    /** Quante battute dura il primo giro; zero = finche' non lo si chiude. */
    int getBars() const                         { return bars; }
    void setBars (int);

    /** Quando parte il primo giro. onBar fa partire il brano se e' fermo. */
    Begin getBegin() const;
    void setBegin (Begin);

    /** Chiuso il primo giro, si continua subito ad aggiungere. */
    bool keepsAdding() const                    { return adding; }
    void setKeepsAdding (bool);

    /** Un loop libero, in un progetto ancora senza clip, da' il suo tempo al progetto. */
    bool givesTempo() const                     { return tempo; }
    void setGivesTempo (bool);

    DeviceParameter& level;

    //==============================================================================
    /** Scrive in un file un giro degli strati che si sentono, al volume del loop. */
    juce::Result writeLoop (const juce::File&) const;

    /** Quello che e' andato storto dall'ultima volta, per dirlo a chi suona (vuoto se niente). */
    juce::String takeProblem();

    /** Cio' che il timer fa da solo: raccoglie gli strati finiti. Per i test. */
    void update();

private:
    struct Impl;

    void prepareBlock (const tracktion::PluginRenderContext&) override;
    void process (float*, float*, int) override;

    juce::CachedValue<int> bars, begin;
    juce::CachedValue<bool> adding, tempo;
    std::unique_ptr<Impl> impl;
};

} // namespace sonora::devices
