/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "Tone3000.h"
#include "NamLibrary.h"
#include "dsp/NamModel.h"

#include <juce_cryptography/juce_cryptography.h>

#include <filesystem>
#include <random>

#if ! defined (_WIN32)
 #include <csignal>
#endif

namespace te = tracktion;

namespace sonora::tone3000
{

namespace
{
    // La chiave pubblica di Ondaria: identifica il programma, non e' un segreto. Se fosse vuota
    // il collegamento non comparirebbe. La chiave segreta (t3k_cs_) non va mai messa qui.
    constexpr const char* publishableKey = "t3k_pub_3nxXjrNOvVS6_98TaasgeF48wUkiVZ33";

    constexpr juce::int64 largestAnswer = 8 * 1024 * 1024, largestFile = 64 * 1024 * 1024, largestImage = 16 * 1024 * 1024;
    constexpr int longestImageSide = 640;
    constexpr const char* callbackPath = "/tone3000";

    juce::String text (const char* utf8)            { return juce::String::fromUTF8 (utf8); }

    /** I campi vuoti del catalogo sono null. */
    juce::String textOf (const juce::var& v)        { return v.isVoid() || v.isUndefined() || v.isObject() || v.isArray() ? juce::String() : v.toString(); }

    juce::String base64Url (const void* data, size_t size)
    {
        return juce::Base64::toBase64 (data, size).replaceCharacter ('+', '-').replaceCharacter ('/', '_').removeCharacters ("=");
    }

    juce::String randomText()
    {
        // std::random_device e' il generatore del sistema: juce::Random si potrebbe indovinare
        std::random_device source;
        std::array<juce::uint32, 8> bits;

        for (auto& b : bits)
            b = (juce::uint32) source();

        return base64Url (bits.data(), sizeof (bits));
    }

    juce::String formField (const juce::String& name, const juce::String& value)
    {
        return name + "=" + juce::URL::addEscapeChars (value, true);
    }

    /** Schema, nome e porta: "https://www.tone3000.com". */
    juce::String originOf (const juce::String& url)
    {
        const auto start = url.indexOf ("://");
        return start < 0 ? juce::String() : url.substring (0, start + 3) + url.substring (start + 3).initialSectionNotContaining ("/?#");
    }

    User parseUser (const juce::var& v)
    {
        const auto shown = textOf (v["display_name"]);
        return { shown.isNotEmpty() ? shown : textOf (v["username"]), textOf (v["avatar_url"]) };
    }

    Model parseModel (const juce::var& v)
    {
        return { (juce::int64) v["id"], textOf (v["name"]), textOf (v["model_url"]), textOf (v["architecture_version"]) };
    }

    /** Un file che legge solo chi l'ha creato: contiene l'accesso. */
    bool writePrivately (const juce::File& file, const juce::String& content)
    {
        if (file.getParentDirectory().createDirectory().failed() || (! file.existsAsFile() && file.create().failed()))
            return false;

       #if ! JUCE_WINDOWS
        std::error_code e;
        std::filesystem::permissions (file.getFullPathName().toStdString(), std::filesystem::perms::owner_read | std::filesystem::perms::owner_write, e);

        if (e)
            return false;
       #endif

        juce::FileOutputStream out (file);
        return out.openedOk() && out.setPosition (0) && out.truncate().wasOk() && out.writeText (content, false, false, nullptr);
    }

    /** JUCE carica libcurl quando serve, ma se non c'e' si ferma il programma: si guarda prima. */
    bool canUseHttps()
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

