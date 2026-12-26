# ZYGOTE EQ

**Professional graphic equalizer plugin (VST3) built on the ZYGOTE Perceptual Band Architecture — what you draw is what you get, and the curve on screen is the curve you hear.**

![ZYGOTE EQ 0.6.0 — the graphic page: phase modes MIN / LINEAR / NATURAL and the Character row](docs/images/zygote_eq_ui_v0.6.png)

ZYGOTE EQ is a 10, 15 or 31-band graphic equalizer for voice, instruments, buses, mixing and mastering, with particular
care for vocal equalization. It is free software (AGPL-3.0), written in C++20 on JUCE, and every claim below is backed by
a reproducible measurement in this repository.

## The problem it solves

On a conventional graphic equalizer the bands overlap, so neighbouring sliders add up: the response you get departs from
the shape the sliders draw. Measured on 300 random settings within ±12 dB, plain band summation (our Classic mode) misses
the sliders at the band centres by up to **6.98 dB** (31 bands, 48 kHz).

The **ZYGOTE Perceptual Band Architecture (ZPBA)** treats the sliders as target gains at their band frequencies and solves
for the band filter gains (Newton iterations with an exact Jacobian on the real digital responses), so that the summed
response hits every slider. Measured on the same random settings, Precision mode stays within **0.005 dB** at every band
centre, at 44.1, 48 and 96 kHz, for all three layouts.

## What's new in 0.6.0

- **Natural phase at 64 samples** (1.3 ms at 48 kHz): an FIR of the analog prototype, magnitude and phase, with no
  cramping near Nyquist and no pre-ringing beyond the delay; within 0.13 dB and 0.07 degree of the target at 48 kHz.
- **Linear phase down to 256 samples**: three shorter qualities (Low, Lower, Lowest: 2048 / 1024 / 512 taps).
- **Surround up to 9.1.6**: stereo pairs as stereo equalizers, lone channels (centre, LFE) in the mid signal, linked
  levels, one latency, BS.1770 surround loudness over every channel.
- **Character**: Subtle, Warm and Tape saturation after the curve, level compensated, oversampled with zero-latency
  elliptic half-bands (aliasing -144 dB at drive 12), about 1 % of a core; Clean (default) is bit-exact.
- **Phase and group-delay views**, **UI size** 75-200 %, **musical note** read-out.
- **Nothing changes for 0.5.0 users**: every earlier baseline scenario and preset renders bit for bit, and automation of
  Phase Mode and Quality recorded with 0.5.0 keeps its meaning. Full list in [CHANGELOG.md](CHANGELOG.md).

## Features (v0.6.0)

**Equalizer**

- **Four band behaviours** — *Classic* (constant-Q bands at the slider gains: the traditional graphic EQ, the status bar
  shows by how much bands add up), *Precision* (ZPBA band-interaction compensation: every slider is the gain you get at
  its frequency), *Musical* (proportional-Q bands with a Width control) and *Perceptual* (the Precision bands solved for
  the smallest error the ear resolves between band centres, weighted by auditory filter widths; measured: lower
  ERB-weighted error than Precision in 18 of 18 test settings, at the cost of up to 0.2-1.5 dB at the centres).
- **Freehand drawing**: DRAW (or Ctrl + drag) paints the curve across the display, one undo step per stroke.
- **Match EQ**: capture a reference from the input or the sidechain, or load an audio file at any sample rate; capture the
  programme; the long-term spectra, the match curve and the fader values are shown before you apply them through ZPBA.
- **10 / 15 / 31 bands** on exact IEC 61260-1 base-ten centres with ISO 266 nominal labels; each layout keeps its own
  sliders, and switching layout carries the curve over.
- **Minimum, linear or natural phase.** Minimum phase: zero latency, analog-matched bells that are not squeezed near
  Nyquist. Linear phase: an FIR with the same magnitude (window method on a 2x finer grid, corrected at the fader
  centres), partitioned convolution with a zero-latency time-domain head and two impulse-response slots sharing one input
  history, so curve changes cross-fade without gaps. Seven qualities (512 to 32768 taps at 48 kHz; latency exactly half
  the FIR: 5.3 ms to 341 ms, reported to the host). Natural phase: the analog prototype's magnitude and phase as an FIR
  delayed by 64 samples (1.3 ms), whatever the quality.
- **Surround up to 9.1.6** (16 channels): stereo pairs run as stereo equalizers, lone channels in the mid signal, with
  linked levels and one latency; loudness and true peak over every channel.
