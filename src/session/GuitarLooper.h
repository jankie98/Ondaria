/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include "Capture.h"
#include "devices/LooperDevice.h"

/** Il looper di Guitar Studio nel progetto: dove sta sulla traccia della chitarra, e come un loop
    diventa una clip. */
namespace sonora::guitar
{

/** Il looper della chitarra, nullptr se non e' ancora servito. */
devices::LooperDevice* findLooper (tracktion::AudioTrack&);

/** Il looper; se manca lo mette dopo il fader, nella voce di annulla corrente. */
devices::LooperDevice* ensureLooper (tracktion::AudioTrack&);

/** Da dove prende il suono. finished: dopo tutta la catena, quindi il loop resta com'e' anche
    cambiando preset. clean: prima dei moduli, quindi il loop risuona con il preset di adesso. */
enum class LoopSource { finished, clean };

LoopSource getLoopSource (tracktion::AudioTrack&);

/** Si cambia solo a looper vuoto: un loop gia' registrato suonerebbe sbagliato. */
juce::Result setLoopSource (tracktion::AudioTrack&, LoopSource);

/** Fa del loop una clip: nel primo slot libero della Session, o nell'Arrangement dalla battuta
    della testina. Va su una traccia "Loop", oppure sulla chitarra se il loop e' il suono pulito,
    che ha bisogno dei suoi moduli. */
juce::Result saveLoop (tracktion::AudioTrack&, capture::Destination, tracktion::Clip** created = nullptr);

} // namespace sonora::guitar