    juce::String page (const juce::String& title, const juce::String& message)
    {
        return "<!DOCTYPE html><html lang=\"it\"><meta charset=\"utf-8\"><title>Ondaria</title>"
               "<body style=\"background:#141518;color:#e8e9ec;font:18px system-ui,sans-serif;display:grid;place-content:center;height:90vh;text-align:center\">"
               "<h1 style=\"font-size:28px;margin:0\">" + title + "</h1><p style=\"color:#b4b8c0\">" + message + "</p></body></html>";
    }
}

//==============================================================================
juce::String Tone::getGearName() const
{
    if (gear == "amp")                              return "Ampli";
    if (gear == "amp-cab" || gear == "full-rig")    return "Ampli e cassa";
    if (gear == "pedal")                            return "Pedale";
    if (gear == "cab")                              return "Cabinet";
    if (gear == "outboard")                         return "Outboard";
    if (gear == "space")                            return "Ambiente";
    if (gear == "experimental")                     return "Sperimentale";
    return isCabinet() ? "Cabinet" : "Suono";
}

juce::String Tone::getFormatName() const
{
    return format == "nam" ? juce::String ("NAM") : format == "ir" ? juce::String ("IR") : format;
}

juce::String Tone::getLicenseName() const
{
    if (license == "cco" || license == "cc0")
        return "CC0";

    // cc-by-nc-sa si scrive CC BY-NC-SA
    const auto name = license.toUpperCase();
    return name.startsWith ("CC-") ? "CC " + name.substring (3) : name;
}

Tone Tone::fromVar (const juce::var& v)
{
    Tone t;
    t.id = (juce::int64) v["id"];
    t.title = textOf (v["title"]);
    t.description = textOf (v["description"]);
    t.gear = textOf (v["gear"]);
    t.format = textOf (v["format"]);
    t.license = textOf (v["license"]);
    t.pageUrl = textOf (v["url"]);
    t.creator = parseUser (v["user"]);
    t.olderModels = (int) v["a1_models_count"];
    t.customModels = (int) v["custom_models_count"];

    if (auto images = v["images"].getArray(); images != nullptr && ! images->isEmpty())
        t.imageUrl = textOf (images->getFirst());

    return t;
}

juce::var Tone::toVar() const
{
    auto user = std::make_unique<juce::DynamicObject>();
    user->setProperty ("username", creator.name);
    user->setProperty ("avatar_url", creator.avatarUrl);

    auto o = std::make_unique<juce::DynamicObject>();
    o->setProperty ("id", id);
    o->setProperty ("title", title);
    o->setProperty ("description", description.substring (0, 2000));
    o->setProperty ("gear", gear);
    o->setProperty ("format", format);
    o->setProperty ("license", license);
    o->setProperty ("url", pageUrl);
    o->setProperty ("user", juce::var (user.release()));
    o->setProperty ("a1_models_count", olderModels);
    o->setProperty ("custom_models_count", customModels);

    if (imageUrl.isNotEmpty())
        o->setProperty ("images", juce::Array<juce::var> { imageUrl });

    return juce::var (o.release());
}

juce::String Source::getNamGear() const
{
    if (tone.gear == "amp")                                 return "amp";
    if (tone.gear == "amp-cab" || tone.gear == "full-rig")  return "amp_cab";
    if (tone.gear == "pedal")                               return "pedal";
    return {};
}

Source Source::fromJson (const juce::String& json)
{
    const auto v = juce::JSON::parse (json);
    return { Tone::fromVar (v["tone"]), parseModel (v["model"]) };
}

juce::String Source::toJson() const
{
    auto m = std::make_unique<juce::DynamicObject>();
    m->setProperty ("id", model.id);
    m->setProperty ("name", model.name);
    m->setProperty ("architecture_version", model.architecture);

    auto o = std::make_unique<juce::DynamicObject>();
    o->setProperty ("tone", tone.toVar());
    o->setProperty ("model", juce::var (m.release()));
    return juce::JSON::toString (juce::var (o.release()), true);
}

juce::File getSourceFile (const juce::File& f)      { return f.getSiblingFile (f.getFileName() + ".json"); }

juce::String readSource (const juce::File& f)
{
    const auto json = getSourceFile (f).loadFileAsString();
    return Source::fromJson (json).isValid() ? json : juce::String();
}

//==============================================================================
struct Client::State
{
    explicit State (Config c) : config (std::move (c))
    {
        const auto saved = juce::JSON::parse (tokenFile().loadFileAsString());

        // L'accesso vale per l'indirizzo che l'ha dato
        if (textOf (saved["address"]) == config.address)
        {
            access = textOf (saved["access"]);
            refresh = textOf (saved["refresh"]);
            expires = (juce::int64) saved["expires"];
        }

        signedIn = refresh.isNotEmpty() || access.isNotEmpty();
    }

