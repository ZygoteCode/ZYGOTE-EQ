# Dove l'intelligenza artificiale ha senso in ZYGOTE EQ

Studio del 26 dicembre 2026. È solo ricerca, conti su carta e documentazione: nel plug-in non è cambiato niente, nessuna
rete è stata addestrata, nessuna misura è stata fatta. Dove serve un numero che ancora non c'è, il testo lo dice e la
sezione 8 spiega come ottenerlo.

**Nota della 0.7.0.** Lo studio parla dell'equalizzatore a fader della 0.6.0. Con le bande libere le idee restano valide
leggendo "banda" al posto di "fader"; il difetto dei fader dinamici vicini (§6.1) è corretto: ora ogni banda dinamica è un
filtro in serie e le bande vicine si sommano in dB (`MATHEMATICAL_MODEL.md` §9.1).

**Nota della 0.8.0.** Le idee che non avevano bisogno di una rete sono nel plug-in, in statistica e misure: ADVISOR, SIGNATURE e
DUEL (`ADVICE.md`), e la formula di EXPECTED, il livello atteso delle bande dinamiche (`DYNAMIC_EQ.md` §4.1). WHO e READER restano
studio.

Da dove viene ogni affermazione:

- **[letteratura]** risultato pubblicato, con la fonte in fondo;
- **[conto]** ricavato qui, a mano, e rifatto da un revisore indipendente;
- **[ipotesi]** da misurare.

Una formula detta "nostra" è una formula che non abbiamo trovato nelle ricerche fatte. Non vuol dire che nessuno l'abbia
mai scritta.

## 1. In breve

**Le reti decidono, il DSP suona.** Nessuna rete tocca l'audio: dice di chi è l'energia di una banda, o come dovrebbe
suonare quella voce, e i filtri fanno il resto. Quindi niente suoni inventati, niente latenza in più e, a rete spenta, il
suono di oggi identico al bit.

| Idea | Che cosa sa che il DSP non può sapere | Serve una rete? | Verdetto |
|---|---|---|---|
| **WHO**: un fader che agisce su una sola sorgente dentro un mix già fatto, a latenza zero (§3) | di chi è l'energia di ogni banda, istante per istante | probabilmente sì, piccola | la più potente e la più incerta: dipende da quanto le sorgenti si coprono, e un numero pubblicato non l'abbiamo trovato |
| **READER**: separa il colore della registrazione dal timbro di chi suona o canta (§4) | come dovrebbe suonare *questa* voce | prima una formula; la rete solo se la batte | sì per uguagliare riprese, seguire chi si muove davanti al microfono e sapere quando stare fermi. Poco utile su registrazioni già buone |
| **EXPECTED**: fader dinamici che reagiscono al suono sbagliato e non al suono forte (§4.6) | se quel livello è normale per quel suono | prima una formula, poi la rete di READER | sì |
| **ADVISOR**: prova le impostazioni sulla tua registrazione e consiglia la migliore (§5.1) | niente di nuovo: lo misura | no | sì, si può fare senza training |
| **SIGNATURE** e **DUEL**: imparano il tuo gusto dai tuoi lavori finiti e da pochi confronti A/B (§5.2) | il gusto di chi usa il plug-in | no, statistica in forma chiusa | prova a basso costo |
| Parole che diventano curve ("più calda") | poco: la stessa parola non vuol dire la stessa cosa per tutti | no | una tabella di 20–30 parole, più avanti |
| Smascheramento automatico tra istanze | chi deve vincere è una scelta del fonico | no | non ora: funzione già comune, e basta una formula |
| Rete al posto del risolutore ZPBA | niente: oggi l'errore ai centri è 0.005 dB | no | no |
| Compensazione del guadagno, loudness, true peak | niente: sono formule esatte | no | no |
| Rete che elabora direttamente l'audio | – | – | no: latenza, artefatti, CPU |

Le due strade chieste sono coperte entrambe. **Su una breve registrazione**: ADVISOR, READER, SIGNATURE, DUEL. **In tempo
reale accanto al DSP**: WHO, EXPECTED e il seguire chi si muove davanti al microfono.

Un altro pulsante "ascolta e fammi una curva" non basterebbe: quasi ogni concorrente ne ha uno. Quello che nelle ricerche
non abbiamo trovato in un equalizzatore è uno strumento che dica **quanto è sicuro**, fader per fader, che sappia
**stare fermo** quando non lo è, e che agisca su una sola sorgente **senza latenza**.

**Lo studio ha trovato anche un difetto del plug-in di oggi**, che non c'entra con le reti: i fader dinamici vicini si
sommano più di quanto dovrebbero (§6.1). Va corretto prima di tutto il resto.

## 2. Dove oggi il plug-in indovina

| Funzione di oggi | Che cosa suppone | Perché non basta |
|---|---|---|
| FIND PROBLEMS | una registrazione equilibrata ha uno spettro a forma di retta | una voce sana non è una retta: formanti, note e consonanti fanno gobbe che non sono difetti |
| Match EQ | lo spettro medio è il colore | copia anche le note e le parole del riferimento |
| Fader dinamici e bande adattive | forte vuol dire troppo | una S o una nota acuta sono forti per natura; un difetto può essere piano |
| Posizione stereo per fader | la voce sta al centro | al centro stanno anche cassa, rullante e basso |
| Fase e qualità | l'utente sa quando il pre-ringing si sente | dipende dalla sua curva e dal suo materiale |

La regola di questo studio è quella già usata negli altri plug-in ZYGOTE: **prima si misura quanto c'è da guadagnare,
poi si prova la formula, e la rete entra solo se batte la formula.** Dove il margine non c'è, la rete non si fa.

## 3. WHO: un fader su una sola sorgente

Ogni fader sceglie su chi agisce: tutto (come oggi), voce, batteria, basso, resto. La voce sale a 3 kHz, e il resto del mix
resta fermo quando lei tace o quando suona in altre bande. Dove invece suona **insieme a lei, nella stessa banda e nello
stesso istante**, sale anche lui: nessun guadagno unico può dividerli.

L'idea in sé non è nuova: esistono prodotti che equalizzano una sorgente dentro il mix. Separano l'audio e aggiungono
decine o centinaia di millisecondi. Le differenze che possiamo cercare sono due: **latenza zero** e **nessun audio
separato in uscita**.

### 3.1 La legge del fader

