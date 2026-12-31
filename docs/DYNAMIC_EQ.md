# Equalizzazione dinamica (0.8.0)

Una banda dinamica è una banda normale che si muove con la musica. La 0.8.0 ha un motore nuovo per farlo, le bande
**spettrali** (si muove solo ciò che sporge) e una **zona** sul grafico dove si vede e si tocca tutto: quando agisce, fin dove,
che cosa ascolta. Qui c'è come funziona e perché; il codice è in `Source/DSP/Dynamics`.

La regola resta quella di sempre: **la curva disegnata è il suono, in ogni istante** (§7).

## 1. In breve

| | 0.7.0 | 0.8.0 |
|---|---|---|
| soglia automatica | il livello della stessa banda sugli ultimi 3 s | il livello che la banda **dovrebbe** avere adesso, dato quanto è forte il resto: un passaggio più forte non è una sorpresa |
| rivelatore | un passa-banda, livello liscio in decine di millisecondi | segnale analitico, senza ondulazione: segue il suono in un ciclo o due e lascia pulito un tono fermo |
| tempi | attacco e rilascio a mano | automatici: seguono la frequenza e quanto dura l'evento; a mano se si vuole |
| legge | una retta di 6 dB | ginocchio morbido, rapporto da 1.1:1 in su |
| anticipo | no | nelle fasi che già ritardano il suono, la banda vede arrivare l'evento |
| che cosa ascolta | sé stessa, i vicini, la side-chain | in più, una regione qualsiasi dello spettro |
| bande spettrali | no | sì, a latenza zero |

Le bande fatte con la 0.7.0 suonano bit per bit come prima (§8).

## 2. La banda

Il filtro statico di guadagno G è seguito da un secondo filtro **della stessa forma, frequenza e Q**, il cui guadagno d va da 0
all'intervallo R. Due campane uguali di guadagni G e d valgono G + d al centro e metà ai bordi, come una campana sola di
guadagno G + d. Ogni banda è un filtro in serie, quindi due bande dinamiche vicine si sommano in dB come le statiche.

Il filtro mobile viene da una tabella di 33 progetti tra 0 e il primo multiplo di 6 dB oltre R, interpolata; si ricalcola ogni 32
campioni e in mezzo i coefficienti scorrono in linea retta. Dove due progetti vicini hanno sezioni diverse (shelf e tilt, verso l'alto
e vicino a 0 dB) non si interpola: si progetta il guadagno di quel momento, che è quello che il grafico disegna. A certi guadagni
l'adattamento delle sezioni passa da una soluzione a un'altra che suona uguale ma ha coefficienti lontani: farlo in un passo sarebbe un
clic (fino a −38 dBFS), quindi i coefficienti ci arrivano in qualche passo. Resta stabile perché lo stato della SVF
trapezoidale è affine nei suoi coefficienti e non espansivo in ogni progetto, quindi anche tra due progetti. Una banda tornata a
riposo è un passaggio esatto, bit per bit.

