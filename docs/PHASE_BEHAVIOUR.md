# Comportamento di fase

La stessa curva, tre realizzazioni (parametro **Phase Mode**). Nella 0.7.0 le bande dinamiche stanno dopo la curva statica in
ogni modo e non aggiungono mai latenza.

| modo | come | latenza | fase |
|---|---|---|---|
| Zero Latency | sezioni IIR (SVF) | 0 | minima, come un equalizzatore analogico |
| Natural Phase | FIR del prototipo analogico, modulo e fase | 64 campioni a 44.1–48 kHz (128 e 256 alle frequenze doppie e quadruple) | analogica fino a Nyquist |
| Linear Phase | FIR simmetrico del modulo analogico | metà dei tap: da 256 a 16384 campioni a 48 kHz | nessuna |

## 1. Zero Latency

Cascata di sezioni a fase minima: nessun pre-ringing, ritardo di gruppo concentrato dove il modulo cambia in fretta,
soprattutto in basso. Il grafico può mostrare fase e ritardo di gruppo (menu *Analyzer*). Test "Zero latency: the phase of the
analog filter, nothing shifted or inverted": la fase del suono è quella del filtro mostrato, polarità compresa.

## 2. Convoluzione

### 2.1 Partizioni

Convoluzione partizionata uniforme overlap-save con blocchi di 256 campioni; i primi 256 tap si convolvono nel tempo campione
per campione (prodotto scalare SIMD) e le partizioni partono dal tap 256: la loro uscita arriva giusto in tempo, quindi la
convoluzione non aggiunge latenza. Verifica: uguale alla convoluzione diretta entro 10⁻¹⁰.

### 2.2 Due risposte, una storia

Due slot condividono la stessa storia d'ingresso: una curva nuova si carica nello slot fermo mentre l'altro suona, ed è giusta
dal primo blocco; si passa dall'uno all'altro in 30 ms senza vuoti. Il progetto avviene sul thread di servizio; chi suona non
aspetta mai.

## 3. Progetto del FIR

### 3.1 Metodo della finestra

1. la risposta analogica delle bande si campiona su una griglia di M = 2N punti: |H| in fase lineare, H in fase naturale;
2. IFFT, quasi senza ripiegamento perché la griglia è fitta;
3. si tengono N campioni sotto una finestra di Tukey (rastremature sul 25 % esterno), ritardati di N/2; in fase naturale il
   ritardo è 64 campioni, con una salita a coseno rialzato sui primi 32.

Campionare in frequenza su N punti è stato misurato e scartato: le bande strette in basso si ripiegano nel tempo (5–8 dB tra i
punti della griglia anche con 16384 tap).

### 3.2 Correzione

La finestra smussa i dettagli più fini di circa fs / N: le bande strette in basso perderebbero altezza. La risposta mandata
alla finestra è quindi pre-compensata con una curva lineare a tratti in dB, che passa per dei **punti di controllo**: ogni mezza
ottava nella zona che la finestra non risolve, più ogni banda stretta con due punti fermi ai lati perché la correzione resti
locale. Iterazione di punto fisso smorzata, al più 16 passate; una passata che non migliora si annulla, quindi il risultato
non è mai peggiore del metodo della finestra da solo.

### 3.3 La risposta che si vede

Dopo ogni progetto il thread di servizio misura la risposta **sui tap che suonano**: 1024 frequenze (logaritmiche, più fitte
nell'ultimo ottavo prima di Nyquist) ed esattamente la frequenza di ogni banda, per l'intero segnale e per ogni posizione. Il
grafico disegna quella. Se una curva è più fine di quanto la lunghezza scelta risolve, si vede subito com'è davvero.

### 3.4 Posizioni stereo

Con bande poste su mid, side, sinistro o destro la risposta è un sistema 2 × 2 (`MATHEMATICAL_MODEL.md` §5): due convoluzioni
dirette e due incrociate, che girano solo mentre servono.

## 4. Lunghezze

| lunghezza | tap a 44.1–48 kHz | latenza a 48 kHz |
|---|---|---|
| Lowest | 512 | 256 campioni, 5.3 ms |
| Lower | 1024 | 512, 10.7 ms |
| Low | 2048 | 1024, 21.3 ms |
| Standard | 4096 | 2048, 42.7 ms |
| High (predefinita) | 8192 | 4096, 85.3 ms |
| Max | 16384 | 8192, 170.7 ms |
| Ultra | 32768 | 16384, 341.3 ms |

Alle frequenze doppie e quadruple i tap raddoppiano e quadruplicano: stessa durata, stessa risoluzione. In fase naturale la
lunghezza decide solo la risoluzione in basso, non la latenza.

## 5. Accuratezza

- Curva disegnata contro suono in fase lineare e naturale: < 0.05 dB dove la curva sta sopra −48 dB, fino a 0.49 fs
  (test `[scene][one-to-one][linear]`).
- Fase naturale contro il prototipo analogico: modulo e fase, 48 kHz, ritardo 64 campioni (test `[natural]`).
- Bande strette in basso: tengono la loro altezza grazie alla correzione (test "Narrow low bands keep their height").

## 6. Pre-ringing

Una risposta simmetrica mette metà della sua energia prima del picco. I movimenti forti e stretti in basso lo allungano;
l'udibilità è poco documentata e non abbiamo fatto prove d'ascolto. La fase naturale contiene tutto entro 1.3 ms.

## 7. Cambi di modo, bypass, posizioni

- Cambiare fase o lunghezza cambia la latenza: l'uscita sfuma in 10 ms, si cambia nel silenzio, risale in 10 ms.
- Il bypass e le parti non toccate dalle bande sono ritardati della stessa latenza (bypass = ingresso ritardato, bit per bit).
- In un render offline l'host progetta le risposte prima di ogni blocco: il risultato non dipende dai tempi dei thread.
- *Character* aggiunge la fase dei suoi filtri di sovracampionamento (circa 4.3 campioni a 1 kHz), senza latenza dichiarata.

## 8. Fase mista e brevetti

`FirDesigner::designMixed` realizza la fase mista per scalatura del cepstrum; il plug-in non la offre finché non è fatta una
verifica legale. Brevetti statunitensi da far esaminare (rivendicazioni e scadenze **non lette**, nessun parere legale):
US 11889280 e US 12114137 (miscela o passaggio tra fase minima e lineare), US 5572443, US 6,625,629 (partizionamento della
convoluzione). La fase lineare come scelta dell'utente e la convoluzione partizionata uniforme sono pratiche pubblicate da
decenni.
