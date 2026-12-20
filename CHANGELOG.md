# Changelog

All notable changes to ZYGOTE EQ are documented in this file. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the project uses [Semantic Versioning](https://semver.org/).

## [0.4.0] - 2026-12-21

Twelve improvements: match EQ, adaptive presets, stereo and sidechain per adaptive band, band listening, freehand drawing,
A/B/C morphing, stability check, a perceptual band mode, matched adaptive filters, an Ultra linear-phase quality, SIMD,
a patient service thread and linear phase without block latency.

### Added
- **Match EQ** page: reference captured from the input or the sidechain, or analysed from an audio file (WAV, AIFF, FLAC,
  Ogg, any sample rate) on a background thread; programme captured from the input. Long-term spectra in 1/24-octave bands
  that do not depend on the sample rate (silence gated at -70 dBFS); match curve = power-smoothed ratio, level-neutral
  over the matched range, limited and scaled; fader values sampled at the band centres (smoothed to at least the band
  spacing) and applied through ZPBA in one undo step. A known curve is recovered within 0.17 dB from the same programme
  and 0.32 dB from independent noise. Spectra and settings are saved with the session.
- **Perceptual band mode**: the Precision bands solved by weighted least squares over the band centres and the midpoints
  between them, midpoints weighted by min(1, band width / ERB). Against Precision on a 1/96-octave grid: lower
  ERB-weighted error in 18 of 18 settings (5-36 %), lower maximum error in 15 of 18, centre errors of 0.18-1.5 dB.
- **24 factory presets with adaptive bands** (189 in all): de-essers, room and body booms, drum ring, nasal and piano
  resonances, harshness, fizz, mud, mix-bus and mastering controls (Mid and Side routes), sidechain vocal unmasking and
  kick over bass, dynamic air and presence boosts. Each band is checked through the DSP on its target and on neutral
  material.
- **Stereo route per adaptive band** (Stereo, Mid, Side, Left, Right), cross-fading between two filter-state slots when
  it changes, and **sidechain detection** with an optional mono or stereo sidechain input, delayed by the latency so it
  stays aligned in linear phase.
- **Listening**: LISTEN (what an adaptive band's detector hears) and delta (what the band changes) per adaptive band;
  Alt + click on a fader listens to its band. All listening sources are exclusive.
- **Freehand drawing** on the response display (DRAW switch, or Ctrl + drag), one undo step per stroke.
- **A/B/C morph strip** under the slot buttons and "Store the current curve in A/B/C"; a blend never overwrites a slot.
- **Stability check**: markers where the realised curve rises above the target between bands, the largest excess in the
  status bar, and a headroom estimate next to the measured output peak.
- **Ultra linear-phase quality**: 32768 taps at 48 kHz.

### Changed
- **Linear phase latency is N/2** (was N/2 + 256): the first 256 taps are convolved in the time domain (SSE2) and the
  FFT partitions start at tap 256. It costs about half a percentage point of a core at 48 kHz.
- **SIMD** stereo minimum-phase chain (SSE2, bit-identical to the scalar path): 1.67 % -> 1.04 % of a core at 48 kHz for
  31 bands.
- **Adaptive band filters**: the detector uses magnitude-matched band-passes (|BP| error against the analog prototype
  ≤ 2.7 dB instead of up to 38 dB near Nyquist), the audio path a band-pass with impulse-invariant poles and exactly 0 dB,
  zero phase at the centre (bell error at 18 kHz 1.2-2.4 dB instead of 5.0-8.4 dB). Relative detection compares the band
  with adjacent bands (spaced by at least the band's bandwidth): a +12 dB resonance now reads +4.2 dB at Q 0.8 instead of
  +0.6 dB. Digital silence never triggers a band. Default threshold 3 dB.
- **Service thread** waits 50 ms when no work is possible (10 ms otherwise) instead of 4 ms.
- 122 parameters, state version 3 (version 1 and 2 states load with the defaults of the new settings).

### Fixed
- Intermittent hangs at near-zero CPU in the test suite on a loaded machine: a timed-out `stopThread()` killed the service
  thread (TerminateThread), which can leave a lock held for ever. Threads now stop without a timeout.

### Known limitations
- The relative detection mode has a limited contrast (a +12 dB resonance reads about +3.5 to +4 dB up to Q 3, noise
  spreads about ±1.5 dB): it suits narrow, strong resonances; de-essing and broad dynamic control use absolute thresholds
  that must be set on the material.
- The headroom read-out is an estimate (it assumes the curve does not change the programme's crest factor).
- Listening tests, DAW tests and plug-in validators have not been run yet (protocol in `docs/LISTENING_TESTS.md`).
- Binaries are not code-signed.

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
