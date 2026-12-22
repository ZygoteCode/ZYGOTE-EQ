# Comportamento di fase

Un solo modulo obiettivo — quello esatto della catena a fase minima, calcolato da `EqDesign` (bande dopo la soluzione
ZPBA, passa-alto e passa-basso) — realizzato con due strategie selezionabili (parametro **Phase Mode**). La fase mista
esiste nella libreria DSP ma non è offerta dal plugin (§3).

## 1. Fase minima (predefinita): latenza zero

Cascata di sezioni IIR del secondo ordine (campane matched, Butterworth) realizzate come SVF trapezoidali. Latenza
riportata all'host: 0 campioni.

- La fase è quella minima associata al modulo: nessun pre-ringing, risposta causale.
- Il ritardo di gruppo è concentrato dove il modulo varia rapidamente, soprattutto a bassa frequenza; i tagli producono
  ritardo di gruppo negativo nella loro banda.
- Esempio misurato (`Research/Python/zeq/phase_example.py`, curva vocale usata per gli snapshot dell'interfaccia — +2 dB
  a 160 Hz, −3.5 dB a 350 Hz, +4 dB a 3.5 kHz, +3 dB a 12 kHz — Precision, passa-alto 12 dB/ottava a 35 Hz, 48 kHz):

  | frequenza | ritardo di gruppo |
  |---|---|
  | 30 Hz | 7.19 ms |
  | 50 Hz | 3.53 ms |
  | 100 Hz | 1.00 ms |
  | 160 Hz | 1.35 ms |
  | 350 Hz | −0.28 ms |
  | 1 kHz | −0.01 ms |
  | 3.5 kHz | 0.02 ms |

  massimo 7.69 ms a 22.6 Hz (dominato dal passa-alto), ≤ 0.73 ms sopra 200 Hz.

## 2. Fase lineare (0.2.0)

### 2.1 Progetto del FIR

Metodo della finestra sul modulo esatto (`FirDesigner::designLinearWindowed`):

1. |H| campionato su una griglia di M = 2N punti (passo fs/2N) direttamente dalla cascata (prodotto dei |H|² delle
   sezioni, senza logaritmi);
2. risposta a fase zero h₀ = IFFT_M(|H|), quasi priva di aliasing temporale perché la griglia è fitta;
3. si tengono i suoi N campioni centrali, moltiplicati per una finestra di Tukey (centro piatto, rastremature a coseno
   sul 25 % esterno), e si ritardano di N/2: risposta simmetrica, fase esattamente lineare.

La risposta realizzata è quella vera lisciata dallo spettro della finestra: nessun artefatto di aliasing, un limite di
risoluzione alle basse frequenze che dipende da N.

**Alternativa misurata e scartata.** Il campionamento in frequenza su una griglia di N punti (FIR esatto sui punti della
griglia, una sola IFFT di N punti) dava errori di 5–8 dB tra i punti della griglia anche a 16384 tap: la risposta a
fase zero delle bande strette a bassa frequenza (Q 4.3 a 20–40 Hz: costanti di tempo di 30–70 ms) è più lunga di N e si
ripiega nel tempo. Sulla stessa batteria il metodo della finestra porta l'errore sopra 200 Hz da 0.30 dB (troncamento
semplice della risposta campionata fitta) a 0.054 dB con le rastremature al 25 % (qualità High). Le note di ricerca
indicavano il troncamento semplice come migliore delle finestre di Hann e Kaiser: con una rastrematura parziale la
nostra misura dice il contrario, e decide.

### 2.2 Convoluzione

