# Misure

Tutte le cifre di questo documento sono state misurate sul codice della versione 0.1.0. Come riprodurle è indicato in
ogni sezione (dalla radice del repository, dopo `scripts\build.ps1`). Macchina delle misure di prestazione: AMD Ryzen 5
3600 (6 core, 3.6 GHz), Windows 11, MSVC, build Release.

## 1. Fedeltà del percorso audio al modello

**Metodo.** `zygote_eq_render` produce la risposta impulsiva del percorso audio reale (131072 campioni) e i parametri
delle bande risolte; `Research/Python/zeq/validate_cpp.py` ricostruisce la risposta con un'implementazione indipendente
(campane matched in NumPy, Butterworth con `scipy.signal.butter`) e confronta i moduli bin per bin da 20 Hz a 0.45 fs
(dove il modello supera −60 dB).

**Risultato** (`Research/Measurements/zpba_validation.md`): 45 configurazioni (44.1/48/96 kHz × 31/15/10 bande ×
Classic/Precision/Musical, più passa-alto 40 Hz 18 dB/ottava e passa-basso 12 kHz 24 dB/ottava in Precision): scarto
massimo **0.00033 dB** (passa-basso, 10 bande, 48 kHz); 0.00000 dB per le sole bande.

Test C++ equivalente: "The audio path realises exactly the displayed design" (FFT della risposta impulsiva contro
`EqDesign::magnitudeDb`, scarto < 0.01 dB a 44.1/48/96 kHz).

## 2. Accuratezza della modalità Precision (ZPBA)

### 2.1 Batteria deterministica (test C++ `[zpba]`)

Per ogni layout e sample rate: singola banda, tutte +12, tutte −12, zigzag ±12, coppia, gradino ±6, tilt ±9, "smile",
12 curve casuali lisce e 12 ruvide (±12 dB).

| sample rate | bande | errore max ai centri | overshoot max tra centri |
|---|---|---|---|
| 44.1 kHz | 31 / 15 / 10 | 0.0047 / 0.0036 / 0.0044 dB | 0.717 / 0.723 / 0.817 dB |
| 48 kHz | 31 / 15 / 10 | 0.0045 / 0.0031 / 0.0034 dB | 0.717 / 0.723 / 0.817 dB |
| 96 kHz | 31 / 15 / 10 | 0.0043 / 0.0019 / 0.0021 dB | 0.717 / 0.723 / 0.817 dB |

Nessuna soluzione ha raggiunto il limite dei guadagni interni (±36 dB).

### 2.2 Impostazioni casuali (validazione indipendente)

300 impostazioni per riga, slider uniformi in ±12 dB a passi di 0.1 dB, valutazione in Python delle bande risolte dal
C++. "Punti medi": scarto dalla media dei due slider vicini alla media geometrica delle frequenze centrali (convenzione
della letteratura sui graphic EQ accurati).

| bande | fs | modo | centri max | centri p95 | punti medi max | punti medi p95 | overshoot max | guadagno interno max |
|---|---|---|---|---|---|---|---|---|
| 31 | 44.1k | Precision | 0.004 | 0.003 | 1.437 | 1.205 | 0.711 | 26.2 |
| 31 | 48k | Precision | 0.005 | 0.003 | 1.548 | 1.045 | 0.743 | 25.8 |
| 31 | 96k | Precision | 0.004 | 0.003 | 1.212 | 0.964 | 0.693 | 25.2 |
| 15 | 48k | Precision | 0.005 | 0.003 | 1.243 | 0.915 | 0.858 | 24.9 |
| 10 | 48k | Precision | 0.004 | 0.003 | 1.296 | 0.960 | 0.888 | 26.5 |
| 31 | 48k | Classic | 6.976 | 6.000 | 3.947 | 3.304 | 5.782 | 12.0 |
| 15 | 48k | Classic | 5.912 | 5.236 | 3.184 | 2.569 | 5.702 | 12.0 |
| 10 | 48k | Classic | 5.389 | 4.823 | 2.627 | 2.197 | 5.185 | 12.0 |
| 31 | 48k | Musical | 8.120 | 7.553 | 6.850 | 5.781 | 8.014 | 12.0 |

(Tabella completa con 44.1/48/96 kHz per tutti i modi in `Research/Measurements/zpba_validation.md`.) Valori in dB.

### 2.3 Compromesso centri / punti medi

