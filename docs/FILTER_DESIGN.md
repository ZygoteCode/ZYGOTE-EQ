# Progetto dei filtri

Libreria in `Source/DSP/Filters` (C++20, senza JUCE). Tutti i progetti validano gli ingressi e restituiscono sezioni
finite e stabili; i test `[filters]`, `[matched]`, `[svf]` e `[stability]` lo verificano sull'intero spazio dei
parametri a 44.1, 48, 88.2, 96, 176.4 e 192 kHz.

## 1. Sezione del secondo ordine

```
H(z) = (b0 + b1 z⁻¹ + b2 z⁻²) / (1 + a1 z⁻¹ + a2 z⁻²)
stabilità (Schur–Cohn):  |a2| < 1  e  |a1| < 1 + a2
```

Il modulo si valuta nella forma "phi" (`MATHEMATICAL_MODEL.md` §0), che mantiene piena precisione relativa anche per
sezioni a bassissima frequenza.

## 2. Progetti

### 2.1 Audio EQ Cookbook (bilineare)

Campana, shelf, passa-basso/alto, passa-banda, notch secondo il Cookbook di R. Bristow-Johnson, con pre-warping a f0.
Campana: `A = 10^(G/40)`, `w0 = 2π f0/fs`, `α = sin(w0)/(2Q)`,
`b = (1 + αA, −2 cos w0, 1 − αA)`, `a = (1 + α/A, −2 cos w0, 1 − α/A)`. Il guadagno a f0 è esatto e boost/cut sono
reciproci esatti; il guadagno a Nyquist è però forzato a 0 dB, e questo schiaccia le campane alte: le note di ricerca
calcolano −1.1 dB (5 kHz), −3.8 dB (10 kHz) e −7.5 dB (15 kHz) di scarto dal prototipo analogico a 44.1 kHz,
Q 1, +12 dB. Le campane bilineari restano disponibili (fallback e confronto), ma le bande grafiche non le usano.

### 2.2 Valutazione del prototipo analogico

```
|H_a(x)|² = ((1 − x²)² + (A x / Q)²) / ((1 − x²)² + (x / (A Q))²),   x = f / f0
```

### 2.3 Campana "matched" (bande grafiche)

Variante con vincolo a Nyquist dei progetti matched di M. Vicanek ("Matched Second Order Digital Filters", 2016):

1. **poli** per mappatura z = exp(sT) dei poli analogici del boost (come Vicanek): `ζ = 1/(2AQ)`,
   `a1 = −2 e^(−ζ w0) cos(w0 √(1−ζ²))` (cosh per ζ > 1), `a2 = e^(−2ζ w0)`; `1 + a1 + a2 = (1 − d)² + 4 d sin²(θ/2)`
   si calcola senza cancellazione (`d = e^(−ζ w0)`, `θ = w0 √(1−ζ²)`, `1 − d = −expm1(−ζ w0)`);
2. **numeratore** in forma chiusa imponendo il modulo analogico esatto a DC, a f0 e a Nyquist:

   ```
   A0 = (1 + a1 + a2)², A1 = (1 − a1 + a2)², A2 = −4 a2
   B0 = A0,  B1 = A1 |H_a(fs/2)|²,  G = A⁴
   B2 = A0 (G − 1)/(4 φ1) + A1 (G − |H_a(fs/2)|²)/(4 φ0) + G A2        (φ calcolati a w0)
   W = (√B0 + √B1)/2,  b0 = (W + √(W² + B2))/2,  b1 = (√B0 − √B1)/2,  b2 = −B2/(4 b0)
   ```

   La forma di B2 evita di dividere differenze piccole per il piccolo φ2 alle basse frequenze;
3. **tagli** come inverso esatto del boost di pari ampiezza (`H_cut = 1/H_boost`, numeratore e denominatore scambiati e
   normalizzati per b0), come nel prototipo analogico. Senza questo passo un taglio stretto a 20 kHz a 44.1 kHz non era
   realizzabile; con l'inversione nessun filtro instabile sull'intera griglia di test;
4. guadagno 0 dB → sezione identità esatta (b = (1,0,0), a = (0,0)).

Differenza dalla campana di Vicanek: quella impone il massimo a f0 e lascia libero il guadagno a Nyquist; qui si impone
il guadagno a Nyquist e il massimo può spostarsi. Misurato: vicino a Nyquist il massimo può cadere sotto f0 fino a 214
cent (Q 1 a 20 kHz, 44.1 kHz; 160 cent a 48 kHz; 28 cent a 96 kHz) e superare il guadagno nominale fino a 0.33 dB,
mentre il guadagno a f0 resta esatto. Scarto massimo dal prototipo analogico (48 kHz, `matched_bell.py`): 1 kHz Q 2.9
+12 dB 0.002 dB (bilineare 0.018), 8 kHz 0.16 dB (1.20), 15.8 kHz Q 4.3 0.47 dB (4.74), 20 kHz Q 2.9 1.28 dB (8.31).
Caso peggiore sulla griglia completa: 4.0 dB per una campana larghissima (Q 0.5, ±24 dB) centrata a 20 kHz a
44.1 kHz.

