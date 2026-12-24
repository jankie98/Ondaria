/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "PluginInstall.h"

#include <filesystem>

namespace sonora::plugininstall
{

namespace
{
    namespace fs = std::filesystem;

    constexpr const char* vst3 = "VST3";
    constexpr const char* clap = "CLAP";
    constexpr const char* lv2 = "LV2";
    constexpr const char* ladspa = "LADSPA";

    // Abbastanza per un archivio estratto, senza percorrere mezzo disco
    constexpr int maxFolderDepth = 6;

    fs::path toPath (const juce::File& f)
    {
       #if JUCE_WINDOWS
        return fs::path (f.getFullPathName().toWideCharPointer());
       #else
        return fs::path (f.getFullPathName().toStdString());
       #endif
    }

    bool shouldStop()
    {
        auto* job = juce::ThreadPoolJob::getCurrentThreadPoolJob();
        return job != nullptr && job->shouldExit();
    }

    bool isBundle (const juce::File& f)
    {
        return f.isDirectory() && f.hasFileExtension ("vst3;lv2;clap");
    }

    /** Libreria per questo sistema e questo processore? */
    bool isNativeBinary (const juce::File& f)
    {
        juce::FileInputStream in (f);
        juce::uint8 h[20] {};

        if (! in.openedOk() || in.read (h, sizeof (h)) != (int) sizeof (h))
            return false;

       #if JUCE_WINDOWS
        return h[0] == 'M' && h[1] == 'Z';
       #elif JUCE_LINUX
        // Intestazione ELF: byte 4 = 64 bit, byte 18 = processore
        if (h[0] != 0x7f || h[1] != 'E' || h[2] != 'L' || h[3] != 'F')
            return false;

        #if JUCE_INTEL && JUCE_64BIT
         return h[4] == 2 && h[18] == 0x3e;
        #elif JUCE_ARM && JUCE_64BIT
         return h[4] == 2 && h[18] == 0xb7;
        #else
         return true;
        #endif
       #else
        return true;
       #endif
    }

    bool containsNativeBinary (const juce::File& bundle, const juce::String& pattern)
    {
        for (const auto& entry : juce::RangedDirectoryIterator (bundle, true, pattern, juce::File::findFiles))
            if (isNativeBinary (entry.getFile()))
                return true;

        return false;
    }

    bool containsText (const juce::File& f, const char* text)
    {
        juce::MemoryBlock data;

        if (f.getSize() > 256 * 1024 * 1024 || ! f.loadFileAsData (data))
            return false;

        const std::string_view all (static_cast<const char*> (data.getData()), data.getSize());
        return all.find (text) != std::string_view::npos;
    }

    juce::String wrongSystem (const juce::File& f)
    {
       #if JUCE_WINDOWS
        const juce::String system ("Windows");
       #elif JUCE_MAC
        const juce::String system ("macOS");
       #else
        const juce::String system ("Linux");
       #endif

        return juce::String::fromUTF8 ("%1 non \xc3\xa8 per %2 su questo processore: serve un'altra versione.")
                 .replace ("%1", f.getFileName()).replace ("%2", system);
    }

    struct Finder
    {
        Found result;

        void addPlugin (const juce::File& f, const char* format)
        {
            for (auto& p : result.plugins)
                if (p.format == format && p.source.getFileName() == f.getFileName())
                    return;     // finirebbero uno sopra l'altro: vale il primo

            result.plugins.push_back ({ f, format });
        }

        /** Vero se f e' un plugin, anche se non va bene per questo sistema. */
        bool inspectPlugin (const juce::File& f, bool chosenByUser)
        {
            if (f.hasFileExtension ("vst3"))
            {
               #if JUCE_WINDOWS
                const bool ok = f.isDirectory() ? containsNativeBinary (f, "*.vst3") : isNativeBinary (f);
               #elif JUCE_MAC
                const bool ok = f.isDirectory();
               #else
                const bool ok = f.isDirectory() && containsNativeBinary (f, "*.so");
               #endif

                if (ok)   addPlugin (f, vst3);
                else      result.problems.add (wrongSystem (f));

                return true;
            }

            if (f.hasFileExtension ("clap"))
            {
               #if JUCE_MAC
                const bool ok = f.isDirectory();
               #else
                const bool ok = ! f.isDirectory() && isNativeBinary (f);
               #endif

                if (ok)   addPlugin (f, clap);
                else      result.problems.add (wrongSystem (f));

                return true;
            }

            if (f.isDirectory() && f.hasFileExtension ("lv2"))
            {
               #if JUCE_WINDOWS
                const char* pattern = "*.dll";
               #elif JUCE_MAC
                const char* pattern = "*.dylib";
               #else
                const char* pattern = "*.so";
               #endif

                if (! f.getChildFile ("manifest.ttl").existsAsFile())
                    result.problems.add (f.getFileName() + " non sembra un plugin LV2 completo: manca manifest.ttl.");
                else if (containsNativeBinary (f, pattern))
                    addPlugin (f, lv2);
                else
                    result.problems.add (wrongSystem (f));

                return true;
            }

           #if JUCE_LINUX
            if (f.hasFileExtension ("so") && f.existsAsFile())
            {
                if (containsText (f, "ladspa_descriptor"))
                {
                    if (isNativeBinary (f))   addPlugin (f, ladspa);
                    else                      result.problems.add (wrongSystem (f));

                    return true;
                }

                if (containsText (f, "VSTPluginMain"))
                {
                    result.problems.add (juce::String::fromUTF8 ("%1 \xc3\xa8 un VST2, che non si pu\xc3\xb2 aggiungere: cerca la versione VST3, CLAP o LV2.")
                                           .replace ("%1", f.getFileName()));
                    return true;
                }
            }
           #endif

            if (chosenByUser && f.existsAsFile())
            {
                if (f.hasFileExtension ("zip;gz;xz;bz2;zst;tar;tgz;7z;rar;deb;rpm"))
                    result.problems.add (juce::String::fromUTF8 ("%1 \xc3\xa8 un archivio: estrailo, poi scegli la cartella estratta.")
                                           .replace ("%1", f.getFileName()));
                else if (f.hasFileExtension ("dll;exe;msi"))
                    result.problems.add (wrongSystem (f));
                else
                    result.problems.add (juce::String::fromUTF8 ("%1 non \xc3\xa8 un plugin VST3, CLAP, LV2 o LADSPA.")
                                           .replace ("%1", f.getFileName()));

                return true;
            }

            return false;
        }