`Research/Python/zeq/zpba_midpoints.py` (31 bande, 48 kHz, 60 impostazioni casuali ±12 dB, Gauss-Newton pesato):

| peso dei punti medi | centri max | punti medi max |
|---|---|---|
| 0 (ZYGOTE EQ 0.1.0) | 0.000 | 1.115 |
| 0.05 | 0.045 | 1.089 |
| 0.25 | 0.201 | 1.017 |
| 0.5 | 0.357 | 0.945 |
| 1 | 0.584 | 0.831 |

A 10 bande: da 0.993 dB (peso 0) a 0.707 dB (peso 1, centri 0.516 dB).

### 2.4 Confronto indicativo con la letteratura

Dalle note di ricerca (±12 dB, terzi d'ottava salvo indicazione): ACGE 0.41 dB su zigzag e 0.98 dB su un caso
difficile; progetto con filtri di banda simmetrici 0.81 dB su 10 000 impostazioni casuali; equalizzatore parallelo
circa 0.64–0.66 dB con il doppio delle sezioni. Le definizioni d'errore e gli insiemi di test non coincidono con i
nostri: ZYGOTE EQ è più preciso ai centri (≤ 0.005 dB) e meno vicino alla media dei vicini ai punti medi (≤ 1.55 dB);
con peso uguale su centri e punti medi la nostra soluzione darebbe valori dello stesso ordine della letteratura
(0.58 / 0.83 dB, §2.3).

## 3. Progetto dei filtri

- Campana matched contro prototipo analogico (48 kHz, `matched_bell.py`): 0.002 dB a 1 kHz, 0.16 dB a 8 kHz,
  0.47 dB a 15.8 kHz (Q 4.3), 1.28 dB a 20 kHz (Q 2.9); bilineare rispettivamente 0.018, 1.20, 4.74, 8.31 dB.
- Spostamento del massimo della campana matched (variante con vincolo a Nyquist): fino a 214 cent sotto f0 a 44.1 kHz,
  160 a 48 kHz, 28 a 96 kHz (Q 1 a 20 kHz), eccesso di picco ≤ 0.33 dB; guadagno a f0 esatto.
- Stabilità: nessuna sezione instabile su 6 sample rate × frequenze da 10 Hz a Nyquist × Q 0.1–40 × guadagni ±48 dB
  (test `[matched][stability]`).

## 4. Fase (fase minima)

Esempio di ritardo di gruppo in `PHASE_BEHAVIOUR.md` (massimo 7.69 ms a 22.6 Hz con passa-alto a 35 Hz, ≤ 0.73 ms sopra
200 Hz). Latenza: 0 campioni.

## 5. Distorsione e rumore

L'equalizzatore è lineare e tempo-invariante a parametri fermi: non genera armoniche oltre l'arrotondamento numerico.
Verifiche: passaggio bit-esatto a curva piatta e in bypass; silenzio in ingresso → silenzio esatto in uscita (nessun
ciclo limite né rumore di denormali); nessuna uscita non finita con rumore bianco a fondo scala e impostazioni estreme a
tutte le sample rate. Misure THD/IMD con segnali ad alto livello sono previste nel rapporto di validazione finale.

## 6. Prestazioni

`build\release\Tools\zygote_eq_perf.exe` (10 s di audio per riga, blocchi da 256, frazione di un core):

| configurazione | 48 kHz | 96 kHz |
|---|---|---|
| 31 bande Precision, stereo | 1.45 % | 3.05 % |
| 31 bande Precision + passa-alto/basso 48 dB/ottava, stereo | 1.95 % | 3.86 % |
| 31 bande Classic, stereo | 1.42 % | 3.13 % |
| 10 bande Musical, stereo | 0.45 % | 0.89 % |
| 31 bande Precision, stereo, parametri automatizzati a ogni blocco | 3.29 % | 5.48 % |

Una soluzione ZPBA a 31 bande richiede 69 µs.

## 7. Come riprodurre

```powershell
.\scripts\build.ps1
.\.venv\Scripts\python.exe -I Research\Python\zeq\validate_cpp.py --random 300
.\.venv\Scripts\python.exe -I Research\Python\zeq\zpba_midpoints.py
.\.venv\Scripts\python.exe -I Research\Python\zeq\matched_bell.py
.\build\release\Tools\zygote_eq_perf.exe
```