```
S, R = potenza della sorgente scelta e di tutto il resto, in una banda e in un istante
q    = S / (S + R)              la quota della sorgente, tra 0 e 1
G²   = 1 + (g² − 1) · q         il guadagno applicato al mix; g è il guadagno del fader
```

La rete stima solo `q`.

**Proposizione 1 (il guadagno non esce mai dal fader).** Qualunque cosa risponda la rete, in ogni istante `G` sta tra 1 e
`g`: tra nessun equalizzatore e l'equalizzatore normale. Se poi `q` è la media di ciò che la rete ritiene possibile, la
potenza in uscita è giusta in media, per quanto grande sia il dubbio.
*Dimostrazione.* `G²` è una retta in `q`: vale 1 per `q = 0` e `g²` per `q = 1`, e la media di una retta è la retta della
media. ∎

Due avvertenze:

- **se la quota trema, trema anche il guadagno**, e il resto del mix pompa: un danno che un fader fermo non può fare. La
  velocità di `G` ha quindi un limite in ogni banda, e il pompaggio è una misura del pilota;
- la proposizione parla di **una banda sola**. Con più bande vicine vale soltanto se i guadagni si risolvono insieme (§6.1).

### 3.2 Quanto separa: bastano due numeri

Contano solo gli istanti in cui la sorgente suona. Con la quota vera:

```
a = Σ q·S / Σ S        quota vista dalla sorgente        sorgente:  10 log10( 1 + (g² − 1)·a )
b = Σ q·R / Σ R        quota vista dal resto             resto:     10 log10( 1 + (g² − 1)·b )
b = (1 − a) · Σ S / Σ R
```

**Proposizione 2.** Con la quota vera, l'errore del nuovo fader diviso per quello del fader normale è proprio `b`.
*Dimostrazione.* In un punto di potenza `P = S + R` il fader normale sbaglia di `(g − 1)² R = (g − 1)² (1 − q) P`.
Con un guadagno solo per tutto il punto l'errore minimo è `(g − 1)² q (1 − q) P`. Sommando, il rapporto è
`Σ q R / Σ R = b`. ∎ (Il guadagno di minimo errore e quello di §3.1 differiscono di circa 0.2 dB fino a ±4 dB.)

`b = 0.5` vuol dire solo 3 dB meglio di un equalizzatore normale, `b = 0.1` vuol dire 10 dB meglio. Ecco che cosa
significa in pratica, con il fader spinto finché la voce sale davvero di 4 dB **[conto, valori d'esempio]**:

| Voce rispetto al resto in quella banda | Sovrapposizione | a | b | Il resto sale di |
|---|---|---|---|---|
| qualunque, equalizzatore normale | – | – | – | 4.0 dB |
| 6 dB sotto | media | 0.60 | 0.10 | 1.0 dB |
| 6 dB sotto | bassa | 0.80 | 0.05 | 0.4 dB |
| pari | totale | 0.50 | 0.50 | 4.0 dB |
| pari | alta | 0.70 | 0.30 | 2.2 dB |
| pari | media | 0.80 | 0.20 | 1.4 dB |
| pari | bassa | 0.90 | 0.10 | 0.7 dB |
| 6 dB sopra | media | 0.90 | 0.40 | 2.2 dB |
| 6 dB sopra | bassa | 0.95 | 0.20 | 1.2 dB |

I valori veri di `a` e `b` nelle canzoni **non li conosciamo**: in letteratura non abbiamo trovato la separabilità di
voce e accompagnamento con 31 bande. È il numero che decide, e si misura senza nessuna rete (§8.1).

**Contare anche i silenzi inganna.** Una voce che canta un quarto del tempo, sempre coperta da un accompagnamento di pari
livello, darebbe in media +1.4 dB sul resto, che sembra ottimo. In realtà il resto sale di 4 dB ogni volta che lei canta
**[conto]**: un semplice interruttore "c'è voce" farebbe lo stesso. Perciò i rivali da battere sono tre, tutti senza rete:

1. il fader posto su Mid, che il plug-in ha già;
2. lo stesso fader, acceso solo quando c'è voce;
3. una quota stimata con una formula: centro contro lati, suoni tenuti contro colpi.

Se la terza fa già quasi tutta la strada, WHO si fa **senza rete**.

### 3.3 La funzione di costo è già scritta nel fader

La rete non sa quale guadagno sceglierà l'utente. Conviene allora misurare l'errore sull'uscita, per tutte le posizioni
del fader insieme. Per confrontare due potenze la misura naturale è la distanza di Itakura–Saito,
`d(P|P') = P/P' − ln(P/P') − 1`, che per errori piccoli è metà del quadrato dell'errore in scala logaritmica.

**Proposizione 3 (nostra).** Con `β = g² − 1`,

```
∫ d( 1 + βq | 1 + βq' ) / β²  dβ   per β da −1 a ∞   =   q ln(q/q') + (1 − q) ln((1 − q)/(1 − q'))
```

cioè la comune perdita logistica **è** l'errore sulla potenza d'uscita, mediato su tutti i guadagni possibili. Se il fader
arriva a ±D dB, lo stesso integrale, limitato a quei guadagni, è a meno di una costante la perdita logistica su

```
p = (q + A) / (1 + 2A),      A = 1 / (10^(D/10) − 1)        D = 12 dB: A = 0.067      D = 18 dB: A = 0.016
```

*Dimostrazione.* `d(1 + βq | 1 + βq')` è la divergenza di Bregman generata da `−ln(1 + βq)`, la cui derivata seconda in
`q` è `β²/(1 + βq)²`. Divisa per `β²` e integrata fra `β₁` e `β₂` dà `(β₂ − β₁) / ((1 + β₁q)(1 + β₂q))`. Per `β₁ = −1` e
`β₂ → ∞` resta `1/(q(1 − q))`, la derivata seconda dell'entropia, che genera la perdita logistica. Per `±D` dB, con
`β₂ = 10^(D/10) − 1` e `β₁ = −β₂/(1 + β₂)`, resta `(1 + 2A) / ((q + A)(1 + A − q))`, che è la stessa cosa scritta per `p`.
∎

Tre conseguenze utili:

- la risposta che costa meno è la media di `q`, cioè proprio quella che la proposizione 1 richiede (vale per tutte le
  perdite di questa famiglia (17));
- le differenze che nessuna posizione del fader farebbe sentire smettono di pesare, e la quantità di "ammorbidimento
  delle etichette", che di solito si sceglie a tentativi, è fissata dalla corsa del fader (nel plug-in ±18 dB);
- il peso di ogni punto può dipendere da quanto è forte il mix lì, mai dalla quota vera: altrimenti il minimo si sposta.

### 3.4 Latenza

Il suono non aspetta mai la rete: zero campioni in fase minima. A essere in ritardo è la decisione, di circa 5–10 ms. Una
banda di un terzo d'ottava risponde comunque in circa 1.4 ms a 3 kHz e 43 ms a 100 Hz (l'inverso della sua larghezza),
quindi nelle basse qualche millisecondo non si nota. Il punto debole è l'attacco di un colpo: su un rullante i primi
millisecondi passano prima che la quota cambi. **La voce è la prima sorgente sensata.**

