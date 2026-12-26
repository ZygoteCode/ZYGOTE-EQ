# Modello matematico — ZYGOTE Perceptual Band Architecture (ZPBA)

Questo documento descrive le equazioni effettivamente implementate in `Source/DSP` (versione 0.1.0), le ragioni
delle scelte e i limiti misurati. Ogni cifra rimanda a un test C++ o a uno script Python riproducibile
(`docs/MEASUREMENTS.md`). Convenzioni: guadagni in dB (positivo = boost), frequenze in Hz, `fs` frequenza di
campionamento, `w = 2π f / fs` pulsazione normalizzata, `s(w) = sin²(w/2)`.

## 0. Convenzioni numeriche

- Coefficienti, stati e calcoli di progetto in `double`; i buffer audio restano `float`.
- Il modulo di una sezione biquad normalizzata `H(z) = (b0 + b1 z⁻¹ + b2 z⁻²) / (1 + a1 z⁻¹ + a2 z⁻²)` si valuta nella
  forma "phi":

  ```
  |N|² = (b0 + b1 + b2)² φ0 + (b0 − b1 + b2)² φ1 − 4 b0 b2 φ2,    φ1 = s(w), φ0 = 1 − s(w), φ2 = 4 φ0 φ1
  ```

  (analogamente per il denominatore con (1, a1, a2)). È algebricamente identica all'espansione in cos w / cos 2w, ma
  forma le somme prima dei quadrati: per una campana a 25 Hz a 44.1 kHz l'espansione classica perde circa quattro cifre
  (errori misurati fino a 1.5·10⁻³ dB) mentre la forma phi resta a precisione piena (test `[matched]`).

## 1. Layout di banda

Centri esatti in base dieci (IEC 61260-1), etichette nominali ISO 266:

```
f_k = 1000 · 10^(k/10) Hz          (griglia a terzi d'ottava, k intero)
31 bande:  k = −17 … 13            (19.95 Hz … 19.95 kHz, etichette 20 … 20k)
15 bande:  k = −16, −14, … , 12    (25 Hz … 16 kHz, convenzione industriale a 2/3 d'ottava, non uno standard)
10 bande:  k = −15, −12, … , 12    (31.5 Hz … 16 kHz, ottave)
```

Le etichette nominali differiscono dai centri esatti di meno dell'1.3 % (test `[layout]`). Ogni layout ha il proprio
insieme di parametri: automatizzare la curva a 31 bande non sposta mai quella a 10.

## 2. Il problema: la curva non è quella degli slider

In un equalizzatore grafico in cascata la risposta in dB è la somma delle risposte delle bande:

```
H(f) = Σ_b P_b(f; g_b)            (dB)
```

dove `P_b(f; g)` è la risposta in dB della campana b con guadagno di filtro g. Se si pone `g_b = t_b` (lo slider),
le bande vicine si sommano e la risposta al centro di una banda differisce dallo slider. Misurato (C++,
`[zpba]` e `Research/Measurements/zpba_validation.md`, 300 impostazioni casuali per riga con slider uniformi in ±12 dB):

| modalità classica (Q costante nominale) | errore max ai centri | p95 |
|---|---|---|
| 31 bande, 48 kHz | 6.98 dB | 6.00 dB |
| 15 bande, 48 kHz | 5.91 dB | 5.24 dB |
| 10 bande, 48 kHz | 5.39 dB | 4.82 dB |

Tutte le bande a +12 dB danno, in somma classica a 31 bande, un errore ai centri superiore a 5 dB (test
"Classic summation deviates from the sliders"; 9.0 dB nel prototipo Python). Il fenomeno è documentato anche dai
costruttori (note di ricerca, `commercial_eq_landscape.md`: due slider proportional-Q adiacenti a +6 dB danno circa
+9 dB secondo Rane).

## 3. Le modalità di banda

Tutte le bande sono campane "matched" (`docs/FILTER_DESIGN.md` §2.3) centrate su `f_k`. La larghezza di banda in ottave
`N` si traduce in `Q = √(2^N) / (2^N − 1)`.

### 3.1 Classic

`g_b = t_b`, `N = spaziatura del layout` (1/3, 2/3 o 1 ottava; Q = 4.318, 2.145, 1.414). È il graphic EQ tradizionale
a Q costante: le bande si sommano. Serve come riferimento e per chi vuole quel comportamento.

### 3.2 Precision (ZPBA)

Gli slider sono **guadagni obiettivo alle frequenze centrali**. I guadagni dei filtri `g` si risolvono imponendo

```
R_i(g) = t_i − Σ_b P_b(f_i; g_b) = 0          per ogni banda i (sistema quadrato n × n)
```

