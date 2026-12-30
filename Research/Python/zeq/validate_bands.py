"""Independent validation of the free bands: the sound of the engine against formulas written here from scratch.

zygote_eq_render renders the impulse response of the real audio path (zero latency) for random settings and returns its
magnitude; this script computes the analog response of the same bands from the definitions in docs/FILTER_DESIGN.md
section 2, without any code of the plug-in, and compares. A digital filter without latency cannot follow an analog one
exactly up to half the sample rate; the distances here are what docs/VALIDATION.md quotes.

    .venv\\Scripts\\python.exe -I Research\\Python\\zeq\\validate_bands.py [--count 400]

Writes Research/Measurements/bands_validation.md and .json.
"""
from __future__ import annotations

import argparse
import json
import math
import random
import subprocess
import tempfile
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[3]
RENDER = ROOT / "build" / "release" / "Tools" / "zygote_eq_render.exe"
OUT = ROOT / "Research" / "Measurements"
B = math.sqrt(0.5)


def butterworth_sections(order: int, q: float):
    """Q of every second-order section; the requested Q scales the most resonant one. None: a first-order section."""
    qs = [1.0 / (2.0 * math.sin(math.pi * (2 * k + 1) / (2 * order))) for k in range(order // 2)]
    qs.sort()
    if qs:
        qs[-1] *= q / B
    return qs + ([None] if order % 2 else [])


def analog_db(shape: str, f0: float, gain: float, q: float, slope: int, f: np.ndarray) -> np.ndarray:
    r = np.maximum(f, 1e-9) / f0
    s = 1j * r
    g = 10.0 ** (gain / 20.0)
    if shape == "Bell":
        # Low-shelf prototype of order n with gain g: poles of p^2n + 1/g, zeros of p^2n + g, p = Q (s + 1/s).
        x2 = (q * (r - 1.0 / r)) ** 2
        n = slope // 12
        return 10 * np.log10((x2 ** n + g) / (x2 ** n + 1.0 / g))
    if shape in ("Notch", "Band Pass"):
        x2 = (q * (r - 1.0 / r)) ** 2
        n = slope // 12
        power = 1.0 / (1.0 + x2 ** n)
        return 10 * np.log10(np.maximum(power if shape == "Band Pass" else x2 ** n * power, 1e-30))
    order = slope // 6
    if shape in ("Low Cut", "High Cut"):
        p = 1.0 / s if shape == "Low Cut" else s
        h = np.ones_like(s)
        for sq in butterworth_sections(order, q):
            h = h / (1.0 + p) if sq is None else h / (p * p + p / sq + 1.0)
        return 20 * np.log10(np.maximum(np.abs(h), 1e-30))
    if shape in ("Low Shelf", "High Shelf"):
        # Butterworth shelf: zeros on a circle g^(1/2n) out, poles as far in; the resonant section takes the Q.
        p = s if shape == "Low Shelf" else 1.0 / s
        a = g ** (1.0 / (2 * order))
        h = np.ones_like(s)
        for sq in butterworth_sections(order, q):
            h = h * ((p + a) / (p + 1.0 / a) if sq is None else (p * p + p * a / sq + a * a) / (p * p + p / (a * sq) + 1.0 / (a * a)))
        return 20 * np.log10(np.abs(h))
    raise ValueError(shape)


def random_band(rng: random.Random):
    shape = rng.choice(["Bell"] * 4 + ["Low Shelf", "High Shelf", "Low Cut", "High Cut"])
    f0 = 20.0 * 1000.0 ** rng.random()
    gain = rng.uniform(-18, 18)
    slope = 12 * rng.randint(1, 3) if shape == "Bell" else 6 * rng.randint(1, 8)
    q = 0.3 * 30.0 ** rng.random() if shape == "Bell" else B * 2.0 ** rng.uniform(-0.5, 0.8)
    return (shape, round(f0, 3), round(gain, 3), round(q, 4), slope)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--count", type=int, default=400)
    args = ap.parse_args()
    rng = random.Random(2026)
    settings = []
    for i in range(args.count):
        fs = rng.choice([44100, 48000, 96000])
        settings.append((fs, [random_band(rng) for _ in range(rng.randint(1, 6))]))
    with tempfile.TemporaryDirectory() as tmp:
        src, dst = Path(tmp) / "in.txt", Path(tmp) / "out.txt"
        src.write_text("\n".join(f"{fs} " + ";".join(",".join(str(v) for v in b) for b in bands) for fs, bands in settings) + "\n", encoding="utf-8")
        subprocess.run([str(RENDER), "--batch", str(src), str(dst)], check=True, stdout=subprocess.DEVNULL)
        lines = dst.read_text(encoding="utf-8").splitlines()
    zones = {"up to 5 kHz": (0, 5e3), "5 to 10 kHz": (5e3, 1e4), "10 to 16 kHz": (1e4, 1.6e4), "16 to 20 kHz": (1.6e4, 2e4)}
    errors: dict = {(fs, z): [] for fs in (44100, 48000, 96000) for z in zones}
    points = []
    for (fs, bands), line in zip(settings, lines):
        pairs = np.array([[float(x) for x in p.split(":")] for p in line.split()])
        f, measured = pairs[:, 0], pairs[:, 1]
        wanted = sum(analog_db(*b, f) for b in bands)
        heard = wanted > -24  # the part of a curve that is on the graph
        for z, (lo, hi) in zones.items():
            pick = heard & (f >= lo) & (f < hi)
            errors[(fs, z)] += list(np.abs(measured - wanted)[pick])
        points.append(float(np.max(np.abs(measured - wanted)[heard & (f < 5000)], initial=0.0)))
    rows = []
    for (fs, z), e in errors.items():
        e = np.array(e)
        rows.append({"fs": fs, "range": z, "points": len(e), "median": float(np.median(e)), "p95": float(np.percentile(e, 95)), "p99": float(np.percentile(e, 99)), "worst": float(e.max())})
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / "bands_validation.json").write_text(json.dumps({"settings": args.count, "rows": rows}, indent=1) + "\n", encoding="utf-8")
    text = ["# Free bands: the sound against independent formulas", "",
            f"{args.count} random settings of 1 to 6 bands (bells 12-36 dB/oct, shelves and cuts 6-48 dB/oct), impulse response of the audio path, zero latency.",
            "Distance (dB) from the analog response computed in Python from the definitions, where that response is above -24 dB.",
            "The largest ones are cuts set close to half the sample rate (a low cut at 15 kHz and above).", "",
            "| Sample rate | Range | Points | Median | 95 % | 99 % | Worst |", "|---|---|---|---|---|---|---|"]
    text += [f"| {r['fs']} | {r['range']} | {r['points']} | {r['median']:.4f} | {r['p95']:.3f} | {r['p99']:.3f} | {r['worst']:.2f} |" for r in rows]
    (OUT / "bands_validation.md").write_text("\n".join(text) + "\n", encoding="utf-8")
    print("\n".join(text[6:]))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
