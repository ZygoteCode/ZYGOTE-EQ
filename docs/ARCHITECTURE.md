# Architettura di ZYGOTE EQ

## 1. Visione d'insieme

ZYGOTE EQ è un equalizzatore grafico VST3 (più versione Standalone) in C++20 su JUCE 9.0.7. Il codice è diviso in:

| modulo | percorso | ruolo |
|---|---|---|
| `zygote_eq_dsp` | `Source/DSP` | tutta l'elaborazione del segnale, senza JUCE: filtri, FFT, ZPBA, processore, analizzatore |
| `zygote_eq_plugin_shared` | `Source/Parameters`, `PluginProcessor`, `PluginEditor`, `Presets`, `UI`, `Utilities` | adattamento JUCE: parametri, stato, preset, interfaccia |
| `ZygoteEQ` | target plugin | VST3 + Standalone |
| strumenti | `Tools/` | renderer offline (validazione Python), benchmark CPU, snapshot della GUI |
| test | `Tests/` | unit, integrazione, host VST3 reale |
| ricerca | `Research/Python` | prototipi e validazione indipendente (NumPy/SciPy) |

## 2. Flusso del segnale (0.2.0)

```
ingresso ─► guadagno d'ingresso (smussato 10 ms)
        ─► equalizzatore grafico, una delle due realizzazioni:
             fase minima: codifica stereo ─► N campane matched (ZPBA) ─► passa-alto ─► passa-basso ─► decodifica
                          (sezioni SVF trapezoidali; durante un cambio strutturale due catene in crossfade)
             fase lineare: FIR(L), FIR(R) dello stesso modulo (convoluzione partizionata, due slot)
                          ─► combinazione esatta per il modo stereo con gli ingressi ritardati della latenza
        ─► 4 bande adattive in serie (forma parallela y = x + (K − 1)·BP(x), rivelatore relativo o assoluto,
             percorso stereo per banda, rivelatore sull'ingresso o sulla sidechain ritardata della latenza)
        ─► compensazione del guadagno (Curve / Program, RMS o K-pesata; smussata 250 ms)
        ─► guadagno d'uscita ─► bypass (ingresso grezzo ritardato della latenza, crossfade 20 ms)
        ─► ascolto: passa-banda 0 dB dell'ingresso allineato, oppure ciò che sente / cambia una banda adattiva
             (dissolvenza 10 ms, sorgenti esclusive)
        ─► dissolvenza di cambio fase (10 ms giù, cambio nel silenzio, 10 ms su) ─► uscita
```

La parte non elaborata (per esempio il Side in modo Mid) passa invariata e, in fase lineare, ritardata della latenza.
Latenza: 0 campioni in fase minima, N/2 in fase lineare (dalla 0.4.0; `PHASE_BEHAVIOUR.md`). Bus: ingresso e uscita
principali mono o stereo, più un ingresso sidechain opzionale mono o stereo (0.4.0). Ingressi mono: si elabora sempre
il canale unico. In fase lineare stabile la catena IIR non gira; viene riscaldata sulla storia d'ingresso prima di
tornare a fase minima. Le bande adattive spente e a riposo non vengono calcolate.

## 3. Modello dei parametri

122 parametri automatizzabili con ID stabili (`Source/Parameters/ParameterLayout.h`): layout, modo di banda, curve scale,
musical width, tre insiemi separati di guadagni (`g10_01…`, `g15_01…`, `g31_01…`), passa-alto e passa-basso (accensione,
frequenza, pendenza), guadagni d'ingresso e d'uscita, modo stereo, bypass; dalla 0.2.0 modo di fase, qualità lineare,
modo e pesatura della compensazione e 4 × 10 parametri delle bande adattive (`a1_on` … `a4_sens`); dalla 0.4.0 per
ogni banda adattiva il percorso stereo (`a1_stereo`) e la sorgente del rivelatore (`a1_source`). Nel callback audio i
valori si leggono tramite puntatori atomici in cache (`ParameterReader`), senza lock.

**Impostazioni di sessione.** Bypass, modo di fase, qualità e compensazione del guadagno appartengono alla sessione, non
a una curva: preset e slot A/B/C non li salvano né li cambiano. Le bande adattive invece fanno parte della curva.

Lo stato salvato è l'albero dell'`AudioProcessorValueTreeState` con la proprietà `stateVersion` (3), un figlio `ABC`
(slot attivo, level match, istantanee degli slot, indicatore di blend) e un figlio `MATCH` (spettri di riferimento e di
programma in base64, impostazioni del match). Uno stato della versione 1 o 2 si carica con i valori predefiniti delle
impostazioni nuove.

**Morph A/B/C** (0.4.0): i parametri continui si interpolano nel loro intervallo normalizzato (dB per i guadagni, scala
logaritmica per frequenza e Q), scelte e interruttori cambiano a metà. Gli slot non cambiano; una posizione tra due slot
lascia un blend che nessuno slot contiene finché non si salva (COPY > Store) o si modifica un parametro (che rende la curva
di nuovo quella dello slot attivo), così cambiare slot non sovrascrive mai uno slot con il blend. Undo/redo passano per l'`UndoManager` dell'APVTS; l'editor apre una nuova transazione quando nessun
pulsante del mouse è premuto, così ogni gesto completo è un passo di undo.

