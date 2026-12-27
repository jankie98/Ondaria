/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <juce_core/juce_core.h>

namespace sonora
{

/** JUCE carica libcurl quando serve, ma se non c'e' si ferma il programma: si guarda prima. */
inline bool canUseHttps()
{
   #if JUCE_LINUX || JUCE_BSD
    static const bool found = []
    {
        juce::DynamicLibrary library;

        for (auto name : { "libcurl.so", "libcurl.so.4", "libcurl.so.3", "libcurl-gnutls.so.4", "libcurl-gnutls.so.3" })
            if (library.open (name))
                return true;

        return false;
    }();
    return found;
   #else
    return true;
   #endif
}

} // namespace sonora