    struct Answer
    {
        int status = 0;                     ///< 0 se non c'e' stata risposta
        juce::MemoryBlock body;
        juce::StringPairArray headers;

        juce::var json() const              { return juce::JSON::parse (body.toString()); }
        bool ok() const                     { return status >= 200 && status < 300; }
    };

    juce::File tokenFile() const            { return config.privateFolder.getChildFile ("accesso.json"); }

    /** Solo HTTPS, tranne quando si prova con un server su questo computer. */
    bool isSafe (const juce::String& url) const
    {
        return url.startsWith ("https://") || (config.address.startsWith ("http://127.0.0.1:") && originOf (url).startsWith ("http://127.0.0.1:"));
    }

    void stop()
    {
        const juce::ScopedLock sl (streamsLock);
        stopped = true;

        for (auto* s : streams)
            s->cancel();
    }

    Answer send (const juce::String& address, const juce::String& post, const juce::String& headers, juce::int64 largest)
    {
        if (! isSafe (address) || ! canUseHttps())
            return {};

        // Senza interpretarlo: rimettere insieme un indirizzo firmato lo cambierebbe
        auto url = juce::URL::createWithoutParsing (address);

        if (post.isNotEmpty())
            url = url.withPOSTData (post);

        juce::WebInputStream stream (url, false);
        stream.withExtraHeaders (headers).withConnectionTimeout (15000).withNumRedirectsToFollow (0);

        {
            const juce::ScopedLock sl (streamsLock);

            if (stopped)
                return {};

            streams.add (&stream);
        }

        Answer a;

        if (stream.connect (nullptr))
        {
            stream.readIntoMemoryBlock (a.body, (juce::pointer_sized_int) (largest + 1));
            const auto length = stream.getTotalLength();

            // Un file arrivato a meta' o troppo grande e' come non arrivato
            if ((juce::int64) a.body.getSize() <= largest && (length < 0 || (juce::int64) a.body.getSize() >= length))
            {
                a.status = stream.getStatusCode();
                a.headers = stream.getResponseHeaders();
            }
        }

        const juce::ScopedLock sl (streamsLock);
        streams.removeFirstMatchingValue (&stream);

        if (stopped)
            a.status = 0;

        return a;
    }

    /** Segue i rimandi da se': l'accesso si manda solo a TONE3000, non a dove tengono i file. */
    Answer follow (juce::String address, const juce::String& token, juce::int64 largest)
    {
        for (int i = 0; i < 5; ++i)
        {
            const bool ours = originOf (address) == originOf (config.address);
            auto a = send (address, {}, ours && token.isNotEmpty() ? "Authorization: Bearer " + token : juce::String(), largest);

            if (a.status < 300 || a.status >= 400)
                return a;

            juce::String next;

            for (auto& key : a.headers.getAllKeys())
                if (key.equalsIgnoreCase ("location"))
                    next = a.headers[key].trim();

            if (next.isEmpty())
                return a;

            address = next.startsWith ("/") ? originOf (address) + next : next;
        }

        return {};
    }

    //==============================================================================
    /** Vero se la risposta contiene un accesso, che si ricorda. Con tokensLock preso. */
    bool keepTokens (const Answer& a)
    {
        const auto v = a.json();
        const auto newAccess = textOf (v["access_token"]);

        if (! a.ok() || newAccess.isEmpty())
            return false;

        access = newAccess;

        if (const auto r = textOf (v["refresh_token"]); r.isNotEmpty())
            refresh = r;

        expires = juce::Time::currentTimeMillis() + (juce::int64) ((double) v.getProperty ("expires_in", 3600) * 1000.0);

        auto o = std::make_unique<juce::DynamicObject>();
        o->setProperty ("address", config.address);
        o->setProperty ("access", access);
        o->setProperty ("refresh", refresh);
        o->setProperty ("expires", expires);
        writePrivately (tokenFile(), juce::JSON::toString (juce::var (o.release())));
        signedIn = true;
        return true;
    }