## 4. Contratto real-time e thread

- Nessuna allocazione, lock, I/O o logging in `process()`: buffer, catene, convolutori e progettisti preallocati in
  `prepare()` (test: zero allocazioni con curva in movimento, passaggi di slot, audition e compensazione attive).
- Decisioni di controllo (soluzioni ZPBA, smoothing, coefficienti, crossfade, cambi di fase) ai passi di controllo su un
  contatore globale di campioni: l'uscita non dipende da come l'host divide i blocchi (test bit per bit).
- **Thread di servizio** (uno per istanza, priorità bassa): progetta le risposte a fase lineare, fa girare il rilevatore
  di risonanze e il problem finder e accumula le catture del Match EQ. Attende 50 ms quando nessun lavoro è possibile
  (fase minima, analisi spente) e 10 ms altrimenti (era sempre 4 ms). Un thread separato analizza un file di riferimento.
  I thread si fermano senza timeout: uno `stopThread` con timeout uccide il thread (TerminateThread su Windows), che può
  lasciare un lock tenuto per sempre; era la causa dei blocchi intermittenti dei test su una macchina carica. Passaggio delle risposte senza lock: l'audio offre uno slot fermo (atomico), il
  servizio lo scrive e lo pubblica (atomico, release/acquire), l'audio lo abilita, aspetta il primo blocco valido e
  dissolve; lo slot in scrittura non viene mai calcolato. Il servizio usa un proprio `GraphicSolver` e una propria FFT di
  caricamento (`RealFft` non è rientrante). Un mutex serializza il servizio con `prepareToPlay` e con il rendering
  offline, dove è il thread dell'host a progettare prima di ogni blocco (`isNonRealtime()`): il thread audio in tempo
  reale non prende mai quel mutex.
- La latenza è riportata all'host dal message thread (timer a 10 Hz che la calcola dai parametri) e in `prepareToPlay` /
  `setStateInformation`.
- Meter e loudness pubblicati con atomici; dati per analizzatore e analisi tramite ring SPSC wait-free che scartano
  invece di sovrascrivere.
- Sample rate supportate e testate: 44.1, 48, 88.2, 96, 176.4, 192 kHz.
## 5. Analizzatore di spettro e analisi

`dsp::SpectrumAnalyzer` gira sul thread della GUI con i campioni ricevuti dai ring: FFT di Hann (1024–32768 punti),
hop N/4, normalizzazione a 0 dB per una sinusoide a fondo scala centrata su un bin, media esponenziale in potenza,
traccia di picco con caduta fissa, smoothing a frazioni d'ottava (media di potenza dei bin nella banda, interpolazione
dove la banda è più stretta di un bin), tilt di visualizzazione (0, 3 o 4.5 dB/ottava). L'analizzatore mostra il
segnale e non partecipa al calcolo della risposta del filtro.

Il rilevatore di risonanze e il problem finder (MATHEMATICAL_MODEL.md §9.4–9.5) ricevono il segnale d'ingresso (mono,
prima dell'equalizzatore) da un ring dedicato, solo quando sono accesi, e girano sul thread di servizio; la GUI ne legge
i risultati due volte al secondo sotto un mutex che il thread audio non usa.

## 6. Interfaccia

Stessa identità visiva di ZYGOTE COMP (tema grafite, manopole lavorate, Segoe UI, un colore per ruolo):

- intestazione: titolo, barra preset (precedente/successivo, menu per categoria, preferiti, salva, rinomina, duplica,
  elimina, informazioni sul preset), undo/redo, bypass;
- riga modi: CLASSIC / PRECISION / MUSICAL, layout 10 / 15 / 31 (il cambio porta la curva nel nuovo layout campionando la
  curva target), modo stereo, visibilità di spettri pre/post, curve di banda e differenza, range verticale, impostazioni
  dell'analizzatore;
