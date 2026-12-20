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

## 2. Flusso del segnale (fase minima, v0.1.0)

```
ingresso ─► guadagno d'ingresso (smussato 10 ms)
        ─► codifica stereo (Stereo / Mid / Side / Left / Right)
        ─► catena: N bande grafiche (campane matched, ZPBA) ─► passa-alto Butterworth ─► passa-basso Butterworth
             (sezioni SVF trapezoidali; durante un cambio strutturale due catene in crossfade)
        ─► decodifica stereo ─► guadagno d'uscita ─► crossfade di bypass (20 ms) ─► uscita
```

La parte non elaborata (per esempio il Side in modo Mid) passa invariata. Latenza: 0 campioni. Ingressi mono: la catena
elabora sempre il canale unico.

## 3. Modello dei parametri

70 parametri automatizzabili con ID stabili (`Source/Parameters/ParameterLayout.h`): layout, modo di banda, curve
scale, musical width, tre insiemi separati di guadagni (`g10_01…`, `g15_01…`, `g31_01…`), passa-alto e passa-basso
(accensione, frequenza, pendenza), guadagni d'ingresso e d'uscita, modo stereo, bypass. Nel callback audio i valori si
leggono tramite puntatori atomici in cache (`ParameterReader`), senza lock.

Lo stato salvato è l'albero dell'`AudioProcessorValueTreeState` con la proprietà `stateVersion` (1). Undo/redo passano
per l'`UndoManager` dell'APVTS; l'editor apre una nuova transazione quando nessun pulsante del mouse è premuto, così ogni
gesto completo è un passo di undo.

## 4. Contratto real-time

- Nessuna allocazione, lock, I/O o logging in `process()`: buffer e catene preallocati in `prepare()`.
- Decisioni di controllo (soluzioni ZPBA, smoothing, ricalcolo coefficienti, crossfade) ai passi di controllo su un
  contatore globale di campioni: l'uscita non dipende da come l'host divide i blocchi.
- Meter pubblicati con atomici (massimi accumulati con compare-exchange, letti e azzerati dalla GUI).
- Dati per l'analizzatore tramite due ring SPSC wait-free (pre e post, mono), che scartano invece di sovrascrivere.
- Sample rate supportate e testate: 44.1, 48, 88.2, 96, 176.4, 192 kHz.

## 5. Analizzatore di spettro

`dsp::SpectrumAnalyzer` gira sul thread della GUI con i campioni ricevuti dai ring: FFT di Hann (1024–32768 punti),
hop N/4, normalizzazione a 0 dB per una sinusoide a fondo scala centrata su un bin, media esponenziale in potenza,
traccia di picco con caduta fissa, smoothing a frazioni d'ottava (media di potenza dei bin nella banda, interpolazione
dove la banda è più stretta di un bin), tilt di visualizzazione (0, 3 o 4.5 dB/ottava). L'analizzatore mostra il
segnale e non partecipa al calcolo della risposta del filtro.

## 6. Interfaccia

Stessa identità visiva di ZYGOTE COMP (tema grafite, manopole lavorate, Segoe UI, un colore per ruolo):

- intestazione: titolo, barra preset (precedente/successivo, menu per categoria, preferiti, salva, rinomina, duplica,
  elimina, informazioni sul preset), undo/redo, bypass;
- riga modi: CLASSIC / PRECISION / MUSICAL, layout 10 / 15 / 31 (il cambio porta la curva nel nuovo layout campionando la
  curva target), modo stereo, visibilità di spettri pre/post, curve di banda e differenza, range verticale, impostazioni
  dell'analizzatore;
- display della risposta (asse log 20 Hz–20 kHz, asse del guadagno calibrato, scala dBFS dello spettro a destra): curva
  reale, target tratteggiato, curve delle bande, differenza target − risultato, marcatori trascinabili;
- fader di banda: selezione multipla (Ctrl-click), movimento di gruppo con lo stesso offset, doppio clic a 0 dB, tasti
  freccia, menu (reset, inverti, dimezza, appiattisci la selezione);
- pannello laterale: meter IN/OUT (picco con hold, RMS), Input, Output, Scale, Width, passa-alto/basso;
- barra di stato: rapporto di stabilità della curva, latenza, sample rate.

Ogni curva del display è calcolata dall'editor con lo stesso `makeDesign()` del percorso audio
(`MATHEMATICAL_MODEL.md` §4). Accessibilità: titoli e descrizioni dei controlli, focus da tastiera, tooltip, contrasto
del testo ≥ 7:1 sui pannelli, finestra ridimensionabile (1000×660 … 2400×1500).

## 7. Preset

File JSON versionati (`zygote-eq-preset`, schema 1) descritti in `PRESET_DESIGN.md`; i preset di fabbrica sono
incorporati nel binario, quelli utente in `Documenti\ZYGOTE EQ\Presets\User`.

## 8. Licenze

ZYGOTE EQ è rilasciato sotto **AGPL-3.0**: JUCE 9 è disponibile con licenza AGPLv3 o commerciale, e la distribuzione
open source di un plugin basato su JUCE richiede l'opzione AGPLv3 (stessa scelta di ZYGOTE COMP). VST3 SDK 3.8.0 (MIT,
incluso in JUCE), Catch2 (BSL-1.0, solo test), NumPy/SciPy/Matplotlib (solo strumenti di sviluppo). Elenco completo in
`THIRD_PARTY_NOTICES.md`.
