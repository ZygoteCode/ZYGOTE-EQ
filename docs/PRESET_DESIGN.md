# Progettazione dei preset

## 1. Formato

File JSON leggibili, versionati:

```json
{
  "schema": "zygote-eq-preset", "schemaVersion": 1,
  "name": "...", "category": "Vocal",
  "description": "...", "useCase": "...", "sourceType": "...", "expectedResult": "...", "warnings": "...",
  "author": "...", "version": "1.0.0",
  "parameters": { "layout": "31 Bands", "mode": "Precision", "g31_01": -1.5, "hpOn": true, "hpFreq": 80.0,
                  "hpSlope": "18 dB/oct", ... }
}
```

- I valori sono nelle unità naturali dei parametri; le scelte (layout, modo, pendenze, modo stereo) per nome, robuste a
  riordini futuri.
- Un parametro assente prende il valore predefinito: un preset produce sempre lo stesso suono indipendentemente dallo
  stato precedente, e resta valido quando si aggiungono parametri nuovi. Il bypass non viene mai toccato.
- Chiavi sconosciute ignorate; valori limitati al range del parametro; file di versioni future rifiutati con un
  messaggio.
- Preset di fabbrica incorporati nel binario; preset utente in `Documenti\ZYGOTE EQ\Presets\User`, preferiti in
  `favorites.json`; eliminazione nel cestino quando il sistema lo consente.

## 2. Authoring

I preset di fabbrica si scrivono in `Resources/Presets/Authoring/factory_presets.py` come **curve fisiche**
(campane, shelf, tilt, passa-alto/basso) con il framework `zeq_presets.py`, che le campiona ai centri del layout scelto
e valida:

- nome (≤ 40 caratteri), categoria tra Vocal, Singing, Podcast & Broadcast, Instruments, Mixing, Mastering, Creative,
  Technical; descrizione, caso d'uso, tipo di sorgente e risultato atteso non vuoti; avvertenze dove servono;
- range di layout, modo, filtri, scale, width, guadagni;
- distinzione: due preset della stessa categoria con stesso layout, modo e filtri devono differire di almeno 1 dB su
  qualche banda (niente varianti artificiali);
- nessun preset "vuoto".

