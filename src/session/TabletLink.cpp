/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "TabletLink.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bitset>
#include <cmath>
#include <cstring>
#include <random>

#if JUCE_WINDOWS
 #include <winsock2.h>
 #include <ws2tcpip.h>
 #include <iphlpapi.h>
 #pragma comment (lib, "iphlpapi.lib")
#else
 #include <arpa/inet.h>
 #include <ifaddrs.h>
 #include <net/if.h>
 #include <netinet/in.h>
#endif

namespace sonora::tablet
{

namespace
{
    constexpr int maxTablets = 4, maxConnections = 12;
    constexpr int maxRequestSize = 8192, maxMessageSize = 512;
    constexpr double silenceMs = 5000.0;        // il tablet si fa sentire ogni secondo

    double nowMs()      { return juce::Time::getMillisecondCounterHiRes(); }

    bool isPrivate (juce::uint32 ip)
    {
        const auto a = ip >> 24, b = (ip >> 16) & 0xff;
        return a == 10 || (a == 172 && b >= 16 && b < 32) || (a == 192 && b == 168) || (a == 169 && b == 254);
    }

    juce::String toText (juce::uint32 ip)
    {
        return juce::IPAddress (ip).toString();
    }

    std::array<juce::uint8, 20> sha1 (const juce::String& text)
    {
        const auto rotate = [] (juce::uint32 v, int n) { return (v << n) | (v >> (32 - n)); };
        const auto length = text.getNumBytesAsUTF8();
        std::vector<juce::uint8> data (text.toRawUTF8(), text.toRawUTF8() + length);
        data.push_back (0x80);

        while (data.size() % 64 != 56)
            data.push_back (0);

        for (int i = 7; i >= 0; --i)
            data.push_back ((juce::uint8) (((juce::uint64) length * 8) >> (8 * i)));

        juce::uint32 h[5] { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0 };

        for (size_t block = 0; block < data.size(); block += 64)
        {
            juce::uint32 w[80];

            for (size_t i = 0; i < 16; ++i)
                w[i] = juce::ByteOrder::bigEndianInt (data.data() + block + 4 * i);

            for (int i = 16; i < 80; ++i)
                w[i] = rotate (w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);

            auto a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];

            for (int i = 0; i < 80; ++i)
            {
                const auto f = i < 20 ? (b & c) | (~b & d) : i < 40 ? b ^ c ^ d : i < 60 ? (b & c) | (b & d) | (c & d) : b ^ c ^ d;
                const auto k = i < 20 ? 0x5a827999u : i < 40 ? 0x6ed9eba1u : i < 60 ? 0x8f1bbcdcu : 0xca62c1d6u;
                const auto next = rotate (a, 5) + f + e + k + w[i];
                e = d; d = c; c = rotate (b, 30); b = a; a = next;
            }

            h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
        }

        std::array<juce::uint8, 20> result;

        for (size_t i = 0; i < 20; ++i)
            result[i] = (juce::uint8) (h[i / 4] >> (24 - 8 * (i % 4)));

        return result;
    }

    juce::String createKey()
    {
        // Dal sistema: chi e' sulla stessa rete non deve poterla indovinare
        std::random_device random;
        juce::String key;

        for (int i = 0; i < 4; ++i)
            key += juce::String::toHexString ((int) random()).paddedLeft ('0', 8);

        return key;
    }

    juce::String headerOf (const juce::StringArray& lines, const juce::String& name)
    {
        for (int i = 1; i < lines.size(); ++i)
            if (lines[i].upToFirstOccurrenceOf (":", false, false).trim().equalsIgnoreCase (name))
                return lines[i].fromFirstOccurrenceOf (":", false, false).trim();

        return {};
    }
}

