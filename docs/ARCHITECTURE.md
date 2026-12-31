# Architettura di ZYGOTE EQ

Versione 0.8.0. Il progetto dell'interfaccia è in `GRAPH_EQ.md`, la dinamica in `DYNAMIC_EQ.md`, i consigli in `ADVICE.md`; qui c'è
come sono divise le parti, chi gira su quale thread e che cosa è garantito.

## 1. Visione d'insieme

```
Source/DSP/        libreria C++20 senza JUCE: tutto il segnale (zygote_eq_dsp)
Source/Parameters/ parametri, lettura senza lock, modifiche delle bande, vecchie sessioni, testo dei valori
Source/Presets/    preset (schema 2, lettura dello schema 1)
Source/PluginProcessor/  adattatore JUCE: audio, stato, misuratori, thread di servizio, masking, consigli
Source/Render/     triangoli, caratteri, scheda video, disegno col processore
Source/UI/         grafico (scena, gesti, finestra), barre, browser dei preset
Source/PluginEditor/     mette insieme grafico, barre e menu
Tests/             unità (DSP), integrazione (plug-in, gesti, immagine), host VST3 vero
Tools/             render, CPU, fotografie dell'editor, prova in un host, banco comparativo, prove d'ascolto
Research/          prototipi e validazione indipendente in Python
```

La libreria DSP non conosce interfaccia né parametri dell'host: riceve un `EqParameters` (32 bande libere e poche scelte
globali) e lo elabora. Plug-in, strumenti e test collegano la stessa libreria.

## 2. Flusso del segnale

```
ingresso → guadagno d'ingresso → curva statica → bande dinamiche → compensazione → guadagno d'uscita
         → character → bypass (asciutto allineato alla latenza) → ascolto → dissolvenza dei cambi di latenza → uscita
```

- **Curva statica**: in latenza zero una cascata di sezioni SVF; in fase lineare e naturale un FIR della stessa curva a
  convoluzione partizionata. Le bande girano per stadi, uguali in ogni fase: Stereo, Left, Right, Mid, Side.
- **Bande dinamiche**: dopo la curva statica, in ogni fase, un secondo filtro della stessa forma il cui guadagno si muove
  (`DynamicBands`), o una fila di campane strette per le bande spettrali (`SpectralBands`). Rivelatori sull'ingresso o sulla
  side-chain, in anticipo quando il suono è comunque in ritardo. Le bande salvate con la 0.7.0 usano `BandDynamics`.
- **Surround**: un bus fino a 16 canali si divide in coppie e canali soli, ognuno con il suo `EqProcessor` e le stesse
  bande.

`EqDesign` è l'unica fonte di verità: da lì prendono i coefficienti l'audio, il grafico, i progettisti dei FIR, la
compensazione e i test.

## 3. Parametri

747: 11 globali e 23 per ognuna delle 32 bande (`b01_used`, `b01_on`, `b01_freq`, `b01_gain`, `b01_q`, `b01_shape`, `b01_slope`,
`b01_place`, `b01_range`, `b01_detect`, `b01_thresh`, `b01_attack`, `b01_release`, `b01_side` e, dalla 0.8.0, `_classic`, `_auto`, `_speed`,
`_ratio`, `_offset`, `_free`, `_dlow`, `_dhigh`, `_spectral`).
Gli identificatori non cambiano mai: gli host salvano l'automazione per ID. I parametri nuovi stanno dopo i vecchi. Fase e
lunghezza del FIR tengono i valori normalizzati che avevano (`StableChoiceParameter`).

- `ParameterReader` legge tutto da puntatori atomici, da qualunque thread.
- `BandModel` (thread dei messaggi) scrive le bande come modifiche visibili all'host, con gesti completi; `closeUndoStep`
  chiude un passo di annullamento con il suo nome.
