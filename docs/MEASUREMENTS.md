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

`build\release\Tools\zygote_eq_perf.exe` (Ryzen 5 3600, 10 s di audio per riga, blocchi da 256, frazione di un core;
0.4.0: minimo di più esecuzioni da tre ripetizioni ciascuna, perché altre sessioni caricavano la macchina dal 10 al 100 % e
le interferenze aggiungono solo tempo; i progetti a fase lineare avvengono fuori dal tempo misurato, come sul thread di
servizio):

| configurazione (stereo) | 48 kHz | 96 kHz | 0.3.0, 48 kHz |
|---|---|---|---|
| 31 bande Precision | 1.04 % | 1.97 % | 1.67 % |
| 31 bande Precision + passa-alto/basso 48 dB/ottava | 1.19 % | 2.38 % | 1.93 % |
| 31 bande Classic | 0.96 % | 1.98 % | 1.58 % |
| 10 bande Musical | 0.48 % | 0.99 % | 0.64 % |
| 31 bande Precision, parametri automatizzati a ogni blocco | 3.03 % | 5.02 % | 3.21 % |
| 31 bande + 4 bande adattive attive | 2.29 % | 4.57 % | 2.51 % |
| 31 bande + compensazione del guadagno Program | 1.43 % | 2.91 % | 1.82 % |
| 31 bande, fase lineare Standard / High / Max / Ultra | 1.32 / 1.42 / 1.83 / 2.76 % | 3.74 / 4.03 / 5.52 / 9.24 % | 0.78 / 0.96 / 1.36 % / — |
| tutto: fase lineare High + 4 bande adattive + compensazione Program | 2.92 % | 7.04 % | 2.16 % |

- **SIMD** (0.4.0): in modo Stereo la catena SVF elabora i due canali insieme con SSE2, nello stesso ordine di operazioni
  del percorso scalare (uscita identica bit per bit): la catena a fase minima scende da 1.67 a 1.04 % a 48 kHz.
- **Fase lineare**: la testa a latenza zero (256 tap nel dominio del tempo, prodotto scalare SSE2 a quattro accumulatori)
  costa circa mezzo punto percentuale a 48 kHz e quasi il doppio a 96 kHz (stessa testa, il doppio dei campioni): è il
  prezzo dei 256 campioni di latenza in meno. Con due accumulatori la stessa testa costava circa 0.4 punti in più.
- **Soluzioni**: ZPBA Precision 76 µs, Perceptual 235 µs per una soluzione a 31 bande (sul thread audio, al massimo ogni
  8 ms mentre i parametri cambiano). Progetto di una risposta a fase lineare a 48 kHz: 2.0 / 2.9 / 4.7 / 7.3 ms (Standard /
  High / Max / Ultra) sul thread di servizio.
- **Thread di servizio**: quando nessun lavoro è possibile si sveglia 20 volte al secondo invece di 250.

## 7. Preset di fabbrica

Il test `[factory]` carica ognuno dei 189 preset nel processore e ne risolve il progetto a 44.1, 48 e 96 kHz:
tutte le sezioni stabili; in Precision nessuna soluzione al limite ed errore ai centri < 0.05 dB; picco della risposta
≤ 18 dB tra 20 Hz e 20 kHz; variazione di livello su spettro rosa entro ±6 dB, salvo i preset che lo dichiarano nelle
avvertenze (uno solo la supera: Narrow Band, −8.4 dB). I 24 preset con bande adattive (0.4.0) sono verificati anche nel
loro comportamento dinamico (`PRESET_DESIGN.md` §5). Risultato: 28 876 asserzioni superate nei test dei preset.

## 8. Funzioni avanzate (0.2.0)

Test in `Tests/Unit` (modelli in `MATHEMATICAL_MODEL.md` §9, fase lineare in `PHASE_BEHAVIOUR.md` §2):

