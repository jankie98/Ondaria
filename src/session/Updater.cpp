/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "Updater.h"
#include "Https.h"

#include <juce_cryptography/juce_cryptography.h>

#include <algorithm>
#include <filesystem>
#include <vector>

// Li imposta CMake: la versione solo nella CI, l'indirizzo solo per le prove
#ifndef ONDARIA_BUILD
 #define ONDARIA_BUILD ""
#endif

#ifndef ONDARIA_UPDATE_ADDRESS
 #define ONDARIA_UPDATE_ADDRESS "https://api.github.com/repos/jankie98/ondaria"
#endif

namespace sonora::updater
{

namespace
{
   #if JUCE_WINDOWS
    constexpr const char* packageName = "Ondaria-windows-x64.zip";
    constexpr const char* programs[] = { "Ondaria.exe", "ondaria-plugin-scanner.exe" };
   #else
    constexpr const char* packageName = "Ondaria-linux-x64.tar.gz";
    constexpr const char* programs[] = { "Ondaria", "ondaria-plugin-scanner" };
   #endif

    constexpr const char* tagPrefix = "build-";
    constexpr const char* oldSuffix = ".vecchio";
    constexpr const char* versionsFolder = "versioni";
    constexpr const char* currentLink = "attuale";
    constexpr int versionsToKeep = 3;
    constexpr juce::int64 largestPackage = 500 * 1024 * 1024, largestAnswer = 4 * 1024 * 1024;

    juce::String text (const char* utf8)    { return juce::String::fromUTF8 (utf8); }

    juce::File& programToLaunch()
    {
        static juce::File f;
        return f;
    }

    bool isSafe (const juce::String& address)
    {
        return address.startsWith ("https://") || ! juce::String (ONDARIA_UPDATE_ADDRESS).startsWith ("https://");
    }

    bool runs (const juce::File& program)
    {
        juce::ChildProcess p;
        return p.start (juce::StringArray { program.getFullPathName(), "--versione" }, 0)
            && p.waitForProcessToFinish (20000)
            && p.getExitCode() == 0;
    }

    /** Il pacchetto contiene una cartella "Ondaria": la estrae e la restituisce. */
    juce::File unpack (const juce::File& package, const juce::File& folder)
    {
        if (package.hasFileExtension ("zip"))
        {
            if (juce::ZipFile zip (package); zip.getNumEntries() == 0 || zip.uncompressTo (folder).failed())
                return {};
        }
        else
        {
            juce::ChildProcess tar;

            if (! tar.start (juce::StringArray { "tar", "-xzf", package.getFullPathName(), "-C", folder.getFullPathName() }, 0)
                 || ! tar.waitForProcessToFinish (120000) || tar.getExitCode() != 0)
                return {};
        }

        const auto unpacked = folder.getChildFile ("Ondaria");

        for (auto name : programs)
        {
            const auto file = unpacked.getChildFile (name);

            if (! file.existsAsFile())
                return {};

           #if ! JUCE_WINDOWS
            // Su Windows non c'e' questo permesso, e JUCE risponde sempre che non e' riuscito
            if (! file.setExecutePermission (true))
                return {};
           #endif
        }

        return unpacked;
    }

    /** Un file in uso non si puo' sovrascrivere, ma spostare si', anche su Windows. */
    bool replaceFiles (const juce::File& from, const juce::File& to)
    {
        struct Move { juce::File target, old; bool hadOld; };
        std::vector<Move> done;

        const auto undo = [&done]
        {
            for (auto it = done.rbegin(); it != done.rend(); ++it)
            {
                it->target.deleteFile();

                if (it->hadOld)
                    it->old.moveFileTo (it->target);
            }

            return false;
        };

        for (auto& file : from.findChildFiles (juce::File::findFiles, false))
        {
            const auto target = to.getChildFile (file.getFileName());
            const Move move { target, target.getSiblingFile (target.getFileName() + oldSuffix), target.exists() };

            if (move.hadOld && ! target.moveFileTo (move.old))
                return undo();

            done.push_back (move);

            if (! file.moveFileTo (target))
                return undo();
        }

        return true;
    }