    void forgetTokens()
    {
        access = refresh = {};
        expires = 0;
        signedIn = false;
        tokenFile().deleteFile();
    }

    /** L'accesso, rinnovato se e' scaduto o se rejected e' quello che il server ha rifiutato. */
    juce::String getToken (const juce::String& rejected, Status& s)
    {
        const juce::ScopedLock sl (tokensLock);

        if (access.isNotEmpty() && access != rejected && juce::Time::currentTimeMillis() < expires - 60000)
            return access;

        if (refresh.isEmpty())
        {
            forgetTokens();
            s.signedOut = true;
            return {};
        }

        const auto a = send (config.address + "/api/v1/oauth/token",
                             formField ("grant_type", "refresh_token") + "&" + formField ("refresh_token", refresh) + "&" + formField ("client_id", config.key),
                             {}, largestAnswer);

        if (keepTokens (a))
            return access;

        if (a.status == 400 || a.status == 401)
        {
            forgetTokens();
            s.signedOut = true;
        }
        else
        {
            s = explain (a);
        }

        return {};
    }

    static Status explain (const Answer& a)
    {
        if (! canUseHttps())    return { "Per collegarsi a TONE3000 serve la libreria libcurl: installala e riprova" };
        if (a.status == 0)      return { "TONE3000 non risponde: controlla la connessione" };
        if (a.status == 401)    return { {}, true };
        if (a.status == 403)    return { text ("TONE3000 non d\xc3\xa0 accesso a questo suono") };
        if (a.status == 404)    return { text ("Questo suono non c'\xc3\xa8 pi\xc3\xb9 su TONE3000") };
        if (a.status == 429)    return { "Troppe richieste a TONE3000: riprova tra un minuto" };
        return { "TONE3000 ha risposto con un errore (" + juce::String (a.status) + ")" };
    }

    Answer get (const juce::String& address, juce::int64 largest, Status& s)
    {
        juce::String token;

        for (int attempt = 0; attempt < 2; ++attempt)
        {
            token = getToken (token, s);

            if (token.isEmpty())
                return {};

            auto a = follow (address, token, largest);

            if (a.ok())
                return a;

            if (a.status != 401 || attempt == 1)
            {
                s = explain (a);
                return {};
            }
        }

        return {};
    }

    juce::var getJson (const juce::String& path, Status& s)
    {
        return get (config.address + "/api/v1/" + path, largestAnswer, s).json();
    }

    std::vector<Model> getModels (const Tone& tone, Status& s)
    {
        std::vector<Model> models;

        // Si dice sempre quali modelli si vogliono: su quelli predefiniti la documentazione si contraddice.
        // Prima gli A2, i piu' vecchi in fondo. Le casse non hanno questa distinzione
        for (auto [architecture, wanted] : { std::pair ("2", true), std::pair ("1", tone.olderModels > 0), std::pair ("custom", tone.customModels > 0) })
        {
            if (! wanted || (tone.isCabinet() && *architecture != '2'))
                continue;

            const auto v = getJson ("models?tone_id=" + juce::String (tone.id) + "&page_size=300"
                                     + (tone.isCabinet() ? juce::String() : "&architecture=" + juce::String (architecture)), s);

            if (! s.ok())
                return {};

            if (auto list = v["data"].getArray())
                for (auto& m : *list)
                    if (auto model = parseModel (m); model.url.isNotEmpty()
                                                      && std::none_of (models.begin(), models.end(), [&model] (auto& other) { return other.id == model.id; }))
                        models.push_back (model);
        }

        return models;
    }

