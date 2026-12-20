# Manuale d'uso — ZYGOTE EQ 0.4.0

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

## 8. Fase minima o lineare

La riga sotto i modi sceglie **MIN PHASE** (filtri IIR, latenza zero) o **LINEAR** (un FIR con esattamente lo stesso
modulo e nessuno sfasamento). QUALITY regola la lunghezza del FIR: Standard 4096, High 8192, Max 16384 tap a 48 kHz, con
latenza di 48, 91 o 176 ms; più lungo = più preciso alle basse frequenze. La latenza è comunicata all'host, che la
compensa. Al cambio l'uscita sfuma brevemente (10 ms giù e 10 ms su) e il passaggio avviene dopo 0.1–0.4 s, il tempo di
preparare il FIR. La fase lineare evita la distorsione di fase ma introduce pre-ringing sui movimenti forti a bassa
frequenza: confrontare a orecchio.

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
frequenza e soglia. La barra sotto il titolo mostra il guadagno applicato in quel momento e il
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

## 14b. Disegno a mano libera

Con **DRAW** (sopra i fader) o **Ctrl + trascinamento** sul display si disegna la curva: ogni fader che il tratto
attraversa prende il valore del tratto in quel punto. Un tratto intero è un solo passo di undo.

## 15. Limiti della versione 0.4.0

La fase mista non è offerta (verifica brevettuale in sospeso). Le soglie di rilevatore e problem finder sono proposte di
progetto non ancora calibrate su materiale reale etichettato. Non sono stati fatti test d'ascolto formali né prove in una
serie di DAW. Vedere `DEVELOPMENT_ROADMAP.md`.
