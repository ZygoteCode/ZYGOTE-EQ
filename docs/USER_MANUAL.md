# Manuale d'uso — ZYGOTE EQ 0.1.0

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

## 8. Barra di stato

Mostra il comportamento reale della curva corrente: scarto dagli slider ai centri delle bande, picco e minimo della
risposta, avvisi (boost oltre +15 dB, target più fine della risoluzione). A destra latenza (0 campioni in questa
versione) e sample rate.

## 9. Limiti della versione 0.1.0

Solo fase minima (le modalità a fase lineare e mista arriveranno in seguito); funzioni adattive, rilevazione di
risonanze, audition, confronto A/B/C e compensazione del guadagno non sono ancora presenti; non sono stati fatti test
d'ascolto formali. Vedere `DEVELOPMENT_ROADMAP.md`.
