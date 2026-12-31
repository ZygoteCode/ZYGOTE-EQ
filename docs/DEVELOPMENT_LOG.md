# Development log — ZYGOTE EQ

Registro cronologico delle decisioni tecniche, con le misure che le motivano (regola: nessun risultato non misurato).
Le cifre riportate provengono dagli script indicati, eseguibili con `.venv\Scripts\python.exe -I <script>`.

## 2026-12-20 — Avvio

- Progetto separato da ZYGOTE COMP (stesso toolchain: JUCE 9.0.7, Catch2 3.16.1, CMake/Ninja/MSVC; stessa identità
  grafica). Repository pubblico AGPL-3.0 `ZygoteCode/ZYGOTE-EQ` (vincolo di licenza JUCE, come per COMP).
- Fondamenta DSP verificate da test: FFT radix-2 interna (nessuna dipendenza), biquad TDF-II in double, progetti del
  Cookbook con validazione degli ingressi, layout 10/15/31 bande su centri base-10 IEC 61260-1 con etichette ISO 266.
  Un test (Q per 1/3 di ottava) falliva per una costante attesa sbagliata nel test stesso (4.31809 invece di 4.318473);
  corretto il test, non il codice.
- Ricerca tecnica avviata con 4 agenti paralleli (note in `docs/research/research_notes/Ricerca tecnica ZYGOTE EQ/`).

## 2026-12-20 — Prototipo ZPBA (M1/M3, Python)

Script in `Research/Python/zeq/`. Layout 31/15/10 bande, test: singola banda, tutte ±12, zigzag ±12, coppia, gradino,
tilt, "smile", curve casuali lisce e ruvide.

1. **Somma classica** (campane a Q costante, guadagno = slider): errore massimo ai centri, 31 bande, banda nominale
   1/3 ott, 48 kHz: 2.7 dB (singola +12), 9.0 dB (tutte +12), 5.1 dB (tilt ±9) — `zpba_prototype.py`. È il problema
   che ZPBA deve risolvere.
2. **Primo solver** (griglia densa 1/24 ott, Jacobiano fisso, campane bilineari): errori fino a 7.6 dB. Il Gauss-Newton
   con Jacobiano esatto converge allo stesso errore (`zpba_convergence.py`), quindi il limite non è la convergenza.
   `zpba_where.py`: l'errore massimo sta a 15.8–19.9 kHz a 48 kHz e scende a 0.75 dB a 96 kHz → causa: il cramping
   della trasformata bilineare vicino a Nyquist.
3. **Campana "matched"** (poli per mappatura z = exp(sT) dei poli analogici come in M. Vicanek 2016; numeratore scelto
   per avere il modulo analogico esatto a DC, f0 e Nyquist — variante: la campana di Vicanek impone invece il massimo a
   f0 e lascia libero il guadagno a Nyquist) — `matched_bell.py`. Errore massimo rispetto al
   prototipo analogico a 48 kHz: 1 kHz 0.002 dB (bilineare 0.018), 8 kHz 0.16 dB (1.20), 15.8 kHz Q 4.3 0.47 dB
   (4.74), 20 kHz Q 2.9 1.28 dB (8.31). Un caso falliva (taglio stretto a 20 kHz, 44.1 kHz: numeratore non
   realizzabile). Correzione: i tagli si ottengono invertendo il boost di pari ampiezza (H_cut = 1/H_boost, esatto
   anche nel prototipo analogico). Su griglia 6 frequenze di campionamento × 61 frequenze × 9 Q × 8 guadagni: nessun
   filtro instabile; caso peggiore 4.0 dB per una campana larghissima (Q 0.5, ±24 dB) centrata a 20 kHz a 44.1 kHz.
4. **Punti di soluzione** (`zpba_variants.py`, metriche: errore ai centri, overshoot tra centri adiacenti fuori
   dall'intervallo dei due slider, scarto dall'interpolazione PCHIP, guadagno interno massimo). La griglia densa
   costretta a seguire la PCHIP peggiora: su target ruvidi le campane non possono seguire rette tra punti alternati.
   **Soluzione ai soli centri** (sistema quadrato), banda 1.4 × spaziatura, 48 kHz, 31 bande: errore ai centri
   0.01–0.02 dB su tutte le batterie (zigzag incluso), overshoot ≤ 0.72 dB, guadagno interno ≤ 27.1 dB. Larghezze
   1.5/1.6/1.8 × aumentano overshoot (0.83/0.92/1.18 dB) e guadagni interni.
