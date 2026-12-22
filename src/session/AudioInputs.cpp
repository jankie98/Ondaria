/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "AudioInputs.h"

namespace te = tracktion;

namespace sonora::recording
{

void describeAudioDevice (std::vector<te::WaveDeviceDescription>& list, int numChannels, bool isInput)
{
    // Il nome lo mette il motore, partendo da quello dei canali
    auto add = [&list] (int first, int count)
    {
        list.push_back (te::WaveDeviceDescription::withNumChannels ({}, (uint32_t) first, (uint32_t) count, true));
    };

    for (int first = 0; first < numChannels; first += 2)
    {
        const int count = std::min (2, numChannels - first);
        add (first, count);

        if (isInput && count == 2)
        {
            add (first, 1);
            add (first + 1, 1);
        }
    }
}

void AudioInputBehaviour::describeWaveDevices (std::vector<te::WaveDeviceDescription>& list, juce::AudioIODevice& device, bool isInput)
{
    describeAudioDevice (list, (isInput ? device.getInputChannelNames() : device.getOutputChannelNames()).size(), isInput);
}

} // namespace sonora::recording
