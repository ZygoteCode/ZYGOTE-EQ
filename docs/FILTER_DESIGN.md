# Progetto dei filtri

Librerie in `Source/DSP/Bands` e `Source/DSP/Filters` (C++20, senza JUCE). Ogni progetto restituisce sezioni finite e
stabili; lo verificano i test `[bands][stability]` (30 000 bande casuali, da 22.05 a 192 kHz), `[filters]` e `[svf]`.

## 1. Sezione del secondo ordine

```
H(z) = (b0 + b1 z⁻¹ + b2 z⁻²) / (1 + a1 z⁻¹ + a2 z⁻²)
stabilità (Schur–Cohn):  |a2| < 1  e  |a1| < 1 + a2
```

Il modulo si valuta nella forma "phi" (`MATHEMATICAL_MODEL.md` §0).

## 2. Dal prototipo analogico alle sezioni digitali

### 2.1 Prototipi

Ogni banda è una cascata di sezioni analogiche normalizzate alla sua frequenza (`s = j f / f0`):

- **Taglio dei bassi e degli acuti**: Butterworth di ordine n, `Q_k = 1 / (2 sin(π (2k + 1) / (2n)))`, più una sezione del primo
  ordine per n dispari.
- **Shelf**: le stesse sezioni con poli sul raggio p e zeri sul raggio z, `z / p = G^(1/n)`, `z p = 1`: metà guadagno a f0,
  altopiani esatti.
- **Campana di ordine n**: lo shelf dei bassi di Butterworth attraverso `s → Q (s + 1/s)`. Ogni radice r del prototipo diventa
  la coppia di radici di `s² − (r / Q) s + 1`; per n = 1 è la campana classica
  `(s² + s A / Q + 1) / (s² + s / (A Q) + 1)`, `A = 10^(G/40)`. La sommità è piatta per n > 1, i bordi a metà guadagno distano
  sempre 1/Q.
- **Notch e passa-banda**: Butterworth attraverso la stessa trasformazione; il passa-banda ha 0 dB al centro.
- **Tilt**: shelf degli acuti di 2 G abbassato di G. **Flat Tilt**: dieci coppie polo-zero a rapporto costante.

Cambiare Q in un taglio o in uno shelf di ordine alto tocca solo la sezione più risonante.

### 2.2 Il problema della trasformata bilineare

La trasformata bilineare schiaccia l'asse analogico fino a Nyquist: una campana a 10 kHz con Q 1 a 44.1 kHz perde circa
3.8 dB della sua ala alta, a 15 kHz circa 7.5 dB. Serve un progetto che segua il modulo analogico anche lì.

### 2.3 Progetti di confronto

In `Source/DSP/Filters`: Audio EQ Cookbook (bilineare) per rivelatori e test; campana "matched" con vincolo a Nyquist e
Butterworth bilineare delle versioni 0.1–0.6 (`BiquadDesign`, `PassFilters`), usati per leggere vecchie sessioni e come
riferimento nei test.

### 2.4 Sezioni adattate (`matchedSection`)

Una sezione digitale del secondo ordine è la trasformata bilineare di una analogica, quindi il suo modulo al quadrato è un
rapporto di trinomi in `X = tan²(w/2) / t0`:

```
|H|² = (β0 + β1 X + β2 X²) / (1 + α1 X + α2 X²)
```

La bilineare semplice copia i coefficienti analogici. Qui invece si adattano al vero |H(f)|² analogico:

1. **DC esatto** (`β0`) e **esatto alla frequenza della banda** (vincolo con moltiplicatore di Lagrange): quello che si imposta
   lì è quello che suona lì;
2. in mezzo, minimi quadrati dell'errore relativo su circa 20 frequenze (poli, zeri e cima della banda), ripesati due volte
   con il denominatore precedente;
3. ogni soluzione con `β1 > −2 √(β0 β2)` e `α1 > −2 √α2` è il modulo di una sezione stabile e a fase minima. Se la soluzione
   libera esce dalla regione, si prende la migliore di un piccolo insieme di soluzioni vincolate;
4. tagli di guadagno e shelf che salgono sono l'**inverso esatto** della sezione reciproca: un aumento e il taglio uguale si
   annullano (test, 10⁻⁶ dB);
5. i passa-alto tengono lo zero doppio in DC, i notch gli zeri sul cerchio, i passa-tutto il modulo unitario; le sezioni del
   primo ordine hanno una forma chiusa (DC, Nyquist e un punto tra polo e zero).

