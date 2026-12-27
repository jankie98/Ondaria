<p align="center"><img src="resources/icons/ondaria.svg" width="128" alt="Icona di Ondaria"></p>

# Ondaria

Ondaria è una DAW open source per **Linux e Windows**, pensata per un flusso di lavoro basato su clip, scene e device, con un host di plugin che carica tutti i formati principali.

Il progetto è un'implementazione originale (codice, nome e grafica) e non contiene codice o risorse di altre DAW commerciali.

> Stato: **in sviluppo** (fase 4 della roadmap). Ci sono la session view con clip e scene lanciate a tempo, l'arrangement con la linea del tempo, il piano roll, il mixer per traccia e i plugin di ogni formato. C'è la registrazione audio e MIDI, nell'arrangement e negli slot. Automazioni ed export sono i prossimi passi.

## Cosa c'è già

- **Motore audio** basato su [Tracktion Engine](https://github.com/Tracktion/tracktion_engine) 3.5 e [JUCE](https://juce.com) 9.
- **Host dei plugin multi-formato:**

  | Formato | Linux | Windows | Implementazione |
  | --- | --- | --- | --- |
  | VST3 | sì | sì | JUCE |
  | CLAP | sì | sì | host nostro (`src/host/ClapPluginFormat.cpp`) |
  | LV2 | sì | sì | JUCE |
  | LADSPA | sì | no | JUCE |
  | VST2 | opzionale | opzionale | JUCE, solo se compilato con l'SDK VST2 (`-DSONORA_VST2_SDK_DIR=...`) |

- **Aggiungere plugin:** nel browser, "Gestisci plugin..." e poi "Aggiungi plugin...": scegli un file o una cartella (o trascinali nel pannello) e Ondaria li copia nella cartella dell'utente del loro formato (`~/.vst3`, `~/.clap`, `~/.lv2`, `~/.ladspa`; su Windows `Programs\Common` e `LV2` nelle cartelle dell'utente) e li analizza. "Cerca plugin installati" trova quelli messi dal gestore dei pacchetti o copiati a mano.
- **Scansione isolata:** ogni file di plugin viene aperto da `sonora-plugin-scanner`, un processo separato. Se un plugin va in crash o si blocca, finisce nella lista di esclusione e la DAW resta aperta.
- **Interfaccia moderna e minimal:** tema scuro e chiaro, font Inter e JetBrains Mono, colore solo dove porta informazione. Le superfici sono piatte, su tre livelli (sfondo, scheda, comando), con un solo accento, l'arancione dei display; l'ombra c'è solo sotto i menu e i pannelli che si aprono sopra l'app.
- **Session view:** una colonna per traccia e una riga per scena. Le clip si lanciano a tempo con la quantizzazione scelta (da nessuna a 8 battute); lanciare una scena fa partire tutta la riga, e gli slot vuoti lasciano suonare la traccia.
  - Triangolo della clip: la lancia. Doppio clic su uno slot vuoto: nuova clip MIDI. Trascina un file audio o MIDI su uno slot per importarlo.
  - Invio lancia, Canc elimina, frecce per muoversi; clic destro per rinominare, cambiare colore, inserire o eliminare.
  - Nomi, mixer, scene e Master restano sempre in vista: la rotella scorre gli slot con le scene, Shift+rotella le tracce.