Convoluzione partizionata uniforme overlap-save con blocchi di B = 256 campioni (`PartitionedConvolver`): ogni 256
campioni una FFT diretta in una linea di ritardo in frequenza, P moltiplicazioni-accumulo e una IFFT. Dalla 0.4.0 i
primi 256 tap si convolvono nel dominio del tempo campione per campione (prodotto scalare SSE2 a quattro accumulatori su
una storia raddoppiata) e le partizioni partono dal tap 256: la loro uscita arriva 256 campioni dopo, esattamente in tempo
per i tap che coprono. La convoluzione non aggiunge più latenza (test: uguale alla convoluzione diretta senza ritardo,
blocchi di 64 e 256, risposte da 10 a 3000 tap, scarto < 10⁻¹⁰). Costo: circa mezzo punto percentuale di un core a 48 kHz
(§2.3). Due slot di
risposta condividono la stessa storia d'ingresso: una nuova curva si carica nello slot fermo mentre l'altro suona, e
poiché entrambi vedono la stessa storia la nuova risposta è corretta dal primo blocco: dissolvenza di 30 ms, senza vuoti
né riscaldamento.

### 2.3 Qualità, latenza, costo

| qualità | tap a 44.1–48 kHz | latenza (N/2) a 48 kHz | progetto di una risposta (48 kHz) | CPU stereo 48 / 96 kHz |
|---|---|---|---|---|
| Standard | 4096 | 2048 campioni, 42.7 ms | 2.0 ms | 1.32 % / 3.74 % |
| High (predefinita) | 8192 | 4096 campioni, 85.3 ms | 2.9 ms | 1.42 % / 4.03 % |
| Max | 16384 | 8192 campioni, 170.7 ms | 4.7 ms | 1.83 % / 5.52 % |
| Ultra (0.4.0) | 32768 | 16384 campioni, 341.3 ms | 7.3 ms | 2.76 % / 9.24 % |

Fino alla 0.3.0 la latenza era N/2 + 256 (Standard 2304, High 4352, Max 8448 campioni) e la fase lineare costava 0.78 /
0.96 / 1.36 % a 48 kHz: la testa a latenza zero costa circa mezzo punto. I progettisti FIR di ogni qualità si allocano al
primo uso dal thread di servizio (non tutti in `prepare()`).

A 88.2–96 kHz N raddoppia e a 176.4–192 kHz quadruplica (stessa durata in secondi). La CPU è quella del Ryzen 5 3600 su un
core (`Tools/PerfTool`); in fase lineare stabile la catena IIR non gira, quindi la fase lineare costa meno della minima.
La latenza è riportata all'host dal message thread quando cambia (cambio di modo o di qualità).

### 2.4 Accuratezza misurata (48 kHz)

Errore massimo |risposta del FIR − modulo del progetto| (test `[.measure]` in `Tests/Unit/LinearPhaseTests.cpp`):

| curve | qualità | 20–50 Hz | 50–200 Hz | 200 Hz–20 kHz |
|---|---|---|---|---|
| curva vocale degli snapshot (con passa-alto 35 Hz) | Standard | 0.010 dB | 0.014 dB | 0.0024 dB |
| | High | 0.0013 dB | 0.0012 dB | 0.000006 dB |
| | Max | 0.0002 dB | 0.00003 dB | < 0.00001 dB |
| batteria ±12 dB, 16 curve ruvide (casuali banda per banda) | Standard | 10.2 dB | 13.5 dB | 0.46 dB |
| | High | 27.6 dB | 2.9 dB | 0.024 dB |
| | Max | 3.2 dB | 0.30 dB | 0.0002 dB |
| batteria ±12 dB, forme fisse e curve lisce (comprese zigzag ±12 dB a terzi d'ottava) | Standard | 14.1 dB | 24.2 dB | 1.75 dB |
| | High | 18.0 dB | 4.2 dB | 0.054 dB |
| | Max | 20.5 dB | 1.7 dB | 0.0016 dB |

Lettura: per curve musicali la fase lineare riproduce il progetto entro un centesimo di dB a ogni qualità. Le curve
patologiche della batteria (zigzag di ±12 dB tra terzi d'ottava adiacenti, che la soluzione Precision realizza con
guadagni interni fino a ±30 dB e notch profondi) superano la risoluzione di un FIR di 85–340 ms sotto i 200 Hz: lì
l'errore in dB è grande soprattutto nei notch. Per dettagli fini sotto i 100 Hz conviene la qualità Max o la fase
minima.

### 2.5 Pre-ringing

Una risposta simmetrica mette metà della sua energia prima del picco. Curva vocale degli snapshot, ogni qualità: la
risposta supera −60 dB del picco a partire da 4.1 ms prima del picco e −40 dB a partire da 0.19 ms. Movimenti forti e
stretti a bassa frequenza allungano il pre-ringing (le note di ricerca stimano 11–20 ms sopra −60 dB per boost a bassa
frequenza); l'udibilità è poco documentata (uno studio AES 2023 senza differenze significative; dati di
pre-mascheramento contrastanti, 1–2 ms contro circa 20 ms). Non abbiamo fatto test d'ascolto.