5. **Convergenza** (iterazione con matrice di interazione fissa, ±12 dB, banda 1.4×): errore ai centri dopo 2/4/6/8/12
   iterazioni 0.24/0.08/0.03/0.02/0.01 dB a 48 kHz; a 96 kHz non monotono (0.30/0.12/0.06/0.11/0.14) → in C++ si usa
   Newton con Jacobiano esatto (matrice 31×31 per iterazione). Con range ±24 dB i target ruvidi non sono realizzabili
   (guadagni interni > 36 dB, errori > 14 dB): il range garantito va limitato e il motore di stabilità deve segnalarlo.

Decisioni: campane matched con tagli per inversione; modalità Precision = soluzione ai centri con Newton esatto e
banda 1.4×; misura dell'overshoot come criterio "nessuna sorpresa" tra i centri. Il confronto con la letteratura
(ACGE di Välimäki & Liski 2017, Abel & Berners 2004) va completato quando arrivano le note di ricerca.

## 2026-12-20 — Core C++, plugin, GUI, validazione (M2–M5)

- **Valutazione del modulo**: i primi test della campana matched davano scarti fino a 1.5·10⁻³ dB a 25 Hz. Causa: la
  formula classica |H|² in cos w / cos 2w somma termini O(1) per ottenere valori ~10⁻¹² (cancellazione), non il filtro.
  Passaggio alla forma "phi" (somme prima dei quadrati) e calcolo di 1 + a1 + a2 senza cancellazione nel progetto.
- **SVF**: la ricerca sui filtri segnala che le forme dirette possono crescere sotto commutazione di coefficienti
  stabili (una coppia ×5.2 per passo); il percorso audio usa SVF trapezoidali con una mappatura derivata da qualsiasi
  biquad stabile (identica alla TDF-II entro 10⁻⁹ relativo, limitata sotto commutazione nei test).
- **Solver C++** (Newton, Jacobiano esatto, passo smorzato): errore max ai centri ≤ 0.0047 dB e overshoot ≤ 0.82 dB
  sulla batteria ±12 dB, 31/15/10 bande, 44.1/48/96 kHz; 69 µs per soluzione a 31 bande.
- **Attribuzione corretta**: la campana di Vicanek impone il massimo a f0 (derivata nulla) e lascia libero il guadagno
  a Nyquist; la nostra è una variante con vincolo a Nyquist. Misurato lo spostamento del massimo: fino a 214 cent a
  44.1 kHz (Q 1, 20 kHz), 28 cent a 96 kHz, eccesso di picco ≤ 0.33 dB; documentato in FILTER_DESIGN §2.3.
- **Ricerca completata** (4 note): confronto con la letteratura — ACGE 0.41/0.98 dB, SGE 0.81 dB su 10 000 casi,
  parallelo 0.64–0.66 dB — misurati anche ai punti medi. Precedente commerciale brevettato: Rane Perfect-Q
  (US 7,266,205), stato non verificato. Correzione: Abel & Berners 2004 è un articolo ICMC, non AES.
- **Validazione indipendente** (`validate_cpp.py`): percorso audio = modello Python entro 0.00033 dB su 45
  configurazioni; 300 impostazioni casuali ±12 dB per riga: Precision ai centri ≤ 0.005 dB, ai punti medi ≤ 1.55 dB,
  overshoot ≤ 0.97 dB; Classic ai centri fino a 6.98 dB, Musical fino a 8.66 dB.
- **Centri contro punti medi** (`zpba_midpoints.py`): pesare i punti medi riduce poco il loro errore (1.115 → 0.831 dB
  con peso 1) e alza quello ai centri (0 → 0.584 dB). Scelta: esattezza allo slider, compromesso dichiarato.
- **Plugin e GUI**: 70 parametri, stato versionato, undo/redo; GUI con il tema e il LookAndFeel di ZYGOTE COMP,
  display della risposta calcolato dallo stesso EqDesign dell'audio, fader con selezione multipla, analizzatore interno,
  barra di stato con rapporto di stabilità. Test d'undo: l'APVTS scrive i parametri nell'albero con un timer del
  message thread; nel test si forza il flush con `copyState()`.
- **Bug di test**: un test del crossfade elaborava 24000 campioni a blocchi di 256 scrivendo oltre la fine del buffer
  (heap corruption); corretto il test.
