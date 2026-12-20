# Changelog

All notable changes to ZYGOTE EQ are documented in this file. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the project uses [Semantic Versioning](https://semver.org/).

## [Unreleased]

### Added
- Build system: CMake + Ninja + MSVC, JUCE 9.0.7 and Catch2 v3.16.1 pinned by `scripts/fetch_dependencies.ps1`.
- JUCE-independent DSP library `zygote_eq_dsp`:
  - in-house radix-2 complex and real FFT (no third-party dependency), verified against a direct DFT;
  - double-precision Transposed Direct Form II biquad with closed-form magnitude evaluation;
  - Audio EQ Cookbook bilinear designs (bell, low/high shelf, low/high pass, band-pass, notch), first-order sections,
    Butterworth section Q and octave/Q conversions, with input validation;
  - 10, 15 and 31-band layouts on exact IEC 61260-1 base-10 centres with ISO 266 nominal labels.
- Tests: FFT accuracy and round trip, filter gains and asymptotes, boost/cut reciprocity, stability over the full
  parameter grid at 44.1–192 kHz, allocation-free FFT.