| componente | verifica | risultato |
|---|---|---|
| Fase lineare, accuratezza | curva vocale, 20–50 / 50–200 Hz / sopra 200 Hz, qualità High | 0.0013 / 0.0012 / 0.000006 dB (tabella completa in `PHASE_BEHAVIOUR.md` §2.4) |
| Fase lineare, struttura | simmetria attorno alla latenza a 44.1–192 kHz; latenza riportata all'host (N/2 + 256 fino alla 0.3.0, N/2 dalla 0.4.0) | simmetrica entro 10⁻⁵ del picco (uscita float); latenza esatta |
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
## 8.1 Miglioramenti della 0.4.0

| componente | verifica | risultato |
|---|---|---|
| Convoluzione con testa diretta | contro la convoluzione diretta senza ritardo, blocchi 64 / 256, risposte di 10–3000 tap, blocchi d'ingresso casuali | scarto ≤ 10⁻¹⁰ del massimo; latenza della fase lineare N/2 (test di processore, plugin e host VST3) |
| Passa-banda del rivelatore adattivo (48 kHz, f0 1–18 kHz, Q 0.7–6) | errore di modulo contro il prototipo analogico entro 24 dB dal picco | bilineare fino a 38 dB (si chiude a Nyquist), matched ≤ 2.7 dB |
| Campana adattiva a ±9 dB contro il parallelo analogico | errore massimo, stessi casi | 18 kHz: bilineare 5.0–8.4 dB, zero-phase matched 1.2–2.4 dB; 1 kHz: 0.014–0.15 contro 0.003–0.11 dB; matched solo in modulo scartato (fino a 0.8 dB già a 1 kHz) |
| Rivelatore relativo, bande laterali adiacenti | risonanza +12 dB con il Q della banda, modello analogico | Q 0.8 / 1.5 / 3 / 6: 4.2 / 3.7 / 3.6 / 6.0 dB (con laterali fisse a ±1/2 ottava: 0.6 / 1.5 / 3.6 / 6.0); rumore rosa 0 dB |
| Percorsi stereo delle bande adattive | segnale puramente laterale; Left / Right | banda Mid: uscita identica bit per bit; banda Side: −12.000 dB su entrambi i canali; l'altro canale identico bit per bit |
| Cambio di percorso durante l'azione | Stereo → Left con −12 dB in corso | sinistro +0.21 dB al massimo durante i 30 ms di dissolvenza; destro torna all'ingresso senza superarlo, poi identico bit per bit |
| Sidechain in fase lineare | rilevazione in sidechain di un segnale contro quella interna dello stesso segnale | differenza massima di guadagno 0 dB (traiettorie identiche) |
| Ascolto | tono a 2 kHz, banda a −12 dB | delta 0.2246 (atteso 0.3·(1 − 10^(−12/20)) = 0.2246), rivelatore 0.299, uscita normale 0.0754 |
| Silenzio | boost relativo su silenzio digitale | 0 dB esatti |
| Match EQ | stesso programma attraverso una curva nota; rumori indipendenti di 30 s; plugin con catture di 10 s | 0.17 dB; 0.32 dB (63 Hz–16 kHz); 6.07 dB contro 5.96 dB dello shelf vero |
| Stabilità | tre bande adiacenti a +12 dB a 0.8–1.25 kHz | Classic: picco 17.4 dB, eccesso 5.4 dB a 1 kHz; Precision: 12.3 dB, eccesso 0.38 dB |
| Editor (eventi mouse sintetici) | tratto orizzontale sul display in modo DRAW; striscia di morph trascinata a metà tra A e B | 31 fader allo stesso valore (4.7 dB), un solo passo di undo; blend di 5 dB tra 0 e 10 dB |

## 8.2 Modo Perceptual contro Precision

Errore delle bande grafiche rispetto alla curva target su una griglia di 1/96 d'ottava tra il primo e l'ultimo centro, a
48 kHz (test `[perceptual]`): "ERB rms" è la media quadratica pesata sulla scala ERB-rate (errore per unità di risoluzione
uditiva), "max" l'errore massimo sulla griglia, "centri" lo scarto massimo ai centri. Valori in dB.

