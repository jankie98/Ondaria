# Correzioni a Tracktion Engine e JUCE

Il motore è un sottomodulo git fermo a una versione precisa, e contiene JUCE. Le correzioni
che servono a Ondaria e che loro non hanno ancora stanno qui come patch, e CMake le applica
ai sottomoduli durante la configurazione, se non sono già applicate: `tracktion-*.patch` a
Tracktion Engine, `juce-*.patch` a JUCE.

## tracktion-timestretch-allineamento.patch

Le clip con lo stretch (warp) non cadevano sul beat quando la velocità era diversa da 1.
Con un loop a 120 BPM in un progetto a 60 BPM ogni colpo arrivava circa 0,1 s in anticipo.
Le cause erano quattro:

- **Velocità sbagliata all'avvio.** Lo stretcher si "riscaldava" a velocità 1, prima che il
  nodo impostasse quella vera. Ora il riscaldamento avviene alla prima lettura.
- **Latenza di Signalsmith a velocità diversa da 1.** Metà della latenza d'uscita si allunga
  con l'audio. Il valore è stato misurato: entro ~10 ms da 0,5x a 2x.
- **Audio riletto prima del punto di partenza.** Quello che lo stretcher rilegge per
  riscaldarsi esce alla velocità di riproduzione, quindi va scartato in proporzione.
- **Marker di warp.** Il rapporto si legge a metà blocco: proprio sul primo marker valeva 1.
  Al passaggio di un marker lo stretcher si riallinea, perché la sua latenza dipende dalla
  velocità.

`tests/WarpTests.cpp` misura dove cadono i colpi nel file renderizzato e copre tutti questi
casi.

Per rigenerare la patch dopo averla modificata:

```
git -C external/tracktion_engine diff -- modules/tracktion_engine > patches/tracktion-timestretch-allineamento.patch
```

## tracktion-thread-audio.patch

I thread che aiutano a calcolare l'audio partivano alla priorità massima del sistema (99),
sopra quello di JACK e quello di PipeWire che dovevano servire. Anche l'esportazione e il
congelamento lo facevano, su tutte le CPU. Ora, su Linux, a ogni blocco leggono la priorità
di chi li chiama e si mettono appena sotto; se chi chiama è un thread normale, sono normali.
Su Windows e macOS non cambia niente.

```
git -C external/tracktion_engine diff -- modules/tracktion_graph > patches/tracktion-thread-audio.patch
```

## tracktion-ingresso-midi.patch

Aggiunge a `EngineBehaviour` la funzione `interceptPhysicalMidiMessage`, chiamata per ogni messaggio
di una porta MIDI vera prima che arrivi alle tracce. Serve ad "Associa MIDI": un pulsante che
lancia una scena non deve anche suonare una nota, e gli ascoltatori del motore possono leggere i
messaggi ma non fermarli.

```
git -C external/tracktion_engine diff -- modules/tracktion_engine/utilities/tracktion_EngineBehaviour.h modules/tracktion_engine/playback/devices/tracktion_PhysicalMidiInputDevice.cpp > patches/tracktion-ingresso-midi.patch
```

## juce-schede-alsa-dirette.patch

Su Linux JUCE elenca solo i dispositivi ALSA virtuali (`default`, `pipewire` e simili). Il
codice per aprire direttamente le schede c'è già, ma non è collegato: la patch aggiunge il
tipo "ALSA HW" all'elenco dei driver. Serve al modo "Solo Ondaria" delle impostazioni audio.

## juce-jack-blocco.patch

PipeWire decide la grandezza del blocco qualche ciclo dopo l'apertura di un client JACK.
Fino ad allora può dichiarare 0, e JUCE lasciava la scheda muta fino alla riapertura, oppure
il blocco di prima invece di quello chiesto con `PIPEWIRE_QUANTUM`. La patch aspetta il
valore giusto: al massimo 0,3 secondi se il server ne impone un altro, un secondo se resta 0.

## Schede e tastiere che si scollegano

Quando un dock cade e torna, Ondaria restava staccata sia dall'audio sia dal MIDI fino al riavvio.

- **juce-midi-ricollega.patch**: JUCE riusava la porta ALSA della tastiera scollegata, muta per
  sempre, se qualcuno la teneva ancora. Ora ne apre una nuova. Se ALSA rifiuta il collegamento
  lo segnala come una disconnessione, invece di ignorarlo.
- **tracktion-midi-ricollega.patch**: Tracktion rilegge l'elenco ogni 4 secondi, e una tastiera
  tornata nel frattempo sembrava mai partita. Ora la riapre, e spegne le note dei tasti che erano
  giù quando è caduta.
- **juce-jack-ricollega.patch**: JUCE collega le porte JACK solo quando apre la scheda. Ora ricorda
  quali erano e, quando ricompaiono, ricollega quelle rimaste libere.

`tests/MidiInputTests.cpp` prova la parte MIDI con una tastiera finta (`tests/FakeAlsaSeq.cpp`).

## juce-vst3-in-memoria.patch

Vital lascia un thread al lavoro per qualche istante dopo essere stato chiuso. JUCE nel frattempo
toglieva il suo codice dalla memoria, e Ondaria cadeva mentre si chiudeva. Ora su Linux i moduli
VST3 restano in memoria fino alla fine del programma, come su macOS. Per usare una versione nuova
di un plugin già caricato bisogna quindi riavviare Ondaria.

## Rigenerare le patch di JUCE

I file di JUCE hanno i ritorni a capo di Windows, quindi si tolgono. `juce_JackAudio.cpp` ha due
patch, `juce-jack-blocco` e `juce-jack-ricollega`: il comando qui sotto le darebbe insieme, vanno
tenute separate perché CMake controlla una patch alla volta. `tracktion_PhysicalMidiInputDevice.cpp`
ha lo stesso caso con `tracktion-ingresso-midi` e `tracktion-midi-ricollega`.

```
cd external/tracktion_engine/modules/juce
git diff -- modules/juce_audio_devices/audio_io | tr -d '\r' > ../../../../patches/juce-schede-alsa-dirette.patch
git diff -- modules/juce_audio_devices/native | tr -d '\r' > ../../../../patches/juce-jack-blocco.patch
```