- **Gruppi di tracce:** Ctrl+clic sulle intestazioni e Ctrl+G. Il gruppo ha device, volume, pan, mandate, muto, solo e automazioni suoi; nella session lancia insieme le clip di una scena, nell'arrangement mostra in piccolo le clip delle sue tracce. Si apre e si chiude con la freccia. Un gruppo non ne contiene altri.
- **Effetti sul Master:** un clic sul Master, in session o in arrangement, mostra la sua catena nel pannello in basso; i device ci si trascinano sopra.
- **Arrangement:** la linea del tempo con una corsia per traccia, separata dalla session view come in un flusso a due viste.
  - Doppio clic su una corsia vuota: nuova clip MIDI di una battuta. Trascina una clip per spostarla (anche su un'altra traccia), trascina un bordo per accorciarla o allungarla; tutto segue la griglia scelta. Ctrl+trascina ne sposta una copia. La griglia si vede in ogni corsia e sotto le clip, con segni diversi per battute, beat e suddivisioni.
  - Più clip insieme: trascina un riquadro nel vuoto, oppure Shift+clic o Ctrl+clic. Poi si spostano, copiano, dividono, uniscono e silenziano tutte insieme, dai tasti, dalla barra in alto, dal menu o dalla palette.
  - Dissolvenze: sulle clip audio trascina gli angoli in alto.
  - "Unisci" mette insieme le clip vicine di una traccia. Con l'audio scrive un file nuovo nella cartella `Unite` accanto al progetto e lascia intatti quelli di partenza.
  - Incolla e dividi lavorano alla testina; gli appunti valgono anche in un altro progetto. Trascina file audio o MIDI dal browser o dal sistema per importarli nel punto giusto.
  - Clic sul righello o nel vuoto di una corsia per spostare la testina, Shift+trascina per impostare il loop. Ctrl+rotella per lo zoom, Shift+rotella o la barra sotto le tracce per scorrere il brano, "Adatta" per vedere tutto il brano.
  - L'intestazione di ogni traccia ha nome (doppio clic per cambiarlo), ingresso o tipo, M, S, arma e volume; il clic destro aggiunge colore, automazioni, congela ed elimina. Il Master resta sempre in vista in fondo.
  - Sezioni (Intro, Strofa, Ritornello...) sopra il righello: "+ Sezione" ne segna una dalla testina, oppure si trascina nel vuoto. Trascinando una sezione si spostano anche le sue clip e le automazioni di tutte le tracce, e il resto scala; dal clic destro si duplica o si suona in loop. I cambi di tempo non si spostano.
  - Accanto al Master c'è tutto il brano in piccolo: si trascina per spostarsi, doppio clic per vederlo intero.
  - Se una traccia sta suonando le clip della session, il pulsante "Torna all'arrangement" la riporta alla linea del tempo.
- **Registrazione:**
  - Ogni traccia ha un ingresso (tutti gli ingressi MIDI, un ingresso audio o nessuno), scelto dal menu della traccia, e un pulsante di armamento accanto a M e S.
  - Gli ingressi audio sono mono, uno per presa: una chitarra sull'ingresso 1 si sente al centro e si registra in mono. Nelle impostazioni audio due ingressi vicini si uniscono in stereo, ognuno prende un nome ("Chitarra") e quelli che non usi si spengono: il menu della traccia mostra solo gli ingressi accesi.
  - La traccia selezionata con ingresso MIDI è pronta in automatico: la tastiera la suona e la registra subito.
  - Il cerchio accanto a M e S dice a che punto è la traccia: vuoto se spenta, col punto se pronta perché selezionata, pieno se armata, pulsante rosso lampeggiante mentre registra. Le cuffie accanto al nome dicono che il suo ingresso si sta sentendo.
  - F9 o il pulsante col punto rosso registra nell'arrangement sulle tracce armate. Accanto al punto c'è sempre la destinazione (Arrangement, Slot o Chitarra), e passandoci sopra si leggono le tracce che registrerà.
  - Session: sulle tracce armate gli slot vuoti mostrano un cerchio. Cliccalo per registrare dal prossimo punto di quantizzazione; cliccalo di nuovo per fermarti a tempo: la clip parte subito in loop.
- **Cattura retroattiva:** Ondaria ascolta sempre gli ingressi, anche senza registrare (MIDI degli ultimi minuti, audio dell'ultimo minuto). Il pulsante con la freccia, a destra nella barra superiore, si colora quando hai suonato qualcosa su una traccia armata; in Guitar Studio la cattura è nel menu "...", che si colora al suo posto. Premilo (o Ctrl+Shift+C) e l'ultima idea suonata diventa una clip:
  - se il brano andava, la clip è allineata alle battute dove l'hai suonata; nella session parte subito in loop, in fase con il resto;
  - a trasporto fermo diventa un loop nuovo al tempo del progetto, lungo 1, 2, 4... battute;
  - nella session va nel primo slot libero della traccia, nell'arrangement sulla linea del tempo;
  - funziona con il MIDI (anche dalla tastiera su schermo) e con l'audio: la parte prima dell'ultima pausa lunga resta fuori.
- **Automazioni:** volume, pan e qualsiasi parametro dei device cambiano nel tempo seguendo una curva.
  - Nell'arrangement il pulsante con la spezzata nell'intestazione della traccia sceglie quali parametri mostrare: ognuno ha la sua corsia sotto la traccia (un pallino nel menu indica quelli che hanno già dei punti).
  - Nella corsia: clic per aggiungere un punto e trascinarlo, doppio clic per toglierlo, Alt+trascina un tratto per curvarlo, Ctrl per non agganciarsi alla griglia. Col tasto destro si cancella tutto o si nasconde la corsia.
  - Il pulsante con la spezzata nella barra superiore (in Arrangement; altrove è nel menu "...") accende la scrittura: mentre il brano suona, i movimenti di manopole e fader diventano punti e la corsia si apre da sola. Da spento non si scrive mai niente per sbaglio.
- **Piano roll:** clic per scrivere una nota (trascina per decidere la durata), trascina per spostare o allungare, doppio clic per cancellare; forza delle note (velocity) in basso, griglia da 1/4 a 1/32 e terzine, quantizzazione, frecce per trasporre (Shift per l'ottava).
  - Shift+trascina nel vuoto per selezionare un gruppo (Ctrl per aggiungere), Ctrl+trascina una nota per copiarla, frecce a sinistra e a destra per spostare di un passo di griglia.
  - Le note copiate valgono per ogni clip e si incollano al segno sul righello, che avanza a ogni incolla: Ctrl+C e poi Ctrl+V più volte ripete il giro a tempo.
- **Mixer per traccia:** volume, pan, mute, solo e meter; volume e meter del master.
- **Effetti condivisi:** "+ Ritorno" nel mixer della Session crea un riverbero, un delay o un ritorno vuoto (A, B, ...), e ogni traccia prende una mandata per ciascuno. Le mandate partono dopo il fader, quindi seguono il volume della traccia.
- **Barra superiore:** a sinistra trasporto e display, al centro le viste, a destra i comandi della vista aperta, metronomo, loop, annulla e il menu "..." con quello che non si vede. Un clic sulla posizione passa da battute a minuti e secondi, un clic a ritmo su BPM batte il tempo, trascinandolo o con un doppio clic lo cambi.
- **Palette comandi (Ctrl+K):** cerca e avvia qualsiasi azione o aggiungi un device scrivendone il nome.
- **Menu laterale** con una ricerca e quattro sezioni: Preferiti (quelli con la stella e gli ultimi cinque usati), Device per categoria, Plugin per tipo o per marca, Campioni divisi per cartella. I gruppi si aprono e si chiudono, e la ricerca guarda in tutte le sezioni. Chiuso (Ctrl+B) resta una striscia che si apre al passaggio del mouse, anche in Guitar Studio. I campioni si trascinano sugli slot, i device su una traccia, in un punto della catena o accanto alle tracce per farne una nuova.
- **Catena di device** per traccia con le manopole dei primi parametri; ogni device si apre, si disattiva o si rimuove. Trascinando una scheda il device cambia posto, anche dentro o fuori da un rack o su un'altra traccia; in alternativa, "Sposta a sinistra/destra" dal clic destro.
- **Device per la chitarra:** device nativi di Ondaria. Solo Overdrive e Ampli aggiungono latenza, 6 campioni l'uno a 48 kHz.
  - Gain: guadagno, scelta dei canali (una chitarra collegata al solo ingresso sinistro si sente al centro con "Sinistro"), fase, muto, meter di ingresso e uscita con spia CLIP.
  - Accordatore cromatico: nota, cent e corda più vicina, con il La regolabile e "Muto" per accordare in silenzio. Riconosce una corda alla volta, non gli accordi.
  - Noise Gate: soglia da trascinare sul disegno, isteresi, tenuta e riduzione regolabile.
  - Overdrive: drive, tono e livello; i bassi restano definiti anche col drive alto.
  - Ampli: tre voci originali (Pulito, Crunch, Alto gain) con gain, bassi, medi, alti, presenza e master. Non copiano un modello in commercio. Da solo suona aspro: dopo va un Cabinet.
  - Ampli NAM: suona un ampli o un pedale vero catturato con [Neural Amp Modeler](https://www.neuralampmodeler.com) (file `.nam`, anche A2), con ingresso, toni e livello; "Volume pari" porta i modelli allo stesso volume. Il modello resta dentro il progetto, i preset e i suoni. A 48 kHz non aggiunge latenza; ad altre frequenze ricampiona (circa 0,5 ms). Un modello occupa circa il 6-8% di un core.
  - Cabinet: quattro casse calcolate da Ondaria (non sono misure di casse vere) o una tua IR in WAV, AIFF o FLAC, che resta dentro il progetto e nei preset. Posizione del microfono e tagli su bassi e alti. Si spegne se l'ampli che usi ha già la cassa.
  - Chorus stereo e Delay stereo: allargano una chitarra mono; le ripetizioni del delay si scuriscono e possono rimbalzare tra i lati.
- **Guitar Studio** (terza vista, Tab per cambiare): una traccia "Chitarra" con la catena già pronta.
  - Ingresso con meter, consiglio sul livello e trim (vale per l'ingresso della scheda e viene prima di tutto, registrazione compresa); accordatore sempre in vista; ritardo stimato di scheda e plugin; un avviso quando Ascolto è spento.
  - Ampli e cassa tutti neri o tutti bianchi, secondo il tema: il frontale dell'ampli resta vuoto. Nella riga in alto ci sono il preset con le frecce per scorrerli e il pulsante per salvarlo, i canali dell'ampli, le varianti e l'accordatore. Sotto, la catena degli effetti: una scheda per effetto, unite da una linea, con la spia, i comandi che contano, ognuno di un colore, e l'interruttore a pedale che lo accende o lo esclude (spia piena o vuota). L'EQ ha i cursori, il delay il tempo sul display. Sotto ogni comando c'è il nome, che lascia il posto al valore quando ci passi sopra. Un clic sulla scheda apre tutti i controlli, con la curva se l'effetto ne ha una (Esc o "Ampli" per tornare), si trascinano per cambiare l'ordine, "+ Effetto" ne aggiunge uno, le tre righe aprono il menu per toglierlo. Il microfono davanti alla cassa si trascina.
  - Senza un ingresso audio Guitar Studio lo dice e propone "Configura audio"; "Esplora senza suonare" apre comunque preset, ampli ed effetti. Quando premi Suona, la conferma arriva solo se la chitarra passa davvero.
  - Ampli NAM: "Importa modelli NAM" copia file `.nam` o archivi `.zip` nella libreria, uguale per tutti i progetti; un clic li suona. Se il file dice che la cassa è già compresa il cabinet si spegne da solo; i pedali catturati vanno prima dell'ampli. Ondaria non contiene modelli.
  - TONE3000: "Sfoglia TONE3000" apre il catalogo di [TONE3000](https://www.tone3000.com) nel browser. Si sceglie lì un ampli, un pedale o una cassa, e Ondaria lo scarica e lo mette nella catena, con immagine, creatore, licenza e gli altri modelli dello stesso suono. Dopo il primo accesso si trovano qui anche i preferiti, gli scaricati e le novità. Serve un account TONE3000, e ogni suono ha la licenza di chi l'ha fatto. Powered by TONE3000.
  - Preset: sette di partenza allo stesso volume, più i tuoi (tutta la catena, IR compresa) in file `.ondasuono` da scambiare tra progetti.
  - Primo avvio in quattro scelte: ingresso, livello, preset, cuffie o casse. "Suona" accende sempre l'ascolto: con le casse parte basso (-24 dB), per evitare i fischi. Ricorda le scelte per i progetti nuovi e si rivede con "Configura la chitarra...".
  - Registrazione: solo la chitarra pulita (DI), solo il suono finito, o entrambi su due tracce allineate; la presa finita non raddoppia la DI. Rifare una presa silenzia quella di prima, senza cancellarla: le frecce passano da una all'altra e Riascolta suona quella scelta, fino alla sua fine.
  - Reamping: la pagina dove una presa già registrata si sente in tanti modi, uno per scheda, passando dall'uno all'altro senza fermare il brano: il suono di adesso (segue le manopole), quello registrato, e le versioni fatte dopo. "Prova più preset" ne crea tante insieme, "Tieni questo suono" ferma quello di adesso, "Stesso volume" le porta tutte alla stessa forza (LUFS). La catena e la chitarra pulita restano come sono.
  - Varianti A, B, C, D (tasti 1-4): quattro catene complete dentro al progetto, per passare dalla strofa al ritornello con un clic. Una variante vuota parte dal suono di adesso.
  - Looper: la linguetta accanto a Registra. Un pulsante solo registra il giro, lo chiude e aggiunge strati, fino a quattro; preset e volume della chitarra non toccano il loop. Lunghezza libera o da 1 a 8 battute, partenza a battuta, alla prima nota o subito. Ogni strato si silenzia, Ctrl+Z riporta quelli tolti, il loop si salva con il progetto e "Salva loop" ne fa una clip a tempo. Un pedale MIDI basta per tutto: un colpo, due colpi, tenuto premuto. Nell'export il loop non c'è.
  - Modalità live (F11 nella vista chitarra): preset in pulsanti grandi (tasti 1-8 e frecce), effetti da accendere al volo, volume, accordatore leggibile da lontano, registrazione, e la pagina del looper con il pulsante grande. Esc per uscire.
  - Finestra compatta: preset, accordatore, quattro manopole, registrazione e ascolto; resta sopra alle altre finestre mentre Ondaria è ridotta a icona.
  - Un clic sull'accordatore zittisce la chitarra e lo lascia acceso.
  - Riaprendo un progetto l'ascolto resta spento finché non lo accendi, a meno di aver scelto le cuffie. Provato solo con una chitarra simulata: il timbro va ancora giudicato con uno strumento vero.
- **Manopole uguali per tutti i device e i plugin:** Maiusc per la regolazione fine, doppio clic per il valore iniziale (segnato da un puntino), rotella, clic sul numero per scriverlo. Ctrl+Z annulla anche i movimenti delle manopole.
- **Preset dei device:** la cartella nell'intestazione del device (o il clic destro) salva le impostazioni con un nome e le richiama in qualsiasi progetto. "Valori iniziali" riporta tutto com'era all'inizio, e Ctrl+Z annulla in un colpo solo. Valgono per i device di Ondaria e per quelli integrati; i plugin esterni usano i loro. Ogni preset è un piccolo file, quindi si copia e si condivide.
- **Device che si vedono:** l'EQ mostra la sua curva con un punto per banda da trascinare (rotella per la larghezza, doppio clic per azzerare), il filtro la curva con la frequenza di taglio, il compressore la curva ingresso/uscita con la soglia da trascinare e la traccia che lo comanda. Il synth mostra l'inviluppo; delay, riverbero, chorus e phaser il loro valore principale su un piccolo display. Il phaser ha le manopole di velocità, profondità e risonanza, che per ora non si possono automatizzare.
- **Sidechain del compressore:** sotto la curva si sceglie un'altra traccia, per esempio la cassa, che decide quando abbassare il suono; compare allora la manopola Sidechain, che ne regola il livello. Una traccia sorgente funziona anche se è muta. Non vale dentro un rack, e una traccia che ne segue un'altra non si può congelare finché il sidechain è acceso.
- **Campionatore:** "Carica campioni", oppure trascina i file sulla scheda dalla libreria o dal computer. Un campione solo si suona su tutta la tastiera; da due in su ognuno ha il suo tasto, da C1 in poi, come in una batteria. Di ognuno si regolano nota, tasti, volume e se suona per intero; clic destro per sostituirlo o toglierlo. I file restano dove sono.
- **Pannelli a misura:** trascina il bordo del browser o quello del pannello in basso per cambiarne la misura, doppio clic per tornare a quella di partenza. La catena di device e l'editor delle clip ricordano ognuno la propria altezza. "Riduci" nell'intestazione lascia del pannello in basso la sola barra; "Apri" e le schede Device e Clip lo riaprono. Nelle finestre basse parte ridotto, per lasciare spazio alle scene, finché non scegli tu. Le misure restano al riavvio.
- **Animazioni e colore:** la testina scorre fluida in arrangement e piano roll, le clip si illuminano quando partono e pulsano a tempo, i pannelli si aprono con una transizione morbida. Il colore della traccia segue la traccia ovunque: intestazioni, fader, mixer, device e corsie. I meter tengono il picco per un attimo prima di farlo scendere.
- **Progetti:** nuovo, apri, salva, salva con nome. Ogni modifica si annulla con Ctrl+Z.
- **Export (Ctrl+Shift+R):** il brano intero o solo il loop diventa un file WAV (16, 24 o 32 bit float), FLAC, MP3 (192-320 kb/s) o Ogg Vorbis, a 44.1, 48 o 96 kHz. Con "Stem" esce un file per ogni traccia con clip, numerato e allineato all'inizio del brano, pronto da importare altrove. Si può normalizzare il picco a -0.3 dB e lasciar finire riverberi e delay oltre la fine. Il render gira in sottofondo con la sua barra di avanzamento. L'MP3 usa la libreria LAME del sistema: su Arch `pacman -S lame`, su Windows `libmp3lame.dll` accanto al programma.
- **Freeze e appiattimento:** dal menu della traccia (clic destro sull'intestazione) o dalla palette, "Congela traccia" calcola una volta la traccia con i suoi device in un file, e da lì in poi suona quello: synth ed effetti pesanti smettono di usare la CPU. Fader, pan e quello che sta dopo il fader restano vivi. Una traccia congelata ha un fiocco nell'intestazione e un velo sulle clip, che restano visibili ma non si modificano (né note né device) finché non la scongeli. Il freeze resta anche chiudendo e riaprendo il progetto. "Appiattisci" fa un passo in più: sostituisce clip e device con una clip audio del risultato (in `Appiattite/` accanto al progetto), e Ctrl+Z torna indietro.
- **Warp audio:** i campioni e i loop importati seguono il tempo del progetto senza cambiare altezza. Il tempo originale viene stimato dalla durata (loop di 1, 2, 4... battute) e dagli attacchi. Selezionando una clip audio, il pannello Clip mostra:
  - Warp acceso o spento e il modo: Completo (alta qualità), Leggero (meno CPU) o Ripitch (cambia velocità e altezza insieme, come un giradischi);
  - il tempo originale, con ÷2 e ×2;
  - trasposizione in semitoni, accordatura fine in cent, volume e "Al contrario";
  - la forma d'onda con i marker di warp: doppio clic aggiunge un marker, trascinandolo si stira l'audio prima e dopo (Ctrl senza griglia), doppio clic lo toglie.
  Lo stretch usa Signalsmith Stretch (MIT). Alcuni errori di allineamento del motore sono corretti da una patch in `patches/`: senza, le clip rallentate suonavano fino a 0,1 s in anticipo.
- **Rack di device:** più catene di device in parallelo dentro un solo device, come strati di strumenti o effetti in parallelo. Ogni catena ha volume, accensione e solo; le uscite si sommano.
  - Ctrl+G mette in un rack i device selezionati (clic sul titolo, Maiusc per più di uno) o tutti quelli della traccia; Ctrl+Maiusc+G lo separa se ha una sola catena. "Rack" nel browser ne aggiunge uno vuoto.
  - Cliccando una catena si vedono i suoi device accanto al rack, e i device aggiunti dal browser finiscono lì.
  - Otto macro: clic destro su una manopola di un device del rack, "Assegna alla macro". Dal clic destro sulla macro si rinomina e si sceglie l'intervallo di ogni parametro (anche al contrario). I movimenti si annullano con Ctrl+Z.
- **Plugin in un processo separato:** un plugin instabile può girare isolato, così se va in crash o si blocca muore solo il suo processo. Ondaria continua a suonare, il device tace e la barra in basso avvisa; lo stato resta l'ultimo buono, quindi il progetto non perde niente.
  - Clic destro sul device, "Esegui in un processo separato", oppure dal menu principale "Plugin in un processo separato": nessuno, solo quelli scelti (predefinito) o tutti.
  - Se il processo separato non può partire, il plugin resta spento e il device lo dice: Ondaria non lo carica mai al suo interno senza che tu lo scelga. Le impostazioni restano nel progetto; dal clic destro puoi riprovare.
  - Il motore audio non aspetta mai un plugin isolato: usa la sua uscita un blocco dopo. Il ritardo è dichiarato, quindi le altre tracce restano allineate; suonando dal vivo si aggiunge un blocco di latenza. Se il plugin è in ritardo si sente silenzio, e se resta bloccato per 5 secondi viene fermato.
  - Un punto accanto al formato indica i device isolati (rosso se il processo è morto). "Riavvia il plugin" lo ricarica con l'ultimo stato.
  - L'audio passa in memoria condivisa, un blocco alla volta; la finestra del plugin si apre a parte.
- **Associa MIDI** (Ctrl+M): clicca un comando, muovi una manopola o premi un pulsante del controller, e da lì lo comanda. Volumi, mandate, device, macro, clip, scene, trasporto e preset della chitarra; con intervallo, curva, aggancio morbido e manopole senza fine.
- **Tastiera MIDI su schermo** per suonare gli strumenti anche senza controller.
- **Manuale:** `F1` lo apre accanto al progetto, sulla pagina di quello che c'è sotto il mouse. Ha indice, ricerca e figure; lo stesso testo si esporta in PDF (vedi `docs/manuale/LEGGIMI.md`).
- **Tablet (prova):** dal menu, "Collega un tablet..." mostra un codice da inquadrare; sul tablet si apre una pagina con avvia e ferma, una tastiera di due ottave che suona la traccia selezionata o armata, e "Misura il ritardo". Non si installa niente. Serve la stessa rete: il Wi-Fi, oppure il cavo USB con il tethering USB acceso sul tablet, che per suonare è più regolare. Il collegamento è spento finché non apri il pannello, e si collega solo chi ha il codice. La pagina non è cifrata: usalo su una rete di cui ti fidi.
- **Thread audio:** al massimo 4, compreso quello della scheda. Se un progetto molto pesante non ce la fa e la CPU ha molti core, si può alzare avviando Ondaria con la variabile d'ambiente `ONDARIA_THREAD_AUDIO=8`.
- **Impostazioni audio e MIDI** (dal menu), in quattro pagine:
  - Scheda: da dove entra e da dove esce il suono, il ritardo stimato mentre suoni con la grandezza del blocco, la frequenza, e se gli altri programmi possono suonare insieme a Ondaria. Ogni scheda compare una volta sola, con tutti i suoi canali.
  - Ingressi: nome, livello, acceso o spento, stereo. Uscite: nome, suono di prova, da dove esce il Master. MIDI: quali controller usare.
- **JACK e PipeWire (Linux):** "Suonano insieme" usa JACK. Con PipeWire serve la sua libreria JACK (su Arch il pacchetto `pipewire-jack`): Ondaria chiede un blocco di 128 campioni a 48 kHz, che si cambia nelle impostazioni. Se l'avvii con `pw-jack -p 256` tiene quello, finché non ne scegli uno dal pannello. Se l'audio salta più volte, Ondaria consiglia il blocco più grande. Con un server JACK classico il blocco lo decide il server. "Solo Ondaria" apre la scheda direttamente con ALSA.
- **Diagnostica audio:** clic su CPU in basso a destra, o dal menu. Mostra scheda, buffer, latenza dichiarata, carico e le interruzioni dell'audio con l'ora e la causa (XRUN del driver, progetto troppo pesante, plugin isolato in ritardo). La scritta CPU diventa rossa per qualche secondo dopo un'interruzione. "Copia rapporto" mette tutto negli appunti.
- **Prove di riferimento** (menu, o palette): creano una sessione acustica o elettrica con suoni sintetici, effetti, mandate e automazioni, sempre uguale, per confrontare computer e versioni. La prova di durata fa suonare il progetto aperto per 5 minuti o un'ora e scrive in `Documenti/Ondaria/Rapporti` se l'audio si è interrotto. L'obiettivo è un'ora a 48 kHz e 128 campioni senza interruzioni.
- **Registrazione che si vede mentre suoni:** durante la registrazione la clip rossa mostra subito la forma d'onda dell'audio in arrivo, o le note MIDI che stai suonando (quelle tenute si allungano in tempo reale), sia nell'arrangement sia negli slot della session view.
- **Zoom che cambia il dettaglio:** con la griglia "auto" la quantizzazione segue lo zoom (da gruppi di battute fino a 1/32) e il pulsante mostra quella in uso. Il righello aggiunge i movimenti ("3.2") quando c'è spazio; le clip molto strette diventano blocchi di colore e, zoomando, le note mostrano la velocity.
- **Barra informazioni:** passando sopra clip, slot, tracce e pulsanti, la barra in basso spiega cosa fa quell'elemento e con quali tasti (come la Info View di altri DAW). I pulsanti hanno anche il tooltip.
- **Tema chiaro o scuro e scala dell'interfaccia:** dal menu principale o dalla palette. La scala (85-200%) serve sugli schermi HiDPI; tema e scala vengono ricordati. In tutti e due i temi i testi non scendono sotto gli 11 px (10,5 per i numeri) e forme d'onda e note restano ben visibili anche sul chiaro.
- **Modalità performance (F11):** per suonare dal vivo nasconde browser e pannello dettaglio, ingrandisce slot e nomi delle clip, spegne il lampeggio a tempo e passa a schermo intero. F11 o Esc per uscire.

### Scorciatoie

| Tasto | Azione |
| --- | --- |
| Spazio | Riproduci / ferma |
| Tab | Session view / arrangement |
| Ctrl+K | Palette comandi |
| Ctrl+T | Nuova traccia |
| Ctrl+Z, Ctrl+Shift+Z | Annulla, ripeti |
| Ctrl+N, Ctrl+O, Ctrl+S, Ctrl+Shift+S | Nuovo, apri, salva, salva con nome |
| Ctrl+F | Cerca nel browser |
| Ctrl+G, Ctrl+Shift+G | Raggruppa le tracce scelte (o metti i device in un rack), separa il gruppo o il rack |
| Ctrl+clic, Shift+clic su un'intestazione | Scegli più tracce |
| F9 | Registra nell'arrangement |
| F11 | Modalità performance (Esc per uscire) |
| Ctrl+Shift+C | Cattura quello che hai appena suonato |
| Ctrl+Shift+R | Esporta audio (mix o stem) |
| Ctrl+C, Ctrl+X, Ctrl+V | Copia, taglia, incolla le clip alla testina (arrangement) |
| Ctrl+D | Duplica le clip (arrangement) |
| Ctrl+E | Dividi le clip alla testina (arrangement) |
| Ctrl+J | Unisci le clip (arrangement) |
| Ctrl+A | Seleziona tutte le clip (arrangement) |
| Ctrl+C, X, V, D | Copia, taglia, incolla, duplica le note (piano roll) |
| 0 | Silenzia o riattiva le clip (arrangement) |
| Canc | Elimina la clip o le note selezionate |

## Scaricare una versione pronta

Ogni modifica unita in `main` che supera i controlli diventa una [release](https://github.com/jankie98/ondaria/releases/latest), con un pacchetto per Linux (`Ondaria-linux-x64.tar.gz`) e uno per Windows (`Ondaria-windows-x64.zip`). Da lì in poi Ondaria si aggiorna da sola: `☰ › Aggiorna Ondaria...` (`src/session/Updater.*`). Una copia compilata a mano non si aggiorna. I pacchetti delle pull request si scaricano dalla scheda **Actions**. Tieni `ondaria-plugin-scanner` nella stessa cartella di Ondaria.

Su Linux, dopo aver estratto il pacchetto, `./installa.sh` aggiunge Ondaria al menu delle applicazioni con la sua icona (solo per il tuo utente, senza sudo). Su Windows l'icona è già dentro `Ondaria.exe`.

## Compilare

Requisiti: CMake 3.22+, un compilatore C++20 (GCC 11+, Clang 14+ o Visual Studio 2022).

```bash
git clone --recurse-submodules <url-del-repository> ondaria
cd ondaria
```

**Linux (Ubuntu/Debian):**

```bash
sudo apt install ninja-build libasound2-dev libjack-jackd2-dev ladspa-sdk libfreetype-dev \
  libfontconfig1-dev libx11-dev libxcomposite-dev libxcursor-dev libxext-dev libxinerama-dev \
  libxrandr-dev libxrender-dev libxi-dev libglu1-mesa-dev mesa-common-dev libgl-dev \
  libcurl4-openssl-dev
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/Sonora_artefacts/Release/Ondaria
# facoltativo: installa app, voce di menu e icona (prefisso predefinito /usr/local)
sudo cmake --install build --component ondaria
```

**Windows (Visual Studio 2022):**

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
.\build\Sonora_artefacts\Release\Ondaria.exe
```

**Prova di un'ora (Linux con PipeWire):**

1. Installa la libreria JACK di PipeWire e dai all'audio la precedenza sugli altri programmi. Su Arch: `sudo pacman -S pipewire-jack realtime-privileges`, poi `sudo gpasswd -a $USER realtime`, e rientra nella sessione.
2. In Ondaria: Impostazioni audio e MIDI, pagina Scheda. Scegli la scheda, 128 campioni, 48 kHz e "Suonano insieme".
3. Dal menu, Prove di riferimento: crea la sessione acustica e avvia la prova, prima da 5 minuti e poi da un'ora.
4. Il rapporto finisce in `Documenti/Ondaria/Rapporti`.

**Test:** `ctest --test-dir build -C Release --output-on-failure`. I test caricano due plugin CLAP di prova (uno valido e uno che va in crash) e verificano parametri, audio, note, stato, latenza e scansione isolata.

## Struttura

```
src/app/       interfaccia: tema, barra superiore, session view, browser, catena di device, palette comandi
src/session/   logica della session view (clip, scene, lancio quantizzato), separata dall'interfaccia
src/host/      host dei plugin: formato CLAP, registro dei formati, scansione e plugin isolati
src/scanner/   ondaria-plugin-scanner, il processo che scansiona un plugin alla volta o ospita un plugin isolato
tests/         test automatici e plugin CLAP di prova
external/      sottomoduli: Tracktion Engine (con JUCE), SDK CLAP e NeuralAmpModelerCore; qrcodegen è copiato qui
docs/          architettura e roadmap
resources/     font dell'interfaccia (Inter e JetBrains Mono, SIL Open Font License), icona dell'app, file .desktop per Linux
```

## Licenza

AGPL-3.0-or-later (vedi `LICENSE`). JUCE è distribuito con licenza AGPLv3 e Tracktion Engine con GPLv3 o successiva, entrambe compatibili. I modelli NAM suonano con [NeuralAmpModelerCore](https://github.com/sdatkinson/NeuralAmpModelerCore) (MIT), che usa Eigen (MPL 2.0), nlohmann/json (MIT) e il ricampionatore di AudioDSPTools (MIT) e iPlug2 (licenza permissiva in stile zlib). I codici da inquadrare li disegna [qrcodegen](https://www.nayuki.io/page/qr-code-generator-library) di Project Nayuki (MIT, versione 1.8.0). I font Inter e JetBrains Mono sono distribuiti con la SIL Open Font License 1.1 (testi in `resources/fonts`).
