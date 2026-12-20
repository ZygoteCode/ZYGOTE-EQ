"""Independent validation of the C++ DSP (M3/M8).

A. Audio path versus an independent model: zygote_eq_render produces the impulse response of the real
   audio path and the solved band filters; this script rebuilds the response with its own matched-bell
   implementation (matched_bell.py) and SciPy's Butterworth designs, and compares magnitudes bin by bin.
B. ZPBA accuracy on random settings: the C++ solver (batch mode) solves N random +-12 dB settings per
   layout and sample rate; the response of each solved set is evaluated here, independently, at the band
   centres, at the band midpoints (target = mean of the two neighbouring sliders, the convention of the
   accurate-cascade-GEQ literature) and as overshoot between neighbours.

    .venv\\Scripts\\python.exe -I Research\\Python\\zeq\\validate_cpp.py [--random 300]

Writes Research/Measurements/zpba_validation.md and .json.
"""
from __future__ import annotations

import argparse
import json
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
from scipy import signal

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from matched_bell import matched_bell  # noqa: E402

ROOT = HERE.parents[2]
RENDER = ROOT / "build" / "release" / "Tools" / "zygote_eq_render.exe"
OUT_DIR = ROOT / "Research" / "Measurements"


def bell(f0, q, g, fs):
    if g == 0.0:
        return np.array([1.0, 0.0, 0.0]), np.array([1.0, 0.0, 0.0])
    b, a = matched_bell(f0, q, abs(g), fs)
    if g > 0:
        return b, a
    return a / b[0], b / b[0]


def bands_db(bands, f, fs):
    z1 = np.exp(-1j * 2 * np.pi * np.asarray(f) / fs)
    total = np.zeros(len(np.atleast_1d(f)))
    for c, q, g in bands:
        b, a = bell(c, q, g, fs)
        h = (b[0] + b[1] * z1 + b[2] * z1 * z1) / (a[0] + a[1] * z1 + a[2] * z1 * z1)
        total += 20 * np.log10(np.abs(h))
    return total


def pass_db(kind, fc, slope, f, fs):
    order = int(round(slope / 6))
    sos = signal.butter(order, fc, btype=kind, fs=fs, output="sos")
    _, h = signal.sosfreqz(sos, worN=np.asarray(f), fs=fs)
    return 20 * np.log10(np.maximum(np.abs(h), 1e-300))


def centres(layout):
    k = {31: np.arange(-17, 14), 15: np.arange(-16, 13, 2), 10: np.arange(-15, 13, 3)}[layout]
    return 1000.0 * 10.0 ** (k / 10.0)


def run(args):
    r = subprocess.run([str(RENDER)] + [str(a) for a in args], capture_output=True, text=True)
    if r.returncode != 0:
        raise RuntimeError(r.stdout + r.stderr)


def part_a(tmp):
    rng = np.random.default_rng(3)
    rows = []
    for fs in (44100.0, 48000.0, 96000.0):
        for layout in (31, 15, 10):
            for mode in ("classic", "precision", "musical"):
                n = len(centres(layout))
                raw = rng.uniform(-12, 12, n)
                k = np.exp(-0.5 * (np.arange(-3, 4) / 1.2) ** 2)
                gains = np.round(np.convolve(np.pad(raw, 3, mode="edge"), k / k.sum(), mode="valid"), 1)
                for passes in ((), ("--hp", "40,18"), ("--lp", "12000,24")):
                    if passes and mode != "precision":
                        continue
                    prefix = Path(tmp) / f"a_{int(fs)}_{layout}_{mode}_{len(passes)}{passes[0] if passes else ''}"
                    run([prefix, "--fs", fs, "--len", 131072, "--layout", layout, "--mode", mode,
                         "--gains", ",".join(f"{g:.1f}" for g in gains), *passes])
                    info = json.loads(Path(str(prefix) + ".json").read_text())
                    ir = np.load(str(prefix) + "_ir.npy")
                    spec = np.fft.rfft(ir)
                    freqs = np.fft.rfftfreq(len(ir), 1.0 / fs)
                    sel = (freqs >= 20.0) & (freqs <= 0.45 * fs)
                    f = freqs[sel]
                    model = bands_db([(b["centreHz"], b["q"], b["gainDb"]) for b in info["bands"]], f, fs)
                    if info["hp"]:
                        model += pass_db("highpass", info["hp"][0], info["hp"][1], f, fs)
                    if info["lp"]:
                        model += pass_db("lowpass", info["lp"][0], info["lp"][1], f, fs)
                    measured = 20 * np.log10(np.maximum(np.abs(spec[sel]), 1e-300))
                    valid = model > -60.0
                    dev = float(np.max(np.abs(measured[valid] - model[valid])))
                    rows.append({"fs": fs, "layout": layout, "mode": mode, "pass": " ".join(passes) or "-", "maxDeviationDb": dev})
    return rows