In fase lineare il plug-in ha già un ritardo (da 256 a 16384 campioni) e la rete può usarlo per ascoltare avanti gratis. In
fase naturale no: 64 campioni sono meno di un passo della rete.

### 3.5 Che cosa dice la letteratura

- **I cambi piccoli perdonano molto.** Voci separate e rimesse nel mix 6 dB più forti: qualità da 0.95 in su (1 = come il
  remix vero) per tre separatori su cinque, con qualità di separazione da −2.2 a 5.3 dB. A 12 dB tutti e cinque fanno
  sentire artefatti, il migliore scende a 0.83. Gli autori parlano, a 6 dB, di un degrado piccolo ma percepibile.
  15 ascoltatori (quattro sono gli autori), 6 canzoni. (1)
- **Bastano pochi pesi**, che non vuol dire poco calcolo. Separazione musicale con 23 ms di latenza: 5.17 dB in media con
  0.38 milioni di pesi (2), contro 4.65 con 42 milioni (3). Sbagliare la quota di 0.2 pesa −18.6 dB rispetto alla banda, con
  il fader a +4 dB, contro i −10.7 dB dovuti alla sovrapposizione nel caso peggiore **[conto]**.
- **Sotto i 10 ms non abbiamo trovato niente per la musica**, e niente che applichi i guadagni al suono non ritardato.
  È terreno scoperto, nel bene e nel male.

### 3.6 La rete

| | |
|---|---|
| Che cosa sente | la potenza delle 31 bande di Mid e Side ogni 5.3 ms, misurata con gli stessi filtri che muovono l'audio. I livelli dei fader dinamici di oggi non bastano: sono una sola lettura per banda, con filtri più stretti, mediata su circa 70 ms a 1 kHz |
| Come li sente | ogni banda contro i propri livelli recenti (non cambia se il mix è già stato equalizzato) e, attenuati, i livelli assoluti. Nel riconoscere ambienti con microfoni diversi questa mezza misura ha battuto entrambi gli estremi (4) |
| Che cosa risponde | la quota di voce, batteria, basso e resto in ogni banda |
| Com'è fatta | 31 gettoni di banda e 4 globali, 64 canali, 3 blocchi, memoria ricorrente diagonale: lo schema già scritto per ZYGOTE GATE |
| Quanto calcola | circa 0.6 miliardi di moltiplicazioni al secondo **[conto]**; la rete dal vivo di GATE ne fa 0.77. Zero se nessun fader usa WHO |
| Da dove parte | dalla quota stimata con la formula (§3.2): prima dell'addestramento risponde come il miglior DSP, poi impara la differenza |

Una quota per Mid e una per Side lascerebbe fermi i lati mentre canta una voce al centro. Ha un prezzo da misurare: uno
strumento spostato di lato si avvicinerebbe al centro a ogni sillaba.

### 3.7 I dati sono il vero ostacolo

Licenze lette sulle pagine ufficiali il 26 dicembre 2026:

| Raccolta | Contenuto | Licenza | Download |
|---|---|---|---|
| Slakh2100 | canzoni sintetiche a tracce separate, senza voce | CC BY 4.0 | 104 GB |
| E-GMD | batteria | CC BY 4.0 | 90 GB |
| StemGMD | batteria, pezzo per pezzo | CC BY 4.0 | 187 GB solo la prima parte |
| VocalSet, GuitarSet, TinySOL | canto, chitarra, strumenti d'orchestra | CC BY 4.0 | già sul disco |
| MUSDB18 | canzoni vere a tracce separate | solo uso accademico | alcuni estratti già sul disco: solo per misurare |
| MoisesDB, MedleyDB, Dagstuhl ChoirSet | canzoni e cori | non commerciale | – |

- I dati liberi bastano per strumenti e batteria. **Mancano voci pop prodotte.**
- Creative Commons legge "non commerciale" in modo da coprire anche la condivisione del modello addestrato (5). Un plug-in
  AGPL può essere usato da chiunque anche per lavoro: le due cose non vanno d'accordo, a meno di distribuire i pesi a parte
  con la loro licenza.
- Una voce vera sopra strumenti sintetici è una trappola: la rete imparerebbe a distinguere il vero dal sintetico.
- Il disco non ha posto per le raccolte intere. Se ne può prendere una parte.
- **La fonte migliore sarebbe un'altra: canzoni di cui il proprietario ha le tracce separate.** Diritti chiari e il suono
  giusto.

## 4. READER: il colore della registrazione, separato dalla voce

### 4.1 L'idea

In dB, ogni registrazione è la somma di due cose:

```
x(t, f) = s(t, f) + h(f)        s = la sorgente,   h = il colore (microfono, stanza, equalizzazioni precedenti)
```

Il metodo comune confronta lo spettro medio di `x` con un bersaglio fisso, o scelto tra pochi profili. Il suo errore è
quasi tutta la differenza che c'è tra una voce e l'altra. READER si chiede invece: *per questa voce, che spettro medio
dovrei aspettarmi?*

Il punto di appoggio è che `h` non cambia nel tempo. Quindi tutto ciò che è **differenza nel tempo** non lo contiene.

```
m(f)    = media nel tempo di x(t, f)          si sposta esattamente di h
Z(t, f) = x(t, f) − m(f)                      non cambia, qualunque sia h
```

READER guarda solo `Z` e risponde con lo spettro medio atteso `μ(Z)` e con la propria incertezza.

