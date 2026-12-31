# Misure

Versione 0.8.0 (bande libere, dinamica nuova). Macchina: AMD Ryzen 5 3600, RTX 2060, monitor a 200 Hz, Windows 11, MSVC, build Release. Ogni
sezione dice come rifare la misura. Le misure dell'equalizzatore grafico a fader (0.1–0.6) sono nell'appendice.

## 1. La curva disegnata è il suono

Attraverso il plug-in intero: la risposta all'impulso dell'audio contro i punti della linea che il grafico disegna
(`Tests/Integration/SceneTests.cpp`, `[one-to-one]`).

| situazione | scarto massimo |
|---|---|
| latenza zero, impostazioni casuali, 44.1 / 48 / 96 kHz, dove la curva sta sopra −48 dB | < 0.05 dB |
| la stessa, alla frequenza di ogni banda | < 0.01 dB |
| fase lineare e naturale, fino a 0.49 fs | < 0.05 dB |
| mid, side, sinistro, destro, ognuno con la propria curva | < 0.05 dB |
| banda dinamica: tono sotto, dentro e sopra il ginocchio | < 0.06 dB |
| bande dinamiche intere e spettrali al lavoro insieme a taglio e shelf, in ogni fase | < 0.05 dB |
| risposta FIR mostrata contro quella dei tap che suonano, sui punti di misura | < 0.00002 dB |

## 2. Il suono contro formule indipendenti

`Research/Python/zeq/validate_bands.py` calcola la risposta analogica dalle definizioni (non dal codice C++) e la confronta con
la risposta all'impulso di `zygote_eq_render`: 900 impostazioni casuali da 1 a 6 bande, campane 12–36 dB/ottava, shelf e tagli
6–48 dB/ottava, latenza zero. Scarto in dB dove la risposta analogica sta sopra −24 dB
(tabella completa in `Research/Measurements/bands_validation.md`):

| | mediana | 95 % | 99 % | massimo |
|---|---|---|---|---|
| 44.1 kHz, fino a 5 kHz / sopra | 0.0001 / ≤ 0.0075 | 0.043 / ≤ 0.31 | 0.15 / ≤ 0.91 | 1.11 / 3.28 |
| 48 kHz, fino a 5 kHz / sopra | 0.0001 / ≤ 0.0065 | 0.038 / ≤ 0.39 | 0.11 / ≤ 0.95 | 0.54 / 2.27 |
| 96 kHz, fino a 5 kHz / sopra | 0.0000 / ≤ 0.0028 | 0.014 / ≤ 0.10 | 0.06 / ≤ 0.29 | 0.24 / 0.64 |

I massimi sono tagli dei bassi messi a 15 kHz e oltre. È la distanza dal modello analogico; il grafico mostra il filtro
digitale, quindi disegno e suono coincidono anche lì (§1).

Una banda sola contro il suo prototipo su tutto lo spazio dei parametri: tabella in `FILTER_DESIGN.md` §2.4.

## 3. Alla frequenza della banda

15 720 impostazioni (campane, shelf, tagli; 12 Hz–21.5 kHz; Q 0.1–40; ±30 dB; 6–48 dB/ottava; 44.1, 48, 96 kHz): il filtro
digitale vale lì quanto indicato entro 0.001 dB in 15 696 casi. Le 24 eccezioni stanno tutte a 20 kHz e oltre a 44.1 e 48 kHz:
campane ripide a ±30 dB (0.25 dB) e tagli dei bassi. La cima di una campana supera il guadagno impostato di 0.028 dB al più.
Test "What is set at the band's frequency is what plays there".

Modello Exact: 60 impostazioni casuali da 3 a 12 bande, la curva passa entro 0.007 dB da ogni punto.

## 4. Bande dinamiche

Motore della 0.8.0 (`[dynamicbands]`): tabella completa in `DYNAMIC_EQ.md` §7. In breve: la legge del guadagno entro 0.08 dB; una
banda ferma a metà del suo movimento suona come è disegnata entro 0.01 dB (180 impostazioni a caso), le bande spettrali entro 0.03 dB;
distorsione su un tono fermo mai sopra −118 dB tra 30 Hz e 14 kHz; nessun movimento perché una banda è stata accesa o spostata.

Motore della 0.7.0, tenuto per le bande di allora (`[dynamics]`):

| prova | risultato |
|---|---|
| soglia fissa, tono fermo a sette livelli | legge del guadagno entro 0.15 dB |
| tre bande vicine a un terzo d'ottava, tutte a −12 dB | la somma in dB delle tre campane, entro 0.3 dB (fino alla 0.6.0: circa −27 dB con polarità capovolta) |
| automatica: rumore fermo, poi un'impennata di 0.25 s | a riposo oltre −0.6 dB in media, sull'impennata oltre −9 dB su 10 |
| relativa: rumore rosa, poi con una risonanza di +14 dB, a due livelli distanti 28 dB | 0 dB; −6.7 dB su −9, uguale ai due livelli |
| posizione side, side-chain | agiscono solo sul proprio segnale (0.1 dB) |
| a riposo; silenzio | passaggio esatto bit per bit; mai attivata |

## 5. Fasi FIR

- Bande strette in basso (45 e 90 Hz, ±9 dB, fase lineare): scarto dalla curva ≤ 0.024 dB grazie alla correzione.
- Latenza dichiarata e misurata uguali: 0, 64 campioni (naturale, 48 kHz), metà dei tap (lineare).
- Fase naturale: modulo e fase del prototipo analogico (test `[natural]`).

