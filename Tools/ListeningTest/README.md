# Prova d'ascolto ABX e MUSHRA

Pagina web autonoma per prove d'ascolto alla cieca su stimoli a loudness pareggiata, per esempio i render di ZYGOTE EQ
e dei concorrenti: **ABX** (si sente una differenza?) e **MUSHRA** nello stile di ITU-R BS.1534-3 (quanto è buona la
qualità rispetto al riferimento?). Niente dipendenze, niente rete, niente server: si apre `index.html` direttamente dal
disco e tutto resta nel computer.

| file | contenuto |
|---|---|
| `index.html`, `style.css`, `app.js` | la pagina (HTML/CSS/JavaScript ES2020 senza librerie) |
| `make_demo_set.py` | genera un piccolo insieme dimostrativo sintetico in `demo/` (ignorata da git) |

Funziona nelle versioni recenti di Chrome, Edge e Firefox per desktop.

## Come si svolge una sessione

1. Calibrare cuffie o monitor e fissare il livello d'ascolto **prima** della sessione; durante la sessione non va
   cambiato (vedi i limiti).
2. Aprire `index.html` con un doppio clic.
3. Scrivere nome o codice dell'ascoltatore (per l'anonimato basta un codice come `L01`).
4. **Choose test folder...**: scegliere la cartella che contiene `manifest.json`. Le sottocartelle vengono esplorate;
   se ci sono più test (per esempio scegliendo `demo/`, che contiene `abx/` e `mushra/`) compare un elenco da cui
   scegliere. Chrome ed Edge chiedono di confermare il "caricamento": i file non lasciano comunque il computer.
   In alternativa **Choose files...**: selezionare insieme `manifest.json` e tutti i suoi WAV; in questo caso i file
   vengono abbinati per nome.
5. La pagina controlla il manifest, trova i file e legge le intestazioni WAV; errori e avvisi compaiono subito, con il
   punto esatto del problema. **Start session** si attiva solo se non ci sono errori.
6. Le prove vengono presentate in ordine casuale (casella attiva per impostazione predefinita, come chiede
   BS.1534-3 §3).
7. Alla fine compaiono le tabelle dei risultati e il pulsante **Download results (JSON)**. La pagina non conserva
   nulla: il file va scaricato prima di chiuderla (chiudere la scheda durante una sessione chiede conferma).
   **End session** termina in anticipo: le prove complete restano, quella in corso viene salvata come incompleta (una
   prova ABX solo se ha già almeno una risposta).

### ABX

In ogni prova ci sono A, B e X. A ogni turno X è A oppure B, scelto a caso con `crypto.getRandomValues`.
L'ascoltatore ascolta A, B e X quante volte vuole e risponde **X is A** o **X is B**. Durante la prova si vede solo
l'avanzamento (turno 5 di 16); punteggio, valore p e significatività compaiono solo a prova finita. Dopo ogni risposta
la riproduzione si ferma e un blocco di 0,35 s evita le risposte doppie da doppio clic.

### MUSHRA

In ogni prova c'è il pulsante **Reference** (riferimento dichiarato) e gli stimoli numerati 1, 2, 3...: quelli del
manifest più un **riferimento nascosto** (copia del riferimento aggiunta dalla pagina), in ordine casuale diverso a ogni
prova. Ogni stimolo ha un cursore da 0 a 100 con le cinque fasce della scala continua: Excellent 80-100, Good 60-80,
Fair 40-60, Poor 20-40, Bad 0-20. Toccare un cursore porta la riproduzione sul suo stimolo, perché BS.1534-3 §5.4
chiede che si valuti solo lo stimolo che si sta ascoltando. **Next trial** si attiva solo dopo che ogni cursore è
stato mosso almeno una volta.

### Riproduzione

- Tutti i WAV della prova vengono decodificati in `AudioBuffer` prima che la prova inizi. L'`AudioContext` lavora alla
  frequenza di campionamento dei file; se il browser non la accetta, ricampiona e la pagina lo segnala.
- Tutte le sorgenti partono nello stesso istante e restano allineate al campione: il cambio di stimolo sposta solo i
  guadagni, con una dissolvenza incrociata lineare di 5 ms, quindi la posizione di ascolto non cambia.
