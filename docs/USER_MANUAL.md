# Manuale d'uso — ZYGOTE EQ 0.5.0

ZYGOTE EQ è un equalizzatore grafico a 10, 15 o 31 bande. I testi dell'interfaccia sono in inglese; qui sono riportati
tra virgolette o in maiuscolo come appaiono.

## 1. Installazione

Copiare l'intera cartella `ZYGOTE EQ.vst3` in `C:\Program Files\Common Files\VST3\` (servono i diritti di
amministratore) e far ripetere la scansione dei plugin all'host. Il plugin appare come "ZYGOTE EQ" di "ZygoteCode",
categoria Fx | EQ. La versione Standalone (`ZYGOTE EQ.exe`) non richiede installazione.

## 2. Flusso di lavoro rapido

1. Scegliere il layout (10, 15 o 31 bande) e il modo (PRECISION per avere esattamente ciò che si disegna).
2. Muovere i fader o trascinare i marcatori sul display. La linea azzurra è la risposta reale, la linea tratteggiata
   arancione è la curva degli slider.
3. Attivare HIGH-PASS / LOW-PASS se serve, regolare OUTPUT per compensare il livello.
4. Salvare con SAVE o partire da un preset della barra in alto.

## 3. Modi di banda

Dalla 0.4.0 c'è un quarto modo, **Perceptual**: le bande di Precision risolte per il minimo errore che l'orecchio
risolve tra i centri delle bande (larghezze dei filtri uditivi, ERB). Tra i centri la curva segue gli slider più da
vicino; ai centri può mancare un'impostazione ripida di una frazione di dB (`MATHEMATICAL_MODEL.md` §3.5).

- **CLASSIC** — bande a Q costante, guadagno del filtro uguale allo slider: le bande vicine si sommano come in un graphic
  EQ tradizionale. La barra di stato mostra di quanto la risposta si discosta dagli slider.
- **PRECISION** — la tecnologia ZPBA: ogni slider è il guadagno ottenuto alla frequenza della sua banda (scarto misurato
  ≤ 0.005 dB per impostazioni entro ±12 dB). Tra due bande la curva è quella, liscia, dei filtri; se si chiede un
  dettaglio più fine della risoluzione di banda, la barra di stato lo segnala.
- **MUSICAL** — bande proportional-Q: ampie per piccoli movimenti, più strette per i grandi, senza compensazione; WIDTH
  allarga o stringe le bande.

Cambiare layout porta la curva corrente nel nuovo layout (campionando la curva degli slider), e ogni layout conserva i
propri slider.

## 4. Fader di banda

- trascinare: cambia il guadagno (Shift: regolazione fine);
- doppio clic: 0 dB;
- Ctrl-clic: seleziona/deseleziona bande; trascinando una banda selezionata tutte le bande selezionate si muovono dello
  stesso valore;
- tasti freccia sul fader con il focus: ±0.1 dB;
- clic destro: azzera la banda o tutte, seleziona tutto, inverti la curva, dimezzala, appiattisci la selezione alla sua
  media.

## 5. Display

- curva azzurra: risposta reale dell'intera catena (bande + passa-alto/basso), calcolata dagli stessi filtri che
  elaborano l'audio;
- tratteggio arancione: curva degli slider; marcatori arancioni (gialli se selezionati) trascinabili in verticale,
  doppio clic per azzerare;
- curve viola sottili: risposta delle singole bande (BANDS);
- linea rossa (DIFF): differenza tra la curva degli slider e il risultato delle bande;
- spettro: PRE (riempito, ingresso) e POST (linea, uscita), scala dBFS a destra; ANALYZER apre dimensione FFT, media,
  smoothing, tilt di visualizzazione e picco;
- RANGE: scala verticale ±6, ±12, ±18, ±24 dB;
- passando col mouse si leggono frequenza, guadagno reale e target.

## 6. Pannello laterale

