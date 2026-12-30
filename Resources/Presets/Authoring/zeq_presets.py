"""ZYGOTE EQ factory preset authoring framework (docs/PRESET_DESIGN.md).

A preset is a handful of free bands written in physical terms (bells by their width in octaves, shelves, tilts,
cuts, dynamic bands). The writer validates every field and value, checks that no two presets of a category are
nearly the same curve, and produces Resources/Presets/Factory/<category>/*.json (schema 2).

    from zeq_presets import Preset, bell, low_shelf, high_shelf, tilt, dynamic, write_all
    P = Preset("Male Voice Clarity", "Vocal",
               description="...", use_case="...", source_type="...", expected="...", warnings="",
               curve=[bell(250, -2.5, 0.8), bell(3500, 2.0, 1.2), high_shelf(9000, 1.5)],
               hp=(80, 18))
"""
from __future__ import annotations

import json
import math
import re
from dataclasses import dataclass, field
from pathlib import Path
from typing import Optional

FACTORY_DIR = Path(__file__).resolve().parents[1] / "Factory"

CATEGORIES = ["Vocal", "Singing", "Podcast & Broadcast", "Instruments", "Mixing", "Mastering", "Creative", "Technical"]
PLACEMENTS = ["Stereo", "Mid", "Side", "Left", "Right"]
SHAPES = ["Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut", "Notch", "Band Pass", "Tilt", "Flat Tilt", "All Pass"]
DETECTIONS = ["Auto", "Relative", "Fixed"]
SPECTRAL = ["Off", "1/3 Octave", "1/6 Octave", "1/12 Octave"]
MAX_BANDS = 12
BUTTERWORTH = 0.7071


@dataclass
class Band:
    """One point of the graph, with the fields of the preset file."""
    shape: str
    frequency: float
    gain: float = 0.0
    q: float = 1.0
    slope: int = 12
    placement: str = "Stereo"
    range: float = 0.0          # dynamic range: how far the band moves when it acts
    detection: str = "Auto"
    threshold: float = 0.0      # Fixed: dBFS; Relative: dB above the surroundings
    offset: float = 0.0         # Auto: dB above the usual level
    slope_db: float = 0.75      # dB of change per dB over the threshold: 1 - 1 / ratio
    times: Optional[tuple] = None   # (attack, release) in ms; None: they follow the frequency and the sound
    speed: float = 1.0          # of the automatic times
    spectral: str = "Off"       # only what stands out moves, this wide around it
    sidechain: bool = False

    def db(self, f: float) -> float:
        """Response of the analog prototype (docs/FILTER_DESIGN.md), dB at f."""
        r = max(f, 1e-3) / self.frequency
        g = 10.0 ** (self.gain / 20.0)
        if self.shape == "Bell":
            x2 = (self.q * (r - 1.0 / r)) ** 2
            n = self.slope // 12
            return 10.0 * math.log10((x2 ** n + g) / (x2 ** n + 1.0 / g))
        n = self.slope // 6
        if self.shape in ("Low Shelf", "High Shelf"):
            s = r if self.shape == "Low Shelf" else 1.0 / r
            return 10.0 * math.log10((s ** (2 * n) + g) / (s ** (2 * n) + 1.0 / g))
        if self.shape in ("Low Cut", "High Cut"):
            s = 1.0 / r if self.shape == "Low Cut" else r
            return -10.0 * math.log10(1.0 + s ** (2 * n))
        if self.shape == "Flat Tilt":
            return self.gain / 5.0 * math.log2(r)
        return 0.0

    def validate(self, fail) -> None:
        if self.shape not in SHAPES or self.placement not in PLACEMENTS or self.detection not in DETECTIONS or self.spectral not in SPECTRAL:
            fail(f"unknown shape, placement, detection or spectral width in {self}")
        for label, v, lo, hi in (("frequency", self.frequency, 10.0, 30000.0), ("gain", self.gain, -18.0, 18.0), ("Q", self.q, 0.1, 40.0), ("range", self.range, -18.0, 18.0),
                                 ("threshold", self.threshold, -90.0, 24.0), ("offset", self.offset, -24.0, 24.0), ("ratio", self.slope_db, 0.1, 4.0), ("speed", self.speed, 0.125, 8.0),
                                 ("attack", self.times[0] if self.times else 10.0, 0.5, 200.0), ("release", self.times[1] if self.times else 120.0, 5.0, 3000.0)):
            if not lo <= v <= hi:
                fail(f"{label} {v} outside {lo} .. {hi}")
        if self.slope % 6 != 0 or not 6 <= self.slope <= 96 or (self.shape == "Bell" and self.slope % 12 != 0):
            fail(f"slope {self.slope} not possible for {self.shape}")

    def to_json(self) -> dict:
        d: dict = {"shape": self.shape, "frequency": float(self.frequency)}
        if self.shape in ("Bell", "Low Shelf", "High Shelf", "Tilt", "Flat Tilt"):
            d["gain"] = float(self.gain) + 0.0
        if self.shape != "Flat Tilt":
            d["q"] = float(self.q)
            d["slope"] = self.slope
        if self.placement != "Stereo":
            d["placement"] = self.placement
        if self.range != 0.0:
            d.update({"range": float(self.range), "detection": self.detection})
            if self.detection != "Auto":
                d["threshold"] = float(self.threshold)
            if self.times is not None:
                d.update({"attack": float(self.times[0]), "release": float(self.times[1])})
            if self.sidechain:
                d["sidechain"] = True
            d["engine"] = 2
            if self.times is None and self.speed != 1.0:
                d["speed"] = self.speed
            if self.slope_db != 0.75:
                d["ratio"] = self.slope_db
            if self.detection == "Auto" and self.offset != 0.0:
                d["offset"] = self.offset
            if self.spectral != "Off":
                d["spectral"] = self.spectral
        return d