- **Loop** attiva la ripetizione della regione. La regione si imposta con i campi Start/End (secondi) o trascinando
  sulla forma d'onda (disegnata dal riferimento, A nel caso ABX); un clic sposta la posizione, un doppio clic seleziona
  tutto il file. Senza loop la riproduzione va dalla posizione alla fine della regione; Stop riporta all'inizio della
  regione.
- Se gli stimoli di una prova hanno durate diverse, la riproduzione si ferma alla fine del più corto (avviso al
  caricamento), così la durata non rivela quale stimolo si sta ascoltando.

### Tastiera

| tasto | azione |
|---|---|
| Spazio | play / stop (durante la prova lo spazio non attiva il pulsante che ha il focus) |
| A, B, X | ABX: ascolta A, B o X |
| 1 ... 9 | MUSHRA: ascolta lo stimolo 1-9 |
| R | MUSHRA: ascolta il riferimento |
| L | loop sì / no |
| frecce, Pag su/giù, Home, Fine | MUSHRA: cursore con il focus di 1 o 10 punti, a 0 o a 100 |

## Controllo della loudness

Gli stimoli arrivano già normalizzati dal renderer. Per ogni prova la pagina calcola comunque l'RMS di ogni buffer
(tutti i canali e tutti i campioni) e avvisa se uno stimolo differisce dal riferimento (A nel caso ABX) di più di
**0,2 dB**. Nel caso MUSHRA l'avviso durante la prova dice solo quanti stimoli superano la tolleranza e di quanto, non
quali: il riferimento nascosto avrebbe sempre 0,00 dB e verrebbe riconosciuto. I valori per stimolo sono nei
risultati. L'RMS non è la loudness K-pesata di BS.1770: stimoli filtrati in modo diverso (per esempio un'ancora
passa-basso) possono avere RMS diversi anche con la stessa loudness integrata.

## Formato del manifest

```json
{
  "title": "ZYGOTE EQ contro concorrenti, voce",
  "type": "abx",
  "loudness": "BS.1770 integrated -23 LUFS",
  "trials": [
    { "name": "Voce, campana +3 dB a 3 kHz", "a": "voce/zygote.wav", "b": "voce/concorrente.wav", "repetitions": 16 }
  ]
}
```

```json
{
  "title": "Qualità percepita, mix",
  "type": "mushra",
  "loudness": "BS.1770 integrated -23 LUFS",
  "trials": [
    {
      "name": "Mix 1",
      "reference": "mix1/reference.wav",
      "stimuli": [
        { "id": "zygote", "file": "mix1/zygote.wav", "anchor": false },
        { "id": "concorrente", "file": "mix1/concorrente.wav", "anchor": false },
        { "id": "lp3k5", "file": "mix1/anchor_lp3k5.wav", "anchor": true }
      ]
    }
  ]
}
```

Regole (ogni violazione è un errore, salvo dove è scritto "avviso"):

- `title`: testo non vuoto. `type`: esattamente `"abx"` o `"mushra"`. `loudness`: testo che descrive la
  normalizzazione (avviso se vuoto). `trials`: elenco non vuoto. Ogni prova ha un `name` non vuoto (avviso se due prove
  hanno lo stesso nome).
- ABX: `a` e `b` sono percorsi, `repetitions` è un intero da 1 a 1000. Avviso sotto 5 turni, perché nemmeno un
  punteggio pieno raggiunge p < 0,05 (con 4 turni p minimo = 0,0625). Avviso se `a` e `b` sono lo stesso file: è una
  prova di controllo nulla (atteso circa 50 % di risposte giuste).
