# ZYGOTE EQ

**The equalizer you play on the graph. No faders, no knobs, no pages: one graph, your mouse, and a curve that is the sound.**

![A new band with a double-click, the wheel for its width, a peak of the spectrum pulled down, the round menu, a curve drawn by hand](docs/images/zygote_eq_demo_v0.8.webp)

ZYGOTE EQ is an equalizer for voice, instruments, buses, mixing and mastering (VST3 and Standalone, Windows). Every band is a
point of light on a graph drawn by your graphics card at the rate of your monitor. It is free software (AGPL-3.0), written in
C++20 on JUCE, and the claims below come from measurements you can repeat with this repository.

## Everything happens on the graph

| you do | it does |
|---|---|
| **double-click** | a new band under the mouse; low or high at the ends it becomes a cut or a shelf, in the middle a bell |
| **pull the curve**, or **a peak of the spectrum** | a new bell that follows your hand; on a peak it is as wide as the peak. With Alt: a bell that moves with the music |
| **drag** a point | frequency and gain (on a cut: its resonance) |
| **wheel** | width; on a cut, its slope from 6 to 96 dB per octave. With Ctrl: gain. With Alt: dynamic range |
| **right-click** | the round menu: shape, stereo placement, dynamic, solo, invert, split, copy, delete. Press, move, let go is one stroke |
| **handles** | on the sides: width. The arrow: how far the band moves with the music. The zone on the spectrum: when it starts, when it is fully in, what it listens to |
| **double-click a point** | type it: `2.5k -3 1.4`, `A4`, `+3.5 dB` |
| **box, Ctrl or Shift + click** | select several bands; every gesture then moves all of them |
| **Alt + hold** on the graph, **middle button** on a point | hear only that region, or what that band acts on |
| **D** | draw the curve you want; the bands follow it |
| **drop a point outside the window** | it is gone |
| **H** | shows all the gestures |

Shift makes any move ten times finer, Alt keeps one direction. One gesture is one undo step.

![The round menu: shapes inside, everything else around them, a preview of the curve before you choose](docs/images/zygote_eq_ui_v0.8_menu.webp)

## The curve is the sound

The line on the graph is computed from the very filters that play or, in the linear and natural phase modes, measured on the
filter taps that play, plus what the dynamic bands are doing at this moment. The test suite sends an impulse through the whole
plug-in and compares the result with the line that was drawn:

| check | result |
|---|---|
| drawn curve against the sound: random settings, every phase mode, mid, side, left and right, 44.1 to 96 kHz | within **0.05 dB** wherever the curve is above -48 dB |
| the same at the frequency of each band | within **0.01 dB** |
| dynamic and spectral bands at work, in every phase mode | within **0.05 dB** |
| a dynamic band held anywhere on its way: 180 random settings of every shape, up to 30 dB of range | within **0.01 dB** |
| sound against independent formulas in Python, 900 random settings of 1 to 6 bands | median **0.0001 dB** up to 5 kHz, at most 0.0075 dB above; 95 % within 0.043 dB and 0.39 dB |
| the largest of those distances | 3.3 dB at 44.1 kHz, 0.64 dB at 96 kHz: low cuts set at 15 kHz and above |
| distortion and noise (THD+N, 100 Hz to 10 kHz, zero latency and linear phase) | -144 to -156 dB: the floor of 32-bit audio |
| the same while a dynamic band acts on a steady tone, 30 Hz to 14 kHz, the worst of six levels | -118 dB or better |

Near the top of the spectrum a digital filter cannot copy every analog curve. The graph draws the filter that plays, so what you
see stays true there too. Methods and full tables: [docs/MEASUREMENTS.md](docs/MEASUREMENTS.md).

## What is in it

**Bands**

- 32 bands: bell, low and high shelf, low and high cut, notch, band-pass, tilt, flat tilt, all-pass; 6 to 96 dB per octave.
- Each band on the stereo signal, or only on mid, side, left or right.
- **Dynamic bands**: any bell, shelf or tilt can move with the music. *Automatic* acts when the band is louder than it should be, given
  how loud everything else is: a sibilant moves it, a louder chorus does not. *Relative* finds what stands out of its surroundings,
  *Fixed* has a level. Times that follow the sound by themselves, ratio, soft knee, look-ahead where the phase mode has latency
  anyway, any region or the side-chain as trigger. You see and pull all of it on the spectrum.
