# Modello matematico di ZYGOTE EQ

Le equazioni implementate in `Source/DSP` (versione 0.7.0), le ragioni delle scelte e i limiti misurati. Ogni cifra rimanda
a un test C++ o a uno script Python riproducibile (`MEASUREMENTS.md`). Convenzioni: guadagni in dB (positivo = aumento),
frequenze in Hz, `fs` frequenza di campionamento, `w = 2π f / fs`.

L'equalizzatore grafico delle versioni 0.1–0.6 (fader, ZPBA sui fader) è nell'appendice A: serve ancora a leggere le vecchie
sessioni.

## 0. Convenzioni numeriche

- Coefficienti, stati e progetto in `double`; i buffer audio restano `float`.
- Il modulo di una sezione `H(z) = (b0 + b1 z⁻¹ + b2 z⁻²) / (1 + a1 z⁻¹ + a2 z⁻²)` si valuta nella forma "phi":

  ```
  |N|² = (b0 + b1 + b2)² φ0 + (b0 − b1 + b2)² φ1 − 4 b0 b2 φ2,    φ1 = sin²(w/2), φ0 = 1 − φ1, φ2 = 4 φ0 φ1
  ```

  (lo stesso per il denominatore con (1, a1, a2)). È identica all'espansione in cos w / cos 2w ma forma le somme prima dei
  quadrati: a 25 Hz l'espansione classica perde circa quattro cifre, la forma phi nessuna.
- Dove servono molti punti (il grafico) i decibel si calcolano con `fastPowerDb`, entro 10⁻⁶ dB dal logaritmo vero (test).

## 1. Una banda

Una banda ha forma, frequenza `f0`, guadagno `G` (dB), `Q`, pendenza `P` (dB/ottava), posizione, e una parte dinamica (§9.1).
Il suo filtro è un **prototipo analogico** `H(s)`, `s = j f / f0`, tradotto in sezioni digitali che lo seguono fino a Nyquist
(`FILTER_DESIGN.md` §2). Ordine `n = P / 12` per campane, notch e passa-banda, `n = P / 6` per le altre forme.

| forma | prototipo | a f0 |
|---|---|---|
| Bell | shelf di Butterworth di ordine n, guadagno G, attraverso `s → Q (s + 1/s)` | G; metà di G (in dB) ai due bordi distanti 1/Q; sommità piatta per n > 1 |
| Low / High Shelf | shelf di Butterworth di ordine n: zeri sul raggio z, poli su 1/z, `z = 10^(G / 40 n)` | G / 2 |
| Low / High Cut | Butterworth di ordine n; Q moltiplica il Q della sola sezione più risonante | 20 log10 Q (−3 dB per Q = 0.707) |
| Notch, Band Pass | prototipi di Butterworth attraverso la stessa trasformazione di banda | −∞; 0 dB |
| Tilt | shelf alto di 2 G abbassato di G | 0 dB; −G sotto, +G sopra |
| Flat Tilt | dieci coppie polo-zero del primo ordine da 5 Hz a 40 kHz | 0 dB; retta di G / 5 dB per ottava |
| All Pass | prima sezione del primo ordine (6 dB/ottava) o P / 12 sezioni uguali del secondo | 0 dB, solo fase |

La definizione di Q è una sola per tutte le pendenze della campana: i bordi stanno a `f0 (√(1 + h²) ± h)`, `h = 1/(2Q)`, e lì la
banda vale esattamente metà guadagno. È quello che mostrano le due maniglie laterali sul grafico. Test "Slopes, edges and
plateaus are what their names say": entro 10⁻⁶ dB per ogni pendenza da 12 a 96 dB per ottava.

## 2. Il punto e la curva

Il punto sul grafico sta alla frequenza della banda e all'altezza che la banda, da sola, ha lì (colonna "a f0"): G per una
campana, G / 2 per uno shelf, 20 log10 Q per un taglio. Trascinarlo inverte questa relazione, quindi il punto resta sotto il
mouse per ogni forma. Test "What is set at the band's frequency is what plays there": in 15 696 impostazioni su 15 720 il
filtro digitale vale in f0 quanto indicato entro 0.001 dB; le 24 eccezioni sono tagli dei bassi e campane ripide a ±30 dB
messi sopra 20 kHz.

## 3. Come si sommano le bande