- **CPU** (Ryzen 5 3600, un core): 31 bande Precision stereo 1.45 % a 48 kHz, 3.05 % a 96 kHz; con automazione
  continua 3.29 % / 5.48 %.

## 2026-12-20 — Preset (M7), componenti M6, v0.1.0

- **Preset**: 165 in 8 categorie, scritti come curve fisiche (`factory_presets.py`); nessuno ha fallito i controlli C++.
  Nei modi Musical e Classic le descrizioni riportano la risposta sommata misurata (le bande vicine si sommano fino a
  1.2–2.5×); guadagno d'uscita solo dove il contenuto cambia davvero. Framework: zeri interi e `-0.0` nei JSON
  normalizzati; il test `[factory]` ora richiede almeno 150 preset (prima accettava qualunque numero).
- **Loudness BS.1770-5**: K-weighting dal prototipo analogico di libebur128 (scarto < 10⁻¹² dai coefficienti della
  norma a 48 kHz); casi EBU Tech 3341 1–5, 9 e 12 entro ±0.1 LU.
- **Fase**: convoluzione partizionata uniforme (uguale alla diretta entro 10⁻¹⁰); FIR lineare e misto dal cepstro
  reale (α = 1 coincide con l'IIR a fase minima, energia d'errore relativa < 10⁻⁴).
- **Banda adattiva**: con un inviluppo di 5 ms il rumore rosa faceva scattare −1.7 dB (il rumore in banda stretta
  fluttua come 1/√(B·T)); con la media su 8·Q/f il rosa dà 0 dB e una risonanza −4.11 dB.
- **Compensazione del guadagno**: il banco bilineare a terzi d'ottava legge poco vicino a Nyquist (0.61 dB d'errore in
  modo Program); calibrazione per banda su rumore rosa → 0.040 dB.
- **Rilevatore di risonanze**, iterazioni guidate da un dump diagnostico (test nascosto `[.diag]`):
  1. picchi istantanei con tracking: le fluttuazioni del rumore frammentano le tracce entro 25 cent, nessun
     rilevamento nel rumore rosa → spettro a lungo termine;
  2. la media semplice accumula i parziali della melodia (decadono di 2.9 dB/s, la melodia torna ogni 6 s) e li fa
     sembrare risonanze → maschera dei parziali spiegati, media aggiornata solo fuori maschera;
  3. falsi a 133/212/273 Hz: il setaccio guardava solo i 32 picchi più forti e la nota nuova di una transizione
     restava esclusa; corretto, ma le trame di transizione (parziali troncati) sporcavano ancora la media → evidenza
     solo da trame stabili, con una trama di ritardo;
  4. Q sovrastimato (11.5 contro 8): la larghezza a −3 dB non è la banda ai punti di guadagno medio che definisce il Q
     delle campane e la mediana su ±1/3 d'ottava saliva sulle gonne → larghezza a metà altezza e pavimento ai fianchi;
  5. falsi appena sotto il taglio a 10 kHz della melodia di prova (il fianco alto vuoto abbassava il pavimento) →
     media dei fianchi ma al massimo 3 dB sotto il più alto;
  6. stabilità relativa alla banda (il massimo di una risonanza larga ondeggia entro la sua larghezza).
  Esito sulle prove sintetiche del report: rumore rosa f̂ +0.12 %, Q̂ +18 %, C = 0.86; melodie senza risonanza
  C ≤ 0.52; melodia più rumore attraverso la risonanza 0.65 contro 0.046 del candidato successivo. Limite aperto: una
  risonanza visibile solo attraverso i parziali di materiale tonale pulito non viene rilevata.
- **v0.1.0**: build Release e 47 test superati (DSP, integrazione, 165 preset, host VST3); 53 test nella build M6.

## 2026-12-20 — Funzioni avanzate nel plugin (M6, v0.2.0)

- **Fase lineare, progetto del FIR**: il campionamento in frequenza su griglia N dava 5–8 dB d'errore tra i punti anche a
  16384 tap (aliasing temporale delle bande strette basse). Misurate griglia 2×/4×/8× e rastremature 0/25/50/100 %:
  griglia 2× e Tukey 25 % danno 0.0016 dB (Max) e 0.054 dB (High) sopra 200 Hz sulla batteria ±12 dB, e un centesimo di dB
  su una curva musicale a ogni qualità. Le note di ricerca davano il troncamento semplice come migliore: la misura, con
  una rastrematura parziale, dice il contrario.