def q_for(octaves: float) -> float:
    """Q of a bell whose half-gain points are this many octaves apart."""
    return 1.0 / (2.0 * math.sinh(0.5 * math.log(2.0) * octaves))


def bell(freq: float, gain: float, octaves: float = 1.0, slope: int = 12) -> Band:
    """`gain` dB at `freq`, half of it `octaves` / 2 away on either side."""
    return Band("Bell", freq, gain, round(q_for(octaves), 3), slope)


def low_shelf(freq: float, gain: float, octaves: float = 2.0) -> Band:
    """`gain` dB well below `freq`, half of it at `freq`; the transition is about two octaves wide (three with 6 dB/oct)."""
    return Band("Low Shelf", freq, gain, BUTTERWORTH, 12 if octaves <= 2.5 else 6)


def high_shelf(freq: float, gain: float, octaves: float = 2.0) -> Band:
    return Band("High Shelf", freq, gain, BUTTERWORTH, 12 if octaves <= 2.5 else 6)


def tilt(db_per_octave: float, pivot: float = 1000.0) -> Band:
    """A straight line over the whole spectrum, 0 dB at `pivot`."""
    return Band("Flat Tilt", pivot, round(5.0 * db_per_octave, 3))


def dynamic(freq: float, q: float, move: float, detection: str = "Auto", over: float = 0.0, *, ratio: float = 4.0, offset: float = 0.0, times: Optional[tuple] = None,
            speed: float = 1.0, spectral: str = "Off", gain: float = 0.0, placement: str = "Stereo", sidechain: bool = False) -> Band:
    """A bell that moves by up to `move` dB when it acts, `ratio` to one. Auto: when the band is louder than the rest of the sound makes likely,
    whatever the level. Relative: when it stands `over` dB above its surroundings. Fixed: when its level exceeds `over` dBFS (a full-scale sine
    reads 0). The times follow the frequency and the sound unless they are given (attack, release in ms). spectral: only the frequencies that
    stand out inside the band move, this wide around each."""
    return Band("Bell", freq, gain, q, 12, placement, move, detection, over, offset, round(1.0 - 1.0 / ratio, 4), times, speed, spectral, sidechain)