con larghezza `N = 1.4 × spaziatura` (Q = 3.06 per 1/3 d'ottava). Algoritmo (`GraphicSolver::solvePrecision`):

1. punto iniziale `g = t`; se tutti gli slider sono 0 la soluzione è esattamente 0 (sezioni identità);
2. Newton con Jacobiano esatto: `J_ib = ∂P_b(f_i; g_b)/∂g_b`, stimato con un passo di 0.01 dB; il rapporto
   `|H_b(g+h)|²/|H_b(g)|²` è vicino a 1 e il suo logaritmo si calcola con la serie `ln(1+e) ≈ e − e²/2 + e³/3`
   (errore ~e⁴/4 < 10⁻¹¹), che evita 961 logaritmi per iterazione;
3. sistema lineare `J Δ = R` per eliminazione gaussiana con pivoting parziale;
4. passo smorzato: se l'errore massimo non diminuisce si dimezza il passo (al più 4 volte); limite dei guadagni interni
   ±36 dB (`clamped` lo segnala);
5. arresto quando `max_i |R_i| < 0.005 dB` o dopo 10 iterazioni. Il risultato dipende solo dagli ingressi
   (deterministico, nessuna allocazione: test `[zpba][realtime]`).

Il costo misurato è 69 µs per soluzione a 31 bande (Ryzen 5 3600, `zygote_eq_perf`). Nel processore una soluzione
avviene al più ogni ~8 ms di audio (contatore globale di campioni, quindi indipendente dai blocchi dell'host).

**Perché ai soli centri.** Lo studio `Research/Python/zeq/zpba_variants.py` ha confrontato la soluzione ai centri con
griglie dense che seguono un'interpolazione PCHIP tra gli slider: su target irregolari le campane non possono seguire
rette tra punti alternati, e la griglia densa peggiora sia l'errore ai centri sia l'overshoot. Lo studio
`zpba_midpoints.py` misura il compromesso con i punti medi (target = media dei due slider vicini, la metrica usata dalla
letteratura sugli equalizzatori grafici accurati):

| peso dei punti medi | errore max ai centri | errore max ai punti medi |
|---|---|---|
| 0 (scelta attuale) | 0.000 dB | 1.115 dB |
| 0.25 | 0.201 dB | 1.017 dB |
| 1 | 0.584 dB | 0.831 dB |

(31 bande, 48 kHz, 60 impostazioni casuali ±12 dB.) L'errore ai punti medi dipende poco dal peso: è limitato dalla
forma delle campane. ZYGOTE EQ privilegia quindi il punto di controllo esplicito dell'utente (lo slider alla sua
frequenza) e documenta il comportamento tra i centri: overshoot ≤ 0.97 dB e scarto dalla media dei vicini ≤ 1.55 dB
sulle batterie misurate (§6).

**Perché 1.4 × la spaziatura.** Con Q nominale (1.0×) la soluzione ai centri lascia overshoot fino a 2.1 dB tra i
centri; 1.4× porta l'overshoot a 0.72 dB con guadagni interni ≤ 27.1 dB; 1.5/1.6/1.8× aumentano overshoot
(0.83/0.92/1.18 dB) e guadagni interni (`DEVELOPMENT_LOG.md`, 2026-12-20).

### 3.3 Musical

`g_b = t_b` (nessuna compensazione), campane proportional-Q: fattore di larghezza 2 a 0 dB che scende linearmente a 1 a
12 dB e a 0.75 da 15 dB in su, moltiplicato per Width (0.5…2):

```
N(g) = spaziatura × max(0.75, 2 − min(|g|, 15)/12) × Width
```

Movimenti piccoli sono larghi e morbidi, movimenti grandi più mirati. Poiché non c'è compensazione, le bande si sommano
anche più che in Classic (errore ai centri fino a 8.7 dB sulle impostazioni casuali ±12 dB): è un comportamento
"musicale" dichiarato, non una modalità di precisione. La funzione di larghezza è una scelta progettuale da validare con
ascolto (non derivata da un prodotto specifico).

### 3.4 Curve Scale

Tutti gli slider vengono moltiplicati per `scale` ∈ [0, 2] prima della soluzione (0 = piatto, 1 = come disegnato).

### 3.5 Perceptual (0.4.0)

Stesse campane di Precision (stesso Q), ma i guadagni si risolvono ai minimi quadrati pesati su 2n − 1 punti: i centri
`f_k` (peso 1) e i punti medi geometrici `√(f_k f_{k+1})` (peso `r = min(1, B_k / ERB(f))`), dove `B_k` è la larghezza della
banda del layout in Hz e `ERB(f) = 24.7 (4.37 f/1000 + 1)` è la larghezza di banda rettangolare equivalente del filtro
uditivo (Glasberg e Moore, 1990). Il bersaglio nei punti medi è la curva target monotona (§4), che a metà di un intervallo
uniforme vale `(y_k + y_{k+1})/2 + h (m_k − m_{k+1})/8` (pendenze di Fritsch–Carlson, `h` passo in ottave).

```
min_g  Σ_centri (t_i − R_i(g))²  +  Σ_medi r(f_j)² (t_j − R_j(g))²
```

Soluzione: Levenberg–Marquardt a partire dalla soluzione Precision, jacobiana per sonda come in §3.2, al massimo 10
iterazioni, arresto quando il costo migliora di meno dello 0.01 % o i passi scendono sotto 0.001 dB. Misurato con
`zygote_eq_perf` (`MEASUREMENTS.md` §6): 286 µs per soluzione a 31 bande contro 78 µs di Precision; la soluzione resta
sul thread audio, deterministica, al massimo ogni 8 ms mentre i parametri cambiano.

Dove il filtro uditivo è più stretto della spaziatura delle bande (sopra circa 230 Hz a 31 bande) un errore tra due
centri si sente quanto un errore su un centro, e pesa uguale; dove un filtro uditivo copre più bande (in basso) l'orecchio
non risolve il dettaglio tra i centri e il suo peso scende. Misurato contro Precision su una griglia di 1/96 d'ottava con
l'errore pesato sulla scala ERB (`MEASUREMENTS.md` §8.2): l'errore pesato scende in 18 casi su 18 (del 5–36 %), l'errore
massimo in 15 su 18; il prezzo è uno scarto ai centri da 0.18 a 1.5 dB. La modalità è una scelta, non un miglioramento
universale: chi vuole lo slider esatto al centro usa Precision. Lo studio Python del compromesso centri/punti medi con
peso uniforme è in `MEASUREMENTS.md` §2.3.

## 4. Ricostruzione della curva e unica fonte di verità

`makeDesign(params, fs)` produce un `EqDesign`: parametri delle bande dopo la soluzione, coefficienti delle sezioni,
passa-alto e passa-basso. Lo stesso `EqDesign` alimenta:

- il percorso audio (`EqProcessor`), che realizza le stesse sezioni in forma SVF;
- il display della risposta (curva reale, curve delle singole bande, differenza target − risultato);
- i test e il renderer per la validazione Python.

La **curva target** mostrata è un'interpolazione monotona a tratti cubici (Fritsch–Carlson, pendenze a media armonica)
degli slider scalati sull'asse log2 della frequenza, piatta oltre le bande estreme: passa per ogni slider senza
overshoot (test "Target curve passes through the sliders without overshoot").

Verifica della fedeltà (test "The audio path realises exactly the displayed design"): la FFT della risposta impulsiva
reale del processore coincide con `EqDesign::magnitudeDb` entro 0.01 dB da 20 Hz a 0.45 fs a 44.1/48/96 kHz; la
validazione Python indipendente misura scarti ≤ 0.00033 dB (§6).

## 5. Rapporto di stabilità

Per ogni curva l'editor calcola e mostra lo scarto massimo dagli slider ai centri (in Classic/Musical evidenzia
l'interazione; in Precision verifica la soluzione), il picco della risposta reale e la sua frequenza e il minimo. Dalla
0.4.0 l'analisi completa (picchi tra le bande, stima del margine prima del clipping) è descritta in §10. Non impedisce
nessuna scelta: informa.

## 6. Risultati misurati e limiti

| misura | risultato |
|---|---|
| Precision, batteria ±12 dB (fisse + 12 lisce + 12 ruvide), 31/15/10 bande, 44.1/48/96 kHz (C++) | errore max ai centri ≤ 0.0047 dB, overshoot ≤ 0.82 dB |
| Precision, 300 impostazioni casuali ±12 dB per riga (validazione Python indipendente) | centri ≤ 0.005 dB; punti medi ≤ 1.55 dB (p95 ≤ 1.21 dB); overshoot ≤ 0.97 dB; nessuna soluzione al limite |
| Classic, stesse impostazioni | centri fino a 6.98 dB |
| Musical, stesse impostazioni | centri fino a 8.66 dB |

Limiti noti:

- **Range.** Con target irregolari a ±24 dB le campane non bastano (guadagni interni > 36 dB, errori > 14 dB nel
  prototipo): gli slider sono limitati a ±18 dB e l'accuratezza è garantita e misurata per ±12 dB.
- **Bordo alto.** A 44.1/48 kHz la banda a 20 kHz è vicina a Nyquist: il centro resta esatto, la forma della campana no
  (`FILTER_DESIGN.md` §2.3).
- **Tra i centri** la risposta è quella delle campane: liscia, ma non una retta tra slider vicini (vedi §3.2).

## 7. Relazione con lo stato dell'arte

La compensazione dell'interazione tra bande non è un'idea nuova e va citata come tale:

- J. S. Abel, D. P. Berners, "Filter design using second-order peaking and shelving sections", ICMC 2004 (matrice di
  interazione);
- V. Välimäki, J. Liski, "Accurate cascade graphic equalizer", IEEE Signal Processing Letters 24(2), 2017, e J. Liski,
  V. Välimäki, "The quest for the best graphic equalizer", DAFx-17: soluzione ai minimi quadrati su centri e punti medi
  con un raffinamento; errori riportati sotto 1 dB per ±12 dB (0.41 dB zigzag, 0.98 dB caso difficile a terzi
  d'ottava);
- J. Rämö, V. Välimäki, B. Bank, "High-precision parallel graphic equalizer", IEEE/ACM TASLP 2014 (circa 0.64–0.66 dB
  con il doppio delle sezioni);
- un precedente commerciale con brevetto: Rane "Perfect-Q" (RaneNote 154, 2003; US 7,266,205). Lo stato legale e
  l'ambito delle rivendicazioni **non sono stati verificati**: è un punto aperto di freedom-to-operate (§8).

Cosa ZYGOTE EQ fa diversamente, in modo verificabile:

1. campane matched con vincolo a Nyquist e tagli per inversione esatta, così che la soluzione resti valida fino alla
   banda a 20 kHz a 44.1/48 kHz (con campane bilineari il prototipo mostrava errori fino a 7.6 dB a 15–20 kHz);
2. soluzione esatta ai centri con Newton e Jacobiano esatto fino a convergenza (≤ 0.005 dB), invece di un numero fisso
   di raffinamenti, con il compromesso sui punti medi misurato e dichiarato;
3. layout a 15 bande coperto con le stesse garanzie (la letteratura consultata non riporta progetti accurati a 15 bande);
4. un'unica fonte di verità per audio, display e test, con verifica indipendente in Python;
5. realizzazione in SVF trapezoidale per la robustezza sotto modulazione dei coefficienti.

Le cifre della letteratura non sono direttamente confrontabili con le nostre (insiemi di test e definizioni diverse):
il confronto va letto come indicativo.

## 8. Punti aperti

- Verifica di freedom-to-operate (non svolta: rivendicazioni e scadenze non lette) su US 7,266,205 (Rane Perfect-Q) e, per
  le funzioni future, US 11889280, US 12114137 e US 5572443 (miscela o passaggio tra fase minima e lineare) e
  US 6,625,629 (partizionamento della convoluzione), elencati nel report di ricerca (RESEARCH.md).
- Validazione d'ascolto della funzione proportional-Q del modo Musical e della scelta "esatto ai centri".
- Motore di stabilità esteso (analisi dei picchi tra bande, avvisi configurabili).
- Fase mista: implementata nella libreria (`PHASE_BEHAVIOUR.md` §3), non offerta fino alla verifica brevettuale.
- Rilevatore di risonanze e problem finder: calibrazione delle soglie su un corpus reale etichettato (AUC come in
  van Waterschoot e Moonen); il percorso sull'inviluppo dei parziali è implementato dalla 0.3.0 (§9.4, punto 8).

## 9. Funzioni avanzate (M6, nel plugin dalla 0.2.0)

I modelli che seguono sono implementati in `Source/DSP`, testati e collegati al plugin dalla 0.2.0 (parametri,
processore, interfaccia). La fase lineare è descritta in `PHASE_BEHAVIOUR.md`. Le scelte vengono dal report di ricerca
(`RESEARCH.md`); le soglie marcate come proposte vanno calibrate su materiale reale.

### 9.1 Banda adattiva (Adaptive Spectral EQ)

Una banda agisce solo finché vale una condizione misurabile: il livello nella sua banda supera (taglio) o scende sotto
(boost) una soglia, in dBFS (assoluta) o rispetto all'intorno spettrale (relativa).

- **Rivelatore**: L = 10 log10 della media quadratica di BP_{f,Q}(x), con inviluppo di potenza a un polo su 8·Q/f secondi
  (circa otto cicli della larghezza di banda, limitato a 5–500 ms: il rumore filtrato in banda fluttua come 1/√(B·T)).
  Dalla 0.4.0 i passa-banda del rivelatore sono "matched" in modulo (poli per invarianza all'impulso, modulo imposto a DC,
  f0 e Nyquist, `design::bandPassMatched`): quello bilineare si chiude a Nyquist e vicino a 20 kHz misurava una banda più
  stretta del prototipo (errore di modulo fino a 38 dB nella regione entro 24 dB dal picco; matched ≤ 2.7 dB, §8.1 di
  `MEASUREMENTS.md`).
- **Modo relativo**: L_rel = L − media di potenza di due bande laterali con lo stesso Q a f·2^(±s), con
  s = max(1/2, BW) ottave e BW = 2 asinh(1/(2Q))/ln 2 la larghezza a −3 dB della banda: le laterali sono bande a Q costante
  adiacenti e non si sovrappongono mai alla banda stessa. Fino alla 0.3.0 erano fisse a ±1/2 ottava: per Q < 3 si
  sovrapponevano alla banda centrale, vedevano anch'esse l'eccesso e una risonanza di +12 dB leggeva solo +0.6 dB a Q 0.8 e
  +1.5 dB a Q 1.5. Bande a Q costante lasciano passare la stessa potenza di rumore rosa, quindi 0 dB significa "nessun
  eccesso" e la soglia non dipende dal guadagno d'ingresso.
- **Sensibilità del modo relativo** (modello analogico, rumore rosa; misurata nel codice dai test dei preset): una
  risonanza con lo stesso Q della banda legge

  | Q della banda | 0.8 | 1.0 | 1.5 | 2.0 | 3.0 | 4.0 | 6.0 | 12 |
  |---|---|---|---|---|---|---|---|---|
  | risonanza +6 dB | 2.3 | 2.1 | 2.0 | 1.9 | 1.9 | 2.4 | 2.9 | 3.4 |
  | risonanza +12 dB | 4.2 | 4.0 | 3.7 | 3.6 | 3.6 | 4.7 | 6.0 | 7.2 |

  mentre su materiale simile a rumore la lettura oscilla di circa ±1.5 dB (otto cicli di media). È una proprietà della
  misura di potenza in banda: la banda contiene anche il rumore non risonante. Il modo relativo serve quindi a risonanze
  strette e forti (soglie intorno a 2 dB); per de-essing e controlli larghi il modo assoluto (soglia in dBFS, da regolare sul
  materiale) è la scelta adatta, come nei dynamic EQ e de-esser classici. Il valore predefinito della soglia è 3 dB.
- **Guadagno**: taglio g = −range·clamp((L − T)/W, 0, 1), boost g = +range·clamp((T − L)/W, 0, 1), con ginocchio
  W = 6 dB / sensitivity; balistica in dB, attacco τ ≥ max(utente, Q/(π f)), rilascio ≥ 4 volte l'attacco. Il silenzio
  digitale (livello di banda sotto −120 dBFS) non attiva mai la banda: senza questa regola un boost relativo scattava sul
  silenzio (0 dB relativi, sotto la soglia) e una banda in sidechain senza sidechain collegata agiva sul segnale principale.
- **Audio** in forma parallela: y = x + (10^(g/20) − 1)·BP(x), con BP = `design::bandPassMatchedZeroPhase`: poli del
  prototipo analogico per invarianza all'impulso, zero a DC e numeratore risolto dalla condizione complessa N(f0) = D(f0),
  cioè esattamente 1 (0 dB, fase zero) a f0, quindi la banda raggiunge esattamente g a f0 per ogni g. Contro il parallelo
  analogico a ±9 dB l'errore massimo scende da 5.0–8.4 dB (bilineare) a 1.2–2.4 dB a 18 kHz e da 0.014–0.15 a
  0.003–0.11 dB a 1 kHz (§8.1 di `MEASUREMENTS.md`). Un passa-banda "matched" solo in modulo, provato e scartato, sbaglia la
  fase a f0 e quindi la campana in forma parallela (fino a 0.8 dB già a 1 kHz). I coefficienti non cambiano mentre la banda
  lavora: si muove solo il guadagno in avanti, quindi la struttura è stabile per costruzione qualunque sia la modulazione. Il
  passa-banda è una SVF trapezoidale riprogettata senza azzerare gli stati quando l'utente sposta frequenza o Q (smussati
  20 ms nel dominio logaritmico).
- **Stereo per banda** (0.4.0): Stereo (L e R con rivelatore sulla somma), Mid, Side, Left, Right. La banda rileva sul suo
  percorso e agisce solo su di esso (Mid: la variazione si somma a L e R; Side: a L e con segno opposto a R); la variazione è
  esattamente 0 a 0 dB, quindi una banda a riposo resta trasparente bit per bit. Un cambio di percorso dissolve in 30 ms tra
  due slot di stati del passa-banda (quattro corsie): una dissolvenza a zero e ritorno avrebbe fatto risalire di 12 dB per
  20 ms una banda che taglia.
- **Sidechain** (0.4.0): una banda può rilevare dall'ingresso sidechain (stereo o mono, instradato dal suo percorso). La
  sidechain è ritardata della latenza in uso: in fase lineare il rivelatore vede la sidechain allineata con il segnale che
  la banda elabora (il test confronta la rilevazione in sidechain di un segnale con quella interna dello stesso segnale:
  traiettorie di guadagno identiche).
- **Ascolto** (0.4.0): "LISTEN" sostituisce l'uscita con ciò che sente il rivelatore della banda (l'uscita del suo
  passa-banda), "Δ" con ciò che la banda cambia (uscita meno ingresso della banda, sul suo percorso). Le sorgenti d'ascolto
  sono esclusive; un cambio di sorgente dissolve a zero in 10 ms prima di commutare.