- **Fase lineare, architettura**: un convolutore per canale con due slot di risposta e una sola storia d'ingresso, così
  una nuova curva prende il posto della vecchia con una dissolvenza e senza riscaldamento; i modi stereo diventano
  combinazioni esatte di FIR(L), FIR(R) e ingressi ritardati (il FIR è lineare), quindi un cambio di modo stereo non
  richiede un'altra convoluzione. `RealFft` non è rientrante: il caricamento delle risposte ha una FFT propria.
- **Problem finder**: tre correzioni guidate da un dump diagnostico — pesi frazionari dei bin (le bande basse oscillavano di
  ±3 dB), retta di Theil–Sen al posto dei minimi quadrati (il picco stesso sollevava la retta), retta stimata senza la
  regione e poi senza le bande a più di 3 dB (una buca larga due ottave veniva assorbita e generava un falso "brittle").
- **Rilevatore di risonanze**: su un segnale reale (snapshot della pagina ANALYSIS) una sola risonanza dava quattro
  candidati sulla stessa collina; soppressione dei non-massimi entro metà della banda.
- **CPU**: la prima integrazione costava 2.59 % invece di 1.45 % per 31 bande; cause misurate: bande adattive spente
  sempre calcolate (20 filtri per campione), catena IIR calcolata anche in fase lineare, storia del FIR sempre alimentata.
  Ora le bande spente a riposo si saltano (0 dB esatti al rilascio, stati azzerati al risveglio), l'IIR si ferma in fase
  lineare stabile e viene riscaldata prima di tornare a fase minima, la storia si alimenta solo quando la fase lineare è
  richiesta (il passaggio aspetta N + B campioni). Risultato 1.67 %; benchmark con il minimo di tre esecuzioni perché altre
  sessioni caricavano la macchina al 100 %.
- **Errori nei test (non nel DSP)**: due test elaboravano blocchi oltre la fine del buffer (48000 non multiplo di 256 o
  512: heap corruption, lo stesso errore della 0.1.0); un test di compensazione usava un rumore rosa con energia sotto
  20 Hz, fuori dalle bande modellate.
- **GUI**: riga di elaborazione, A/B/C, pagine ADAPTIVE e ANALYSIS, loudness, sovrapposizioni dal vivo sul display;
  verificata con lo strumento di snapshot (le combo troncate del pannello adattivo sono state spostate in una riga propria).

## 2026-12-20 — Validazione finale automatica (M8, v0.3.0)

