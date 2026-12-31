# I consigli: Advisor, Signature, Duel (0.8.0)

Tre aiuti chiesti dallo studio sull'intelligenza artificiale (`AI_STUDY.md` §5) e fatti **senza intelligenza artificiale**:
nessuna rete, nessun modello, niente che esca dal computer. Misure, regressioni, statistica in forma chiusa e l'equalizzatore
vero.

| | domanda | come risponde |
|---|---|---|
| **Advisor** | che cosa serve a questo suono? | trova i difetti negli ultimi venti secondi, prova i rimedi attraverso l'equalizzatore, tiene solo quelli che aiutano |
| **Signature** | come lo avvicino al suono dei miei lavori finiti? | statistica dei brani che si danno; corregge dove quei brani sono d'accordo |
| **Duel** | che cosa mi piace? | coppie di suoni ugualmente forti, alla cieca; da sette a dodici scelte |

Codice in `Source/DSP/Advice` (senza JUCE) e `Source/PluginProcessor/AdviceService`.

## 1. Le regole

1. **Si sente prima di decidere.** La proposta suona e si vede subito, ma non è nei parametri: niente da annullare, niente nella
   sessione, finché non si tiene.
2. **Alla pari.** *Before* e *After* sono ugualmente forti (K-weighting sul suono che si ascolta): non vince il più forte.
3. **Stare fermi è una risposta.** Su una buona registrazione l'esito giusto è "niente da correggere", con quante impostazioni
   ha provato.
4. **Si vede perché.** Ogni proposta dice che cosa ha trovato, per quanto tempo c'è e quanta ne toglie, misurata.
5. **Bande normali.** Quello che si tiene diventa bande che si spostano a mano, in un solo passo di annullamento.
6. **Quello che è proposto è quello che si sente.** Una proposta è un cambiamento del suono; solo alla fine diventa parametri
   (`bandsFor`), diversi secondo la forza della curva (*Scale*) e il modo in cui le bande si sommano. "−4 dB" sono 4 dB in meno
   anche con la curva al 200 %.

## 2. Le mappe e l'orecchio

**Mappa dei livelli** (`LevelMap`): 60 bande da un sesto d'ottava da 20 Hz a 20.5 kHz, una ogni 20 ms, per mid e side. Potenza dei bin
dentro la banda (finestra di Hann, ogni bin conta per la parte che ci cade) divisa per la banda di rumore della finestra: un seno
a fondo scala legge 0 dB. Finestre di 171 ms sotto 320 Hz e 43 ms sopra, alle stesse durate a ogni frequenza di campionamento.

**Quanto conta una banda** (`Audibility`), in ogni istante t:

    n = 10^(0.03 (L + B(f)))                   potenza 0.3 dell'intensità, pesata come l'orecchio pesa a volume normale
    soglia = n del mascheratore − 12 dB        il resto del suono copre 27 dB per bark verso i bassi, 10 verso gli acuti
    w = max(0, n − n della soglia)

**Distanza udibile** di una mappa a da un ideale o:

    D = Σ w (√(d² + 1) − 1) / Σ w,   d = a − o in dB

Per differenze piccole vale d²/2, per grandi |d|: un errore grande in un punto non diventa enorme, tanti piccoli non si sommano fino
a contare come uno grande. Dove l'equalizzatore aggiunge suono, w si calcola sul suono aggiunto.

## 3. Advisor

### 3.1 Trovare

Tutto parte dagli ultimi 20 secondi, con le pause tolte (servono almeno 5 secondi di suono), attraverso le bande che ci sono già.

- **Rimbombo sotto il suono** (*Rumble*). Dal basso in su, finché una banda non segue il programma (la sua regressione sul resto ha
  pendenza sotto 0.35 e il livello, mediato su un secondo, si muove meno di 7 dB) o non si sente mai. Il taglio è il più alto
  e ripido che costa meno di 0.6 dB alla prima banda sopra; una pendenza più ripida deve guadagnarsela. Un rimbombo forte fa sembrare
  un mix qualunque voce: si cerca prima come se sopra ci fosse una voce sola. Se quello che resta sopra non lo è, o se **quello che sta
  sotto è suonato**, si cerca di nuovo come in un mix, che ha bassi suoi. Suonato vuol dire: una riga ferma fuori dalla rete elettrica
  con buona parte della potenza, oppure uno spettro che, tolta la sua media, somiglia ancora a sé stesso 0.2 s dopo (nei rimbombi
  provati la somiglianza sta tra 0 e 0.05, in un basso sopra 0.2).
