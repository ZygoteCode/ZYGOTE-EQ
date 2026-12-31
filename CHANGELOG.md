# Changelog

All notable changes to ZYGOTE EQ are documented in this file. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the project uses [Semantic Versioning](https://semver.org/).

## [Unreleased]

## [0.8.0] - 2026-12-31

**Bands that move with the music, and an ear that helps.** A new engine for dynamic bands, spectral bands without latency, and three
helpers that work by measuring, not by a trained model: Advise, My sound and a blind comparison. Everything stays on the one graph,
and the curve on the screen is still the sound.

### Added
- **New dynamic bands.** They act when a band is louder than it *should* be, given how loud everything else is: a sibilant moves them,
  a louder chorus does not. The detector hears no ripple, so it follows the sound within a cycle or two and still leaves a steady tone
  clean: at most -118 dB of distortion from 30 Hz to 14 kHz, where 0.7.0 left -59 dB at 30 Hz and -78 dB at 100 Hz. Attack and
  release follow the frequency and the length of the event by themselves, or are set by hand. Ratio from 1.1:1 up, soft knee, any
  region of the spectrum or the side-chain as trigger. In natural and linear phase they see an event coming, without more latency.
  Equal sounds after a pause are treated alike: an automatic band moves by 0.25 dB at most, where 0.7.0 took each new start for a
  surge of up to 2.6 dB. Nothing moves because a band was switched on, moved or became another shape, or because the phase mode
  changed.
- **Spectral bands**: inside the band only the frequencies that stand out move, each on its own, a third, a sixth or a twelfth of an
  octave wide. No latency, and the graph draws the exact response of what plays.
- **The zone on the spectrum**: the line where a band starts to act, the line where its whole range is in use, and the sides of what it
  listens to. All three are pulled with the mouse; an automatic threshold stays automatic when it is moved. The threshold of a spectral
  band is a line that follows the spectrum. The read-out shows the last seconds of a band: its level, its threshold, what it did.
- **Alt + pull the curve** makes a band that moves with the music. **Ctrl + Alt + wheel** turns "always" into "only when it acts".
  **Swap** exchanges the place at rest and the place in action. The headphones go through what a band acts on, what moves it, and what
  it changes.
- **Advise**: looks for what disturbs in the last twenty seconds of your sound (rumble, hum, rings, hard S, boomy notes, too much of a
  region), plays dozens of settings through the equalizer itself, and proposes only what measurably helps. You hear and see the
  proposal at once, at equal loudness, before anything is written; a click leaves a band out, Enter keeps, Esc drops. When nothing
  needs correcting it says so: it left 129 of 178 good recordings alone.
- **My sound**: drop finished tracks on the graph and the plug-in learns how they are balanced. It brings another sound closer where
  those tracks agree with each other, and draws them as a ribbon behind the spectrum.
- **Which one sounds better?** Two sounds, equally loud, with the curve hidden. A dozen choices at most; the curve it finds then has to
  win twice against your sound as it is, or it proposes nothing.
- **Ten spectral factory presets** (199 in all): smooth voice, whistling S, resonances of singers, rooms and guitars, room for a voice in
  the music, feedback guard and more.
- Input gain on the meter at the left. Red regions where another ZYGOTE EQ covers this one. Limits for the match: the sides of its curve
  on the graph, and the largest change in its menu.

### Changed
- **The 24 dynamic factory presets** use the new engine, with thresholds set on recordings of speech, singing and music. On four voices
  the de-esser takes 3.0 to 5.6 dB off the sibilants where that of 0.7.0 took 3.0 to 3.8, and 0.3 to 0.7 dB elsewhere (0.4 to 1.4
  before).
- **Assist** listens with the ear of Advise. The old resonance detector and problem finder are gone: tried on real recordings, they
  found few of the rings that were there and marked much that was not.

### Fixed
- **The spectrum was drawn 3 dB per octave steeper** than the menu said. A tilt of 4.5 dB per octave is now 4.5, thresholds sit where
  the spectrum touches them, and the spectrum of another instance lines up with this one.
- Work beside the audio thread (long filters of the linear phase, match) could stand still for seconds on a busy computer.
- **Undo**: a preset, a switch between the curves A, B and C, a copy, a morph and the bypass are steps of their own. Undoing a switch goes
  back to the other curve, with its values. Presets that were only listened to in the browser leave no step, and the history holds at
  least 200 steps instead of 30. Redo no longer disappears half a second after an undo.
- **Mouse**: a double-click whose first click did its work makes nothing more; several points that are dragged stay together whatever
  happens to the selection; the wheel on a value of the read-out keeps to that value when the row moves under it; a click on a button
  counts when the hand slips a little; double-click on the dynamic range types it without switching it off first.
- **Picture**: it no longer comes to rest while a slow band is still on its way back, a band in the place of another one is not drawn with
  its movement, and without a graphics card the picture no longer freezes after a pause.
- Listening to a band ends when the band is undone. The limits of the match are saved with the session.

### Compatibility
- **Sessions and presets of 0.7.0 sound the same, bit for bit**, dynamic bands included: they keep their engine until you press *Update*
  in their read-out. The factory presets that were rewritten are the exception, when they are loaded again.
- The parameters of 0.7.0 keep their names, order and values; each band has nine new ones after them (747 in all).

## [0.7.0] - 2026-12-30

**The equalizer you play on the graph.** Faders, knobs and parameter pages are gone: there is one graph, drawn by the graphics
card at the rate of the monitor, and everything is done on it with the mouse. The curve on the screen is the sound: the
plug-in measures itself against its own picture in the tests, and they agree within 0.05 dB.

### Added
- **32 free bands** instead of fixed faders: Bell, Low Shelf, High Shelf, Low Cut, High Cut, Notch, Band Pass, Tilt, Flat Tilt
  and All Pass, 6 to 96 dB per octave, each on Stereo, Mid, Side, Left or Right.
- **Every gesture on the graph.** Double-click: a new band, whose shape follows the place. Drag: frequency and gain. Wheel:
  width, or the slope of a cut. Handles on the sides: width. Arrow: dynamic range. Line on the spectrum: threshold.
  Right-click: a round menu with shapes, placements, dynamics, listening, invert, split, copy; press, move, let go works as one
  stroke. Pull the curve itself for a new bell; pull a peak of the spectrum and the band is as wide as the peak. Type
  "2.5k -3 1.4" or "A4" on a point. Box, Ctrl and Shift select; every gesture acts on the selection. Alt + hold listens to the
  region under the mouse, the middle button to a band. A point dropped outside the window is gone. H shows all of them.
- **Sketch** (D): draw the curve you want, the bands follow it.
- **The read-out next to the point**: every value turns with the wheel, drags and takes typing; it finds a place that does not
  cover points or curves.
- **Picture by the graphics card** (OpenGL 3.2): light with bloom, glass panels, a colour for every frequency, animated births,
  removals, presets and undo. Off the message thread, so a busy host window does not stop it. It rests when nothing moves and
  halves its rate on fast monitors while the mouse is elsewhere. A processor renderer draws the same picture without OpenGL.
- **Live spectrum**: a fresh measurement for every picture, from three window lengths (clear lows, quick highs); a full-scale sine
  reads 0 dB at every frequency; highest levels, side-chain, another instance, a kept moment to compare with.
- **Dynamic bands with nothing to set**: automatic detection acts when a band surges against its own recent level. Relative
  detection finds what stands out of its surroundings, fixed detection has a threshold in dBFS.
- **Exact** gain model: the filters are solved so that the curve passes through every point (the band-interaction solver of
  earlier versions, now for free bands). **Proportional**: wide for small moves, narrow for large ones. **Sum**: each point is its
  filter.
- **Delta** (hear only what the equalizer changes), piano keyboard under the graph, zoom and pan, gain range that grows by
  itself, preset browser beside the graph with live preview, loudness and true peak on the meters.
- **Assist** marks resonances and problem regions on the graph; a click applies the suggestion as a normal band.
- Tools: `zygote_eq_host_check` plays the built VST3 in a host with real Windows mouse messages on a hidden desktop;
  `validate_bands.py` compares the sound with independent formulas; the snapshot tool films a demonstration.

### Changed
- **Filters.** Every section follows the analog prototype by least squares up to Nyquist and is exact at DC and at the band's own
  frequency: what you set there is what plays there (within 0.001 dB in 15,696 of 15,720 tested settings; the rest are extreme
  settings at 20 kHz and above). Median distance from the analog curve over 900 random settings: 0.0001 dB up to 5 kHz, at most
  0.0075 dB above.
- **Linear and natural phase**: narrow low bands keep their height, and the graph draws the response measured on the taps that
  play, for every placement.
- **Movement**: coefficients glide between control steps; appearing, disappearing and changing shape cross-fade between two
  chains.
- **189 factory presets** rewritten as one to six bands each. The de-essers use automatic detection, so there is no threshold to
  adjust. Preset files use schema 2.
- Parameters: 11 global ones and 14 for each of the 32 bands, all automatable.
- Match makes at most eight ordinary bands and listens to the output, so a second pass corrects what is left.

### Fixed
- **Dynamic bands next to each other** no longer overshoot. Up to 0.6.0 the moving gains were added in parallel: three neighbours
  cutting 12 dB each gave about -27 dB with inverted polarity. Each band is now a filter in series, so neighbours add up in dB.

### Removed
- The 10, 15 and 31-band fader layouts, the Classic, Precision, Musical and Perceptual modes, the adaptive and dynamic-fader pages,
  threshold learning and the headroom estimate.

### Compatibility
- **Sessions and presets of 0.1 to 0.6 open by themselves** as free bands: pass filters become cuts, the fader curve becomes bells
  and shelves (largest difference over 24 random curves 0.73 dB, below 0.1 dB in 15 of them), adaptive bands and dynamic faders
  become dynamic bands.
- **Automation and MIDI mappings of the old faders have nothing to drive any more.** A project that depends on them should stay on
  0.6.0, which remains available.
- The processing engine is new, so a session does not render bit for bit as with 0.6.0.
- CPU of the new engine has not been benchmarked yet.

## [0.6.0] - 2026-12-22

Natural phase at 64 samples of latency (1.3 ms), linear phase down to 256 samples, surround up to 9.1.6,
analog-style character modes, phase and group-delay views, a UI size setting and musical note read-outs. Every curve,
session and preset of 0.5.0 renders bit for bit as before (the 74 baseline scenarios of 0.5.0 and all 189 presets), and
automation recorded with 0.5.0 keeps its meaning.

### Added
- **Natural phase** (Phase: MIN PHASE / LINEAR / NATURAL): an FIR of the analog prototype - the analog bells and the
  analog Butterworth pass filters, magnitude and phase - delayed by 64 samples at 44.1-48 kHz (128 at 88.2-96, 256 at
  176.4-192 kHz). No cramping near Nyquist and no pre-ringing beyond the 1.3 ms delay. Measured against the target:
  0.13 dB and 0.07 degree at 48 kHz, 0.02 dB and 0.04 degree at 96 kHz (100 Hz-20 kHz). The FIR is corrected at the
  fader centres like the linear design, and
  per-fader placement composes the complex responses of each placement (2 x 2 system).
- **Shorter linear-phase qualities**: Low, Lower and Lowest (2048 / 1024 / 512 taps at 48 kHz, latency 1024 / 512 / 256
  samples). The quality list is now ordered by length.
- **Surround up to 9.1.6** (16 channels, input = output): real stereo pairs (front, surround, side, rear, wide, centre
  pair, height and bottom pairs) run as stereo equalizers, any other channel (centre, LFE, ambisonic components) alone,
  all with the same settings. A lone channel belongs to the mid signal only: faders, pass filters and adaptive bands
  placed on Side, Left or Right leave it alone. Linked levels (every group follows the front pair's gain compensation)
  and one latency (a phase-mode or quality switch starts in the same block for every group). Loudness (BS.1770, LFE
  weight 0, side surrounds 1.41) and true peak over every channel; the status line shows the layout.
- **Character**: Clean (default: the stage does not run), Subtle (symmetric, odd harmonics), Warm (asymmetric, second
  harmonic first), Tape (the highs saturate first). Drive 0-24 dB, level compensated: small signals keep unity gain
  (within 0.0006 dB). The curve runs at 176.4 kHz or more (4x at 44.1-48 kHz) between polyphase IIR half-bands
  (closed-form elliptic design, 110 dB stop band), so there is no latency; aliasing of a 7 kHz tone at -6 dBFS stays
  at -165 dB (drive 6), -144 dB (drive 12), -86 dB (drive 24). About 1 % of a core at 48 kHz. Mode changes fade through
  the clean signal.
- **Phase and group delay views** (ANALYZER menu): the phase of what plays (IIR cascade, analog prototype in natural
  phase, none in linear phase) and its group delay including the latency, with a hover read-out.
- **UI size** 75-200 % (ANALYZER menu), on top of the host's display scale, remembered for every instance.
- **Musical note** of the frequency under the mouse (A4 = 440 Hz, in cents).

### Changed
- **Phase Mode and Linear Phase Quality keep their older normalised values** (Minimum 0, Linear 1; Standard 0, High
  1/3, Max 2/3, Ultra 1): the new choices take the free points of the host's step grid, so automation and MIDI recorded
  with 0.5.0 keep their meaning, and every host step is a different choice.
- **Loudness meter**: both channels' K-weighting in one SSE2 register, identical readings.
- The side panel has a Character row; the pass-filter knobs are slightly smaller.

### Compatibility
- Sessions (state version 5) and presets from before 0.6.0 load with Character Clean, so they sound exactly as before.
- Two new parameters (Character, Character Drive) are appended: every earlier parameter keeps its index and ID.

## [0.5.0] - 2026-12-22

Dynamic faders, per-fader stereo placement, a more precise linear phase, focused adaptive detection, true peak,
analyser tools and masking between instances, MIDI learn, a preset browser, half the fixed CPU cost, and a measurement
and listening-test toolkit. Every curve, session and preset of 0.4.0 renders bit for bit as before, except three linear
phase scenarios that now follow the curve more closely (listed below).

### Added
- **Dynamic faders** (DYNAMIC page): every fader can move with the level of its own band. One Dynamic Range per fader
  (negative: cut while the band is above the threshold, positive: boost; 0 dB: static), shared detection (Relative: the
  band against its neighbours an octave away; Temporal: the band against its own level over 3 s; Absolute: dBFS),
  threshold, attack, release, sensitivity and detector source (input or sidechain). Zero-phase band-passes in parallel
  at the fader centres, so a lone band reaches exactly its gain at the centre. An AVX2 kernel runs every band at once
  (bit-identical to the scalar one): 31 dynamic faders cost about 0.3 % of a core. The live change of every fader is
  drawn on its range fader and added to the response curve.
- **Stereo placement per fader** (fader menu: Global, Stereo, Mid, Side, Left, Right; M/S/L/R tags on the faders).
  Each placement is solved by ZPBA on its own faders. Minimum phase: one chain per placement, in series. Linear phase:
  a 2 x 2 system (four FIRs) with the routing built in. Global faders behave exactly as before.
- **Adaptive bands: Detector Focus and LEARN.** Focused relative detection listens at twice the band's Q and compares
  with neighbours at least an octave away (pink-noise power corrected in closed form): a +12 dB resonance reads +7.4 to
  +8.9 dB instead of +3.4 to +6.5 dB, and a +6 dB one becomes separable from noise. New instances are Focused; sessions
  and presets from 0.4.0 keep the Wide detector. LEARN sets the threshold from 8 s of material (90th percentile for a
  cut, 10th for a boost).
- **Linear phase shows what it really does**: the display draws the response of the designed FIR, and the status line
  warns when a band centre is more than 0.5 dB away from the curve (a longer quality resolves it).
- **True peak** (4x oversampled, ITU-R BS.1770-4 Annex 2 style) for input and output, and a **crest-aware headroom**
  read-out: the measured change of the crest factor from input to output is part of the estimate.
- **Analyser**: freeze, a snapshot of the output spectrum for comparison, the sidechain spectrum, and a right-click on
  the spectrum that finds the peak near the click and cuts it with the nearest fader, sets a free adaptive band on it,
  or makes the nearest fader dynamic.
- **Masking between instances**: every ZYGOTE EQ in the host process can show another one's output spectrum (named after
  its track when the host tells it) and shades where it reaches this output.
- **MIDI learn**: right-click a knob, toggle or fader, move a controller; mappings are saved with the session and moves
  are recorded by the host as automation. The plug-in now has a MIDI input (controllers only).
- **Preset browser**: search (every word must match), tags (categories, Favourites, User, Adaptive, Dynamic), click to
  preview, LOAD to keep, CANCEL to put every parameter back exactly.
- **Undo history**: steps are named after what they changed; right-click UNDO or REDO to go back or forward several steps.
- **Colour-blind safe palette** (Okabe-Ito) in the analyser menu, remembered for every instance; screen readers get the
  curve summary, the meter readings and the status line.
- **Toolkit** (not part of the plug-in): `Tools/CompareBench` measures any VST3 equalizer with the same host and signals
  (latency, null depth, THD+N, bell shape near Nyquist, pre-ringing, graphic accuracy, CPU) and renders loudness-matched
  listening stimuli; `Tools/ListeningTest` runs ABX and MUSHRA tests offline in a browser page. Method in
  `docs/COMPARISON.md` and `docs/LISTENING_TESTS.md`.
- **Quality**: bit-exact baselines of 74 DSP scenarios and all 189 factory presets, a CPU regression monitor
  (`scripts/perf_check.ps1`), and fuzz tests of states, preset files, parameter values, block sizes and sample rates.

### Changed
- **Linear phase precision**: the FIR is pre-compensated at the fader centres and refined while it gets closer (never
  worse than before). Largest error at the fader centres, measured on the plug-in with alternating and random patterns:
  High, alternating +-6 dB 4.61 -> 1.47 dB, random +-12 dB 4.06 -> 0.01 dB, smooth curve 0.20 -> 0.01 dB; Ultra,
  alternating +-12 dB 0.81 -> 0.00 dB. High with alternating +-12 dB one-third-octave steps at 20-40 Hz stays about 9 dB
  off: an 85 ms FIR cannot resolve them (Max and Ultra can), and the display now shows it.
- **CPU**: minimum-phase sections run as a wavefront over each 32-sample block (four sections per AVX2 register, same
  arithmetic): -36 % in stereo, -50 % in mid/side and mono. AVX2 for the linear-phase direct head and partitions:
  -0.5 % of a core at High, -1.9 % at Ultra (48 kHz). The fixed cost of the plug-in with a flat curve and the editor
  closed: about 1.5 % -> 0.4 % of a core (integrated loudness no longer rescanned every block, display-only work only
  while it is read, a branch-free steady-state path). All with identical output.
- 245 parameters (new ones appended, so every 0.4.0 index is unchanged), state version 4.

### Fixed
- A session reload could move a skewed-range parameter by one ulp (for example a high-pass at 60 Hz), so a reloaded
  session did not render bit for bit like the original: saved values are now restored exactly.
- A damaged or hostile saved state could put NaN or an out-of-range value into a parameter (found by the new fuzz
  tests): every loaded value is now finite and inside its range.

### Not included, on purpose
- Mixed phase, multirate linear phase and non-uniformly partitioned convolution: not offered until a legal review of
  the related patents is done. (Multirate would not add precision at equal latency anyway.)
- macOS and AAX builds.

### Known limitations
- Listening tests with listeners, DAW tests and plug-in validators are still to be run (kit and protocol provided).
- Binaries are not code-signed.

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