- **Percorso sull'inviluppo dei parziali** del rilevatore di risonanze: la prova del report che mancava (melodia pulita
  attraverso la risonanza) ora passa (308.7 Hz, Q 7.7, C = 0.80). Primo tentativo con falsi candidati a 1.2–3 kHz su una
  melodia senza risonanza: i lobi laterali della finestra, entro la tolleranza armonica, entravano come parziali a −92 dB
  e abbassavano la retta di riferimento; si usa solo il picco più forte per armonica. Soglie iniziali (20 campioni,
  classi entro 1/12 d'ottava) troppo severe per una melodia di un'ottava, che campiona la risonanza con tre parziali:
  portate a 8 campioni e 1/8 d'ottava (le gonne di una campana Q 8), dichiarate come proposte.
- **THD+N**: −145…−157 dB in entrambe le fasi (pavimento del float); banda adattiva nel ginocchio −109 dB, molto meglio
  della stima a priori (−65 dB) fatta sull'ondulazione del rivelatore.
- **Caos**: il primo giro segnalava allocazioni a tutte le sample rate; erano le asserzioni di Catch2 dentro l'ambito
  contato, non il DSP. Con `-s` e un'asserzione per campione il test produceva milioni di righe XML e restava fermo
  sull'uscita: un'asserzione per blocco, fuori dall'ambito contato.
- **Protocollo** delle prove d'ascolto e in DAW scritto (`LISTENING_TESTS.md`): restano da eseguire con l'utente.

## 2026-12-21 — Miglioramenti della 0.4.0

- **Fase lineare senza latenza di blocco**: testa diretta di 256 tap più partizioni dal tap 256; la latenza scende a N/2.
  Costo misurato circa +0.5 punti di CPU a 48 kHz; il prodotto scalare a due accumulatori costava circa 0.4 punti in più
  di quello a quattro (le somme non aspettano l'una l'altra). Qualità Ultra (32768 tap); progettisti FIR allocati al primo
  uso.
- **SIMD**: catena SVF stereo con SSE2 nello stesso ordine di operazioni del percorso scalare (bit per bit): 1.67 → 1.04 %.
- **Passa-banda delle bande adattive**: tre varianti misurate contro il prototipo analogico; il rivelatore usa quella
  matched in modulo, l'audio quella con fase zero a f0 (poli fissi: la struttura resta stabile sotto modulazione). La
  variante solo-modulo nell'audio sbagliava la campana già a 1 kHz.
- **Percorso stereo per banda**: la prima versione dissolveva l'effetto a zero e lo riportava al cambio di percorso; con la
  banda in azione avrebbe fatto risalire il segnale di 12 dB per 20 ms. Ora si dissolve tra due slot di stati.
- **Blocchi intermittenti dei test**: due test (preset utente, latenza VST3) restavano fermi a CPU quasi zero solo nella
  suite completa e su una macchina carica; da soli passavano in 0.1 s. Causa: `stopThread(2000)` uccide il thread di
  servizio a bassa priorità se non viene schedulato entro 2 s, e TerminateThread può lasciare un lock tenuto per sempre
  (il test successivo si blocca). Ora i thread si fermano senza timeout: 0 blocchi su 8 esecuzioni consecutive dopo, 1 su 3
  prima.
- **Preset adattivi e rivelatore relativo**: la prima stesura dei 24 preset usava il modo relativo con soglie di 3–5 dB; il
  test che li verifica attraverso il DSP mostrava che quasi nessuna banda agiva sul suo bersaglio. Misura del modello: con
  bande laterali fisse a ±1/2 ottava una risonanza di +12 dB leggeva 0.6 dB a Q 0.8 (le laterali si sovrapponevano alla
  banda). Correzione: laterali a max(1/2 ottava, larghezza di banda), adiacenti; anche così la misura di potenza in banda ha
  un contrasto di circa 3.5–4 dB per una risonanza di +12 dB contro ±1.5 dB di oscillazione sul rumore. Quindi: modo
  relativo per risonanze strette (soglia 2 dB), modo assoluto con soglia da regolare per de-esser e controlli larghi, soglia
  predefinita 3 dB. Il test che aveva trovato il problema ora passa per tutte le 24 bande.
- **Perceptual**: criterio di arresto rilassato (miglioramento < 0.01 % o passi < 0.001 dB): da 471 a 235–286 µs per
  soluzione, metriche invariate entro 0.0003 dB. La prima stima nella documentazione ("circa due volte Precision") era
  sbagliata ed è stata sostituita dalla misura.
- **Test con statistica**: il primo test del Match EQ nel plugin confrontava un singolo fader a 40 Hz con 5 s di cattura
  (circa 1.6 bin FFT per banda): fuori di 1.4 dB per rumore statistico. Ora 10 s, media di tre fader bassi e cinque alti,
  confronto con lo shelf vero.

## 2026-12-22 — Versione 0.5.0

Richiesta: migliorare tutto senza la minima regressione, misurarsi con gli equalizzatori installati e portare il plug-in
più vicino possibile al meglio disponibile.

- **Prima le reti di sicurezza**: baseline bit-esatte di 74 scenari DSP e dei 189 preset, monitor di prestazioni con
  taratura. Hanno trovato subito un difetto (un parametro a scala obliqua si spostava di un ulp dopo il ricaricamento
  della sessione) e da lì in poi hanno verificato ogni ottimizzazione: tutte a uscita identica.
- **Banco comparativo**: le prime misure contenevano errori di metodo (un reset che spegneva le campane dei modi
  successivi, il fader da 20 kHz misurato fuori centro, plug-in che applicano i parametri solo con il message loop):
  corretti prima di trarre conclusioni. Dove eravamo peggio: fase lineare High su curve alternate e CPU con molte bande.
- **CPU**: il costo fisso a curva piatta veniva per metà dalla loudness integrata (8001 caselle scandite due volte per
  meter a ogni blocco) e dal lavoro di sola visualizzazione; le 31 sezioni in cascata erano limitate dalla latenza
  (ogni sezione aspetta la precedente): eseguite "a onda", quattro sezioni per registro AVX2 a un campione di distanza.
- **Rivelatore**: cinque varianti misurate su rumore rosa con e senza risonanze; scelta quella a Q doppio con vicine
  distanti almeno un'ottava, e la correzione di potenza in forma chiusa I(Q) al posto di una costante (il primo
  tentativo con +3 dB fissi lasciava ±1.2 dB di scarto tra Q).