**Proposizione 4 (non sente il colore, per costruzione).** L'errore di `m − μ(Z)` nello stimare `h` non dipende da `h`.
*Dimostrazione.* `m = s̄ + h`, con `s̄` la media di `s`, e `Z` non cambia con `h`: l'errore è `s̄ − μ(Z)`. ∎
Una registrazione vale quindi quanto tutte le sue versioni equalizzate: non serve insegnare milioni di equalizzazioni a
caso.

### 4.2 La risposta, e perché senza prove non fa niente

Con `Π` la covarianza dei colori plausibili (curve lisce, entro certi dB) e `U(Z)` l'incertezza sulla sorgente:

```
ĥ = K · (m − μ(Z)),      K = Π (Π + U)⁻¹,      incertezza che resta:  C = Π − K Π
```

**Proposizione 5.** Se READER non sa niente (`U` grande) allora `K → 0` e la correzione è zero: si legge dalla formula. Per
ogni fader la risposta è un valore con il suo ±.

**Quanto è colorata la registrazione, però, non lo dice nessuno.** Con un solo `Π` da 5 dB una registrazione buona (2 dB
di colore) finirebbe a 2.3 dB: peggio che lasciarla stare **[conto]**. Servono più ipotesi insieme (per esempio 2, 6 e
10 dB), con pesi che la registrazione stessa sceglie, sempre in forma chiusa:

```
peso dell'ipotesi j  ∝  probabilità iniziale · N( m − μ(Z);  0,  Π_j + U )
```

**Proposizione 6 (il limite che nessun ascolto lungo supera).** Se una parte della voce è costante e insolita
(covarianza `U_c`), dopo un ascolto infinito l'incertezza sul colore resta `(Π⁻¹ + U_c⁻¹)⁻¹`.
*Dimostrazione.* A tempo infinito si conosce la somma di quella parte e di `h`, ma non come si divide. ∎
Una voce scura e un microfono scuro sono, da soli, indistinguibili. Le **differenze** tra due riprese della stessa voce,
cantate con lo stesso sforzo, non hanno questo limite: la parte costante è uguale in entrambe e si cancella. Da qui l'ordine
di fiducia: prima uguagliare e seguire, poi correggere.

### 4.3 Si impara da registrazioni qualunque, a un patto

Nessuno possiede migliaia di voci registrate senza alcun colore. Non servono.

**Proposizione 7 (nostra nella forma).** Se il colore `h` di ogni registrazione di addestramento è indipendente da ciò che
vi suona, con media zero e covarianza `Σ_H`, l'errore udibile che resta dopo la correzione `A·e`, con `e = m − μ(Z)`, vale
in media

```
E = tr(W Σ_H) − 2 tr(W A Σ_H) + media di (A e)ᵀ W (A e)        W = pesi dell'udito sulle bande
```

*Dimostrazione.* `e = (s̄ − μ) + h`. Sviluppando `(h − A e)ᵀ W (h − A e)` il termine incrociato vale `tr(W A Σ_H)`, perché
`h` non dipende da `s̄` né da `Z`. ∎

Nella formula **non compare mai il colore vero**. Quindi:

- si addestra e si giudica READER su registrazioni normali, senza conoscere la risposta esatta;
- `E` è già nell'unità che interessa: quanto colore resta dopo aver premuto il pulsante;
- il minimo si ha per `A = Σ_H V⁻¹`, con `V = U + Σ_H` l'incertezza totale, che si impara dai dati. Da fuori servono
  soltanto `Σ_H` e lo zero di riferimento, cioè il colore medio che si considera neutro.

La ricetta abituale (prendere voci "pulite", equalizzarle a caso, insegnare a tornare indietro) scambia il colore proprio
delle registrazioni per una differenza tra le voci, e corregge troppo poco. Con 5 dB di colore da togliere e 3 dB di
incertezza dovrebbe toglierne il 74 %; se le voci "pulite" hanno a loro volta 5 dB di colore ne toglie il 42 %, se ne hanno
2 il 66 % **[conto]**.

**Il patto: tante catene di registrazione diverse, e `Σ_H` misurata.** La proposizione non vale per una raccolta fatta con
un solo microfono, e quasi tutte le nostre lo sono: VCTK, GuitarSet, TinySOL e, per quanto ne sappiamo, VocalSet. Il
materiale adatto è LibriVox, con centinaia di lettori, ognuno con il suo microfono. `Σ_H` si ricava in due modi:

- la dispersione tra i lettori inglesi di LibriVox meno quella tra i parlanti di VCTK, che hanno tutti lo stesso microfono;
- una stessa esecuzione ripresa insieme da più microfoni: `Σ_H = Cov(x₁ − x₂) / 2`. Per una misura intera ne servono molti;
  due o tre microfoni del proprietario davanti alla stessa voce darebbero già un controllo.

Rovinano tutto anche il rumore di fondo sopra il segnale, i codec e i limitatori. E conta il numero di catene, non quello
dei file: con 5 dB di colore e 25 catene, lo zero di riferimento è noto entro 1 dB.

### 4.4 Quanto vale, su carta

Colore che resta, in dB per banda, **se si sa quanto la registrazione è colorata [conto]**. L'errore di un bersaglio medio
(5.5 dB) e quello di un bersaglio scelto dal contenuto (3.1 dB) vengono da **un solo esempio** pubblicato, sul parlato, visto
in un risultato di ricerca e non sulla pagina (6). Attenzione: quel 3.1 lo ha ottenuto **un classificatore statistico del
2011, senza reti**.

| Registrazione | Non fare niente | Bersaglio medio, applicato tutto | Bersaglio medio, pesato | Bersaglio dal contenuto, pesato |
|---|---|---|---|---|
| buona (2 dB di colore) | 2.0 | 5.5 | 1.9 | 1.7 |
| scadente (6 dB) | 6.0 | 5.5 | 4.1 | 2.8 |
| pessima (10 dB) | 10.0 | 5.5 | 4.8 | 3.0 |

Tre letture:

- su una registrazione buona la cosa giusta è **quasi niente**, e un assistente che applica tutto la peggiora;
- il primo guadagno viene dal sapere quanto si è incerti, il secondo dal bersaglio giusto;
- tra pesato e pesato la differenza è 1.3–1.9 dB per banda sulle registrazioni brutte e quasi zero su quella buona. In un
  test recente con frasi e rumore, la soglia mediana per una variazione larga due ottave era tra 3.5 e 7.3 dB (7): da sola
  questa differenza può passare inosservata a un ascoltatore comune.

