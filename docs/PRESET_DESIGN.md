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
      "range": -6.0, "detection": "Auto", "attack": 3.0, "release": 80.0 }
  ],
  "parameters": { "outputGain": -1.0 }
}
```

- Unità naturali; forme, posizioni e rilevamenti per nome. Campi di una banda: `shape`, `frequency`, `gain`, `q`, `slope`,
  `placement`, `on`, e per le dinamiche `range`, `detection`, `threshold`, `attack`, `release`, `sidechain`.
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

189 preset:

| categoria | preset | dinamici |
|---|---|---|
| Vocal | 33 | 3 |
| Singing | 24 | 3 |
| Podcast & Broadcast | 19 | 3 |
| Instruments | 37 | 4 |
| Mixing | 22 | 5 |
| Mastering | 17 | 3 |
| Creative | 19 | 2 |
| Technical | 18 | 1 |

Bande: 316 campane, 138 tagli dei bassi, 62 shelf degli acuti, 30 tagli degli acuti, 10 shelf dei bassi, 3 inclinazioni.
Quattro bande sul mid, tre sul side.

## 4. Preset dinamici

24 preset: 8 con rilevamento automatico (tutti i de-esser e il controllo dei bassi del bus: nessuna soglia), 8 relativi (risonanze strette,
rinforzi che spariscono quando la regione è già forte), 8 a livello fisso (controlli larghi, side-chain).

Verifica (test "Dynamic factory presets act on their target and rest on ordinary material"), una banda alla volta nel
processore: relativa e automatica agiscono sul loro bersaglio e riposano sul rumore rosa; a livello fisso, un tono oltre la
soglia le muove e uno sotto no; con side-chain agiscono solo con il segnale laterale.
