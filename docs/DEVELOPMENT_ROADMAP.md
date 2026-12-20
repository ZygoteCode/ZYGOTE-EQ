# Roadmap di sviluppo

| milestone | contenuto | stato |
|---|---|---|
| M1 Ricerca e architettura | 4 filoni di ricerca paralleli, report di sintesi, definizione di ZPBA, prototipo Python | completata (report in `docs/RESEARCH.md`) |
| M2 DSP core | FFT, biquad, campane matched, Butterworth, SVF, smoothing, mono/stereo, processore, test | completata |
| M3 ZPBA | solver Precision, Classic e Musical, curva target, validazione indipendente, confronto con la somma classica | completata per i tre modi; motore di stabilità esteso da fare |
| M4 VST3 | parametri, automazione, stato, undo/redo, test d'host VST3 | completata |
| M5 GUI | display della risposta, fader, analizzatore, preset browser, meter, barra di stato | completata (prima versione) |
| — | **v0.1.0** | rilascio |
| M6 Funzioni avanzate | Phase Engine (fase lineare, fase mista dopo verifica brevettuale), Adaptive Spectral EQ, Resonance Detection, Spectral Problem Finder, Spectral Audition, A/B/C con allineamento di loudness, Intelligent Gain Compensation, loudness BS.1770 | in corso: componenti DSP con test in `build.ps1 -M6` (loudness, convoluzione partizionata, FIR lineare/misto, banda adattiva, compensazione del guadagno, rilevatore di risonanze); integrazione nel plugin da fare |
| M7 Preset | libreria di ≥ 150 preset verificati attraverso il DSP | completata: 165 preset in 8 categorie (`PRESET_DESIGN.md` §4), test `[factory]` |
| M8 Validazione finale | THD/IMD, test d'ascolto, prove in DAW, pluginval (download da approvare), documentazione completa | da fare |

Punti aperti trasversali: verifica di freedom-to-operate (non un parere legale; rivendicazioni e scadenze non lette)
su US 7,266,205 (precedente commerciale della compensazione dell'interazione), US 11889280, US 12114137 e US 5572443
(fase minima/lineare) e US 6,625,629 (partizionamento della convoluzione), prima delle relative funzioni.