- **Toni fermi** (*Hum*, *Whistle*). Righe che non cambiano nemmeno nella metà più silenziosa degli istanti, almeno 14 dB sopra il
  rumore vicino, che sporgono dalla loro banda per un decimo del tempo e stanno meno di 62 dB sotto i momenti forti: quello che nessuno
  sentirà mai non si nomina. Prima le più udibili, al più tre. Dove le note stanno ferme (canto, strumenti, brani) una riga ferma è più
  spesso una nota tenuta:
  lì deve stare sulla serie della rete elettrica (50 o 60 Hz) o, sopra 120 Hz, 26 dB sotto la musica. Rimedio: un notch, Q 30.
- **Risonanze** (*Ring*). Solo nel parlato: lì i parziali della voce girano per tutte le frequenze e nella media non lasciano
  traccia; quello che resta è ciò che risuona sempre. Nel canto e nella musica un picco fermo è una nota: non si tocca. Il parlato
  si riconosce da quanto le note stanno ferme (somiglianza dello spettro fine a sé stesso dopo 0.2 s). Il taglio è profondo quanto
  serve per riportare il picco a 3 dB sopra i suoi lati, che è quanto sporge molta voce senza risonanze: da 2 a 10 dB.
- **Momenti che saltano fuori** (*Hard S*, *Boomy notes*, *Sharp moments*). Una banda più forte di 6 dB di quanto il resto del suono
  rende probabile **e** la sua ottava più forte di quanto diventa in tre buone registrazioni su quattro. Servono entrambe: la prima
  da sola prende le note, la seconda da sola prende il timbro.
- **Troppo di una regione** (*Thick*, *Muddy*, *Boxy*, *Harsh*…). La media si confronta con la forma abituale del suo genere
  (parlato, canto, mix; livello e una lieve inclinazione liberi): conta solo ciò che supera 1.3 deviazioni standard tra 150 e 700
  Hz, 1.6 più in alto. **Solo tagli**: alzare quello che sembra mancare allontana una registrazione da sé stessa una volta su due
  (§4.3). Quanto debba essere brillante un suono è gusto, e lo chiedono Signature e Duel.

### 3.2 Provare

Per ogni momento che salta fuori una quindicina di rimedi: banda dinamica a due profondità e tre soglie, più larga, più stretta,
spettrale, taglio fisso per confronto. La soglia parte **da dove comincia l'eccesso**: una S di troppo va trattenuta, una S normale no.
La si prova come livello e come distanza dal livello atteso (*Automatic* con il suo offset). Ognuno passa nell'equalizzatore vero
(`EqProcessor`) sui sette secondi che contengono più difetto, e si misura la distanza udibile dalla registrazione **meno il difetto**.
Poi sei varianti attorno al migliore di ogni tipo: soglia che segue il suono, soglia a un livello, taglio fermo. I tre vincitori
suonano su **tutta** la registrazione, e decide quella: una soglia automatica può andare benissimo su sette secondi e dopo venti prendere
per normale quello che è di troppo. Un taglio che resta sempre deve battere del 15 % una banda che si muove, perché toglie anche
quello che non è di troppo.

### 3.3 Tenere

Le variazioni in dB si sommano, quindi ogni combinazione è nota senza rifarla: si toglie una proposta per volta e resta fuori quella
senza la quale il suono non peggiora di almeno il 30 % del suo difetto. Quello che rimane si suona per davvero su tutta la
registrazione: da lì vengono "quanta ne toglie", il guadagno che mette *After* alla pari di *Before* e, per il taglio in basso,
quanto margine si guadagna sul picco. Se tutto insieme non avvicina, resta solo quello che al suono non è mai appartenuto (rimbombo,
toni fermi).

Alla fine la domanda sulla **fase**: se la curva a latenza zero non ritarda niente abbastanza da sentirsi e il plug-in è in fase
lineare o naturale, propone la latenza zero. Il ritardo si misura come lo sente l'orecchio: la media, pesata con la potenza che
passa, dentro una banda critica (Glasberg e Moore, 1990), contro le soglie di Blauert e Laws (1978) con margine per la musica. Così un
notch stretto non conta (ritarda solo quello che ha già tolto) e un picco stretto conta tutto.

Lo stesso ingresso dà la stessa risposta con uno o più thread. Mediana mezzo secondo per 20 s di suono, 13 secondi nel caso peggiore
di 338 (tre thread, computer occupato da altro). *No, thanks* o Esc lo fermano in pochi millesimi di secondo.

## 4. I numeri dietro le soglie

### 4.1 Da dove vengono

187 registrazioni di 20 secondi, usate solo per misurare medie e dispersioni: nel plug-in ci sono i numeri del §4.2, non i suoni.

| | quante | fonte |
|---|---|---|
| parlato | 68 | LibriVox, letture in pubblico dominio, otto lingue, metà in inglese |
| canto solo | 54 | VocalSet (J. Wilkins, P. Seetharaman, A. Wahl, B. Pardo, ISMIR 2018, CC BY 4.0) e vocadito (R. Bittner e altri, 2021, CC BY 4.0) |
| brani finiti | 65 | Free Music Archive, dal corpus FMA (M. Defferrard, K. Benzi, P. Vandergheynst, X. Bresson, ISMIR 2017) |