@dataclass
class Preset:
    name: str
    category: str
    description: str
    use_case: str
    source_type: str
    expected: str
    curve: list = field(default_factory=list)      # of Band
    warnings: str = ""
    hp: Optional[tuple] = None                     # (Hz, dB/oct)
    lp: Optional[tuple] = None
    stereo: str = "Stereo"                         # placement of the static bands
    output_gain: float = 0.0
    dynamics: list = field(default_factory=list)   # of Band made by dynamic()

    def bands(self) -> list[Band]:
        out = []
        if self.hp is not None:
            out.append(Band("Low Cut", self.hp[0], 0.0, BUTTERWORTH, self.hp[1], self.stereo))
        for b in sorted(self.curve, key=lambda b: b.frequency):
            b.placement = self.stereo
            out.append(b)
        out += self.dynamics
        if self.lp is not None:
            out.append(Band("High Cut", self.lp[0], 0.0, BUTTERWORTH, self.lp[1], self.stereo))
        return out

    def db(self, f: float) -> float:
        return sum(b.db(f) for b in self.bands())

    def validate(self) -> None:
        def fail(msg):
            raise ValueError(f"preset '{self.name}': {msg}")
        if self.category not in CATEGORIES:
            fail(f"unknown category {self.category}")
        for label, text, minimum in (("description", self.description, 25), ("use case", self.use_case, 5), ("source type", self.source_type, 3), ("expected result", self.expected, 10)):
            if len(text.strip()) < minimum:
                fail(f"{label} too short")
        for word in ("slider", "fader", "layout", "Musical mode", "Classic mode", "Precision", "ADAPTIVE", "ANALYSIS", "Curve Scale"):
            if word in self.description + self.use_case + self.expected + self.warnings:
                fail(f"the text mentions '{word}', which the plug-in no longer has")
        if not re.fullmatch(r"[A-Za-z0-9 &'()+\-/.,]+", self.name) or len(self.name) > 40:
            fail("name must be plain text up to 40 characters")
        if not -24 <= self.output_gain <= 24:
            fail("gain out of range")
        bands = self.bands()
        if not bands or len(bands) > MAX_BANDS:
            fail(f"{len(bands)} bands")
        for b in bands:
            b.validate(fail)

    def to_json(self) -> dict:
        params = {"outputGain": float(self.output_gain)} if self.output_gain != 0.0 else {}
        return {"schema": "zygote-eq-preset", "schemaVersion": 2, "name": self.name, "category": self.category, "description": self.description, "useCase": self.use_case,
                "sourceType": self.source_type, "expectedResult": self.expected, "warnings": self.warnings, "author": "ZYGOTE EQ factory", "version": "2.0.0",
                "bands": [b.to_json() for b in self.bands()], "parameters": params}


def slug(text: str) -> str:
    return re.sub(r"[^a-z0-9]+", "-", text.lower()).strip("-")


GRID = [20.0 * 2.0 ** (k / 6.0) for k in range(60)]


def write_all(presets: list[Preset]) -> None:
    names = set()
    for p in presets:
        p.validate()
        if p.name in names:
            raise ValueError(f"duplicate preset name {p.name}")
        names.add(p.name)
    # Distinctness: no two presets of a category may have nearly the same static curve and the same dynamics.
    for i, a in enumerate(presets):
        for b in presets[i + 1:]:
            if a.category == b.category and a.stereo == b.stereo and [(d.frequency, d.q, d.range, d.spectral) for d in a.dynamics] == [(d.frequency, d.q, d.range, d.spectral) for d in b.dynamics]:
                if max(abs(a.db(f) - b.db(f)) for f in GRID) < 1.0:
                    raise ValueError(f"presets '{a.name}' and '{b.name}' differ by less than 1 dB")
    if FACTORY_DIR.exists():
        for f in FACTORY_DIR.rglob("*.json"):
            f.unlink()
    for p in presets:
        d = FACTORY_DIR / slug(p.category)
        d.mkdir(parents=True, exist_ok=True)
        (d / f"{slug(p.name)}.json").write_text(json.dumps(p.to_json(), indent=2, ensure_ascii=True) + "\n", encoding="utf-8")
    counts: dict = {}
    for p in presets:
        counts[p.category] = counts.get(p.category, 0) + 1
    print(f"wrote {len(presets)} presets: " + ", ".join(f"{k} {v}" for k, v in counts.items()))
    print(f"bands per preset: {min(len(p.bands()) for p in presets)} to {max(len(p.bands()) for p in presets)}")
