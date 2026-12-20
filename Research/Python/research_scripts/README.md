# Research verification scripts

Numerical checks written during the research phase (NumPy only). They back the figures labelled [COMPUTED] in
`docs/research/research_notes/Ricerca tecnica ZYGOTE EQ/filter_design_and_phase.md`.

- `zeq_measure.py` (output `out_measure.txt`): bilinear vs matched vs Orfanidis bells, float32/float64 structure noise,
  time-varying stability of direct forms vs the trapezoidal SVF, Butterworth Q table.
- `zeq_fir.py` (output `out_fir.txt`): linear-phase FIR length vs low-frequency accuracy, pre-ringing, cepstral
  minimum and fractional (mixed) phase.

Run: `.venv\Scripts\python.exe -I Research\Python\research_scripts\zeq_measure.py`