juce::String acceptKeyFor (const juce::String& key)
{
    const auto hash = sha1 (key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11");
    return juce::Base64::toBase64 (hash.data(), hash.size());
}

juce::String describe (Address::Kind k)
{
    return k == Address::Kind::usb ? "Cavo USB" : k == Address::Kind::wifi ? "Wi-Fi" : "Altra rete";
}

//==============================================================================
std::vector<Address> findAddresses()
{
    std::vector<Address> found;

   #if JUCE_WINDOWS
    ULONG size = 32768;
    std::vector<juce::uint8> buffer (size);
    auto* first = reinterpret_cast<IP_ADAPTER_ADDRESSES*> (buffer.data());
    auto result = GetAdaptersAddresses (AF_INET, 0, nullptr, first, &size);

    if (result == ERROR_BUFFER_OVERFLOW)
    {
        buffer.resize (size);
        first = reinterpret_cast<IP_ADAPTER_ADDRESSES*> (buffer.data());
        result = GetAdaptersAddresses (AF_INET, 0, nullptr, first, &size);
    }

    for (auto* a = result == NO_ERROR ? first : nullptr; a != nullptr; a = a->Next)
    {
        if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK)
            continue;

        const juce::String name (a->Description);

        if (name.containsIgnoreCase ("Hyper-V") || name.containsIgnoreCase ("VirtualBox") || name.containsIgnoreCase ("VMware"))
            continue;

        const auto kind = a->IfType == IF_TYPE_IEEE80211 ? Address::Kind::wifi
                        : name.containsIgnoreCase ("NDIS") || name.containsIgnoreCase ("NCM") ? Address::Kind::usb : Address::Kind::other;

        for (auto* u = a->FirstUnicastAddress; u != nullptr; u = u->Next)
            if (const auto ip = ntohl (reinterpret_cast<sockaddr_in*> (u->Address.lpSockaddr)->sin_addr.s_addr); isPrivate (ip))
                found.push_back ({ toText (ip), kind });
    }
   #else
    ifaddrs* list = nullptr;

    if (getifaddrs (&list) != 0)
        return found;

    for (auto* a = list; a != nullptr; a = a->ifa_next)
    {
        if (a->ifa_addr == nullptr || a->ifa_addr->sa_family != AF_INET || (a->ifa_flags & IFF_UP) == 0 || (a->ifa_flags & IFF_LOOPBACK) != 0)
            continue;

        const juce::String name (a->ifa_name);
        const auto ip = ntohl (reinterpret_cast<sockaddr_in*> (a->ifa_addr)->sin_addr.s_addr);

        // Reti finte di macchine virtuali, contenitori e VPN: il tablet non ci arriva
        const bool isVirtual = name.startsWith ("docker") || name.startsWith ("veth") || name.startsWith ("br-")
                                 || name.startsWith ("virbr") || name.startsWith ("tun") || name.startsWith ("wg");

        if (isVirtual || ! isPrivate (ip))
            continue;

        const juce::File device ("/sys/class/net/" + name);
        const auto driver = device.getChildFile ("device/driver").getLinkedTarget().getFileName();
        const bool tethered = driver == "rndis_host" || driver == "cdc_ncm" || driver == "cdc_ether" || name.startsWith ("usb");

        found.push_back ({ toText (ip), tethered ? Address::Kind::usb
                                      : name.startsWith ("wl") || device.getChildFile ("wireless").exists() ? Address::Kind::wifi
                                                                                                            : Address::Kind::other });
    }

    freeifaddrs (list);
   #endif

    const auto order = [] (Address::Kind k) { return k == Address::Kind::usb ? 0 : k == Address::Kind::wifi ? 1 : 2; };
    std::stable_sort (found.begin(), found.end(), [&] (auto& a, auto& b) { return order (a.kind) < order (b.kind); });
    return found;
}

//==============================================================================
struct Server::Shared
{
    struct File
    {
        juce::String type;
        const void* data;
        size_t size;
    };

    std::map<juce::String, File> files;
    std::function<void (const juce::MidiMessage&)> onNote;
    std::function<void (const juce::String&)> onCommand;        // solo thread dei messaggi
    const juce::String key = createKey();

    std::atomic<int> tablets { 0 };
    std::atomic<int> stateVersion { 0 };