Frequenza, Q, intervallo e regione seguono la mano con un polo di 20 ms. Forma, pendenza, posizione e ingresso cambiano a riposo: la banda
ci torna in 6 ms e riparte. Lo stesso quando la frequenza **salta** di più di un'ottava da un istante all'altro (un altro preset, un
gradino dell'automazione): scorrendo fin là agirebbe su tutto quello che attraversa.

## 3. Il rivelatore

**Segnale analitico.** Due catene di filtri passa-tutto danno due copie dell'ingresso sfasate di 90° a ogni frequenza da circa
15 Hz a 15 Hz sotto metà della frequenza di campionamento (`PhaseSplitter`: il semibanda ellittico di Character spostato di un
quarto, 50 dB di reiezione). Per un tono `re² + im²` è il quadrato dell'ampiezza **in ogni istante**: non c'è l'ondulazione al
doppio della frequenza che di solito va lisciata via, e che costringe a scegliere tra un rivelatore lento e uno che distorce.

**Che cosa ascolta** (0 dB = un seno a fondo scala):

| forma | rivelatore |
|---|---|
| campana | due passa-banda uguali di Q = 0.6436 · Q (insieme hanno la larghezza a −3 dB della banda): 12 dB per ottava per lato, così i bassi forti accanto non contano |
| shelf | passa-basso o passa-alto di Butterworth del quarto ordine alla frequenza dello shelf |
| tilt | tutto il segnale |
| regione libera | passa-alto e passa-basso del quarto ordine ai suoi lati, 0 dB al centro anche se è stretta e fino in cima allo spettro |

Sulla posizione della banda (stereo: potenza media dei due canali; mid, side, sinistro, destro), sull'ingresso o sulla
side-chain. L'inviluppo di potenza ha un polo di 1.5 Q / f secondi, tra 0.3 e 60 ms.

**L'inizio.** Un filtro che si accende in mezzo a un suono forte legge per un attimo anche quello che non è suo. Quando una banda si
accende o cambia forma, posizione, ingresso, soglia o regione, il rivelatore riparte da zero e, finché non ha dimenticato come è
cominciato (10–200 ms secondo i suoi filtri), la banda **resta com'è**. Lo stesso quando cambia la latenza (un'altra fase, un FIR più
lungo): il rivelatore si trova a leggere un altro momento da un campione all'altro. Niente si muove solo perché è cominciato.

## 4. Quando e quanto agisce

### 4.1 Automatic

La domanda giusta non è "è forte?" ma "è più forte di quanto dovrebbe, sapendo quanto è forte il resto?". Il livello y della
banda si mette in regressione sul livello z del resto (media in dB delle ottave distanti almeno un'ottava dalla regione
ascoltata), con medie e covarianze che scorrono su 5 secondi:

    atteso = m_y + β (z − m_z),   β = cov(y, z) / var(z)  tra 0 e 1,   σ² = var(y) − 2 β cov(y, z) + β² var(z)

    soglia = atteso + max(2 dB, 0.6 σ) + offset

Quando tutto diventa più forte sale anche l'atteso, e la banda sta ferma; una sibilante o una nota che rimbomba, dove sale solo
quella regione, supera l'atteso. σ adatta la soglia a una traccia compressa come a una selvaggia. Mezzo secondo di evidenza
fittizia (β 0.5, σ 4 dB) rende sensati anche i primi istanti. I primi 0.15 secondi di suono si ascoltano soltanto, e finché si sa così
poco un livello molto più forte prende il posto di quello imparato: un suono che attacca non è un'impennata rispetto al proprio inizio.

**Le pause e gli attacchi** sono il punto difficile: le ottave basse ci mettono più di quelle alte ad arrivare, e all'inizio di una
parola il resto sembra ancora in silenzio, quindi la banda sembra di troppo. Per questo le ottave del resto salgono in un millisecondo
e scendono in due periodi; quelle più di tre ottave e mezza sotto la banda non contano; per i primi 40 ms dopo una pausa la soglia non
scende sotto il livello che la banda ha **di solito**, poi sempre meno (400 dB al secondo). Mentre il suono si spegne non si impara: serve
che l'insieme stia entro 20 dB dal suo forte recente, seguito in 5 ms, e le ottave entro 35. Quel "forte recente" si dimentica di 1.5
dB al secondo: anche dieci secondi di pausa con il rumore della stanza restano una pausa.

Quando la mano sposta la banda, quello che ha imparato altrove conta per 0.3 secondi.
**Offset** è quanto la mano alza o abbassa questa soglia: resta automatica.

### 4.2 Relative

Per le campane: il livello della banda ascoltata con Q doppio meno la potenza media di due bande ai lati, a
`s = max(1, 2 BW)` ottave, corretto perché il rumore rosa legga 0 dB:

    I(Q) ∝ ∫ (1 + 4 Q² sinh² x)⁻² dx,   correzione = 10 log10 (I(0.6436 Q) / I(1.2872 Q))

I due lati contano finché stanno dove c'è suono, tra 30 Hz e 16 kHz; nella mezza ottava prima di questi estremi un lato cede il
posto all'altro (e una banda così larga che escono tutti e due torna, un poco per volta, a tenerli agli estremi). Così il confronto è lo
stesso a ogni frequenza di campionamento e fino ai bordi dello spettro.