### 4.5 A che cosa serve

1. **Uguagliare due riprese** (giorni, microfoni o distanze diverse) anche se dicono parole diverse. È l'uso più solido:
   la parte ignota della voce si cancella (proposizione 6).
2. **Seguire chi si muove.** Il microfono cardioide gonfia le basse da vicino secondo una legge nota,
   `10 log10(1 + (c / 4πfr)²)`. Passando da 20 a 5 cm il livello relativo sale di 10.3 dB a 100 Hz, 7.6 a 200, 4.1 a 400
   **[conto]**. Qui il colore cambia nel tempo, quindi la proposizione 4 non vale più per le basse. Il livello atteso delle
   basse si prevede allora da ciò che sta sopra 1.5 kHz, dove lo stesso movimento sposta meno di 0.6 dB. Un filtro di Kalman
   segue un solo numero, la distanza, e pochi fader compensano. La parte costante della voce sta nello stato del filtro come
   costante, altrimenti dopo pochi secondi il filtro si crede certo di ciò che non sa.
3. **Correggere** una registrazione isolata, con il ± su ogni fader e il coraggio di non fare niente.
4. **Avvicinarsi a un riferimento** copiandone il colore e non le note.
5. **WHO e READER insieme**: correggere la voce dentro un mix finito, senza toccare il resto **[ipotesi]**.

### 4.6 EXPECTED: fader dinamici che sanno che cosa aspettarsi

Oggi una banda dinamica interviene quando il livello supera una soglia. Dovrebbe intervenire quando il livello supera ciò
che **quel suono** dovrebbe avere. La previsione per una banda usa solo le bande lontane almeno un'ottava: lei stessa e le
vicine sentono lo stesso difetto e lo giustificherebbero (è il principio delle reti "a punto cieco" (8)).

La prima versione è una formula, senza rete. Con `x_b` il livello della banda, tolti il volume e il colore della
registrazione, `T` la tolleranza scelta dall'utente, `μ` e `Λ` la media e la matrice di precisione (l'inversa della
covarianza) delle voci sane, calcolata sulla banda `b` e sulle sole bande lontane:

```
atteso      = μ_b − Σ_{j≠b} Λ_bj (x_j − μ_j) / Λ_bb          incertezza: 1/√Λ_bb
intervento  = s · ln( 1 + e^((x_b − atteso − T)/s) )         s = √3 / (π √Λ_bb)
```

Il ginocchio della curva è l'incertezza stessa (la dimostrazione è nei documenti di ZYGOTE DEESS). La rete di READER,
fotogramma per fotogramma, prende il posto di `atteso` solo se riduce i falsi interventi.

### 4.7 Un limite al rischio di peggiorare

Si applica **una sola quantità per tutta la curva**, la più grande che riduce il colore, misurato in dB pesati sull'udito, con
probabilità `Φ(z)`. `z` è la prudenza:

```
quantità = 2 (ĥᵀWĥ − z √(ĥᵀW C Wĥ)) / (ĥᵀWĥ),      limitata tra 0 e 1
```

**Proposizione 8.** Con una quantità sola, aumentando la prudenza il caso "peggio di prima" può solo sparire, mai comparire.
*Dimostrazione.* La differenza tra la distanza dopo e quella prima è una funzione convessa della quantità applicata e vale
zero a quantità zero: può diventare positiva una sola volta. ∎

Con una prudenza **per ogni fader** non è più vero: un fader che aiuta può spegnersi prima di uno che nuoce **[conto del
revisore: due fader, +4 ± 1 sbagliato e +6 ± 3 giusto]**. Il ± di ogni fader si mostra, ma la quantità resta una.

La proposizione 8 è l'ipotesi richiesta dal controllo conforme del rischio (9). Scelta `z` su `n` registrazioni di prova, la
probabilità di peggiorare la prossima è al massimo quella promessa, **anche se READER sbaglia**. Promettere il 5 % richiede
almeno 19 registrazioni di colore noto, l'1 % almeno 99. È una media su registrazioni dello stesso tipo, non una promessa su
ciascuna, e vale per il colore in dB, non per il giudizio dell'orecchio.

### 4.8 Che cosa dice la letteratura

- Guardare solo ciò che non sente il colore **non è un'idea nuova**: il classificatore del 2011 lo fa già, senza reti (6).
- La rete più recente trovata per equalizzare da sola (luglio 2026): encoder audio già addestrato più 0.34 milioni di pesi,
  32 bande, circa 7 secondi. 8 ascoltatori, 4 brani: preferita al bersaglio medio 51 volte contro 13. Il brano originale è
  preferito a lei 49 a 15. Sul parlato gli autori stessi dicono che il vantaggio è meno marcato (10).
- Su musica reale, in un altro lavoro, il semplice confronto degli spettri medi batte la rete su una delle misure (11).
- Nessun lavoro letto dichiara l'incertezza per banda, né impara da registrazioni con colore ignoto tenendone conto. È la
  parte nuova, senza prove a favore né contro.

Il canto e gli strumenti sono dove servirebbe di più, e dove abbiamo meno dati adatti: 20 cantanti, probabilmente con la
stessa catena. **Il metodo si prova quindi sul parlato di LibriVox; sul canto si passa quando c'è materiale.**

### 4.9 Prima la formula, poi la rete

Il rivale da battere è una **miscela di suoni tipo con un solo spostamento**, stimata alternando due passi finché non si
ferma:

```
γ(t,k) = probabilità che l'istante t sia il suono tipo k, dato lo spostamento ĥ
ĥ      = ( Π⁻¹ + Σ γ(t,k) Σ_k⁻¹ )⁻¹ · Σ γ(t,k) Σ_k⁻¹ ( x(t) − μ_k )
```

(`μ_k`, `Σ_k`: media e covarianza di ogni suono tipo. Gli istanti vicini non sono prove indipendenti: ognuno conta meno di
uno.) Costa pochissimo e non ha bisogno della scheda grafica. Solo se una rete lo batte vale la pena addestrarla:

- ingresso 31 bande, 50–100 volte al secondo, già pulite dal colore; uscita media e incertezza su 8–10 curve lisce più un
  termine per banda;
- circa 0.1–0.2 milioni di pesi, 0.07 miliardi di moltiplicazioni al secondo dal vivo **[conto]**.

