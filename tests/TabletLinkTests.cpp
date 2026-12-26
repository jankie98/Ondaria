/*
    Sonora - test del collegamento con il tablet.

    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include <tracktion_engine/tracktion_engine.h>

#include "session/TabletLink.h"

namespace
{

/** Un tablet finto: parla HTTP e WebSocket come il browser. */
struct FakeTablet
{
    explicit FakeTablet (int port) : host ("127.0.0.1:" + juce::String (port)) { connected = socket.connect ("127.0.0.1", port, 2000); }

    juce::String get (const juce::String& target, const juce::String& headers = {})
    {
        const auto request = "GET " + target + " HTTP/1.1\r\nHost: " + host + "\r\n" + headers + "\r\n";
        socket.write (request.toRawUTF8(), (int) request.getNumBytesAsUTF8());

        juce::String answer;

        for (char c = 0; ! answer.endsWith ("\r\n\r\n") && socket.waitUntilReady (true, 2000) == 1 && socket.read (&c, 1, true) == 1;)
            answer << juce::String::charToString ((juce::juce_wchar) c);

        return answer;
    }

    juce::String join (const juce::String& key, const juce::String& origin = {})
    {
        return get ("/ws?k=" + key, "Origin: " + (origin.isEmpty() ? "http://" + host : origin)
                                      + "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n");
    }

    void send (const juce::String& text)
    {
        const juce::uint8 mask[] { 1, 2, 3, 4 };
        juce::MemoryOutputStream frame;
        frame.writeByte ((char) 0x81);
        frame.writeByte ((char) (0x80 | text.length()));
        frame.write (mask, 4);

        for (int i = 0; i < text.length(); ++i)
            frame.writeByte ((char) ((juce::uint8) text[i] ^ mask[i % 4]));

        socket.write (frame.getData(), (int) frame.getDataSize());
    }

    juce::String receive()
    {
        juce::uint8 head[2];

        if (socket.waitUntilReady (true, 2000) != 1 || socket.read (head, 2, true) != 2)
            return {};

        char data[128];
        return socket.read (data, head[1], true) == head[1] ? juce::String::fromUTF8 (data, head[1]) : juce::String();
    }

    juce::StreamingSocket socket;
    juce::String host;
    bool connected = false;
};

struct TabletLinkTests final : public juce::UnitTest
{
    TabletLinkTests() : UnitTest ("Collegamento con il tablet", "Sonora") {}

    void runTest() override
    {
        namespace tablet = sonora::tablet;

        beginTest ("La chiave di risposta e' quella dello standard");
        expectEquals (tablet::acceptKeyFor ("dGhlIHNhbXBsZSBub25jZQ=="), juce::String ("s3pPLMBiTxaQ9kYGzzhZRbK+xOo="));

        juce::CriticalSection lock;
        std::vector<juce::MidiMessage> notes;
        const juce::String page ("ciao");

        tablet::Server server (true);
        server.addFile ("/", "text/html", page.toRawUTF8(), page.getNumBytesAsUTF8());
        server.onNote = [&] (const juce::MidiMessage& m) { const juce::ScopedLock sl (lock); notes.push_back (m); };
        server.setState ("{\"bpm\": 120}");

        const auto waitForNotes = [&] (size_t num)
        {
            for (int i = 0; i < 200; ++i, juce::Thread::sleep (10))
                if (const juce::ScopedLock sl (lock); notes.size() >= num)
                    return true;

            return false;
        };

        expect (server.start());
        const auto key = server.getUrl ("127.0.0.1").fromFirstOccurrenceOf ("?k=", false, false);
        expectEquals (key.length(), 32);

        beginTest ("Serve la pagina e nient'altro");
        expect (FakeTablet (server.getPort()).get ("/?k=" + key).startsWith ("HTTP/1.1 200"));
        expect (FakeTablet (server.getPort()).get ("/../CMakeLists.txt").startsWith ("HTTP/1.1 404"));

        beginTest ("Senza chiave, o da un'altra pagina, non ci si collega");
        expect (FakeTablet (server.getPort()).join ("sbagliata").startsWith ("HTTP/1.1 403"));
        expect (FakeTablet (server.getPort()).join (key, "http://altrove.example").startsWith ("HTTP/1.1 403"));
        expectEquals (server.getNumTablets(), 0);

        beginTest ("Note, eco e stato");
        {
            FakeTablet t (server.getPort());
            expect (t.connected);
            const auto answer = t.join (key);
            expect (answer.startsWith ("HTTP/1.1 101") && answer.contains ("s3pPLMBiTxaQ9kYGzzhZRbK+xOo="));
            expectEquals (t.receive(), juce::String ("k Altra rete"));
            expectEquals (t.receive(), juce::String ("{\"bpm\": 120}"));
            expectEquals (server.getNumTablets(), 1);

            t.send ("p 7");
            expectEquals (t.receive(), juce::String ("p 7"));

            t.send ("n 60 0.5");
            t.send ("f 60");
            t.send ("f 61");                // mai suonata: non arriva
            t.send ("n 200 0.5");           // fuori dalla tastiera
            t.send ("n 64 1");
            expect (waitForNotes (3));

            {
                const juce::ScopedLock sl (lock);
                expect (notes.size() == 3 && notes[0].isNoteOn() && notes[0].getNoteNumber() == 60 && notes[0].getVelocity() == 64
                         && notes[1].isNoteOff() && notes[1].getNoteNumber() == 60 && notes[2].isNoteOn() && notes[2].getNoteNumber() == 64);
            }

            t.send ("m 2.5 9");
            t.send ("p fatto");
            expectEquals (t.receive(), juce::String ("p fatto"));
            const auto m = server.getMeasurement (tablet::Address::Kind::other);
            expect (m.has_value() && m->usual == 2.5 && m->worst == 9.0);
        }

        beginTest ("Se il tablet sparisce la nota tenuta si spegne");
        expect (waitForNotes (4));

        {
            const juce::ScopedLock sl (lock);
            expect (notes.back().isNoteOff() && notes.back().getNoteNumber() == 64);
        }

        beginTest ("Spegnere scollega chi c'e'");
        {
            FakeTablet t (server.getPort());
            expect (t.join (key).startsWith ("HTTP/1.1 101"));
            const auto start = juce::Time::getMillisecondCounterHiRes();
            server.stop();
            expect (juce::Time::getMillisecondCounterHiRes() - start < 1500.0);
            expect (! server.isRunning() && server.getNumTablets() == 0);
        }
    }
};

static TabletLinkTests tabletLinkTests;

} // namespace