        void searchFolder (const juce::File& folder, int depth)
        {
            auto children = folder.findChildFiles (juce::File::findFilesAndDirectories, false);
            children.sort();

            for (auto& child : children)
            {
                if (shouldStop())
                    return;

                if (inspectPlugin (child, false))
                    continue;

                // I collegamenti possono chiudersi ad anello
                if (child.isDirectory() && ! child.isSymbolicLink() && depth < maxFolderDepth)
                    searchFolder (child, depth + 1);
            }
        }
    };

    /** Il bundle che contiene il file, o il file stesso. */
    juce::File enclosingBundle (const juce::File& f)
    {
        auto result = f;

        for (auto parent = f.getParentDirectory(); parent != parent.getParentDirectory(); parent = parent.getParentDirectory())
            if (isBundle (parent))
                result = parent;

        return result;
    }

    juce::AudioPluginFormat* findFormat (juce::AudioPluginFormatManager& manager, const juce::String& name)
    {
        for (auto* f : manager.getFormats())
            if (f->getName() == name)
                return f;

        return nullptr;
    }

    /** Chiama f; per i formati analizzati dentro la DAW (LV2) con il thread dei messaggi fermo,
        perche' la loro lista e' la stessa che si usa per caricare i plugin. */
    bool callSafely (juce::AudioPluginFormat& format, const std::function<void()>& f)
    {
        if (! format.isTrivialToScan())
        {
            f();
            return true;
        }

        const juce::MessageManagerLock lock (juce::ThreadPoolJob::getCurrentThreadPoolJob());

        if (! lock.lockWasGained())
            return false;

        f();
        return true;
    }

