# Teoria DSP di riferimento

Sintesi delle basi teoriche su cui poggia ZYGOTE EQ, con le fonti raccolte nella fase di ricerca
(`docs/research/research_notes/Ricerca tecnica ZYGOTE EQ/` e `docs/RESEARCH.md`). Le parti specifiche di ZYGOTE EQ sono
in `MATHEMATICAL_MODEL.md` e `FILTER_DESIGN.md`.

## 1. Equalizzatori grafici

Un equalizzatore grafico assegna a ogni banda una frequenza fissa e uno slider di guadagno. Tutte le architetture
sommano le bande (in serie, in dB, o in parallelo); cambiano la forma della banda e la definizione della larghezza:

- **Q costante**: la larghezza della banda non cambia con il guadagno; tra bande vicine sollevate restano ondulazioni;
- **proportional-Q**: la banda si stringe al crescere del guadagno; movimenti piccoli sono larghi, e due slider vicini
  si sommano (Rane: due slider adiacenti a +6 dB danno circa +9 dB);
- **compensazione dell'interazione**: la risposta viene costretta a seguire gli slider (precedenti: ACGE e SGE in
  letteratura; Rane Perfect-Q, TC 1128, Lake Contour nei prodotti; Waves GEQ offre un modo "Modern" a sommità piatta
  accanto a quello proportional-Q).

Centri delle bande: preferibilmente IEC 61260-1 in base dieci con etichette nominali ISO 266; il set a 15 bande da
25 Hz a 16 kHz è una convenzione industriale, non uno standard. Un precedente storico di accuratezza pubblicata: lo
UREI 527-A dichiarava gli slider precisi entro 1 dB fino a ±5 dB ed entro 1.5 dB fino a ±10 dB.

## 2. Filtri IIR e trasformata bilineare

La trasformata bilineare mappa l'intero asse delle frequenze analogiche nell'intervallo 0…Nyquist: ogni filtro
progettato così ha guadagno forzato a Nyquist (0 dB per una campana), e le campane sopra qualche kHz vengono strette e
deformate a 44.1/48 kHz ("cramping"). Rimedi: oversampling, progetti con guadagno prescritto a Nyquist (Orfanidis 1997),
progetti "matched" (Vicanek 2016), approcci di Massberg (2011) per i passa-basso. ZYGOTE EQ adatta ogni sezione al
modulo analogico ai minimi quadrati, esatto in continua e alla frequenza della banda (`FILTER_DESIGN.md` §2.4).

Strutture: in double precisione le forme dirette bastano per filtri fissi, ma in float le sezioni a bassa frequenza
perdono molto rapporto segnale/rumore (le note riportano 37–61 dB di SNR per una campana a 30 Hz contro 107–109 dB della
SVF); con coefficienti variabili nel tempo le forme dirette possono diventare instabili anche se ogni insieme di
coefficienti è stabile, mentre la SVF trapezoidale non amplifica il proprio stato.

## 3. FIR, fase lineare e fase mista

Un FIR simmetrico ha fase lineare (ritardo costante) ma richiede lunghezze proporzionali alla risoluzione desiderata in
bassa frequenza e introduce pre-ringing; la fase minima si ricava dal modulo con il metodo del cepstrum reale (FFT
abbastanza lunga da contenere il decadimento della banda più lenta); una fase intermedia si ottiene scalando la parte
anticausale del cepstrum. Dettagli e cifre in `PHASE_BEHAVIOUR.md`.

## 4. Scale percettive

| scala | formula | fonte |
|---|---|---|
| ERB | ERB = 24.7 (4.37 F + 1) Hz, F in kHz | Glasberg & Moore, Hearing Research 47, 1990 |
| ERB-rate | 21.4 log10(1 + 4.37 F) | idem |
| Bark | z = 13 arctan(0.00076 f) + 3.5 arctan((f/7500)²) | comunemente attribuita a Zwicker & Terhardt 1980 (attribuzione non verificata) |
| Bark | z = 26.81 f / (1960 + f) − 0.53 | Traunmüller, JASA 88(1), 1990 |
| Mel | m = 2595 log10(1 + f/700) | O'Shaughnessy 1987 |

Calcolato dalle note: la banda di un terzo d'ottava eguaglia l'ERB intorno a 200 Hz (più stretta sotto, più larga
sopra); 20 Hz–20 kHz corrispondono a circa 40.9 unità ERB-rate e circa 24.4 Bark. ZYGOTE EQ mantiene l'asse
logaritmico e le frequenze standard (scelta della specifica: la rappresentazione percettiva deve migliorare la
navigazione, non cambiare le frequenze); le scale percettive sono candidate per pesare errori e analisi nelle versioni
successive.

## 5. Udibilità degli errori di risposta

- I picchi sono molto più udibili delle valli equivalenti (Bücklein, JAES 1981).
- Le soglie di rilevazione di picchi e notch crescono al restringersi della banda, soprattutto per i notch (Moore,
  Oldfield & Dooley, JASA 1989).
- Le risonanze si sentono più facilmente col rumore che con parlato o musica (Toole & Olive 1988, come riassunto da
  Horner et al. 2004).
- La tolleranza di 1 dB usata in letteratura per i graphic EQ è una convenzione, non una soglia misurata (Liski &
  Välimäki 2017).

## 6. Analisi spettrale

Finestre (Hann per uso generale, flat-top per misure di ampiezza), compromesso tempo/frequenza della FFT, errore di
interpolazione dei picchi (Hann senza zero-padding fino a 0.016 bin e 0.32 dB; con zero-padding 2× 0.0016 bin e
0.014 dB, dalle note), media esponenziale, picco con caduta, smoothing a frazioni d'ottava e tilt di visualizzazione
(un prodotto commerciale usa 4.5 dB/ottava come predefinito). L'analizzatore mostra il segnale; la risposta del filtro
si calcola separatamente.