- riga di elaborazione: fase minima / lineare e qualità, compensazione del guadagno (OFF / CURVE / PROGRAM, RMS o
  Loudness) con il valore applicato, slot A / B / C con copia e MATCH (ogni curva ascoltata alla loudness dell'ingresso);
- display della risposta (asse log 20 Hz–20 kHz, asse del guadagno calibrato, scala dBFS dello spettro a destra): curva
  reale (con le bande adattive come stanno agendo), target tratteggiato, curve delle bande, differenza target − risultato,
  marcatori trascinabili, curve e rombi delle bande adattive, triangoli dei candidati di risonanza, regioni dei problemi,
  banda in ascolto; Alt + trascinamento ascolta una regione dell'ingresso;
- area inferiore in tre pagine: GRAPHIC (fader di banda: selezione multipla con Ctrl-click, movimento di gruppo, doppio
  clic a 0 dB, tasti freccia, menu reset / inverti / dimezza / appiattisci), ADAPTIVE (quattro colonne con guadagno e
  livello del rivelatore dal vivo), ANALYSIS (candidati di risonanza con i sotto-punteggi, problemi con spiegazione e
  suggerimento; ascolto di ogni riga, risonanza → banda adattiva, problema → mossa di partenza sui fader, tutto annullabile);
- pannello laterale: meter IN/OUT (picco con hold, RMS), loudness BS.1770 momentary / short-term / integrated di ingresso
  e uscita con reset, Input, Output, Scale, Width, passa-alto/basso;
- barra di stato: rapporto di stabilità della curva, latenza, sample rate.

Ogni curva del display è calcolata dall'editor con lo stesso `makeDesign()` del percorso audio
(`MATHEMATICAL_MODEL.md` §4). Accessibilità: titoli e descrizioni dei controlli, focus da tastiera, tooltip, contrasto
del testo ≥ 7:1 sui pannelli, finestra ridimensionabile (1100×720 … 2400×1500, predefinita 1280×860).

## 7. Preset

File JSON versionati (`zygote-eq-preset`, schema 1) descritti in `PRESET_DESIGN.md`; i preset di fabbrica sono
incorporati nel binario, quelli utente in `Documenti\ZYGOTE EQ\Presets\User`.

## 8. Licenze

ZYGOTE EQ è rilasciato sotto **AGPL-3.0**: JUCE 9 è disponibile con licenza AGPLv3 o commerciale, e la distribuzione
open source di un plugin basato su JUCE richiede l'opzione AGPLv3 (stessa scelta di ZYGOTE COMP). VST3 SDK 3.8.0 (MIT,
incluso in JUCE), Catch2 (BSL-1.0, solo test), NumPy/SciPy/Matplotlib (solo strumenti di sviluppo). Elenco completo in
`THIRD_PARTY_NOTICES.md`.

## 9. Moduli aggiunti nella 0.5.0

- `DSP/Core/SimdDot`, `SvfBlock`: prodotto scalare, multiply-accumulate complesso e cascata di sezioni SVF "a onda" in
  AVX2 con gemelli SSE2/scalari che danno gli stessi bit; la scelta avviene al prepare (CPUID/XGETBV).
- `DSP/Dynamics/DynamicFaders`, `DynamicKernel`: fader dinamici (banco di rivelatori e passa-banda in parallelo, struttura
  di array per quattro bande per registro).
- `EqProcessor`: catene "layer" per le posizioni stereo per fader (fase minima), percorso stazionario senza rami.
- `PhaseEngine/LinearPhaseEngine`: sistema 2×2 con due convoluzioni incrociate, progetto corretto ai centri,
  pubblicazione della risposta reale per il display.
- `DSP/Metering/TruePeakMeter`: picco vero sovracampionato 4×.
- `PluginProcessor/MaskingRegistry`: registro di processo per gli spettri delle istanze (masking); MIDI learn (FIFO
  lock-free dal thread audio al thread dei messaggi); il lavoro di sola visualizzazione gira solo con l'editor aperto.
- `UI/DynamicsPanel`, `UI/PresetBrowser`; menu dei parametri (`ParameterMenuHost`) e palette commutabile (`Theme.h`).
- `Tools/CompareBench` (banco e renderer di stimoli), `Tools/ListeningTest` (pagina ABX/MUSHRA).

## 10. Moduli e cambi della 0.6.0

- `DSP/PhaseEngine`: il motore FIR lavora con un *codice di progetto* (qualità + bit "naturale"); `FirDesigner` ha
  `designFromComplexGrid` e `designNaturalCorrected` (griglia complessa, ritardo, correzione ai centri) e
  `magnitudeAt`; `loadMatrixNatural` compone le risposte complesse delle posizioni stereo. `EqDesign` espone
  `analogResponse`, `analogPassResponse`, `naturalMagnitudeDb` e `digitalResponse` (anche per il display).
- `DSP/Character/Saturator`: progetto ellittico dei semibanda polifase (`HalfBandDesign`), `HalfBandUp/Down`, curve,
  sovracampionamento ricorsivo a stadi, dissolvenze di modo; nel `EqProcessor` dopo guadagni e compensazione, prima di
  bypass e ascolto. Clean: lo stadio non gira (bit-esatto) e il percorso veloce a regime resta.
- `EqProcessor`: `setGainCompFollow`, `setSwitchGate` e `phaseTargetReady` per i gruppi surround.
- `PluginProcessor`: `channelGroupsFor` (layout → gruppi), `groupEq` (processori dei gruppi oltre il primo),
  `groupParameters` (`loneChannelParameters` per i canali soli), pesi di loudness per tipo di canale, meter su tutti i
  canali, bus fino a 16 canali.
- `Parameters`: `StableChoiceParameter` (valori normalizzati stabili), parametri `character` e `drive` (versione di
  stato 5, migrazione: Clean).
- `UI`: `ChoiceBox` sugli indici con ordine di visualizzazione; display con fase e ritardo di gruppo, nota musicale;
  editor con riga Character e dimensione dell'interfaccia (`setScaleFactor` × zoom, `ui-settings.json`).
