/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <tracktion_engine/tracktion_engine.h>

namespace sonora::parameters
{

/** Aggiunge alla voce di annulla corrente il passaggio di un parametro da before al
    valore che ha adesso. Il motore, da solo, non registra i movimenti delle manopole.

    Si chiama a fine gesto. Piu' chiamate sullo stesso parametro nella stessa voce si
    fondono. Funziona per i device, i plugin e le macro dei rack, anche dopo averli tolti e
    rimessi con annulla.
*/
void recordChange (tracktion::AutomatableParameter&, float before);

} // namespace sonora::parameters