INPUT e OUTPUT (guadagni prima e dopo l'equalizzatore), SCALE (moltiplica tutti gli slider: 0 % piatto, 200 % doppio),
WIDTH (solo Musical), HIGH-PASS e LOW-PASS (Butterworth, 6–48 dB/ottava), meter IN/OUT con picco, hold e RMS (tacca
azzurra). STEREO sceglie cosa elaborare: entrambi i canali, solo Mid, solo Side, solo Left o solo Right.

## 7. Preset e undo

La barra dei preset offre precedente/successivo, menu per categorie, preferiti (stella), SAVE e un menu con salva come,
rinomina, duplica, elimina (nel cestino), apri cartella e descrizione del preset (uso, sorgente, risultato atteso,
avvertenze). I preset sono punti di partenza: ascoltare sempre il risultato nel contesto. UNDO/REDO (Ctrl+Z / Ctrl+Y)
annullano i gesti completi.

**Browser dei preset** (menu dei preset, "Browse, search and preview..."): la ricerca guarda nome, categoria,
descrizione, uso e sorgente (devono comparire tutte le parole scritte); i tag filtrano per categoria, preferiti,
preset utente e per ciò che il preset usa (Adaptive, Dynamic). Un clic su un preset lo fa **ascoltare in anteprima**
(viene applicato mentre il browser è aperto); LOAD o un doppio clic lo tengono; CANCEL o Esc rimettono ogni parametro
esattamente com'era all'apertura.

**Cronologia**: ogni passo di undo porta il nome di ciò che ha cambiato (per esempio "31-band 1 kHz", "... and more"
se il gesto ha mosso più parametri). Clic destro su UNDO o REDO: l'elenco dei passi; sceglierne uno torna indietro (o
avanti) di tutti i passi fino a quello.

**MIDI learn**: clic destro su una manopola, un interruttore o un fader (dal menu del fader, "MIDI learn and other
parameter actions") e "MIDI learn", poi muovere un controller: da quel momento il controller (CC su un canale) muove
il parametro, e l'host registra i movimenti come automazione. Le assegnazioni si salvano con la sessione; dallo
stesso menu si dimenticano o si riporta il parametro al valore predefinito. Mentre il plug-in aspetta un controller
la barra di stato lo dice.

## 8. Fase minima, lineare o naturale

La riga sotto i modi sceglie:

- **MIN PHASE**: filtri IIR, latenza zero, la fase "analogica" della curva (vicino a Nyquist le campane restano
  quelle analogiche nel modulo).
- **LINEAR**: un FIR con esattamente lo stesso modulo e nessuno sfasamento. QUALITY regola la lunghezza del FIR a
  48 kHz: Lowest 512, Lower 1024, Low 2048, Standard 4096, High 8192, Max 16384, Ultra 32768 tap; la latenza è metà
  della lunghezza (da 5.3 ms a 341 ms). Più lungo = più preciso alle basse frequenze; le qualità corte sono pensate per
  lavorare in fase lineare sulle frequenze medie e alte con poca latenza (Lowest segue la curva sopra circa 2.5 kHz).
- **NATURAL**: un FIR con il modulo e la fase dei filtri analogici, anche vicino a Nyquist dove i filtri IIR si
  piegano; latenza 64 campioni a 44.1–48 kHz (1.3 ms; 128 a 88.2–96, 256 a 176.4–192 kHz) qualunque sia la qualità,
  nessun pre-ringing oltre quel ritardo. La qualità decide solo quanto il FIR risolve le basse frequenze.

La latenza è comunicata all'host, che la compensa. Al cambio l'uscita sfuma brevemente (10 ms giù e 10 ms su) e il
passaggio avviene dopo 0.1–0.4 s, il tempo di preparare il FIR. La fase lineare evita la distorsione di fase ma
introduce pre-ringing sui movimenti forti a bassa frequenza: confrontare a orecchio.

## 9. Compensazione del guadagno

**OFF**, **CURVE** o **PROGRAM**: compensa la variazione di livello che la curva produce, così un confronto con il
bypass o tra curve non è deciso dal volume. CURVE la calcola su uno spettro di riferimento (−4.5 dB/ottava), PROGRAM sullo
spettro a lungo termine del segnale in ingresso (5 s). WEIGHTING sceglie RMS (potenza) o Loudness (K-weighting
BS.1770, più vicino alla percezione). Il valore applicato è mostrato accanto (GC … dB). Non insegue le bande adattive.

## 10. Confronto A / B / C

A, B e C sono tre curve indipendenti: passare da una all'altra conserva le modifiche di ciascuna (la prima volta uno slot
nuovo parte come copia della curva corrente). COPY copia uno slot in un altro o salva la curva corrente in uno slot
("Store the current curve in A/B/C"). La sottile **striscia di morph** sotto i pulsanti A, B e C fonde gradualmente le curve
salvate: trascinandola da A verso B la curva passa con continuità (guadagni in dB, frequenze e Q su scala logaritmica;
modi e interruttori cambiano a metà); doppio clic torna allo slot più vicino. Il morph non cambia gli slot: una posizione
intermedia resta un blend finché non lo si salva con COPY > Store, oppure finché si modifica un parametro (allora diventa
la curva dello slot attivo). MATCH fa ascoltare ogni curva alla loudness
dell'ingresso (compensazione Program K-pesata), così si confronta il timbro e non il volume. Fase, compensazione e bypass
sono impostazioni di sessione: restano uguali per i tre slot e non vengono toccati dai preset.