### 2.6 Modi stereo, bypass e cambi di modo

- Il FIR è lineare, quindi FIR(mid) = (FIR(L) + FIR(R)) / 2: ogni modo stereo è una combinazione esatta di FIR(L),
  FIR(R) e degli ingressi ritardati della stessa latenza; un cambio di modo stereo è una dissolvenza di 10 ms dei
  coefficienti della combinazione (test: la componente non elaborata esce identica, ritardata, entro 10⁻⁵).
- Il bypass e le componenti non elaborate sono ritardati della latenza (test: bypass = ingresso ritardato, bit per bit).
- Passare tra fase minima e lineare (o cambiare qualità) cambia la latenza: l'uscita sfuma in 10 ms, il cambio avviene
  nel silenzio e l'uscita risale in 10 ms. La prima risposta lineare deve essere progettata (pochi ms sul thread di
  servizio) e la storia del FIR deve contenere N + B campioni, perché viene alimentata solo quando la fase lineare è
  richiesta: il passaggio avviene circa 0.1–0.4 s dopo la scelta.
- Le bande adattive restano IIR anche in fase lineare: quando non agiscono sono un passaggio esatto (y = x), quando agiscono
  aggiungono la fase della loro campana.
- In rendering offline il thread dell'host progetta le risposte prima di ogni blocco: il risultato non dipende dai tempi
  dei thread (test: uscita identica bit per bit con blocchi di 64, 256 e 1000 campioni a impostazioni ferme).

## 3. Fase mista (libreria, non offerta)