### 4.2 Che cos'è normale

Livello medio per terzo d'ottava rispetto a 1 kHz e quanto una buona registrazione se ne scosta (deviazione standard), in dB. Tabella
intera, con la terza misura (quanto diventa forte un'ottava nel suo centesimo di tempo più forte), in `Advisor.cpp`.

| Hz | parlato | canto | mix |
|---|---|---|---|
| 125 | −8.5 ± 11.5 | −20.3 ± 12.0 | 2.6 ± 7.3 |
| 250 | 5.0 ± 3.9 | −0.1 ± 8.1 | 2.4 ± 4.3 |
| 500 | 5.5 ± 2.5 | 4.3 ± 2.5 | 2.4 ± 3.6 |
| 1000 | 0 ± 2.5 | 0 ± 2.5 | 0 ± 3.2 |
| 2000 | −4.3 ± 2.5 | −6.2 ± 3.1 | −3.1 ± 2.8 |
| 4000 | −6.2 ± 3.2 | −13.1 ± 3.1 | −6.2 ± 4.4 |
| 8000 | −9.3 ± 7.2 | −21.8 ± 5.6 | −10.3 ± 8.0 |

La dispersione è il motivo per cui l'Advisor non dice mai che un suono è "scuro": tra buone registrazioni gli acuti differiscono di
7–8 dB.

### 4.3 L'esame

A registrazioni vere si aggiunge un difetto noto e si guarda se la proposta le riporta verso l'originale. Distanza udibile
dall'originale, prima e dopo:

| difetto aggiunto | parlato (9) | canto (5) | mix (6) |
|---|---|---|---|
| nessuno | 0 → 0.11 | 0 → 0.03 | 0 → 0.02 |
| rimbombo sotto i 100 Hz, un quarto del suono | 2.71 → 0.40 | 4.50 → 0.70 | 1.15 → 0.51 |
| rimbombo forte quanto il suono | 15.2 → 1.8 | 22.6 → 4.4 | 6.1 → 3.0 |
| ronzio della rete, tre righe a −34, −40 e −40 dB | 0.14 → 0.15 | 0.44 → 0.07 | 0.09 → 0.06 |
| 9 dB di troppo attorno a 320 Hz | 2.40 → 1.87 | 2.24 → 2.27 | 2.23 → 2.20 |
| anello di 11 dB a 1.9 kHz, Q 9 | 0.49 → 0.37 | 0.65 → 0.65 | 0.48 → 0.50 |
| sibilanti più forti di 13 dB | 0.84 → 0.60 | 0.12 → 0.10 | 0.11 → 0.12 |
| sibilanti più forti di 9 dB | 0.58 → 0.54 | 0.08 → 0.10 | 0.09 → 0.11 |
| acuti 11 dB sotto: non si corregge apposta | 1.15 → 1.20 | 0.85 → 0.86 | 1.03 → 1.05 |

Quello che al suono non appartiene si trova quasi sempre. Il resto si trova soprattutto nel parlato, dove una buona registrazione
somiglia di più a un'altra; in un canto o in un mix un eccesso di 9 dB può essere una scelta, e il consigliere tace. È voluto:
**un rimedio non chiesto costa più di uno mancato.** Su 178 registrazioni buone, così come sono, non propone niente in 129 (43 letture su
64, 38 canti su 52, 48 brani su 62); dove propone, sono di solito rimbombo o ronzio veri, sibilanti, o un colore fuori dal comune.

## 5. Signature

Si danno brani finiti (menu *Advise*, o trascinandoli sul grafico). Ogni brano diventa il suo livello medio in bande da un sesto
d'ottava, 0 dB tra 250 Hz e 4 kHz. Di tutti insieme si tengono la media m e la covarianza S, tirata verso una dispersione
ordinaria che vale quattro brani finché sono pochi. Per un altro suono x la correzione è la curva liscia più probabile che
spiega la distanza, sapendo che i brani differiscono comunque:

    c = K (K + (1 + 1/n) S + ¼ I + livello libero)⁻¹ (m − x),   K = 5² exp(−½ (Δ/0.9 ottave)²)

Dove i brani sono sempre d'accordo la correzione è quasi tutta la distanza; dove vanno ognuno per conto suo (l'ultima ottava in
basso, l'aria) non chiede quasi niente. Le bande senza suono in x restano fuori: a una voce senza acuti non si chiede di averne. Il
risultato diventa al più cinque bande larghe.

Le firme sono file di testo in `Documenti\ZYGOTE EQ\Signatures`: solo livelli medi, nessun suono. Lo stesso brano (nome e durata)
aggiunto due volte conta una volta. Un file che non si riesce a leggere non viene mai riscritto, e uno nuovo prende il posto del vecchio
solo quando è intero sul disco. *Show it over the spectrum* disegna la firma come un nastro dietro allo spettro.

## 6. Duel

Un gusto è un punto in cinque direzioni larghe: inclinazione, bassi, corpo, presenza, aria (dB di cinque bande normali). Si conosce
come una gaussiana di media t e covarianza P. Chi sceglie tra a e b prende il più vicino al suo gusto, con un gusto che ondeggia
di s = 1.6 dB da una volta all'altra:

    P(a) = Φ(z),   z = (d·t − k) / √v,   d = a − b,   k = d·(a + b)/2,   v = dᵀP d + s²|d|²

e la risposta sposta la gaussiana dei suoi primi due momenti esatti:

    t ← t ± P d λ/√v,   P ← P − P d (P d)ᵀ λ (λ + z′)/v,   z′ = ±z,   λ = φ(z′)/Φ(z′)

"Non sento differenza" è una misura di `d·t = k`. Ogni domanda sta dove si sa meno, pesato per quanto quella direzione si sente su
**questo** suono, e abbastanza distante da sentirsi. I due suoni sono ugualmente forti (K-weighting sul suono che si ascolta), a caso
a sinistra o a destra, e durante la scelta la curva è nascosta.

Ogni coppia sta attorno a quello che si sa finora: anche risposte tirate a caso portano da qualche parte. Per questo le ultime due
domande sono una verifica: la curva trovata contro il suono com'è, due volte. Solo se vince tutte e due le volte diventa una proposta, con
l'incertezza di ogni direzione (*give or take*). In tutto al più dodici domande.

Il gusto resta (`taste.json`) e la volta dopo si riparte da lì, un po' più incerti: le persone cambiano. *Forget what I chose
before* lo cancella.

Prova con 3000 ascoltatori simulati per tipo:

| chi risponde | riceve una proposta | più vicino al suo gusto | più lontano |
|---|---|---|---|
| ha un gusto a 6.4 dB, incostante di 1.6 dB | 78 % | 77 % | 0.9 % |
| lo stesso, incostante di 3 dB | 54 % | 52 % | 2.5 % |
| vuole il suono com'è | 8 % | | 8 % |
| tira una moneta | 24 % | | 24 % |
| non sente mai differenza | 0 % | | |

## 7. Sul grafico

- La proposta è una scheda in alto con *Before*, *After*, *Keep*, *No, thanks*; le bande proposte sono punti in attesa sul grafico, con il
  loro perché accanto. Un clic su un punto, o Canc, lo lascia fuori, e si sente subito senza.
- **Invio** tiene, **Esc** rinuncia. Chiudere la finestra è rinunciare.
- *Keep* tiene quello che si sentiva, anche la forza: il guadagno che metteva alla pari va nell'uscita (con *Auto* o *Level match* accesi ci
  pensano loro). Le bande si scrivono prima che l'anteprima finisca: nemmeno un blocco suona senza.
