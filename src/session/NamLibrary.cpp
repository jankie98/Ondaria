/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "NamLibrary.h"
#include "Tone3000.h"
#include "dsp/NamModel.h"

#include <map>

namespace te = tracktion;

namespace sonora::namlibrary
{

namespace
{
    constexpr juce::int64 largestFile = 64 * 1024 * 1024;
    constexpr int mostFilesInArchive = 500;

    juce::String describe (const dsp::NamInfo& info)
    {
        using Info = dsp::NamInfo;

        if (Info::isPedal (info.gear))              return "Pedale";
        if (Info::includesCabinet (info.gear))      return "Ampli e cassa";
        if (info.tone == "clean")                   return "Pulito";
        if (info.tone == "crunch")                  return "Crunch";
        if (info.tone == "overdrive")               return "Overdrive";
        if (info.tone == "hi_gain")                 return "Alto gain";
        if (info.tone == "fuzz")                    return "Fuzz";
        if (Info::needsCabinet (info.gear))         return "Ampli";
        return "NAM";
    }

    std::optional<dsp::NamInfo> readInfo (const juce::File& file)
    {
        juce::MemoryBlock data;

        if (file.getSize() > largestFile || ! file.loadFileAsData (data))
            return {};

        return dsp::NamModel::readInfo (data.getData(), data.getSize());
    }
}

juce::File store (const juce::File& folder, const juce::String& name, const juce::String& extension,
                  const juce::MemoryBlock& data, const juce::String& source)
{
    if (folder.createDirectory().failed())
        return {};

    const auto legal = juce::File::createLegalFileName (name).substring (0, 110).trimCharactersAtStart (". ").trimCharactersAtEnd (". ");
    const auto stem = legal.isEmpty() ? juce::String ("Modello") : legal;

    for (int i = 1;; ++i)
    {
        const auto file = folder.getChildFile (stem + (i > 1 ? " (" + juce::String (i) + ")" : juce::String()) + extension);
        const auto sourceFile = tone3000::getSourceFile (file);

        if (! file.existsAsFile())
        {
            if (! file.replaceWithData (data.getData(), data.getSize()))
                return {};

            // Senza il nome di chi l'ha fatto un modello scaricato non si tiene
            if (source.isNotEmpty() ? sourceFile.replaceWithText (source) : (! sourceFile.existsAsFile() || sourceFile.deleteFile()))
                return file;

            file.deleteFile();
            return {};
        }

        if (juce::MemoryBlock there; (source.isEmpty() || sourceFile.loadFileAsString() == source)
                                      && file.getSize() == (juce::int64) data.getSize() && file.loadFileAsData (there) && there == data)
            return file;
    }
}

bool remove (const juce::File& file)
{
    if (! file.moveToTrash() && ! file.deleteFile())
        return false;

    tone3000::getSourceFile (file).deleteFile();
    return true;
}

juce::File getFolder (te::Engine& engine)
{
    return engine.getPropertyStorage().getAppPrefsFolder().getChildFile ("Modelli NAM");
}

std::vector<Model> getModels (te::Engine& engine)
{
    struct Known { juce::int64 size, time; std::optional<Model> model; };
    static std::map<juce::String, Known> cache;     // solo thread dei messaggi

    std::vector<Model> list;

    for (auto& f : getFolder (engine).findChildFiles (juce::File::findFiles, true, "*.nam"))
    {
        const auto size = f.getSize(), time = f.getLastModificationTime().toMilliseconds();
        auto& known = cache[f.getFullPathName()];

        if (known.size != size || known.time != time)
        {
            known = { size, time, {} };

            if (auto info = readInfo (f))
            {
                // TONE3000 sa sempre che cos'e', il file spesso no
                const auto source = tone3000::Source::fromJson (tone3000::readSource (f));

                if (const auto gear = source.getNamGear(); gear.isNotEmpty())
                    info->gear = gear.toStdString();

                known.model = Model { f, f.getFileNameWithoutExtension(), describe (*info), dsp::NamInfo::isPedal (info->gear), source.isValid() };
            }
        }

        if (known.model)
            list.push_back (*known.model);
    }

    std::sort (list.begin(), list.end(), [] (const Model& a, const Model& b) { return a.name.compareNatural (b.name) < 0; });
    return list;
}

juce::File getCabinetsFolder (te::Engine& engine)
{
    return engine.getPropertyStorage().getAppPrefsFolder().getChildFile ("Cabinet");
}

std::vector<Model> getCabinets (te::Engine& engine)
{
    std::vector<Model> list;

    for (auto& f : getCabinetsFolder (engine).findChildFiles (juce::File::findFiles, true, "*.wav;*.aif;*.aiff;*.flac"))
        list.push_back ({ f, f.getFileNameWithoutExtension(), "IR", false, tone3000::getSourceFile (f).existsAsFile() });

    std::sort (list.begin(), list.end(), [] (const Model& a, const Model& b) { return a.name.compareNatural (b.name) < 0; });
    return list;
}

ImportResult import (te::Engine& engine, const juce::Array<juce::File>& files)
{
    ImportResult result;
    const auto folder = getFolder (engine);

    if (folder.createDirectory().failed())
    {
        for (auto& f : files)
            result.rejected.add (f.getFileName());

        return result;
    }

    const auto add = [&] (const juce::String& fileName, const juce::MemoryBlock& data)
    {
        juce::File stored;

        if (dsp::NamModel::readInfo (data.getData(), data.getSize()))
            stored = store (folder, fileName.upToLastOccurrenceOf (".", false, false), ".nam", data);

        if (stored != juce::File())
            result.files.push_back (stored);
        else
            result.rejected.add (fileName);
    };

    for (auto& f : files)
    {
        if (f.hasFileExtension ("zip"))
        {
            juce::ZipFile zip (f);
            const auto before = result.files.size();

            for (int i = 0; i < juce::jmin (zip.getNumEntries(), mostFilesInArchive); ++i)
            {
                const auto* entry = zip.getEntry (i);

                if (! entry->filename.endsWithIgnoreCase (".nam") || entry->uncompressedSize > largestFile)
                    continue;

                // Del percorso dentro l'archivio serve solo il nome: non decide dove si scrive
                std::unique_ptr<juce::InputStream> stream (zip.createStreamForEntry (i));
                juce::MemoryBlock data;

                if (stream != nullptr)
                    stream->readIntoMemoryBlock (data, (juce::pointer_sized_int) largestFile);

                add (entry->filename.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false), data);
            }

            if (result.files.size() == before && result.rejected.isEmpty())
                result.rejected.add (f.getFileName());

            continue;
        }

        juce::MemoryBlock data;

        if (f.getSize() <= largestFile && f.loadFileAsData (data))
            add (f.getFileName(), data);
        else
            result.rejected.add (f.getFileName());
    }

    return result;
}

} // namespace sonora::namlibrary
