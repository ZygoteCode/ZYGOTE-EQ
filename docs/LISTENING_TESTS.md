# Protocollo delle prove d'ascolto e delle prove in DAW

Le prove automatiche (`VALIDATION.md`) dicono che cosa fa il segnale; non dicono che cosa si sente né come si comporta il
plugin in ogni host. Queste prove richiedono persone e software che il progetto non ha eseguito: sono descritte qui perché
chiunque le possa fare in modo ripetibile e confrontabile. Fino a quando non sono state fatte, nessuna affermazione sulla
qualità percepita è giustificata.

## 1. Domande

1. **Modelli di guadagno**: con bande vicine, la differenza tra Sum, Proportional ed Exact si sente su materiale reale? Quale
   si preferisce?
2. **Fase minima contro lineare**: su batteria, basso e voce con movimenti forti sotto i 200 Hz, il pre-ringing della fase
   lineare o la distorsione di fase della minima si sentono?
3. **Banda dinamica contro taglio statico** su sibilanze e risonanze: quale si preferisce, a parità di riduzione media? La
   soglia automatica regge il confronto con una regolata a mano?
4. **Rilevatore e problem finder**: i suggerimenti coincidono con le scelte di un tecnico esperto sullo stesso materiale?

## 2. Metodo

- **Allineamento di livello** sempre: usare gli slot A/B/C con MATCH (compensazione Program K-pesata), oppure la
  compensazione del guadagno; verificare con i meter LUFS (short-term) che la differenza resti entro 0.2 LU.
- **Discriminazione (domande 1 e 2): ABX** in doppio cieco, 16 prove per coppia e per ascoltatore; con 12 risposte
  corrette su 16 la probabilità di indovinare a caso è 0.038 (test binomiale unilaterale, p < 0.05). Registrare anche
  le prove "non so".
- **Preferenza (domanda 3)**: confronto a coppie o scala MUSHRA (ITU-R BS.1534) con riferimento nascosto e ancora
  (taglio statico eccessivo).
- **Accordo (domanda 4)**: il tecnico annota frequenze e interventi senza vedere i suggerimenti; si confrontano
  frequenze (entro 1/6 d'ottava) e direzione dell'intervento; per il rilevatore si calcolano precisione e richiamo su
  risonanze annotate, come base per la calibrazione delle soglie (AUC, come in van Waterschoot e Moonen 2010).
- **Ascoltatori**: almeno 8, con un breve addestramento sugli stessi estratti; cuffie chiuse o monitor in stanza
  trattata; livello di ascolto fissato (circa 80 dB SPL C su rumore rosa a −20 dBFS) e annotato.
- **Materiale**: estratti di 10–20 s, almeno voce parlata, voce cantata, batteria, basso, pianoforte o chitarra
  acustica, un mix completo; licenze che permettano di pubblicare i file usati.
- **Registrazione dei dati**: impostazioni del plugin (preset salvato), estratto, ascoltatore (anonimo), risposta,
  tempo; pubblicare i dati grezzi e lo script di analisi accanto ai risultati.

## 3. Prove in DAW

Per ogni host (per esempio Reaper, Ableton Live, FL Studio, Studio One, Cubase, Bitwig):

| prova | come | atteso |
|---|---|---|
| caricamento | traccia mono e stereo, più istanze | nessun errore, interfaccia ridimensionabile |
| automazione | automatizzare bande, scala, intervallo dinamico | nessun click; l'automazione si rilegge uguale |
| grafico | trascinare, rotellina, menu a ruota, finestra a varie grandezze e scale dello schermo | fluido; nessun gesto rubato dall'host |
| sessioni vecchie | aprire un progetto salvato con la 0.6.0 | stessa curva, come bande libere |
| compensazione della latenza | fase lineare: render di una traccia con il plugin contro la stessa traccia senza, sommata invertita (null test) a curva piatta | il null va a zero: l'host compensa la latenza riportata; ripetere dopo un cambio di qualità |
| render offline contro tempo reale | stesso progetto esportato in tempo reale e offline | file identici a impostazioni ferme |
| salvataggio | salvare e riaprire il progetto, anche con A/B/C e level match | stato identico |
| sample rate | cambiare la frequenza del progetto (44.1–192 kHz) con il plugin attivo | nessun errore, latenza aggiornata |
| bypass | bypass del plugin e bypass dell'host | nessun salto di tempo in fase lineare |
| CPU | 20 istanze con sei bande, latenza zero e fase lineare | nessun vuoto; annotare i valori |

**Validatori.** pluginval (Tracktion) e il validatore del VST3 SDK di Steinberg eseguono prove automatiche di
conformità. Non sono stati eseguiti perché richiedono un download non ancora autorizzato. Comando, una volta scaricato
pluginval:

```powershell
pluginval.exe --strictness-level 10 --validate "C:\Program Files\Common Files\VST3\ZYGOTE EQ.vst3"
```

I risultati vanno riportati in `VALIDATION.md` con la versione del plugin, dell'host e del sistema.

## 4. Kit per le prove ABX e MUSHRA (0.5.0)

`Tools/ListeningTest` è una pagina che si apre dal disco (doppio clic su `index.html`), senza rete e senza server:
ABX con valore p binomiale esatto, MUSHRA nello stile di ITU-R BS.1534-3 (riferimento nascosto, ancore, post-screening,
intervalli di confidenza), ordine casuale delle prove, loop di una regione, risultati in JSON. Istruzioni complete in
`Tools/ListeningTest/README.md`.

Gli stimoli si preparano con il banco:

```
zygote_eq_bench render Research/Compare/render_demo_mushra_8k.json <cartella>
```

Il file di render indica la sorgente (un WAV; vuota = rumore rosa), l'estratto, la mossa di equalizzazione (una campana,
o il fader più vicino per gli equalizzatori grafici), i plug-in e i modi da confrontare e il tipo di prova. Il renderer applica la mossa
con ogni plug-in, rimuove la latenza dichiarata, crea un riferimento ideale (la campana analogica applicata a fase zero)
e, per MUSHRA, le ancore passa-basso a 3.5 e 7 kHz; porta tutto alla stessa loudness integrata BS.1770 (−23 LUFS, abbassati
insieme se un picco supererebbe −1 dBFS) e scrive WAV a 24 bit con il `manifest.json` che la pagina legge. Nota: la
definizione di Q cambia tra prodotti; usare le impostazioni `set` della ricetta per far coincidere le larghezze.