- **Fase lineare**: la precisione di High su curve fini era limitata dalla finestra; la correzione iterativa ai centri ha
  prima peggiorato Standard (oscillazione): ora tiene sempre il passo migliore e dimezza il passo quando peggiora, e il
  display mostra la risposta vera.
- **Fuzzing**: ha trovato uno stato danneggiato che portava un NaN fino a un parametro, attraverso il caricamento di
  JUCE prima del ripristino esatto: ora ogni valore caricato è finito e nel range.
- **Brevetti**: una ricerca (non un parere legale) ha portato a non implementare fase mista, multirate e partizioni non
  uniformi prima di una verifica legale.

## 2026-12-22 — Versione 0.6.0

Obiettivo: niente di essenziale mancante, latenza minima, nessuna regressione.

- **Fase naturale.** Il FIR è il prototipo analogico (campane analogiche e Butterworth analogici, modulo e fase)
  campionato su una griglia 2x più fine, ritardato di 64 campioni (dissolvenza a coseno rialzato sulla prima metà del
  ritardo, coda rastremata). Misura del ritardo (test `[.research]` in `FirDesignerTests.cpp`): da 32 a 512 campioni
  l'errore sulle curve normali è sotto 0.003 dB già a 64, quindi 64 (1.33 ms a 48 kHz). Il bersaglio ai centri dei fader
  è il modulo delle bande digitali (le sliders) per i passa-alto/basso analogici: con il bersaglio tutto digitale il
  passa-basso bilineare (che "stringe" vicino a Nyquist) dava 1.66 dB di errore a 48 kHz; dopo, 0.13 dB e 0.07 gradi.
- **Qualità corte** Low / Lower / Lowest (2048 / 1024 / 512 tap). Con la correzione ai centri, sopra 600 / 1200 /
  2500 Hz l'errore resta sotto 0.003 dB.