- Nel plugin: quattro bande in serie dopo l'equalizzatore grafico, sempre IIR anche in fase lineare; una banda spenta torna
  a 0 dB esatti (aggancio sotto 10⁻⁴ dB) e smette di essere calcolata finché non viene riaccesa o ascoltata.

### 9.2 Compensazione del guadagno

Prevede la variazione di livello della curva corrente su uno spettro e restituisce il guadagno opposto, così che A/B e
bypass non siano falsati dal volume:

    ΔL = 10·log10( Σ_b w_b |H_b|² / Σ_b w_b ),   compensazione = −ΔL

sulle 31 bande a terzi d'ottava 20 Hz–20 kHz, con |H_b|² mediato su 8 punti per banda dalla risposta esatta
dell'EqDesign. Pesi: modo **Curve** w_b = W_b·S_b con S_b potenza di banda di uno spettro di riferimento a densità
f^−1.5 (circa −4.5 dB/ottava) con passa-alto del secondo ordine a 60 Hz; modo **Program** w_b = W_b·P_b con P_b potenza
a lungo termine dell'*ingresso* in banda b (banco di filtri a terzi d'ottava, media su 5 s, congelata sotto −70 dBFS,
bande calibrate su rumore rosa): misura il programma reale ma solo dal lato ingresso, quindi senza anello di
retroazione. W_b è la risposta di potenza del K-weighting al centro di banda (orientamento alla loudness) oppure 1
(RMS). Il risultato dipende solo dal progetto, dalle impostazioni e dalla storia dell'ingresso.