- **Spectral bands**: inside the band only the frequencies that stand out move, each on its own, without latency.
- Three ways to add up: *Sum* (each point is its filter), *Proportional* (wide for small moves, narrow for large ones), *Exact* (the
  filters are solved so that the curve passes through every point).

![A dynamic band at work: the solid line is where it starts to act, the dashed one where its whole range is in use, the sides what it listens to; the read-out shows its last seconds](docs/images/zygote_eq_ui_v0.8_zone.webp)

![A spectral band: its threshold follows the spectrum, and only what rises above it comes down](docs/images/zygote_eq_ui_v0.8_spectral.webp)

**Phase**

- *Zero Latency*; *Natural Phase* (the analog response, magnitude and phase, 1.3 ms); *Linear Phase* (5 to 341 ms at 48 kHz).

**Picture**

- Drawn by the graphics card with light, glass and motion at the rate of the monitor: 200 pictures a second on the development
  machine (RTX 2060, 200 Hz). It rests when nothing moves, and slows to about half on fast monitors while the mouse is elsewhere.
- A spectrum measured anew for every picture, with the input, the highest levels, the side-chain, another instance of the plug-in or
  a kept moment behind it. Phase and group delay. Piano keyboard. Loudness (BS.1770) and true peak on the meters.
- Colour-blind safe palette, interface size 75 to 200 %, free window size.

**Help when you want it**

No model, no cloud: these measure your sound and calculate.

- *Advise* looks for what disturbs in your last twenty seconds (rumble, hum, rings, hard S, boomy notes, mud), plays dozens of
  settings through the equalizer itself and proposes what measurably helps. You hear the proposal at once, equally loud, before
  anything is written: a click on a point leaves it out, Enter keeps, Esc drops. When nothing needs correcting it says so (129 of 178
  good recordings).
- *My sound* learns the balance of finished tracks you drop on the graph and brings another sound closer to it, where those tracks
  agree with each other.
- *Which one sounds better?* Two sounds, equally loud, the curve hidden. A dozen choices at most; the curve it finds has to win twice
  against your sound as it is, or it proposes nothing.
- *Assist* keeps listening and marks what stands in the way; a click corrects it.
- *Match* brings the sound to a reference (a file, the side-chain or a captured passage) with at most eight ordinary bands.
- 199 factory presets of one to six bands, heard and seen while you browse; user presets, favourites, A/B/C with morphing and equal
  loudness, named undo history, MIDI learn.
- *Character*: subtle, warm or tape saturation after the curve, oversampled, without latency.
- Surround up to 9.1.6.

![Advise: what it found in a voice, each point with its reason; before and after are one click apart](docs/images/zygote_eq_ui_v0.8_advise.webp)

![Two sounds, equally loud: hover to hear, click the better one](docs/images/zygote_eq_ui_v0.8_duel.webp)

![The preset browser beside the graph: a click plays and draws a preset](docs/images/zygote_eq_ui_v0.8_browser.webp)

## Installation (Windows 10/11 x64)

