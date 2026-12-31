# Strategia di validazione

## 1. Livelli

| livello | dove | che cosa verifica |
|---|---|---|
| DSP | `Tests/Unit` (`zygote_eq_tests`) | bande contro il prototipo analogico, stabilità su 30 000 bande casuali, valore esatto alla frequenza della banda, reciprocità, modello Exact; percorso audio uguale al progetto; movimento senza clic; posizioni stereo in ogni fase; blocchi dell'host; allocazioni; fasi FIR e risposta misurata; bande dinamiche dei due motori (segnale analitico, legge, soglia attesa, tempi, anticipo, spettrali); compensazione; loudness; consigli (mappe, Advisor, Signature, Duel); match e traduzione di curve in bande; importazione delle vecchie sessioni; spettro dal vivo; character; THD+N e caos |
| Plug-in | `Tests/Integration` (`zygote_eq_plugin_tests`) | 747 parametri con ID stabili; stato e sessioni di ogni versione; annulla, A/B/C, morph; preset (formato, 199 di fabbrica attraverso il progetto, i 34 dinamici sul loro bersaglio); consigli dalla domanda alla banda, anteprima che non lascia tracce; **ogni gesto del mouse** senza finestra; **la curva disegnata contro il suono**; editor aperto, disegnato, chiuso; fuzzing di stati, preset, parametri, blocchi e gesti |
| Host VST3 | `Tests/Integration/Vst3HostTests.cpp` | il pacchetto compilato attraverso le interfacce Steinberg: identità, latenza, parametri, bypass, elaborazione da 44.1 a 192 kHz, stato |
| Host con finestra | `zygote_eq_host_check <file.vst3>` | il pacchetto compilato con il suo editor, su un desktop nascosto, con messaggi del mouse di Windows: doppio clic, trascinamento, rotellina, ruota, finestra chiusa e riaperta mentre suona |
| Formule indipendenti | `Research/Python/zeq/validate_bands.py` | il suono contro le definizioni analogiche calcolate in Python |

Tutto: `.\scripts\build.ps1` (compilazione e test).

## 2. La regola dell'uno a uno

Quello che si vede è quello che si sente. Criteri di accettazione:

- curva disegnata contro risposta all'impulso del plug-in < 0.05 dB dove la curva sta sopra −48 dB, a 44.1, 48 e 96 kHz, in
  ogni fase e per ogni posizione stereo; < 0.01 dB alla frequenza di ogni banda;
- polarità e fase del filtro mostrato, nessuno spostamento di frequenza;
- bande dinamiche e spettrali disegnate dove sono in quel momento, in ogni fase: < 0.05 dB.

## 3. Regressioni

- **Impronte** (`[baseline]`): scenari DSP e tutti i 199 preset attraverso il plug-in, confrontati bit per bit con
  `Tests/Baselines` (MSVC x64). Registrate da capo con la 0.7.0; nella 0.8.0 sono cambiate solo quelle dei preset dinamici
  riscritti, e se ne sono aggiunte per la dinamica nuova. Ogni cambiamento dell'uscita deve essere voluto e scritto nel
  CHANGELOG.
- **Stesso suono** (`zygote_eq_same_sound <vecchio.vst3> <nuovo.vst3>`): i due plug-in compilati, uno accanto all'altro, con sessioni
  casuali della versione vecchia: gli stessi bit in uscita.
- **Kernel SIMD**: AVX2, SSE2 e scalare danno gli stessi bit.

- **Una prova per ogni difetto trovato.** Prima della 0.8.0 tre revisioni indipendenti hanno cercato errori con programmi di misura
  propri, e una quarta ha cercato quelli portati dalle correzioni; ogni difetto è diventato una prova che falliva:
  `DynamicsDetailTests.cpp`, `GraphDetailTests.cpp`, `AdviceTests.cpp` (`[detail]`).

## 4. Preset

Ogni preset di fabbrica: campi completi, nessuna parola dell'interfaccia vecchia, valori uguali al file dopo il caricamento,
picco ≤ +18 dB, variazione di livello su spettro rosa entro ±6 dB salvo avviso. Quelli dinamici agiscono sul loro bersaglio e
riposano sul materiale comune (`PRESET_DESIGN.md` §4).

## 5. Che cosa non è ancora validato

- Prove d'ascolto (ABX, MUSHRA): protocollo in `LISTENING_TESTS.md`, non eseguite.
- Prove in una serie di DAW e con i validatori automatici.
- Le soglie dei consigli e della dinamica automatica sono misurate su registrazioni vere con difetti aggiunti apposta (`ADVICE.md`
  §4), non su giudizi di persone.
- CPU del motore nuovo.