    juce::File findDownloaded (const juce::File& folder, juce::int64 toneId, juce::int64 modelId) const
    {
        for (auto& f : folder.findChildFiles (juce::File::findFiles, false, "*.json"))
        {
            const auto file = f.getSiblingFile (f.getFileNameWithoutExtension());

            if (const auto source = Source::fromJson (f.loadFileAsString()); source.tone.id == toneId && source.model.id == modelId && file.existsAsFile())
                return file;
        }

        return {};
    }

    juce::File download (const Tone& tone, Model model, Status& s)
    {
        if (! tone.isPlayable())
        {
            s.error = "Ondaria non sa suonare il formato " + tone.getFormatName();
            return {};
        }

        if (model.id == 0)
        {
            const auto models = getModels (tone, s);

            if (! s.ok())
                return {};

            if (models.empty())
            {
                s.error = tone.title + ": su TONE3000 non ci sono file da scaricare";
                return {};
            }

            model = models.front();
        }

        const auto folder = tone.isCabinet() ? config.cabinetsFolder : config.modelsFolder;

        if (auto there = findDownloaded (folder, tone.id, model.id); there != juce::File())
            return there;

        const auto a = get (model.url, largestFile, s);

        if (! s.ok())
            return {};

        const auto* bytes = static_cast<const char*> (a.body.getData());
        const auto startsWith = [&] (const char* magic) { return a.body.getSize() > 16 && std::memcmp (bytes, magic, 4) == 0; };
        const char* extension = tone.format == "nam" ? (dsp::NamModel::readInfo (bytes, a.body.getSize()) ? ".nam" : nullptr)
                                 : startsWith ("RIFF") ? ".wav" : startsWith ("FORM") ? ".aiff" : startsWith ("fLaC") ? ".flac" : nullptr;

        if (extension == nullptr)
        {
            s.error = tone.title + text (": il file scaricato non \xc3\xa8 quello che mi aspettavo");
            return {};
        }

        const auto name = model.name.isEmpty() || model.name == tone.title ? tone.title
                            : model.name.containsIgnoreCase (tone.title) ? model.name : tone.title + " - " + model.name;
        const auto file = namlibrary::store (folder, name, extension, a.body, Source { tone, model }.toJson());

        if (file == juce::File())
            s.error = "Non riesco a scrivere in " + folder.getFullPathName();

        return file;
    }

    juce::Image getImage (const juce::String& url, bool keep, Status& s)
    {
        const auto kept = config.privateFolder.getChildFile ("Immagini").getChildFile (juce::SHA256 (url.toUTF8()).toHexString().substring (0, 32));
        juce::MemoryBlock data;

        if (! kept.existsAsFile() || ! kept.loadFileAsData (data))
        {
            // Le immagini sono pubbliche: l'accesso non serve
            auto a = follow (url, {}, largestImage);

            if (! a.ok())
            {
                s = explain (a);
                return {};
            }

            data = std::move (a.body);
        }

        auto image = juce::ImageFileFormat::loadFrom (data.getData(), data.getSize());

        if (! image.isValid())
        {
            s.error = "Immagine non leggibile";
            return {};
        }

        if (keep && ! kept.existsAsFile() && kept.getParentDirectory().createDirectory().wasOk())
            kept.replaceWithData (data.getData(), data.getSize());

        if (const int side = juce::jmax (image.getWidth(), image.getHeight()); side > longestImageSide)
            image = image.rescaled (juce::jmax (1, image.getWidth() * longestImageSide / side), juce::jmax (1, image.getHeight() * longestImageSide / side),
                                    juce::Graphics::highResamplingQuality);

        return image;
    }