    juce::CriticalSection lock;
    juce::String state;
    std::map<Address::Kind, Measurement> measurements;

    juce::String getState()
    {
        const juce::ScopedLock sl (lock);
        return state;
    }
};

//==============================================================================
/** Una richiesta: un file, oppure il WebSocket finche' il tablet resta collegato. */
class Server::Connection final : public juce::Thread
{
public:
    Connection (std::unique_ptr<juce::StreamingSocket> s, std::shared_ptr<Shared> sh)
        : Thread ("Ondaria tablet"), socket (std::move (s)), shared (std::move (sh))
    {
        // Le note passano di qui: non devono aspettare il disegno della finestra
        startThread (Priority::high);
    }

    ~Connection() override
    {
        // Di solito finisce da solo; chiudere il socket sveglia chi sta ancora aspettando dati
        if (! stopThread (500))
        {
            socket->close();
            stopThread (-1);
        }
    }

    void run() override
    {
        juce::String request;

        if (! readRequest (request))
            return;

        const auto lines = juce::StringArray::fromLines (request);
        const auto target = lines[0].fromFirstOccurrenceOf (" ", false, false).upToFirstOccurrenceOf (" ", false, false);
        const auto path = target.upToFirstOccurrenceOf ("?", false, false);

        if (! lines[0].startsWith ("GET "))
            return reply ("405 Method Not Allowed", {});

        if (path == "/ws")
            return serveTablet (lines, target.fromFirstOccurrenceOf ("?k=", false, false));

        if (auto file = shared->files.find (path); file != shared->files.end())
            return reply ("200 OK", file->second);

        reply ("404 Not Found", {});
    }

private:
    bool readRequest (juce::String& request)
    {
        juce::MemoryOutputStream data;
        const auto end = nowMs() + 3000.0;

        while (! threadShouldExit() && nowMs() < end && data.getDataSize() < (size_t) maxRequestSize)
        {
            const int ready = socket->waitUntilReady (true, 100);

            if (ready == 0)
                continue;

            // Un byte alla volta: dopo la richiesta possono gia' arrivare i messaggi
            char c;

            if (ready < 0 || socket->read (&c, 1, false) != 1)
                return false;

            data.writeByte (c);

            if (c == '\n' && data.getDataSize() >= 4
                 && std::memcmp (static_cast<const char*> (data.getData()) + data.getDataSize() - 4, "\r\n\r\n", 4) == 0)
            {
                request = data.toUTF8();
                return true;
            }
        }

        return false;
    }

    bool write (const void* data, size_t size)
    {
        auto* p = static_cast<const char*> (data);

        while (size > 0)
        {
            const int num = threadShouldExit() ? -1 : socket->write (p, (int) size);

            if (num <= 0)
                return false;

            p += num;
            size -= (size_t) num;
        }

        return true;
    }

    void reply (const juce::String& status, const Shared::File& file)
    {
        const auto header = "HTTP/1.1 " + status + "\r\nContent-Type: " + (file.type.isEmpty() ? juce::String ("text/plain") : file.type)
                              + "\r\nCache-Control: no-store\r\nReferrer-Policy: no-referrer\r\nX-Content-Type-Options: nosniff"
                                "\r\nConnection: close\r\nContent-Length: " + juce::String ((juce::int64) file.size) + "\r\n\r\n";

        if (write (header.toRawUTF8(), header.getNumBytesAsUTF8()))
            write (file.data, file.size);
    }