## 11. Bande adattive (pagina ADAPTIVE)

Quattro bande che agiscono solo mentre una condizione è vera. Ogni colonna: BAND n (accensione), FREQ, Q, THRESH, RANGE
(massimo taglio o boost), ATTACK, RELEASE, SENS (sensibilità: ginocchio di 6 dB diviso per questo valore), Cut / Boost,
Relative / Absolute, il **percorso stereo** (Stereo, Mid, Side, Left, Right: la banda rileva e agisce solo lì) e la
**sorgente del rivelatore** (Internal oppure Sidechain: la banda ascolta l'ingresso sidechain, per esempio la voce per
fare spazio nella musica o la cassa per abbassare il basso; senza sidechain collegata la banda non agisce e la colonna lo
segnala).

In **Relative** la soglia è in dB sopra due bande adiacenti con lo stesso Q: la banda agisce quando la sua regione sporge
rispetto alle vicine, qualunque sia il livello d'ingresso. Il contrasto di questa misura è limitato: una risonanza di
+12 dB con il Q della banda legge circa +3.5–4 dB (fino a Q 3) e +6 dB a Q 6, mentre il materiale simile a rumore oscilla di
circa ±1.5 dB; serve quindi per risonanze strette e forti, con soglie intorno a 2 dB (il valore predefinito è 3 dB).
In **Absolute** la soglia è un livello in dBFS: è il modo dei de-esser e dei dynamic EQ classici e va regolato sul
materiale guardando la lettura del rivelatore. **LISTEN** fa ascoltare ciò che sente il rivelatore della banda (la sua
regione dell'ingresso o della sidechain), **Δ** ciò che la banda toglie o aggiunge: il modo più rapido per accordare
frequenza e soglia.

**Focus** (dalla 0.5.0, solo in Relative): **Focused** ascolta la banda a Q doppio e la confronta con vicine distanti
almeno un'ottava, con la correzione di potenza che fa leggere 0 dB al rumore rosa: una risonanza di +12 dB legge
+7.4–8.9 dB invece di +3.4–6.5 dB, e una di +6 dB si distingue dal rumore. **Wide** è il rivelatore fino alla 0.4.0.
Le nuove istanze partono in Focused; sessioni e preset della 0.4.0 restano in Wide e suonano identici. Il tempo di
media segue la banda più stretta, quindi Focused è un po' più lento.

**LEARN**: con la banda accesa, far suonare un passaggio tipico; dopo 8 s di segnale non silenzioso la soglia va dove la
banda agisce sul 10 % più forte (taglio) o più debole (boost) di ciò che ha sentito, in un solo passo di undo. Cambiare
il modo di rilevamento durante l'apprendimento lo annulla. La barra sotto il titolo mostra il guadagno applicato in quel momento e il
livello misurato; il display disegna la curva della banda mentre agisce.

## 12. Analisi (pagina ANALYSIS) e ascolto

- **ANALYSE RESONANCES** accende il rilevatore di risonanze: elenca frequenza, Q, prominenza, confidenza e taglio
  suggerito; passando col mouse si vedono i cinque sotto-punteggi. Un suggerimento appare dal 60 %, un'indicazione forte
  dall'80 %. I parziali delle note non sono riportati come risonanze. Una risonanza si trova in due modi: nel contenuto a
  banda larga (respiri, consonanti, transienti, stanza) oppure, su materiale tonale pulito, perché le note che passano
  nella sua regione escono più forti dei loro parziali vicini (indicato con "via partials"); servono alcuni secondi di
  materiale. ADAPT mette una banda adattiva sulla risonanza.
- **FIND PROBLEMS** confronta lo spettro a lungo termine con la tendenza del programma stesso ed elenca le regioni che se ne
  scostano (dopo 3 s): titolo, intervallo, scarto misurato e confidenza; il tooltip spiega cosa si sente di solito e cosa
  provare. APPLY applica una mossa di partenza sui fader (metà dello scarto, al massimo 4 dB; per il rumble un passa-alto
  a 30 Hz). Tutto è annullabile; nulla viene applicato senza un clic.
- **LISTEN** su una riga, oppure **Alt + trascinamento** sul display, fa ascoltare solo quella regione dell'ingresso
  (passa-banda a 0 dB); la barra di stato mostra LISTENING. **Alt + clic** su un fader fa ascoltare la sua banda (con la
  larghezza del modo corrente) finché si tiene premuto. Le sorgenti d'ascolto sono esclusive.

## 12b. Match EQ (pagina MATCH)

Avvicina lo spettro a lungo termine del programma a quello di un riferimento. **Riferimento**: CAPTURE INPUT (si suona il
brano di riferimento attraverso questo canale), SIDECHAIN (il riferimento arriva sulla sidechain, anche mentre il programma
suona sull'ingresso principale) oppure LOAD FILE (WAV, AIFF, FLAC, Ogg, a qualunque frequenza di campionamento).
**Programma**: CAPTURE PROGRAMME cattura l'ingresso, prima dell'equalizzatore. Il grafico mostra i due spettri, la curva di
match e i valori dei fader che ne risultano per il layout corrente. AMOUNT (quanto della curva), SMOOTH (smussamento in
ottave; i fader non sono mai più fini della loro spaziatura), RANGE (limite in dB), LOW e HIGH (intervallo confrontato;
fuori la curva torna a 0 dB). APPLY TO FADERS imposta i fader (un passo di undo) e seleziona Precision, perché ZPBA realizza
esattamente quei valori ai centri. Il silenzio non entra nella media; gli spettri si salvano con la sessione.

## 13. Loudness

Sotto i meter: loudness BS.1770 di ingresso e uscita, momentary (M, 400 ms), short-term (S, 3 s) e integrated (I,
con gate), in LUFS. RESET riavvia la misura integrata.

## 14. Barra di stato e stabilità

Mostra il comportamento reale della curva corrente: scarto dagli slider ai centri delle bande, picco e minimo della
risposta. Dove la curva reale sale sopra la curva target tra le bande (in Classic e Musical perché le bande vicine si
sommano) compaiono triangoli gialli sul display con l'eccesso in dB e la barra lo riporta. **HEADROOM ≈** è una stima del
margine prima del clipping: picco d'ingresso degli ultimi 10 s più la variazione di livello che la curva produce sullo
spettro del programma (quando FIND PROBLEMS è attivo) o su uno spettro di riferimento, più i guadagni; accanto, il picco
d'uscita misurato. La stima suppone che la curva non cambi il fattore di cresta del programma. A destra modo di fase,
latenza in campioni e millisecondi, sample rate e SC quando la sidechain è collegata.

## 14a. Fader dinamici (pagina DYNAMIC)

Ogni fader può muoversi con il livello della propria banda. A sinistra le impostazioni comuni: DYNAMICS (accensione),
Detection, Detector (ingresso o sidechain), THRESH, ATTACK, RELEASE, SENS; a destra un fader arancione per banda con il
suo **Dynamic Range**: 0 dB lascia il fader statico, un valore negativo lascia che la banda tagli fino a quel valore
mentre il suo livello supera la soglia, un valore positivo che la amplifichi. La barra chiara accanto a ogni fader
mostra cosa sta facendo la banda in quel momento, e la curva del display include il cambiamento dinamico.

- **Relative**: la banda contro le vicine distanti un'ottava (0 dB sul rumore rosa): per risonanze e regioni che
  sporgono.
- **Temporal**: la banda contro il proprio livello degli ultimi 3 s: agisce sulle impennate (sibilanti, colpi, note
  che esplodono) qualunque sia il livello medio.
- **Absolute**: la soglia è un livello in dBFS, come un dynamic EQ classico.

Le bande dinamiche sono passa-banda a fase zero sui centri dei fader, in parallelo sull'uscita dell'equalizzatore: una
banda da sola raggiunge esattamente il suo guadagno al centro; più bande vicine attive insieme si sommano.
**Attenzione alle corse ampie su fader vicini** (difetto noto, 0.5.0–0.6.0): la somma non è corretta come nei fader
statici. Tre fader dinamici vicini che tagliano tutti 12 dB danno al centro circa −27 dB con la polarità capovolta, e circa
−6.5 dB ai lati (calcolato dalla formula). Fino alla correzione conviene usare corse piccole, oppure fader dinamici distanti
almeno un'ottava. Dal menu del
clic destro sullo spettro (§5) si può rendere dinamico il fader più vicino a un picco.

## 14c. Posizione stereo per fader

Dal menu di un fader (o della selezione), "Stereo placement": **Global** (segue il modo STEREO, come prima), Stereo,
Mid, Side, Left, Right. I fader fuori dal modo globale mostrano in alto un'etichetta (LR, M, S, L, R) e la barra di
stato riassume quanti fader stanno in ogni posizione. Ogni posizione è risolta da ZPBA solo sui propri fader, quindi
anche in M/S i centri restano esatti in Precision. In fase lineare le posizioni diventano un sistema 2×2 (quattro FIR
con il routing incluso): il passaggio tra una curva senza posizioni e una con posizioni avviene con una breve
dissolvenza al silenzio, come un cambio di qualità. Il display mostra tutti i fader insieme.

## 14b. Disegno a mano libera

Con **DRAW** (sopra i fader) o **Ctrl + trascinamento** sul display si disegna la curva: ogni fader che il tratto
attraversa prende il valore del tratto in quel punto. Un tratto intero è un solo passo di undo.

## 14d. Analizzatore, masking, true peak

Dal menu ANALYZER: **Freeze** ferma l'immagine; **Take a snapshot** salva lo spettro d'uscita come curva tratteggiata
di confronto (Clear the snapshot la toglie); **Show the sidechain spectrum** disegna lo spettro della sidechain;
**Masking: compare with** sceglie un'altra istanza di ZYGOTE EQ nello stesso host (col nome della traccia, se l'host lo
comunica): il suo spettro appare puntinato e le regioni dove raggiunge l'uscita di questa istanza (entro 3 dB o
sopra) sono ombreggiate in rosso. Gli host che eseguono ogni plug-in in un processo separato non mostrano altre
istanze. **Colour-blind safe palette** passa alla palette Okabe–Ito (ruoli distinguibili con protanopia, deuteranopia e
tritanopia; meter blu / arancio / vermiglio); la scelta vale per tutte le istanze.

