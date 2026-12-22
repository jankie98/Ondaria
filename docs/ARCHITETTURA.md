# Architettura

Il documento completo con la scelta della base, i progetti valutati e la roadmap è nel documento di progetto (passo 1). Qui c'è la sintesi utile per chi legge il codice.

## Livelli

1. **Interfaccia** (`src/app`): componenti JUCE. Non tocca il motore audio direttamente.
2. **Servizi applicativi**: comandi, undo, salvataggio (oggi gestiti da Tracktion `Edit`; verranno separati nel passo 3).
3. **Motore**: Tracktion Engine (modello `Edit`, grafo audio multi-thread, clip e scene, time-stretch).
4. **Host dei plugin** (`src/host`): formati JUCE + formato CLAP nostro, scansione isolata.
5. **Driver**: JUCE (ALSA, JACK, PipeWire tramite JACK, ASIO, WASAPI, MIDI).

## Progetti: salvataggio e recupero

- `src/session/ProjectFile.*` apre e salva. Un file che non si legge non viene mai sostituito; un salvataggio fallito lascia intatto il file vecchio e il progetto risulta ancora modificato.
- Prima di sostituire un progetto, la versione vecchia va in `Backup/` accanto al file: al massimo 20 copie, distanti almeno 5 minuti.
- "Salva con nome", versioni precedenti e recupero creano un progetto con un identificativo suo. L'audio non viene copiato: i percorsi sono relativi se il file sta nella cartella del progetto nuovo, assoluti altrimenti.
- `src/session/Recovery.*` scrive ogni minuto le modifiche non salvate in `Recupero/`, accanto alle preferenze, su un thread a parte. Se l'app si chiude male, all'avvio successivo le propone come progetto nuovo. Mentre il trasporto suona non chiede lo stato ai plugin: le loro manopole possono risalire all'ultima pausa.

## Host CLAP

`ClapPluginFormat` implementa `juce::AudioPluginFormat`, quindi Tracktion Engine, la scansione e il browser trattano i plugin CLAP come gli altri formati.

- Un file `.clap` può contenere più plugin: `fileOrIdentifier` è il percorso del file, `uniqueId` è l'hash dell'id CLAP.
- Estensioni del plugin usate: audio-ports, note-ports, params, state, latency, tail, gui, timer-support, posix-fd-support.
- Estensioni offerte dall'host: log, thread-check, params, state, latency, audio-ports, note-ports, tail, gui, timer-support, posix-fd-support (Linux).
- Thread audio senza allocazioni: eventi preallocati, parametri passati con flag atomici, notifiche all'interfaccia da un timer a 30 Hz sul message thread.
- Interfaccia grafica: la finestra del plugin è figlia della finestra nativa che contiene l'editor (X11 su Linux, Win32 su Windows).

## Scansione isolata

`IsolatedPluginScanner` sostituisce lo scanner di `KnownPluginList`. Per ogni file avvia `ondaria-plugin-scanner --format=... --file=... --output=...` con un timeout di 60 secondi. Crash, timeout o codice di uscita diverso da 0 mettono il file nella lista di esclusione.

## Riavvio dei plugin CLAP

Un plugin CLAP può chiedere di ripartire mentre suona (`request_restart`). La richiesta si esegue sempre più tardi sul thread dei messaggi, mai dentro una chiamata del plugin. Un lock per istanza esclude elaborazione, riattivazione e aggiornamento dei parametri a plugin fermo; il thread audio lo prova soltanto e, se è occupato, manda silenzio per quel blocco.

## Plugin isolati

Un plugin isolato gira in `ondaria-plugin-scanner --host`. L'audio passa da una coda in memoria condivisa (`src/host/SandboxProtocol.h`): il thread audio della DAW scrive il pezzo, legge le uscite di un blocco fa e non aspetta mai. Quel blocco si somma alla latenza del plugin, e Tracktion riallinea le altre tracce. Nei render offline la DAW aspetta il plugin, quindi il file esportato è sempre completo.

- Uscita non pronta in tempo: silenzio per quel pezzo, poi si riprende.
- Coda piena: si perdono audio e note nuove, ma note da spegnere e pedali da alzare arrivano appena c'è posto.
- Processo morto: un gestore dei crash avvisa la DAW attraverso la memoria condivisa, quindi se ne accorge al blocco dopo. Se il gestore non parte (per esempio un `abort()` su Windows) lo si scopre dal canale di controllo o dal limite qui sotto. Nessuna risposta per 5 secondi (15 per la prima dopo la preparazione e nei render): il plugin è considerato bloccato e il suo processo viene chiuso. Caricare uno stato non conta come blocco.
- Limite: il segnale "Dry" che Tracktion mescola accanto al plugin non è ritardato, come per ogni plugin con latenza.

## Prossimi passi dell'host

- Plugin in processi separati anche durante la riproduzione (memoria condivisa per l'audio), scelti per singolo plugin.
- Modulazione e note expression CLAP per voce.
- Scala dell'interfaccia dei plugin su schermi HiDPI.
