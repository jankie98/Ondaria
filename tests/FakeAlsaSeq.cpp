/*
    Sonora - una tastiera MIDI finta per i test, da collegare e scollegare.

    Qui si ridefiniscono le funzioni di libasound che JUCE chiama sul sequencer: il programma usa
    queste al posto delle sue. Quelle che leggono e scrivono le strutture restano le originali.

    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#include "FakeAlsaSeq.h"

#if defined (__linux__)

#include <alsa/asoundlib.h>
#include <sys/eventfd.h>
#include <unistd.h>

#include <algorithm>
#include <cstring>
#include <deque>
#include <mutex>
#include <utility>
#include <vector>

namespace
{

constexpr int ownClient = 128;
constexpr snd_seq_addr_t keyboard { 24, 0 };

struct Sequencer
{
    std::mutex mutex;
    std::deque<snd_seq_event_t> events;
    std::vector<int> connectedPorts;            // le porte nostre che ricevono dalla tastiera
    int nextPort = 0;
    bool plugged = false, refuseNext = false;
    int wake = eventfd (0, EFD_NONBLOCK);

    void push (snd_seq_event_t e)
    {
        events.push_back (e);
        const uint64_t one = 1;
        [[maybe_unused]] const auto written = write (wake, &one, sizeof (one));
    }

    void announce (snd_seq_event_type_t type)
    {
        snd_seq_event_t e {};
        e.type = type;
        e.data.addr = keyboard;
        push (e);
    }

    int disconnect (int port)
    {
        const std::scoped_lock sl (mutex);
        std::erase (connectedPorts, port);
        return 0;
    }
};

Sequencer& sequencer()
{
    static Sequencer s;
    return s;
}

int fillClient (int client, snd_seq_client_info_t* info)
{
    if (client != ownClient && ! (client == keyboard.client && sequencer().plugged))
        return -ENOENT;

    snd_seq_client_info_set_client (info, client);
    snd_seq_client_info_set_name (info, client == ownClient ? "Test" : "Tastiera finta");
    return 0;
}

int fillPort (int client, int port, snd_seq_port_info_t* info)
{
    if (client != keyboard.client || port != keyboard.port || ! sequencer().plugged)
        return -ENOENT;

    snd_seq_port_info_set_client (info, client);
    snd_seq_port_info_set_port (info, port);
    snd_seq_port_info_set_name (info, "Tastiera finta");
    snd_seq_port_info_set_capability (info, SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ);
   #if SND_LIB_VERSION >= ((1 << 16) | (2 << 8) | 10)
    snd_seq_port_info_set_direction (info, SND_SEQ_PORT_DIR_INPUT);
   #endif
    return 0;
}

} // namespace

namespace sonora::test::fakealsa
{

void plug()
{
    auto& s = sequencer();
    const std::scoped_lock sl (s.mutex);
    s.plugged = true;
    s.announce (SND_SEQ_EVENT_PORT_START);
}

void unplug()
{
    auto& s = sequencer();
    const std::scoped_lock sl (s.mutex);
    s.plugged = false;
    s.connectedPorts.clear();
    s.announce (SND_SEQ_EVENT_PORT_EXIT);
}

void refuseNextConnection()
{
    auto& s = sequencer();
    const std::scoped_lock sl (s.mutex);
    s.refuseNext = true;
}

void play (int note, bool on)
{
    auto& s = sequencer();
    const std::scoped_lock sl (s.mutex);

    for (auto port : s.connectedPorts)
    {
        snd_seq_event_t e {};
        e.type = on ? SND_SEQ_EVENT_NOTEON : SND_SEQ_EVENT_NOTEOFF;
        e.source = keyboard;
        e.dest = { ownClient, (unsigned char) port };
        e.data.note.note = (unsigned char) note;
        e.data.note.velocity = 100;
        s.push (e);
    }
}

} // namespace sonora::test::fakealsa

//==============================================================================
extern "C"
{

int snd_seq_open (snd_seq_t** handle, const char*, int, int)    { *handle = reinterpret_cast<snd_seq_t*> (&sequencer()); return 0; }
int snd_seq_close (snd_seq_t*)                                  { return 0; }
int snd_seq_nonblock (snd_seq_t*, int)                          { return 0; }
int snd_seq_client_id (snd_seq_t*)                              { return ownClient; }
int snd_seq_set_client_name (snd_seq_t*, const char*)           { return 0; }
int snd_seq_drain_output (snd_seq_t*)                           { return 0; }

int snd_seq_alloc_queue (snd_seq_t*)                                            { return 0; }
int snd_seq_free_queue (snd_seq_t*, int)                                        { return 0; }
int snd_seq_control_queue (snd_seq_t*, int, int, int, snd_seq_event_t*)         { return 0; }
int snd_seq_get_queue_status (snd_seq_t*, int, snd_seq_queue_status_t*)         { return -ENOENT; }

int snd_seq_poll_descriptors_count (snd_seq_t*, short)                          { return 1; }

int snd_seq_poll_descriptors (snd_seq_t*, pollfd* pfds, unsigned int, short events)
{
    pfds[0] = { sequencer().wake, events, 0 };
    return 1;
}

int snd_seq_event_input (snd_seq_t*, snd_seq_event_t** result)
{
    static thread_local snd_seq_event_t current;
    auto& s = sequencer();
    const std::scoped_lock sl (s.mutex);

    if (s.events.empty())
        return -EAGAIN;

    current = s.events.front();
    s.events.pop_front();

    if (uint64_t count; s.events.empty())
        [[maybe_unused]] const auto got = read (s.wake, &count, sizeof (count));

    *result = &current;
    return 1;
}

int snd_seq_event_input_pending (snd_seq_t*, int)
{
    auto& s = sequencer();
    const std::scoped_lock sl (s.mutex);
    return (int) s.events.size();
}

int snd_seq_free_event (snd_seq_event_t*)                       { return 0; }
int snd_seq_event_output_direct (snd_seq_t*, snd_seq_event_t*)  { return 0; }

int snd_seq_get_client_info (snd_seq_t*, snd_seq_client_info_t* info)                       { return fillClient (ownClient, info); }
int snd_seq_get_any_client_info (snd_seq_t*, int client, snd_seq_client_info_t* info)       { return fillClient (client, info); }
int snd_seq_get_any_port_info (snd_seq_t*, int client, int port, snd_seq_port_info_t* info) { return fillPort (client, port, info); }

int snd_seq_query_next_client (snd_seq_t*, snd_seq_client_info_t* info)
{
    return snd_seq_client_info_get_client (info) < keyboard.client ? fillClient (keyboard.client, info) : -ENOENT;
}

int snd_seq_query_next_port (snd_seq_t*, snd_seq_port_info_t* info)
{
    // Si parte da -1, che nella struttura e' un byte
    const auto next = (unsigned char) (snd_seq_port_info_get_port (info) + 1);
    return fillPort (snd_seq_port_info_get_client (info), next, info);
}

int snd_seq_create_simple_port (snd_seq_t*, const char*, unsigned int, unsigned int)
{
    auto& s = sequencer();
    const std::scoped_lock sl (s.mutex);
    return s.nextPort++;
}

int snd_seq_delete_simple_port (snd_seq_t*, int port)           { return sequencer().disconnect (port); }
int snd_seq_connect_from (snd_seq_t*, int, int, int)            { return 0; }   // solo gli annunci del sistema
int snd_seq_disconnect_from (snd_seq_t*, int port, int, int)    { return sequencer().disconnect (port); }
int snd_seq_disconnect_to (snd_seq_t*, int, int, int)           { return 0; }

int snd_seq_subscribe_port (snd_seq_t*, snd_seq_port_subscribe_t* subs)
{
    auto& s = sequencer();
    const std::scoped_lock sl (s.mutex);

    if (! s.plugged || std::exchange (s.refuseNext, false))
        return -EBUSY;

    if (snd_seq_port_subscribe_get_sender (subs)->client == keyboard.client)
        s.connectedPorts.push_back (snd_seq_port_subscribe_get_dest (subs)->port);

    return 0;
}

// Nelle versioni recenti di ALSA c'e' anche il MIDI 2: la tastiera finta non lo parla
#if SND_LIB_VERSION >= ((1 << 16) | (2 << 8) | 10)
int snd_seq_set_client_midi_version (snd_seq_t*, int)                       { return 0; }
int snd_seq_get_ump_endpoint_info (snd_seq_t*, int, void*)                  { return -ENOENT; }
int snd_seq_ump_event_output_direct (snd_seq_t*, snd_seq_ump_event_t*)      { return 0; }

int snd_seq_ump_event_input (snd_seq_t* seq, snd_seq_ump_event_t** result)
{
    static thread_local snd_seq_ump_event_t current;
    snd_seq_event_t* e = nullptr;

    if (const int code = snd_seq_event_input (seq, &e); code < 0)
        return code;

    std::memcpy (static_cast<void*> (&current), e, sizeof (*e));
    *result = &current;
    return 1;
}
#endif

} // extern "C"

#endif
