# Manuale d'uso — ZYGOTE EQ 0.8.0

ZYGOTE EQ è un equalizzatore che si usa **tutto sul grafico**, con il mouse. Non ci sono fader, manopole né pagine: ogni
banda è un punto, la curva che si vede è il suono che si sente. I testi dell'interfaccia sono in inglese; qui compaiono in
corsivo come appaiono.

## 1. Installazione

Copiare l'intera cartella `ZYGOTE EQ.vst3` in `C:\Program Files\Common Files\VST3\` (servono i diritti di amministratore) e
far ripetere la scansione dei plug-in all'host. Il plug-in appare come "ZYGOTE EQ" di "ZygoteCode", categoria Fx | EQ. La
versione Standalone (`ZYGOTE EQ.exe`) non richiede installazione.

## 2. In un minuto

1. **Doppio clic** sul grafico dove serve una banda. In mezzo nasce una campana; agli estremi uno shelf, o un taglio se si
   clicca in basso.
2. **Trascinare il punto**: a destra e a sinistra la frequenza, su e giù il guadagno.
3. **Rotellina** sul punto: più stretta o più larga (per un taglio: più o meno ripida).
4. **Tasto destro** sul punto: la ruota con le forme e tutto il resto.
5. Il punto si butta trascinandolo fuori dalla finestra, o con Canc. Ctrl + Z annulla.

**H** (o **?** in alto) mostra tutti i gesti sul grafico. Una riga in alto dice sempre che cosa si può fare dove sta il
mouse.

## 3. Creare una banda

- **Doppio clic** sul grafico: il punto nasce sotto il mouse, con quel guadagno.
- **Tirare la curva luminosa**: nasce una campana che segue la mano. Passandoci sopra appare un punto con il segno più.
- **Alt + tirare la curva**: nasce una campana che si muove con la musica (§5).
- **Tirare un picco dello spettro** su o giù: la banda si mette sul picco, larga quanto il picco.
- **Tasto destro** sul vuoto: la ruota delle forme; la scelta nasce in quel punto. Tenendo premuto, si può muovere verso la
  forma e lasciare: un solo gesto.
- **Disegnare** (*Sketch*, tasto **D**): si traccia la curva voluta a mano libera e le bande la seguono. Disegnare di nuovo
  sullo stesso tratto sostituisce le bande statiche che ci stanno dentro.

Ci sono 32 bande.

## 4. Modellare

| gesto | effetto |
|---|---|
| trascinare il punto, o la linea sottile della banda | frequenza e guadagno; nei tagli, in verticale, la risonanza |
| rotellina | larghezza (Q); nei tagli la pendenza |
| Ctrl + rotellina | guadagno |
| Alt + rotellina | intervallo dinamico |
| Ctrl + Alt + rotellina | da "sempre" a "solo quando serve": il guadagno fisso diventa intervallo, e viceversa |
| maniglie ai lati | larghezza: stanno dove la banda vale metà guadagno |
| Maiusc | passi dieci volte più fini |
| Alt mentre si trascina | una sola direzione |
| Ctrl mentre si trascina | larghezza |
| Alt + clic | banda spenta / accesa |
| Ctrl + Alt + clic, Alt + Maiusc + clic | forma successiva, pendenza successiva |
| doppio clic sul punto | scrivere: `2.5k -3 1.4` (frequenza, guadagno, Q), `A4`, `+3.5 dB`, `q2` |

**Forme**: *Bell*, *Low Shelf*, *High Shelf*, *Low Cut*, *High Cut*, *Notch*, *Band Pass*, *Tilt* (bassi e acuti in
direzioni opposte), *Flat Tilt* (una retta su tutto lo spettro), *All Pass* (solo fase). **Pendenze** da 6 a 96 dB per
ottava (campane, notch e passa-banda da 12, a passi di 12). **Posizione**: *Stereo*, *Mid*, *Side*, *Left*, *Right*: la
banda agisce solo lì e accanto al punto compare la lettera. Con bande poste su mid e side (o sinistro e destro) il grafico
disegna le due curve.

**La lettura accanto al punto** mostra i valori; la rotellina o un trascinamento verticale su un valore lo cambiano, il
doppio clic lo scrive. Un clic sulla nota accorda la banda alla nota più vicina; un clic su forma, pendenza, posizione,
*Dynamic* passa al successivo; le cuffie fanno ascoltare la banda, il simbolo di accensione la spegne, la croce la toglie.
Tasto destro su un valore: MIDI learn e valore abituale.