## 5. Senza reti: tre cose che si possono fare subito

### 5.1 ADVISOR: prova prima di consigliare

L'assistente ascolta 10–20 secondi e risponde con una lista di proposte. La differenza è che **non indovina**: fa passare la
registrazione catturata attraverso il vero motore del plug-in, con ogni impostazione candidata, e misura.

| Decide | Come |
|---|---|
| fase e qualità | la latenza più bassa con cui niente si sente: pre-eco sotto la soglia di mascheramento, ritardo di gruppo sotto la soglia udibile. Una campana da un terzo d'ottava ha una costante di tempo oltre i 5 ms solo sotto circa 275 Hz per piccoli guadagni, sotto 390–550 Hz a +12 dB **[conto]** |
| fader statico, dinamico o banda adattiva | da quanta parte del tempo il difetto è presente: quasi sempre, statico; a tratti, dinamico, con corsa pari all'eccesso medio quando c'è; stretto e fermo, banda adattiva |
| passa-alto | appena sotto la nota più bassa davvero cantata o suonata |
| Mid, Side o tutto | dove sta l'eccesso |
| curva | READER quando ci sarà; oggi rilevatore di risonanze e FIND PROBLEMS |

Una sola domanda all'utente: "stai registrando dal vivo o stai mixando?". Ogni riga dice che cosa ha sentito, quanto è
sicura e che cosa cambia, si ascolta con un clic e si annulla. Niente si applica da solo.

### 5.2 SIGNATURE e DUEL: il tuo gusto

- **SIGNATURE.** Si trascinano nel plug-in alcuni propri lavori finiti. READER ne misura il colore, non le note, e la media
  `τ` diventa il bersaglio personale: i fader proposti sono `τ − ĥ`.
- **DUEL.** Il plug-in fa sentire due curve alla stessa loudness, A e B, sulla registrazione dell'utente. Con un gusto che ha
  un massimo, ogni scelta è un taglio con un piano dello spazio delle curve, e l'aggiornamento è in forma chiusa:

```
d = A − B,   k = dᵀ(A + B)/2          v = dᵀP d + σ²      z = ±(dᵀt − k)/√v      λ = φ(z)/Φ(z)
t ← t ± P d λ/√v                       P ← P − P d dᵀP · λ(λ + z)/v
```

(`t`, `P`: gusto stimato e incertezza; `σ`: quanto una persona è incostante; `+` se sceglie A, `−` se sceglie B.) Si chiede
solo dove l'analisi è incerta **e** la differenza si sente.

Quante scelte servono: nella ricerca sugli apparecchi acustici 10–20 confronti per al massimo 4 parametri (12). Una
persona, ripetendo la stessa regolazione, si sposta di circa 2.8 dB (mediana, 41 utenti di apparecchi acustici) (13). Con
questi numeri, 12 scelte ideali su tre direzioni portano un'incertezza di 3 dB a circa 1.6 **[conto]**. Quindi al massimo 3–5
direzioni larghe, mai 31 fader. Non è un'idea nuova, e nessuno studio trovato mostra che batta una buona curva di partenza:
va provata, non promessa.

### 5.3 Parole

Una tabella curata di 20–30 parole, applicata rispetto a ciò che la registrazione ha davvero ("meno nasale" agisce dove
*questa* voce è nasale), con una manopola di quantità. Le persone non concordano abbastanza sul significato delle parole
perché una rete possa fare meglio.

## 6. Come entrerebbe nel plug-in

### 6.1 Prima un difetto da correggere, già nel plug-in di oggi

I fader dinamici (dalla 0.5.0) sommano le bande in parallelo, `y = x + Σ (K_k − 1)·BP_k(x)`, e ogni guadagno è calcolato come
se la banda fosse sola. Da sola va bene. Con bande vicine attive insieme no **[conto, dalla formula e dal codice; non ancora
misurato]**:

| Che cosa fanno i fader dinamici | Che cosa esce |
|---|---|
| tre fader vicini, tutti a −12 dB | circa −6.5, **−27**, −6.5 dB, con la polarità capovolta al centro |
| tre fader vicini, tutti a −6 dB | circa −10 dB al centro |
| tutti e 31 a +4 dB | circa +5.8 dB |

Il manuale diceva solo che le bande vicine "si sommano". I test provano una banda alla volta, quindi non se n'erano accorti.

La correzione naturale è far entrare i guadagni che si muovono nella curva che ZPBA **risolve già**: ai centri il risultato
torna esatto e la polarità non si capovolge. Una soluzione costa 76 µs (misurati); una ogni 5.3 ms vale circa l'1.4 % di un
core **[conto]**. Serve comunque, e WHO ed EXPECTED ne hanno bisogno più di tutti, perché muovono molte bande insieme.

### 6.2 Il disegno

```
audio ──► equalizzatore, con la curva fissa + i guadagni che si muovono (una sola soluzione ZPBA) ──► uscita
   └─► potenza delle 31 bande, Mid e Side ─► WHO (quote) / EXPECTED (atteso ±)      thread audio, nessun ritardo del suono
   └─► cattura 10–20 s ────────────────────► READER, ADVISOR, SIGNATURE, DUEL       thread di servizio, su richiesta
```

- **Facoltativo.** Tutto spento di serie. Spento non calcola niente e l'uscita resta identica al bit: lo controllano le 85
  baseline di oggi. Le sessioni vecchie non cambiano.
- **Il numero di versione del modello sta nella sessione**: una rete nuova non cambia il suono dei lavori vecchi.
- **Il calcolo si fa subito, alla fine di ogni passo.** Distribuirlo fino al passo dopo toglierebbe il picco con i buffer
  piccoli, ma raddoppierebbe il ritardo della decisione: ZYGOTE GATE lo ha provato e scartato.
- **Fase lineare.** La parte che si muove resta a fase minima, dopo il FIR, come i fader dinamici di oggi. In High l'audio
  esce circa 85 ms dopo l'ingresso: il guadagno va ritardato di circa 75 ms, e quei 75 ms sono ascolto in avanti.
- **Mid e Side con quote diverse** chiedono un kernel nuovo: oggi c'è un guadagno solo per banda.
- **Surround.** WHO vale per lo stereo. Nei formati con il canale centrale la voce sta di solito lì, e servirebbe piuttosto
  un posto "Centro" per i fader.
