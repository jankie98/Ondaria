/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "MidiInputs.h"

namespace sonora::midiinputs
{

namespace te = tracktion;

void enable (te::DeviceManager& dm, const juce::StringArray& off)
{
    for (auto& m : dm.getMidiInDevices())
    {
        const auto virtualDevice = dynamic_cast<te::VirtualMidiInputDevice*> (m.get());
        const bool repeatsOthers = virtualDevice != nullptr && virtualDevice->useAllInputs;
        m->setEnabled (! repeatsOthers && ! off.contains (m->getName()));
        m->setMonitorMode (te::InputDevice::MonitorMode::on);
    }
}

} // namespace sonora::midiinputs