Linee guida: movimenti moderati (la maggior parte entro ±6 dB), Precision come modo predefinito, Musical per correzioni
ampie e morbide, Classic con parsimonia; i nomi delle regioni ("mud", "boxy", "harsh", "air") sono convenzioni del
mestiere che le fonti collocano in modo diverso (fino a un'ottava), quindi le descrizioni le presentano come tali; ogni
preset è un punto di partenza, non una correzione universale; nessun riferimento a preset o prodotti commerciali.

## 3. Verifica attraverso il DSP

Il test C++ "Every factory preset is complete, valid and verified through the DSP" carica ogni preset nel processore e,
a 44.1, 48 e 96 kHz, controlla: nomi dei parametri esistenti, sezioni stabili, soluzione Precision senza saturazione e
con errore ai centri < 0.05 dB, picco della risposta ≤ +18 dB, variazione di livello su uno spettro rosa (20 Hz–20 kHz,
potenza uguale per ottava) entro ±6 dB salvo avvertenza esplicita sul livello.

## 4. Libreria di fabbrica (v0.1.0, ampliata nella 0.4.0)

189 preset (165 della 0.1.0 e 24 con bande adattive della 0.4.0, §5), generati da `factory_presets.py` (`python Resources/Presets/Authoring/factory_presets.py`):

| categoria | preset |
|---|---|
| Vocal | 30 |
| Singing | 21 |
| Podcast & Broadcast | 16 |
| Instruments | 33 |
| Mixing | 17 |
| Mastering | 14 |
| Creative | 17 |
| Technical | 17 |

- Layout e modi: 31 bande Precision 143, Musical 6, Classic 5; 15 bande Precision 3, Musical 2, Classic 1; 10 bande
  Precision 4, Musical 1. Classic è usato dove la somma tradizionale è voluta (assistenza al feedback, suoni vintage).
- Modo stereo: 162 Stereo, 2 Side (passa-alto a 120 Hz sul laterale per bassi mono; aria sul laterale), 1 Mid.
- Slider entro ±8 dB; passa-alto in 134 preset, passa-basso in 30.
- Variazione di livello su spettro rosa da −8.4 a +0.6 dB (replica Python dei controlli C++); 12 preset che cambiano
  davvero il contenuto (telefono, radio, banda stretta, suono sottile, lo-fi, megafono) lo dichiarano nelle avvertenze
  e hanno una compensazione parziale con il guadagno d'uscita, stimata sulla loudness K-pesata di uno spettro di parlato
  (categorie vocali) o di un mix tipico.
- Le varianti di una stessa voce sono usi diversi (voce profonda o microfono brillante, condensatore USB o dinamico,
  lavalier, location rumorosa, sussurro, cori o raddoppi, sub 808, pickup piezo), non copie con intensità diversa.
- Nei modi Musical e Classic le descrizioni riportano la risposta sommata misurata a 48 kHz, non i valori degli slider
  (le bande vicine si sommano, fino a circa 1.2–2.5 volte); gli shelf sono descritti con guadagno nominale e punto medio.

## 5. Preset con bande adattive (0.4.0)

24 preset usano le bande adattive (`Adaptive(...)` in `factory_presets.py`, chiavi `a1_on` … `a1_source` nel JSON):

| uso | preset | rivelazione |
|---|---|---|
| de-essing | De-Esser Male Voice / Female Voice / Gentle Wide / Mid Only (Stereo Bus), Vocal Clarity + De-Ess, Podcast Sibilance Control, Mastering Dynamic Sibilance (Mid) | assoluta (dBFS) |
| controlli larghi | Singer Harshness Tamer, Electric Guitar Fizz Control, Broadcast Dynamic Mud Control, Mix Bus Harshness / Low-End Boom Control, Mastering Dynamic Harshness, Mastering Side Low-End Control (Side) | assoluta (dBFS) |
| risonanze strette | Nasal Resonance Control, Room Boom Control, Acoustic Guitar Boom Control, Drum Ring Control, Piano Low-Mid Resonance, Feedback Ring Guard | relativa, Q ≥ 3 |
| sidechain | Sidechain Vocal Unmasking, Sidechain Kick Over Bass | assoluta sulla sidechain |
| boost dinamici | Dynamic Air Boost, Dynamic Presence Boost | relativa (boost sotto la soglia) |

La scelta del modo di rivelazione segue la sensibilità misurata del modo relativo (`MATHEMATICAL_MODEL.md` §9.1): una
risonanza di +12 dB con il Q della banda legge circa +3.5–4 dB, il rumore oscilla di ±1.5 dB; per questo il modo relativo
è usato solo per risonanze strette e forti (soglia 2 dB, ginocchio 3 dB) e per i due boost, mentre de-esser e controlli
larghi usano soglie assolute, dichiarate come punto di partenza da regolare (avvertenza in ogni preset). La prima stesura
usava il modo relativo ovunque con soglie di 3–5 dB: il test qui sotto ha mostrato che quasi nessuna banda agiva sul suo
bersaglio, e ha portato sia alla correzione del rivelatore (bande laterali adiacenti) sia a questa ripartizione.

Verifica (test "Adaptive factory presets act on their target and stay neutral on neutral material"): per ogni banda di
ogni preset, da sola nel processore,
- relativa a taglio: su una risonanza di +12 dB con il suo Q agisce per almeno il 40 % del range, sul rumore rosa per meno
  del 15 % in media (boost: un buco di −12 dB, stesse soglie);
- assoluta: un tono alla sua frequenza 9 dB oltre la soglia la porta oltre metà del range, 12 dB sotto la soglia meno del
  5 %; le bande sul percorso Side si provano con un segnale laterale;
- sidechain: senza sidechain non agisce (0 dB esatti), con un tono alla sua frequenza nella sidechain supera metà del range.
