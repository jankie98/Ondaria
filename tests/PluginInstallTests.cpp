/*
    Sonora - test dell'aggiunta di plugin da file e cartelle.

    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include <tracktion_engine/tracktion_engine.h>

#include "host/IsolatedPluginScanner.h"
#include "host/PluginFormats.h"
#include "session/PluginInstall.h"

namespace
{

struct PluginInstallTests final : public juce::UnitTest
{
    PluginInstallTests() : UnitTest ("Aggiungere plugin", "Sonora") {}

    void runTest() override
    {
        namespace install = sonora::plugininstall;

        const juce::File gain { SONORA_TEST_GAIN_PLUGIN }, crash { SONORA_TEST_CRASH_PLUGIN };

        const juce::TemporaryFile temp;
        const auto root = temp.getFile();
        const auto downloads = root.getChildFile ("Scaricati"), installed = root.getChildFile ("Installati");
        downloads.createDirectory();

        juce::AudioPluginFormatManager formats;
        sonora::addAllPluginFormats (formats);

        juce::KnownPluginList list;
        list.setCustomScanner (std::make_unique<sonora::IsolatedPluginScanner> (juce::File (SONORA_SCANNER_PATH), 30000));

        const install::FolderFor folderFor = [&] (const juce::String& format) { return installed.getChildFile (format); };

        // Un bundle finto con dentro una libreria vera
        auto makeBundle = [&] (const juce::String& name, const juce::String& binary)
        {
            auto bundle = downloads.getChildFile (name);
            auto file = bundle.getChildFile (binary);
            file.getParentDirectory().createDirectory();
            gain.copyFileTo (file);
            return bundle;
        };

        beginTest ("Un file CLAP si riconosce, si copia e finisce in lista");
        {
            const auto source = downloads.getChildFile ("pacchetto/plugin/" + gain.getFileName());
            source.getParentDirectory().createDirectory();
            expect (gain.copyFileTo (source));

            const auto found = install::find ({ downloads });
            expect (found.problems.isEmpty(), found.problems.joinIntoString ("\n"));
            expectEquals ((int) found.plugins.size(), 1);

            if (found.plugins.empty())
                return;

            expectEquals (found.plugins[0].format, juce::String ("CLAP"));

            const auto report = install::add (found.plugins, list, formats, {}, folderFor);
            const auto copy = installed.getChildFile ("CLAP").getChildFile (gain.getFileName());
            expect (report.problems.isEmpty(), report.problems.joinIntoString ("\n"));
            expect (report.added.contains ("Test Gain"), report.added.joinIntoString (", "));
            expect (copy.hasIdenticalContentTo (gain));
            expect (source.existsAsFile(), "L'originale resta dov'era");
            expect (list.getTypeForFile (copy.getFullPathName()) != nullptr);

            // Aggiungerlo di nuovo non lascia doppioni ne' file di passaggio
            const auto again = install::add (found.plugins, list, formats, {}, folderFor);
            expect (again.added.contains ("Test Gain"));
            expectEquals (list.getNumTypes(), 1);
            expectEquals (copy.getParentDirectory().getNumberOfChildFiles (juce::File::findFilesAndDirectories), 1);

            // Gia' al suo posto: si analizza dov'e'
            expect (install::getDestination ({ copy, "CLAP" }, formats, folderFor) == juce::File());
        }

        beginTest ("Un plugin che va in crash resta escluso e lo dice");
        {
            const auto report = install::add ({ { crash, "CLAP" } }, list, formats, {}, folderFor);
            expect (report.added.isEmpty());
            expectEquals (report.problems.size(), 1);
            expectEquals (list.getNumTypes(), 1);
        }

        beginTest ("Se la copia fallisce il plugin di prima resta");
        {
            const auto destination = installed.getChildFile ("CLAP").getChildFile (gain.getFileName());
            expect (install::copyInto (downloads.getChildFile ("non-esiste.clap"), destination).failed());
            expect (destination.hasIdenticalContentTo (gain));
        }

       #if JUCE_LINUX && JUCE_INTEL && JUCE_64BIT
        beginTest ("Da un file dentro un bundle si risale al bundle, copiato intero");
        {
            const auto bundle = makeBundle ("Finto.vst3", "Contents/x86_64-linux/Finto.so");
            const auto found = install::find ({ bundle.getChildFile ("Contents/x86_64-linux/Finto.so") });
            expectEquals ((int) found.plugins.size(), 1);

            if (! found.plugins.empty())
            {
                expect (found.plugins[0].source == bundle);
                expectEquals (found.plugins[0].format, juce::String ("VST3"));
            }

            const auto destination = installed.getChildFile ("VST3/Finto.vst3");
            expect (install::copyInto (bundle, destination).wasOk());
            expect (destination.getChildFile ("Contents/x86_64-linux/Finto.so").hasIdenticalContentTo (gain));
        }
       #endif

        beginTest ("Quello che non va bene viene spiegato");
        {
            const auto otherSystem = downloads.getChildFile ("AltroSistema.vst3");
            const auto archive = downloads.getChildFile ("pacchetto.zip"), empty = downloads.getChildFile ("vuota");
            otherSystem.replaceWithText ("non e' una libreria, ma e' lungo abbastanza");
            archive.replaceWithText ("zip");
            empty.createDirectory();

            for (auto& f : { otherSystem, archive, empty })
            {
                const auto found = install::find ({ f });
                expect (found.plugins.empty(), f.getFileName());
                expectEquals (found.problems.size(), 1);
            }

            const auto incomplete = makeBundle ("Incompleto.lv2", "plugin.so");
            expect (install::find ({ incomplete }).problems[0].contains ("manifest.ttl"));
        }

        root.deleteRecursively();
    }
};

static PluginInstallTests pluginInstallTests;

} // namespace
