# Banco di misura comparativo

`zygote_eq_bench` (`Tools/CompareBench`) misura qualsiasi equalizzatore VST3 con lo stesso host JUCE, gli stessi segnali,
blocchi da 256 campioni a 48 kHz e la stessa analisi, così ZYGOTE EQ e gli altri equalizzatori installati sono
confrontati alla pari. I risultati sui prodotti di terzi restano sul computer (cartelle ignorate da git): pubblicarli è
una decisione del proprietario del progetto.

## Comandi

| comando | cosa fa |
|---|---|
| `zygote_eq_bench types <file.vst3>` | tipi di plug-in in un file (le shell ne contengono molti) |
| `zygote_eq_bench inventory <file.vst3> <tipo\|-> <out.json>` | i parametri di un plug-in, con nomi, passi e alcuni valori |
| `zygote_eq_bench measure <ricetta.json> <out.json>` | tutte le misure di una ricetta |
| `zygote_eq_bench run <config.json> <cartella>` | ogni ricetta in un processo figlio con limite di tempo, poi `report.py` |
| `zygote_eq_bench render <render.json> <cartella>` | stimoli per le prove d'ascolto (`LISTENING_TESTS.md` §4) |

Una **ricetta** (`Research/Compare/recipes/*.json`) dice dove sta il plug-in, come portarlo in uno stato neutro, quali
modi di elaborazione provare e come impostare una campana (parametrico, com'è ZYGOTE EQ dalla 0.7.0) o i fader (grafico, con
i centri esatti). I parametri si impostano per nome: le scelte per etichetta, i numeri cercando per bisezione il valore
normalizzato il cui testo mostrato vale il numero voluto (anche con testi localizzati, virgola decimale, k e M).

## Misure

- **Stato neutro**: latenza dichiarata e misurata (picco della risposta all'impulso), profondità di null contro
  l'ingresso ritardato (rumore rosa), THD+N a 1 kHz −6 dBFS (fit ai minimi quadrati della fondamentale), CPU (10 s, la
  migliore di 3).
- **Campana +12 dB** a 1, 5, 10, 16 e 18 (o 20) kHz: guadagno al centro e forma contro la stessa campana a 1 kHz sullo
  stesso asse di rapporti f/f0 da 1/2 a 2 (fino a 0.49 fs). Ogni plug-in è confrontato con sé stesso: la misura non
  dipende dalla definizione di Q di ciascuno.
- **Pre-ringing** dei modi a fase lineare: campana +12 dB a 100 Hz, energia prima del picco e durata sopra −60 dB.
- **CPU con molte bande** (parametrici: tante campane ±3 dB quante il plug-in permette, fino a 24).
- **Equalizzatori grafici**: risposta ai centri dei fader contro il valore del fader, per una curva liscia, ±6 e ±12 dB
  alternati e ±12 dB casuali; errore massimo e RMS.

## Modi di ZYGOTE EQ

La ricetta prova latenza zero, fase naturale e fase lineare in tutte le lunghezze; Character si misura con THD+N e aliasing
(`Tests/Unit/CharacterTests.cpp` dà gli stessi numeri senza host). La ricetta è stata riscritta per le bande libere; il
confronto non è stato rifatto con la 0.7.0. I risultati dei prodotti di terzi restano locali.

## Limiti

- Le misure di CPU dipendono dal carico della macchina: confrontare solo valori presi nella stessa sessione.
- Alcune shell (per esempio quelle che chiamano un comando di sistema assente) non si caricano: le ricette lo segnalano
  come errore invece di bloccare il banco (limite di 900 s per ricetta).
- Il banco misura la risposta in stato stazionario; il comportamento sotto automazione rapida, i modi dinamici e le
  funzioni di analisi dei vari prodotti non sono confrontati.
