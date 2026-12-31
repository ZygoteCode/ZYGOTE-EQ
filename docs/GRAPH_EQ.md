# L'equalizzatore che si suona sul grafico

Questo documento è il progetto dell'interfaccia e del suo legame col suono. La versione 0.7.0 ha tolto tutto quello che
c'era prima (fader, manopole, pagine dei parametri) e ha lasciato un solo oggetto: **il grafico**. Ogni banda è un punto; tutto
si fa con il mouse sul grafico. La 0.8.0 ci ha messo sopra la dinamica (`DYNAMIC_EQ.md`) e i consigli (`ADVICE.md`), senza
aggiungere una pagina.

## 1. Le regole

1. **Un solo piano.** Niente pagine, niente manopole, niente fader. Le due barre sopra e sotto contengono solo scelte che
   non sono una curva (preset, confronto, fase, analizzatore, uscita).
2. **La curva disegnata è il suono, 1:1.** Il grafico non illustra il filtro: calcola la risposta dagli stessi coefficienti
   che suonano, o dai tap misurati del FIR in fase lineare e naturale, più quello che le bande dinamiche fanno in
   quell'istante. Quando nulla si muove, disegno e suono coincidono (§4).
3. **La mano comanda.** Un punto trascinato non ha ritardi né molle: sta sotto il mouse. Le animazioni riguardano solo
   quello che cambia da sé (preset, annulla, comparsa e scomparsa di una banda).
4. **Niente aspetta.** L'immagine è fatta dalla scheda video alla frequenza del monitor, su un thread suo che legge i
   parametri da variabili atomiche: un'interfaccia dell'host lenta non la ferma, e l'audio non aspetta mai il grafico.

## 2. Che cosa si vede

- **Curva totale**: linea luminosa, del colore della frequenza (bassi caldi, acuti viola); dove non cambia nulla resta
  quieta. Con bande dinamiche la linea luminosa è la risposta di adesso, quella sottile la risposta a riposo.
- **Bande**: area colorata, linea sottile propria, punto di vetro. Anello che si riempie: quanto agisce una banda dinamica.
  Lettera accanto al punto: M, S, L, R.
- **Maniglie** della banda scelta: due ai lati (larghezza, a metà guadagno), una freccia (intervallo dinamico) e, per una banda
  dinamica, la **zona** sullo spettro: dove comincia ad agire, dove l'intervallo è tutto in uso, che cosa ascolta. Per una banda
  spettrale la linea segue lo spettro, canale per canale.
- **Lettura** accanto al punto: frequenza, nota, guadagno, Q, forma, pendenza, posizione, dinamica (con la traccia degli ultimi
  secondi), ascolto, acceso, elimina. Si mette dove copre meno (§6.4).
- **Consigli**: le bande proposte sono punti in attesa, con il loro perché; una scheda con *Before*, *After*, *Keep*, *No, thanks*.
- **Spettro** dell'uscita (e, dietro, dell'ingresso), misurato di nuovo per ogni immagine (§5); a richiesta la linea dei
  massimi, la side-chain, un'altra istanza (in rosso dove copre questa), un momento tenuto per confronto, una firma, la fase o
  il ritardo di gruppo della curva.
- **Misuratori**: ingresso a sinistra, uscita a destra, ognuno con il suo guadagno sulla rotellina; con il mouse sopra, tutte le
  letture: loudness momentanea, breve e integrata, picco vero, guadagno d'uscita e automatico.
- **Bandierine** sulle due scale: frequenza e nota, guadagno sotto il mouse.

## 3. I gesti

| gesto | effetto |
|---|---|
| doppio clic sul grafico | nuova banda sotto il mouse; la forma segue il posto: agli estremi taglio (sotto 0 dB) o shelf, in mezzo campana |
| tirare la curva; con Alt | nuova campana che segue la mano; una che si muove con la musica |
| tirare un picco dello spettro | banda larga quanto il picco (punti a metà altezza) |
| trascinare un punto, o la linea di una banda | frequenza e guadagno; per i tagli in verticale la risonanza |
| rotellina | larghezza (Q); per i tagli la pendenza |
| Ctrl + rotellina, Alt + rotellina | guadagno, intervallo dinamico |
| Ctrl + Alt + rotellina | guadagno fisso contro intervallo: "sempre" diventa "solo quando serve" |
| maniglie laterali, freccia | larghezza, intervallo dinamico |
| linee e lati della zona | soglia, rapporto, regione ascoltata |
| rotellina sui misuratori | guadagno d'ingresso, d'uscita |
| Maiusc / Alt / Ctrl mentre si trascina | passi fini (1/10) / una sola direzione / larghezza |
| tasto destro (clic, oppure premi–muovi–lascia) | menu a ruota: forma, posizione, dinamica, ascolto, inverti, dividi, copia, elimina; rotellina: pendenza |
| tasto destro sul vuoto | aggiunge la forma scelta in quel punto; disegno, incolla, annulla |
| doppio clic su un punto o su un valore | scrivere: `2.5k -3 1.4`, `A4`, `+3,5 dB`, `q2` |
| clic, Ctrl + clic, Maiusc + clic, riquadro | selezione; i gesti agiscono su tutta la selezione |
| Alt + clic; Ctrl + Alt + clic; Alt + Maiusc + clic | banda spenta/accesa; forma successiva; pendenza successiva |
| Alt tenuto sul vuoto; tasto centrale su un punto | si sente solo quella zona; solo quella banda |
| punto lasciato fuori dalla finestra, Canc | elimina |
| D | disegno a mano: le bande seguono il tratto |
| file audio lasciati sul grafico | il plug-in ne impara il suono (firma) |
| Invio, Esc su una proposta; Canc su un suo punto | tenere, rinunciare; lasciare fuori quel punto |
| rotellina e trascinamento sulle scale, doppio clic | zoom, spostamento, vista intera |
| Ctrl + A, C, X, V, D, Z, Y; Tab; frecce; Esc; H | tutte, copia, taglia, incolla, duplica, annulla, ripeti; banda successiva; ritocchi; chiudi; guida |

