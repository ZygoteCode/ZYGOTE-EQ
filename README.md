# ZYGOTE EQ

**Professional graphic equalizer plugin (VST3) built on the ZYGOTE Perceptual Band Architecture — what you draw is what you get, and the curve on screen is the curve you hear.**

![ZYGOTE EQ 0.2.0 — linear phase with two adaptive bands acting](docs/images/zygote_eq_ui_v0.2.png)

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

## Features (v0.3.0)

**Equalizer**

- **Three band behaviours** — *Classic* (constant-Q bands at the slider gains: the traditional graphic EQ, the status bar
  shows by how much bands add up), *Precision* (ZPBA band-interaction compensation: every slider is the gain you get at
  its frequency), *Musical* (proportional-Q bands with a Width control).
- **10 / 15 / 31 bands** on exact IEC 61260-1 base-ten centres with ISO 266 nominal labels; each layout keeps its own
  sliders, and switching layout carries the curve over.
- **Minimum or linear phase.** Minimum phase: zero latency, analog-matched bells that are not squeezed near Nyquist.
  Linear phase: an FIR with the same magnitude (window method on a 2x finer grid), uniformly partitioned convolution with
  two impulse-response slots sharing one input history, so curve changes cross-fade without gaps. Three qualities
  (4096 / 8192 / 16384 taps at 48 kHz; 48 / 91 / 176 ms latency, reported to the host).
- **Butterworth high- and low-pass filters**, 6 to 48 dB/octave; **Stereo, Mid, Side, Left or Right** processing (exact in
  both phase modes; the untouched part stays aligned with the latency).

**Dynamic and analysis tools**

- **Adaptive Spectral EQ**: four bands that act only while a measurable condition holds — the band's level relative to its
  spectral neighbourhood (independent of the input gain) or an absolute level — with threshold, range, cut or boost,
  attack, release and sensitivity; their live action is drawn on the response display.
- **Resonance detection with confidence**: a deterministic detector separates fixed resonances from note partials. It finds
  them in broadband content (harmonic model, masked long-term spectrum, five confidence sub-scores shown to the user) and,
  in clean tonal material, through the partials that pass through them more loudly than their neighbours, consistently
  across notes; one click turns a resonance into an adaptive band.
- **Spectral problem finder**: compares the input's long-term spectrum with the programme's own spectral trend (never with
  a "correct" curve) and explains each finding — mud, boxiness, harshness, sibilance, thin or dull balance, rumble —
  with its measured size and a starting move you can apply and undo.
