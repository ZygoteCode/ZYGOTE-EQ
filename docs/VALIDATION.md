# Strategia di validazione

## 1. Livelli

| livello | dove | cosa verifica |
|---|---|---|
| Unit DSP | `Tests/Unit` (`zygote_eq_tests`) | fase lineare (simmetria, latenza, modulo, passaggio tra slot senza vuoti, cambi di qualità, nessuna allocazione; modi stereo e bypass ritardati esatti; tutte le sample rate); bande adattive, compensazione del guadagno, audition, indipendenza dai blocchi con tutte le funzioni; loudness BS.1770 (casi EBU 3341); convoluzione partizionata; FIR lineare e misto; rilevatore di risonanze e problem finder (prove sintetiche del report di ricerca); FFT contro DFT diretta; progetti dei filtri (guadagni, asintoti, reciprocità, Butterworth esatto); stabilità sull'intero spazio dei parametri; campana matched (punti di aggancio, inversione, confronto col bilineare); SVF (equivalenza con la TDF-II, passaggio esatto, limitatezza sotto commutazione); layout di banda; ZPBA (accuratezza ai centri, overshoot, determinismo, assenza di allocazioni); processore (passaggio bit-esatto, risposta impulsiva = design mostrato, invarianza ai blocchi, zero allocazioni, assenza di click, modi stereo, stabilità a tutte le sample rate, crossfade strutturale, bypass) |
| Integrazione plugin | `Tests/Integration` (`zygote_eq_plugin_tests`) | 114 parametri con ID unici e stabili; latenza della fase lineare riportata e curva rispettata; stato versione 1 caricato con i valori predefiniti nuovi; slot A/B/C e level match salvati con la sessione; impostazioni di sessione mai toccate dai preset; loudness e analisi verso la GUI; passaggio bit-esatto del processore JUCE; layout di bus; salvataggio/ripristino dello stato; conversione della curva tra layout; undo/redo; applicazione della curva (sinusoide al centro di banda); preset utente (salva, ricarica, rinomina, duplica, elimina); robustezza del JSON; validazione di ogni preset di fabbrica attraverso il DSP |
| Host VST3 reale | `Tests/Integration/Vst3HostTests.cpp` (`zygote_eq_vst3_host_tests`) | il bundle compilato caricato tramite le interfacce Steinberg: identità, categoria, latenza 0 in fase minima e N/2 + 256 in fase lineare, parametri, bypass, elaborazione a 44.1/48/96/192 kHz, stato |
| Validazione indipendente | `Research/Python/zeq/validate_cpp.py` | percorso audio contro modello Python indipendente; accuratezza ZPBA su impostazioni casuali, metriche ai centri, ai punti medi e di overshoot |

Eseguire tutto: `.\scripts\build.ps1` (build Release + ctest). Stato alla 0.1.0: 45 test superati; alla 0.2.0: 90 voci ctest superate (71 casi DSP con 2.0 milioni di asserzioni, 15 casi di integrazione plugin, 4 casi
d'host VST3, compreso il test della latenza della fase lineare riportata tramite l'interfaccia VST3); alla 0.3.0: 94 voci
(con THD+N, caos e la prova del rilevatore sulla melodia pulita).

## 2. Criteri di accettazione della 0.1.0

- Precision: errore ai centri < 0.05 dB su tutta la batteria ±12 dB a 44.1/48/96 kHz per 31/15/10 bande (misurato
  ≤ 0.0047 dB), overshoot < 1 dB (misurato ≤ 0.82 dB), nessuna soluzione al limite.
- Percorso audio = design mostrato entro 0.01 dB (misurato ≤ 0.00033 dB nella validazione indipendente).
- Nessuna allocazione nel callback; uscita bit-identica con partizioni casuali dei blocchi.
- Preset di fabbrica: campi completi, nomi di parametro validi, sezioni stabili, Precision senza saturazione e con
  errore ai centri < 0.05 dB, picco ≤ +18 dB, variazione di livello su spettro rosa entro ±6 dB salvo avviso esplicito.

## 3. Criteri di accettazione della 0.2.0

- Fase lineare: errore sotto 0.1 dB sopra 200 Hz alla qualità High su curve musicali (misurato 0.000006 dB sulla curva
  vocale), simmetria esatta, latenza riportata = N/2 + 256, bypass e componenti non elaborate ritardati esatti.
- Nessuna allocazione nel callback con tutte le funzioni attive e la curva in movimento; uscita bit-identica con blocchi
  diversi a impostazioni ferme.
- Prove sintetiche del rilevatore di risonanze del report di ricerca superate per le risonanze eccitate a banda larga
  (f̂ ±1 %, Q̂ ±20 %, C ≥ 0.8; nessuna indicazione forte su melodie, vibrato, silenzio, rumore; ±20 dB identici).

## 4. Validazione finale automatica (M8, 0.3.0)

- **Distorsione**: THD+N tra −145 e −157 dB in fase minima e lineare a 100 Hz, 1 kHz e 10 kHz, a 0, −20 e −60 dBFS (pavimento
  del float); banda adattiva nel ginocchio −109 dB (`MEASUREMENTS.md` §5).
- **Caos**: ogni parametro a caso, blocchi casuali, cambi di fase e qualità, campioni non validi, quattro sample rate:
  uscita finita e limitata, nessuna allocazione.