def part_b(tmp, count):
    results = {}
    rng = np.random.default_rng(2026)
    for layout in (31, 15, 10):
        fc = centres(layout)
        mids = np.sqrt(fc[:-1] * fc[1:])
        for fs in (44100.0, 48000.0, 96000.0):
            settings = [np.round(rng.uniform(-12, 12, len(fc)), 1) for _ in range(count)]
            for mode in ("precision", "classic", "musical"):
                inp = Path(tmp) / f"b_{layout}_{int(fs)}_{mode}.txt"
                outp = Path(tmp) / f"b_{layout}_{int(fs)}_{mode}.jsonl"
                inp.write_text("\n".join(f"{layout} {mode} {fs} " + ",".join(f"{g:.1f}" for g in s) for s in settings))
                run(["--batch", inp, outp])
                solved = [json.loads(line) for line in outp.read_text().splitlines() if line.strip()]
                ec, em, ov, gmax = [], [], [], []
                for s, sol in zip(settings, solved):
                    bands = list(zip(fc, sol["q"], sol["gainDb"]))
                    ok = fc < 0.49 * fs
                    hc = bands_db(bands, fc[ok], fs)
                    ec.append(np.max(np.abs(hc - s[ok])))
                    okm = mids < 0.49 * fs
                    hm = bands_db(bands, mids[okm], fs)
                    em.append(np.max(np.abs(hm - 0.5 * (s[:-1] + s[1:])[okm])))
                    worst = 0.0
                    for i in range(len(fc) - 1):
                        if fc[i + 1] >= 0.49 * fs:
                            break
                        ff = np.geomspace(fc[i], fc[i + 1], 17)
                        h = bands_db(bands, ff, fs)
                        lo, hi = min(s[i], s[i + 1]), max(s[i], s[i + 1])
                        worst = max(worst, float(np.max(np.maximum(h - hi, lo - h))))
                    ov.append(worst)
                    gmax.append(float(np.max(np.abs(sol["gainDb"]))))
                results[f"{layout}/{int(fs)}/{mode}"] = {
                    "centreMax": float(np.max(ec)), "centreP95": float(np.percentile(ec, 95)),
                    "midMax": float(np.max(em)), "midP95": float(np.percentile(em, 95)),
                    "overshootMax": float(np.max(ov)), "maxFilterGain": float(np.max(gmax)),
                    "clamped": int(sum(1 for s in solved if s["clamped"])), "count": len(solved),
                }
    return results


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--random", type=int, default=300)
    args = ap.parse_args()
    if not RENDER.exists():
        sys.exit(f"build the renderer first: {RENDER}")
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        a = part_a(tmp)
        b = part_b(tmp, args.random)
    (OUT_DIR / "zpba_validation.json").write_text(json.dumps({"audioPath": a, "randomSettings": b}, indent=2))

    lines = ["# ZPBA validation (generated by Research/Python/zeq/validate_cpp.py)", "",
             "## A. Audio path versus an independent model", "",
             "Maximum |FFT of the C++ impulse response - independent Python model| between 20 Hz and 0.45 fs "
             "(bins where the model is above -60 dB).", "",
             "| fs | bands | mode | pass filters | max deviation (dB) |", "|---|---|---|---|---|"]
    for r in a:
        lines.append(f"| {r['fs']:.0f} | {r['layout']} | {r['mode']} | {r['pass']} | {r['maxDeviationDb']:.5f} |")
    lines += ["", f"## B. Accuracy on {args.random} random settings per row (sliders uniform in +-12 dB, 0.1 dB steps)", "",
              "Centres: |response - slider| at the band centres. Midpoints: |response - mean of the two neighbouring "
              "sliders| at the geometric midpoints. Overshoot: excursion between neighbours outside their range.", "",
              "| bands | fs | mode | centre max | centre p95 | midpoint max | midpoint p95 | overshoot max | max filter gain | clamped |",
              "|---|---|---|---|---|---|---|---|---|---|"]
    for key, v in b.items():
        layout, fs, mode = key.split("/")
        lines.append(f"| {layout} | {fs} | {mode} | {v['centreMax']:.3f} | {v['centreP95']:.3f} | {v['midMax']:.3f} | "
                     f"{v['midP95']:.3f} | {v['overshootMax']:.3f} | {v['maxFilterGain']:.1f} | {v['clamped']}/{v['count']} |")
    (OUT_DIR / "zpba_validation.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print("\n".join(lines))


if __name__ == "__main__":
    main()