    void scan (juce::KnownPluginList& list, juce::AudioPluginFormat& format, const juce::String& file, Report& report)
    {
        juce::StringArray before;

        for (auto& t : list.getTypes())
            before.add (t.createIdentifierString());

        const bool wasExcluded = list.getBlacklistedFiles().contains (file);
        juce::OwnedArray<juce::PluginDescription> types;

        if (! callSafely (format, [&] { list.scanAndAddFile (file, true, types, format); }) || shouldStop())
        {
            report.cancelled = true;
            return;
        }

        for (auto* t : types)
            if (! before.contains (t->createIdentifierString()))
                report.added.addIfNotAlreadyThere (t->name);

        const auto name = juce::File::createFileWithoutCheckingPath (file).getFileName();

        if (list.getBlacklistedFiles().contains (file))
        {
            if (! wasExcluded)
                report.problems.add (juce::String::fromUTF8 ("%1 si \xc3\xa8 bloccato durante l'analisi: Ondaria lo tiene escluso.").replace ("%1", name));
        }
        else if (types.isEmpty())
        {
            report.problems.add (name + " non si carica: forse manca una libreria di sistema.");
        }
    }
}

//==============================================================================
Found find (const juce::Array<juce::File>& chosen)
{
    Finder finder;

    for (auto& c : chosen)
    {
        const auto f = enclosingBundle (c);

        if (finder.inspectPlugin (f, true))
            continue;

        const auto pluginsBefore = finder.result.plugins.size();
        const auto problemsBefore = finder.result.problems.size();

        if (f.isDirectory())
            finder.searchFolder (f, 0);

        if (finder.result.plugins.size() == pluginsBefore && finder.result.problems.size() == problemsBefore)
            finder.result.problems.add ("Nessun plugin trovato in " + f.getFileName() + ".");
    }

    return finder.result;
}

juce::File getUserFolder (const juce::String& format)
{
   #if JUCE_WINDOWS
    if (format == lv2)
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("LV2");

    return juce::File::getSpecialLocation (juce::File::windowsLocalAppData).getChildFile ("Programs\\Common").getChildFile (format);
   #elif JUCE_MAC
    return juce::File ("~/Library/Audio/Plug-Ins").getChildFile (format);
   #else
    return juce::File ("~").getChildFile ("." + format.toLowerCase());
   #endif
}

juce::File getDestination (const Candidate& c, juce::AudioPluginFormatManager& manager, const FolderFor& folderFor)
{
    if (auto* format = findFormat (manager, c.format))
        if (format->getDefaultLocationsToSearch().isFileInPath (c.source, true))
            return {};

    const auto folder = folderFor (c.format);

    if (c.source.isAChildOf (folder))
        return {};

    return folder.getChildFile (c.source.getFileName());
}

juce::Result copyInto (const juce::File& source, const juce::File& destination)
{
    const auto folder = destination.getParentDirectory();

    if (auto r = folder.createDirectory(); r.failed())
        return r;

    // Senza estensione: una scansione nel frattempo non li prende per plugin
    const auto id = juce::Uuid().toString();
    const auto fresh = folder.getChildFile (".ondaria-nuovo-" + id), old = folder.getChildFile (".ondaria-vecchio-" + id);

    std::error_code error, ignored;

    // Con std::filesystem restano i permessi e i collegamenti interni ai bundle
    const auto realSource = fs::canonical (toPath (source), error);

    if (! error)
        fs::copy (realSource, toPath (fresh), fs::copy_options::recursive | fs::copy_options::copy_symlinks, error);

    const bool replacing = destination.exists();

    if (! error && replacing)
        fs::rename (toPath (destination), toPath (old), error);

    if (! error)
    {
        fs::rename (toPath (fresh), toPath (destination), error);

        if (error && replacing)
            fs::rename (toPath (old), toPath (destination), ignored);
    }

    fs::remove_all (toPath (fresh), ignored);

    if (error)
        return juce::Result::fail (juce::String::fromUTF8 (error.message().c_str()));

    // Su Windows un plugin in uso non si cancella: resta li', nascosto alla scansione
    if (replacing)
        fs::remove_all (toPath (old), ignored);

    return juce::Result::ok();
}

Report add (const std::vector<Candidate>& plugins, juce::KnownPluginList& list, juce::AudioPluginFormatManager& manager,
            const Progress& progress, const FolderFor& folderFor)
{
    Report report;
    int done = 0;

    for (auto& c : plugins)
    {
        if (shouldStop())
            report.cancelled = true;

        if (report.cancelled)
            break;

        const auto name = c.source.getFileName();

        if (progress)
            progress ((double) done++ / (double) plugins.size(), name);

        auto* format = findFormat (manager, c.format);

        if (format == nullptr)
        {
            report.problems.add (name + ": questa versione di Ondaria non carica i plugin " + c.format + ".");
            continue;
        }

        auto file = c.source;

        if (const auto destination = getDestination (c, manager, folderFor); destination != juce::File())
        {
            if (auto r = copyInto (c.source, destination); r.failed())
            {
                report.problems.add (name + ": copia non riuscita in " + destination.getParentDirectory().getFullPathName()
                                       + " (" + r.getErrorMessage() + ").");
                continue;
            }

            file = destination;
        }

        // Aggiungerlo di nuovo vuol dire riprovarci, e togliere quello che c'era nel file di prima
        const auto path = file.getFullPathName();
        list.removeFromBlacklist (path);

        for (auto& t : list.getTypes())
            if (t.fileOrIdentifier == path)
                list.removeType (t);

        const auto addedBefore = report.added.size();
        const auto problemsBefore = report.problems.size();
        scan (list, *format, path, report);

        // Gli LV2 in lista si chiamano con il loro URI: uno gia' presente non risulta nuovo
        if (! report.cancelled && report.added.size() == addedBefore && report.problems.size() == problemsBefore)
            report.added.addIfNotAlreadyThere (file.getFileNameWithoutExtension());
    }

    list.scanFinished();
    return report;
}

Report searchInstalled (juce::KnownPluginList& list, juce::AudioPluginFormatManager& manager, const Progress& progress)
{
    Report report;
    std::vector<std::pair<juce::AudioPluginFormat*, juce::String>> files;

    for (auto* format : manager.getFormats())
    {
        if (! format->canScanForPlugins())
            continue;

        juce::StringArray found;

        if (! callSafely (*format, [&] { found = format->searchPathsForPlugins (format->getDefaultLocationsToSearch(), true, true); })
             || shouldStop())
        {
            report.cancelled = true;
            return report;
        }

        found.removeDuplicates (false);

        for (auto& f : found)
            files.emplace_back (format, f);
    }

    for (size_t i = 0; i < files.size() && ! report.cancelled; ++i)
    {
        auto& [format, file] = files[i];

        if (progress)
            progress ((double) i / (double) files.size(), juce::File::createFileWithoutCheckingPath (file).getFileName());

        scan (list, *format, file, report);
    }

    list.scanFinished();
    return report;
}

} // namespace sonora::plugininstall
