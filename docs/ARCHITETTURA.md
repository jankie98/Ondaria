# Architettura

Il documento completo con la scelta della base, i progetti valutati e la roadmap è nel documento di progetto (passo 1). Qui c'è la sintesi utile per chi legge il codice.

## Livelli

1. **Interfaccia** (`src/app`): componenti JUCE. Non tocca il motore audio direttamente.
2. **Servizi applicativi**: comandi, undo, salvataggio (oggi gestiti da Tracktion `Edit`; verranno separati nel passo 3).
3. **Motore**: Tracktion Engine (modello `Edit`, grafo audio multi-thread, clip e scene, time-stretch).
4. **Host dei plugin** (`src/host`): formati JUCE + formato CLAP nostro, scansione isolata.
5. **Driver**: JUCE: su Linux ALSA e JACK (anche quello di PipeWire), su Windows WASAPI e DirectSound. ASIO non è attivo: serve l'SDK di Steinberg.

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

## Device di Ondaria

- `src/dsp/`: il suono. Classi C++ senza JUCE, motore o interfaccia, da riusare in una versione standalone. Niente allocazioni né lock mentre suonano.
- `src/devices/Device.*`: la base comune. Un device descrive i parametri con `ParameterSpec` (identificatore, unità, intervallo, valore iniziale, tipo); da lì vengono automazione, macro, salvataggio, preset e controllo nell'interfaccia. Identificatori e `xmlTypeName` finiscono nei progetti: non si cambiano.
- `src/devices/GuitarDevices.*`: Gain, Accordatore, Noise Gate. `registerAll` va chiamato prima di aprire un progetto.
- `src/devices/AmpDevices.*`: Overdrive, Ampli, Cabinet, Chorus stereo, Delay stereo. Overdrive e Ampli girano a frequenza sovracampionata con `juce::dsp::Oversampling` (`Oversampler`), che dichiara la sua latenza. Il Cabinet usa `juce::dsp::Convolution`, senza latenza; non il plugin di Tracktion, che non entrerebbe in preset e controlli comuni. Le casse di fabbrica nascono da filtri in `src/dsp/CabinetModel.h`: nel repository non ci sono IR di terzi.
- `src/dsp/NamModel.*` e `src/devices/NamDevice.*`: i modelli NAM. Il motore è NeuralAmpModelerCore (sottomodulo, versione 0.6.2), compilato una volta come libreria di oggetti `ondaria-nam` sempre con `-O3`. Integrato e non usato come plugin, così sta in catena, preset, suoni e modalità live. Il modello (JSON compresso con gzip) è un dato extra del device. In `initialise` si carica aspettando, perché l'export lo vuole dal primo campione; mentre si suona lo prepara un altro thread e una casella a scambi atomici lo passa al thread audio, che restituisce quello vecchio allo stesso modo: il thread audio non aspetta, non alloca e non distrugge. Un modello con una frequenza diversa dal progetto si ricampiona e dichiara il ritardo misurato (quello di `ResamplingContainer::GetLatency` è corto di 2-3 campioni). NeuralAmpModelerCore controlla il numero dei pesi solo dopo averli letti: un file costruito apposta male può farlo leggere fuori dai dati.
- `src/session/NamLibrary.*`: la libreria, cartella `Modelli NAM` nelle impostazioni. `guitar::useNamModel` decide il posto nella catena e il cabinet dal campo `gear_type` del file; se manca non tocca il cabinet. Mancano ancora calibrazione dell'ingresso (`input_level_dbu`), confronto A/B e preferiti.
- `src/session/Tone3000.*`: il catalogo di TONE3000 (API v1). `Client` lavora in sottofondo e risponde sul thread dei messaggi; distruggerlo interrompe tutto. L'accesso è OAuth con PKCE nel browser di sistema: `chooseInBrowser` ascolta su 127.0.0.1 (porta 47833, 47834, 47835 o una libera) e accetta solo una risposta con lo `state` giusto. I rimandi li segue lui, perché l'accesso vada solo a TONE3000 e non a chi tiene i file. L'accesso sta in `TONE3000/accesso.json` nelle impostazioni, leggibile solo dall'utente. L'origine di un file (`tone3000::Source`: titolo, creatore, licenza, modello) gli sta accanto in `nome.nam.json`, e nei device in `namSource` e `irSource`: il file non va mai in giro senza. La chiave pubblica è in `Tone3000.cpp`; senza chiave il pulsante non compare. Per provare con un server finto: `ONDARIA_TONE3000_KEY` e `ONDARIA_TONE3000_URL=http://127.0.0.1:porta`. Su Linux HTTPS passa da libcurl, caricata solo quando serve (`NEEDS_CURL`, `JUCE_LOAD_CURL_SYMBOLS_LAZILY`).
- `src/session/TabletLink.*` e `resources/tablet/index.html`: il collegamento con un tablet. `tablet::Server` serve la pagina e parla su un WebSocket (i messaggi sono descritti in `TabletLink.h`), con un thread per connessione. Le note vanno al motore direttamente da lì, senza passare dal thread dei messaggi; i comandi invece ci passano. Accetta solo chi ha la chiave nell'indirizzo e una pagina servita da Ondaria. Se il tablet tace per 5 secondi lo scollega e spegne le note rimaste giù. Il ritardo è metà del giro di andata e ritorno; "al peggio" è il 95° percentile, contando tutto l'eccesso nell'andata. Il pannello è `src/app/TabletPanel.*`.
- `src/session/Manual.*` e `src/app/ManualPanel.*`: il manuale. Il testo è `resources/manuale/manuale.xml`, compilato dentro l'app con le figure; `Manual` lo legge e ci cerca, `ManualPanel` lo disegna in una colonna che non blocca il resto. Il PDF nasce dallo stesso file. Chi cambia una funzione aggiorna anche il manuale: `docs/manuale/LEGGIMI.md`.
- `src/app/Tone3000View.*`: benvenuto, attesa, elenco e pannello del suono, secondo le regole grafiche di TONE3000.
- `src/session/MidiMap.*`: le associazioni tra un controller e i comandi. Un bersaglio è un testo stabile (`param/<device>/<parametro>`, `scene/3`, `cmd/play`), che `Router::find` traduce in funzioni ogni volta che serve: un device tolto e rimesso con annulla si ritrova da solo. `cmd/` e `guitar/` stanno nelle impostazioni e valgono ovunque, il resto in `ONDARIAMIDI` dentro il progetto. I moduli della chitarra si riconoscono dal tipo e non dall'identificativo, perché un preset può rifare la catena. Il thread MIDI guarda solo se il comando è associato e mette in coda; il resto è sul thread dei messaggi. `src/app/MidiCommands.cpp` registra i comandi generali, `src/app/MidiMapView.*` è la modalità: una vista rende associabile un componente con `midiui::mark`, o implementa `midiui::ZoneProvider` se disegna i comandi da sola. Un controllo nuovo va segnato così. Mancano le luci dei controller, la calibrazione dei pedali e i profili pronti.
- `src/dsp/Looper.h`: il looper, senza motore né JUCE. Uno strato è un buffer preparato da chi lo usa; chi scrive in uno strato ha un indice suo, indietro di `latency` campioni rispetto a quello che si sente, e finisce un attimo dopo la chiusura. La giuntura sfuma la coda del primo giro dentro l'inizio. Se la durata corrisponde ancora alle sue battute, il loop si riallinea al brano quando parte o salta.
- `src/devices/LooperDevice.*`: il looper come device. I comandi vanno al thread audio in una coda, gli strati finiti tornano in un'altra: niente lock né allocazioni. Nel progetto c'è un nodo `LOOP` con un `LOOPLAYER` per strato e il suo WAV nella cartella "Loop"; `reconcile` rimette il looper d'accordo con lo stato, quindi annulla, ripeti e riapertura passano tutti di lì. I file si scrivono su un altro thread, e salvare il progetto li aspetta. Mentre si calcola un file il looper tace.
- `src/session/GuitarLooper.*`: il looper sta dopo il fader, prima del misuratore: preset, varianti e volume della chitarra non lo toccano, e `chain::getDevices` non lo elenca. Con "Preset di adesso" sta in testa alla catena. `saveLoop` ne fa una clip a tempo.
- `src/session/GuitarTakes.*`: le prese della chitarra e i modi di risentirle. Una versione è una clip sulla traccia del suono che ricorda la DI da cui viene, il nome del preset e la catena intera; si calcola mettendo il preset sulla catena in una voce di annulla che poi si disfa, e tutte le versioni di un colpo entrano in una voce sola. Scegliere un suono vuol dire solo silenziare le altre clip. "Stesso volume" misura i file con `src/dsp/Loudness.h` (BS.1770) e corregge il volume delle clip, ricordando di quanto, per poterlo togliere.
- `src/session/GuitarRig.*`: la traccia di Guitar Studio (proprietà `ondariaGuitar`), i suoi moduli e i suoni. Un suono è un XML con tipo, stato e parametri di ogni modulo; se i tipi coincidono si cambiano solo i valori, senza ricreare i plugin. "Modificato" confronta un'impronta della catena salvata sulla traccia. I rack non entrano in un suono.
- `src/app/GuitarView.*` e `GuitarBrowser.*`: la vista. Non tiene stato proprio: ogni fotogramma rilegge traccia e catena, così annulla e le altre viste restano coerenti. Il trim è `te::WaveInputDevice::setInputGainDb`, che agisce prima di registrazione, meter e ascolto.
- `src/app/GuitarPanels.*` (primo avvio, barra di registrazione, accordatore) e `src/app/GuitarStage.*` (modalità live e finestra compatta). Gli schermi da suonare parlano solo con `GuitarRemote`, che è la vista: niente logica doppia. `trackChanged()` li svuota prima che l'Edit muoia.
- Registrare il suono finito usa l'ingresso "uscita di traccia" di Tracktion, che non compensa la latenza di scheda e grafo: `Recorder::connectTrackInputs` la aggiunge a `setRecordAdjustmentMs`. Cambiare `recordEnabled` subito prima di registrare fa ripartire la presa un blocco dopo, quindi `startArrangementRecordingSoon` aspetta due giri del thread dei messaggi.
- I dati che non sono parametri (l'IR importata, in FLAC) si dichiarano con `addExtraData`: seguono stato, annulla e preset. Il file originale non serve più.
- `src/session/Arrangement.*`: le operazioni sulle clip della linea del tempo, senza interfaccia; chi chiama apre la transazione di undo. In `ArrangementView` tasti, barra, menu e palette passano tutti da `perform()`. Una clip MIDI accorciata da sinistra tiene le note nascoste e un offset: il piano roll legge l'inizio da `notes::getClipStart`. `joinClips` con l'audio ferma il trasporto e libera il contesto di riproduzione prima del render, come il freeze.
- `src/session/Chain.*`: posizione dei device e mandate, senza interfaccia. I device si contano come li vede l'utente (`getDevices` salta fader, meter, mandate e ritorni, che stanno nella stessa lista del motore). Le mandate sono `AuxSendPlugin` dopo il fader, i ritorni tracce con un `AuxReturnPlugin` in testa e il solo isolato. Il trascinamento viaggia in `src/app/DeviceDrag.h`, uguale per browser, catena, Session e Arrangement.
- `src/session/Names.*`: nomi in italiano dei device di Tracktion e dei loro parametri, con le `LocalisedStrings` di JUCE installate prima del motore. Tipi e `paramID` non cambiano, quindi progetti, preset e automazioni restano validi. Un nome nuovo del motore va aggiunto qui; per mostrarlo si usa `names::of (plugin)`. Il delay e il chorus di Tracktion non sono piu' nel browser, ma i progetti che li usano li aprono.
- Colori: testo sopra un colore pieno della palette con `theme::textOn (fill)`, linee, forme d'onda e note col colore della traccia con `theme::line (colore)`. `colours::ink` resta solo sopra i colori delle tracce e delle clip. I colori salvati nei widget vanno presi puri dalla palette: con `brighter()` `theme::follow` non li riconosce al cambio di tema.
- `src/session/Presets.*`: i preset dei device, un file XML per preset in `Preset/<tipo di device>/<nome>.ondapreset` nella cartella delle impostazioni. Dentro ci sono i valori dei parametri in unità vere (dB, ms) e gli eventuali dati extra, non lo stato del motore: un parametro aggiunto in futuro prende il suo valore iniziale. Una manopola mossa da una macro resta alla macro.
- `src/session/AudioInputs.*`: dice al motore quali ingressi offrire, cioè ogni coppia stereo più i suoi due canali da soli, senza i monitor di PipeWire. Il motore passa a `describeWaveDevices` una copia dell'elenco della scheda di prima: va svuotato, altrimenti gli ingressi si accumulano a ogni cambio di scheda. Nei progetti l'ingresso è scritto per posizione (`audio:#1`, `audio:#1+2`), perché con PipeWire più porte hanno lo stesso nome; `findAudioInput` legge anche i vecchi `audio:<nome>`. `AudioLayout` tiene, per ogni scheda, nomi, ingressi spenti e coppie stereo: sono impostazioni del computer, non del progetto.
- `src/session/AudioCards.*`: schede, modi e apertura. PipeWire divide una scheda in molti nodi JACK; `group` tiene quello intero (canali `AUX`) e nasconde i pezzi. I canali si aprono dal primo all'ultimo senza buchi, perché il motore conta la posizione tra quelli aperti. `requestJackBuffer` imposta `PIPEWIRE_QUANTUM` prima che JACK si apra: è l'unico modo di chiedere il blocco a PipeWire da un client JACK di JUCE. Se i collegamenti JACK cadono (scheda staccata), JUCE salva "nessun canale" e la scheda resterebbe muta anche dopo un riavvio: `restoreChannels` la riapre con tutti i canali.
- `src/app/AudioSettingsPanel.*`: la finestra delle impostazioni audio e MIDI, in quattro pagine.
- `src/app/ParameterControl.*`: l'unico controllo per i parametri, anche dei plugin esterni.
- `src/app/Surface.*`: i materiali dell'interfaccia (rilievo per quello che si preme, incavo per quello che contiene, display per quello che la macchina mostra: nero nel tema scuro, grigio scuro in quello chiaro). Luci e ombre stanno solo li'.
- `src/app/Dots.*`: testo e livelli a puntini. A puntini sono solo i display simulati (posizione e BPM, accordatore, ampli, effetti), sempre in arancione (`colours::displayWarm`), e i livelli. Tracce, onde, note e testo normale restano pieni.
- `src/session/ParameterEdit.*`: il motore non registra i movimenti dei parametri nella storia di annulla; lo fa `recordChange`, a fine gesto.
- `src/session/Sidechain.*`: la traccia che comanda un compressore. Il motore ha già il collegamento; qui si decide cosa è lecito: niente giri tra le tracce (il grafo non li regge), niente ritorni come sorgente, niente sidechain dentro un rack. Spostando il device o eliminando la sorgente il collegamento cade, dentro la stessa voce di annulla.
- `src/session/Sampler.*` e `src/app/SamplerVisualiser.cpp`: i campioni di `te::SamplerPlugin` e la loro scheda. Il percorso di un file è relativo solo se sta nella cartella del progetto, come per le clip.
- Il gate non usa `juce::dsp::NoiseGate`, che non ha isteresi né tenuta. Tracktion e JUCE non hanno un rilevatore di altezza: `PitchTracker` usa il metodo McLeod (autocorrelazione normalizzata). L'analisi gira sul thread dell'interfaccia, il thread audio scrive solo in un anello.

## Diagnostica audio

- `src/session/Diagnostics.*` legge ogni 125 ms i contatori del motore e della scheda e tiene totali e ultimi eventi con l'ora. Non tocca il thread audio. Le interruzioni sono divise per origine: XRUN segnalati dal driver, blocchi elaborati in più tempo di quanto durano, ritardi dei plugin isolati, uscita silenziata per troppo carico. Uno stesso problema può comparire in più di una voce. I primi 2 secondi dopo l'apertura della scheda non contano.
- JACK è attivo solo nell'app su Linux (`JUCE_JACK`); la libreria si carica all'avvio se c'è. Il server decide buffer e frequenza. Il driver di JUCE non avvisa quando il server cambia buffer: lo nota la diagnostica. Il motore suona lo stesso con il buffer nuovo; la scheda si riapre, per ricalcolare le latenze, appena il trasporto è fermo.
- Se il server o la scheda si ferma, l'app avvisa e resta aperta; "Riapri la scheda" ripristina le ultime impostazioni che hanno funzionato (JUCE le dimentica dopo un'apertura fallita).

## Sessioni di riferimento e prova di durata

- `src/session/Reference.*` costruisce i progetti di riferimento. L'audio è generato dal codice (nessun campione di terzi) e finisce in `Riferimento/` accanto al progetto. Mancano ancora accordatore, gate, amplificatore e cabinet (i device ora ci sono), de-esser, limiter e la sessione live.
- `src/session/Endurance.*` decide l'esito della prova di durata. Una prova vale solo se arriva in fondo con la stessa scheda, frequenza e buffer. Oltre alle interruzioni della diagnostica confronta i campioni chiesti dalla scheda con l'orologio, così si vede anche un driver che si blocca senza segnalarlo. Misura CPU, memoria del processo e la pausa più lunga dell'interfaccia.
- I percorsi relativi dell'audio si risolvono già durante l'apertura (`session::loadEdit`): le clip cercano il loro file mentre si crea l'`Edit`.

## Prossimi passi dell'host

- Plugin in processi separati anche durante la riproduzione (memoria condivisa per l'audio), scelti per singolo plugin.
- Modulazione e note expression CLAP per voce.
- Scala dell'interfaccia dei plugin su schermi HiDPI.
