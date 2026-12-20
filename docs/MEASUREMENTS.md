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
tutte le sample rate.

**THD+N** (test `[thd]`: seno, 3 s, ultimo secondo, residuo dopo aver tolto continua e fondamentale con finestra di un
numero intero di periodi; curva vocale degli snapshot con passa-alto 35 Hz, 48 kHz, uscita float):

| fase | 100 Hz (0 / −20 / −60 dBFS) | 1 kHz | 10 kHz |
|---|---|---|---|
| minima | −149.3 / −149.1 / −147.4 dB | −150.8 / −148.5 / −148.0 dB | −153.5 / −149.4 / −150.9 dB |
| lineare (High) | −148.4 / −150.0 / −147.3 dB | −153.7 / −149.3 / −144.9 dB | −157.4 / −147.3 / −146.9 dB |

Cioè il pavimento di rumore della rappresentazione float a 32 bit (2⁻²⁴ ≈ −144 dB): nessuna distorsione misurabile. Una
banda adattiva è un processore dinamico e modula il guadagno per costruzione; con un tono fermo nella parte più ripida del
suo ginocchio (1 kHz, assoluta, soglia −24 dBFS, range 9 dB, banda a −21 dBFS: guadagno −4.5 dB) THD+N vale −109.0 dB:
l'ondulazione residua del rivelatore a 2f è trascurabile.

**Caos** (test `[chaos]`): 6 s di audio a 44.1, 96, 48 e 192 kHz con ogni parametro cambiato a caso, blocchi casuali da
1 a 2048 campioni, cambi di fase e di qualità, audition, campioni NaN e infiniti in ingresso: uscita sempre finita e
limitata, nessuna allocazione nel processore.

## 6. Prestazioni

`build\release\Tools\zygote_eq_perf.exe` (Ryzen 5 3600, 10 s di audio per riga, blocchi da 256, frazione di un core,
migliore di tre esecuzioni; i progetti a fase lineare avvengono fuori dal tempo misurato, come sul thread di servizio):

| configurazione (stereo) | 48 kHz | 96 kHz |
|---|---|---|
| 31 bande Precision | 1.67 % | 3.17 % |
| 31 bande Precision + passa-alto/basso 48 dB/ottava | 1.93 % | 4.01 % |
| 31 bande Classic | 1.58 % | 3.22 % |
| 10 bande Musical | 0.64 % | 1.11 % |
| 31 bande Precision, parametri automatizzati a ogni blocco | 3.21 % | 5.54 % |
| 31 bande + 4 bande adattive attive | 2.51 % | 4.97 % |
| 31 bande + compensazione del guadagno Program | 1.82 % | 3.66 % |
| 31 bande, fase lineare Standard / High / Max | 0.78 / 0.96 / 1.36 % | 1.96 / 2.71 / 4.25 % |
| tutto: fase lineare High + 4 bande adattive + compensazione Program + passa-alto/basso | 2.16 % | 5.10 % |

Una soluzione ZPBA a 31 bande richiede 72 µs; il progetto di una risposta a fase lineare a 48 kHz 1.4 / 2.3 / 3.5 ms
(Standard / High / Max) sul thread di servizio. Le misure sono state rifatte con la macchina al 36–49 % di carico da altri
processi: con carico al 100 % le stesse righe risultavano fino al doppio, per questo si usa il minimo di tre esecuzioni.
In fase lineare stabile la catena IIR non gira, quindi costa meno della fase minima. La versione 0.1.0 misurava 1.45 % per
la prima riga; le bande adattive spente e la storia del FIR non costano nulla finché non servono.
## 7. Preset di fabbrica

Il test `[factory]` carica ognuno dei 165 preset nel processore e ne risolve il progetto a 44.1, 48 e 96 kHz:
tutte le sezioni stabili; in Precision nessuna soluzione al limite ed errore ai centri < 0.05 dB; picco della risposta
≤ 18 dB tra 20 Hz e 20 kHz; variazione di livello su spettro rosa entro ±6 dB, salvo i preset che lo dichiarano nelle
avvertenze (uno solo la supera: Narrow Band, −8.4 dB). Risultato: 24 644 asserzioni superate (dettagli in
`PRESET_DESIGN.md`).

## 8. Funzioni avanzate (0.2.0)

Test in `Tests/Unit` (modelli in `MATHEMATICAL_MODEL.md` §9, fase lineare in `PHASE_BEHAVIOUR.md` §2):