Le bande sono filtri in serie: in dB si sommano. `Scale` moltiplica prima ogni guadagno e ogni intervallo dinamico (0–200 %).
Tre modelli decidono i guadagni `u_k` che i filtri ricevono davvero:

- **Sum**: `u_k = G_k`. Ogni punto è il suo filtro; due bande vicine si sommano, come in ogni parametrico.
- **Proportional**: come Sum, ma il Q delle campane dipende dal guadagno: `Q' = Q / max(0.75, 2 − min(|G|, 15) / 12)`: larghe
  per i piccoli movimenti, strette per i grandi, come certe console.
- **Exact** (ZPBA, *ZYGOTE Perceptual Band Architecture*): i guadagni di campane e shelf di ogni posizione si risolvono
  perché la curva passi per ogni punto. Con `T_i` l'altezza del punto i:

  ```
  min_u  Σ_i (T_i − R_i(u))² + μ Σ_i (u_i − G_i)²,     R_i(u) = Σ_k 20 log10 |H_k(f_i; u_k)|,    μ = 10⁻³
  ```

  con Gauss–Newton smorzato (jacobiana per differenze di 0.05 dB, al più 8 passi, |u| ≤ 36 dB) sulle risposte analogiche. Il
  termine μ decide i casi impossibili: due punti alla stessa frequenza e altezze diverse non si possono accontentare, e i
  guadagni restano vicini al disegno invece di combattersi. Misurato su 60 impostazioni casuali da 3 a 12 bande ±9 dB: la
  curva passa entro 0.007 dB da ogni punto (test `[zpba]`). Calcolo deterministico, nessuna allocazione, al più ogni 8 ms
  mentre i parametri si muovono.

## 4. Una sola fonte di verità

`makeDesign(parametri, fs)` produce un `EqDesign`: per ogni banda le sezioni analogiche e quelle digitali. Lo leggono

- il percorso audio (le stesse sezioni come SVF, `FILTER_DESIGN.md` §3.2);
- i progettisti dei FIR (modulo e fase analogici, `PHASE_BEHAVIOUR.md` §3);
- la compensazione del guadagno, l'analisi, i preset;
- il grafico, che in latenza zero disegna |H| delle sezioni digitali e nelle fasi FIR la risposta misurata sui tap.

`DesignFollower` riprogetta solo le bande cambiate e dà lo stesso risultato bit per bit (test). Le prove che la curva
disegnata è il suono sono in `GRAPH_EQ.md` §4 e `MEASUREMENTS.md` §1.

## 5. Posizione stereo

Ogni banda agisce su Stereo, Mid, Side, Left o Right. Con M = (L + R) / 2 e S = (L − R) / 2 le bande si raggruppano in stadi,
sempre nello stesso ordine: Stereo, Left, Right, Mid, Side. Nelle fasi FIR gli stadi si compongono in una matrice 2 × 2 per
ogni frequenza, T = S_Side · S_Mid · S_Right · S_Left · S_Stereo, con

```
Stereo = diag(G, G)    Left = diag(G, 1)    Right = diag(1, G)
Mid = ½ [[G+1, G−1], [G−1, G+1]]            Side = ½ [[1+G, 1−G], [1−G, 1+G]]
```

(G la risposta del gruppo a quella frequenza, reale in fase lineare, complessa in fase naturale). I quattro elementi
diventano quattro FIR: due diretti e due incrociati, che girano solo quando servono. Il grafico, quando ci sono bande poste,
disegna la curva di ciò che sente ogni parte: per esempio per il mid le bande Stereo più quelle Mid.

## 6. Risultati e limiti

| misura | risultato |
|---|---|
| suono contro formule indipendenti in Python, 900 impostazioni, 1–6 bande, dove la curva sta sopra −24 dB | mediana 0.0001 dB fino a 5 kHz e ≤ 0.0075 dB sopra; 95 % ≤ 0.043 dB fino a 5 kHz e ≤ 0.39 dB sopra |
| caso peggiore a 44.1 / 48 / 96 kHz | 3.28 / 2.27 / 0.64 dB: tagli dei bassi messi a 15 kHz e oltre |
| curva disegnata contro suono (plug-in intero) | < 0.05 dB dove la curva sta sopra −48 dB, < 0.01 dB alla frequenza di ogni banda |
| Exact, curva ai punti | ≤ 0.007 dB |