- **Parametri stabili.** Aggiungere scelte a un parametro a scelta sposta i valori normalizzati, e le automazioni
  registrate dagli host (che li salvano normalizzati) cambierebbero significato. `StableChoiceParameter` tiene le scelte
  vecchie ai loro valori e mette le nuove nei punti liberi della griglia dei passi dell'host: Phase 0 / 1 / 0.5,
  Quality 0, 1/3, 2/3, 1 più 1/6, 1/2, 5/6 (sette scelte: ogni passo dell'host è una scelta diversa). La combo box ora
  lavora sugli indici (l'attaccamento JUCE presuppone passi uniformi).
- **Surround.** Gruppi di canali dal layout (coppie vere, canali soli), un `EqProcessor` per gruppo con le stesse
  impostazioni, regola del canale solo (fa parte del mid), compensazione del guadagno della coppia frontale per tutti,
  cancello di cambio latenza comune. Test 7.1.4: uscite identiche con lo stesso segnale, posizione Side neutra, fase
  lineare allineata; loudness surround +1.49 dB per Ls (peso 1.41), LFE escluso.
- **Character.** Prima versione 8x a 48 kHz: aliasing eccellente ma 3 % di CPU; passata a "almeno 176.4 kHz"
  (4x a 48 kHz): 1 % di CPU, aliasing -144 dB a drive 12 e -86 dB a drive 24 su 7 kHz a -6 dBFS. Il ritardo di gruppo
  dei filtri di sovracampionamento è di 4.3 campioni a 1 kHz (fase "analogica", nessuna latenza dichiarata).
- **Viste di fase e ritardo di gruppo**, dimensione dell'interfaccia (via `setScaleFactor`, moltiplicata per la scala
  dell'host), nota musicale nell'hover, loudness SSE2 identico al bit (test con un terzo canale muto).
- Baseline: 11 scenari nuovi (fase naturale, qualità corte, Character); i 74 della 0.5.0 invariati al bit.

## 2026-12-26 — Studio sull'intelligenza artificiale

Richiesta: capire dove una rete, anche piccola, alzerebbe davvero la qualità, sia su una breve registrazione sia in tempo
reale accanto al DSP. Solo studio e documentazione.

- **Metodo**: sei ricerche in parallelo (prodotti, equalizzazione automatica, sorgenti dentro un mix, preferenze, matematica,
  brevetti), cifre decisive e licenze dei dati ricontrollate sulle pagine originali, formule ricavate a mano, una revisione
  indipendente del testo. Le note grezze su prodotti e brevetti restano fuori dal repository.
- **Risultato** (`AI_STUDY.md`): le reti hanno senso solo dove devono sapere qualcosa che il segnale da solo non dice, cioè di
  chi è l'energia di una banda e come dovrebbe suonare quella voce. Dove una formula basta, niente rete.
- **La revisione indipendente** ha rifatto a mano tutte le formule e ha trovato dodici punti, tutti corretti. I più gravi: una
  misura della Fase 0 che si poteva superare senza separare niente, un limite al rischio che non valeva fader per fader,
  dati con un solo microfono dove ne servono molti, e un metodo del 2011 senza reti che è il vero rivale da battere.
- **Difetto trovato nel plug-in**: i fader dinamici vicini si sommano senza una soluzione comune. Tre fader a −12 dB danno al
  centro circa −27 dB con la polarità capovolta (calcolato dalla formula e dal codice). I test provano una banda alla volta.
  Segnato fra i problemi noti nel CHANGELOG e nel manuale, da correggere.
- **Non fatto**: nessuna implementazione, nessun addestramento, nessuna misura. Il numero che decide il fader per sorgente
  (quanto le sorgenti si coprono nelle bande dei fader) in letteratura non c'è: è la prima misura della Fase 0.

## 2026-12-30 — Solo il grafico (0.7.0)

Richiesta: togliere del tutto fader, manopole e pagine; un solo grafico dinamico, tutto col mouse, alla massima frequenza di
immagini, animato; la curva disegnata uguale al suono, 1:1.

- **Bande libere.** I fader fissi non si possono "trascinare in frequenza": il motore è stato riscritto con 32 bande libere,
  dieci forme, 6–96 dB per ottava, posizione e parte dinamica proprie. Il vecchio motore resta in `Source/DSP/Legacy` solo per
  leggere sessioni e preset.
- **Sezioni digitali.** Prima prova: campana "matched" a tre punti per tutto; con Q bassi in alto sbagliava fino a 4 dB.
  Seconda: minimi quadrati sul modulo analogico; 0.02 dB di mediana, ma il valore alla frequenza della banda era vicino, non
  esatto. Terza, tenuta: gli stessi minimi quadrati con quel valore imposto (moltiplicatore di Lagrange) e un insieme di
  soluzioni vincolate dove quella libera non è realizzabile.
- **Bande dinamiche in serie** invece che in parallelo: due campane uguali di guadagni g e d sono una campana di g + d. Il
  difetto dei fader dinamici vicini sparisce per costruzione.
- **Uno a uno.** Il primo confronto disegno–suono dava 0.25 dB sulle curve strette: non i filtri, ma la linea spezzata tra un
  pixel e l'altro. Punti in più dove la curva piega: sotto 0.05 dB ovunque.
- **Rotellina e punto.** Con Ctrl + rotellina il punto si allontana dal mouse e il passo dopo colpiva il vuoto: il bersaglio
  resta quello finché il mouse sta fermo.
- **Vecchie sessioni.** Le scelte erano salvate come "1.0" e venivano lette come predefinite: un layout a 15 bande si apriva a
  31. Corretto con un test.
- **Costo dell'immagine.** 242 000 triangoli e 6.9 ms con 32 bande in moto; con linee sfoltite, progetto incrementale e
  decibel veloci 62 000 e 3.5 ms. Il ritmo del monitor (200 Hz) costa circa 30 % di un core: con il mouse altrove si disegna
  metà delle immagini, in silenzio nessuna.
- **Uno sbaglio da non ripetere.** Per fotografare la finestra su un desktop nascosto è stata provata una copia di pixel
  (BitBlt): ha restituito un pezzo dello schermo vero. Immagine cancellata subito, codice tolto; da allora le immagini si
  rileggono solo dalla memoria del programma (il proprio framebuffer).
- **Rimasti fuori apposta**: LEARN delle soglie (il rilevamento automatico non ne ha bisogno), avviso di margine (c'è il picco
  vero), modo Perceptual (dipendeva dai centri fissi).

## 2026-12-31 — Dinamica e consigli (0.8.0)

Richiesta: equalizzazione dinamica al livello dei migliori, più ADVISOR, SIGNATURE e DUEL dello studio, che non hanno bisogno di
reti. La curva disegnata resta il suono, 1:1; nessuna regressione.

- **Rivelatore.** Il conflitto di sempre (veloce e sporco, o pulito e lento) viene dall'ondulazione dell'inviluppo a due volte la
  frequenza. Con il segnale analitico non c'è: 2.5 periodi di attacco e mai più di −118 dB di distorsione su un tono fermo, dove il
  motore di prima ne lasciava −59 a 30 Hz.
- **Livello atteso** invece del livello solito: la prima soglia automatica scattava a ogni ritornello. La regressione sul resto del
  suono la porta da 7.1 a 0.6 dB quando tutto si alza di 9.
- **Bande spettrali.** Il primo modo (guadagni uguali alle richieste) dava regioni troppo profonde: le campane si sovrappongono. Poi una
  tabella di sovrapposizione con un solo guadagno: 2 % in meno, che cresceva con la profondità. Ora una riga ogni mezzo dB, le code, e
  tre correzioni: esatto ai canali fino a 30 dB.
- **Lo spettro pendeva.** Disegnando la soglia sullo spettro le due cose non si toccavano dove dovevano: lo spettro era disegnato 3 dB
  per ottava più inclinato di quanto diceva il menu, dalla 0.7.0. Corretto; soglie, zone e altre istanze ora stanno sulla stessa scala.
- **L'Advisor troppo zelante.** Le prime soglie, scelte a tavolino, correggevano registrazioni sane. Misurate su 187 registrazioni vere,
  e con un esame a difetti aggiunti: quasi fermo sul pulito, deciso sul rimbombo e sui ronzii. Alzare quello che "manca" peggiora una
  volta su due: tolto, il gusto lo chiedono Signature e Duel.
- **I rilevatori vecchi** (risonanze, problemi) sono stati messi allo stesso esame e non l'hanno passato: tolti. Assist usa l'orecchio
  nuovo.
- **Thread a priorità bassa** su un computer carico restavano fermi per secondi, anche con un lock in mano: ora priorità normale.
- **Preset.** I de-esser vecchi toglievano 2–3 dB alle S e 1 alle vocali. Il primo giro dei preset spettrali agiva il 100 % del tempo:
  non toglieva risonanze, cambiava il timbro. Rifatti misurando.
- **Tre revisioni indipendenti** (dinamica, consigli, interfaccia) con programmi di misura propri, prima della release: 17, 14 e 23
  difetti, ognuno riprodotto, corretto e chiuso con una prova. I più istruttivi:
  - Il livello atteso era **peggiore del vecchio sugli attacchi dopo una pausa**: le ottave basse arrivano dopo, il resto sembra ancora
    in silenzio e la banda sembra di troppo. Per 40 ms ora vale il livello di solito; e mentre il suono si spegne non si impara.
  - Una banda accesa in mezzo a un suono forte agiva per un attimo su quello che i suoi filtri non avevano ancora scartato (anche nella
    0.7.0, fino a 12 dB). Ora aspetta che il rivelatore abbia dimenticato l'inizio.
  - Shelf e tilt verso l'alto: progetti vicini possono avere sezioni molto diverse, e interpolarne i coefficienti suonava fino a 1 dB
    lontano dalla curva disegnata. Dove è così si progetta il guadagno esatto: 0.01 dB su 180 impostazioni a caso.
  - Un consiglio di −4 dB con la curva al 200 % diventava −8: ora una proposta è un cambiamento del suono, e si traduce in parametri
    alla fine.
  - Il rimedio migliore su sette secondi non è sempre il migliore su venti: una soglia automatica impara. Ora decide la registrazione
    intera.
  - Un duello con risposte a caso proponeva sempre qualcosa: ora la curva trovata deve vincere due volte contro il suono com'è.
  - Una banda che salta di molte ottave (un altro preset) scorreva sopra i bassi e agiva su quelli: ora riparte dov'è arrivata.
- **Una quarta revisione, solo delle correzioni**: 26 cose, dieci portate dalle correzioni stesse. Correggere 54 difetti in un colpo ne
  crea di nuovi, e conviene cercarli apposta:
  - il progetto esatto dei filtri in movimento faceva un clic dove l'adattamento cambia soluzione: ora ci arriva in qualche passo;
  - cercare il rimbombo "come se sopra ci fosse una voce" toglieva una nota di basso tenuta in mono;
  - ascoltare preset nel browser, o confrontare A e B, riempiva la cronologia e buttava fuori i passi propri;
  - cambiando fase o lunghezza del FIR il rivelatore saltava nel tempo e bande ferme agivano per 80 ms (anche nella 0.7.0).