- **Frequenze di campionamento**: bande negli stessi hertz da 44.1 a 192 kHz, con la stessa risposta.
- Il motore di inferenza in C++, senza librerie esterne, esiste già nei plug-in ZYGOTE con rete e ha la stessa licenza.

## 7. Un addestramento veloce, su una RTX 2060

| Scelta | Perché |
|---|---|
| Il suono passa una volta sola nei filtri veri del plug-in e resta nella memoria della scheda come livelli di banda | circa 14 MB per ora di suono (READER) e 89 MB (WHO, quattro sorgenti) **[conto]**: nessun file letto durante l'addestramento |
| In dB equalizzare è sommare una curva; mescolare è sommare potenze più un termine incrociato casuale | ogni scena è nuova e costa quasi niente. Il termine incrociato conta nelle basse: va simulato e confrontato una volta con miscele vere |
| Si parte dalla soluzione in forma chiusa | la rete impara solo la differenza dalla formula |
| Memoria ricorrente diagonale | circa 8 volte più veloce da addestrare di una densa **[letteratura]** (14) |
| Più varianti in un solo passo | una rete piccola lascia ferma gran parte della scheda: più prove insieme dovrebbero costare poco più di una **[ipotesi]** |
| Un'insegnante che sente il futuro | aiuta tanto più quanto la rete è piccola: +1.10 dB con 30 mila pesi, quasi niente con 350 mila **[letteratura]** (15) |
| Tasso di apprendimento cercato per primo, media dei pesi scelta dopo la corsa | il tasso è la leva che pesa di più; la media scelta dopo non va indovinata prima **[letteratura]** (16) |

**Durata.** ZYGOTE DEESS ha addestrato due reti con questo metodo in 22 minuti e 36 secondi sulla stessa scheda. Per READER
e WHO insieme ci si può aspettare **tra 20 e 45 minuti**. È una stima: il numero esatto si dice dopo il pilota e prima di
chiedere il via.

## 8. Prima di qualunque addestramento

### 8.1 Fase 0: misure senza reti

Solo processore, stima di un quarto d'ora su tre core, su materiale già presente. **Parte soltanto quando il computer è libero
e con il sì del proprietario.** Le soglie sono fissate adesso, prima dei risultati.

| Misura | Che cosa dice | Si va avanti se |
|---|---|---|
| **F0.** Dispersione tra i lettori inglesi di LibriVox meno quella tra i parlanti di VCTK | quanto è grande il colore di una registrazione qualunque (`Σ_H`), da cui dipende tutto READER | il valore cambia meno di un terzo dividendo i lettori in due metà |
| **F1.** Quota vera su 50 canzoni a tracce separate, solo dove la sorgente suona, banda per banda, guadagni risolti insieme; e l'errore sull'audio rispetto al remix vero | quanto può separare WHO al massimo | voce a +4 dB: il resto sale almeno 1 dB meno, e l'errore è almeno 3 dB più basso, che con il miglior rivale senza rete (§3.2). Se la formula fa già tre quarti della strada, WHO si fa senza rete |
| **F2.** La stessa prova con la quota in ritardo di 5, 10 e 23 ms | quanto costa la latenza zero | a 10 ms si perde meno di un quarto del vantaggio |
| **F3.** Spettri medi delle voci, con la miscela di suoni tipo e con una regressione | quanto può capire READER | è spiegata almeno metà della varianza tra una voce e l'altra, su persone e raccolte mai viste. Si confrontano differenze di errori al quadrato: il colore proprio delle registrazioni si cancella |
| **F4.** Due riprese della stessa voce con parole diverse e stesso sforzo | uguagliare le riprese | almeno un terzo di errore in meno del Match EQ di oggi con 5–10 s |
| **F5.** Voci sane, e voci con difetti noti aggiunti, attraverso i fader dinamici | EXPECTED contro i modi Relative e Temporal di oggi | a parità di difetti presi, falsi interventi almeno dimezzati |
| **F6.** Duelli simulati con l'incostanza di una persona vera | DUEL | dopo 12 scelte la distanza dal gusto simulato scende di almeno un terzo |
| **F7.** Distanza simulata da 20 a 5 cm, e la stessa voce ferma che canta più forte | seguire chi si muove | errore sotto 2 dB tra 100 e 400 Hz; con la voce ferma si muove meno di 1 dB |
| **F8.** Proposte di ADVISOR su 10 registrazioni | se le proposte sono vere | ognuna migliora la misura che dichiara; la scelta della fase regge un ascolto alla cieca |

Se una riga non passa, quella funzione si ferma lì, senza addestrare niente.

### 8.2 Il pilota e i suoi cancelli

Il pilota è una corsa di pochi minuti con pesi da buttare. Serve a sapere **quanto la rete aiuta davvero**, quindi si misura
come frazione della strada tra il miglior metodo senza rete e il massimo trovato nella Fase 0.

| Rete | Deve |
|---|---|
| WHO | coprire almeno metà di quella strada; con il fader a +4 dB muovere meno di 0.5 dB dove la sorgente non suona; non far pompare il resto più di quanto faccia la quota vera; non perdere più di un quinto tra un genere e l'altro |
| READER | battere la miscela di suoni tipo di almeno il 10 %; peggiorare meno del 5 % delle registrazioni buone; dichiarare un ± all'80 % che contiene il vero tra il 75 e l'85 % delle volte, su almeno 100 registrazioni di persone diverse (con 20 persone anche una rete perfetta fallirebbe questa prova quattro volte su dieci) |

Poi decide l'orecchio, alla cieca. Le misure da sole hanno già ingannato, in un altro progetto.

### 8.3 Errori da escludere prima, non dopo

Presi da ciò che è andato storto negli altri progetti ZYGOTE e dalla revisione di questo studio:

1. **La risposta nascosta nella domanda.** Un colore aggiunto non deve potersi indovinare da `Z`.
2. **Le stesse persone da due parti.** Divisione per persona, autore e raccolta, mai per file.
3. **Il giudice che sbaglia.** Prima lo si prova con una rete finta che conosce la verità, con una che risponde sempre
   uguale e con una che non interviene mai.