**La ruota** (tasto destro): dentro le forme, fuori posizione, dinamica, ascolto, inverti, dividi in mid e side, copia,
elimina. Passando su una forma se ne vede la curva tratteggiata prima di sceglierla; la rotellina cambia la pendenza.

**Più bande insieme**: Ctrl + clic aggiunge, Maiusc + clic prende tutte quelle in mezzo, un riquadro sul vuoto prende
quelle dentro, Ctrl + A tutte. Ogni gesto vale per tutta la selezione. Ctrl + C, X, V, D copiano, tagliano, incollano (anche
in un'altra istanza) e duplicano. Tab passa alla banda successiva, le frecce la spostano.

## 5. Bande dinamiche

Una banda dinamica si muove con la musica: *Dynamic* nella lettura o nella ruota, si tira la **freccia** sopra il punto, oppure
**Alt + tirare la curva**. La lunghezza della freccia è l'**intervallo**: quanto la banda si sposta quando agisce (in giù taglia, in
su amplifica). L'area tratteggiata mostra dove può arrivare, l'anello attorno al punto quanto sta agendo, la linea luminosa la
curva di adesso.

**La zona sullo spettro**, della banda scelta:

- **linea piena**: dove la banda comincia ad agire. Si trascina in su e in giù;
- **linea tratteggiata**: dove tutto l'intervallo è in uso. Avvicinarla rende la banda più decisa, allontanarla più morbida (è il
  rapporto: 2:1, 4:1…). Doppio clic: 4:1;
- **lati**: che cosa la banda ascolta. Si trascinano per farla comandare da un'altra regione (un taglio sui bassi che scatta quando
  arrivano le S, per esempio). Doppio clic: di nuovo sé stessa.

**Quando agisce** (nella lettura, un clic passa al successivo):

- ***Automatic***: quando la banda è più forte di quanto dovrebbe, sapendo quanto è forte tutto il resto. Un ritornello più forte non
  la fa scattare, una sibilante sì, a qualunque livello di registrazione. Trascinando la linea si sposta quanto prima o quanto
  dopo: resta automatica.
- ***Relative***: quando sporge rispetto ai suoi vicini, di quanto indica *over*: per le risonanze. Una soglia negativa la fa agire
  sempre tranne quando la banda manca.
- ***Fixed***: quando supera un livello in dBFS.

**I tempi** sono automatici (*Auto times*): veloci dopo un colpo, lenti dopo qualcosa che è durato, più rapidi in alto. La rotellina su
*×1.0* li accelera o rallenta. Un clic su *Auto times* li mette a mano (*By hand*): *in* attacco, *out* rilascio. In fase naturale e
lineare la banda vede arrivare l'evento un attimo prima.

***Spectral***: dentro la banda si muovono **solo le frequenze che sporgono**, ognuna per conto suo, larghe un terzo, un sesto o un
dodicesimo d'ottava. La linea segue lo spettro e si trascina in qualunque punto. Per fischi, risonanze che cambiano con le note, o
per far posto a una voce nella musica con *Side-chain*. Per le S intere va meglio una banda dinamica normale.

*Side-chain* fa ascoltare alla banda l'ingresso laterale (la voce per far spazio nella musica, la cassa per il basso). *Swap* scambia
il posto a riposo con quello in azione. La **traccia** nella lettura mostra gli ultimi secondi: il livello, la soglia, che cosa ha
fatto. *Update* compare sulle bande fatte con la 0.7.0, che suonano come allora: un clic e passano alla dinamica nuova.

## 6. Ascoltare

- **Alt tenuto sul vuoto**: si sente solo la zona sotto il mouse; muovendo si esplora, la rotellina la stringe.
- **Tasto centrale su un punto**: solo quello su cui agisce la banda, finché si tiene premuto.
- **Cuffie** nella lettura, a ripetizione: ciò su cui la banda agisce, ciò che la fa muovere, ciò che cambia, di nuovo tutto.
- ***Delta*** in basso: solo ciò che l'equalizzatore cambia.

Esc rimette l'ascolto normale.

## 7. Vista

- Rotellina sulla scala delle frequenze: zoom attorno al mouse; trascinandola ci si sposta; doppio clic: tutto. Con nessuna
  banda scelta la rotellina fa zoom anche sul grafico.
