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

## 3. Le tre modalità di banda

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

## 5. Rapporto di stabilità (prima versione)

Per ogni curva l'editor calcola e mostra: lo scarto massimo dagli slider ai centri (in Classic/Musical evidenzia
l'interazione; in Precision verifica la soluzione), il picco della risposta reale e la sua frequenza, il minimo, e
segnala target più fini della risoluzione di banda (soluzione con guadagni al limite o scarto > 0.25 dB) e boost
superiori a +15 dB. Non impedisce nessuna scelta: informa. Picchi indesiderati tra le bande e analisi in funzione del
segnale sono previsti con le funzioni avanzate.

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

- Verifica dello stato del brevetto US 7,266,205 prima di qualsiasi rivendicazione commerciale.
- Validazione d'ascolto della funzione proportional-Q del modo Musical e della scelta "esatto ai centri".
- Motore di stabilità esteso (analisi dei picchi tra bande, avvisi configurabili) e fase lineare/mista (M6).