### 9.3 Loudness ITU-R BS.1770-5

K-weighting a due stadi calcolato a ogni frequenza di campionamento dal prototipo analogico usato da libebur128
(shelf f0 = 1681.974 Hz, G = 3.9998 dB, Q = 0.70718; passa-alto RLB f0 = 38.135 Hz, Q = 0.50033), che riproduce i
coefficienti a 48 kHz stampati nella norma. Blocco: L = −0.691 + 10·log10(Σ_i G_i z_i), G = 1 per sinistro e destro.
Sotto-blocchi da 100 ms alimentano momentary (400 ms), short-term (3 s) e integrated (blocchi da 400 ms ogni 100 ms,
gate assoluto −70 LUFS, gate relativo −10 LU, esatto tramite un istogramma a 0.01 LU delle energie dei blocchi).

### 9.4 Rilevatore di risonanze

Gira fuori dal thread audio sul flusso dell'analizzatore e produce candidati con una confidenza i cui sotto-punteggi
sono tutti mostrabili all'utente. Principio: **un picco spettrale non è di per sé un problema**; i parziali di una
melodia si muovono con le note e sono spiegati da una serie armonica, una risonanza resta ferma.

1. **Fronte**: finestra Blackman-Harris a 4 termini (−92 dB), N ≈ fs/5.9 Hz (8192 a 44.1/48 kHz), zero-padding 2×,
   hop N/4.
