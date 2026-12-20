# ZYGOTE EQ

**Professional graphic equalizer plugin (VST3) built on the ZYGOTE Perceptual Band Architecture.**

> **Status: in development.** There is no release yet. This repository is pushed after every development step;
> the first public release (v0.1.0, VST3 for Windows x64) will be announced in [Releases](https://github.com/ZygoteCode/ZYGOTE-EQ/releases)
> together with its measurement report. Nothing below is described as finished unless it is implemented and tested.

ZYGOTE EQ is a universal graphic equalizer (voice, instruments, buses, mix and mastering) with particular care for
vocal equalization. Its core is the **ZYGOTE Perceptual Band Architecture (ZPBA)**, which addresses a basic weakness
of graphic equalizers: when several bands move at once their responses overlap, so the curve you hear does not match
the shape drawn by the sliders. ZPBA treats the sliders as a target curve, solves for the band filters that reproduce
it, and always displays the response the DSP actually produces.

## Design goals

- 10, 15 and 31-band layouts on standard centre frequencies (exact IEC 61260-1 base-10 centres, ISO 266 nominal labels).
- Three band behaviours: **Classic** (conventional band summation), **Precision** (target-curve reconstruction with
  measured accuracy) and **Musical** (smooth, gain-dependent bandwidth).
- Three phase strategies with documented trade-offs: **Minimum phase** (zero latency), **Linear phase** (FIR, latency
  reported to the host) and a **Mixed phase** option if measurements justify it.
- Deterministic, explainable analysis tools: resonance detection with confidence, spectral problem finder, spectral
  audition, A/B/C comparison with level matching, signal-aware gain compensation, BS.1770 loudness metering.
- An adaptive spectral EQ that acts only when a measurable condition is met.
- A library of 150+ verified presets presented as starting points, never as universal corrections.
- Every claim backed by a reproducible measurement; no machine learning, no cloud processing.

## What exists today

| Area | State |
|---|---|
| Build system (CMake + Ninja + MSVC, JUCE 9.0.7, Catch2 3.16.1) | done |
| In-house radix-2 FFT (complex and real), verified against a direct DFT | done, tested |
| Biquad library (TDF-II, double precision): bell, shelves, HP/LP, band-pass, notch, first-order, Butterworth Q | done, tested (stability over the full parameter grid at 44.1–192 kHz) |
| Band layouts (10 / 15 / 31 bands) | done, tested |
| Research phase (graphic EQ architectures, filter design, analysis tools, product landscape) | in progress |
| ZPBA, phase engine, plugin, GUI, analysis tools, presets | planned (see `docs/DEVELOPMENT_ROADMAP.md` once published) |

## Building (Windows)

Requirements: Visual Studio 2022 or later with the C++ workload (the build script uses the CMake and Ninja bundled with
Visual Studio), Git.

```powershell
.\scripts\fetch_dependencies.ps1   # JUCE 9.0.7 and Catch2 v3.16.1 into External/
.\scripts\build.ps1                # Release build + tests
```

## Repository layout

```
Source/DSP/      JUCE-independent C++20 DSP library (filters, FFT, ZPBA, phase engine, analysis)
Tests/           Catch2 unit, regression and stability tests
scripts/         dependency fetch, build and packaging scripts
docs/            architecture, mathematics, measurements and research notes
```

## License

ZYGOTE EQ is free software released under the **GNU Affero General Public License v3.0** (see `LICENSE`). It is built
with JUCE under JUCE's AGPLv3 licence option; third-party components are listed in `THIRD_PARTY_NOTICES.md`.
VST is a registered trademark of Steinberg Media Technologies GmbH.
