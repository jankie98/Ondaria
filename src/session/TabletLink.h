/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_events/juce_events.h>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <vector>

/** Il collegamento con un tablet (o un telefono) sulla stessa rete: una pagina web servita da
    Ondaria, che manda note e comandi su un WebSocket. Sta qui solo il trasporto: cosa fare di
    note e comandi lo decide chi lo usa.

    Messaggi del tablet (testo): "n nota forza" suona, "f nota" lascia, "c comando",
    "p numero" chiede l'eco per misurare il ritardo, "m solito peggiore" ne riferisce l'esito,
    "h" dice che c'e' ancora. Da Ondaria: "p numero", "k rete" e lo stato come oggetto JSON. */
namespace sonora::tablet
{

/** Un indirizzo di questo computer a cui il tablet puo' collegarsi. */
struct Address
{
    enum class Kind { wifi, usb, other };

    juce::String ip;
    Kind kind = Kind::other;

    bool operator== (const Address& o) const        { return ip == o.ip && kind == o.kind; }
};

juce::String describe (Address::Kind);

/** Solo reti private; prima il cavo, poi il Wi-Fi, poi il resto. */
std::vector<Address> findAddresses();

/** Ritardo della rete misurato dal tablet, in ms, sola andata. */
struct Measurement
{
    double usual = 0.0, worst = 0.0;
};

/** L'intestazione Sec-WebSocket-Accept per una chiave (RFC 6455). */
juce::String acceptKeyFor (const juce::String& key);

class Server final
{
public:
    /** Con localOnly risponde solo a questo computer (per i test). */
    explicit Server (bool localOnly = false);
    ~Server();

    /** Pagina e caratteri da servire; prima di start. */
    void addFile (const juce::String& path, const juce::String& type, const void* data, size_t size);

    /** Una nota suonata o lasciata. Arriva dal thread della rete, subito: niente interfaccia qui. */
    std::function<void (const juce::MidiMessage&)> onNote;

    /** Un comando ("play", "stop"). Thread dei messaggi. */
    std::function<void (const juce::String&)> onCommand;

    bool start();
    void stop();
    bool isRunning() const;
    int getPort() const;

    /** L'indirizzo da aprire sul tablet, con la chiave: senza non ci si collega. */
    juce::String getUrl (const juce::String& ip) const;

    /** Lo stato da mostrare sul tablet (JSON): si manda solo quando cambia. */
    void setState (const juce::String& json);

    int getNumTablets() const;
    std::optional<Measurement> getMeasurement (Address::Kind) const;

private:
    class Listener;
    class Connection;
    struct Shared;

    std::shared_ptr<Shared> shared;
    std::unique_ptr<Listener> listener;
    const bool localOnly;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Server)
};

} // namespace sonora::tablet