2. **Modello armonico per trama**: i picchi dello spettro istantaneo (≥ 6 dB sopra la mediana su ±1/2 ottava dei
   livelli a 1/24 d'ottava) alimentano un setaccio armonico polifonico greedy: fino a 3 F0 in 40–1000 Hz, ciascuna
   votata da almeno 4 picchi ≥ 12 dB sopra il pavimento entro min(30 cent, F0/8) dalle sue armoniche (m ≤ 64); a ogni
   giro si considerano i 32 picchi più forti *non ancora spiegati*, così la nota più debole di una transizione o di
   un bicordo non resta esclusa; F0 raffinata ai minimi quadrati, F0 = Σ m·f / Σ m².
3. **Spettro residuo a lungo termine**: i lobi principali dei parziali spiegati vengono mascherati e una media di
   potenza (τ = 1.5 s) si aggiorna solo fuori dalla maschera e solo nelle **trame stabili** (stesso insieme di F0,
   entro 70 cent, delle due trame vicine, oppure nessuna F0 in tutte e tre; l'analisi lavora con una trama di
   ritardo). Tiene ciò che il modello armonico non spiega — colorazione del rumore e risonanze fisse eccitate da
   contenuto a banda larga — e lascia fuori i parziali e gli schizzi delle transizioni tra note.
4. **Candidati**: massimi locali del residuo ≥ 6 dB sopra il suo pavimento (mediane dei due fianchi a 1/4–1/2 ottava,
   loro media ma al massimo 3 dB sotto il fianco più alto: le gonne della risonanza restano fuori dal suo pavimento, una
   pendenza viene interpolata, un precipizio spettrale come il bordo di un passa-basso non diventa un picco) e non più
   di 60 dB sotto il massimo dello spettro non mascherato. Frequenza con interpolazione quadratica in dB; larghezza B a
   metà dell'altezza del picco sul pavimento (in dB), cioè la banda ai punti di guadagno medio che definisce il Q delle
   campane, con la larghezza della finestra alla stessa profondità tolta in quadratura; Q = f/B.
5. **Evidenza e tracking**: un candidato conta in una trama solo se è *acceso* (lo spettro istantaneo attorno a lui è
   entro 10 dB dal suo livello a lungo termine). Tracce entro 25 cent; conferma dopo 3 rilevazioni consecutive,
   spegnimento dopo 5 mancanze a attività recente esaurita.
6. **Confidenza** C = S_prom · S_pers · S_stab · S_harm · S_xnote, con S_prom = logistica((P − 4.5 dB)/1.5 dB),
   S_pers = quota delle trame attive degli ultimi 10 s in cui la traccia era accesa, S_stab = exp(−(σ_Hz/(B/4))²)
   (stabilità relativa alla larghezza della risonanza stessa), S_harm = 1 − quota delle rilevazioni su cui sedeva un
   parziale spiegato, S_xnote = min(1, classi di F0 distinte/3) quando le trame tonali sono almeno il 20% della vita
   della traccia, 1 altrimenti. Suggerimento a C ≥ 0.6, indicazione forte a C ≥ 0.8; taglio suggerito
   −min(P − 3 dB, 12 dB) con Q limitato a 2–30.
7. **Un candidato per risonanza**: la struttura fine dello spettro a lungo termine può lasciare più massimi locali (e
   tracce) sulla stessa collina; un candidato entro metà della larghezza di banda (almeno 1/24 d'ottava) di uno più forte è
   la stessa risonanza e viene scartato (su un segnale reale una risonanza dava quattro candidati a 2.47–2.54 kHz).
8. **Secondo percorso, sull'inviluppo dei parziali** (0.3.0), per le risonanze che si vedono solo attraverso i parziali di
   materiale tonale pulito, invisibili allo spettro residuo: in ogni trama tonale stabile, per ogni armonica di ogni F0
   si prende il picco spiegato più forte (i lobi laterali della finestra, a 13–30 Hz dal parziale e decine di dB sotto,
   entravano altrimenti come falsi parziali e davano candidati fasulli a 1.2–3 kHz su una melodia pulita); lo si confronta
   con la retta ai minimi quadrati dei parziali della stessa trama entro un'ottava (esclusi quelli entro 1/6 d'ottava); lo
   scarto (dB) si accumula in una mappa a 1/48 d'ottava con integratore di 20 s di trame tonali, insieme alla classe di
   altezza della nota. Una risonanza fissa appare come eccesso coerente di note diverse alla stessa frequenza. Picchi della
   mappa (lisciata su ±1/24 d'ottava) con scarto medio E ≥ 3 dB: S_prom = logistica((E − 3 dB)/1 dB), S_pers = min(1,
   campioni/8) (circa 0.35 s di trame con un parziale nella banda), S_xnote = min(1, classi entro ±1/8 d'ottava/3),
   S_stab = S_harm = 1; Q dalla larghezza a metà altezza, taglio suggerito −min(E, 12 dB). I due percorsi condividono la
   regola di un candidato per risonanza; l'interfaccia indica i candidati trovati "via partials".

Differenze dichiarate rispetto alla proposta di ricerca: la mediana su ±1/3 d'ottava è sostituita dal pavimento a
fianchi (la mediana si alzava sulle gonne della risonanza e sottostimava P e Q); la stabilità è relativa alla banda
invece che in cent assoluti (una risonanza larga ha un massimo che ondeggia entro la propria larghezza); il sesto
sotto-punteggio (coerenza del decadimento con 27.3·B dB/s) non è implementato, perché richiede interruzioni
dell'eccitazione. Il limite della 0.2.0 — una risonanza visibile solo attraverso i parziali di materiale tonale pulito non
veniva rilevata — è coperto dalla 0.3.0 con il percorso del punto 8; la prova del report (melodia a dente di sega
attraverso la risonanza, senza rumore) dà 308.7 Hz (−2.0 %), Q 7.7 e confidenza 0.80, mentre le melodie senza risonanza
restano a 0.30. Con un'ottava di note la risonanza è campionata da pochi parziali: f̂ è meno precisa che con il percorso
residuo (±1 % nella prova sul rumore rosa).

### 9.5 Spectral Problem Finder

Confronta lo spettro a lungo termine dell'ingresso con la **tendenza del programma stesso**, mai con una curva "giusta":
riporta le regioni che si scostano dall'inclinazione complessiva dello stesso materiale, di quanto (misurato), cosa si
sente di solito in quella regione e una mossa di partenza. Un risultato è un motivo per ascoltare, non un verdetto (uno
strumento basso deve essere forte nei bassi).

- **Spettro**: trame di Hann di N campioni (circa 5.9 Hz per bin), hop N/2; trame sotto −70 dBFS escluse; potenza per
  banda a terzi d'ottava (centri IEC 61260 in base 10, 20 Hz–20 kHz) con ogni bin pesato per la sua sovrapposizione con la
  banda (con i bin interi le bande basse, larghe 1–2 bin, oscillavano di ±3 dB); media con integratore di 10 s.
- **Tendenza**: retta di Theil–Sen dei livelli di banda (dB) contro log₂ f su 50 Hz–12.5 kHz (mediana delle pendenze a
  coppie, intercetta mediana), robusta alle stesse regioni che deve trovare. Per ogni regione la retta si stima **senza** la
  regione e una banda di guardia per lato, poi una seconda volta senza le bande a più di 3 dB dalla prima retta: una
  caratteristica larga non piega la retta con cui viene misurata (una buca di −10 dB larga due ottave a 4 kHz veniva
  altrimenti assorbita per metà, e la retta estrapolata segnalava un falso eccesso nell'ottava più alta).
- **Scarto** D_b = L_b − retta_b; lo scarto di una regione è la media dei D_b delle sue bande.
- **Regioni** (soglie in dB, proposte di progetto): rumble 20–40 Hz (+6), boom 50–125 (+4), mud 160–400 (+3), boxiness
  500–1000 (+3), honk 1250–2000 (+3), harshness 2500–5000 (+3), sibilanza 6300–10000 (+4), top brillante 12500–20000 (+4);
  carenze: thin 50–250 (−5), dull 2500–8000 (−5), mancanza d'aria 12500–20000 (−6); più le singole bande a terzi d'ottava 4
  dB sopra entrambe le vicine (enfasi stretta, da esaminare con il rilevatore di risonanze).
- **Confidenza**: un risultato richiede |D| ≥ soglia; confidenza = smoothstep(|D|, soglia − 1.5 dB, soglia + 2.5 dB)
  (0.32 alla soglia, 1 a 2.5 dB oltre) × min(1, secondi analizzati / 10); nessun risultato prima di 3 s.
- **Azione nel plugin** (solo su clic, annullabile): per il rumble passa-alto a 30 Hz, 24 dB/ottava; per le altre regioni
  metà dello scarto misurato, al massimo 4 dB, sui fader della regione.

Prove (test `[problems]`): rumore rosa senza risultati sopra 0.5 di confidenza, silenzio e meno di 3 s senza risultati;
una campana +8 dB Q 1 a 250 Hz trovata come mud con scarto 5.6 dB; rumble (25 Hz), thin (passa-alto 250 Hz) e dull
(−10 dB Q 0.7 a 4 kHz) trovati; risultati identici a −20 dB d'ingresso.

## 10. Controllo di stabilità e margine (0.4.0)

`dsp::analyseStability` (`Source/DSP/ZPBA/Stability.cpp`) su una griglia di 1/48 d'ottava da 20 Hz a min(20 kHz, 0.45 fs):

- **Picchi tra le bande**: massimi locali di e(f) = R_bande(f) − T(f) (risposta reale delle sole bande grafiche meno la curva
  target monotona di §4) sopra 1 dB; massimi a meno di 1/6 d'ottava si fondono nel maggiore; al più sei, dal maggiore. In
  Classic e Musical mostrano dove le bande vicine si sommano; in Precision e Perceptual compaiono solo quando il target è più
  fine della risoluzione delle bande. Esempio misurato (test `[stability]`): tre bande adiacenti a +12 dB a 0.8–1.25 kHz
  danno in Classic un picco di 17.4 dB (eccesso 5.4 dB su 1 kHz), in Precision 12.3 dB (eccesso 0.38 dB, nessun avviso).
- **Estremi** della risposta completa (bande e filtri passa-alto/basso).
- **Variazione di livello** di un progetto su uno spettro dato per bande a terzi d'ottava:
  ΔL = 10 log10(Σ P_b |H_b|² / Σ P_b), con |H_b|² medio su tre punti per banda; sullo spettro del programma (problem finder,
  quando è in analisi) o sullo spettro di riferimento della compensazione del guadagno (densità f^−1.5, passa-alto 60 Hz).
- **Margine stimato** = −(picco d'ingresso tenuto 10 s + guadagno d'ingresso + ΔL + guadagno d'uscita + compensazione).
  Ipotesi dichiarata: la curva non cambia il fattore di cresta del programma. È una stima, non un limite: un boost su una
  banda dove il programma concentra i picchi può superarla. Accanto, il picco d'uscita misurato (tenuto 10 s) dice cosa è
  davvero successo.

## 11. Match EQ (0.4.0)

`dsp::SpectrumMatcher` (`Source/DSP/Analysis/SpectrumMatcher.cpp`):

- **Spettro a lungo termine** (LTAS): trame di Hann di circa 0.17 s (8192 campioni a 44.1–48 kHz, 16384 a 88.2–96, 32768 a
  176.4–192), hop N/2; trame con RMS sotto −70 dBFS escluse (il silenzio non deve diluire la media). La potenza di ogni trama
  va in bande di 1/24 d'ottava da 16 Hz con pesi frazionari dei bin, normalizzata perché le potenze di banda sommino alla
  media quadratica della trama: le potenze non dipendono dalla frequenza di campionamento né dalla lunghezza della trama,
  quindi un file di riferimento a un'altra frequenza si confronta direttamente (test: un seno a 1 kHz dà 0.125 = 0.5²/2 a
  44.1, 48, 96 e 192 kHz).
- **Curva**: entrambi gli spettri si smussano in potenza su una finestra di W ottave; D = 10 log10 del rapporto;
  D − media di D su [basso, alto] (neutra in livello); limitata a ±range; × quantità; portata a 0 dB con un coseno su 1/3
  d'ottava fuori da [basso, alto].
- **Fader**: la curva ai centri del layout, dopo uno smussamento di almeno la spaziatura delle bande (un dettaglio più fine
  non è rappresentabile con i fader e darebbe aliasing). L'applicazione seleziona Precision (se non è attiva Perceptual):
  ZPBA realizza esattamente quei valori ai centri.
- **Riferimento e programma**: il riferimento si cattura dall'ingresso o dalla sidechain (anche mentre il programma suona
  sull'ingresso principale) o si analizza da un file audio su un thread in background; il programma si cattura
  dall'ingresso, prima dell'equalizzatore. Gli spettri restano dopo `prepareToPlay` e si salvano con la sessione.
- **Verifica** (test `[match]`): un programma di rumore rosa e lo stesso programma attraverso una curva nota: i fader
  ricostruiscono la curva entro 0.17 dB; con rumori indipendenti di 30 s entro 0.32 dB (63 Hz–16 kHz); nel plugin, con
  catture di 10 s, la differenza tra fader bassi e alti vale 6.07 dB contro 5.96 dB dello shelf vero.

## 12. Fader dinamici (0.5.0)

Ogni fader k del layout attivo ha un intervallo dinamico R_k (dB, con segno; 0 = fader statico). Il rilevamento usa un
banco di passa-banda a Q costante sui centri dei fader: passa-banda *matched* (`design::bandPassMatched`) a Q_d = 2 Q_b,
con Q_b = sqrt(2^N) / (2^N − 1) il Q nominale di una banda larga N ottave (1, 2/3, 1/3). Per ogni banda un inviluppo di
potenza P_k a un polo con costante 8 Q_d / f_k (5–500 ms). Il livello:

- Relative: L_k = 10 log10 P_k − 10 log10 ((P_{k−d} + P_{k+d}) / 2), d = round(1 / N) bande (un'ottava); agli estremi un
  solo vicino. Bande a Q uguale passano la stessa potenza sul rumore rosa: 0 dB = nessuna sporgenza.
- Temporal: L_k = 10 log10 P_k − 10 log10 S_k, con S_k la potenza della banda su 3 s (inizializzata alla prima lettura):
  0 dB su un segnale stazionario, positivo mentre la banda sale sopra il proprio livello recente.
- Absolute: L_k = 10 log10 P_k (dBFS).

Ogni 32 campioni: g_k = R_k clamp((L_k − T) / W, 0, 1), W = 6 dB / sensibilità; balistica in dB (attacco mentre |g|
cresce, mai più veloce della costante del filtro Q_b / (π f_k); rilascio mentre cala); il silenzio digitale non fa mai
agire una banda. Il guadagno lineare K_k = 10^(g_k/20) è interpolato linearmente sui 32 campioni e atterra esattamente sul
valore di fine rampa.

Audio, in parallelo sull'uscita dell'equalizzatore: y = x + Σ_k (K_k − 1) BP_k(x), con BP_k il passa-banda a fase zero
al centro (poli invarianti all'impulso, risposta esattamente 1 al centro, `bandPassMatchedZeroPhase`) e Q_b: una banda
da sola raggiunge esattamente g_k al centro; bande vicine attive insieme si sommano, anche molto più del dovuto (difetto noto: `AI_STUDY.md` §6.1; forma parallela, stabile per
costruzione: i coefficienti non cambiano mentre g si muove). Instradamento come il modo stereo dell'equalizzatore;
rilevamento sull'ingresso allineato alla latenza (o sulla sidechain). Spento, o con ogni R_k = 0 e ogni g_k già a 0 dB,
il modulo non calcola nulla e l'uscita è identica bit per bit a quella senza fader dinamici.

## 13. Rilevamento relativo Focused (0.5.0)

Con Focus = Focused il rivelatore relativo di una banda adattiva (§9.1) usa il passa-banda a Q_d = 2 Q e due fianchi a
f 2^(±s), s = max(1, 2 BW(Q)) ottave (BW la larghezza a −3 dB della banda), con il Q della banda. Un passa-banda analogico
a Q costante, sul rumore rosa (densità ∝ 1/f), passa la potenza

    I(Q) = ∫ dx / (1 + 4 Q² sinh² x) = 2 atan(√(4Q² − 1)) / √(4Q² − 1)   (limite 2 per Q = 1/2),

quindi alla lettura si aggiunge 10 log10(I(Q) / I(2Q)) dB (da +2.5 dB a Q 1 a +3.0 dB per Q grandi) e il rumore rosa legge
ancora circa 0 dB. Misure su rumore rosa a 250 Hz, 1 kHz e 5 kHz, Q 1–8 (`MEASUREMENTS.md` §8.3): una risonanza di +12 dB
con il Q della banda legge da +7.4 a +8.9 dB (Wide: da +3.4 a +6.5 dB), la separazione tra il 5° percentile della
risonanza e il 95° del rumore sale da +1.4…+3.9 a +4.5…+6.6 dB. Il tempo di media segue il Q del rivelatore (2× più
lungo).

## 14. Posizione stereo per fader (0.5.0)

Ogni fader ha una posizione p_k ∈ {Global, Stereo, Mid, Side, Left, Right}; Global vale il modo stereo dell'equalizzatore.
I fader sono divisi in gruppi per posizione e ogni gruppo è risolto da ZPBA solo sui propri fader (gli altri a 0 dB): ai
centri i fader del gruppo sono esatti in Precision. I filtri passa-alto e passa-basso restano nel gruppo del modo stereo.

Fase minima: la catena principale porta il gruppo del modo stereo; ogni altro gruppo è una catena in serie (ordine:
Stereo, Mid, Side, Left, Right), con ingresso e uscita in dissolvenza di 30 ms quando un gruppo nasce o si svuota.

Fase lineare: per ogni frequenza gli stadi compongono una matrice 2×2 nell'ordine della fase minima, T = S_m … S_1, con
Stereo = diag(G, G), Mid = ½ [[G+1, G−1], [G−1, G+1]], Side = ½ [[1+G, 1−G], [1−G, 1+G]], Left = diag(G, 1),
Right = diag(1, G) (G il modulo del gruppo a quella frequenza). I quattro elementi (reali, anche negativi) diventano
quattro FIR a fase lineare col metodo della finestra: H_LL e H_RR sulle convoluzioni dirette, H_LR (destra → sinistra) e
H_RL (sinistra → destra) su due convoluzioni incrociate, che girano solo mentre una tale risposta serve. Il routing è
dentro la matrice: il passaggio tra una risposta semplice e una 2×2 avviene al silenzio, come un cambio di latenza.

## 15. Fase naturale (0.6.0)

Il prototipo analogico di una campana di centro ω0, fattore Q e guadagno G (A = 10^(G/40)) è

    H_b(s) = (s² + s A ω0 / Q + ω0²) / (s² + s ω0 / (A Q) + ω0²),

i passa-alto e passa-basso sono Butterworth analogici di ordine n e taglio ωc con poli p_k = ωc e^{jπ(2k+n+1)/(2n)}:
H_LP = ωc^n / Π(s − p_k), H_HP = s^n / Π(s − p_k). La fase naturale realizza H_a(jω) = Π H_b · H_HP · H_LP, modulo e
fase, con un FIR di N tap:

1. griglia M = 2N punti: H_k = H_a(j 2π k fs / M) e^{−j 2π k d / M}, d = 64 · (fs / 48 kHz arrotondato a 1, 2, 4);
2. IFFT reale; si tengono i primi N campioni, con una salita a coseno rialzato sui primi d/2 e la coda rastremata
   (ultimo 25 %);
3. correzione ai centri dei fader come per la fase lineare (§12): il bersaglio è |bande digitali| · |passa analogici|
   (`naturalMagnitudeDb`), la correzione scala |H_k| e lascia la fase analogica.

Il ritardo d è il compromesso misurato: la risposta analogica non è limitata in banda (a fs/2 la sua fase non è 0 o π),
quindi il FIR ha una piccola parte prima di d; con d = 64 l'errore sulle curve normali è sotto 0.003 dB (32: 0.025 dB
con passa-filtri). Con le posizioni stereo per fader la composizione 2 × 2 del §14 usa le risposte complesse dei gruppi.

## 16. Character: sovracampionamento e curve (0.6.0)

**Semibanda polifase.** H(z) = ½ [A0(z²) + z⁻¹ A1(z²)], con A0 e A1 catene di celle passa-tutto del primo ordine
(c + z⁻¹)/(1 + c z⁻¹) al tasso basso. Coefficienti in forma chiusa (progetto ellittico, Valenzuela e Constantinides):
per una banda di transizione t (banda passante fino a ¼ − t/2 del tasso alto, attenuata da ¼ + t/2),

    k = tan²((1 − 2t) π / 4),  e = ½ (1 − (1−k²)^¼) / (1 + (1−k²)^¼),  q = e + 2e⁵ + 15e⁹ + 150e¹³,

e per la cella i (c = i + 1, ordine n = 2 N + 1):

    w = q^¼ Σ_m (−1)^m q^{m(m+1)} sin((2m+1) c π / n) / (½ + Σ_{m≥1} (−1)^m q^{m²} cos(2 m c π / n)),
    x = √((1 − w² k)(1 − w² / k)) / (1 + w²),  coefficiente = (1 − x) / (1 + x).

Attenuazione: a = 4 q^{n/2}, A = −10 log10(a / (1 + a)). Si sceglie il numero di celle minimo per 110 dB: a 48 kHz il
primo stadio (t = 0.083) ne ha 7, il secondo (t = 0.29) 4. Banda passante piatta entro 3·10⁻¹¹ dB (misurato).

**Curve.** y = g(s d x) / (s d), d = 10^{drive/20}, con g'(0) = 1:

| modo | g(u) | s |
|---|---|---|
| Subtle | tanh u | 0.5 |
| Warm | (tanh(u + b) − tanh b) / (1 − tanh² b), b = 0.25 | 0.6 |
| Tape | (2/π) arctan(π u / 2), con pre-enfasi H_p (scaffale del primo ordine, +4 dB da 2 kHz) prima e 1/H_p dopo | 0.6 |

Warm ha armoniche pari: un passa-alto a 1 Hz toglie la componente continua. La curva lavora ad almeno 176.4 kHz
(4×, 2×, 1×); le armoniche si ripiegano nella banda udibile solo dall'ordine ≈ (176.4 kHz − 20 kHz) / f in su, e per
tanh le armoniche alte decadono esponenzialmente: −144 dB di aliasing a drive 12 su 7 kHz a −6 dBFS.

## 17. Surround (0.6.0)

Un layout di C ≤ 16 canali si divide in gruppi: le coppie (sinistra, destra) dei tipi frontale, surround, laterale,
posteriore, wide, centrale sinistro/destro, altezza e basso diventano equalizzatori stereo; ogni altro canale un
equalizzatore mono. Per un canale solo valgono i parametri p' = p con i fader, i filtri e le bande adattive il cui
posto (o il modo stereo, per i Global) è Side, Left o Right messi a 0 dB / spenti: nella decomposizione M/S di ogni
coppia un canale centrale è puro mid. La compensazione di guadagno g_c della coppia frontale si applica a tutti i
gruppi; un cambio di latenza parte solo quando tutti i gruppi hanno il proprio progetto pronto (cancello comune).
Loudness: z = Σ_i G_i z_i con G = 0 per LFE, 1.41 per i surround tra 60° e 120° (BS.1770-4, tabella 3), 1 altrove.