| componente | verifica | risultato |
|---|---|---|
| Fase lineare, accuratezza | curva vocale, 20–50 / 50–200 Hz / sopra 200 Hz, qualità High | 0.0013 / 0.0012 / 0.000006 dB (tabella completa in `PHASE_BEHAVIOUR.md` §2.4) |
| Fase lineare, struttura | simmetria attorno alla latenza a 44.1–192 kHz; latenza N/2 + 256 riportata all'host | simmetrica entro 10⁻⁵ del picco (uscita float); latenza esatta |
| Fase lineare, modi stereo e bypass | componente non elaborata in Mid / Side / Left / Right; bypass | ritardata della latenza entro 10⁻⁵; bypass identico bit per bit |
| Fase lineare, cambio di curva | dissolvenza tra slot con un seno a 1 kHz | nessun vuoto (inviluppo minimo 0.45 su 0.5), +9 dB esatti dopo la dissolvenza (±0.1 dB) |
| K-weighting BS.1770 | coefficienti a 48 kHz contro la norma | scarto < 10⁻¹² |
| Loudness | casi EBU Tech 3341 1, 2, 3, 4, 5, 9 e 12 | entro ±0.1 LU |
| Convoluzione partizionata | contro la convoluzione diretta | scarto < 10⁻¹⁰, nessuna allocazione in `process()` |
| FIR fase mista (libreria) | modulo conservato per ogni α; α = 1 contro l'IIR a fase minima | energia d'errore relativa < 10⁻⁴ |
| Banda adattiva (relativa, taglio) | rumore rosa / rosa con risonanza | 0 dB / −4.11 dB; indipendente dal livello d'ingresso; limitata sotto modulazione; passaggio esatto se spenta |
| Banda adattiva nel processore | risonanza +12 dB Q 8 a 2 kHz su rumore rosa | guadagno sotto −3 dB; bande spente: uscita identica bit per bit |
| Compensazione del guadagno | modo Program sul programma, modo Curve sul suo spettro di riferimento | errore 0.040 dB / 0.011 dB |
| Compensazione nel processore | +6 dB su tutte le bande, rumore rosa limitato a 25 Hz, Program RMS | variazione di livello entro 0.5 dB, compensazione −6 dB (±0.5) |
| Audition | 1 kHz + 100 Hz, ascolto a 1 kHz Q 4 | picco 0.3 (±0.03): passa la regione a 0 dB |
| Indipendenza dai blocchi | fase lineare + 2 bande adattive + compensazione Program, blocchi da 64 / 256 / 1000 | uscite identiche bit per bit |
| Risonanze: rumore rosa con risonanza +9 dB, Q 8, 315 Hz (10 s) | f̂, Q̂, C | 315.4 Hz (+0.12 %), Q̂ 9.45 (+18 %), C = 0.86 |
| Risonanze: melodia a dente di sega sulle 12 classi, 12 s | candidati | C massima 0.30 (nessun suggerimento) |
| Risonanze: stessa melodia + rumore rosa, attraverso la risonanza | candidati | risonanza C = 0.65 (suggerimento), candidato successivo 0.046 |
| Risonanze: melodia con vibrato ±50 cent; silenzio; rumore rosa senza risonanza | candidati | C massima 0.52; nessuno; nessuno ≥ 0.6 |
| Risonanze (0.3.0): melodia pulita attraverso la risonanza, senza rumore (prova del report) | candidato via parziali | 308.7 Hz (−2.0 %), Q 7.7 (−4 %), C = 0.80; altri ≤ 0.29 |
| Risonanze: ±20 dB di guadagno d'ingresso | candidati | identici |
| Problem finder | rumore rosa; mud (+8 dB Q 1 a 250 Hz); rumble; thin; dull; −20 dB | nessun risultato sopra 0.5; mud a +5.6 dB; rumble, thin, dull trovati; identico |

I segnali delle prove su risonanze e problemi sono sintetici; le soglie vanno fissate su un corpus reale etichettato (modi
di stanza, ring di rullante, formanti nasali), come previsto dal report di ricerca.
## 9. Come riprodurre

```powershell
.\scripts\build.ps1
.\.venv\Scripts\python.exe -I Research\Python\zeq\validate_cpp.py --random 300
.\.venv\Scripts\python.exe -I Research\Python\zeq\zpba_midpoints.py
.\.venv\Scripts\python.exe -I Research\Python\zeq\matched_bell.py
.\build\release\Tools\zygote_eq_perf.exe
```