1. Download `ZYGOTE-EQ-v0.8.0-windows-x64-VST3.zip` from [Releases](https://github.com/ZygoteCode/ZYGOTE-EQ/releases).
2. Copy the whole `ZYGOTE EQ.vst3` folder to `C:\Program Files\Common Files\VST3\` (administrator rights required).
3. Rescan plug-ins in your host: **ZYGOTE EQ** by **ZygoteCode**, category Fx | EQ.

A Standalone build is also provided. The binaries are not code-signed. The picture needs OpenGL 3.2; without it the processor
draws the same picture more slowly.

**Coming from 0.6.0 or earlier?** ZYGOTE EQ used to be a graphic equalizer with faders. Old sessions and presets open by themselves
as free bands with the same curve (within 0.73 dB on 24 random curves, mostly below 0.1 dB). Automation of the old faders has
nothing to drive any more: keep 0.6.0 for projects that depend on it. Details in [CHANGELOG.md](CHANGELOG.md).

## Building from source

Requirements: Visual Studio 2022 or later with the C++ workload (the script uses the CMake and Ninja bundled with Visual
Studio), Git, and optionally Python 3.11 for the validation.

```powershell
.\scripts\fetch_dependencies.ps1   # JUCE 9.0.7 and Catch2 v3.16.1 into External/
.\scripts\build.ps1                # Release build + all tests (DSP, plug-in, real VST3 host)
.\scripts\package_release.ps1      # release archives in dist/
```

Validation and pictures:

```powershell
uv venv .venv --python 3.11
uv pip install --python .venv\Scripts\python.exe -r Research\Python\requirements.txt
.\.venv\Scripts\python.exe -I Research\Python\zeq\validate_bands.py                          # sound against formulas
.\build\release\Tests\zygote_eq_plugin_tests.exe "[one-to-one]" -s                           # sound against the picture
.\build\release\Tools\zygote_eq_ui_snapshot.exe ui.png 1200 700 1 node                       # a picture of the editor
.\build\release\Tools\zygote_eq_host_check.exe "build\release\Source\ZygoteEQ_artefacts\Release\VST3\ZYGOTE EQ.vst3"
.\build\release\Tools\zygote_eq_same_sound.exe old.vst3 new.vst3                                  # an older version against this one, bit by bit
```

## Repository layout

```
Source/DSP/        JUCE-independent C++20 DSP: bands, section matching, dynamics, phase engine, advice, analysis, loudness
Source/Render/     the picture: triangles, glyph atlas, OpenGL renderer, processor renderer
Source/UI/         the graph: scene, mouse gestures, view; bars and preset browser
Source/            parameters, processor, editor, presets
Tests/             DSP, plug-in, gestures, picture against sound, real VST3 host (Catch2)
Tools/             offline renderer, snapshots and film of the editor, host check, comparison bench, listening-test page
Research/Python/   prototypes and independent validation (NumPy/SciPy)
Resources/Presets/ factory presets and their authoring framework
docs/              design of the graph, dynamics, advice, manual, mathematics, filters, phase, measurements (Italian)
```

## Still to do

Listening tests with people (the kit is in `Tools/ListeningTest`, the protocol in
[docs/LISTENING_TESTS.md](docs/LISTENING_TESTS.md)), sessions in a range of DAWs and with plug-in validators, CPU figures of the new
engine, macOS and AAX builds. Mixed phase, multirate linear phase and non-uniform partitions wait for a legal review of related
patents. See [docs/DEVELOPMENT_ROADMAP.md](docs/DEVELOPMENT_ROADMAP.md); a study of where machine learning would and would not help is
in [docs/AI_STUDY.md](docs/AI_STUDY.md): what needs no learning is in 0.8.0, the rest is not implemented.

## Prior art and references

Band-interaction compensation: J. S. Abel & D. P. Berners (ICMC 2004); V. Välimäki & J. Liski (IEEE SPL 2017); J. Liski &
V. Välimäki (DAFx-17); J. Rämö, V. Välimäki & B. Bank (IEEE/ACM TASLP 2014). Digital sections that follow analog ones: M. Vicanek,
"Matched Second Order Digital Filters" (2016); S. J. Orfanidis (JAES 1997). State-variable filter: A. Simper (Cytomic),
V. Zavalishin; behaviour under modulation: A. Wishnick (DAFx-14). Loudness: ITU-R BS.1770-5 and EBU Tech 3341. Audibility of group delay: J. Blauert & P. Laws (JASA 1978). The figures of what is
usual in speech, singing and songs were measured on LibriVox readings (public domain), VocalSet and vocadito (CC BY 4.0) and the FMA
dataset; no recording is in this repository ([docs/ADVICE.md](docs/ADVICE.md)). A commercial precedent for slider-accurate graphic equalizers exists (Rane
Perfect-Q, US patent 7,266,205, whose status has not been verified). ZYGOTE EQ is an independent implementation and is not
affiliated with any product or company mentioned in its documentation.

## License

ZYGOTE EQ is released under the **GNU Affero General Public License v3.0** (see `LICENSE`). It is built with JUCE under
JUCE's AGPLv3 licence option; third-party components are listed in `THIRD_PARTY_NOTICES.md`. VST is a registered
trademark of Steinberg Media Technologies GmbH.
