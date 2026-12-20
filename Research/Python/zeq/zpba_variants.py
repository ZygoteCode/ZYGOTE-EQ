"""ZPBA solve-point variants: centres only, centres + band midpoints (with a midpoint weight), and
the dense 1/24-octave grid. Metrics over the full battery (fixed shapes including the zigzag,
random smooth and random rough targets), for 31/15/10 bands at 44.1, 48 and 96 kHz:

  err@fc      max |H(fc) - t| (slider honoured at its band centre)
  overshoot   max excursion of H between two adjacent centres outside [min(t_i, t_i+1), max(...)]
  dev95       95th percentile over targets of the max |H - PCHIP| on a 1/48-octave grid (smooth set)
  max|g|      largest internal band gain

    python -I zpba_variants.py
"""
from __future__ import annotations

import numpy as np

import zpba_explore as ze
import zpba_prototype as zp


def solve_points(fc, mode):
    if mode == "centres":
        return fc.copy(), np.ones(len(fc))
    if mode.startswith("mid"):
        weight = float(mode.split(":")[1])
        mids = np.sqrt(fc[:-1] * fc[1:])
        pts = np.sort(np.concatenate([fc, mids]))
        w = np.where(np.isin(pts, fc), 1.0, weight)
        return pts, w
    pts = zp.grid(24)
    pts = pts[(pts >= fc[0] * 0.999) & (pts <= fc[-1] * 1.001)]
    w = np.ones(len(pts))
    for c in fc:
        w[np.argmin(np.abs(np.log2(pts / c)))] = 10.0
    return pts, w


def build(bank, pts, w, lam=1e-6):
    s = bank.shape(pts)
    n = s.shape[1]
    stw = s.T * w
    a = stw @ s
    a += lam * np.trace(a) / n * np.eye(n)
    return np.linalg.solve(a, stw)


def run(bank, pts, m, t, iters=8, gmax=30.0):
    tf = zp.target_curve(bank.fc, t, pts)
    g = t.astype(float).copy()
    for _ in range(iters):
        g = np.clip(g + m @ (tf - bank.total_db(pts, g)), -gmax, gmax)
    return g


def metrics(bank, g, t, fd):
    fc = bank.fc
    efc = np.max(np.abs(bank.total_db(fc, g) - t))
    h = bank.total_db(fd, g)
    over = 0.0
    for i in range(len(fc) - 1):
        sel = (fd >= fc[i]) & (fd <= fc[i + 1])
        lo, hi = min(t[i], t[i + 1]), max(t[i], t[i + 1])
        over = max(over, float(np.max(np.maximum(h[sel] - hi, lo - h[sel]))))
    dev = np.max(np.abs(h - zp.target_curve(fc, t, fd)))
    return efc, over, dev, np.max(np.abs(g))


def main():
    rng = np.random.default_rng(5)
    for layout in (31, 15, 10):
        fc = zp.centres(layout)
        opb = {31: 1 / 3, 15: 2 / 3, 10: 1.0}[layout]
        sets = ze.targets(layout, rng, count=30)
        sets["fixed"].append(np.where(np.arange(layout) % 2 == 0, 12.0, -12.0))
        fd = zp.grid(48)
        fd = fd[(fd >= fc[0]) & (fd <= fc[-1])]
        print(f"\n=== {layout} bands ===")
        for fs in (44100.0, 48000.0, 96000.0):
            for bw in (1.0, 1.25, 1.4):
                r = 2.0 ** (opb * bw)
                bank = ze.Bank(fc, np.sqrt(r) / (r - 1), fs)
                for mode in ("centres", "mid:0.25", "mid:1", "dense"):
                    pts, w = solve_points(fc, mode)
                    m = build(bank, pts, w)
                    row = []
                    for name in ("fixed", "smooth", "rough"):
                        vals = np.array([metrics(bank, run(bank, pts, m, t), t, fd) for t in sets[name]])
                        row.append(f"{np.max(vals[:, 0]):5.2f} {np.max(vals[:, 1]):5.2f} {np.percentile(vals[:, 2], 95):5.2f} g{np.max(vals[:, 3]):4.1f}")
                    print(f"fs {fs:6.0f} bw {bw:4.2f} {mode:<9} | " + " | ".join(row))


if __name__ == "__main__":
    main()
