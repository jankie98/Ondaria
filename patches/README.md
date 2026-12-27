# Correzioni a Tracktion Engine e JUCE

Il motore è un sottomodulo git fermo a una versione precisa, e contiene JUCE. Le correzioni
che servono a Ondaria e che loro non hanno ancora stanno qui come patch, e CMake le applica
ai sottomoduli durante la configurazione, se non sono già applicate: `tracktion-*.patch` a
Tracktion Engine, `juce-*.patch` a JUCE.

## tracktion-playhead-init.patch

Con Clang e libstdc++ 16 il costruttore predefinito dello stato atomico della
testina delle clip audio risulta eliminato. Inizializziamo lo stato esplicitamente
con posizione assente e tempo zero, come prima della prima lettura audio.

## tracktion-recording-result.patch

Quando si cambia progetto, un avviso asincrono arriva troppo tardi per fermare
la chiusura. `TransportControl::finishRecordingWithResult()` restituisce al chiamante
l’esito dello stop dell’arrangement sul thread dei messaggi. La modifica del flag
di registrazione chiama il listener in modo sincrono. Solo per questa chiamata
l’errore va a Ondaria, che tiene aperto il progetto. Lo stop ordinario continua
a mostrare l’avviso di Tracktion. Il test in `RecordingTests.cpp` usa una presa
audio più corta del minimo accettato per generare un errore reale.

## tracktion-session-seconds.patch

Nella Session una clip senza sincronizzazione di tempo o intonazione viene letta
in secondi. Passandole solo intervalli in battiti il lettore trovava una durata
nulla. Ora il nodo riceve durata, offset e loop in secondi. Per le clip in loop
l’intervallo di ascolto si estende oltre il primo giro. Per quelle a riproduzione
singola termina alla fine della clip. Il punto di lancio fornito dallo slot viene
convertito in secondi per partire dal punto giusto anche a trasporto già avviato.

Il gruppo «Audio Session» in `tests/WarpTests.cpp` misura l’uscita su tre giri
di quattro battute dopo un cambio di tempo, con Warp spento e acceso.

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

## Rigenerare le patch di JUCE

I file di JUCE hanno i ritorni a capo di Windows, quindi si tolgono:

```
cd external/tracktion_engine/modules/juce
git diff -- modules/juce_audio_devices/audio_io | tr -d '\r' > ../../../../patches/juce-schede-alsa-dirette.patch
git diff -- modules/juce_audio_devices/native | tr -d '\r' > ../../../../patches/juce-jack-blocco.patch
```