**Clic destro sullo spettro** (lontano dai marcatori): trova il picco vicino al clic (±1/6 d'ottava) e quanto sporge
sulla sua ottava, e propone di tagliarlo con il fader più vicino, di mettergli sopra una banda adattiva libera
(relativa, Focused, taglio) o di rendere dinamico il fader più vicino. Ogni azione è un passo di undo.

**True peak e headroom**: la barra di stato mostra OUT TP (picco vero, sovracampionato 4×, in dBTP) e una stima
dell'headroom che tiene conto anche di quanto la curva aumenta il fattore di cresta ("crest +x"): le campane strette
alzano i picchi più del livello. Meter, analizzatori e true peak lavorano solo con l'editor aperto (nessun costo a
editor chiuso); la loudness integrata continua sempre.

**Fase lineare**: il display mostra la risposta vera del FIR progettato. Il FIR è corretto ai centri dei fader; se una
curva è più fine di quanto la qualità scelta possa risolvere (per esempio passi alternati di ±12 dB a 1/3 d'ottava
sotto 40 Hz in High), la barra di stato avvisa di quanto manca e una qualità più lunga lo risolve.

**Accessibilità**: con uno screen reader il display è descritto dal riassunto della curva, i meter dalla lettura di
picco e RMS, e la barra di stato è leggibile come testo.