    //==============================================================================
    void serveTablet (const juce::StringArray& lines, const juce::String& key)
    {
        const auto host = headerOf (lines, "Host");

        // La pagina deve venire da qui, e con la chiave del codice
        if (key != shared->key || headerOf (lines, "Origin") != "http://" + host)
            return reply ("403 Forbidden", {});

        const auto socketKey = headerOf (lines, "Sec-WebSocket-Key");

        if (! headerOf (lines, "Upgrade").equalsIgnoreCase ("websocket") || socketKey.isEmpty())
            return reply ("400 Bad Request", {});

        if (++shared->tablets > maxTablets)
        {
            --shared->tablets;
            return reply ("503 Service Unavailable", {});
        }

        const auto header = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: "
                              + acceptKeyFor (socketKey) + "\r\n\r\n";

        if (write (header.toRawUTF8(), header.getNumBytesAsUTF8()))
        {
            const auto ip = host.upToFirstOccurrenceOf (":", false, false);

            for (auto& a : findAddresses())
                if (a.ip == ip)
                    kind = a.kind;

            if (send ("k " + describe (kind)))
                listen();
        }

        // Se la rete cade a meta' di una nota, la nota non resta appesa
        for (int note = 0; note < 128; ++note)
            if (held[(size_t) note])
                play (juce::MidiMessage::noteOff (1, note));

        --shared->tablets;
    }

    void listen()
    {
        int sentVersion = -1;
        auto lastHeard = nowMs();

        while (! threadShouldExit() && nowMs() - lastHeard < silenceMs)
        {
            if (const int version = shared->stateVersion; version != sentVersion)
            {
                sentVersion = version;

                if (const auto state = shared->getState(); state.isNotEmpty() && ! send (state))
                    return;
            }

            const int ready = socket->waitUntilReady (true, 50);

            if (ready < 0 || (ready > 0 && ! receive()))
                return;

            if (ready > 0)
                lastHeard = nowMs();
        }
    }

    bool readFully (void* data, int size)       { return socket->read (data, size, true) == size; }

    bool receive()
    {
        juce::uint8 head[2];

        if (! readFully (head, 2))
            return false;

        const bool whole = (head[0] & 0x80) != 0, masked = (head[1] & 0x80) != 0;
        const int type = head[0] & 0x0f;
        int size = head[1] & 0x7f;

        if (size == 126)
        {
            juce::uint8 longer[2];

            if (! readFully (longer, 2))
                return false;

            size = longer[0] << 8 | longer[1];
        }

        juce::uint8 mask[4];

        // La nostra pagina manda solo messaggi corti e interi
        if (! whole || ! masked || size > maxMessageSize || ! readFully (mask, 4))
            return false;

        char data[maxMessageSize];

        if (size > 0 && ! readFully (data, size))
            return false;

        for (int i = 0; i < size; ++i)
            data[i] = (char) (data[i] ^ mask[i % 4]);

        if (type == 9)
            return send (data, (size_t) size, 10);

        if (type == 1)
            return handle (juce::String::fromUTF8 (data, size));

        return type == 10;
    }

    bool send (const juce::String& text)        { return send (text.toRawUTF8(), text.getNumBytesAsUTF8(), 1); }

    bool send (const void* data, size_t size, int type)
    {
        // Tutto in una scrittura: due pacchetti arriverebbero piu' tardi di uno
        juce::MemoryOutputStream frame;
        frame.writeByte ((char) (0x80 | type));

        if (size < 126)
        {
            frame.writeByte ((char) size);
        }
        else
        {
            jassert (size < 65536);
            frame.writeByte (126);
            frame.writeShortBigEndian ((short) size);
        }

        frame.write (data, size);
        return write (frame.getData(), frame.getDataSize());
    }

    bool handle (const juce::String& message)
    {
        const auto words = juce::StringArray::fromTokens (message, " ", {});
        const auto& what = words[0];

        if (what == "p")
            return send (message);

        if (what == "n" || what == "f")
        {
            const int note = words[1].getIntValue();

            if (words.size() < 2 || ! juce::isPositiveAndBelow (note, 128))
                return true;

            const float force = words[2].getFloatValue();

            if (what == "n" && std::isfinite (force))
                play (juce::MidiMessage::noteOn (1, note, juce::jlimit (0.01f, 1.0f, force)));
            else if (held[(size_t) note])
                play (juce::MidiMessage::noteOff (1, note));
        }
        else if (what == "m")
        {
            const Measurement m { words[1].getDoubleValue(), words[2].getDoubleValue() };

            if (std::isfinite (m.usual) && std::isfinite (m.worst) && m.usual >= 0.0 && m.worst < 60000.0)
            {
                const juce::ScopedLock sl (shared->lock);
                shared->measurements[kind] = m;
            }
        }
        else if (what == "c")
        {
            juce::MessageManager::callAsync ([weak = std::weak_ptr<Shared> (shared), command = words[1]]
            {
                if (auto s = weak.lock(); s != nullptr && s->onCommand != nullptr)
                    s->onCommand (command);
            });
        }

        return true;
    }

