/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "Device.h"
#include "dsp/Biquad.h"
#include "dsp/NamModel.h"

namespace sonora::devices
{

/** Ampli o pedale vero, catturato in un modello di Neural Amp Modeler (file .nam).

    Come l'IR di un cabinet, il modello entra nel progetto, nei preset e nei suoni: il file di
    partenza si puo' anche buttare. Mentre si suona i modelli si preparano su un altro thread,
    e il cambio avviene abbassando e rialzando il volume per pochi millesimi.
    Il modello e' mono: un ingresso stereo si somma, e l'uscita e' uguale sui due lati.
*/
class NamDevice final : public Device,
                        private juce::Timer
{
public:
    explicit NamDevice (tracktion::PluginCreationInfo);
    ~NamDevice() override;

    static const char* xmlTypeName;

    juce::String getName() const override               { return isPedal() ? "Pedale NAM" : "Ampli NAM"; }
    juce::String getPluginType() override               { return xmlTypeName; }
    void initialise (const tracktion::PluginInitialisationInfo&) override;
    double getLatencySeconds() override;

    /** Mette nel device un file .nam, dentro la voce di annulla corrente. Se il file non va
        bene non cambia niente. source e' l'origine del file (session/Tone3000.h), gear il tipo
        se si conosce meglio di come lo dice il file. */
    juce::Result importModel (const juce::File&, const juce::String& source = {}, const juce::String& gear = {});

    /** Prende il modello di un altro device, dentro la voce di annulla corrente. */
    void copyModelFrom (const NamDevice&);

    bool hasModel() const;
    juce::String getModelName() const;                  ///< vuoto se non c'e'
    juce::String getSource() const;                     ///< l'origine data a importModel
    juce::String getAbout() const;                      ///< marca, autore: quello che il file dice

    /** Dal tipo scritto nel file: chi non lo dice non e' ne' l'uno ne' l'altro. */
    bool isPedal() const                                { return dsp::NamInfo::isPedal (getGear()); }
    bool includesCabinet() const                        { return dsp::NamInfo::includesCabinet (getGear()); }
    bool needsCabinet() const                           { return dsp::NamInfo::needsCabinet (getGear()); }

    /** Vero mentre un modello si sta preparando. */
    bool isLoading() const;

    /** Perche' il modello del progetto non suona, o vuoto. */
    juce::String getProblem() const;

    DeviceParameter &input, &bass, &mid, &treble, &level, &normalise;

private:
    struct Loaded;
    struct Mailbox;
    struct Loader;

    void process (float*, float*, int) override;
    void clear() override;
    void timerCallback() override;
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
    void loadInBackground();
    void updateTone();
    float getOutputGain() const;
    std::string getGear() const;

    std::shared_ptr<Mailbox> mailbox;                   // resta vivo finche' un caricamento e' in corso
    std::unique_ptr<juce::SharedResourcePointer<Loader>> loader;
    std::unique_ptr<Loaded> current, next;              // del thread audio, tranne in initialise
    double sampleRate = 0.0;
    int blockSize = 0;
    double knownLatency = 0.0;

    juce::SmoothedValue<float> inputGain, outputGain, fade;
    std::array<dsp::Biquad, 4> filters;                 // bassi, medi, alti e continua
    std::array<float, 3> shownTone { -1.0f, -1.0f, -1.0f };
    std::vector<float> mono;
};

} // namespace sonora::devices