**Fase e ritardo di gruppo** (menu ANALYZER, 0.6.0): *Show the phase response* disegna in verde la fase di ciò che
suona (la cascata IIR in fase minima, il prototipo analogico in fase naturale, nessuna in fase lineare), con la latenza
tolta; *Show the group delay* il ritardo di gruppo in millisecondi, con la latenza compresa. Scale proprie a destra del
grafico; passando col mouse si legge il valore. Sotto il mouse si legge anche la **nota musicale** della frequenza
(La4 = 440 Hz, scarto in cent).

**UI size** (menu ANALYZER): l'intera interfaccia al 75, 100, 125, 150, 175 o 200 %, oltre alla scala dello schermo
dell'host; vale per tutte le istanze. La finestra resta ridimensionabile.

## 14e. Surround

Su una traccia o un bus surround (fino a 16 canali: 5.1, 7.1, 7.1.4, 9.1.6, Ambisonics...) ogni coppia stereo vera
(frontale, surround, laterali, posteriori, wide, altezze) è equalizzata come una traccia stereo e ogni altro canale
(centrale, LFE, componenti ambisoniche) da solo, tutti con le stesse impostazioni. I modi stereo valgono per le coppie:
un canale solo fa parte del segnale mid, quindi fader, filtri e bande adattive posti su Side, Left o Right non lo
toccano, quelli su Stereo o Mid sì. Livelli collegati (la compensazione del guadagno della coppia frontale vale per
tutti), una sola latenza (un cambio di fase o di qualità avviene nello stesso blocco su tutti i canali). Loudness e
true peak contano tutti i canali (BS.1770: LFE escluso, surround laterali pesati 1.41); display, analizzatore e
rilevatori mostrano la coppia frontale. La barra di stato indica il layout e il numero di gruppi.