- L'anteprima (`ZygoteEqProcessor::setPreview`) è una seconda copia delle bande che l'audio e il grafico leggono al posto dei parametri:
  la sessione salvata, l'automazione e l'annulla non la vedono.
- `AdviceService` ricorda gli ultimi 20 s d'ingresso **solo con la finestra aperta**, solo in memoria, e lavora su un thread suo con al più
  tre aiutanti; il thread audio ci copia i campioni senza aspettare nessuno.

## 8. Assist

Lo stesso orecchio, di continuo e senza provare i rimedi: ogni due secondi e mezzo, se c'è qualcosa di nuovo da sentire, guarda gli
ultimi venti e segna sul grafico quello che trova; su un computer lento più di rado, mai più di un decimo del tempo di un processore. Un
clic mette la banda. I due rilevatori di prima (risonanze e problemi, 0.2.0–0.7.0) sono stati tolti: misurati su
registrazioni vere, trovavano al più il 16 % delle risonanze di 9 dB aggiunte apposta e segnalavano qualcosa che non c'era su una
registrazione pulita su due.

## 9. Limiti

- "Normale" è quello delle registrazioni del §4.1: per un suono fuori dal comune (percussioni sole, sintetizzatori) l'Advisor resta
  sui difetti che non hanno bisogno di un confronto (rimbombo, toni fermi, momenti) o tace.
- Non sa che cosa *si vuole*: un basso è giusto che abbia molti bassi.
- L'esame aggiunge difetti fatti di equalizzazione: la stanza, il fruscio e la distorsione sono un altro mestiere.
- Nessuna prova d'ascolto con altre persone.