## 6. Distorsione, rumore, robustezza

| THD+N, 48 kHz | 100 Hz (0 / −20 / −60 dBFS) | 1 kHz | 10 kHz |
|---|---|---|---|
| latenza zero | −146.9 / −146.3 / −146.2 dB | −149.2 / −146.9 / −144.3 dB | −151.8 / −146.8 / −152.3 dB |
| fase lineare | −147.2 / −146.2 / −147.1 dB | −150.1 / −148.7 / −144.5 dB | −155.0 / −155.7 / −147.5 dB |

È il pavimento del formato float a 32 bit. Una banda dinamica che agisce su un tono fermo, nel punto peggiore della sua legge: −118 dB o
meglio da 30 Hz a 14 kHz (con il motore della 0.7.0 e i suoi tempi abituali: −59 dB a 30 Hz, −78 dB a 100 Hz, −86 dB a 1 kHz).

**Caos** (`[chaos]`, `[fuzz]`): ogni parametro a caso, blocchi casuali, cambi di fase e di frequenza di campionamento, campioni non
validi, stati e preset danneggiati, 6000 gesti a caso sul grafico: uscita sempre finita, nessuna allocazione nel processore.

## 7. Grafica

`zygote_eq_ui_snapshot … gpu`, 1200 × 700, su un desktop nascosto:

| situazione | immagini al secondo | tempo di processore per immagine |
|---|---|---|
| sei bande, una dinamica al lavoro, spettro | 200 (la frequenza del monitor) | 1.4–1.6 ms |
| mouse altrove da 4 s | circa 123 | – |
| tre editor aperti, uno ridimensionato, uno riaperto di continuo | 146–187 ciascuno | 1.9–2.6 ms |
| 32 bande tutte in movimento, solo il calcolo della scena | – | 3.5 ms, 62 000 triangoli |
| silenzio | 0 | – |

Programma intero (audio e grafica, un solo editor): circa 43 % di un core mentre si lavora sul grafico, 25 % con il mouse
altrove, di cui circa 11 % l'audio.

**Spettro** (`[spectrum]`): un seno legge il suo livello entro 0.5 dB da 60 Hz a 15 kHz a 44.1–192 kHz; il rumore bianco sale di
3 dB per ottava senza gradini tra le finestre.

**CPU del solo motore**: non misurata per la 0.7.0 (`zygote_eq_perf` è pronto). Le cifre dell'appendice riguardano il motore
vecchio.

## 8. Vecchie sessioni

24 curve di fader lisce e casuali, 10/15/31 bande, quattro modi: la curva importata sta entro 0.73 dB da quella vecchia tra 20 Hz
e 20 kHz, entro 0.1 dB in 15 casi su 24 (`[legacy]`).

## 9. Funzioni invariate dalla 0.6.0

| funzione | verifica | risultato |
|---|---|---|
| Convoluzione partizionata | contro la convoluzione diretta | scarto < 10⁻¹⁰ |
| K-weighting BS.1770 | coefficienti a 48 kHz contro la norma | scarto < 10⁻¹² |
| Loudness | casi EBU Tech 3341 1, 2, 3, 4, 5, 9 e 12 | entro ±0.1 LU |
| Loudness surround 5.1 | rumore su Ls contro lo stesso su L; su LFE | +1.49 dB (peso 1.41); sotto −60 LUFS |
| Picco vero | 997 Hz; seno a fs/4 campionato 3 dB sotto il picco | 0.05 dB; 0 dBTP entro 0.15 dB |
| Compensazione del guadagno | Program sul programma, Curve sul suo spettro | 0.040 dB / 0.011 dB |
| Match | curva nota ricostruita dagli spettri; rumori indipendenti | 0.17 dB; 0.32 dB (63 Hz–16 kHz) |
| Character | guadagno dei segnali deboli; aliasing di 7 kHz a −6 dBFS, drive 6 / 12 / 24 | entro 0.0006 dB; −165 / −144 / −86 dB |

**Consigli** (Advisor, Signature, Duel): l'esame su registrazioni vere è in `ADVICE.md` §4.3.

## 10. Come riprodurre

```powershell
.\scripts\build.ps1
.\build\release\Tests\zygote_eq_tests.exe "[one-to-one],[bands],[dynamics],[dynamicbands],[thd],[advice]" -s
.\build\release\Tests\zygote_eq_plugin_tests.exe "[scene]" -s
.\.venv\Scripts\python.exe -I Research\Python\zeq\validate_bands.py
.\build\release\Tools\zygote_eq_ui_snapshot.exe ui.png 1200 700 1 gpu
```

## Appendice. L'equalizzatore grafico (0.1–0.6)

Il testo completo è nella versione 0.6.0 di questo file (tag `v0.6.0`). In breve, con 300 impostazioni casuali ±12 dB:

| | errore massimo ai centri dei fader |
|---|---|
| Classic, 31 / 15 / 10 bande, 48 kHz | 6.98 / 5.91 / 5.39 dB |
| Precision (ZPBA) | 0.005 dB |

CPU del motore vecchio (31 bande Precision, stereo, 48 kHz, un core): 1.04 % nella 0.4.0 su macchina libera, 0.47 % nella
0.6.0 su macchina carica.
