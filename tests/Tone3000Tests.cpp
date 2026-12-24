/*
    Sonora - test del collegamento a TONE3000, con un server finto su questo computer.

    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include <map>
#include <thread>

#if ! defined (_WIN32)
 #include <netinet/in.h>
 #include <sys/socket.h>
 #include <unistd.h>
#endif

#include <juce_cryptography/juce_cryptography.h>
#include <tracktion_engine/tracktion_engine.h>

#include "devices/AmpDevices.h"
#include "devices/NamDevice.h"
#include "session/GuitarRig.h"
#include "session/NamLibrary.h"
#include "session/Session.h"
#include "session/Tasks.h"
#include "session/Tone3000.h"

namespace te = tracktion;

namespace
{

namespace t3k = sonora::tone3000;
namespace guitar = sonora::guitar;
namespace devices = sonora::devices;

juce::String query (const juce::String& s, const juce::String& name)
{
    for (auto& field : juce::StringArray::fromTokens (s.fromFirstOccurrenceOf ("?", false, false), "&", {}))
        if (field.upToFirstOccurrenceOf ("=", false, false) == name)
            return juce::URL::removeEscapeChars (field.fromFirstOccurrenceOf ("=", false, false));

    return {};
}

/** Un server HTTP che risponde a una richiesta alla volta con quello che gli si dice. */
class FakeServer final : private juce::Thread
{
public:
    struct Request { juce::String method, target, headers, body; };
    struct Reply { int status = 200; juce::MemoryBlock body; juce::String headers; };

    FakeServer() : juce::Thread ("server finto")
    {
        const bool listening = socket.createListener (0, "127.0.0.1");
        jassertquiet (listening);
        startThread();
    }

    ~FakeServer() override
    {
        stopThread (5000);
    }

    juce::String address() const        { return "http://127.0.0.1:" + juce::String (socket.getBoundPort()); }

    std::function<Reply (const Request&)> handler;      ///< dal thread del server

    std::vector<Request> getRequests() const
    {
        const juce::ScopedLock sl (lock);
        return requests;
    }

    static Reply text (const juce::String& s, int status = 200)
    {
        return { status, juce::MemoryBlock (s.toRawUTF8(), s.getNumBytesAsUTF8()), {} };
    }

private:
    void run() override
    {
        t3k::ignoreBrokenPipes();

        while (! threadShouldExit())
        {
            if (socket.waitUntilReady (true, 50) != 1)
                continue;

            std::unique_ptr<juce::StreamingSocket> c (socket.waitForNextConnection());

            if (c == nullptr)
                continue;

            juce::String all;
            char buffer[4096];

            const auto complete = [&all]
            {
                const int end = all.indexOf ("\r\n\r\n");
                return end >= 0 && all.length() - end - 4 >= all.fromFirstOccurrenceOf ("Content-Length:", false, true).getIntValue();
            };

            while (! complete() && c->waitUntilReady (true, 2000) == 1)
            {
                const int num = c->read (buffer, sizeof (buffer), false);

                if (num <= 0)
                    break;

                all += juce::String::fromUTF8 (buffer, num);
            }

            Request r;
            r.method = all.upToFirstOccurrenceOf (" ", false, false);
            r.target = all.fromFirstOccurrenceOf (" ", false, false).upToFirstOccurrenceOf (" ", false, false);
            r.headers = all.fromFirstOccurrenceOf ("\r\n", false, false).upToFirstOccurrenceOf ("\r\n\r\n", false, false);
            r.body = all.fromFirstOccurrenceOf ("\r\n\r\n", false, false);

            {
                const juce::ScopedLock sl (lock);
                requests.push_back (r);
            }

            const auto reply = handler ? handler (r) : text ("", 404);
            const auto head = "HTTP/1.1 " + juce::String (reply.status) + " X\r\nConnection: close\r\nContent-Length: "
                                + juce::String ((int) reply.body.getSize()) + "\r\n" + reply.headers + "\r\n";
            c->write (head.toRawUTF8(), (int) head.getNumBytesAsUTF8());

            if (! reply.body.isEmpty())
                c->write (reply.body.getData(), (int) reply.body.getSize());
        }
    }

