# Roadmap di sviluppo

| milestone | contenuto | stato |
|---|---|---|
| M1 Ricerca e architettura | 4 filoni di ricerca paralleli, report di sintesi, definizione di ZPBA, prototipo Python | completata (report in `docs/RESEARCH.md`) |
| M2 DSP core | FFT, biquad, campane matched, Butterworth, SVF, smoothing, mono/stereo, processore, test | completata |
| M3 ZPBA | solver Precision, Classic e Musical, curva target, validazione indipendente, confronto con la somma classica | completata (modo Perceptual e motore di stabilità esteso nella 0.4.0) |
| M4 VST3 | parametri, automazione, stato, undo/redo, test d'host VST3 | completata |
| M5 GUI | display della risposta, fader, analizzatore, preset browser, meter, barra di stato | completata (prima versione) |
| — | **v0.1.0** | rilascio |
| M6 Funzioni avanzate | Phase Engine (fase lineare, fase mista dopo verifica brevettuale), Adaptive Spectral EQ, Resonance Detection, Spectral Problem Finder, Spectral Audition, A/B/C con allineamento di loudness, Intelligent Gain Compensation, loudness BS.1770 | completata nella 0.2.0 (percorso del rilevatore sull'inviluppo dei parziali nella 0.3.0), tranne la fase mista (nella libreria, non offerta: brevetti) |
| M7 Preset | libreria di ≥ 150 preset verificati attraverso il DSP | completata: 165 preset in 8 categorie (`PRESET_DESIGN.md` §4), test `[factory]` |
| — | **v0.2.0** | rilascio |
| M8 Validazione finale | THD/IMD, test d'ascolto, prove in DAW, pluginval (download da approvare), documentazione completa | parte automatica completata nella 0.3.0 (THD+N, caos, blocchi, sample rate, host VST3, rilevatore su melodia pulita); test d'ascolto, prove in DAW e validatori da eseguire con l'utente (`LISTENING_TESTS.md`) |
| — | **v0.3.0** | rilascio |
| M9 Miglioramenti | Match EQ, preset adattivi, percorso stereo e sidechain per banda, ascolto di banda e delta, disegno a mano libera, morph A/B/C, controllo di stabilità e margine, modo Perceptual, passa-banda matched per le bande adattive, qualità Ultra, SIMD, thread di servizio paziente, fase lineare senza latenza di blocco | completata nella 0.4.0 |
| — | **v0.4.0** | rilascio |
| M10 Confronto e perfezionamento | banco comparativo e kit d'ascolto, baseline bit-esatte, CPU (kernel AVX2 a onda, costo fisso), fader dinamici, posizione stereo per fader, rivelatore Focused e LEARN, FIR lineare corretto ai centri con risposta reale, true peak e headroom con la cresta, analizzatore (freeze, snapshot, sidechain, azioni sul picco), masking tra istanze, MIDI learn, browser dei preset, cronologia di undo, palette per daltonici, accessibilità, fuzzing | completata nella 0.5.0; non incluse in attesa di verifica legale: fase mista, multirate, partizioni non uniformi |
| — | **v0.5.0** | rilascio |
| M11 Latenza, formati e colore | fase naturale (FIR del prototipo analogico, 64 campioni), qualità lineari corte (fino a 256 campioni), parametri con valori normalizzati stabili, surround fino a 9.1.6 (gruppi di canali, livelli collegati, una latenza, loudness surround), modi Character con sovracampionamento IIR ellittico senza latenza, viste di fase e ritardo di gruppo, dimensione dell'interfaccia, nota musicale, loudness SSE2 | completata nella 0.6.0; ancora fuori: fase mista, multirate e partizioni non uniformi (brevetti), macOS e AAX (servono un Mac e gli strumenti di firma Avid), prove d'ascolto e in DAW con persone |
| — | **v0.6.0** | rilascio |
| M12 Intelligenza artificiale | studio su dove una rete aiuterebbe davvero (`AI_STUDY.md`): fader su una sola sorgente a latenza zero, lettura del colore di una registrazione con la sua incertezza, fader dinamici che conoscono il livello atteso, assistente che prova le impostazioni sulla registrazione dell'utente | solo studio: niente implementato, niente misurato, niente addestrato. Prossimo passo, con il sì del proprietario: la Fase 0 (misure senza reti). Il difetto trovato durante lo studio è corretto nella 0.7.0 |
| M13 L'equalizzatore sul grafico | via fader, manopole e pagine: solo il grafico, tutto col mouse, disegnato dalla scheda video alla frequenza del monitor; 32 bande libere, dieci forme, 6–96 dB per ottava, posizione stereo e parte dinamica per banda; sezioni digitali adattate al modulo analogico ed esatte alla frequenza della banda; curva disegnata = suono con prove su tutto il plug-in; bande dinamiche in serie (corretto il difetto dei fader dinamici vicini); preset riscritti; vecchie sessioni e preset importati | completata nella 0.7.0 (`GRAPH_EQ.md`) |
| — | **v0.7.0** | rilascio |
| M14 Dinamica e consigli | motore dinamico nuovo (segnale analitico, livello atteso, tempi automatici, rapporto, anticipo, regione ascoltata), bande spettrali a latenza zero, zona sul grafico; Advisor, Signature e Duel senza reti; tornati sul grafico guadagno d'ingresso, zone coperte da un'altra istanza e limiti del match; preset dinamici riscritti, dieci spettrali | completata nella 0.8.0 (`DYNAMIC_EQ.md`, `ADVICE.md`) |
| — | **v0.8.0** | rilascio |

Punti aperti trasversali: verifica di freedom-to-operate (non un parere legale; rivendicazioni e scadenze non lette)
su US 7,266,205 (precedente commerciale della compensazione dell'interazione), US 11889280, US 12114137 e US 5572443
(fase minima/lineare) e US 6,625,629 (partizionamento della convoluzione), prima delle relative funzioni.