Un filtro digitale del secondo ordine non può copiare ogni curva analogica vicino a Nyquist: è l'origine degli scarti sopra
5 kHz a 44.1 e 48 kHz. Riguardano la distanza dal **modello analogico**, non quella dal **disegno**: il grafico mostra il
filtro digitale che suona. Chi vuole anche il modello analogico esatto fino in cima usa la fase naturale o lineare.

## 7. Relazione con lo stato dell'arte

- La compensazione dell'interazione tra bande è ricerca pubblicata: J. S. Abel e D. P. Berners (ICMC 2004); V. Välimäki e
  J. Liski, "Accurate cascade graphic equalizer" (IEEE SPL 2017); J. Liski e V. Välimäki (DAFx-17); J. Rämö, V. Välimäki e
  B. Bank (IEEE/ACM TASLP 2014). Exact porta l'idea su bande libere, di forma e larghezza qualunque, con un termine che
  decide i casi impossibili.
- Progetto delle sezioni: M. Vicanek, "Matched Second Order Digital Filters" (2016), e S. J. Orfanidis (JAES 1997) per il
  guadagno prescritto a Nyquist. Qui il modulo si adatta ai minimi quadrati con il valore a f0 imposto (`FILTER_DESIGN.md`
  §2.4).
- Forma SVF: A. Simper (Cytomic), V. Zavalishin; stabilità con coefficienti variabili: A. Wishnick (DAFx-14).
- Precedente commerciale della compensazione sui grafici: Rane "Perfect-Q" (US 7,266,205); stato legale non verificato.

## 8. Punti aperti

- Verifica di freedom-to-operate (non svolta) sui brevetti elencati in `RESEARCH.md`; per questo fase mista, multirate e
  partizioni non uniformi non sono offerte.
- Prove d'ascolto del modello Proportional e della soglia automatica delle bande dinamiche.
- Taratura delle soglie di risonanze e problemi su un corpus reale etichettato.

## 9. Funzioni che misurano la musica

### 9.1 Bande dinamiche

Una banda dinamica è il suo filtro statico di guadagno G seguito da un secondo filtro **della stessa forma, frequenza e Q**
il cui guadagno d si muove tra 0 e l'intervallo R. Due campane uguali di guadagni G e d danno G + d al centro e metà ai
bordi, come una campana sola di guadagno G + d: la coppia si comporta come una banda il cui guadagno si muove. Poiché ogni
banda è un filtro in serie, due bande dinamiche vicine si sommano in dB come le statiche (prova: `[dynamics]`). Fino alla
0.6.0 le variazioni si sommavano in parallelo e fader vicini andavano molto oltre il dovuto.

**Livello.** Il rivelatore ascolta la parte del segnale su cui la banda agisce: passa-banda (campane), passa-basso o
passa-alto (shelf), tutto il segnale (tilt); sull'ingresso o sulla side-chain, sulla propria posizione (per Stereo la
potenza media dei due canali). Inviluppo di potenza a un polo su 8 Q / f secondi (5–500 ms). Livello L: 0 dB = un seno a
fondo scala dentro la banda.

| rilevamento | grandezza confrontata con la soglia T |
|---|---|
| Auto | L meno il livello della stessa banda sugli ultimi 3 s; T = 2.5 dB |
| Relative | L meno la media di due bande ai lati; T scelto, −24…24 dB |
| Fixed | L in dBFS; T scelto |

*Relative*: il passa-banda centrale ha Q doppio (2 Q), i fianchi stanno a `f · 2^(±s)`, `s = max(1, 2 BW)` ottave, BW larghezza a
−3 dB. Un passa-banda a Q costante lascia passare sul rumore rosa la potenza
`I(Q) = 2 atan(√(4Q² − 1)) / √(4Q² − 1)`, quindi si aggiunge `10 log10(I(Q) / I(2Q))` e il rumore rosa legge 0 dB: la soglia
non dipende dal livello d'ingresso. Una risonanza di +12 dB con il Q della banda legge +7.4…+8.9 dB. Una soglia negativa
fa agire la banda sempre tranne quando manca (per i rinforzi). Le forme diverse dalla campana si comportano come Auto.

