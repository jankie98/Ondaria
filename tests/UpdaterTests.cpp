/*
    Sonora - test dell'aggiornamento di Ondaria, senza rete.

    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include <juce_cryptography/juce_cryptography.h>

#include "session/Updater.h"

namespace
{

namespace updater = sonora::updater;

struct UpdaterTests final : public juce::UnitTest
{
    UpdaterTests() : UnitTest ("Aggiornamento", "Sonora") {}

   #if JUCE_WINDOWS
    const juce::String package { "Ondaria-windows-x64.zip" }, program { "Ondaria.exe" }, scanner { "ondaria-plugin-scanner.exe" };
   #else
    const juce::String package { "Ondaria-linux-x64.tar.gz" }, program { "Ondaria" }, scanner { "ondaria-plugin-scanner" };
   #endif

    juce::File root;

    juce::File write (const juce::File& f, const juce::String& text)
    {
        expect (f.create().wasOk() && f.replaceWithText (text));
        return f;
    }

    /** Un pacchetto come quelli della CI, con dentro file di testo. */
    juce::File makePackage (const juce::String& text, bool withScanner = true)
    {
        const auto folder = root.getChildFile ("pacchetto");
        folder.deleteRecursively();
        write (folder.getChildFile ("Ondaria/" + program), text);
        write (folder.getChildFile ("Ondaria/ondaria.svg"), text);

        if (withScanner)
            write (folder.getChildFile ("Ondaria/" + scanner), text);

        const auto file = root.getChildFile (package);
        file.deleteFile();

       #if JUCE_WINDOWS
        juce::ZipFile::Builder zip;

        for (auto& f : folder.getChildFile ("Ondaria").findChildFiles (juce::File::findFiles, false))
            zip.addFile (f, 9, "Ondaria/" + f.getFileName());

        juce::FileOutputStream out (file);
        expect (zip.writeToStream (out, nullptr));
       #else
        juce::ChildProcess tar;
        expect (tar.start (juce::StringArray { "tar", "-czf", file.getFullPathName(), "-C", folder.getFullPathName(), "Ondaria" }));
        expect (tar.waitForProcessToFinish (10000) && tar.getExitCode() == 0);
       #endif

        return file;
    }

    updater::Release releaseOf (const juce::File& file, const juce::String& version)
    {
        updater::Release r;
        r.version = updater::Version::parse (version);
        r.fileName = file.getFileName();
        r.size = file.getSize();
        r.sha256 = juce::SHA256 (file).toHexString();
        return r;
    }

    void runTest() override
    {
        const juce::TemporaryFile temp;
        root = temp.getFile();
        root.createDirectory();

        const updater::Check good = [] (const juce::File&) { return true; }, bad = [] (const juce::File&) { return false; };

        beginTest ("Versioni");
        {
            const auto v = updater::Version::parse ("52131649879-591c5a2");
            expect (v.isValid());
            expectEquals (v.build, (juce::int64) 52131649879);
            expectEquals (v.toString(), juce::String ("52131649879-591c5a2"));

            for (auto wrong : { "", "591c5a2", "12-", "-591c5a2", "12-591c5a", "12-../../x", "1x-591c5a2" })
                expect (! updater::Version::parse (wrong).isValid(), wrong);
        }

        beginTest ("La risposta di GitHub");
        {
            const auto answer = [this] (const juce::String& tag, const juce::String& name, const juce::String& url, const juce::String& digest)
            {
                return "{\"tag_name\":\"" + tag + "\",\"assets\":[{\"name\":\"altro.txt\"},{\"name\":\"" + name
                         + "\",\"size\":10,\"browser_download_url\":\"" + url + "\",\"digest\":\"" + digest + "\"}]}";
            };

            const auto digest = "sha256:" + juce::String::repeatedString ("ab", 32);
            const juce::String tag ("build-12-591c5a2"), url ("https://github.com/x");
            const auto r = updater::readRelease (answer (tag, package, url, digest));
            expect (r.has_value());

            if (r)
            {
                expectEquals (r->version.toString(), juce::String ("12-591c5a2"));
                expectEquals (r->url, url);
            }

            expect (! updater::readRelease (answer ("v1.0", package, url, digest)));
            expect (! updater::readRelease (answer (tag, "Ondaria-mac.zip", url, digest)));
            expect (! updater::readRelease (answer (tag, package, "http://github.com/x", digest)), "Solo HTTPS");
            expect (! updater::readRelease (answer (tag, package, url, "")), "Senza impronta non si installa");
            expect (! updater::readRelease ("non e' JSON"));
        }

        beginTest ("Cartella semplice: i file si sostituiscono, quelli vecchi si tolgono dopo");
        {
            const auto folder = root.getChildFile ("Con spazi");
            write (folder.getChildFile (program), "vecchio");
            write (folder.getChildFile (scanner), "vecchio");
            write (folder.getChildFile ("mio.txt"), "mio");

            const auto place = updater::findPlace (folder.getChildFile (program));
            expect (place.root == juce::File() && place.canWrite());

            const auto file = makePackage ("nuovo");
            auto release = releaseOf (file, "12-591c5a2");

            expect (updater::install (file, release, place, bad).failed());
            expectEquals (place.getProgram().loadFileAsString(), juce::String ("vecchio"));

            const auto installed = updater::install (file, release, place, good);
            expect (installed.wasOk(), installed.getErrorMessage());
            expectEquals (place.getProgram().loadFileAsString(), juce::String ("nuovo"));
            expectEquals (folder.getChildFile (scanner).loadFileAsString(), juce::String ("nuovo"));
            expectEquals (folder.getChildFile ("mio.txt").loadFileAsString(), juce::String ("mio"));

            updater::removeLeftovers (place);
            expectEquals (folder.getNumberOfChildFiles (juce::File::findFilesAndDirectories), 4);

            release.sha256 = juce::String::repeatedString ("0", 64);
            expect (updater::install (file, release, place, good).failed(), "Un file danneggiato non si installa");

            const auto partial = makePackage ("a meta'", false);
            expect (updater::install (partial, releaseOf (partial, "13-591c5a2"), place, good).failed(), "Manca lo scanner");
            expectEquals (place.getProgram().loadFileAsString(), juce::String ("nuovo"));
        }

        beginTest ("Se un file non si sostituisce, tornano tutti quelli di prima");
        {
            const auto folder = root.getChildFile ("Bloccata");

            for (auto& name : { program, scanner, juce::String ("ondaria.svg") })
                write (folder.getChildFile (name), "vecchio");

            // Una cartella piena al posto della copia vecchia: lo spostamento fallisce
            write (folder.getChildFile (scanner + ".vecchio/dentro.txt"), "x");

            const auto file = makePackage ("nuovo");
            expect (updater::install (file, releaseOf (file, "12-591c5a2"), updater::findPlace (folder.getChildFile (program)), good).failed());

            for (auto& name : { program, scanner, juce::String ("ondaria.svg") })
                expectEquals (folder.getChildFile (name).loadFileAsString(), juce::String ("vecchio"), name);
        }

       #if JUCE_LINUX
        beginTest ("Una cartella per versione: cambia il collegamento, ne restano tre");
        {
            const auto base = root.getChildFile ("ondaria-app");

            for (auto v : { "7-aaaaaaa", "8-aaaaaaa", "9-aaaaaaa", "10-aaaaaaa" })
                write (base.getChildFile ("versioni").getChildFile (v).getChildFile (program), v);

            const auto link = base.getChildFile ("attuale");
            expect (juce::File::createSymbolicLink (link, "versioni/8-aaaaaaa", true));

            const auto place = updater::findPlace (link.getChildFile (program));
            expect (place.root == base);
            expectEquals (place.folder.getFileName(), juce::String ("8-aaaaaaa"));

            const auto file = makePackage ("nuovo");
            expect (updater::install (file, releaseOf (file, "12-591c5a2"), place, good).wasOk());
            expectEquals (place.getProgram().loadFileAsString(), juce::String ("nuovo"));
            expectEquals (link.getNativeLinkedTarget(), juce::String ("versioni/12-591c5a2"));

            // Le tre piu' recenti, e quella ancora aperta
            const auto left = base.getChildFile ("versioni");
            expect (! left.getChildFile ("7-aaaaaaa").exists());
            expect (left.getChildFile ("8-aaaaaaa").exists() && left.getChildFile ("9-aaaaaaa").exists() && left.getChildFile ("10-aaaaaaa").exists());
            expectEquals (base.getNumberOfChildFiles (juce::File::findFilesAndDirectories), 2);
        }
       #endif

        root.deleteRecursively();
    }
};

static UpdaterTests updaterTests;

} // namespace