- Rotellina (o trascinamento) sulla scala dei guadagni: 3, 6, 12, 18, 30 dB; doppio clic: quanto basta. Il grafico si
  allarga da solo quando una banda esce.
- *Piano*: tastiera sotto il grafico, con i tasti delle bande illuminati.
- **Colonna a sinistra**: livello d'ingresso; la rotellina (o un trascinamento) regola il guadagno prima della curva, doppio clic 0 dB.
- **Colonna a destra**: livello d'uscita. Con il mouse sopra: loudness momentanea, breve e integrata, picco vero. La rotellina
  regola l'uscita, un clic azzera picco e loudness.

***Analyzer***: uscita, ingresso, side-chain, linea dei massimi, *Freeze*, risoluzione, smussamento, velocità, inclinazione,
scala; *Keep this moment to compare* tiene lo spettro di adesso come linea tratteggiata; *Compare with* mostra un'altra
istanza di ZYGOTE EQ dello stesso host, in rosso dove copre questa; fase e ritardo di gruppo della curva.

## 8. La barra in basso

| comando | |
|---|---|
| *Zero Latency* / *Natural Phase* / *Linear Phase* | vedi §9 |
| *Clean* / *Subtle* / *Warm* / *Tape* | saturazione di tipo analogico dopo la curva; la rotellina regola la spinta |
| *Sum* / *Proportional* / *Exact* | come si sommano le bande vicine: ognuna il suo filtro; larghe per i piccoli movimenti e strette per i grandi; la curva passa esattamente per ogni punto |
| *Sketch*, *Advise*, *Assist*, *Match*, *Delta*, *Piano* | §3, §10, §10, §11, §6, §7 |
| *Scale* | forza di tutta la curva, 0–200 % (rotellina, trascinamento, doppio clic per 100 %) |
| *Auto Gain* | tiene uguale la loudness mentre la curva cambia: dalla curva, oppure dalla musica che suona |
| *Out* | guadagno d'uscita |
| accensione | equalizzatore spento, senza clic e con la stessa latenza |

## 9. Fase

- ***Zero Latency***: nessun ritardo, la fase di un equalizzatore analogico.
- ***Natural Phase***: modulo e fase analogici fino all'ultima ottava, 64 campioni di ritardo (1.3 ms a 48 kHz).
- ***Linear Phase***: nessuno sfasamento, più ritardo: metà della lunghezza del filtro, da 5.3 a 341 ms a 48 kHz. Più è
  lungo, più è preciso sui bassi. I movimenti forti a bassa frequenza introducono pre-eco: confrontare a orecchio.

La latenza è comunicata all'host. In fase naturale e lineare il grafico disegna la risposta **misurata** sul filtro che
suona. Le bande dinamiche si muovono sempre senza ritardo proprio.

## 10. Advise e Assist

Niente reti, niente che esca dal computer: il plug-in ricorda gli ultimi venti secondi di suono (solo con la finestra aperta) e li
misura. Quello che propone **si sente e si vede subito**, ma non è scritto da nessuna parte finché non si tiene.

***Advise*** apre un menu con tre aiuti:

- ***Try settings and propose the best***: cerca che cosa disturba (rimbombo sotto il suono, ronzii e fischi, risonanze fisse, S dure e
  note che rimbombano, troppo fango o asprezza), prova una quarantina di impostazioni sul suono vero e propone le migliori. Sul
  grafico compaiono i punti in attesa, ognuno con il suo perché; **un clic su un punto (o Canc) lo lascia fuori**. *Before* e *After*
  confrontano a parità di volume. ***Keep*** (Invio) le trasforma in bande normali, in un solo passo di annullamento, e regola *Out* perché
  il volume resti quello che si sentiva; ***No, thanks***
  (Esc) le toglie. Su una buona registrazione dice che non c'è niente da correggere: è una risposta vera. Se il plug-in è in
  fase lineare e la curva non ne ha bisogno, propone anche *Zero Latency*.
- ***My sound***: si danno tre o più brani finiti che suonano come si vuole (dal menu, o **trascinandoli sul grafico**), con un nome.
  *Bring this sound closer* propone le bande che avvicinano la traccia a quei brani, solo dove quei brani sono d'accordo tra
  loro; *Show it over the spectrum* li disegna come un nastro dietro allo spettro.