Distanza massima di una banda sola dal prototipo analogico fino a 20 kHz, dove questo sta sopra −40 dB (test "Digital bands
follow their analog prototype"):

| | 44.1 kHz: mediana / 95 % / massimo | 48 kHz | 96 kHz |
|---|---|---|---|
| campane, 20 Hz–30 kHz, Q 0.1–40, ±30 dB | 0.018 / 0.51 / 1.12 dB | 0.016 / 0.51 / 0.70 dB | 0.011 / 0.32 / 0.66 dB |
| shelf, 6–24 dB/ottava, ±18 dB | 0.043 / 0.53 / 1.55 dB | 0.031 / 0.52 / 1.15 dB | 0.009 / 0.16 / 0.22 dB |
| tagli, 6–48 dB/ottava | 0.131 / 0.96 / 1.35 dB | 0.127 / 0.83 / 0.96 dB | 0.039 / 0.43 / 0.67 dB |

Un progetto costa circa un microsecondo e non alloca.

## 3. Strutture

### 3.1 TDF-II (riferimento)

`y = b0 x + s1; s1 = b1 x − a1 y + s2; s2 = b2 x − a2 y`, in double. Usata nei test.

### 3.2 SVF trapezoidale (percorso audio)

Ogni sezione suona come filtro a variabili di stato trapezoidale (A. Simper, V. Zavalishin), con una mappatura che riproduce
qualsiasi sezione stabile:

```
g² = (1 + a1 + a2) / (1 − a1 + a2),    g k = (1 + g²)(1 − a2)/(1 + a2),    d0 = 1 + g k + g²
m0 = (b0 − b1 + b2) d0 / 4
m2 = (b1 d0 − 2 (g² − 1) m0) / (2 g²)
m1 = ((b0 − b2) d0 − 2 g k m0) / (2 g)
c1 = 1/d0, c2 = g c1, c3 = g c2
v3 = x − s2,  v1 = c1 s1 + c2 v3,  v2 = s2 + c2 s1 + c3 v3,  s1 = 2 v1 − s1,  s2 = 2 v2 − s2
y = m0 x + m1 v1 + m2 v2
```

Coincide con la TDF-II entro 10⁻⁹ relativo; i coefficienti identità danno un passaggio esatto (test `[svf]`). La cascata gira
"a onda" su AVX2, SSE2 o scalare con gli stessi bit.

## 4. Ordine di elaborazione

Stadi Stereo, Left, Right, Mid, Side; dentro uno stadio le bande nell'ordine del loro numero. Per filtri fissi l'ordine non
cambia il risultato; mentre qualcosa si muove è sempre lo stesso, quindi l'uscita non dipende dai blocchi dell'host.

## 5. Movimento

- **Punti che si muovono.** Frequenza (log), guadagno (dB) e Q (log) seguono il bersaglio con un polo da 20 ms, valutato ogni 32
  campioni. A ogni passo si riprogettano le sezioni delle bande in moto e i coefficienti `c1, c2, c3, m0, m1, m2` scorrono in
  linea retta fino al passo dopo; all'arrivo coincidono con il progetto fermo.
- **Perché resta stabile.** L'aggiornamento di stato della SVF è una matrice affine in (c1, c2, c3); a ogni passo non è
  espansiva (g > 0, k ≥ 0, nella norma euclidea dello stato); una combinazione convessa di matrici non espansive non è
  espansiva. Le forme dirette non hanno questa proprietà.
- **Cambi di struttura.** Una banda che nasce, sparisce o cambia forma, pendenza o posizione costruisce una seconda catena, la
  porta a regime sugli ultimi 2048 campioni d'ingresso e ci passa con una dissolvenza di 30 ms. I cambi che arrivano durante la
  dissolvenza aspettano la fine.
- **Prove** (`[processor]`): trascinare un punto non fa clic e arriva esattamente sul progetto; nascite, scomparse e cambi di
  forma nemmeno.

## 6. Stati, denormali, determinismo

- FTZ/DAZ attivi durante `process()`; ingressi non finiti sostituiti da 0.
- Uscita identica bit per bit con blocchi casuali da 1 a migliaia di campioni.
- Nessuna allocazione nel callback (contatore di allocazioni nei test, con mosse, strutture, fasi e ascolto).