    //==============================================================================
    /** Aspetta che il browser torni qui con la scelta. */
    Tone choose (const juce::String& format, const juce::String& gears, int version, Status& s)
    {
        if (! canUseHttps())
        {
            s = explain ({});
            return {};
        }

        const auto finished = [this, version] { return stopped || version != choiceVersion; };
        juce::StreamingSocket listener;
        bool listening = false;

        // Solo questo computer puo' collegarsi. Porte fisse, se libere: si possono registrare sul sito
        for (int port : { 47833, 47834, 47835, 0 })
            if (! listening)
                listening = listener.createListener (port, "127.0.0.1");

        if (! listening)
        {
            s.error = "Non riesco ad aspettare la risposta del browser";
            return {};
        }

        const auto verifier = randomText(), expected = randomText();
        const auto challenge = juce::SHA256 (verifier.toUTF8()).getRawData();
        const auto redirect = "http://127.0.0.1:" + juce::String (listener.getBoundPort()) + callbackPath;

        juce::StringArray fields { formField ("client_id", config.key), formField ("redirect_uri", redirect), "response_type=code",
                                   formField ("code_challenge", base64Url (challenge.getData(), challenge.getSize())), "code_challenge_method=S256",
                                   formField ("state", expected), "prompt=select_tone", "preview=true", formField ("format", format) };

        if (format == "nam")
            fields.add ("architecture=2");

        if (gears.isNotEmpty())
            fields.add (formField ("gears", gears));

        const auto address = config.address + "/api/v1/oauth/authorize?" + fields.joinIntoString ("&");

        {
            const juce::ScopedLock sl (choiceLock);
            choiceAddress = address;
        }

        openBrowser (version);
        const auto end = juce::Time::getMillisecondCounterHiRes() + 20.0 * 60000.0;

        while (! finished() && juce::Time::getMillisecondCounterHiRes() < end)
        {
            if (listener.waitUntilReady (true, 200) != 1)
                continue;

            std::unique_ptr<juce::StreamingSocket> connection (listener.waitForNextConnection());

            if (connection == nullptr)
                continue;

            const auto request = readRequest (*connection, finished);
            const auto target = request.fromFirstOccurrenceOf (" ", false, false).upToFirstOccurrenceOf (" ", false, false);

            if (! request.startsWith ("GET ") || target.upToFirstOccurrenceOf ("?", false, false) != callbackPath)
            {
                reply (*connection, "404 Not Found", {});
                continue;
            }

            juce::StringPairArray values;

            for (auto& field : juce::StringArray::fromTokens (target.fromFirstOccurrenceOf ("?", false, false), "&", {}))
                values.set (field.upToFirstOccurrenceOf ("=", false, false), juce::URL::removeEscapeChars (field.fromFirstOccurrenceOf ("=", false, false)));

            // Una risposta che non ha chiesto Ondaria: si ignora e si continua ad aspettare
            if (values["state"] != expected)
            {
                reply (*connection, "400 Bad Request", page ("Richiesta non valida", "Torna a Ondaria e riprova."));
                continue;
            }

            const auto code = values["code"];
            const bool cancelled = values["canceled"] == "true" || values["error"] == "access_denied";
            const bool good = ! cancelled && code.isNotEmpty() && values["tone_id"].isNotEmpty();
            reply (*connection, "200 OK", good ? page ("Fatto", "Il suono sta arrivando in Ondaria. Puoi chiudere questa pagina.")
                                               : page ("Nessun suono scelto", "Puoi chiudere questa pagina e tornare a Ondaria."));
            connection->close();
            listener.close();

            if (code.isNotEmpty())
            {
                const auto a = send (config.address + "/api/v1/oauth/token",
                                     formField ("grant_type", "authorization_code") + "&" + formField ("code", code) + "&" + formField ("code_verifier", verifier)
                                       + "&" + formField ("redirect_uri", redirect) + "&" + formField ("client_id", config.key), {}, largestAnswer);
                const juce::ScopedLock sl (tokensLock);

                if (! keepTokens (a) && good)
                {
                    s = a.status == 0 ? explain (a) : Status { "TONE3000 non ha accettato l'accesso: riprova" };
                    return {};
                }
            }

            if (cancelled)
            {
                s.cancelled = true;
                return {};
            }

            if (! good)
            {
                s.error = "TONE3000 non ha completato la scelta: riprova";
                return {};
            }

            const auto tone = Tone::fromVar (getJson ("tones/" + juce::String (values["tone_id"].getLargeIntValue()), s));

            if (s.ok() && tone.id == 0)
                s.error = "TONE3000 ha mandato una risposta che non capisco";

            return tone;
        }

        if (finished())
            s.cancelled = true;
        else
            s.error = "Ho smesso di aspettare la scelta nel browser";

        return {};
    }