- ***Which one sounds better?***: due suoni ugualmente forti, A e B, con la curva nascosta. Il mouse sopra uno lo fa sentire, un clic lo
  sceglie; *I hear no difference* è una risposta. Al più dodici scelte: le ultime due mettono la curva trovata contro il suono com'è, e
  solo se vince tutte e due le volte viene proposta, con quanto ne è sicuro. Il gusto resta per la volta dopo (*Forget what I chose
  before* lo cancella).

***Assist*** è lo stesso orecchio sempre acceso: ogni pochi secondi segna sul grafico quello che disturba. Passando su un segno se ne
legge il motivo; un clic mette la banda.

Sono suggerimenti: un basso è giusto che abbia molti bassi. Come funzionano: `ADVICE.md`.

## 11. Match

Menu *Match*, in tre passi: **il riferimento** (un file audio, la side-chain, oppure questa traccia mentre suona il brano di
riferimento), **il suono da cambiare** (questa traccia), **la curva** (quantità, dettaglio, *Make the bands*). La curva
voluta appare tratteggiata, con due lati da trascinare: fuori da lì il match non tocca niente. *Largest change* limita quanto può
muovere. *Make the bands* la trasforma in al più otto bande normali, in un solo passo di annullamento.

## 12. Preset, A/B/C, annulla

- **Nome del preset**: menu per categorie; la rotellina li scorre. *Browse, search and preview* apre l'elenco accanto al
  grafico, che si restringe: un clic fa sentire e vedere il preset, doppio clic o *Load* lo tiene, Esc rimette tutto com'era.
  Stella: preferiti. Freccia in giù: salva.
- **A, B, C**: tre curve. Tasto destro: copia, conserva, stessa loudness per tutte e tre. La striscia sotto fonde una
  nell'altra.
- **Annulla e ripeti**: frecce in alto, Ctrl + Z / Ctrl + Y; tasto destro: la cronologia con i nomi. Un gesto è un passo; lo sono anche
  un preset e il passaggio da A a B: annullandolo si torna ad A.

## 13. Finestra e aspetto

Il bordo in basso a destra ridimensiona; il pulsante con le due frecce ha le misure pronte e *Fill the screen*. Menu (tre
righe): grandezza dell'interfaccia 75–200 %, colori adatti al daltonismo, suggerimenti e animazioni, chi disegna (scheda
video o processore, con le immagini al secondo). Le preferenze valgono per tutte le istanze.

Il disegno segue la frequenza del monitor. Quando il mouse è altrove da qualche secondo, su monitor da 100 Hz in su, rallenta
circa a metà per lasciare il processore alla musica; in silenzio si ferma del tutto.

**Tastiera e accessibilità**: Tab e frecce scelgono e muovono le bande; ogni parametro resta disponibile nella vista generica
dell'host, per automazione, controller e lettori di schermo.

## 14. Surround

Su tracce fino a 16 canali (5.1, 7.1.4, 9.1.6, Ambisonics…) ogni coppia stereo è equalizzata come una traccia stereo e ogni
altro canale (centrale, LFE) da solo, con le stesse bande. Un canale solo fa parte del segnale mid: le bande poste su side,
sinistro o destro non lo toccano. Livelli collegati, una sola latenza.

## 15. Sessioni e preset delle versioni precedenti

Fino alla 0.6.0 ZYGOTE EQ era un equalizzatore grafico a fader. Le vecchie sessioni e i vecchi preset si **aprono da soli**:
la curva dei fader diventa un gruppo di bande libere (al più qualche decimo di dB di differenza), passa-alto e passa-basso
diventano tagli, bande adattive e fader dinamici diventano bande dinamiche. L'automazione dei singoli fader non esiste più,
perché i fader non esistono più: i nuovi parametri sono quelli delle bande (*Band 1 Frequency*, *Band 1 Gain*…). Un progetto
che dipende da quell'automazione va tenuto sulla 0.6.0.

Le sessioni della **0.7.0** suonano uguali bit per bit, comprese le bande dinamiche: tengono la dinamica di allora finché non si tocca
*Update* nella loro lettura.

## 16. Limiti

Fase mista e fase lineare multirate non sono offerte finché non è fatta una verifica legale dei brevetti collegati. Le
soglie dei consigli sono misurate su 187 registrazioni di voce, canto e musica: per suoni fuori dal comune l'Advisor dice poco o
niente. Non sono ancora state fatte prove d'ascolto con altre persone né prove in una serie di DAW. Non ci sono versioni per macOS né AAX. Vedere
`DEVELOPMENT_ROADMAP.md`.