In modalità Precision questi scarti non toccano gli slider: il solver usa le risposte digitali effettive.

### 2.4 Passa-alto e passa-basso a pendenza variabile

Butterworth di ordine N = pendenza/6 (6–48 dB/ottava): N/2 sezioni del secondo ordine con
`Q_k = 1/(2 sin(π(2k+1)/(2N)))` più una sezione del primo ordine per N dispari, tutte con pre-warping alla frequenza di
taglio. La cascata è esattamente la trasformata bilineare del Butterworth analogico:

```
passa-alto:  |H|² = 1 / (1 + (K/W)^(2N)),   passa-basso: |H|² = 1 / (1 + (W/K)^(2N)),   W = tan(π f/fs), K = tan(π fc/fs)
```

verificata entro 10⁻⁶ dB e confrontata con `scipy.signal.butter` (scarti ≤ 0.00033 dB nella validazione Python).

## 3. Strutture

### 3.1 TDF-II (riferimento)

`y = b0 x + s1; s1 = b1 x − a1 y + s2; s2 = b2 x − a2 y`, in double. Usata nei test come riferimento.

### 3.2 SVF trapezoidale (percorso audio)

Il percorso audio realizza ogni sezione con il filtro a variabili di stato trapezoidale (A. Simper, Cytomic;
V. Zavalishin), con una mappatura che riproduce qualsiasi biquad stabile:

```
g² = (1 + a1 + a2) / (1 − a1 + a2),    g k = (1 + g²)(1 − a2)/(1 + a2),    d0 = 1 + g k + g²
m0 = (b0 − b1 + b2) d0 / 4
m2 = (b1 d0 − 2 (g² − 1) m0) / (2 g²)
m1 = ((b0 − b2) d0 − 2 g k m0) / (2 g)
c1 = 1/d0, c2 = g c1, c3 = g c2
v3 = x − s2,  v1 = c1 s1 + c2 v3,  v2 = s2 + c2 s1 + c3 v3,  s1 = 2 v1 − s1,  s2 = 2 v2 − s2
y = m0 x + m1 v1 + m2 v2
```

La mappatura si ottiene eguagliando termine a termine il denominatore dell'SVF
`(1 + gk + g²) + 2(g² − 1) z⁻¹ + (1 − gk + g²) z⁻²` e risolvendo tre equazioni lineari per m0, m1, m2. Verifica: la
risposta coincide con la TDF-II entro 10⁻⁹ relativo su campane matched e bilineari, shelf, sezioni Butterworth, notch e
passa-banda a 44.1 e 192 kHz; i coefficienti identità danno un passaggio esatto (test `[svf]`).

Perché l'SVF: l'equalizzatore cambia i coefficienti di continuo (smoothing, in futuro bande adattive). Le forme dirette
possono amplificare il proprio stato quando si alternano insiemi di coefficienti stabili (le note di ricerca riportano
una coppia che cresce di 5.2× per passo), mentre l'aggiornamento di stato dell'SVF trapezoidale non è espansivo per
g > 0, k ≥ 0 (A. Wishnick, DAFx-14, abstract; analisi nelle note di ricerca). Test: alternando ogni campione due
sezioni molto diverse per 200 000 campioni l'uscita resta finita e limitata. La specifica indicava di preferire la TDF-II
"quando appropriata": per coefficienti che cambiano nel tempo la struttura appropriata è l'SVF, e la risposta è
identica.

## 4. Smoothing e cambi strutturali

- Guadagni di banda (dB), log Q e log delle frequenze di taglio seguono i target con un polo singolo da 20 ms valutato
  a passo di controllo (ogni 32 campioni); i coefficienti delle sezioni in movimento si ricalcolano a ogni passo. Valori
  entro 10⁻⁷ dB dal target si fissano esattamente, così una banda che torna a 0 dB ridiventa una sezione identità (e
  viene saltata).
- Una soluzione ZPBA avviene al più ogni ~8 ms (multiplo del passo di controllo, contatore globale).
- Cambi strutturali (layout, ordine o accensione dei passa-alto/basso, modo stereo): si costruisce una seconda catena, la
  si porta a regime elaborando gli ultimi 2048 campioni d'ingresso e si fa un crossfade di 30 ms. Misurato: il salto
  massimo tra campioni durante il cambio (0.0067) resta pari a quello a regime (0.0068) su una sinusoide a 200 Hz.
- Test d'assenza di click: sweep di una banda da −12 a +12 dB in 0.5 s su una sinusoide a 1 kHz, derivata seconda
  dell'uscita entro 1.25 volte il limite della sinusoide.

## 5. Stati, denormali, determinismo

- FTZ/DAZ attivi durante `process()`; ingressi non finiti sostituiti da 0.
- Uscita indipendente dalla partizione in blocchi (test bit-esatto con blocchi casuali da 1 a 700 campioni e cambio di
  parametri incluso).
- Nessuna allocazione nel callback (test con contatore di allocazioni, incluse soluzioni e crossfade).