    template <typename Finished>
    static juce::String readRequest (juce::StreamingSocket& connection, const Finished& finished)
    {
        juce::MemoryBlock data;
        const auto end = juce::Time::getMillisecondCounterHiRes() + 2000.0;

        while (! finished() && data.getSize() < 16384 && juce::Time::getMillisecondCounterHiRes() < end)
        {
            const int ready = connection.waitUntilReady (true, 100);

            if (ready == 0)
                continue;

            char buffer[2048];
            const int num = ready < 0 ? -1 : connection.read (buffer, (int) sizeof (buffer), false);

            if (num <= 0)
                break;

            data.append (buffer, (size_t) num);

            if (data.toString().contains ("\r\n\r\n"))
                break;
        }

        return data.toString();
    }

    static void reply (juce::StreamingSocket& connection, const juce::String& status, const juce::String& html)
    {
        const auto answer = "HTTP/1.1 " + status + "\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\nReferrer-Policy: no-referrer\r\nConnection: close\r\nContent-Length: "
                              + juce::String (html.getNumBytesAsUTF8()) + "\r\n\r\n" + html;
        connection.write (answer.toRawUTF8(), (int) answer.getNumBytesAsUTF8());
    }

    /** Dal thread dei messaggi: su Windows aprire un programma da un altro thread puo' fallire. */
    void openBrowser (int version)
    {
        juce::MessageManager::callAsync ([weak = weakSelf, version]
        {
            if (auto self = weak.lock(); self != nullptr && ! self->stopped && version == self->choiceVersion)
            {
                juce::String address;
                {
                    const juce::ScopedLock sl (self->choiceLock);
                    address = self->choiceAddress;
                }

                if (address.isNotEmpty())
                    self->config.openBrowser (address);
            }
        });
    }

    const Config config;
    std::weak_ptr<State> weakSelf;

    juce::CriticalSection streamsLock;
    juce::Array<juce::WebInputStream*> streams;
    std::atomic<bool> stopped { false };

    juce::CriticalSection tokensLock;           // preso anche durante il rinnovo: mai dal thread dei messaggi
    juce::String access, refresh;
    juce::int64 expires = 0;
    std::atomic<bool> signedIn { false };