4. **La rete che non impara a memoria** quattro scene: c'è un errore, e nessun addestramento lo rimedia.
5. **Fuori tempo.** La quota deve valere per l'istante in cui il guadagno agisce, non per il centro della finestra.
6. **Medie che nascondono**: si giudica dove la sorgente suona, banda per banda, non sulla canzone intera.
7. **Vero contro sintetico.** Voci registrate sopra strumenti generati insegnano a riconoscere il sintetico.
8. **Un errore che `a` e `b` non vedono.** A latenza zero un guadagno che si muove cambia anche la fase: ZYGOTE GATE, con
   guadagni perfetti ma molto più profondi, trovò un errore solo 8–10 dB sotto la voce. Va misurato sull'audio.
9. **Materiale scomodo**: silenzio digitale, continua, file tagliati a 16 kHz, MP3, registrazioni compresse o già
   limitate, voce sola, solo strumenti.
10. **Le soglie calcolate sulla potenza totale** mescolano le bande e fanno rientrare il colore: si calcolano su `Z`.
11. **Il tasso di apprendimento** che vince una prova breve è troppo alto per una corsa lunga.
12. **Il motore C++ contro Python** su canzoni intere, prima dell'addestramento.
13. **La memoria della scheda** misurata con un passo piccolo, e nessun altro programma che la usa.

## 9. Ordine proposto

1. **Correggere i fader dinamici vicini** (§6.1): è un difetto pubblicato e serve a tutto il resto.
2. **Fase 0**, quando il computer è libero.
3. Le parti senza rete che la superano: ADVISOR, EXPECTED con la formula, WHO con la formula, l'uguagliare due riprese.
4. Pilota delle reti che servono ancora, solo con ogni difetto noto già corretto.
5. Resoconto con i minuti esatti. L'addestramento vero parte **solo su ordine del proprietario**.
6. SIGNATURE e DUEL, che si appoggiano a READER.

Decisioni che spettano al proprietario, quando sarà il momento:

- **dati per WHO**: solo licenze libere, oppure anche dati non commerciali con i pesi distribuiti a parte, oppure tracce
  proprie;
- **un controllo per READER**: qualche minuto di voce ripresa insieme da due o tre microfoni, se il proprietario vuole farlo;
- **download**: quali raccolte e quanti GB;
- **brevetti**: le note restano private. Prima dell'uso commerciale di WHO e della corrispondenza con un riferimento serve
  il parere di un professionista.

## 10. Che cosa può smentire questo studio

- La sovrapposizione nelle canzoni vere è alta: allora WHO diventa un interruttore "c'è voce" più fine, e poco altro (F1).
- Una formula senza rete fa già quasi tutto: è una buona notizia, ma toglie senso alle reti (F1, F3).
- Sul parlato un bersaglio medio è già vicino alla migliore rete pubblicata: READER potrebbe aggiungere poco (F3).
- Un miglioramento di 1–2 dB per banda può non sentirsi.
- A 3 kHz la voce incontra rullante e piatti proprio dove l'esempio di WHO li vorrebbe distinti.
- Nessuna affermazione di superiorità sui concorrenti è possibile prima delle misure e degli ascolti.

## Fonti

Con **(r)** le cifre ricontrollate sulla pagina o sul testo originale. Le altre vengono da una lettura assistita: vanno
ricontrollate prima di citarle altrove.

1. Wierstorf et al. 2017, separazione e remix **(r)**: https://hagenw.github.io/pubs/wierstorf_et_al-2017-evaluation_of_source_separation_for_remixing.pdf
2. RT-STT 2025, separazione a 23 ms con 0.383 M di pesi **(r)**: https://arxiv.org/html/2511.13146v1
3. HS-TasNet 2024 **(r)**: https://ar5iv.labs.arxiv.org/html/2402.17701
4. Normalizzazione parziale per banda, classificazione di scene su microfoni diversi: https://ar5iv.labs.arxiv.org/html/2206.12513
5. Creative Commons sull'addestramento con opere NC **(r)**: https://creativecommons.org/using-cc-licensed-works-for-ai-training-2/ .
   Licenze **(r)**: Slakh2100 https://zenodo.org/records/4599666 ; E-GMD https://magenta.tensorflow.org/datasets/e-gmd ;
   StemGMD https://zenodo.org/records/7860223 ; VocalSet https://zenodo.org/records/1442513 ; GuitarSet
   https://zenodo.org/records/3371780 ; TinySOL https://zenodo.org/records/3685367 ; MUSDB18 https://sigsep.github.io/datasets/musdb.html ;
   MoisesDB https://github.com/moises-ai/moises-db ; Dagstuhl ChoirSet https://zenodo.org/records/4618287
6. Gaubitch et al. 2011, 2013, stima cieca del canale dalla classificazione dello spettro (solo risultato di ricerca):
   https://www.commsp.ee.ic.ac.uk/~ndg/papers/Gaubitch2011.pdf
7. Ohlmann, Kollmeier 2026, soglie per variazioni di spettro: https://books.publisso.de/en/journals/zaud/volume8/zaud000090
8. Batson, Royer 2019, Noise2Self: https://arxiv.org/abs/1901.11365 . Bersagli rumorosi: Lehtinen et al. 2018, Noise2Noise:
   https://ar5iv.labs.arxiv.org/html/1803.04189
9. Angelopoulos et al. 2022, controllo conforme del rischio: https://ar5iv.labs.arxiv.org/html/2208.02814
10. Moliner et al. 2026, equalizzazione automatica con embedding semantici **(r)**: https://arxiv.org/html/2607.23846v1
11. Steinmetz et al. 2022, trasferimento di stile degli effetti audio **(r)**: https://ar5iv.labs.arxiv.org/html/2207.08759
12. Nielsen et al., apprendimento attivo con confronti a coppie (solo risultato di ricerca): https://doi.org/10.1109/TASLP.2014.2377581
13. Ripetibilità della regolazione, 2026, non ancora sottoposto a revisione: https://www.medrxiv.org/content/10.64898/2026.06.11.26355463v1.full
14. Orvieto et al. 2023, ricorrenti lineari diagonali: https://ar5iv.labs.arxiv.org/html/2303.06349
15. Distillazione e grandezza della rete allieva: https://ar5iv.labs.arxiv.org/html/2309.08144
16. Karras et al. 2024, media dei pesi scelta dopo la corsa: https://ar5iv.labs.arxiv.org/html/2312.02696 ; fattori di velocità
    dell'addestramento: https://arxiv.org/html/2606.03681
17. Perdite proprie e loro pesi: Reid, Williamson, https://ar5iv.labs.arxiv.org/html/0912.3301