## 14f. Character

Nel pannello laterale, **CHARACTER** aggiunge una saturazione di tipo analogico dopo la curva: **Clean** (default:
nessuna elaborazione), **Subtle** (morbida, armoniche dispari), **Warm** (asimmetrica, prima la seconda armonica, come
una valvola), **Tape** (le alte saturano prima, come un nastro). **DRIVE** (0–24 dB) decide quanto forte il segnale
colpisce la curva; il livello è compensato: i segnali deboli passano con guadagno 1, quelli forti si piegano. La curva
lavora sovracampionata (4× a 44.1–48 kHz) con filtri senza latenza: l'aliasing resta sotto −140 dB fino a drive 12.
I filtri di sovracampionamento aggiungono uno sfasamento come un circuito analogico (circa 0.09 ms a 1 kHz), senza
latenza dichiarata. Costo: circa 1 % di un core. Sessioni e preset di versioni precedenti si aprono in Clean.

## 15. Limiti della versione 0.6.0

Fase mista, fase lineare multirate e convoluzione a partizioni non uniformi non sono offerte finché non è fatta una
verifica legale dei brevetti collegati. Le soglie di rilevatore e problem finder sono proposte di progetto non ancora
calibrate su materiale reale etichettato. Il kit per le prove d'ascolto ABX/MUSHRA è pronto (`LISTENING_TESTS.md`),
ma le prove con ascoltatori non sono ancora state fatte; nemmeno le prove in una serie di DAW. Non ci sono build per
macOS né AAX. Vedere `DEVELOPMENT_ROADMAP.md`.
