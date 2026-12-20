"""ZYGOTE EQ factory preset authoring framework (docs/PRESET_DESIGN.md).

Presets are written as *curves* in physical terms (bells, shelves, tilts, pass filters) and sampled at
the band centres of the chosen layout, so every preset is explainable and layout-independent. The
writer validates every field and value before producing Resources/Presets/Factory/<category>/*.json.

Use from factory_presets.py:

    from zeq_presets import Preset, bell, low_shelf, high_shelf, tilt, write_all
    P = Preset("Male Voice Clarity", "Vocal",
               description="...", use_case="...", source_type="...", expected="...", warnings="",
               curve=[bell(250, -2.5, 0.8), bell(3500, 2.0, 1.2), high_shelf(9000, 1.5)],
               hp=(80, 18))

Adaptive bands (up to four) act only while their condition holds (docs/MATHEMATICAL_MODEL.md,
adaptive section):

    Preset(..., adaptive=[Adaptive(6500, q=2.5, thresh=4.0, range=6.0, attack=1.0, release=60.0)])
"""
from __future__ import annotations

import json
import math
import re
from dataclasses import dataclass, field
from pathlib import Path
from typing import Callable, Optional

FACTORY_DIR = Path(__file__).resolve().parents[1] / "Factory"

CATEGORIES = ["Vocal", "Singing", "Podcast & Broadcast", "Instruments", "Mixing", "Mastering", "Creative", "Technical"]
LAYOUTS = {31: "31 Bands", 15: "15 Bands", 10: "10 Bands"}
MODES = ["Classic", "Precision", "Musical", "Perceptual"]
STEREO = ["Stereo", "Mid", "Side", "Left", "Right"]
SLOPES = [6, 12, 18, 24, 30, 36, 42, 48]
MAX_SLIDER = 18.0


def centres(layout: int) -> list[float]:
    k = {31: range(-17, 14), 15: range(-16, 13, 2), 10: range(-15, 13, 3)}[layout]
    return [1000.0 * 10.0 ** (i / 10.0) for i in k]


# --- curve elements: each returns a function f(Hz) -> dB --------------------------------------------
def bell(freq: float, gain: float, octaves: float = 1.0) -> Callable[[float], float]:
    """Gaussian bump on a log-frequency axis: `gain` dB at `freq`, about half the gain `octaves`/2 away."""
    sigma = max(octaves, 0.05) / 2.355  # FWHM = octaves
    return lambda f: gain * math.exp(-0.5 * (math.log2(f / freq) / sigma) ** 2)


def low_shelf(freq: float, gain: float, octaves: float = 2.0) -> Callable[[float], float]:
    """Smooth step: `gain` dB well below `freq`, 0 dB well above, half at `freq`; transition width in octaves."""
    s = max(octaves, 0.1) / 4.0
    return lambda f: gain / (1.0 + math.exp(math.log2(f / freq) / s))


def high_shelf(freq: float, gain: float, octaves: float = 2.0) -> Callable[[float], float]:
    s = max(octaves, 0.1) / 4.0
    return lambda f: gain / (1.0 + math.exp(-math.log2(f / freq) / s))


def tilt(db_per_octave: float, pivot: float = 1000.0, limit: float = 6.0) -> Callable[[float], float]:
    """Linear tilt on the log axis around `pivot`, clipped to +-limit dB."""
    return lambda f: max(-limit, min(limit, db_per_octave * math.log2(f / pivot)))


@dataclass
class Adaptive:
    """One adaptive band: cuts above (or boosts below) a threshold, relative to its half-octave
    neighbourhood (dB) or absolute (dBFS); detects on its stereo route or on the sidechain."""
    freq: float
    q: float = 4.0
    thresh: float = 6.0
    range: float = 6.0
    boost: bool = False
    relative: bool = True
    attack: float = 5.0
    release: float = 120.0
    sens: float = 1.0
    stereo: str = "Stereo"
    sidechain: bool = False

    def validate(self, fail) -> None:
        for label, v, lo, hi in (("frequency", self.freq, 20.0, 19000.0), ("Q", self.q, 0.5, 20.0),
                                 ("threshold", self.thresh, -60.0, 24.0), ("range", self.range, 0.5, 24.0),
                                 ("attack", self.attack, 0.5, 100.0), ("release", self.release, 10.0, 2000.0),
                                 ("sensitivity", self.sens, 0.25, 4.0)):
            if not (lo <= v <= hi):
                fail(f"adaptive {label} {v} outside {lo} .. {hi}")
        if self.stereo not in STEREO:
            fail("bad adaptive stereo route")

    def key(self) -> tuple:
        return (self.freq, self.q, self.thresh, self.range, self.boost, self.relative, self.stereo, self.sidechain)