| bande | impostazione | Precision ERB rms / max / centri | Perceptual ERB rms / max / centri |
|---|---|---|---|
| 31 | liscia (6 dB) | 0.159 / 0.381 / 0.000 | 0.102 / 0.340 / 0.178 |
| 31 | alternata ±6 | 0.344 / 1.869 / 0.000 | 0.264 / 1.376 / 0.661 |
| 31 | alternata ±12 | 1.462 / 4.633 / 0.003 | 1.387 / 4.114 / 1.421 |
| 31 | una banda +12 | 0.159 / 0.738 / 0.000 | 0.133 / 0.651 / 0.260 |
| 31 | gradino ±6 | 0.209 / 0.569 / 0.000 | 0.155 / 0.602 / 0.200 |
| 31 | casuale ±12 | 0.664 / 2.677 / 0.001 | 0.537 / 1.982 / 1.167 |
| 15 | liscia | 0.198 / 0.482 / 0.000 | 0.141 / 0.311 / 0.194 |
| 15 | casuale ±12 | 0.625 / 2.041 / 0.001 | 0.474 / 1.835 / 0.676 |
| 10 | liscia | 0.235 / 0.618 / 0.002 | 0.184 / 0.473 / 0.219 |
| 10 | casuale ±12 | 0.484 / 2.038 / 0.001 | 0.404 / 1.542 / 0.639 |

Su tutte le 18 combinazioni (10/15/31 bande × 6 impostazioni) l'errore pesato ERB scende (del 5–36 %) e l'errore massimo
scende in 15 casi su 18 (sale nei tre gradini: 0.57 → 0.60–0.64 dB). Guadagni massimi dei filtri simili. È un compromesso
misurato, non un miglioramento in ogni senso.

## 9. Come riprodurre

```powershell
.\scripts\build.ps1
.\.venv\Scripts\python.exe -I Research\Python\zeq\validate_cpp.py --random 300
.\.venv\Scripts\python.exe -I Research\Python\zeq\zpba_midpoints.py
.\.venv\Scripts\python.exe -I Research\Python\zeq\matched_bell.py
.\build\release\Tools\zygote_eq_perf.exe
```

## 8.3 Misure della 0.5.0

Macchina condivisa e quasi sempre carica al 100 % durante le misure: i valori assoluti di CPU sono pessimistici e
rumorosi; i confronti sono stati fatti alternando le due varianti nello stesso processo (A/B).

**CPU (% di un core, 48 kHz, stereo, blocchi da 256)**

| caso | prima | 0.5.0 |
|---|---|---|
| equalizzatore, 31 bande, stereo (A/B nello stesso processo) | 1.86 | 1.19 (−36 %) |
| equalizzatore, 31 bande, Mid (A/B) | 2.04 | 1.02 (−50 %) |
| fase lineare High / Ultra (testa diretta e partizioni AVX2) | 2.24 / 4.62 | 1.75 / 2.73 |
| DSP a curva piatta | 0.35 | 0.16 |
| plug-in a curva piatta, editor chiuso | ~1.5 | ~0.4 |
| 31 fader dinamici in movimento, in più (AVX2 / scalare) | — | +0.30 / +2.04 |

Ogni ottimizzazione ha uscita identica: le baseline bit-esatte (74 scenari DSP, 189 preset) non cambiano.

**Rilevatore relativo (rumore rosa, risonanza col Q della banda, 18 s per lettura)**

| | Wide (0.4.0) | Focused |
|---|---|---|
| rumore rosa, media | da −0.3 a +0.4 dB | circa 0 dB (dopo la correzione I(Q)) |
| risonanza +6 dB | da +1.8 a +3.1 dB | da +3.4 a +4.3 dB |
| risonanza +12 dB | da +3.4 a +6.5 dB | da +7.4 a +8.9 dB |
| separazione P5(+12) − P95(rumore) | da +1.4 a +3.9 dB | da +4.5 a +6.6 dB |

