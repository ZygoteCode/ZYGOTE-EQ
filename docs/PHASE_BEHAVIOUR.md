# Comportamento di fase

## 1. Stato attuale (v0.1.0): fase minima, latenza zero

ZYGOTE EQ 0.1.0 elabora solo in **fase minima**: una cascata di sezioni IIR del secondo ordine (campane matched,
Butterworth), realizzate come SVF trapezoidali. Latenza riportata all'host: 0 campioni (verificata nel test d'host
VST3 a 44.1–192 kHz). Le modalità a fase lineare e mista sono previste per la versione successiva e **non sono
esposte** nell'interfaccia finché non sono implementate e misurate.

Caratteristiche della fase minima:

- la fase è quella minima associata al modulo: nessun pre-ringing, risposta causale;
- il ritardo di gruppo è concentrato dove il modulo varia rapidamente, soprattutto a bassa frequenza; i tagli producono
  ritardo di gruppo negativo nella loro banda;
- esempio misurato (`Research/Python/zeq/phase_example.py`, curva vocale usata per lo snapshot dell'interfaccia — +2 dB a 160 Hz,
  −3.5 dB a 350 Hz, +4 dB a 3.5 kHz, +3 dB a 12 kHz — Precision, passa-alto 12 dB/ottava a 35 Hz, 48 kHz):

  | frequenza | ritardo di gruppo |
  |---|---|
  | 30 Hz | 7.19 ms |
  | 50 Hz | 3.53 ms |
  | 100 Hz | 1.00 ms |
  | 160 Hz | 1.35 ms |
  | 350 Hz | −0.28 ms |
  | 1 kHz | −0.01 ms |
  | 3.5 kHz | 0.02 ms |

  massimo 7.69 ms a 22.6 Hz (dominato dal passa-alto), ≤ 0.73 ms sopra 200 Hz.

## 2. Modalità pianificate (M6), con i dati della ricerca

Il principio, dalle note di ricerca (`filter_design_and_phase.md`): un solo modulo obiettivo — quello esatto della
catena a fase minima, già calcolato da `EqDesign` — realizzato con tre strategie di fase.

| strategia | realizzazione prevista | compromesso |
|---|---|---|
| Fase minima | cascata IIR attuale | latenza 0; distorsione di fase vicino ai movimenti ripidi |
| Fase lineare | FIR simmetrica dal modulo su griglia FFT, convoluzione partizionata | fase lineare, latenza = metà lunghezza + blocco; pre-ringing |
| Fase mista | FIR con fase pari a una frazione α della fase minima (cepstrum scalato) | meno pre-ringing della lineare, meno distorsione di fase della minima; latenza minore |

Cifre di riferimento dalle note (da verificare nell'implementazione):

- precisione alle basse frequenze: una campana a terzi d'ottava a 25 Hz richiede una mezza lunghezza di 8192 campioni
  (171 ms) per ≤ 1 dB di errore e 16384 (341 ms) per 0.14 dB a 48 kHz; regola pratica mezza lunghezza ≈ Q/f0 secondi
  per ~1 dB; il troncamento semplice ha battuto le finestre di Hann e Kaiser a pari lunghezza [COMPUTED nelle note];
- pre-ringing di boost a bassa frequenza: circa 11–20 ms sopra −60 dB; l'udibilità è poco documentata (uno studio AES
  2023 senza differenze significative; dati di pre-mascheramento contrastanti, 1–2 ms contro circa 20 ms);
- fase mista per scalatura del cepstrum: modulo invariato (errore ~10⁻¹⁴ dB); esempio campana a 100 Hz con α = 0.5:
  pre-ringing da 20.4 a 5.9 ms al costo di 11.5 ms di dispersione del ritardo di gruppo; mescolare direttamente due
  risposte impulsive crea invece notch fino a −84.6 dB;
- latenze di riferimento: un prodotto commerciale documenta 3,072–66,560 campioni a 44.1 kHz per la fase lineare;
- **attenzione:** il report di ricerca elenca brevetti statunitensi da far esaminare (rivendicazioni e scadenze non lette)
  sulla miscela o sul passaggio tra fase minima e lineare (US 11889280, US 12114137, US 5572443) e sul partizionamento
  della convoluzione (US 6,625,629): prima di rilasciare queste modalità va fatta una verifica di freedom-to-operate.

Nessuna modalità è "migliore" in assoluto: la scelta dipende dal materiale e dal contesto, e i compromessi verranno
pubblicati con misure (ritardo di gruppo, energia di pre-ringing, latenza, CPU).
