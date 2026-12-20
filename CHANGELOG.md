# Changelog

All notable changes to ZYGOTE EQ are documented in this file. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the project uses [Semantic Versioning](https://semver.org/).

## [0.1.0] - 2026-12-20

First public release.

### Added
- **ZYGOTE Perceptual Band Architecture (ZPBA)** with three band behaviours:
  - *Precision*: sliders are target gains at their band centres; the band filter gains are solved with Newton iterations
    on an exact Jacobian of the real digital responses (69 µs per 31-band solve). Measured within 0.005 dB at every band
    centre on 300 random ±12 dB settings per configuration (31/15/10 bands, 44.1/48/96 kHz).
  - *Classic*: constant-Q bands at the slider gains (traditional summation; up to 6.98 dB from the sliders on the same
    settings, reported in the status bar).
  - *Musical*: proportional-Q bands with a Width control.
- 10, 15 and 31-band layouts on IEC 61260-1 base-ten centres with ISO 266 labels; separate slider sets per layout and
  curve conversion when switching layout.
- Analog-matched bell filters (impulse-invariant poles, magnitude matched at DC, f0 and Nyquist, cuts as exact inverses);
  Butterworth high- and low-pass filters, 6–48 dB/octave; all sections realised as trapezoidal state-variable filters
  for robustness under parameter modulation.
- Stereo, Mid, Side, Left and Right processing; input/output gain; curve scale; click-free bypass.
- Frequency response display computed from the same design as the audio path (actual response, target curve, band
  curves, target-minus-result), draggable band markers, adjustable range.
- Spectrum analyser (pre/post, FFT 2048–32768, averaging, peak hold, fractional-octave smoothing, display tilt).
- Graphic faders with multi-selection and group moves, fine adjustment, keyboard control, context menu (reset, invert,
  halve, flatten).
- Status-bar stability report: deviation from the sliders at the band centres, peak and lowest gain, warnings.
- 165 factory presets in eight categories (Vocal 30, Singing 21, Podcast & Broadcast 16, Instruments 33, Mixing 17,
  Mastering 14, Creative 17, Technical 17), each with description, use case, source type, expected result and warnings,
  verified through the DSP by the test suite at 44.1/48/96 kHz; user presets, favourites, undo/redo.
- Zero latency; real-time safe processing (no allocation or locks in the audio callback); output independent of the
  host block size; 44.1–192 kHz, mono and stereo.
- Tools: offline renderer, CPU benchmark, off-screen UI snapshot. Independent Python validation harness.
- Documentation (Italian): architecture, mathematical model, filter design, phase behaviour, DSP theory, measurements,
  validation, preset design, user manual, roadmap, development log, research report with notes and sources.

### Development
- Components for the next milestone are in the repository with their tests, built only with `.\scripts\build.ps1 -M6`
  (`-DZYGOTE_EQ_M6=ON`); they are not part of the plugin yet: BS.1770 loudness meter (EBU Tech 3341 cases 1–5, 9 and 12
  within ±0.1 LU), uniformly partitioned convolution, linear- and mixed-phase FIR designer, adaptive band (parallel form
  with a relative detector), signal-aware gain compensation (curve and programme modes) and a resonance detector
  (harmonic-masked long-term spectrum, confidence from five sub-scores; passes the research report's synthetic tests on
  noise-excited resonances, melodies, vibrato, silence and input level).

### Known limitations
- Minimum phase only; adaptive EQ, resonance detection, spectral problem finder, audition, A/B/C comparison and gain
  compensation are not available in the plugin yet.
- Between band centres Precision mode follows the smooth sum of the band filters (≤ 1.55 dB from the mean of the
  neighbouring sliders at the midpoints, measured).
- No formal listening tests; not yet validated with pluginval or across DAWs; binaries are not code-signed.
