/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <juce_core/juce_core.h>

namespace sonora::updater
{

/** La voce "Aggiorna Ondaria" del menu delle applicazioni. Come si aggiorna dipende da come e'
    installata, e lo sa quella voce: qui la si cerca e la si avvia. */
inline juce::File find()
{
   #if JUCE_LINUX || JUCE_BSD
    const auto home = juce::SystemStats::getEnvironmentVariable ("XDG_DATA_HOME", {});
    auto folders = juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("XDG_DATA_DIRS", "/usr/local/share:/usr/share"), ":", {});
    folders.insert (0, home.isNotEmpty() ? home : juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile (".local/share").getFullPathName());

    for (auto& folder : folders)
        if (juce::File::isAbsolutePath (folder))
            for (auto& f : juce::File (folder).getChildFile ("applications").findChildFiles (juce::File::findFiles, false, "*.desktop"))
                if (juce::StringArray::fromLines (f.loadFileAsString()).contains ("Name=Aggiorna Ondaria"))
                    return f;
   #endif

    return {};
}

/** Il comando della voce, senza i segnaposto per i file (%u, %F...). */
inline juce::String commandOf (const juce::File& entry)
{
    juce::String command;
    bool inEntry = false;

    // Dopo [Desktop Entry] possono esserci altre azioni, con il loro Exec
    for (auto& line : juce::StringArray::fromLines (entry.loadFileAsString()))
    {
        if (line.startsWith ("["))
            inEntry = line.trim() == "[Desktop Entry]";
        else if (inEntry && line.startsWith ("Exec="))
            command = line.fromFirstOccurrenceOf ("=", false, false).trim();
    }

    juce::String result;

    for (int i = 0; i < command.length(); ++i)
    {
        if (command[i] != '%')
            result << juce::String::charToString (command[i]);
        else if (command[++i] == '%')
            result << "%";
    }

    return result.trim();
}

/** Avvia l'aggiornamento per conto suo: continua anche se Ondaria si chiude. */
inline bool start (const juce::File& entry)
{
    const auto command = commandOf (entry);

    if (command.isEmpty())
        return false;

    juce::ChildProcess shell;
    return shell.start (juce::StringArray { "/bin/sh", "-c", "setsid /bin/sh -c \"$0\" >/dev/null 2>&1 &", command }, 0)
        && shell.waitForProcessToFinish (2000);
}

} // namespace sonora::updater