    juce::CriticalSection choiceLock;
    juce::String choiceAddress;
    std::atomic<int> choiceVersion { 0 };
    bool choosing = false;                      // solo thread dei messaggi
};

//==============================================================================
Client::Client (Config c)
    : state (std::make_shared<State> (std::move (c))),
      work (juce::ThreadPoolOptions().withThreadName ("TONE3000").withNumberOfThreads (4)),
      browser (juce::ThreadPoolOptions().withThreadName ("TONE3000 browser").withNumberOfThreads (1))
{
    state->weakSelf = state;
}

Client::~Client()
{
    state->stop();
    browser.removeAllJobs (true, 10000);
    work.removeAllJobs (true, 10000);
}

Config Client::getDefaultConfig (te::Engine& engine)
{
    Config c;
    c.key = juce::SystemStats::getEnvironmentVariable ("ONDARIA_TONE3000_KEY", publishableKey);
    c.address = juce::SystemStats::getEnvironmentVariable ("ONDARIA_TONE3000_URL", c.address);
    c.modelsFolder = namlibrary::getFolder (engine).getChildFile ("TONE3000");
    c.cabinetsFolder = namlibrary::getCabinetsFolder (engine).getChildFile ("TONE3000");
    c.privateFolder = engine.getPropertyStorage().getAppPrefsFolder().getChildFile ("TONE3000");
    c.openBrowser = [] (const juce::String& address) { return juce::URL::createWithoutParsing (address).launchInDefaultBrowser(); };
    return c;
}

void ignoreBrokenPipes()
{
   #if ! defined (_WIN32)
    sigset_t signals;
    sigemptyset (&signals);
    sigaddset (&signals, SIGPIPE);
    pthread_sigmask (SIG_BLOCK, &signals, nullptr);
   #endif
}

template <typename Type, typename Job>
void Client::run (juce::ThreadPool& pool, Callback<Type> callback, Job&& job)
{
    pool.addJob ([s = state, callback = std::move (callback), job = std::forward<Job> (job)]() mutable
    {
        ignoreBrokenPipes();

        if (s->stopped)
            return;

        Status status;
        Type result = job (*s, status);

        juce::MessageManager::callAsync ([weak = std::weak_ptr<State> (s), callback = std::move (callback), status, result = std::move (result)]
        {
            if (auto alive = weak.lock(); alive != nullptr && ! alive->stopped && callback != nullptr)
                callback (status, result);
        });
    });
}

bool Client::isAvailable() const        { return state->config.key.isNotEmpty(); }
bool Client::isSignedIn() const         { return state->signedIn; }
bool Client::isChoosing() const         { return state->choosing; }

void Client::signOut()
{
    cancelChoosing();
    state->signedIn = false;
    run<bool> (work, nullptr, [] (State& s, Status&)
    {
        const juce::ScopedLock sl (s.tokensLock);
        s.forgetTokens();
        return true;
    });
}

void Client::chooseInBrowser (const juce::String& format, const juce::String& gears, Callback<Tone> callback)
{
    const int version = ++state->choiceVersion;
    state->choosing = true;
    {
        const juce::ScopedLock sl (state->choiceLock);
        state->choiceAddress = {};
    }

    run<Tone> (browser, [this, version, callback = std::move (callback)] (const Status& s, const Tone& tone)
    {
        // Annullata mentre arrivava la risposta
        if (version != state->choiceVersion)
            return callback (Status { {}, false, true }, {});

        state->choosing = false;
        callback (s, tone);
    }, [format, gears, version] (State& s, Status& status) { return s.choose (format, gears, version, status); });
}

void Client::reopenBrowser()
{
    if (state->choosing)
        state->openBrowser (state->choiceVersion);
}

void Client::cancelChoosing()
{
    ++state->choiceVersion;
    state->choosing = false;
}

void Client::getUser (Callback<User> callback)
{
    run<User> (work, std::move (callback), [] (State& s, Status& status) { return parseUser (s.getJson ("user", status)); });
}

void Client::getTones (List list, Callback<std::vector<Tone>> callback)
{
    run<std::vector<Tone>> (work, std::move (callback), [list] (State& s, Status& status)
    {
        const char* names[] = { "favorited?page_size=100", "downloaded?page_size=100", "created?page_size=100", "trending", "latest" };
        const auto v = s.getJson ("tones/" + juce::String (names[(int) list]), status);
        std::vector<Tone> tones;

        if (auto a = v["data"].getArray())
            for (auto& t : *a)
                if (auto tone = Tone::fromVar (t); tone.id != 0 && tone.isPlayable())
                    tones.push_back (tone);

        return tones;
    });
}

void Client::getModels (const Tone& tone, Callback<std::vector<Model>> callback)
{
    run<std::vector<Model>> (work, std::move (callback), [tone] (State& s, Status& status) { return s.getModels (tone, status); });
}

void Client::download (const Tone& tone, const Model& model, Callback<juce::File> callback)
{
    run<juce::File> (work, std::move (callback), [tone, model] (State& s, Status& status) { return s.download (tone, model, status); });
}

void Client::getImage (const juce::String& url, bool keep, Callback<juce::Image> callback)
{
    run<juce::Image> (work, std::move (callback), [url, keep] (State& s, Status& status) { return s.getImage (url, keep, status); });
}

} // namespace sonora::tone3000