- Lo stato ha versione 7. Le bande dinamiche di uno stato 6 tengono il motore di allora. Le versioni 1–5 (equalizzatore grafico)
  passano da `LegacyState` e `dsp::legacy::importBands`.
- Preset e curve A/B/C non toccano le scelte di sessione: bypass, fase, lunghezza del FIR, compensazione.

## 4. Thread e contratto real-time

| thread | fa | non fa |
|---|---|---|
| audio | `processBlock`: legge i parametri, elabora, pubblica misuratori (atomici) e campioni (anelli SPSC) | allocazioni, lock, I/O, progetto di FIR |
| servizio | progetta i FIR e ne misura la risposta, spettro per il masking, catture del match, ricorda gli ultimi 20 s per i consigli | – |
| consigli (solo quando si chiedono, o con *Assist*) | analisi, prove attraverso l'equalizzatore, firme dai file; uno più al massimo tre aiutanti | toccare parametri o audio |
| messaggi | gesti, preset, menu, stato, annulla | – |
| disegno (OpenGL, uno per processo) | legge parametri e misuratori, analizza lo spettro, disegna | non prende il lock dei messaggi, se non per ridipingere barre e campi |

L'uscita non dipende da come l'host divide il flusso in blocchi: le decisioni stanno su un contatore globale di campioni
ogni 32. In un render offline l'host progetta i FIR prima di ogni blocco: il risultato non dipende dai tempi dei thread.

## 5. Movimento dei filtri

Frequenza (log), guadagno (dB) e Q (log) di ogni banda seguono il bersaglio con un polo da 20 ms valutato ogni 32 campioni;
i coefficienti si ricalcolano a ogni passo e scorrono in linea retta sui 32 campioni in mezzo. Una banda che nasce, sparisce
o cambia forma, pendenza o posizione costruisce una seconda catena, la porta a regime sugli ultimi 2048 campioni e ci passa
in 30 ms. Dettagli e perché resta stabile: `FILTER_DESIGN.md` §5.

## 6. Interfaccia

`GraphInteraction` (gesti) produce un `GraphState`; `GraphView` lo pubblica sotto un lock breve; `GraphScene` lo legge sul
thread di disegno insieme ai parametri e costruisce tre elenchi di triangoli (`Frame`); `GlRenderer` o `SoftwareRenderer` li
dipingono. Le poche componenti normali di JUCE (barre, campo di testo, browser) sono composte sopra. Tutto in
`GRAPH_EQ.md`.

Preferenze comuni a tutte le istanze (palette, grandezza, analizzatore, finestra) in `ui-settings.json`, accanto ai preset
dell'utente.

## 7. Misuratori e analisi

Picchi d'ingresso e d'uscita (massimo dall'ultima lettura), picco vero sovracampionato, loudness BS.1770 momentanea, breve e
integrata; per ogni banda dinamica guadagno, livello del rivelatore e soglia del momento. Analizzatori e picco vero lavorano
solo con l'editor aperto. Per la banda spettrale scelta anche il livello e la soglia di ogni canale.

**Anteprima.** `setPreview` dà all'audio e al grafico una copia delle bande al posto dei parametri (`heardParameters`): i consigli si
sentono e si vedono senza essere scritti. Il thread audio la prende con un tentativo di lock e, se non riesce, tiene quella del
blocco prima. Stato salvato, automazione e annulla vedono solo i parametri.

## 8. Match

Riferimento da file, side-chain o ingresso; sorgente dall'**uscita**, così un secondo passaggio parte da ciò che le bande già
fanno. La curva (`SpectrumMatcher`) diventa bande con `fitCurve`: al più otto, un passo di annullamento.

## 9. Formati e licenze

VST3 e Standalone per Windows x64, runtime statico, preset di fabbrica dentro il binario. JUCE è usato con l'opzione
AGPLv3; ZYGOTE EQ è AGPL-3.0. Dipendenze in `THIRD_PARTY_NOTICES.md`.