- MUSHRA: `reference` è un percorso, `stimuli` un elenco non vuoto di `{ "id", "file", "anchor" }`. `id` è unico nella
  prova e `hidden_reference` è riservato al riferimento nascosto aggiunto dalla pagina; `anchor` è facoltativo
  (`false` se manca) ma, se c'è, deve essere `true` o `false`. Avvisi: più di 12 segnali da valutare
  (BS.1534-3 §5.3), nessuna ancora (§5.1 chiede le versioni passa-basso a 3,5 kHz e 7 kHz), più di 9 segnali da
  valutare (oltre il 9 non c'è un tasto numerico), estratti più lunghi di 12 s (§5.1).
- Chiavi sconosciute: avviso (aiuta a trovare errori di battitura come `repetiton`).
- Percorsi: relativi alla cartella di `manifest.json`, con `/` o `\`; `..` è ammesso finché si resta nella cartella
  scelta; i percorsi assoluti sono errori. Maiuscole e minuscole non contano. Se il percorso non corrisponde, la pagina
  accetta l'unico file selezionato con lo stesso nome (avviso se i file sono stati scelti con la cartella).
- Audio: WAV RIFF PCM 16 o 24 bit oppure float 32 bit (8 e 32 bit interi e float 64 bit: avviso, possono non essere
  decodificati da ogni browser; RF64, ADPCM e altri formati: errore). Frequenze, canali o durate diversi nella stessa
  prova: avviso.
- Gli stimoli con lo stesso `id` in prove diverse vengono riuniti nel riepilogo: usare id coerenti (per esempio
  `zygote`, `pro-q4`, `lp3k5`) in tutte le prove.

Se il JSON non è valido, l'errore indica riga e colonna.

## Statistica

### ABX: test binomiale esatto unilaterale

Ipotesi nulla: l'ascoltatore tira a indovinare, P(risposta giusta) = 1/2. Con k risposte giuste su n turni:

    p = P(K >= k | n, 1/2) = sum_{i=k..n} C(n, i) / 2^n

La prova è **significativa al 5 %** se p < 0,05. Esempio: 12 su 16 danno p = 2517/65536 = 0,0384. Punteggi minimi per
p < 0,05: 7/8, 9/10, 12/16, 15/20 (la pagina mostra quello del numero di turni della prova). Con più prove (più coppie
confrontate) conviene correggere per i confronti multipli, per esempio con Holm-Bonferroni, e non sommare prove diverse.
Il file dei risultati contiene la sequenza delle X e ogni risposta, quindi qualsiasi altra analisi è ripetibile.

### MUSHRA: post-screening (ITU-R BS.1534-3 §4.1.2)

L'ascoltatore viene **segnalato** se valuta il riferimento nascosto sotto 90 in **più del 15 %** delle prove
completate (3 su 20 = 15 % non basta; 1 su 6 = 16,7 % sì; con 6 prove o meno basta un solo voto sotto 90).
BS.1534-3 esclude dall'aggregazione un ascoltatore così. La norma prevede anche un secondo criterio: ancora di qualità
media (7 kHz) sopra 90 in più del 15 % delle prove. Il manifest non distingue l'ancora bassa da quella media, quindi la
pagina lo riporta solo come informazione, usando l'ancora con il voto più alto di ogni prova.

### MUSHRA: media e intervallo di confidenza al 95 %

Per ogni `id` (riferimento nascosto e ancore comprese), sulle n prove completate in cui compare:

    media ± t(0,975; n - 1) * s / sqrt(n)

con s deviazione standard campionaria (divisore n - 1). Il quantile t è calcolato senza librerie: funzione beta
incompleta regolarizzata (frazione continua) e bisezione sulla funzione di ripartizione di Student, forme chiuse per
1 e 2 gradi di libertà; coincide con le tavole (12,706 con 1 grado di libertà, 2,776 con 4, 2,228 con 10, 2,042 con 30).
Con n < 2 l'intervallo non esiste. L'intervallo non viene tagliato a 0-100. È l'intervallo di **un** ascoltatore
sulle prove della sessione: per un panel si riuniscono i file degli ascoltatori che superano il post-screening e si
segue BS.1534-3 §9 (esplorazione dei dati, normalità, eventualmente mediane o ANOVA a misure ripetute).

## File dei risultati

Nome: `zeq-listening-<tipo>-<ascoltatore>-<AAAAMMGG-hhmmss>.json`. Contenuto principale:

- `format` (`zygote-eq-listening-test-results`), `format_version`, `app` (versione della pagina);
- `test`: titolo, tipo, descrizione della loudness, percorso del manifest;
- `listener`; `session`: inizio e fine (ISO 8601, UTC), durata, fuso orario, `completed` / `ended_early`;
- `environment`: browser, frequenza dell'`AudioContext`, latenze dichiarate dal browser;
- `randomisation`: fonte del caso e ordine delle prove;
- `trials`, uno per prova nell'ordine di presentazione:
  - ABX: file A e B, `x_sequence`, `answers` (turno, X, risposta, giusta o no, tempo di risposta in ms, istante,
    quante volte sono stati scelti A, B e X), `correct`, `rounds`, `p_value`, `significant_5pct`,
    `min_correct_for_5pct`, `complete`;
  - MUSHRA: `presentation_order` (id nell'ordine delle etichette 1, 2, 3...), `conditions` (etichetta, id, file,
    ancora, riferimento nascosto, voto, quante volte è stato scelto), `ratings` (id -> voto), tempo, `complete`;
  - entrambi: `loudness` (RMS per stimolo, differenze, superamenti della tolleranza) e `audio` (frequenze, durata);
  - prove saltate per un errore di decodifica: `skipped: true` con il messaggio;
- `summary`: per ABX i risultati di ogni prova; per MUSHRA le statistiche per `id`, il post-screening, le prove
  incomplete e quelle saltate.

## Insieme dimostrativo

```powershell
.venv\Scripts\python.exe -I Tools\ListeningTest\make_demo_set.py
```

Scrive `demo/abx/` (rumore rosa, lo stesso con una campana +3 dB a 3 kHz Q 1, lo stesso filtrato passa-basso a 3,5 kHz;
due prove da 16 e 8 turni) e `demo/mushra/` (riferimento, campana +3 dB e +1,5 dB, ancora passa-basso a 3,5 kHz; due
prove). Tutti i file sono WAV 48 kHz, 16 bit, stereo, 4 s, con lo stesso RMS (-23 dBFS su entrambi i canali). Il rumore
è costruito nel dominio della frequenza ed è periodico, quindi il file intero si ripete senza clic e i filtri sono
esatti; il passa-basso ideale supera i requisiti dell'ancora di BS.1534-3 §5.1 (ondulazione 0 dB, attenuazione
infinita da 3,5 kHz). Usa solo numpy e la libreria standard.

## Verifica automatica (sviluppo)

- `window.__zeqLoadFiles(fileList, { manifest: "abx/manifest.json" })` è la funzione che la pagina usa per entrambi i
  selettori di file: accetta oggetti `File` (con `webkitRelativePath` per simulare una cartella) e restituisce il
  resoconto (errori, avvisi, test scelto).
- Sotto Node, `require("./app.js")` restituisce le funzioni pure (validazione, abbinamento dei file, intestazioni WAV,
  statistica, riepiloghi) e la classe `Player` del motore di riproduzione, provabile con un `AudioContext` simulato,
  senza avviare l'interfaccia.

## Limiti

- **Non sostituisce una sala d'ascolto controllata.** Ambiente, rumore di fondo, posizione d'ascolto, cuffie o
  altoparlanti (non entrambi nella stessa prova) e livello di riferimento (BS.1534-3 §8: 78 ± 0,25 dBA per il segnale di
  allineamento) restano a carico di chi organizza la prova.
- **La calibrazione di cuffie e monitor e il livello d'ascolto sono a cura dell'utente.** La pagina non ha un controllo
  di volume: il livello si fissa nel sistema e non si cambia durante la sessione.
- Il controllo di loudness è un RMS, non una loudness K-pesata; non corregge niente, avvisa soltanto.
- In loop il punto di giunzione della regione può dare un clic, identico per tutti gli stimoli; con il file intero degli
  stimoli dimostrativi non c'è.
- Se il browser non accetta la frequenza di campionamento dei file, ricampiona (in modo identico per tutti gli stimoli).
- Cursore e tempo tengono conto della latenza di uscita solo se il browser la dichiara; il cambio di stimolo non ne
  dipende.
- La pagina non salva nulla (niente `localStorage`): una scheda chiusa senza scaricare i risultati perde la sessione.
- La cecità vale per l'ascoltatore onesto: chi apre gli strumenti per sviluppatori del browser può leggere lo stato.
- Non riunisce più ascoltatori e non fa ANOVA: si fa a parte con i file JSON.
- Safari non è stato provato.