La soglia è di quanto deve sporgere, tra −24 e 24 dB, a qualunque livello d'ingresso. Una soglia negativa fa agire la banda
sempre, tranne quando manca: serve ai rinforzi che spariscono. Per le altre forme *Relative* è come *Automatic* con la distanza
scelta dalla mano.

### 4.3 Fixed

Un livello in dBFS.

### 4.4 La legge

`o` è quanto il livello supera la soglia. Con ginocchio K = 6 dB che comincia **alla** soglia (sotto, niente si muove):

    k(o) = o² / 2K  per 0 < o < K,   o − K/2  oltre
    y = s · k(o) / |R|,   s = 1 − 1/rapporto   (4:1 dà 0.75)
    d = R · r(y),   r(y) = y fino a 0.75, poi y − (y − 0.75)², 1 da y = 1.25

È continua con la sua derivata, mai più ripida di s, e un intervallo più grande non fa mai di meno. L'intervallo è usato tutto a
`K/2 + 1.25 |R| / s` sopra la soglia (o `√(2.5 K |R| / s)` se cade dentro il ginocchio): è la linea tratteggiata sul grafico (§6).

### 4.5 I tempi

Automatici: attacco 2.5 periodi (0.8–30 ms), rilascio 30 periodi (30–240 ms), più un secondo seguitore lento (attacco dieci
volte il rilascio, rilascio cinque volte, al più un secondo). Vince il più grande dei due: dopo un colpo la banda torna subito,
dopo qualcosa che è durato torna piano e non pompa. *Speed* li scala da 1/8 a 8 volte. A mano: attacco 0.5–200 ms, rilascio 5
ms–3 s. L'attacco non è mai più veloce del filtro che deve muoversi (`Q / 2πf`).

### 4.6 L'anticipo

In fase lineare e naturale il suono è già in ritardo; il rivelatore no. Ogni banda usa di quel ritardo solo ciò che le serve,
`1.6 · attacco + 0.3 / f + 0.4 / larghezza + un tick e mezzo`, e legge l'ingresso di quanto basta indietro. La latenza dichiarata
non cambia, e a latenza zero non c'è anticipo.

## 5. Bande spettrali

Una banda spettrale (*Spectral* nella ruota o nella lettura) non si muove tutta: **dentro la sua forma si muovono solo le
frequenze che sporgono**, ognuna per conto suo. Il resto della banda resta bit per bit dov'era, e non c'è latenza.

### 5.1 L'ascolto

Dodici canali per ottava, sulle note temperate: 440 Hz è uno di loro, il primo sta a 19.4 Hz e l'ultimo a 19.9 kHz. Ogni canale è un
risonatore complesso sul segnale analitico, due poli uguali, largo un dodicesimo d'ottava a −3 dB; la sua potenza si liscia su 40
periodi (5–250 ms). Un tono a metà strada tra due canali leggerebbe 3 dB in meno su tutti e due: dai vicini si riconosce che è un
tono solo e il livello torna al suo posto, così ogni nota conta uguale. Un canale che si aggiunge conta, per sé e per i vicini, dopo 25
periodi (10–300 ms): prima sente ancora il proprio inizio. A ogni passo di controllo ogni canale si
confronta con il suo **intorno**: la potenza media dell'ottava per lato, senza i due canali vicini. Così un parziale si misura con
gli altri parziali, non con le valli in mezzo.

| | un canale agisce quando supera |
|---|---|
| Automatic | l'intorno + 4 dB + offset |
| Relative | l'intorno + la soglia |
| Fixed | la soglia in dBFS, lungo una linea che scende di 1.5 dB per ottava, come fa la musica |

Legge e tempi sono quelli del §4, canale per canale. *1/3 Octave* e *1/6 Octave* allargano ogni azione ai canali vicini
(±4 e ±2, a parabola), *1/12 Octave* la lascia dov'è.

### 5.2 L'azione