    void play (const juce::MidiMessage& m)
    {
        held[(size_t) m.getNoteNumber()] = m.isNoteOn();

        if (shared->onNote != nullptr)
            shared->onNote (m);
    }

    std::unique_ptr<juce::StreamingSocket> socket;
    std::shared_ptr<Shared> shared;
    std::bitset<128> held;
    Address::Kind kind = Address::Kind::other;
};

//==============================================================================
class Server::Listener final : public juce::Thread
{
public:
    explicit Listener (std::shared_ptr<Shared> s) : Thread ("Ondaria tablet: ascolto"), shared (std::move (s)) {}

    ~Listener() override
    {
        stopThread (-1);
        connections.clear();
    }

    bool open (bool localOnly)
    {
        // Una porta fissa, se libera: la pagina gia' aperta si ricollega da sola
        for (int port : { 8420, 8421, 8422, 0 })
            if (socket.createListener (port, localOnly ? "127.0.0.1" : ""))
                return startThread();

        return false;
    }

    int getPort() const     { return socket.getBoundPort(); }

    void run() override
    {
        while (! threadShouldExit())
        {
            std::erase_if (connections, [] (auto& c) { return ! c->isThreadRunning(); });

            const int ready = socket.waitUntilReady (true, 200);

            if (ready < 0)
                wait (200);

            if (ready <= 0)
                continue;

            if (std::unique_ptr<juce::StreamingSocket> s { socket.waitForNextConnection() })
                if (connections.size() < (size_t) maxConnections)
                    connections.push_back (std::make_unique<Connection> (std::move (s), shared));
        }
    }

private:
    std::shared_ptr<Shared> shared;
    juce::StreamingSocket socket;
    std::vector<std::unique_ptr<Connection>> connections;       // solo da run, e dopo che e' finito
};

//==============================================================================
Server::Server (bool local) : shared (std::make_shared<Shared>()), localOnly (local) {}
Server::~Server()                       { stop(); }

void Server::addFile (const juce::String& path, const juce::String& type, const void* data, size_t size)
{
    jassert (! isRunning());
    shared->files[path] = { type, data, size };
}

bool Server::start()
{
    if (isRunning())
        return true;

    shared->onNote = onNote;
    shared->onCommand = onCommand;

    auto l = std::make_unique<Listener> (shared);

    if (! l->open (localOnly))
        return false;

    listener = std::move (l);
    return true;
}

void Server::stop()
{
    listener = nullptr;
    shared->onCommand = nullptr;        // uno in coda non deve arrivare a chi non c'e' piu'
}

bool Server::isRunning() const          { return listener != nullptr; }
int Server::getPort() const             { return listener != nullptr ? listener->getPort() : 0; }
int Server::getNumTablets() const       { return shared->tablets; }

juce::String Server::getUrl (const juce::String& ip) const
{
    return "http://" + ip + ":" + juce::String (getPort()) + "/?k=" + shared->key;
}

void Server::setState (const juce::String& json)
{
    {
        const juce::ScopedLock sl (shared->lock);

        if (shared->state == json)
            return;

        shared->state = json;
    }

    ++shared->stateVersion;
}

std::optional<Measurement> Server::getMeasurement (Address::Kind kind) const
{
    const juce::ScopedLock sl (shared->lock);

    if (auto m = shared->measurements.find (kind); m != shared->measurements.end())
        return m->second;

    return {};
}

} // namespace sonora::tablet