**Guadagno.** `d = R · clamp((L − T) / 6 dB, 0, 1)`; attacco mentre cresce, rilascio mentre torna, in dB, mai più veloce della
costante di tempo del filtro (`Q / (π f)`). Il silenzio non fa mai agire una banda; una banda tornata a riposo è un passaggio
esatto, bit per bit.

**Filtro in movimento.** Controllo ogni 32 campioni. Il filtro di un guadagno viene da una tabella di 17 progetti tra 0 e R,
interpolata; i coefficienti scorrono in linea retta sui 32 campioni. Entrambe le interpolazioni restano stabili: lo stato
della SVF trapezoidale è affine nei suoi coefficienti e non espansivo in ogni progetto, quindi anche tra due progetti.

### 9.2 Compensazione del guadagno

Prevede la variazione di livello della curva corrente su uno spettro e restituisce il guadagno opposto, così che A/B e
bypass non siano falsati dal volume:

    ΔL = 10·log10( Σ_b w_b |H_b|² / Σ_b w_b ),   compensazione = −ΔL

sulle 31 bande a terzi d'ottava 20 Hz–20 kHz, con |H_b|² mediato su 8 punti per banda dalla risposta esatta
dell'EqDesign. Pesi: modo **Curve** w_b = W_b·S_b con S_b potenza di banda di uno spettro di riferimento a densità
f^−1.5 (circa −4.5 dB/ottava) con passa-alto del secondo ordine a 60 Hz; modo **Program** w_b = W_b·P_b con P_b potenza
a lungo termine dell'*ingresso* in banda b (banco di filtri a terzi d'ottava, media su 5 s, congelata sotto −70 dBFS,
bande calibrate su rumore rosa): misura il programma reale ma solo dal lato ingresso, quindi senza anello di
retroazione. W_b è la risposta di potenza del K-weighting al centro di banda (orientamento alla loudness) oppure 1
(RMS). Il risultato dipende solo dal progetto, dalle impostazioni e dalla storia dell'ingresso.

### 9.3 Loudness ITU-R BS.1770-5

K-weighting a due stadi calcolato a ogni frequenza di campionamento dal prototipo analogico usato da libebur128
(shelf f0 = 1681.974 Hz, G = 3.9998 dB, Q = 0.70718; passa-alto RLB f0 = 38.135 Hz, Q = 0.50033), che riproduce i
coefficienti a 48 kHz stampati nella norma. Blocco: L = −0.691 + 10·log10(Σ_i G_i z_i), G = 1 per sinistro e destro.
Sotto-blocchi da 100 ms alimentano momentary (400 ms), short-term (3 s) e integrated (blocchi da 400 ms ogni 100 ms,
gate assoluto −70 LUFS, gate relativo −10 LU, esatto tramite un istogramma a 0.01 LU delle energie dei blocchi).

### 9.4 Rilevatore di risonanze

Gira fuori dal thread audio sul flusso dell'analizzatore e produce candidati con una confidenza i cui sotto-punteggi
sono tutti mostrabili all'utente. Principio: **un picco spettrale non è di per sé un problema**; i parziali di una
melodia si muovono con le note e sono spiegati da una serie armonica, una risonanza resta ferma.

1. **Fronte**: finestra Blackman-Harris a 4 termini (−92 dB), N ≈ fs/5.9 Hz (8192 a 44.1/48 kHz), zero-padding 2×,
   hop N/4.
