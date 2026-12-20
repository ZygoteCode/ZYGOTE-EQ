# ZYGOTE EQ

**Professional graphic equalizer plugin (VST3) built on the ZYGOTE Perceptual Band Architecture — what you draw is what you get, and the curve on screen is the curve you hear.**

![ZYGOTE EQ 0.1.0](docs/images/zygote_eq_ui_v0.1.png)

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

## Features (v0.1.0)

- **Three band behaviours**
  - *Classic* — constant-Q bands at the slider gains: the traditional graphic EQ, bands add up (the status bar shows by how much).
  - *Precision* — ZPBA band-interaction compensation: every slider is the gain you get at its frequency.
  - *Musical* — proportional-Q bands: wide and gentle for small moves, more focused for large ones, with a Width control.
- **10 / 15 / 31 bands** on exact IEC 61260-1 base-ten centres with ISO 266 nominal labels; each layout keeps its own
  sliders, and switching layout carries the curve over.
- **Analog-matched bells** that are not squeezed near Nyquist (a 15.8 kHz, Q 4.3, +12 dB bell at 48 kHz deviates
  0.47 dB from the analog bell instead of 4.7 dB with the standard bilinear design).
- **Butterworth high- and low-pass filters**, 6 to 48 dB/octave.
- **Stereo, Mid, Side, Left or Right** processing.
- **Frequency response display** computed from the very filters that process the audio: actual response, dashed target
  curve, individual band curves, target-minus-result difference, draggable band markers.
- **Spectrum analyser** (pre and post, 2k–32k FFT, averaging, peak hold, fractional-octave smoothing, display tilt).
- **Graphic faders** with multi-selection and group moves, fine adjustment, keyboard control, reset/invert/flatten.
- **Stability report** in the status bar: deviation from the sliders, peak and lowest gain, headroom warnings.
- **165 factory presets** in eight categories (Vocal, Singing, Podcast & Broadcast, Instruments, Mixing, Mastering,
  Creative, Technical), each described as a starting point (use case, source, expected result, warnings) and checked
  through the DSP by the test suite; user presets, favourites, undo/redo.
- **Zero latency** (minimum phase), click-free parameter smoothing, real-time safe (no allocation or locks in the audio
  callback), output independent of the host block size.

## Measured results

| measurement | result |
|---|---|
| Precision mode, 300 random ±12 dB settings per configuration (31/15/10 bands, 44.1/48/96 kHz) | ≤ 0.005 dB at the band centres; ≤ 1.55 dB from the mean of the neighbouring sliders at the band midpoints; ≤ 0.97 dB overshoot between bands |
| Classic mode, same settings | up to 6.98 dB at the band centres |
| Audio path versus an independent Python/SciPy model (45 configurations) | ≤ 0.00033 dB |
| CPU, 31 bands Precision, stereo (Ryzen 5 3600, one core) | 1.45 % at 48 kHz, 3.05 % at 96 kHz |
| One ZPBA solve, 31 bands | 69 µs |
| Latency | 0 samples |
| Factory presets (165), each solved at 44.1/48/96 kHz | stable sections; Precision centre error < 0.05 dB; peak ≤ 18 dB; pink-noise level change within ±6 dB unless the preset warns about it |

Design trade-off, stated openly: Precision mode is exact at the slider frequencies; between band centres the response is
the smooth sum of the band filters, not a straight line between sliders. Weighting the midpoints equally would bring the
midpoint error to about 0.83 dB at the cost of about 0.58 dB at the centres (measured), comparable with published
accurate graphic-equalizer designs. Details, methods and literature comparison:
[docs/MEASUREMENTS.md](docs/MEASUREMENTS.md) and [docs/MATHEMATICAL_MODEL.md](docs/MATHEMATICAL_MODEL.md) (documentation
in Italian).

## Installation (Windows 10/11 x64)

1. Download `ZYGOTE-EQ-v0.1.0-windows-x64-VST3.zip` from [Releases](https://github.com/ZygoteCode/ZYGOTE-EQ/releases).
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

Validation harness:

```powershell
uv venv .venv --python 3.11
uv pip install --python .venv\Scripts\python.exe -r Research\Python\requirements.txt
.\.venv\Scripts\python.exe -I Research\Python\zeq\validate_cpp.py
```

## Repository layout

```
Source/DSP/        JUCE-independent C++20 DSP: filters, FFT, ZPBA solver, processor, spectrum analyser
Source/            plugin: parameters, processor, editor, presets, UI (ZYGOTE visual style)
Tests/             unit, integration and real VST3-host tests (Catch2)
Tools/             offline renderer, CPU benchmark, off-screen UI snapshot
Research/Python/   prototypes and independent validation (NumPy/SciPy)
Resources/Presets/ factory presets and their authoring framework
docs/              architecture, mathematics, filter design, phase, measurements, validation, research (Italian)
```

## Roadmap

Next: linear-phase and mixed-phase modes, adaptive spectral EQ, resonance detection with confidence, spectral problem
finder, spectral audition, A/B/C comparison with loudness matching, signal-aware gain compensation, BS.1770 loudness
metering, then a final validation round with listening tests. See [docs/DEVELOPMENT_ROADMAP.md](docs/DEVELOPMENT_ROADMAP.md).

The DSP components for these features are already in the repository with their tests — BS.1770 loudness meter (EBU
Tech 3341 cases within ±0.1 LU), uniformly partitioned convolution, linear- and mixed-phase FIR design, adaptive band,
signal-aware gain compensation and a resonance detector — and build with `.\scripts\build.ps1 -M6`; they are not part
of the plugin yet.

## Prior art and references

Band-interaction compensation is established research: J. S. Abel & D. P. Berners (ICMC 2004); V. Välimäki & J. Liski,
"Accurate cascade graphic equalizer" (IEEE SPL 2017); J. Liski & V. Välimäki, "The quest for the best graphic equalizer"
(DAFx-17); J. Rämö, V. Välimäki & B. Bank, "High-precision parallel graphic equalizer" (IEEE/ACM TASLP 2014). Matched
filter design after M. Vicanek, "Matched Second Order Digital Filters" (2016); state-variable filter after A. Simper
(Cytomic). A commercial precedent for slider-accurate graphic EQs exists (Rane Perfect-Q, US patent 7,266,205, whose
status has not been verified). ZYGOTE EQ is an independent implementation and is not affiliated with any product or
company mentioned in its documentation.

## License

ZYGOTE EQ is released under the **GNU Affero General Public License v3.0** (see `LICENSE`). It is built with JUCE under
JUCE's AGPLv3 licence option; third-party components are listed in `THIRD_PARTY_NOTICES.md`. VST is a registered
trademark of Steinberg Media Technologies GmbH.
