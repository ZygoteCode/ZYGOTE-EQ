# Progettazione dei preset

## 1. Formato (schema 2)

File JSON leggibili, versionati. Un preset è un gruppo di bande libere:

```json
{
  "schema": "zygote-eq-preset", "schemaVersion": 2,
  "name": "...", "category": "Vocal",
  "description": "...", "useCase": "...", "sourceType": "...", "expectedResult": "...", "warnings": "...",
  "author": "...", "version": "2.0.0",
  "bands": [
    { "shape": "Low Cut", "frequency": 80.0, "q": 0.7071, "slope": 18 },
    { "shape": "Bell", "frequency": 6500.0, "gain": 0.0, "q": 1.5, "slope": 12,
      "range": -6.0, "detection": "Auto", "engine": 2, "offset": 4.0 }
  ],
  "parameters": { "outputGain": -1.0 }
}
```

- Unità naturali; forme, posizioni e rilevamenti per nome. Campi di una banda: `shape`, `frequency`, `gain`, `q`, `slope`,
  `placement`, `on`, e per le dinamiche `range`, `detection`, `threshold`, `attack`, `release`, `sidechain`. Dalla 0.8.0:
  `engine` (2: la dinamica nuova; assente: quella della 0.7.0), `offset`, `ratio` (dB di cambio per dB sopra la soglia,
  1 − 1/rapporto), `speed`, `times` (`auto`, se i tempi a mano sono scritti ma non in uso), `detectFrom`, `detectTo`, `spectral`.
  Senza `attack` e `release` i tempi sono automatici.
- Un campo assente prende il valore abituale: un preset dà sempre lo stesso suono. Chiavi sconosciute ignorate, valori
  limitati, file di versioni future rifiutati con un messaggio.
- I preset di schema 1 (equalizzatore a fader) si leggono e diventano bande (`MATHEMATICAL_MODEL.md` §12).
- Bypass, fase, lunghezza del FIR e compensazione sono della sessione: nessun preset li tocca.
- Preset di fabbrica dentro il binario; quelli dell'utente in `Documenti\ZYGOTE EQ\Presets\User`, preferiti in
  `favorites.json`; eliminazione nel cestino quando il sistema lo consente.

## 2. Scrittura

`Resources/Presets/Authoring/factory_presets.py` descrive ogni preset in termini fisici (campane per larghezza in ottave, shelf,
inclinazioni, tagli, bande dinamiche); `zeq_presets.py` controlla campi e valori e scrive i file. Due preset della stessa
categoria con curve quasi uguali vengono rifiutati.

Linee guida: poche bande (da 1 a 6), perché il preset deve leggersi a colpo d'occhio sul grafico e continuare con la mano;
movimenti moderati; i nomi delle regioni (*mud*, *harsh*, *air*) sono convenzioni del mestiere e le descrizioni li presentano
così; ogni preset è un punto di partenza; nessun riferimento a prodotti commerciali.

## 3. Libreria di fabbrica

199 preset:

| categoria | preset | dinamici | di cui spettrali |
|---|---|---|---|
| Vocal | 35 | 5 | 2 |
| Singing | 25 | 4 | 1 |
| Podcast & Broadcast | 20 | 4 | 1 |
| Instruments | 39 | 6 | 2 |
| Mixing | 24 | 7 | 2 |
| Mastering | 18 | 4 | 1 |
| Creative | 19 | 2 | – |
| Technical | 19 | 2 | 1 |

Bande: 326 campane, 139 tagli dei bassi, 62 shelf degli acuti, 30 tagli degli acuti, 10 shelf dei bassi, 3 inclinazioni.
Quattro bande sul mid, tre sul side.

## 4. Preset dinamici

34 preset, tutti con la dinamica della 0.8.0: 21 a soglia automatica (i de-esser, i controlli di asprezza e fango, otto
spettrali), 9 relativi (risonanze strette, rinforzi che spariscono quando la regione è già forte, il guardiano dell'innesco), 4 a
livello fisso (side-chain, bassi del side).

**Taratura.** Le soglie sono state scelte guardando che cosa fa ogni preset su voci lette, cantate e musica vere: quanta parte
del tempo si muove, quanto, e per i de-esser quanto di quel movimento cade dentro le sibilanti. Con offset +4 dB un de-esser toglie
4–6 dB dentro le S e mezzo dB fuori (tabella in `DYNAMIC_EQ.md` §7). I preset spettrali restano fermi per buona parte del tempo: una
regione spettrale che agisce sempre non toglie risonanze, cambia il timbro.

Verifica (test "Dynamic factory presets act on their target and rest on ordinary material"), una banda alla volta nel
processore: relativa e automatica agiscono sul loro bersaglio (una risonanza, un'impennata, un tono per quelle strette e
spettrali) e riposano sul rumore rosa; a livello fisso, un tono oltre la
soglia le muove e uno sotto no; con side-chain agiscono solo con il segnale laterale.
