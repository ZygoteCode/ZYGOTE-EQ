# Strategia di validazione

## 1. Livelli

| livello | dove | cosa verifica |
|---|---|---|
| Unit DSP | `Tests/Unit` (`zygote_eq_tests`) | FFT contro DFT diretta; progetti dei filtri (guadagni, asintoti, reciprocità, Butterworth esatto); stabilità sull'intero spazio dei parametri; campana matched (punti di aggancio, inversione, confronto col bilineare); SVF (equivalenza con la TDF-II, passaggio esatto, limitatezza sotto commutazione); layout di banda; ZPBA (accuratezza ai centri, overshoot, determinismo, assenza di allocazioni); processore (passaggio bit-esatto, risposta impulsiva = design mostrato, invarianza ai blocchi, zero allocazioni, assenza di click, modi stereo, stabilità a tutte le sample rate, crossfade strutturale, bypass) |
| Integrazione plugin | `Tests/Integration` (`zygote_eq_plugin_tests`) | 70 parametri con ID unici e stabili; passaggio bit-esatto del processore JUCE; layout di bus; salvataggio/ripristino dello stato; conversione della curva tra layout; undo/redo; applicazione della curva (sinusoide al centro di banda); preset utente (salva, ricarica, rinomina, duplica, elimina); robustezza del JSON; validazione di ogni preset di fabbrica attraverso il DSP |
| Host VST3 reale | `Tests/Integration/Vst3HostTests.cpp` (`zygote_eq_vst3_host_tests`) | il bundle compilato caricato tramite le interfacce Steinberg: identità, categoria, latenza 0, parametri, bypass, elaborazione a 44.1/48/96/192 kHz, stato |
| Validazione indipendente | `Research/Python/zeq/validate_cpp.py` | percorso audio contro modello Python indipendente; accuratezza ZPBA su impostazioni casuali, metriche ai centri, ai punti medi e di overshoot |

Eseguire tutto: `.\scripts\build.ps1` (build Release + ctest). Stato alla 0.1.0: 45 test superati.

## 2. Criteri di accettazione della 0.1.0

- Precision: errore ai centri < 0.05 dB su tutta la batteria ±12 dB a 44.1/48/96 kHz per 31/15/10 bande (misurato
  ≤ 0.0047 dB), overshoot < 1 dB (misurato ≤ 0.82 dB), nessuna soluzione al limite.
- Percorso audio = design mostrato entro 0.01 dB (misurato ≤ 0.00033 dB nella validazione indipendente).
- Nessuna allocazione nel callback; uscita bit-identica con partizioni casuali dei blocchi.
- Preset di fabbrica: campi completi, nomi di parametro validi, sezioni stabili, Precision senza saturazione e con
  errore ai centri < 0.05 dB, picco ≤ +18 dB, variazione di livello su spettro rosa entro ±6 dB salvo avviso esplicito.

## 3. Cosa non è ancora validato

- Test d'ascolto (A/B in doppio cieco con allineamento di loudness) e valutazione da parte di tecnici di mix/mastering:
  pianificati, non eseguiti.
- Prove in DAW reali oltre all'host VST3 di JUCE (pluginval o il validatore Steinberg non sono stati eseguiti:
  richiedono un download da approvare).
- THD/IMD con segnali ad alto livello e misure delle modalità adattive (che non esistono ancora).