    juce::StreamingSocket socket;
    juce::CriticalSection lock;
    std::vector<Request> requests;
};

//==============================================================================
class Tone3000Tests final : public juce::UnitTest
{
public:
    Tone3000Tests() : juce::UnitTest ("TONE3000", "Sonora") {}

    static constexpr const char* tone = R"({"id":77,"title":"Combo inglese","description":"Volume a metà","gear":"amp-cab","format":"nam","license":"cc-by-nc",
        "images":["ADDRESS/immagine.png"],"url":"https://www.tone3000.com/tones/77","a1_models_count":1,"custom_models_count":0,
        "user":{"id":3,"username":"marco","display_name":null,"avatar_url":null}})";

    static constexpr const char* cabinet = R"({"id":78,"title":"Cassa chiusa","description":null,"gear":"cab","format":"ir","license":"t3k","images":null,
        "url":"https://www.tone3000.com/tones/78","user":{"username":"lea","display_name":"Lea Amps","avatar_url":null}})";

    void runTest() override
    {
        folder = juce::File::createTempFile ("tone3000");
        folder.createDirectory();
        const auto example = juce::File (SONORA_NAM_EXAMPLES).getChildFile ("wavenet.nam");
        example.loadFileAsData (model);
        wav = makeWav();

        testParsing();
        testChoosing();
        testRefused();
        testTokens();
        testDownloads();
        testChain();
        testCancelling();
        folder.deleteRecursively();
    }