2. **Modello armonico per trama**: i picchi dello spettro istantaneo (≥ 6 dB sopra la mediana su ±1/2 ottava dei
   livelli a 1/24 d'ottava) alimentano un setaccio armonico polifonico greedy: fino a 3 F0 in 40–1000 Hz, ciascuna
   votata da almeno 4 picchi ≥ 12 dB sopra il pavimento entro min(30 cent, F0/8) dalle sue armoniche (m ≤ 64); a ogni
   giro si considerano i 32 picchi più forti *non ancora spiegati*, così la nota più debole di una transizione o di
   un bicordo non resta esclusa; F0 raffinata ai minimi quadrati, F0 = Σ m·f / Σ m².
3. **Spettro residuo a lungo termine**: i lobi principali dei parziali spiegati vengono mascherati e una media di
   potenza (τ = 1.5 s) si aggiorna solo fuori dalla maschera e solo nelle **trame stabili** (stesso insieme di F0,
   entro 70 cent, delle due trame vicine, oppure nessuna F0 in tutte e tre; l'analisi lavora con una trama di
   ritardo). Tiene ciò che il modello armonico non spiega — colorazione del rumore e risonanze fisse eccitate da
   contenuto a banda larga — e lascia fuori i parziali e gli schizzi delle transizioni tra note.
4. **Candidati**: massimi locali del residuo ≥ 6 dB sopra il suo pavimento (mediane dei due fianchi a 1/4–1/2 ottava,
   loro media ma al massimo 3 dB sotto il fianco più alto: le gonne della risonanza restano fuori dal suo pavimento, una
   pendenza viene interpolata, un precipizio spettrale come il bordo di un passa-basso non diventa un picco) e non più
   di 60 dB sotto il massimo dello spettro non mascherato. Frequenza con interpolazione quadratica in dB; larghezza B a
   metà dell'altezza del picco sul pavimento (in dB), cioè la banda ai punti di guadagno medio che definisce il Q delle
   campane, con la larghezza della finestra alla stessa profondità tolta in quadratura; Q = f/B.
5. **Evidenza e tracking**: un candidato conta in una trama solo se è *acceso* (lo spettro istantaneo attorno a lui è
   entro 10 dB dal suo livello a lungo termine). Tracce entro 25 cent; conferma dopo 3 rilevazioni consecutive,
   spegnimento dopo 5 mancanze a attività recente esaurita.
6. **Confidenza** C = S_prom · S_pers · S_stab · S_harm · S_xnote, con S_prom = logistica((P − 4.5 dB)/1.5 dB),
   S_pers = quota delle trame attive degli ultimi 10 s in cui la traccia era accesa, S_stab = exp(−(σ_Hz/(B/4))²)
   (stabilità relativa alla larghezza della risonanza stessa), S_harm = 1 − quota delle rilevazioni su cui sedeva un
   parziale spiegato, S_xnote = min(1, classi di F0 distinte/3) quando le trame tonali sono almeno il 20% della vita
   della traccia, 1 altrimenti. Suggerimento a C ≥ 0.6, indicazione forte a C ≥ 0.8; taglio suggerito
   −min(P − 3 dB, 12 dB) con Q limitato a 2–30.
7. **Un candidato per risonanza**: la struttura fine dello spettro a lungo termine può lasciare più massimi locali (e
   tracce) sulla stessa collina; un candidato entro metà della larghezza di banda (almeno 1/24 d'ottava) di uno più forte è
   la stessa risonanza e viene scartato (su un segnale reale una risonanza dava quattro candidati a 2.47–2.54 kHz).
8. **Secondo percorso, sull'inviluppo dei parziali** (0.3.0), per le risonanze che si vedono solo attraverso i parziali di
   materiale tonale pulito, invisibili allo spettro residuo: in ogni trama tonale stabile, per ogni armonica di ogni F0
   si prende il picco spiegato più forte (i lobi laterali della finestra, a 13–30 Hz dal parziale e decine di dB sotto,
   entravano altrimenti come falsi parziali e davano candidati fasulli a 1.2–3 kHz su una melodia pulita); lo si confronta
   con la retta ai minimi quadrati dei parziali della stessa trama entro un'ottava (esclusi quelli entro 1/6 d'ottava); lo
   scarto (dB) si accumula in una mappa a 1/48 d'ottava con integratore di 20 s di trame tonali, insieme alla classe di
   altezza della nota. Una risonanza fissa appare come eccesso coerente di note diverse alla stessa frequenza. Picchi della
   mappa (lisciata su ±1/24 d'ottava) con scarto medio E ≥ 3 dB: S_prom = logistica((E − 3 dB)/1 dB), S_pers = min(1,
   campioni/8) (circa 0.35 s di trame con un parziale nella banda), S_xnote = min(1, classi entro ±1/8 d'ottava/3),
   S_stab = S_harm = 1; Q dalla larghezza a metà altezza, taglio suggerito −min(E, 12 dB). I due percorsi condividono la
   regola di un candidato per risonanza; l'interfaccia indica i candidati trovati "via partials".

Differenze dichiarate rispetto alla proposta di ricerca: la mediana su ±1/3 d'ottava è sostituita dal pavimento a
fianchi (la mediana si alzava sulle gonne della risonanza e sottostimava P e Q); la stabilità è relativa alla banda
invece che in cent assoluti (una risonanza larga ha un massimo che ondeggia entro la propria larghezza); il sesto
sotto-punteggio (coerenza del decadimento con 27.3·B dB/s) non è implementato, perché richiede interruzioni
dell'eccitazione. Il limite della 0.2.0 — una risonanza visibile solo attraverso i parziali di materiale tonale pulito non
veniva rilevata — è coperto dalla 0.3.0 con il percorso del punto 8; la prova del report (melodia a dente di sega
attraverso la risonanza, senza rumore) dà 308.7 Hz (−2.0 %), Q 7.7 e confidenza 0.80, mentre le melodie senza risonanza
restano a 0.30. Con un'ottava di note la risonanza è campionata da pochi parziali: f̂ è meno precisa che con il percorso
residuo (±1 % nella prova sul rumore rosa).

### 9.5 Spectral Problem Finder

Confronta lo spettro a lungo termine dell'ingresso con la **tendenza del programma stesso**, mai con una curva "giusta":
riporta le regioni che si scostano dall'inclinazione complessiva dello stesso materiale, di quanto (misurato), cosa si
sente di solito in quella regione e una mossa di partenza. Un risultato è un motivo per ascoltare, non un verdetto (uno
strumento basso deve essere forte nei bassi).

- **Spettro**: trame di Hann di N campioni (circa 5.9 Hz per bin), hop N/2; trame sotto −70 dBFS escluse; potenza per
  banda a terzi d'ottava (centri IEC 61260 in base 10, 20 Hz–20 kHz) con ogni bin pesato per la sua sovrapposizione con la
  banda (con i bin interi le bande basse, larghe 1–2 bin, oscillavano di ±3 dB); media con integratore di 10 s.
- **Tendenza**: retta di Theil–Sen dei livelli di banda (dB) contro log₂ f su 50 Hz–12.5 kHz (mediana delle pendenze a
  coppie, intercetta mediana), robusta alle stesse regioni che deve trovare. Per ogni regione la retta si stima **senza** la
  regione e una banda di guardia per lato, poi una seconda volta senza le bande a più di 3 dB dalla prima retta: una
  caratteristica larga non piega la retta con cui viene misurata (una buca di −10 dB larga due ottave a 4 kHz veniva
  altrimenti assorbita per metà, e la retta estrapolata segnalava un falso eccesso nell'ottava più alta).
- **Scarto** D_b = L_b − retta_b; lo scarto di una regione è la media dei D_b delle sue bande.
- **Regioni** (soglie in dB, proposte di progetto): rumble 20–40 Hz (+6), boom 50–125 (+4), mud 160–400 (+3), boxiness
  500–1000 (+3), honk 1250–2000 (+3), harshness 2500–5000 (+3), sibilanza 6300–10000 (+4), top brillante 12500–20000 (+4);
  carenze: thin 50–250 (−5), dull 2500–8000 (−5), mancanza d'aria 12500–20000 (−6); più le singole bande a terzi d'ottava 4
  dB sopra entrambe le vicine (enfasi stretta, da esaminare con il rilevatore di risonanze).
- **Confidenza**: un risultato richiede |D| ≥ soglia; confidenza = smoothstep(|D|, soglia − 1.5 dB, soglia + 2.5 dB)
  (0.32 alla soglia, 1 a 2.5 dB oltre) × min(1, secondi analizzati / 10); nessun risultato prima di 3 s.
- **Azione nel plugin** (solo su clic, annullabile): per il rumble un taglio a 35 Hz, 24 dB/ottava; per thin uno shelf dei
  bassi, per dull, mancanza d'aria e top brillante uno shelf degli acuti, per le altre una campana larga quanto la regione;
  il guadagno è 0.6 volte lo scarto misurato, tra −9 e +6 dB. L'analisi ascolta l'uscita: un problema corretto sparisce.

Prove (test `[problems]`): rumore rosa senza risultati sopra 0.5 di confidenza, silenzio e meno di 3 s senza risultati;
una campana +8 dB Q 1 a 250 Hz trovata come mud con scarto 5.6 dB; rumble (25 Hz), thin (passa-alto 250 Hz) e dull
(−10 dB Q 0.7 a 4 kHz) trovati; risultati identici a −20 dB d'ingresso.

## 10. Variazione di livello di una curva

`levelChangeDb` stima quanto una curva cambia il livello su uno spettro dato per bande a terzi d'ottava:
`ΔL = 10 log10(Σ P_b |H_b|² / Σ P_b)`, |H_b|² medio su tre punti per banda. La usano la compensazione e la verifica dei preset.

## 11. Match

### 11.1 Dagli spettri alla curva

`SpectrumMatcher`: trame di Hann di circa 0.17 s, passo metà trama, trame sotto −70 dBFS escluse; potenza per bande di 1/24
d'ottava con pesi frazionari dei bin, normalizzata perché le bande sommino alla media quadratica: gli spettri non dipendono
dalla frequenza di campionamento, quindi un file si confronta direttamente. I due spettri si smussano in potenza; la curva è
`10 log10` del rapporto meno la sua media (neutra in livello), limitata, moltiplicata per la quantità scelta, portata a 0 dB
fuori dall'intervallo. La sorgente è l'**uscita**: un secondo passaggio corregge ciò che resta.

### 11.2 Dalla curva alle bande

`fitCurve` traduce una curva (dal match, da un disegno a mano, da una vecchia sessione) in bande libere:

1. **tagli**: dove la curva cade verso un estremo sotto −9 dB, un taglio prende il bordo (frequenza dove passa −3 dB, pendenza
   dalla caduta tra −3 e −15 dB);
2. **shelf** per i livelli che gli estremi mantengono;
3. **campane**, una alla volta, sullo scarto più grande, larghe quanto la gobba a metà altezza;
4. dopo ogni passo frequenza, guadagno e Q di tutte le bande si raffinano insieme (Levenberg–Marquardt sulle risposte
   analogiche, frequenza e Q in ottave); ci si ferma sotto la tolleranza o a bande finite; quelle sotto 0.05 dB si tolgono.

## 12. Sessioni dell'equalizzatore grafico

Stati di versione 1–5 e preset di schema 1 diventano bande libere (`legacy::importBands`):

- passa-alto e passa-basso: tagli uguali;
- fader, per ogni posizione: la curva che suonavano (soluzione dell'appendice A) tradotta con `fitCurve`, al più 20 bande,
  tolleranza 0.1 dB;
- bande adattive: campane dinamiche. La soglia nuova è quella per cui le due leggi sono a metà corsa allo stesso livello; il
  rivelatore largo leggeva circa metà contrasto. Un rinforzo sotto soglia diventa un rinforzo statico che sparisce sopra;
- fader dinamici: campane dinamiche con lo stesso intervallo, i maggiori per primi.

Misurato su 24 curve lisce casuali, 10/15/31 bande, quattro modi: scarto massimo tra 20 Hz e 20 kHz 0.73 dB, in 15 casi su 24
sotto 0.1 dB. Assegnazioni MIDI e automazioni dei vecchi parametri non hanno più un destinatario.

## 15. Fase naturale

`H_a(jω) = Π H_k(jω)` è la risposta complessa delle bande analogiche. Il FIR di N tap la realizza in modulo e fase:

1. griglia di M = 2 N punti: `H_a(j 2π k fs / M) · e^(−j 2π k d / M)`, d = 64 campioni a 44.1–48 kHz (128 e 256 alle frequenze
   doppie e quadruple);
2. IFFT; si tengono i primi N campioni, con una salita a coseno rialzato sui primi d / 2 e la coda rastremata;
3. correzione alle frequenze delle bande come in fase lineare (`PHASE_BEHAVIOUR.md` §3.2).

La risposta analogica non è limitata in banda, quindi il FIR ha una piccola parte prima di d: con d = 64 l'errore sulle curve
normali è sotto 0.003 dB (con 32, fino a 0.025 dB).

## 16. Character: sovracampionamento e curve (0.6.0)

**Semibanda polifase.** H(z) = ½ [A0(z²) + z⁻¹ A1(z²)], con A0 e A1 catene di celle passa-tutto del primo ordine
(c + z⁻¹)/(1 + c z⁻¹) al tasso basso. Coefficienti in forma chiusa (progetto ellittico, Valenzuela e Constantinides):
per una banda di transizione t (banda passante fino a ¼ − t/2 del tasso alto, attenuata da ¼ + t/2),

    k = tan²((1 − 2t) π / 4),  e = ½ (1 − (1−k²)^¼) / (1 + (1−k²)^¼),  q = e + 2e⁵ + 15e⁹ + 150e¹³,

e per la cella i (c = i + 1, ordine n = 2 N + 1):

    w = q^¼ Σ_m (−1)^m q^{m(m+1)} sin((2m+1) c π / n) / (½ + Σ_{m≥1} (−1)^m q^{m²} cos(2 m c π / n)),
    x = √((1 − w² k)(1 − w² / k)) / (1 + w²),  coefficiente = (1 − x) / (1 + x).

Attenuazione: a = 4 q^{n/2}, A = −10 log10(a / (1 + a)). Si sceglie il numero di celle minimo per 110 dB: a 48 kHz il
primo stadio (t = 0.083) ne ha 7, il secondo (t = 0.29) 4. Banda passante piatta entro 3·10⁻¹¹ dB (misurato).

**Curve.** y = g(s d x) / (s d), d = 10^{drive/20}, con g'(0) = 1:

| modo | g(u) | s |
|---|---|---|
| Subtle | tanh u | 0.5 |
| Warm | (tanh(u + b) − tanh b) / (1 − tanh² b), b = 0.25 | 0.6 |
| Tape | (2/π) arctan(π u / 2), con pre-enfasi H_p (scaffale del primo ordine, +4 dB da 2 kHz) prima e 1/H_p dopo | 0.6 |

Warm ha armoniche pari: un passa-alto a 1 Hz toglie la componente continua. La curva lavora ad almeno 176.4 kHz
(4×, 2×, 1×); le armoniche si ripiegano nella banda udibile solo dall'ordine ≈ (176.4 kHz − 20 kHz) / f in su, e per
tanh le armoniche alte decadono esponenzialmente: −144 dB di aliasing a drive 12 su 7 kHz a −6 dBFS.

## 17. Surround (0.6.0)

Un layout di C ≤ 16 canali si divide in gruppi: le coppie (sinistra, destra) dei tipi frontale, surround, laterale,
posteriore, wide, centrale sinistro/destro, altezza e basso diventano equalizzatori stereo; ogni altro canale un
equalizzatore mono. Per un canale solo valgono i parametri p' = p con le bande il cui posto è Side, Left o Right spente
e le altre su Stereo: nella decomposizione M/S di ogni coppia un canale centrale è puro mid. La compensazione di guadagno g_c della coppia frontale si applica a tutti i
gruppi; un cambio di latenza parte solo quando tutti i gruppi hanno il proprio progetto pronto (cancello comune).
Loudness: z = Σ_i G_i z_i con G = 0 per LFE, 1.41 per i surround tra 60° e 120° (BS.1770-4, tabella 3), 1 altrove.

## Appendice A. L'equalizzatore grafico delle versioni 0.1–0.6

Codice in `Source/DSP/Legacy`; serve solo a leggere vecchie sessioni e vecchi preset.

**A.1 Layout.** Centri esatti in base dieci (IEC 61260-1): `f_k = 1000 · 10^(k/10)`; 31 bande k = −17…13; 15 bande k = −16, −14,
…, 12; 10 bande k = −15, −12, …, 12.

**A.2 Il problema.** In cascata le risposte in dB si sommano, quindi con guadagni uguali ai fader la curva li manca ai centri:
fino a 6.98 dB con 31 bande a ±12 dB casuali.

**A.3 Precision.** Campane larghe `N = 1.4` volte la spaziatura, `Q = √(2^N) / (2^N − 1)`; i guadagni risolvono
`t_i = Σ_b P_b(f_i; g_b)` con Newton e jacobiano esatto fino a 0.005 dB. È l'antenato di Exact (§3).

**A.4 Classic, Musical, Perceptual.** Classic: guadagni uguali ai fader, larghezza uguale alla spaziatura. Musical: larghezza
`N(g) = spaziatura · max(0.75, 2 − min(|g|, 15)/12) · Width`, l'antenato di Proportional. Perceptual: Precision ai minimi
quadrati su centri e punti medi, con i punti medi pesati dalla larghezza del filtro uditivo `ERB(f) = 24.7 (4.37 f/1000 + 1)`.
`Scale` moltiplicava i fader prima della soluzione.
