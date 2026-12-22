/*
    Sonora - DAW open source
    Copyright (C) 2026 Sonora contributors
    SPDX-License-Identifier: AGPL-3.0-or-later
*/

#pragma once

#include <atomic>
#include <cstdint>

/*  Protocollo tra la DAW e un plugin isolato (ondaria-plugin-scanner --host).

    Ogni plugin isolato gira in un processo suo. Due canali:

    - Controllo: messaggi ChildProcessCoordinator/Worker di JUCE (una pipe), con un
      ValueTree per messaggio. Carica, prepara, stato, finestra. Le richieste con
      "req" aspettano una risposta con lo stesso "req".

    - Audio: una coda di posti in memoria condivisa (SharedBlock, un file mappato) e
      due semafori con nome. Per ogni blocco la DAW scrive ingressi, MIDI e parametri
      nel posto "written", alza "richiesta" e va avanti senza aspettare; il processo
      del plugin elabora i posti in ordine, scrive le uscite al loro posto e fa
      avanzare "done". Nessuna allocazione e nessun messaggio sul percorso audio.

    Il thread audio della DAW non aspetta mai: usa le uscite un blocco dopo, e questo
    blocco e' latenza dichiarata, cosi' il motore riallinea le altre tracce. Quello che
    non e' pronto in tempo diventa silenzio. Solo nei render offline, dove il tempo
    reale non conta, la DAW aspetta (con "waiting" e il semaforo "risposta").

    Se il processo muore o non risponde per qualche secondo, il plugin e' perso: la
    DAW manda silenzio al suo posto, avvisa e continua. Prima di morire il processo alza
    "crashed", se ci riesce: cosi' la DAW se ne accorge al blocco dopo.
*/
namespace sonora::sandbox::protocol
{
    inline constexpr const char* commandLineID   = "ondaria-plugin-host";
    inline constexpr const char* hostArgument     = "--host";

    inline constexpr int maxChannels     = 8;
    inline constexpr int maxChunk        = 2048;   ///< campioni in un posto della coda
    inline constexpr int numSlots        = 64;     ///< TE puo' dividere un blocco in pezzi da 128 o meno
    inline constexpr int maxMidiEvents   = 512;
    inline constexpr int maxMidiBytes    = 16;
    inline constexpr int maxParamChanges = 128;    ///< per posto: gli altri vanno col pezzo dopo
    inline constexpr int maxTextLength   = 32;

    struct MidiEvent
    {
        int32_t sampleOffset;
        int32_t size;
        uint8_t data[maxMidiBytes];
    };

    struct ParamChange
    {
        int32_t index;
        float value;
        char text[maxTextLength];   ///< testo del valore (solo dal plugin verso la DAW)
    };

    /** Un pezzo di audio con i suoi eventi. Lo scrive un lato alla volta. */
    struct Slot
    {
        int32_t numSamples;
        int32_t numInputChannels, numOutputChannels;

        // Trasporto, per i plugin che si sincronizzano col tempo
        double bpm, ppqPosition, ppqLoopStart, ppqLoopEnd, barStartPpq;
        int64_t timeInSamples;
        int32_t timeSigNumerator, timeSigDenominator;
        int32_t isPlaying, isRecording, isLooping, hasPosition;

        int32_t numMidiIn;
        MidiEvent midiIn[maxMidiEvents];
        int32_t numMidiOut;
        MidiEvent midiOut[maxMidiEvents];

        int32_t numParamChanges;                 ///< dalla DAW: valori da impostare
        ParamChange paramChanges[maxParamChanges];
        int32_t numParamUpdates;                 ///< dal plugin: valori cambiati (finestra, automazioni interne)
        ParamChange paramUpdates[maxParamChanges];

        float audio[maxChannels][maxChunk];      ///< ingresso, poi uscita sugli stessi canali
    };

    static_assert (std::atomic<uint32_t>::is_always_lock_free, "Gli atomici condivisi tra processi devono essere lock-free");

    /** La memoria condivisa: una coda con un solo scrittore e un solo lettore. I contatori
        crescono sempre (e ricominciano da 0): il posto e' contatore % numSlots. */
    struct SharedBlock
    {
        uint32_t magic;
        std::atomic<uint32_t> written;   ///< posti riempiti dalla DAW
        std::atomic<uint32_t> done;      ///< posti finiti dal plugin
        std::atomic<uint32_t> crashed;   ///< il plugin sta morendo: lo scrive il gestore dei crash
        std::atomic<uint32_t> waiting;   ///< la DAW aspetta "risposta" (solo offline)
        Slot slots[numSlots];
    };

    static_assert (0x100000000ull % numSlots == 0, "I contatori devono poter ricominciare da 0");

    inline constexpr uint32_t magicValue = 0x4f4e4441; // "ONDA"

    // Tipi dei messaggi di controllo (tipo del ValueTree)
    inline constexpr const char* load        = "LOAD";        // desc, sampleRate, blockSize, memory, request, reply
    inline constexpr const char* loaded      = "LOADED";      // info sul plugin e parametri
    inline constexpr const char* failed      = "FAILED";      // error
    inline constexpr const char* prepare     = "PREPARE";     // sampleRate, blockSize
    inline constexpr const char* prepared    = "PREPARED";    // latency
    inline constexpr const char* getState    = "GET_STATE";
    inline constexpr const char* state       = "STATE";       // data
    inline constexpr const char* setState    = "SET_STATE";   // data
    inline constexpr const char* done        = "DONE";
    inline constexpr const char* showEditor  = "SHOW_EDITOR";
    inline constexpr const char* hideEditor  = "HIDE_EDITOR";
    inline constexpr const char* latency     = "LATENCY";     // latency (il plugin l'ha cambiata)
    inline constexpr const char* texts       = "TEXTS";       // testi dei valori (si calcolano sul thread dei messaggi)
}