`FirDesigner::designMixed` realizza la fase mista per scalatura del cepstrum reale (c_mix = (1 − α) c + α c_min):
modulo invariato, fase pari alla frazione α della fase minima (test: modulo conservato, α = 1 coincide con l'IIR a fase
minima con energia d'errore relativa < 10⁻⁴). Le note di ricerca stimano, per una campana a 100 Hz con α = 0.5,
pre-ringing da 20.4 a 5.9 ms al costo di 11.5 ms di dispersione del ritardo di gruppo; mescolare direttamente due risposte
impulsive crea invece notch fino a −84.6 dB. Il plugin non la offre finché non è chiarita la situazione brevettuale (§4).

## 4. Brevetti

Il report di ricerca elenca brevetti statunitensi da far esaminare (rivendicazioni e scadenze **non lette**, nessun
parere legale): US 11889280 e US 12114137 (miscela o passaggio tra fase minima e lineare), US 5572443 (fase minima e
lineare) e US 6,625,629 (partizionamento della convoluzione). Per numerazione, i due ultimi sono stati concessi intorno al
1996 e al 2003: la durata ventennale dovrebbe essere terminata, ma non è stato verificato caso per caso. La fase lineare
come scelta dell'utente e la convoluzione partizionata uniforme sono pratiche pubblicate da decenni; la fase mista resta
esclusa dal plugin fino a una verifica di freedom-to-operate.

### 2.7 Correzione ai centri dei fader e risposta reale (0.5.0)

Il metodo della finestra realizza la risposta di progetto convoluta con lo spettro della finestra: i dettagli più fini
di circa fs / N si smussano (a 48 kHz, High N = 8192: circa 6 Hz). Dalla 0.5.0 la risposta mandata alla finestra è
pre-compensata: H' = H · 10^(C(f)/20), con C lineare in dB sulla scala log2 f, passante per un valore c_k al centro di
ogni fader (costante oltre gli estremi). Iterazione di punto fisso smorzata: c_k ← c_k + 0.7 (T_k − R_k), con T_k il
modulo del progetto al centro e R_k quello del FIR realizzato (|Σ h[i] cos(ω (i − N/2))|), al più 16 passate, |c_k| ≤
12 dB; la prima passata è il FIR senza correzione e una passata che non migliora l'errore massimo viene annullata e il
passo dimezzato: il risultato non è mai peggiore del metodo della finestra da solo. Errore massimo ai centri sul plug-in
(misure in `MEASUREMENTS.md` §8.3): High, ±6 dB alternati 4.61 → 1.47 dB, ±12 dB casuali 4.06 → 0.01 dB; Ultra, ±12 dB
alternati 0.81 → 0.00 dB. Passi alternati di ±12 dB a 1/3 d'ottava sotto 40 Hz restano circa 9 dB lontani in High: il
FIR di 85 ms non li risolve, Max e Ultra sì.

Dopo ogni progetto (e dopo la consegna dello slot, perché l'audio non aspetti) il thread di servizio calcola la risposta
reale del FIR su 192 punti e l'errore massimo ai centri; in fase lineare il display disegna quella curva e la barra di
stato avvisa quando un centro è più di 0.5 dB lontano.

### 2.8 Posizioni stereo per fader in fase lineare (0.5.0)

Con fader in posizioni diverse dal modo stereo la risposta è un sistema 2×2 (`MATHEMATICAL_MODEL.md` §14): quattro FIR
della stessa lunghezza e latenza, due convoluzioni dirette e due incrociate. Il costo di convoluzione raddoppia solo
mentre una risposta 2×2 è voluta o suona; senza posizioni per fader il percorso è quello di prima, bit per bit.

### 2.9 Fase naturale (0.6.0)

Tre comportamenti di fase per lo stesso modulo: minimo (IIR, latenza zero), lineare (FIR simmetrico, latenza N/2),
naturale (FIR del prototipo analogico, latenza 64 campioni a 44.1–48 kHz). La fase naturale è la fase minima del
prototipo analogico, quindi è quella dei filtri IIR alle frequenze basse e medie, e se ne distingue vicino a Nyquist,
dove il progetto bilineare dei passa-filtri si deforma. Misurato (100 Hz–20 kHz, curva ±6 dB con passa-alto e
passa-basso): 0.13 dB e 0.07 gradi dal bersaglio a 48 kHz, 0.02 dB e 0.04 gradi a 96 kHz. L'energia prima del ritardo
è quella della parte non causale della risposta limitata in banda (da −32 a −17 dB dell'energia totale secondo la
curva), contenuta nei 64 campioni: nessun pre-ringing oltre 1.3 ms.

### 2.10 Qualità corte e Character

Le qualità Low, Lower e Lowest (2048, 1024, 512 tap) portano la latenza lineare fino a 256 campioni; la correzione ai
centri le tiene entro 0.003 dB sopra 600, 1200 e 2500 Hz. Il Character (§16 del modello matematico) aggiunge la fase dei
semibanda IIR di sovracampionamento: circa 4.3 campioni di ritardo di gruppo a 1 kHz (48 kHz), crescente verso 20 kHz,
come un circuito analogico; nessuna latenza dichiarata. In fase lineare o naturale con Character attivo la fase totale
non è più esattamente quella del modo scelto.
