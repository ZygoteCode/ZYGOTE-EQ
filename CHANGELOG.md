# Changelog

All notable changes to ZYGOTE EQ are documented in this file. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the project uses [Semantic Versioning](https://semver.org/).

## [0.3.0] - 2026-12-20

Final validation, automated part (M8), and the missing resonance-detection path.

### Added
- Resonance detector: a second path on the envelope of the partials, for resonances that show only through the partials
  of clean tonal material. Each harmonic's strongest peak is compared with a line through the other partials of its
  frame; residuals accumulate in a 1/48-octave map with the pitch classes of the notes that put them there. A clean
  sawtooth melody through a +9 dB, Q 8 resonance at 315 Hz now gives 308.7 Hz, Q 7.7, confidence 0.80. Melodies without a
  resonance stay at 0.30. The analysis page marks these candidates "via partials".
- Validation tests: THD+N of the signal path (-145 to -157 dB in minimum and linear phase, at 100 Hz / 1 kHz / 10 kHz and
  0 / -20 / -60 dBFS; -109 dB for an adaptive band in its knee); a chaos run with every parameter at random, random block
  sizes, phase and quality switches, NaN/Inf input and four sample rates (output finite and bounded, no allocation).
- Protocol for listening tests (ABX with level matching, MUSHRA) and for tests in DAWs and plug-in validators
  (`docs/LISTENING_TESTS.md`).

### Known limitations
- Listening tests, DAW tests and plug-in validators have not been run yet (protocol provided).
- Detector and problem-finder thresholds are design proposals, not yet calibrated on labelled real recordings.
- Mixed phase is implemented in the DSP library but not offered until its patent situation is checked.
- Binaries are not code-signed.
## [0.2.0] - 2026-12-20

The advanced features of the specification, integrated into the plugin.

### Added
- **Linear phase** (Phase Mode: Minimum / Linear) with three FIR qualities (Standard / High / Max = 4096 / 8192 / 16384
  taps at 48 kHz, the same time span at higher rates; latency N/2 + 256 samples reported to the host). The FIR is a
  window-method realisation of the exact minimum-phase magnitude (zero-phase response from a 2x finer grid, Tukey window
  with 25 % tapers). Measured against the design: ≤ 0.0024 dB above 200 Hz and ≤ 0.014 dB below on a musical curve at
  every quality; 0.054 dB (High) above 200 Hz on the ±12 dB test battery.
- Uniformly partitioned convolution with two impulse-response slots sharing one input history: a new curve takes over
  by a 30 ms cross-fade without gap. FIR designs run on a service thread with a lock-free hand-over, or on the host thread
  when rendering offline (deterministic renders). Stereo modes are exact in linear phase; bypass and untouched components
  are delayed by the latency; switching phase mode fades out, switches at silence and fades in (10 + 10 ms).
- **Adaptive Spectral EQ**: four bands (frequency, Q, threshold, range, cut/boost, relative/absolute detection, attack,
  release, sensitivity); relative detection compares the band with its neighbourhood, independent of the input gain.
- **Resonance detection** with confidence (prominence, persistence, stability, non-harmonicity, presence across notes),
  suggested cut, audition and one-click conversion into an adaptive band.
- **Spectral problem finder**: long-term third-octave spectrum against the programme's own Theil-Sen trend, with measured
  deviation, explanation and a starting move that can be applied and undone.
- **Spectral audition** of any region of the input (Alt + drag on the display, LISTEN in the analysis page).
- **A/B/C comparison** with copy and level matching (each curve heard at the input's loudness).
- **Gain compensation**: Off / Curve (reference spectrum) / Program (input's long-term spectrum), RMS or K-weighted.
- **BS.1770 loudness meters** (momentary, short-term, integrated) for input and output, with reset.
- Display: live adaptive band curves added to the actual response, resonance markers, problem regions, auditioned band;
  bottom area with GRAPHIC / ADAPTIVE / ANALYSIS pages; processing row for phase, gain compensation and A/B/C.

### Changed
- 114 parameters (state version 2). Version-1 sessions load with the defaults of the new settings. Session settings
  (bypass, phase mode, quality, gain compensation) are never stored in or changed by presets or A/B/C snapshots.
- Default window 1280 × 860 (resizable 1100 × 720 – 2400 × 1500).
- The separate M6 build option is gone: every component is part of the library and the plugin.

### Performance
- 31 bands Precision, stereo: 1.67 % of one core at 48 kHz (minimum phase), 0.96 % in linear phase High, 2.16 % with
  linear phase, four adaptive bands and programme gain compensation all on (Ryzen 5 3600). Idle adaptive bands, the
  minimum-phase chain during steady linear phase and the FIR history when linear phase is not wanted cost nothing.

### Known limitations
- Mixed phase is implemented in the DSP library but not offered until its patent situation is checked.
- The resonance detector does not see a resonance that shows only through the partials of clean tonal material; detector
  and problem-finder thresholds are design proposals, not yet calibrated on labelled real recordings.
- No formal listening tests; tested in JUCE's VST3 host, not yet with plug-in validators or in a range of DAWs; binaries
  are not code-signed.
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