- **Character**: Clean, Subtle, Warm or Tape saturation after the curve with a level-compensated Drive (0-24 dB),
  oversampled to 176.4 kHz or more with zero-latency polyphase elliptic half-bands.
- **Butterworth high- and low-pass filters**, 6 to 48 dB/octave; **Stereo, Mid, Side, Left or Right** processing (exact in
  both phase modes; the untouched part stays aligned with the latency).

**Dynamic and analysis tools**

- **Adaptive Spectral EQ**: four bands that act only while a measurable condition holds — the band's level relative to its
  adjacent bands (independent of the input gain, for narrow resonances) or an absolute level (de-essing, dynamic EQ) —
  with threshold, range, cut or boost, attack, release and sensitivity, a **stereo route per band** (Stereo, Mid, Side,
  Left, Right) and **sidechain detection** (optional sidechain input, aligned with the latency in linear phase). Band-pass
  filters matched to the analog prototype up to Nyquist; **LISTEN** plays what a band's detector hears and **delta** what
  the band changes; their live action is drawn on the response display.
- **Resonance detection with confidence**: a deterministic detector separates fixed resonances from note partials. It finds
  them in broadband content (harmonic model, masked long-term spectrum, five confidence sub-scores shown to the user) and,
  in clean tonal material, through the partials that pass through them more loudly than their neighbours, consistently
  across notes; one click turns a resonance into an adaptive band.
- **Spectral problem finder**: compares the input's long-term spectrum with the programme's own spectral trend (never with
  a "correct" curve) and explains each finding — mud, boxiness, harshness, sibilance, thin or dull balance, rumble —
  with its measured size and a starting move you can apply and undo.
- **Spectral audition**: listen to any region of the input alone (Alt + drag on the display, LISTEN on a finding, or
  Alt + click on a fader for that band).
- **A/B/C comparison with level matching and morphing**: three independent curves; MATCH plays each at the input's
  loudness; a morph strip under the buttons blends the stored curves continuously, and a blend can be stored in a slot.
- **Stability check**: markers where the realised curve rises above the target between bands, and a headroom estimate
  (input true peak, the curve's level change on the programme spectrum, gains and the measured change of the crest
  factor) next to the output true peak.