   #if JUCE_LINUX || JUCE_BSD
    std::filesystem::path pathOf (const juce::File& f)      { return f.getFullPathName().toStdString(); }

    /** Il collegamento cambia in un colpo solo: c'e' sempre una versione da aprire. */
    bool activate (const juce::File& root, const juce::String& name)
    {
        const auto fresh = pathOf (root.getChildFile (".attuale.nuovo"));
        std::error_code error;
        std::filesystem::remove (fresh, error);
        std::filesystem::create_directory_symlink ((juce::String (versionsFolder) + "/" + name).toStdString(), fresh, error);

        if (! error)
            std::filesystem::rename (fresh, pathOf (root.getChildFile (currentLink)), error);

        return ! error;
    }

    void removeOldVersions (const juce::File& root, const juce::StringArray& keep)
    {
        std::vector<Version> versions;

        for (auto& f : root.getChildFile (versionsFolder).findChildFiles (juce::File::findDirectories, false))
            if (const auto v = Version::parse (f.getFileName()); v.isValid())
                versions.push_back (v);

        std::sort (versions.begin(), versions.end(), [] (auto& a, auto& b) { return a.build > b.build; });

        for (size_t i = (size_t) versionsToKeep; i < versions.size(); ++i)
            if (! keep.contains (versions[i].toString()))
                root.getChildFile (versionsFolder).getChildFile (versions[i].toString()).deleteRecursively();
    }
   #endif
}

//==============================================================================
Version Version::parse (const juce::String& s)
{
    const auto number = s.upToFirstOccurrenceOf ("-", false, false), commit = s.fromFirstOccurrenceOf ("-", false, false);

    if (number.isEmpty() || number.length() > 18 || ! number.containsOnly ("0123456789")
         || commit.length() != 7 || ! commit.containsOnly ("0123456789abcdef"))
        return {};

    return { number.getLargeIntValue(), commit };
}

Version getCurrentVersion()
{
    return Version::parse (ONDARIA_BUILD);
}

std::optional<Release> readRelease (const juce::String& json)
{
    const auto answer = juce::JSON::parse (json);
    const auto tag = answer["tag_name"].toString();

    Release r;
    r.version = Version::parse (tag.startsWith (tagPrefix) ? tag.substring (juce::String (tagPrefix).length()) : juce::String());

    if (! r.version.isValid())
        return {};

    if (auto* assets = answer["assets"].getArray())
        for (auto& a : *assets)
        {
            const auto digest = a["digest"].toString().toLowerCase();

            if (a["name"].toString() != packageName || ! digest.startsWith ("sha256:"))
                continue;

            r.fileName = packageName;
            r.url = a["browser_download_url"].toString();
            r.size = (juce::int64) a["size"];
            r.sha256 = digest.fromFirstOccurrenceOf (":", false, false);

            if (isSafe (r.url) && r.sha256.length() == 64 && r.size > 0 && r.size <= largestPackage)
                return r;
        }

    return {};
}

//==============================================================================
Place findPlace (const juce::File& executable)
{
    auto folder = executable.getParentDirectory();

    if (folder.isSymbolicLink())
        folder = folder.getLinkedTarget();

    Place p { folder, {} };
    const auto root = folder.getParentDirectory().getParentDirectory();

    if (folder.getParentDirectory().getFileName() == versionsFolder && root.getChildFile (currentLink).isSymbolicLink())
        p.root = root;

    return p;
}

juce::File Place::getProgram() const
{
    return (root != juce::File() ? root.getChildFile (currentLink) : folder).getChildFile (programs[0]);
}

bool Place::canWrite() const
{
    return (root != juce::File() ? root : folder).hasWriteAccess();
}

juce::Result install (const juce::File& package, const Release& release, const Place& place, const Check& check)
{
    if (package.getSize() != release.size || juce::SHA256 (package).toHexString() != release.sha256)
        return juce::Result::fail (text ("Il file scaricato \xc3\xa8 danneggiato: riprova"));

    // Accanto alla destinazione, cosi' alla fine basta spostarlo
    const auto staging = (place.root != juce::File() ? place.root : place.folder).getChildFile (".aggiornamento");
    staging.deleteRecursively();
    const juce::ScopeGuard tidy { [&] { staging.deleteRecursively(); } };

    if (staging.createDirectory().failed())
        return juce::Result::fail ("Non riesco a scrivere nella cartella di Ondaria");

    const auto unpacked = unpack (package, staging);

    if (unpacked == juce::File())
        return juce::Result::fail ("Non riesco ad aprire il pacchetto scaricato");

    if (! check (unpacked.getChildFile (programs[0])))
        return juce::Result::fail ("La versione nuova non parte su questo computer");

   #if JUCE_LINUX || JUCE_BSD
    if (place.root != juce::File())
    {
        const auto name = release.version.toString();
        const auto target = place.root.getChildFile (versionsFolder).getChildFile (name);

        // Se c'e' gia' ma non e' quella in uso, e' rimasta da un'altra volta
        if (target != place.folder && ((target.exists() && ! target.deleteRecursively()) || ! unpacked.moveFileTo (target)))
            return juce::Result::fail ("Non riesco a installare la versione nuova");

        if (! activate (place.root, name))
            return juce::Result::fail ("Non riesco ad attivare la versione nuova");

        removeOldVersions (place.root, { name, place.folder.getFileName() });
        return juce::Result::ok();
    }
   #endif

    if (! replaceFiles (unpacked, place.folder))
        return juce::Result::fail ("Non riesco a sostituire i file di Ondaria");

    return juce::Result::ok();
}

void removeLeftovers (const Place& place)
{
    if (place.root == juce::File())
        for (auto name : programs)
            place.folder.getChildFile (juce::String (name) + oldSuffix).deleteFile();
}

void restartAfterQuit (const juce::File& program)
{
    programToLaunch() = program;
}

void launchIfAsked()
{
    if (programToLaunch() != juce::File())
        programToLaunch().startAsProcess();
}

//==============================================================================
Updater::Updater()
    : juce::Thread ("Aggiornamento"),
      place (findPlace (juce::File::getSpecialLocation (juce::File::currentExecutableFile)))
{
    if (getCurrentVersion().isValid())
        removeLeftovers (place);
}

Updater::~Updater()
{
    cancel();
    stopThread (30000);
}

void Updater::start()
{
    if (isThreadRunning() || getState().step == Step::installed)
        return;

    State s;
    s.step = Step::searching;
    set (s);
    startThread();
}

void Updater::cancel()
{
    signalThreadShouldExit();
    const juce::ScopedLock sl (lock);

    if (stream != nullptr)
        stream->cancel();
}

Updater::State Updater::getState() const
{
    const juce::ScopedLock sl (lock);
    return state;
}

bool Updater::isWorking() const
{
    const auto step = getState().step;
    return step == Step::searching || step == Step::downloading || step == Step::installing;
}

void Updater::set (State s)
{
    const juce::ScopedLock sl (lock);
    state = std::move (s);
}

/** Il codice della risposta; 0 se non e' arrivata, o non tutta. */
int Updater::fetch (const juce::String& address, juce::OutputStream& out, juce::int64 largest,
                    const std::function<void (juce::int64)>& progress)
{
    juce::WebInputStream in (juce::URL::createWithoutParsing (address), false);
    in.withExtraHeaders ("User-Agent: Ondaria").withConnectionTimeout (15000).withNumRedirectsToFollow (5);

    {
        const juce::ScopedLock sl (lock);

        if (threadShouldExit())
            return 0;

        stream = &in;
    }

    const juce::ScopeGuard forget { [this] { const juce::ScopedLock sl (lock); stream = nullptr; } };

    if (! in.connect (nullptr))
        return 0;

    juce::HeapBlock<char> buffer (65536);
    juce::int64 total = 0;

    while (! threadShouldExit() && ! in.isExhausted())
    {
        const int n = in.read (buffer, 65536);

        if (n <= 0)
            break;

        total += n;

        if (total > largest || ! out.write (buffer, (size_t) n))
            return 0;

        if (progress)
            progress (total);
    }

    const auto expected = in.getTotalLength();
    return threadShouldExit() || (expected >= 0 && total < expected) ? 0 : in.getStatusCode();
}

void Updater::run()
{
    work();

    // Annullato: la prossima volta si ricomincia da capo
    if (threadShouldExit() && getState().step != Step::installed)
        set ({});
}

void Updater::work()
{
    const auto fail = [this] (const juce::String& why)
    {
        State s;
        s.step = Step::failed;
        s.error = why;
        set (s);
    };

    const auto current = getCurrentVersion();

    if (! current.isValid())
        return fail (text ("Questa copia \xc3\xa8 compilata a mano: si aggiorna dal codice"));

    if (! place.canWrite())
        return fail (text ("Ondaria \xc3\xa8 in una cartella di sistema: aggiornala da dove l'hai installata"));

    if (! canUseHttps())
        return fail ("Per scaricare gli aggiornamenti serve la libreria libcurl: installala e riprova");

    // Due finestre di Ondaria non devono installare insieme
    juce::InterProcessLock onlyOne ("ondaria-aggiornamento");

    if (! onlyOne.enter (0))
        return fail (text ("Un'altra finestra di Ondaria si sta gi\xc3\xa0 aggiornando"));

    const juce::String address (ONDARIA_UPDATE_ADDRESS);
    juce::MemoryOutputStream answer;
    const int status = fetch (address + "/releases/latest", answer, largestAnswer);

    if (threadShouldExit())
        return;

    if (status == 403 || status == 429)
        return fail ("GitHub ha ricevuto troppe richieste da questa rete: riprova tra un'ora");

    if (status != 200)
        return fail (status == 0 ? juce::String ("GitHub non risponde: controlla la connessione")
                                 : "GitHub ha risposto con un errore (" + juce::String (status) + ")");

    const auto release = readRelease (answer.toString());

    if (! release)
        return fail ("Non trovo una versione per questo computer");

    State s;
    s.version = release->version;

    // Se non risponde pazienza: e' solo un'informazione in piu'
    juce::MemoryOutputStream head;

    if (fetch (address + "/commits/main", head, largestAnswer) == 200)
        if (const auto sha = juce::JSON::parse (head.toString())["sha"].toString(); sha.isNotEmpty())
            s.newerComing = ! sha.startsWith (release->version.commit);

    if (threadShouldExit())
        return;

    if (release->version.build <= current.build)
    {
        s.step = Step::upToDate;
        return set (s);
    }

    s.step = Step::downloading;
    set (s);

    const juce::TemporaryFile package (release->fileName);
    int result = 0;

    {
        juce::FileOutputStream out (package.getFile());

        if (! out.openedOk())
            return fail ("Non riesco a scrivere sul disco");

        result = fetch (release->url, out, release->size, [&] (juce::int64 done)
        {
            s.progress = (double) done / (double) release->size;
            set (s);
        });

        out.flush();

        if (out.getStatus().failed())
            return fail ("Non riesco a scrivere sul disco");
    }

    if (threadShouldExit())
        return;

    if (result != 200)
        return fail (text ("Il download non \xc3\xa8 riuscito: controlla la connessione e riprova"));

    // Da qui non si annulla piu': sono pochi secondi
    s.step = Step::installing;
    s.progress = 1.0;
    set (s);

    if (const auto installed = install (package.getFile(), *release, place, runs); installed.failed())
        return fail (installed.getErrorMessage());

    s.step = Step::installed;
    set (s);
}

} // namespace sonora::updater