private:
    t3k::Config config (const juce::String& name)
    {
        t3k::Config c;
        c.address = server->address();
        c.key = "chiave pubblica";
        c.privateFolder = folder.getChildFile (name).getChildFile ("privata");
        c.modelsFolder = folder.getChildFile (name).getChildFile ("modelli");
        c.cabinetsFolder = folder.getChildFile (name).getChildFile ("casse");
        c.openBrowser = [this] (const juce::String& url) { opened.add (url); return true; };
        return c;
    }

    /** Il catalogo finto. L'accesso valido e' "buono", e i file stanno su un altro server. */
    FakeServer::Reply answer (const FakeServer::Request& r)
    {
        const auto path = r.target.upToFirstOccurrenceOf ("?", false, false);

        if (path == "/api/v1/oauth/token")
        {
            if (query ("?" + r.body, "grant_type") == "refresh_token" && query ("?" + r.body, "refresh_token") != "rinnovo")
                return FakeServer::text (R"({"error":"invalid_grant"})", 400);

            return FakeServer::text (R"({"access_token":"buono","refresh_token":"rinnovo","token_type":"bearer","expires_in":3600})");
        }

        if (path == "/immagine.png")
        {
            juce::Image image (juce::Image::RGB, 2000, 1000, true);
            juce::MemoryOutputStream out;
            juce::PNGImageFormat().writeImageToStream (image, out);
            return { 200, out.getMemoryBlock(), {} };
        }

        if (! r.headers.containsIgnoreCase ("Authorization: Bearer buono"))
            return FakeServer::text ("{}", 401);

        if (path == "/api/v1/user")                     return FakeServer::text (R"({"username":"gian","display_name":null,"avatar_url":null})");
        if (path == "/api/v1/tones/77")                 return FakeServer::text (withAddress (tone));
        if (path == "/api/v1/tones/78")                 return FakeServer::text (cabinet);
        if (path == "/api/v1/tones/favorited")          return FakeServer::text (withAddress ("{\"data\":[" + juce::String::fromUTF8 (tone) + "," + cabinet
                                                                                               + R"(,{"id":79,"title":"Altro","format":"aida-x"}],"page":1})"));
        if (path == "/api/v1/tones/trending")           return FakeServer::text ("{}", 429);

        if (path == "/api/v1/models")
        {
            const bool older = query (r.target, "architecture") != "2", ir = query (r.target, "tone_id") == "78";
            return FakeServer::text (withAddress (ir ? R"({"data":[{"id":9,"name":"Centro","model_url":"ADDRESS/file/ir","architecture_version":null}]})"
                                                   : older ? R"({"data":[{"id":3,"name":"Vecchio","model_url":"ADDRESS/file/nam","architecture_version":"1"}]})"
                                                   : R"({"data":[{"id":1,"name":"Volume 5","model_url":"ADDRESS/file/nam","architecture_version":"2"},
                                                                 {"id":2,"name":"Rotto","model_url":"ADDRESS/file/rotto","architecture_version":"2"}]})"));
        }

        if (path.startsWith ("/file/"))
            return { 302, {}, "Location: " + storage->address() + path + "?firma=a%2Fb+c\r\n" };

        return FakeServer::text ("{}", 404);
    }

    juce::String withAddress (const juce::String& s) const      { return s.replace ("ADDRESS", server->address()); }
    juce::String withAddress (const char* s) const              { return withAddress (juce::String::fromUTF8 (s)); }

    void startServers()
    {
        opened.clear();
        server = std::make_unique<FakeServer>();
        storage = std::make_unique<FakeServer>();
        storage->handler = [this] (const FakeServer::Request& r) -> FakeServer::Reply
        {
            if (r.target.startsWith ("/file/nam"))      return { 200, model, {} };
            if (r.target.startsWith ("/file/ir"))       return { 200, wav, {} };
            return FakeServer::text ("non sono un modello, ma sono abbastanza lungo");
        };
        server->handler = [this] (const FakeServer::Request& r) { return answer (r); };
    }

    template <typename Condition>
    bool waitFor (Condition&& c, int ms = 10000)
    {
        const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms;

        while (! c() && juce::Time::getMillisecondCounter() < end)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (5);

        return c();
    }

    /** Fa la richiesta e aspetta la risposta. */
    template <typename Type, typename Start>
    std::pair<t3k::Status, Type> wait (Start&& start)
    {
        auto result = std::make_shared<std::optional<std::pair<t3k::Status, Type>>>();
        start ([result] (const t3k::Status& s, const Type& t) { *result = std::pair (s, t); });
        expect (waitFor ([&] { return result->has_value(); }), "Nessuna risposta");
        return result->value_or (std::pair<t3k::Status, Type>());
    }

    /** Quello che farebbe il browser tornando a Ondaria. */
    juce::String browse (const juce::String& address)
    {
        std::atomic<bool> done { false };
        juce::String page;
        std::thread t ([&]
        {
            page = juce::URL::createWithoutParsing (address).readEntireTextStream();
            done = true;
        });
        waitFor ([&] { return done.load(); });
        t.join();
        return page;
    }

    juce::MemoryBlock makeWav() const
    {
        juce::MemoryBlock data;
        juce::AudioBuffer<float> audio (1, 4800);
        audio.clear();

        for (int i = 0; i < 200; ++i)
            audio.setSample (0, i, std::exp (-(float) i / 30.0f) * std::cos ((float) i * 0.3f));

        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::MemoryOutputStream> (data, false);
        juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (24))
            ->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
        return data;
    }

    /** Un client che ha gia' fatto l'accesso. */
    std::unique_ptr<t3k::Client> signedIn (const t3k::Config& c, const juce::String& access = "buono", const juce::String& refresh = "rinnovo", juce::int64 validMs = 3600000)
    {
        c.privateFolder.createDirectory();
        c.privateFolder.getChildFile ("accesso.json").replaceWithText ("{\"address\":\"" + c.address + "\",\"access\":\"" + access + "\",\"refresh\":\"" + refresh
                                                                        + "\",\"expires\":" + juce::String (juce::Time::currentTimeMillis() + validMs) + "}");
        return std::make_unique<t3k::Client> (c);
    }

    //==============================================================================
    void testParsing()
    {
        beginTest ("Suoni: campi, nomi e origine");
        expect (! model.isEmpty());
        const auto t = t3k::Tone::fromVar (juce::JSON::parse (juce::String::fromUTF8 (tone)));
        expectEquals (t.id, (juce::int64) 77);
        expectEquals (t.creator.name, juce::String ("marco"));
        expectEquals (t.getGearName(), juce::String ("Ampli e cassa"));
        expectEquals (t.getLicenseName(), juce::String ("CC BY-NC"));

        const auto ir = t3k::Tone::fromVar (juce::JSON::parse (juce::String::fromUTF8 (cabinet)));
        expectEquals (ir.creator.name, juce::String ("Lea Amps"));
        expect (ir.isCabinet() && ir.imageUrl.isEmpty() && ir.description.isEmpty());

        const auto source = t3k::Source::fromJson (t3k::Source { t, { 5, "Volume 5", "https://x", "2" } }.toJson());
        expect (source.isValid());
        expectEquals (source.tone.description, t.description);
        expectEquals (source.tone.creator.name, t.creator.name);
        expectEquals (source.tone.license, t.license);
        expectEquals (source.tone.imageUrl, t.imageUrl);
        expectEquals (source.model.name, juce::String ("Volume 5"));
        expectEquals (source.getNamGear(), juce::String ("amp_cab"));

        for (auto bad : { "", "null", "[]", "{", "{\"tone\":3}" })
            expect (! t3k::Source::fromJson (bad).isValid(), bad);
    }

    void testChoosing()
    {
        beginTest ("Scelta nel browser: accesso con PKCE e suono scelto");
        startServers();
        auto c = config ("scelta");
        t3k::Client client (c);
        expect (client.isAvailable() && ! client.isSignedIn());

        std::optional<std::pair<t3k::Status, t3k::Tone>> result;
        client.chooseInBrowser ("nam", "amp_amp-cab", [&] (const t3k::Status& s, const t3k::Tone& t) { result = std::pair (s, t); });
        expect (client.isChoosing());
        expect (waitFor ([&] { return opened.size() == 1; }));

        const auto url = opened[0];
        const auto redirect = query (url, "redirect_uri"), state = query (url, "state");
        expect (url.startsWith (c.address + "/api/v1/oauth/authorize?"));
        expect (redirect.startsWith ("http://127.0.0.1:"));
        expectEquals (query (url, "client_id"), c.key);
        expectEquals (query (url, "prompt"), juce::String ("select_tone"));
        expectEquals (query (url, "architecture"), juce::String ("2"));
        expectEquals (query (url, "gears"), juce::String ("amp_amp-cab"));
        expectEquals (query (url, "format"), juce::String ("nam"));

        // Chi non sa lo state non puo' rispondere al posto del browser
        browse (redirect + "?code=falso&state=altro&tone_id=77");
        browse (redirect.upToLastOccurrenceOf ("/", true, false) + "favicon.ico");
        expect (! result && client.isChoosing());
        expect (server->getRequests().empty());

        client.reopenBrowser();
        expect (waitFor ([&] { return opened.size() == 2; }));
        expectEquals (opened[1], url);

        expect (browse (redirect + "?code=a%2Fb&state=" + state + "&tone_id=77").contains ("Ondaria"));
        expect (waitFor ([&] { return result.has_value(); }));
        expect (result->first.ok(), result->first.error);
        expectEquals (result->second.title, juce::String ("Combo inglese"));
        expect (client.isSignedIn() && ! client.isChoosing());

        // Il verificatore deve corrispondere alla sfida mandata al browser
        const auto body = "?" + server->getRequests().front().body;
        const auto hash = juce::SHA256 (query (body, "code_verifier").toUTF8()).getRawData();
        expectEquals (juce::Base64::toBase64 (hash.getData(), hash.getSize()).replaceCharacter ('+', '-').replaceCharacter ('/', '_').removeCharacters ("="),
                      query (url, "code_challenge"));
        expect (query (body, "code_verifier").length() >= 43);
        expectEquals (query (body, "code"), juce::String ("a/b"));
        expectEquals (query (body, "redirect_uri"), redirect);

        // L'accesso resta per la volta dopo, e solo per lo stesso indirizzo
        expect (t3k::Client (c).isSignedIn());
        c.address = "https://altro.example";
        expect (! t3k::Client (c).isSignedIn());
    }

    void testRefused()
    {
        beginTest ("Scelta nel browser: rinuncia, errore e scelta annullata");
        startServers();
        t3k::Client client (config ("rinuncia"));

        for (auto [answer, cancelled] : { std::pair ("canceled=true", true), std::pair ("error=access_denied", true), std::pair ("error=server_error", false) })
        {
            std::optional<t3k::Status> status;
            const int before = opened.size();
            client.chooseInBrowser ("nam", {}, [&] (const t3k::Status& s, const t3k::Tone&) { status = s; });
            expect (waitFor ([&] { return opened.size() > before; }));
            const auto url = opened[opened.size() - 1];
            browse (query (url, "redirect_uri") + "?" + answer + "&state=" + query (url, "state"));
            expect (waitFor ([&] { return status.has_value(); }));
            expect (! status->ok() && status->cancelled == cancelled && status->error.isEmpty() == cancelled, answer);
        }

       #if ! JUCE_WINDOWS
        // Il browser che chiude di colpo la connessione non deve chiudere anche Ondaria, e la scelta resta aperta
        {
            std::optional<t3k::Status> status;
            const int before = opened.size();
            client.chooseInBrowser ("nam", {}, [&] (const t3k::Status& s, const t3k::Tone&) { status = s; });
            expect (waitFor ([&] { return opened.size() > before; }));
            const auto redirect = query (opened[opened.size() - 1], "redirect_uri");

            sockaddr_in to {};
            to.sin_family = AF_INET;
            to.sin_port = htons ((uint16_t) redirect.fromLastOccurrenceOf (":", false, false).getIntValue());
            to.sin_addr.s_addr = htonl (INADDR_LOOPBACK);
            const int s = ::socket (AF_INET, SOCK_STREAM, 0);
            const linger now { 1, 0 };
            const juce::String request ("GET /favicon.ico HTTP/1.1\r\n\r\n");
            expect (::connect (s, reinterpret_cast<const sockaddr*> (&to), sizeof (to)) == 0);
            expect (::send (s, request.toRawUTF8(), request.getNumBytesAsUTF8(), 0) > 0);
            ::shutdown (s, SHUT_WR);
            ::setsockopt (s, SOL_SOCKET, SO_LINGER, &now, sizeof (now));
            ::close (s);

            waitFor ([&] { return status.has_value(); }, 600);
            expect (! status && client.isChoosing());
            client.cancelChoosing();
            expect (waitFor ([&] { return status.has_value(); }));
        }
       #endif

        // La seconda scelta annulla la prima, e la prima lo viene a sapere
        std::optional<t3k::Status> first, second;
        const int before = opened.size();
        client.chooseInBrowser ("nam", {}, [&] (const t3k::Status& s, const t3k::Tone&) { first = s; });
        expect (waitFor ([&] { return opened.size() == before + 1; }));
        client.chooseInBrowser ("ir", {}, [&] (const t3k::Status& s, const t3k::Tone&) { second = s; });
        expect (waitFor ([&] { return first.has_value() && opened.size() == before + 2; }));
        expect (first->cancelled && ! second && client.isChoosing());

        client.cancelChoosing();
        expect (waitFor ([&] { return second.has_value(); }));
        expect (second->cancelled && ! client.isChoosing());
    }

    void testTokens()
    {
        beginTest ("Accesso: rinnovo, scadenza e uscita");
        startServers();

        // Scaduto da solo, e rifiutato dal server: in tutti e due i casi si rinnova una volta
        for (auto [access, valid] : { std::pair ("buono", (juce::int64) -1000), std::pair ("vecchio", (juce::int64) 3600000) })
        {
            auto client = signedIn (config ("rinnovo"), access, "rinnovo", valid);
            const auto [s, user] = wait<t3k::User> ([&] (auto callback) { client->getUser (callback); });
            expect (s.ok(), s.error);
            expectEquals (user.name, juce::String ("gian"));
        }

        const auto c = config ("uscita");
        {
            auto client = signedIn (c, "vecchio", "scaduto");
            const auto [s, user] = wait<t3k::User> ([&] (auto callback) { client->getUser (callback); });
            expect (s.signedOut && ! client->isSignedIn());
            expect (! c.privateFolder.getChildFile ("accesso.json").existsAsFile());
        }
        {
            auto client = signedIn (c);
            client->signOut();
            expect (! client->isSignedIn());
            expect (waitFor ([&] { return ! c.privateFolder.getChildFile ("accesso.json").existsAsFile(); }));
        }

        // Il server spento non fa perdere l'accesso
        auto offline = c;
        offline.address = "http://127.0.0.1:9";
        auto client = signedIn (offline, "buono", "rinnovo", -1000);
        const auto [s, user] = wait<t3k::User> ([&] (auto callback) { client->getUser (callback); });
        expect (! s.ok() && ! s.signedOut && s.error.isNotEmpty());
        expect (client->isSignedIn());
    }

    void testDownloads()
    {
        beginTest ("Elenchi, modelli e file");
        startServers();
        const auto c = config ("file");
        auto client = signedIn (c);

        // Quello che Ondaria non sa suonare non compare
        const auto [listed, tones] = wait<std::vector<t3k::Tone>> ([&] (auto callback) { client->getTones (t3k::List::favourites, callback); });
        expect (listed.ok());
        expectEquals ((int) tones.size(), 2);

        const auto [busy, none] = wait<std::vector<t3k::Tone>> ([&] (auto callback) { client->getTones (t3k::List::trending, callback); });
        expect (busy.error.contains ("Troppe richieste") && none.empty());

        const auto [ok, models] = wait<std::vector<t3k::Model>> ([&] (auto callback) { client->getModels (tones[0], callback); });
        expect (ok.ok());
        expectEquals ((int) models.size(), 3);
        expectEquals (models.back().name, juce::String ("Vecchio"));

        const auto download = [&] (const t3k::Tone& t, const t3k::Model& m)
        {
            return wait<juce::File> ([&] (auto callback) { client->download (t, m, callback); });
        };

        const auto [s, file] = download (tones[0], {});
        expect (s.ok(), s.error);
        expectEquals (file.getFileName(), juce::String ("Combo inglese - Volume 5.nam"));
        expect (file.getParentDirectory() == c.modelsFolder);
        juce::MemoryBlock data;
        expect (file.loadFileAsData (data) && data == model);
        const auto source = t3k::Source::fromJson (t3k::readSource (file));
        expectEquals (source.tone.creator.name, juce::String ("marco"));
        expectEquals (source.model.id, (juce::int64) 1);

        // L'accesso va a TONE3000 e non a chi tiene i file; l'indirizzo firmato arriva com'era
        for (auto& r : storage->getRequests())
        {
            expect (! r.headers.containsIgnoreCase ("Authorization"));
            expect (r.target.endsWith ("?firma=a%2Fb+c"), r.target);
        }

        const auto before = storage->getRequests().size();
        expect (download (tones[0], models[0]).second == file);
        expect (storage->getRequests().size() == before, "Scaricato due volte");

        const auto [bad, nothing] = download (tones[0], models[1]);
        expect (bad.error.isNotEmpty() && nothing == juce::File());
        expectEquals (c.modelsFolder.getNumberOfChildFiles (juce::File::findFiles), 2);

        const auto [irOk, ir] = download (tones[1], {});
        expect (irOk.ok(), irOk.error);
        expectEquals (ir.getFileName(), juce::String ("Cassa chiusa - Centro.wav"));
        expect (ir.getParentDirectory() == c.cabinetsFolder);

        const auto [imageOk, image] = wait<juce::Image> ([&] (auto callback) { client->getImage (tones[0].imageUrl, true, callback); });
        expect (imageOk.ok());
        expectEquals (image.getWidth(), 640);
        expectEquals (image.getHeight(), 320);
        server->handler = nullptr;
        expect (wait<juce::Image> ([&] (auto callback) { client->getImage (tones[0].imageUrl, true, callback); }).first.ok(), "L'immagine non e' stata conservata");
    }

    void testChain()
    {
        beginTest ("Catena: cassa, origine, cambio di modello e annulla");
        startServers();
        const auto c = config ("catena");
        auto client = signedIn (c);
        const auto t = t3k::Tone::fromVar (juce::JSON::parse (withAddress (tone)));
        const auto ir = t3k::Tone::fromVar (juce::JSON::parse (juce::String::fromUTF8 (cabinet)));
        const auto amp = wait<juce::File> ([&] (auto callback) { client->download (t, {}, callback); }).second;
        const auto other = wait<juce::File> ([&] (auto callback) { client->download (t, { 3, "Vecchio", server->address() + "/file/nam", "1" }, callback); }).second;
        const auto cab = wait<juce::File> ([&] (auto callback) { client->download (ir, {}, callback); }).second;
        expect (amp != other && other.existsAsFile());

        te::Engine engine ("SonoraTone3000Tests", std::make_unique<sonora::tasks::HeadlessUIBehaviour>(), nullptr);
        devices::registerAll (engine);
        auto edit = te::createEmptyEdit (engine, folder.getChildFile ("prova.tracktionedit"));
        sonora::session::setUpFilePaths (*edit);
        auto& track = *guitar::ensureTrack (*edit);
        auto& undo = edit->getUndoManager();

        undo.beginNewTransaction();
        te::Plugin::Ptr module;
        expect (guitar::useNamModel (track, amp, &module).wasOk());
        auto nam = dynamic_cast<devices::NamDevice*> (module.get());
        expect (nam != nullptr && nam->includesCabinet(), "Il file non dice della cassa, TONE3000 si'");
        expectEquals (guitar::getSource (*nam).tone.creator.name, juce::String ("marco"));
        expectEquals (guitar::getModuleSummary (*nam), juce::String ("Combo inglese"));

        const auto findCabinet = [&track]() -> devices::CabinetDevice*
        {
            for (auto p : guitar::getModules (track))
                if (auto d = dynamic_cast<devices::CabinetDevice*> (p))
                    return d;

            return nullptr;
        };

        expect (! findCabinet()->isEnabled());

        undo.beginNewTransaction();
        expect (guitar::replaceFile (*nam, other).wasOk());
        expectEquals (guitar::getSource (*nam).model.name, juce::String ("Vecchio"));
        undo.undo();
        expectEquals (guitar::getSource (*nam).model.name, juce::String ("Volume 5"));

        undo.beginNewTransaction();
        expect (guitar::useCabinetFile (track, cab).wasOk());
        expect (findCabinet()->isEnabled() && findCabinet()->usesImported());
        expectEquals (guitar::getSource (*findCabinet()).tone.creator.name, juce::String ("Lea Amps"));

        // Una cassa di Ondaria non e' di Lea
        findCabinet()->model.setParameter (0.0f, juce::sendNotification);
        expect (! guitar::getSource (*findCabinet()).isValid());

        // Un file dell'utente al posto di quello scaricato non eredita il nome di chi ha fatto l'altro
        expect (guitar::replaceFile (*nam, juce::File (SONORA_NAM_EXAMPLES).getChildFile ("wavenet.nam")).wasOk());
        expect (! guitar::getSource (*nam).isValid());
        expect (guitar::replaceFile (*nam, amp).wasOk());

        // I suoni salvati la portano con se'
        const auto state = nam->state.createCopy();
        nam = nullptr;
        module = nullptr;
        expectEquals (t3k::Source::fromJson (state["namSource"].toString()).tone.id, (juce::int64) 77);

        expect (sonora::namlibrary::remove (amp));
        expect (! amp.existsAsFile() && ! t3k::getSourceFile (amp).existsAsFile());
    }

    void testCancelling()
    {
        beginTest ("Chiudere mentre si aspetta il browser o un server lento");
        startServers();
        server->handler = [] (const FakeServer::Request&) { juce::Thread::sleep (1500); return FakeServer::text ("{}"); };
        bool called = false;
        const auto start = juce::Time::getMillisecondCounter();
        {
            auto client = signedIn (config ("chiusura"));
            client->getUser ([&] (const t3k::Status&, const t3k::User&) { called = true; });
            client->chooseInBrowser ("nam", {}, [&] (const t3k::Status&, const t3k::Tone&) { called = true; });
            expect (waitFor ([&] { return ! opened.isEmpty() && ! server->getRequests().empty(); }));
        }
        expect (juce::Time::getMillisecondCounter() - start < 1300, "La chiusura aspetta il server");
        juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
        expect (! called, "Una risposta e' arrivata dopo la chiusura");
    }

    std::unique_ptr<FakeServer> server, storage;
    juce::StringArray opened;
    juce::File folder;
    juce::MemoryBlock model, wav;
};

static Tone3000Tests tone3000Tests;

} // namespace