- **Spectral audition**: listen to any region of the input alone (Alt + drag on the display, or LISTEN on a finding).
- **A/B/C comparison with level matching**: three independent curves; MATCH plays each at the input's loudness.
- **Gain compensation**: off, curve-based (reference spectrum) or programme-based (the input's long-term spectrum),
  RMS or K-weighted.
- **BS.1770 loudness metering** (momentary, short-term, integrated) of input and output, next to peak/RMS meters.

**Display and workflow**

- **Frequency response display** computed from the very filters that process the audio: actual response (including
  what the adaptive bands are doing), dashed target curve, band curves, target-minus-result, resonance markers, problem
  regions; **spectrum analyser** (pre/post, 2k–32k FFT, averaging, peak hold, fractional-octave smoothing, tilt).
- **Graphic faders** with multi-selection and group moves, fine adjustment, keyboard control, reset/invert/flatten.
- **165 factory presets** in eight categories (Vocal, Singing, Podcast & Broadcast, Instruments, Mixing, Mastering,
  Creative, Technical), each described as a starting point and checked through the DSP by the test suite; user presets,
  favourites, undo/redo.
- **Real-time safe** (no allocation or locks in the audio callback; FIR designs and analysis on a service thread),
  output independent of the host block size, deterministic offline renders.

![Analysis page: resonance candidates and problem finder on a test signal](docs/images/zygote_eq_ui_v0.2_analysis.png)

## Measured results

| measurement | result |
|---|---|
| Precision mode, 300 random ±12 dB settings per configuration (31/15/10 bands, 44.1/48/96 kHz) | ≤ 0.005 dB at the band centres; ≤ 1.55 dB from the mean of the neighbouring sliders at the band midpoints; ≤ 0.97 dB overshoot between bands |
| Classic mode, same settings | up to 6.98 dB at the band centres |
| Audio path versus an independent Python/SciPy model (45 configurations) | ≤ 0.00033 dB |
| Linear phase versus the minimum-phase magnitude, vocal curve, 200 Hz–20 kHz (Standard / High / Max) | 0.0024 / 0.000006 / < 0.00001 dB (20–200 Hz: ≤ 0.014 dB) |
| Linear phase, ±12 dB test battery, 200 Hz–20 kHz (Standard / High / Max) | 1.75 / 0.054 / 0.0016 dB (below 200 Hz the FIR length limits pathological curves) |
| CPU, 31 bands Precision, stereo (Ryzen 5 3600, one core, 48 / 96 kHz) | minimum phase 1.67 / 3.17 %; linear phase High 0.96 / 2.71 %; everything on 2.16 / 5.10 % |
| One ZPBA solve, 31 bands / one linear-phase FIR design (High) | 72 µs / 2.3 ms (service thread) |
| Latency | 0 samples (minimum phase); N/2 + 256 samples (linear phase) |
| THD+N of the signal path (100 Hz / 1 kHz / 10 kHz, 0 / -20 / -60 dBFS, minimum and linear phase) | -145 to -157 dB: the noise floor of 32-bit float; an adaptive band in its knee -109 dB |
| Resonance detector, pink noise through a +9 dB, Q 8 resonance at 315 Hz (10 s) | f within 0.12 %, Q within 18 %, confidence 0.86; melodies without a resonance stay below 0.52 |
| Resonance detector, clean sawtooth melody through the same resonance, no noise | found through the partials: 308.7 Hz, Q 7.7, confidence 0.80 |
| Factory presets (165), each solved at 44.1/48/96 kHz | stable sections; Precision centre error < 0.05 dB; peak ≤ 18 dB; pink-noise level change within ±6 dB unless the preset warns about it |

Design trade-offs, stated openly: Precision mode is exact at the slider frequencies; between band centres the response is
the smooth sum of the band filters, not a straight line between sliders. Linear phase adds latency and pre-ringing on
strong low-frequency moves, and its low-frequency resolution depends on the FIR length. Details, methods and literature
comparison: [docs/MEASUREMENTS.md](docs/MEASUREMENTS.md), [docs/PHASE_BEHAVIOUR.md](docs/PHASE_BEHAVIOUR.md) and
[docs/MATHEMATICAL_MODEL.md](docs/MATHEMATICAL_MODEL.md) (documentation in Italian).

## Installation (Windows 10/11 x64)

1. Download `ZYGOTE-EQ-v0.3.0-windows-x64-VST3.zip` from [Releases](https://github.com/ZygoteCode/ZYGOTE-EQ/releases).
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
Tools/             offline renderer, CPU benchmark, off-screen UI snapshot
Research/Python/   prototypes and independent validation (NumPy/SciPy)
Resources/Presets/ factory presets and their authoring framework
docs/              architecture, mathematics, filter design, phase, measurements, validation, research (Italian)
```

## Roadmap

The automated part of the final validation is done (distortion, chaos run, block sizes, sample rates, VST3 host). Still to do,
with people and software the project has not run: listening tests, tests in a range of DAWs and plug-in validators (protocol
in [docs/LISTENING_TESTS.md](docs/LISTENING_TESTS.md)), calibration of the detector and problem-finder thresholds on labelled
real recordings, and mixed phase once its patent situation is checked. See [docs/DEVELOPMENT_ROADMAP.md](docs/DEVELOPMENT_ROADMAP.md).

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