Un filtro a campana per canale, in serie, largo 1.75/12 d'ottava tra i punti a metà guadagno: a quella larghezza la somma in dB
di campane uguali è piatta entro l'1 %. Le campane vicine si sovrappongono, quindi i guadagni si risolvono perché la **somma in
dB** valga a ogni canale quello che è stato chiesto c_i:

    Σ_j g_j ρ(i − j, g_j) = c_i

ρ è la risposta di una campana, per dB, a distanza i − j; si allarga un poco col guadagno, quindi la tabella ha una riga ogni
mezzo dB, più una coda esponenziale oltre i 14 canali. Si parte da `g_i = c_i |c_i| / Σ_j |c_j| ρ` e si corregge tre volte per
`c_i / somma`. Una regione intera sopra la soglia si muove quindi dell'intervallo (tra un canale e l'altro del 2–3 % in meno, mai
di più); un canale solo arriva a tutta la profondità.

### 5.3 Il disegno

Ogni campana è una sezione normale: il quadrato del modulo è un rapporto di polinomi in `sin²(ω/2)`
(`SpectralGrid::polynomials`). Il grafico prende i guadagni del momento e disegna quella risposta, non una stima.

## 6. La zona sul grafico

Scelta una banda dinamica, sullo spettro compare la sua zona. Le due linee stanno all'altezza a cui lo spettro disegnato vale quel
livello, quindi si legge a occhio quando la musica le tocca.

| oggetto | che cos'è | gesto |
|---|---|---|
| linea piena | dove la banda comincia ad agire | si tira; se la soglia è automatica resta automatica e si sposta l'offset. Doppio clic: automatica |
| linea tratteggiata | dove tutto l'intervallo è in uso | si tira: cambia il rapporto. Doppio clic: 4:1 |
| lati | la regione che la banda ascolta | si tirano: ascolta altrove. Doppio clic: sé stessa |
| linea che segue lo spettro | bande spettrali: la soglia di ogni canale | si tira in qualunque punto |
| freccia sopra il punto | l'intervallo | si tira |
| traccia nella lettura | gli ultimi secondi: livello, soglia, che cosa ha fatto | – |

Altri gesti: **Alt + tirare la curva** fa nascere una banda dinamica; **Alt + rotellina** cambia l'intervallo; **Ctrl + Alt +
rotellina** scambia guadagno fisso e intervallo, cioè "sempre" con "solo quando serve", lasciando fermo il punto d'arrivo;
*Swap*, nella lettura, scambia il posto a riposo e quello in azione. Le cuffie, a ripetizione: ciò su cui agisce, ciò che la fa
muovere, ciò che cambia.

## 7. Uno a uno, e misure

Le prove sono in `Tests/Unit/DynamicBandsTests.cpp`, `DynamicsDetailTests.cpp` e `Tests/Integration/SceneTests.cpp`.