- **Rilevatore di risonanze**: tutte le sette prove sintetiche del report coperte, compresa la melodia pulita attraverso
  la risonanza (percorso sull'inviluppo dei parziali); la prova sul corpus reale resta da fare.
- Indipendenza dai blocchi, sample rate 44.1–192 kHz, host VST3 con latenza della fase lineare: vedi §3.

## 5. Criteri della 0.4.0

- Fase lineare senza latenza aggiunta dalla convoluzione (latenza N/2, riportata anche all'host VST3), qualità Ultra;
  catena IIR stereo SIMD identica bit per bit al percorso scalare.
- Bande adattive: passa-banda del rivelatore e dell'audio misurati contro il prototipo analogico (`MEASUREMENTS.md`
  §8.1); percorsi stereo (Mid su un segnale laterale: nessuna azione; Side: −12.000 dB; Left/Right: l'altro canale
  identico bit per bit); cambio di percorso senza risalita; sidechain allineata in fase lineare; ascolto del rivelatore e
  del delta; il silenzio non attiva mai una banda.
- Modo Perceptual misurato contro Precision con l'errore pesato ERB (`MEASUREMENTS.md` §8.2); analisi di stabilità;
  Match EQ (ricostruzione di una curva nota entro 0.17 / 0.32 dB; potenze indipendenti dalla frequenza di campionamento).
- Plugin: stato versione 3 e migrazione dalla 2, layout con sidechain, morph e store A/B/C, Match EQ dalla cattura
  all'applicazione e ritorno dallo stato, sidechain che pilota una banda; editor con eventi mouse sintetici (tratto
  disegnato, striscia di morph); 24 preset adattivi verificati attraverso il DSP.

## 6. Cosa non è ancora validato

- Test d'ascolto (ABX in doppio cieco con allineamento di loudness, preferenze MUSHRA) e valutazione da parte di tecnici
  di mix/mastering: protocollo in `LISTENING_TESTS.md`, non eseguiti.
- Prove in DAW reali oltre all'host VST3 di JUCE e validatori automatici (pluginval, validatore Steinberg: richiedono un
  download da approvare): elenco delle prove in `LISTENING_TESTS.md` §3.
- Soglie di rilevatore e problem finder su un corpus reale etichettato (AUC).

## 7. Criteri della 0.5.0

- **Baseline bit-esatte**: 74 scenari DSP (modi, layout, stereo, filtri, qualità lineari, sample rate, bande adattive,
  compensazione, automazione, blocchi) e tutti i 189 preset di fabbrica attraverso il plug-in, confrontati per hash con
  la versione precedente (MSVC x64). Ogni modifica che cambia l'uscita deve essere voluta e documentata: nella 0.5.0
  cambiano solo tre scenari di fase lineare, per la correzione del FIR ai centri (`PHASE_BEHAVIOUR.md` §2.7).
- **Monitor di prestazioni**: `scripts/perf_check.ps1` ripete le misure, normalizza con un ciclo di taratura e segnala le
  regressioni oltre il 15 %.
- **Fuzzing** (`[fuzz]`): stati casuali, troncati, con bit invertiti e con valori fuori range, NaN, infiniti e testo;
  preset con caratteri danneggiati e valori ostili; parametri, blocchi e sample rate casuali. Nessun crash, parametri
  sempre finiti e nel range, uscita finita. Il fuzzing ha trovato un difetto reale (un NaN da uno stato danneggiato
  arrivava a un parametro), corretto.
- **AddressSanitizer**: la libreria DSP e i test unitari compilati con `/fsanitize=address` (MSVC): tutti i 98 casi
  (2 055 233 asserzioni) passano senza alcun errore di memoria.
- **Equivalenza dei kernel SIMD**: prodotto scalare, multiply-accumulate complesso, cascata SVF a onda e banco dei fader
  dinamici danno gli stessi bit in AVX2, SSE2 e scalare (test dedicati).

## 8. Criteri della 0.6.0

- **Nessuna regressione**: le baseline bit-esatte della 0.5.0 (74 scenari DSP, 189 preset) restano identiche; i modi
  nuovi hanno scenari propri (fase naturale semplice, Side, posizioni per fader, 96 kHz; qualità corte; Character in
  ogni modo, anche in fase lineare a 96 kHz).
- **Compatibilità delle automazioni**: i valori normalizzati delle scelte esistenti di Phase Mode e Quality non
  cambiano (test: 0 → Minimum, 1 → Linear, 1/3 → High...), ogni passo della griglia dell'host è una scelta diversa,
  indice → normalizzato → indice è l'identità; la combo box lavora sugli indici.
- **Fase naturale**: modulo e fase contro il prototipo analogico (48 e 96 kHz), latenza 64/128, matrice 2 × 2 con
  canale destro come ritardo puro, cambi tra lineare, naturale e minima nel processore senza valori non finiti.
- **Surround**: gruppi dei layout da mono a 9.1.6 e Ambisonics, identità tra canali, regola del canale solo,
  allineamento in fase lineare, pesi di loudness.
- **Character**: progetto dei semibanda (banda passante e attenuata misurate), guadagno unitario ai segnali deboli,
  armoniche per modo, aliasing, dissolvenza al cambio di modo senza scalini, Clean bit-esatto (il drive non conta),
  migrazione delle sessioni e dei preset precedenti (Clean).
- **Display**: la fase mostrata coincide con quella misurata sull'elaborazione; la dimensione dell'interfaccia si
  moltiplica alla scala dell'host e si ricorda.
- **Loudness SSE2**: letture identiche al bit al percorso scalare.