**Fase lineare: errore massimo ai centri dei fader (plug-in, schemi del banco)**

| qualità | schema | prima | 0.5.0 |
|---|---|---|---|
| High | curva liscia 6 dB | 0.20 | 0.01 |
| High | ±6 alternati | 4.61 | 1.47 |
| High | ±12 casuali | 4.06 | 0.01 |
| High | ±12 alternati | 10.45 | 9.03 (limite di risoluzione) |
| Ultra | ±12 alternati | 0.81 | 0.00 |

Sul solo progettista (schemi sintetici): Max ≤ 0.02 dB e Ultra ≤ 0.01 dB su tutti gli schemi; il progetto corretto
richiede 10–50 ms sul thread di servizio.

**True peak**: 997 Hz entro 0.05 dB; una sinusoide a fs/4 campionata 3 dB sotto il picco legge 0 dBTP entro 0.15 dB;
20 kHz a 48 kHz sotto-legge meno di 0.8 dB.

## 8.4 Misure della 0.6.0

Macchina condivisa e carica: le CPU sono pessimistiche (taratura 19 ms invece di circa 12).

| misura | risultato |
|---|---|
| fase naturale contro il bersaglio, 100 Hz–20 kHz, 48 / 96 kHz | 0.13 dB e 0.07° / 0.02 dB e 0.04° |
| fase naturale, ritardo 32 / 64 / 128 campioni, curva con HP 48 dB/oct e LP 12 dB/oct | 0.025 / 0.003 / 0.000 dB |
| fase naturale, fader posto a sinistra: canale destro | ritardo puro (impulso a 64 campioni entro 10⁻⁹, nessuna perdita a sinistra) |
| qualità Low / Lower / Lowest, errore sopra 600 / 1200 / 2500 Hz | 0.0014 / 0.0025 / 0.0003 dB |
| semibanda di sovracampionamento (t = 0.083 / 0.29 / 0.40; 7 / 4 / 3 celle) | banda passante entro 3·10⁻¹¹ dB; banda attenuata −112 / −133 / −146 dB |
| Character, guadagno a −60 dBFS, ogni modo, 44.1–192 kHz, drive 24 dB | entro 0.0006 dB |
| Character, 1 kHz a −6 dBFS, drive 6 dB: H2 / H3 | Subtle −308 / −34 dB; Warm −24 / −33 dB; Tape −308 / −27 dB |
| Character Subtle, aliasing (7 kHz a −6 dBFS, drive 6 / 12 / 24 dB) | −165 / −144 / −86 dB |
| Character Subtle, aliasing (11 kHz a −6 dBFS, drive 6 / 12 dB) | −138 / −128 dB |
| Character, ritardo di gruppo dei filtri a 1 kHz (48 kHz) | 4.3 campioni |
| surround 7.1.4, stesso segnale su tutti i canali | uscite identiche entro 10⁻⁶; fader posto su Side: ogni canale invariato entro 10⁻⁵ |
| loudness surround 5.1: rumore su Ls contro lo stesso su L / su LFE | +1.49 dB (peso 1.41) / sotto −60 LUFS |
| fase mostrata contro la fase dell'elaborazione (IIR, 60 Hz–18 kHz) | entro 0.05° e 0.01 dB |

**CPU (% di un core, 31 bande, stereo, blocchi da 256, 48 / 96 kHz)**

| caso | 0.6.0 |
|---|---|
| DSP a curva piatta | 0.11 / 0.20 |
| Precision | 0.47 / 0.95 |
| fase naturale Standard / High | 1.00 / 2.17; 1.08 / 2.53 |
| fase lineare Lowest | 0.99 / 2.17 |
| Character Subtle / Tape (in più) | +1.00 / +0.99; +1.05 / +1.14 |

Baseline: i 74 scenari DSP della 0.5.0 e i 189 preset danno gli stessi bit; 11 scenari nuovi (4 fase naturale, 3
qualità corte, 4 Character).