@dataclass
class Preset:
    name: str
    category: str
    description: str
    use_case: str
    source_type: str
    expected: str
    curve: list = field(default_factory=list)
    warnings: str = ""
    layout: int = 31
    mode: str = "Precision"
    hp: Optional[tuple] = None        # (Hz, dB/oct)
    lp: Optional[tuple] = None
    scale: float = 1.0
    width: float = 1.0
    stereo: str = "Stereo"
    input_gain: float = 0.0
    output_gain: float = 0.0
    adaptive: list = field(default_factory=list)  # of Adaptive, at most 4

    def sliders(self) -> list[float]:
        vals = []
        for f in centres(self.layout):
            v = sum(c(f) for c in self.curve)
            # float() + 0.0: an empty curve sums to int 0 and rounding can give -0.0; both become 0.0.
            vals.append(float(round(max(-MAX_SLIDER, min(MAX_SLIDER, v)), 1)) + 0.0)
        return vals

    def validate(self) -> None:
        def fail(msg):
            raise ValueError(f"preset '{self.name}': {msg}")
        if self.category not in CATEGORIES:
            fail(f"unknown category {self.category}")
        if self.layout not in LAYOUTS:
            fail("layout must be 10, 15 or 31")
        if self.mode not in MODES:
            fail(f"mode must be one of {MODES}")
        if self.stereo not in STEREO:
            fail("bad stereo mode")
        for label, text, minimum in (("description", self.description, 25), ("use case", self.use_case, 5),
                                     ("source type", self.source_type, 3), ("expected result", self.expected, 10)):
            if len(text.strip()) < minimum:
                fail(f"{label} too short")
        if not re.fullmatch(r"[A-Za-z0-9 &'()+\-/.,]+", self.name) or len(self.name) > 40:
            fail("name must be plain text up to 40 characters")
        for pf, lo, hi in ((self.hp, 10.0, 1000.0), (self.lp, 1000.0, 22000.0)):
            if pf is not None:
                if not (lo <= pf[0] <= hi) or pf[1] not in SLOPES:
                    fail(f"pass filter {pf} out of range")
        if not (0.0 <= self.scale <= 2.0) or not (0.5 <= self.width <= 2.0):
            fail("scale / width out of range")
        if not (-24 <= self.input_gain <= 24) or not (-24 <= self.output_gain <= 24):
            fail("gain out of range")
        if len(self.adaptive) > 4:
            fail("at most four adaptive bands")
        for a in self.adaptive:
            a.validate(fail)
        s = self.sliders()
        if all(abs(v) < 0.05 for v in s) and self.hp is None and self.lp is None and not self.adaptive:
            fail("the preset does nothing")

    def to_json(self) -> dict:
        prefix = f"g{self.layout}_"
        params = {"layout": LAYOUTS[self.layout], "mode": self.mode, "scale": float(self.scale) + 0.0,
                  "width": float(self.width) + 0.0, "stereo": self.stereo,
                  "inputGain": float(self.input_gain) + 0.0, "outputGain": float(self.output_gain) + 0.0,
                  "hpOn": self.hp is not None, "lpOn": self.lp is not None}
        if self.hp is not None:
            params["hpFreq"] = float(self.hp[0])
            params["hpSlope"] = f"{self.hp[1]} dB/oct"
        if self.lp is not None:
            params["lpFreq"] = float(self.lp[0])
            params["lpSlope"] = f"{self.lp[1]} dB/oct"
        for i, v in enumerate(self.sliders()):
            params[f"{prefix}{i + 1:02d}"] = v
        for i, a in enumerate(self.adaptive):
            k = f"a{i + 1}_"
            params.update({k + "on": True, k + "freq": float(a.freq), k + "q": float(a.q), k + "thresh": float(a.thresh),
                           k + "range": float(a.range), k + "dir": "Boost" if a.boost else "Cut",
                           k + "detect": "Relative" if a.relative else "Absolute", k + "attack": float(a.attack),
                           k + "release": float(a.release), k + "sens": float(a.sens), k + "stereo": a.stereo,
                           k + "source": "Sidechain" if a.sidechain else "Internal"})
        return {"schema": "zygote-eq-preset", "schemaVersion": 1, "name": self.name, "category": self.category,
                "description": self.description, "useCase": self.use_case, "sourceType": self.source_type,
                "expectedResult": self.expected, "warnings": self.warnings, "author": "ZYGOTE EQ factory",
                "version": "1.0.0", "parameters": params}


def slug(text: str) -> str:
    return re.sub(r"[^a-z0-9]+", "-", text.lower()).strip("-")


def write_all(presets: list[Preset]) -> None:
    names = set()
    for p in presets:
        p.validate()
        if p.name in names:
            raise ValueError(f"duplicate preset name {p.name}")
        names.add(p.name)
    # Distinctness: no two presets of a category may have nearly identical curves and settings.
    for i, a in enumerate(presets):
        for b in presets[i + 1:]:
            if (a.category == b.category and a.layout == b.layout and a.mode == b.mode and a.hp == b.hp and a.lp == b.lp
                    and [x.key() for x in a.adaptive] == [x.key() for x in b.adaptive]):
                diff = max(abs(x - y) for x, y in zip(a.sliders(), b.sliders()))
                if diff < 1.0:
                    raise ValueError(f"presets '{a.name}' and '{b.name}' differ by less than 1 dB")
    if FACTORY_DIR.exists():
        for f in FACTORY_DIR.rglob("*.json"):
            f.unlink()
    for p in presets:
        d = FACTORY_DIR / slug(p.category)
        d.mkdir(parents=True, exist_ok=True)
        (d / f"{slug(p.name)}.json").write_text(json.dumps(p.to_json(), indent=2, ensure_ascii=True) + "\n", encoding="utf-8")
    counts = {}
    for p in presets:
        counts[p.category] = counts.get(p.category, 0) + 1
    print(f"wrote {len(presets)} presets: " + ", ".join(f"{k} {v}" for k, v in counts.items()))
