/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

namespace sonora::recording
{

/** Descrive al motore gli ingressi o le uscite di una scheda audio.

    Le uscite sono le coppie stereo di sempre. Per gli ingressi, a ogni coppia si
    aggiungono i suoi due canali da soli: una chitarra occupa un ingresso solo, e cosi'
    si sente al centro e si registra in mono. La coppia resta la prima e conserva il suo
    nome, che e' quello scritto nei progetti gia' salvati.
*/
void describeAudioDevice (std::vector<tracktion::WaveDeviceDescription>&, int numChannels, bool isInput);

/** Comportamento del motore comune all'applicazione e ai test. */
class AudioInputBehaviour : public tracktion::EngineBehaviour
{
public:
    bool isDescriptionOfWaveDevicesSupported() override   { return true; }
    void describeWaveDevices (std::vector<tracktion::WaveDeviceDescription>&, juce::AudioIODevice&, bool isInput) override;
};

} // namespace sonora::recording