- **Gain compensation**: off, curve-based (reference spectrum) or programme-based (the input's long-term spectrum),
  RMS or K-weighted.
- **BS.1770 loudness metering** (momentary, short-term, integrated) of input and output, next to peak/RMS meters.

**Display and workflow**

- **Frequency response display** computed from the very filters that process the audio: actual response (including
  what the adaptive bands are doing), dashed target curve, band curves, target-minus-result, resonance markers, problem
  regions, **phase or group delay** of what plays, frequency and musical note under the mouse; **spectrum analyser**
  (pre/post, 2k–32k FFT, averaging, peak hold, fractional-octave smoothing, tilt, freeze, snapshots, sidechain).
- **UI size** 75-200 % on top of the host's display scale, freely resizable window, colour-blind safe palette.
- **Graphic faders** with multi-selection and group moves, fine adjustment, keyboard control, reset/invert/flatten.
- **189 factory presets** (24 of them with adaptive bands: de-essers, resonance and boom control, harshness, sidechain
  unmasking, dynamic air) in eight categories (Vocal, Singing, Podcast & Broadcast, Instruments, Mixing, Mastering,
  Creative, Technical), each described as a starting point and checked through the DSP by the test suite; user presets,
  favourites, undo/redo.
- **Real-time safe** (no allocation or locks in the audio callback; FIR designs and analysis on a service thread),
  output independent of the host block size, deterministic offline renders.

![Group delay view: a 60 Hz high-pass and two bells, latency included](docs/images/zygote_eq_ui_v0.6_groupdelay.png)

![Match page: reference and programme spectra, the match curve and the fader values it gives](docs/images/zygote_eq_ui_v0.4_match.png)

![Adaptive page: four bands with stereo route, detector source and listening buttons](docs/images/zygote_eq_ui_v0.4_adaptive.png)

## Measured results

| measurement | result |
|---|---|
| Precision mode, 300 random ±12 dB settings per configuration (31/15/10 bands, 44.1/48/96 kHz) | ≤ 0.005 dB at the band centres; ≤ 1.55 dB from the mean of the neighbouring sliders at the band midpoints; ≤ 0.97 dB overshoot between bands |
| Classic mode, same settings | up to 6.98 dB at the band centres |
| Audio path versus an independent Python/SciPy model (45 configurations) | ≤ 0.00033 dB |
| Linear phase versus the minimum-phase magnitude, vocal curve, 200 Hz–20 kHz (Standard / High / Max) | 0.0024 / 0.000006 / < 0.00001 dB (20–200 Hz: ≤ 0.014 dB) |
| Linear phase, ±12 dB test battery, 200 Hz–20 kHz (Standard / High / Max) | 1.75 / 0.054 / 0.0016 dB (below 200 Hz the FIR length limits pathological curves) |
| CPU, 31 bands Precision, stereo (Ryzen 5 3600, one core, 48 / 96 kHz) | minimum phase 1.04 / 1.97 % in 0.4.0 (quiet machine); 0.5.0 on a loaded machine, A/B in one process: -36 % (stereo), -50 % (mid/side) with identical output; flat curve 0.16 % (DSP) and about 0.4 % (plug-in, editor closed) |
| Linear phase, largest error at the fader centres on the plug-in (High: smooth / alternating +-6 / random +-12 dB) | 0.01 / 1.47 / 0.01 dB (0.4.0: 0.20 / 4.61 / 4.06); Ultra alternating +-12 dB 0.00 dB |
| Relative adaptive detection, +12 dB resonance on pink noise (Q 1-8) | Focused +7.4 to +8.9 dB, Wide +3.4 to +6.5 dB; pink noise about 0 dB |
| True peak (4x oversampled) | 997 Hz within 0.05 dB; an fs/4 sine sampled 3 dB below its peak reads 0 dBTP within 0.15 dB |
| One ZPBA solve, 31 bands (Precision / Perceptual) / one linear-phase FIR design (High) | 76 / 235 µs / 2.9 ms (service thread) |
| Latency | 0 samples (minimum phase); 64 samples at 44.1-48 kHz (natural phase); N/2 samples (linear phase: 256 to 16384 samples at 48 kHz, no block latency) |
| Natural phase against the analog target, 100 Hz–20 kHz (48 / 96 kHz) | 0.13 dB and 0.07 degree / 0.02 dB and 0.04 degree |
| Character: small-signal gain (every mode and rate) / aliasing of 7 kHz at -6 dBFS (drive 6 / 12 / 24 dB) | within 0.0006 dB / -165 / -144 / -86 dB |
| Character oversampling half-bands (110 dB design, 7 / 4 / 3 sections) | pass band flat within 3e-11 dB; stop band -112 / -133 / -146 dB |
| CPU, 31 bands, stereo, 48 kHz (loaded machine) | natural phase High 1.1 %; Character +1.0 %; linear Lowest 1.0 % |
| Adaptive band filters near Nyquist (48 kHz, 18 kHz, ±9 dB) | error against the analog prototype 1.2-2.4 dB (bilinear: 5.0-8.4 dB); exactly the set gain at the centre frequency |
| Match EQ: a known curve recovered from programme and reference spectra | within 0.17 dB (same programme), 0.32 dB (independent noise) |
| THD+N of the signal path (100 Hz / 1 kHz / 10 kHz, 0 / -20 / -60 dBFS, minimum and linear phase) | -145 to -157 dB: the noise floor of 32-bit float; an adaptive band in its knee -109 dB |
| Resonance detector, pink noise through a +9 dB, Q 8 resonance at 315 Hz (10 s) | f within 0.12 %, Q within 18 %, confidence 0.86; melodies without a resonance stay below 0.52 |
| Resonance detector, clean sawtooth melody through the same resonance, no noise | found through the partials: 308.7 Hz, Q 7.7, confidence 0.80 |
| Factory presets (189), each solved at 44.1/48/96 kHz | stable sections; Precision centre error < 0.05 dB; peak ≤ 18 dB; pink-noise level change within ±6 dB unless the preset warns about it; every adaptive preset band acts on its target and stays neutral on neutral material |

Design trade-offs, stated openly: Precision mode is exact at the slider frequencies; between band centres the response is
the smooth sum of the band filters, not a straight line between sliders. Linear phase adds latency and pre-ringing on
strong low-frequency moves, and its low-frequency resolution depends on the FIR length. Details, methods and literature
comparison: [docs/MEASUREMENTS.md](docs/MEASUREMENTS.md), [docs/PHASE_BEHAVIOUR.md](docs/PHASE_BEHAVIOUR.md) and
[docs/MATHEMATICAL_MODEL.md](docs/MATHEMATICAL_MODEL.md) (documentation in Italian).

## Installation (Windows 10/11 x64)

1. Download `ZYGOTE-EQ-v0.6.0-windows-x64-VST3.zip` from [Releases](https://github.com/ZygoteCode/ZYGOTE-EQ/releases).
2. Copy the whole `ZYGOTE EQ.vst3` folder to `C:\Program Files\Common Files\VST3\` (administrator rights required).
3. Rescan plug-ins in your host: **ZYGOTE EQ** by **ZygoteCode**, category Fx | EQ.

A Standalone build is also provided. The binaries are not code-signed.

## Building from source

Requirements: Visual Studio 2022 or later with the C++ workload (the script uses the CMake and Ninja bundled with Visual
Studio), Git, and optionally Python 3.11 for the validation harness.

```powershell
.\scripts\fetch_dependencies.ps1   # JUCE 9.0.7 and Catch2 v3.16.1 into External/
.\scripts\build.ps1                # Release build + all tests (DSP, plugin integration, real VST3 host)
.\scripts\package_release.ps1      # release archives in dist/
```

Validation harness and measurements:

```powershell
uv venv .venv --python 3.11
uv pip install --python .venv\Scripts\python.exe -r Research\Python\requirements.txt
.\.venv\Scripts\python.exe -I Research\Python\zeq\validate_cpp.py
.\build\release\Tools\zygote_eq_perf.exe
.\build\release\Tests\zygote_eq_tests.exe "[.measure]" -s
```

## Repository layout

```
Source/DSP/        JUCE-independent C++20 DSP: filters, FFT, ZPBA solver, linear-phase engine, adaptive bands,
                   gain compensation, loudness, resonance detector, problem finder, processor
Source/            plugin: parameters, processor, editor, presets, UI (ZYGOTE visual style)
Tests/             unit, integration and real VST3-host tests (Catch2)
Tools/             offline renderer, CPU benchmark, off-screen UI snapshot, comparative measurement bench
                   (CompareBench) and ABX/MUSHRA listening-test page (ListeningTest)
Research/Python/   prototypes and independent validation (NumPy/SciPy)
Resources/Presets/ factory presets and their authoring framework
docs/              architecture, mathematics, filter design, phase, measurements, validation, research (Italian)
```

## Roadmap

The automated validation is done (distortion, chaos and fuzz runs, block sizes, sample rates, VST3 host, bit-exact
baselines, AddressSanitizer). Still to do, with people and software the project has not run: listening tests (the kit is
in `Tools/ListeningTest`, the protocol in [docs/LISTENING_TESTS.md](docs/LISTENING_TESTS.md)), tests in a range of DAWs and
plug-in validators, calibration of the detector and problem-finder thresholds on labelled real recordings, macOS and AAX
builds (they need a Mac and Avid's signing tools), and mixed phase, multirate linear phase and non-uniform partitioned
convolution once a legal review of the related patents is done. See [docs/DEVELOPMENT_ROADMAP.md](docs/DEVELOPMENT_ROADMAP.md).

A study of where machine learning would really help - and where it would not - is in [docs/AI_STUDY.md](docs/AI_STUDY.md)
(Italian). Nothing in it is implemented or trained yet.

## Prior art and references

Band-interaction compensation is established research: J. S. Abel & D. P. Berners (ICMC 2004); V. Välimäki & J. Liski,
"Accurate cascade graphic equalizer" (IEEE SPL 2017); J. Liski & V. Välimäki, "The quest for the best graphic equalizer"
(DAFx-17); J. Rämö, V. Välimäki & B. Bank, "High-precision parallel graphic equalizer" (IEEE/ACM TASLP 2014). Matched
filter design after M. Vicanek, "Matched Second Order Digital Filters" (2016); state-variable filter after A. Simper
(Cytomic); loudness after ITU-R BS.1770-5 and EBU Tech 3341; howling-detection features after T. van Waterschoot &
M. Moonen (JAES 2010). A commercial precedent for slider-accurate graphic EQs exists (Rane Perfect-Q, US patent 7,266,205,
whose status has not been verified). ZYGOTE EQ is an independent implementation and is not affiliated with any product or
company mentioned in its documentation.

## License

ZYGOTE EQ is released under the **GNU Affero General Public License v3.0** (see `LICENSE`). It is built with JUCE under
JUCE's AGPLv3 licence option; third-party components are listed in `THIRD_PARTY_NOTICES.md`. VST is a registered
trademark of Steinberg Media Technologies GmbH.