Una rotazione della rotellina o un trascinamento sono **un solo passo** di annullamento; lo sono anche un preset, il cambio di curva
A/B/C (annullandolo si torna all'altra curva) e l'esclusione. Mentre il mouse sta fermo la rotellina continua ad agire sulla stessa
banda anche se il punto si allontana, e sullo stesso valore della lettura anche se la riga si sposta. Un doppio clic il cui primo clic
ha già fatto qualcosa non fa altro.

Regole scelte: il guadagno di uno shelf si vede a metà (il punto sta sulla curva, dove il filtro vale metà guadagno) e il
punto di un taglio sta a 20 log10 Q, cioè sulla curva anche lui. Il grafico si allarga da sé (3, 6, 12, 18, 30 dB) quando un
punto ha bisogno di spazio e si restringe solo su richiesta.

## 4. Uno a uno

Per una curva a riposo `y(f)` disegnata e `|H(f)|` misurata sull'audio:

- **Latenza zero.** `EqDesign` progetta le sezioni; il processore le realizza come SVF, il grafico ne calcola il modulo
  (`BandDesign::digitalPower`). Stessi coefficienti, stesso `double`.
- **Fase lineare e naturale.** Il thread che progetta il FIR ne misura la risposta sui tap che suonano (1024 frequenze e,
  esattamente, ogni banda). Il grafico disegna la curva analogica di progetto più la differenza misurata, così le bande
  strette tengono il loro picco anche tra due punti della griglia.
- **Bande dinamiche.** Il guadagno del momento arriva dal processore a ogni blocco; il grafico disegna il filtro di quel
  guadagno, lo stesso che suona. Per le bande spettrali arrivano i guadagni di tutte le campane strette, e il grafico ne
  moltiplica le risposte (`SpectralGrid::polynomials`).
- **Anteprime.** Consigli e duello suonano da una copia delle bande (`heardParameters`): il grafico legge la stessa. Un preset provato
  nel browser è invece nei parametri, e chiudendo senza tenerlo torna tutto com'era.
- **Bande che saltano.** Se il plug-in smette di suonare o un'altra banda prende il posto di una, il movimento disegnato resta dentro
  l'intervallo di quella che c'è.
- **Tra un punto e l'altro** la linea è un segmento. I punti sono ogni due pixel, più quelli esatti di ogni banda, più tutti
  quelli che servono dove la curva piega: la distanza dalla curva vera resta intorno a un centesimo di dB.

Prove (`Tests/Integration/SceneTests.cpp`, attraverso il plug-in intero): risposta all'impulso del suono contro la curva
disegnata, impostazioni casuali, 44.1, 48 e 96 kHz: **sotto 0.05 dB** ovunque la curva stia sopra −48 dB e **sotto 0.01 dB**
alla frequenza di ogni banda; lo stesso limite in fase lineare e naturale e, separatamente, per mid, side, sinistro e
destro; una banda dinamica con un tono sotto, dentro e sopra il ginocchio: 0.06 dB; bande dinamiche intere e spettrali che
lavorano insieme, in ogni fase: 0.05 dB. (Uno spessore di linea vale circa 0.1 dB.)

Durante un movimento il suono segue i parametri con un polo da 20 ms e il grafico con la mano: le due cose si ritrovano in
meno di un decimo di secondo.

## 5. Lo spettro

`LiveSpectrum` fa una misura nuova per ogni immagine, non un disegno che scivola tra poche misure.

- Tre trasformate di Hann sugli ultimi N, N/2 e N/4 campioni (N = 8192 a 48 kHz, regolabile): bassi risolti, acuti veloci;
  si passa dall'una all'altra in mezza ottava.
- Ogni pixel legge la **potenza della banda** intorno alla sua frequenza (1/12 d'ottava, almeno tre bin), divisa per la
  banda di rumore della finestra: un seno a fondo scala legge 0 dB a ogni frequenza, il rumore legge uguale con qualunque
  finestra. Prova: entro 0.5 dB da 60 Hz a 15 kHz, da 44.1 a 192 kHz.
- Salita in circa 12 ms, discesa lineare in dB al secondo, linea dei massimi che aspetta un secondo. Inclinazione
  predefinita 4.5 dB per ottava (la musica appare piana), riferita alla densità: i livelli sono per bande di larghezza
  proporzionale, che da sole salgono di 3 dB per ottava rispetto alla densità, quindi il disegno alza di `(inclinazione − 3) ·
  log2(f / 1 kHz)`. Fino alla 0.7.0 quei 3 dB erano contati due volte e lo spettro pendeva troppo verso l'alto. Soglie, zone e
  spettri di altre istanze usano la stessa scala.

## 6. Come è fatto

### 6.1 Moduli

| file | compito |
|---|---|
| `Source/Render/` | triangoli (`DrawList`), caratteri e profili di luce in una sola texture (`Atlas`), scheda video (`GlRenderer`), processore (`SoftwareRenderer`) |
| `Source/UI/GraphScene*` | l'immagine: scivolamenti, curve, spettro, punti, effetti |
| `Source/UI/GraphInteraction`, `GraphAdvice` | i gesti e le proposte: non conoscono finestre, quindi si provano senza schermo |
| `Source/UI/GraphView` | la finestra: passa il mouse, pubblica lo stato, tiene il ritmo |
| `Source/UI/GraphState.h` | quello che il thread dei messaggi dice a chi disegna; geometria comune a disegno e mouse |

### 6.2 Un'immagine

Tre strati: scena (somma luci, poi alone), vetro (mostra la scena sfocata sotto di sé), testi. Tutto è fatto di triangoli
con un solo modo di fusione, `colore + (1 − alfa) · sfondo`: una luce ha alfa 0 e si somma, una vernice copre. La scena si
disegna in virgola mobile a 16 bit; cinque livelli di sfocatura danno l'alone e il vetro; un ginocchio morbido sopra 0.8 e
una retinatura di mezzo livello evitano bruciature e gradini. Lo stesso elenco di triangoli va alla scheda video e al
disegno col processore.

### 6.3 Ritmo e costo

Misure sulla macchina di sviluppo (RTX 2060, Ryzen 5 3600, monitor a 200 Hz, 1200 × 700, `zygote_eq_ui_snapshot … gpu`):

| situazione | immagini al secondo | tempo per immagine |
|---|---|---|
| sei bande, una dinamica che lavora, spettro | 200 | 1.4–1.6 ms |
| tre plug-in aperti, uno ridimensionato e uno riaperto di continuo | 146–187 ciascuno | 1.9–2.6 ms |
| silenzio e mouse fermo | 0 (il disegno riposa) | – |
| 32 bande tutte in movimento (solo il calcolo della scena) | – | 3.5 ms |

Con il mouse altrove da qualche secondo e un monitor da 100 Hz in su si disegna circa un aggiornamento sì e uno no: lo
spettro resta fluido e il processore resta alla musica. Senza OpenGL 3.2 (o su richiesta: menu, *Drawn by*) disegna il
processore, circa 25 volte al secondo.

### 6.4 La lettura accanto al punto

Otto posti candidati attorno al punto; ognuno ha un costo: altri punti coperti, maniglie e zona coperte, tratti di curva coperti,
distanza, spazio tolto dai bordi; il posto attuale ha uno sconto, così non salta. Resta ferma mentre il mouse è sopra di
lei. Prova: 300 bande casuali, mai sopra il proprio punto, mai fuori dal grafico.

## 7. Come si prova

- `Tests/Integration/GraphTests.cpp`: ogni gesto sul plug-in vero, senza finestra; 6000 gesti a caso.
- `Tests/Integration/GraphDetailTests.cpp`: i casi difficili trovati da una revisione indipendente, uno per prova.
- `Tests/Integration/SceneTests.cpp`: l'uno a uno, l'assestamento, il riposo, i triangoli, i caratteri a ogni scala.
- `zygote_eq_ui_snapshot`: fotografie dell'editor in ogni stato, passando per gli stessi gesti; stati `gpu…` con la scheda
  video su un desktop nascosto.
- `zygote_eq_host_check`: il VST3 compilato dentro un host, su un desktop nascosto, con messaggi del mouse di Windows:
  doppio clic, trascinamento, rotellina, menu a ruota, finestra chiusa e riaperta mentre suona.

Le immagini si rileggono solo da memoria del programma: mai da una finestra o dallo schermo.
