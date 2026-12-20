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