| prova | risultato |
|---|---|
| suono contro curva disegnata, plug-in intero: bande dinamiche intere e spettrali insieme a taglio e shelf, in latenza zero, fase naturale e lineare, sette toni | entro 0.05 dB |
| una banda intera ferma a metà del suo movimento: 180 impostazioni a caso (campane, shelf, tilt, da 6 a 48 dB per ottava, 60 Hz–15 kHz, intervalli fino a 30 dB; 44.1, 48 e 96 kHz), ascoltate da 25 Hz a 20 kHz | entro 0.01 dB dalla curva disegnata |
| risposta delle bande spettrali contro quella che il grafico disegna, 44.1, 48 e 96 kHz | entro 0.03 dB |
| regione intera sopra la soglia, intervalli −28, −8, +5 dB, tre larghezze | l'intervallo, tra 0 e −3 % |
| legge del guadagno su un tono fermo, 60 Hz–12 kHz, sei livelli | entro 0.08 dB; il livello letto entro 0.1 dB |
| tre bande vicine a −12 dB | la somma in dB delle tre, entro 0.1 dB |
| livello di un tono nel segnale analitico, 20 Hz–19 kHz, 44.1–192 kHz | ondula meno di 0.08 dB |
| distorsione e rumore su un tono fermo, il peggiore di sei livelli sopra la soglia: 30 / 100 / 300 Hz, 1 / 8 / 14 kHz | −119 / −139 / −128 / −118 / −121 / −124 dB (0.7.0: −59 / −78 / −87 / −86 / −104 / −101 dB) |
| tutto sale di 9 dB per davvero | la banda si muove di 0.6 dB in media (0.7.0: 7.1 dB) |
| solo la regione della banda sale per 0.3 s | −8.7 dB su 10 |
| ritorno entro 2.5 dB dopo un colpo di 30 ms / dopo 1.5 s | 55 ms / 220 ms |
| primi 5 ms di un attacco sopra il livello a regime, latenza zero / fase lineare | 6.3 dB / 0.9 dB |
| rumore rosa a scatti di mezzo secondo, sette bande automatiche: movimento medio nei primi 50 ms dopo ogni pausa | al più 0.25 dB (0.7.0: fino a 2.6 dB) |
| lo stesso dal primo campione, dopo 25 s di silenzio, dopo 8 s con il solo rumore della stanza, in ogni fase | sotto 0.9 dB (0.7.0 e le prime versioni di questa: 3–7 dB) |
| accendere una banda, spostarla di colpo, cambiarle forma, posizione, soglia, regione o ingresso mentre suona altro; cambiare fase o lunghezza del FIR | non si muove (meno di 0.05 dB) |
| quindici cambiamenti mentre la banda agisce su un tono grave a −6 dBFS: il millisecondo più forte sopra 2 kHz | −76 dBFS o meno |
| una banda che passa piano per tutto il suo intervallo sopra un tono pulito: 98 campane, shelf e tilt, compresi i due casi peggiori | −66 dBFS o meno |
| *Relative* su rumore rosa, 72 casi da 40 Hz a 15 kHz, da 44.1 a 192 kHz | legge zero entro 0.45 dB |
| banda spettrale: lo stesso tono in ogni posto tra due canali | si muove uguale entro 0.55 dB (1/12), 0.35 (1/6 e 1/3) |
| riposo; silenzio | passaggio esatto bit per bit; mai attivata |
| blocchi dell'host diversi | stessi bit; nessuna allocazione |

**De-esser su voci vere** (quattro letture di LibriVox, banda a 7.5 kHz, Q 2.5, intervallo −6 dB; una sibilante è un istante in cui
4.5–12 kHz supera 100 Hz–2 kHz):

| | dentro le sibilanti | fuori |
|---|---|---|
| 0.7.0, automatica | −3.1, −3.0, −3.0, −3.8 dB | −1.4, −1.1, −0.5, −0.4 dB |
| 0.8.0, automatica, offset +3 dB (preset) | −4.2, −4.6, −3.1, −5.6 dB | −0.6, −0.7, −0.3, −0.7 dB |

## 8. Bande della 0.7.0

Sessioni e preset scritti con la 0.7.0 tengono il motore di allora (`BandDynamics`), bit per bit: tutte le bande, anche quelle ferme,
perché l'automazione della sessione può dare loro un intervallo più tardi. La lettura accanto al punto lo dice (*Update*): un clic
passa al motore nuovo. I tempi mai toccati diventano automatici, gli altri restano com'erano. Le bande nuove usano sempre il motore
nuovo, e anche una banda di allora che non si era mai mossa e riceve il suo intervallo dalla mano.

## 9. Scelte e limiti

- **Niente finestra, niente ritardo.** Le bande spettrali potevano essere un filtro a trasformata, più fine in alto, ma con decine di
  millisecondi di latenza e un pre-eco proprio. Il banco di risonatori e campane costa più conti e non ritarda niente.
- **Un dodicesimo d'ottava** non separa i parziali acuti di una voce bassa: lì una banda spettrale agisce su gruppi di
  parziali.
- **Il contrasto non è la sibilanza.** Una S è un rumore largo che non sporge dalla sua ottava: per togliere le S serve una banda
  dinamica intera, che nelle prove le distingue molto meglio. La banda spettrale serve al fischio dentro la S, alle risonanze, a
  far posto a una voce nella musica.
- La costanza dei tempi e le soglie sono state scelte su voce, canto e musica registrati, non su prove d'ascolto con altre
  persone.
