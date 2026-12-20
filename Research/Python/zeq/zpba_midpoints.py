"""Pareto study: centre accuracy versus midpoint accuracy for the ZPBA Precision solve.

Weighted Gauss-Newton (exact Jacobian) on the band centres (weight 1) plus the geometric band midpoints
(weight w, target = mean of the two neighbouring sliders). w = 0 is the current centre-only solve.
Random +-12 dB settings (uniform, 0.1 dB steps), matched bells, bandwidth factor 1.4.

    python -I zpba_midpoints.py
"""
from __future__ import annotations

import numpy as np

from validate_cpp import bands_db, centres


def solve(fc, q, t, fs, w_mid, iters=12, gmax=36.0):
    mids = np.sqrt(fc[:-1] * fc[1:])
    pts = np.concatenate([fc, mids])
    tgt = np.concatenate([t, 0.5 * (t[:-1] + t[1:])])
    wts = np.concatenate([np.ones(len(fc)), np.full(len(mids), w_mid)])
    keep = pts < 0.49 * fs
    pts, tgt, wts = pts[keep], tgt[keep], wts[keep]
    g = t.astype(float).copy()
    for _ in range(iters):
        base = np.stack([bands_db([(fc[b], q, g[b])], pts, fs) for b in range(len(fc))], axis=1)
        r = tgt - base.sum(axis=1)
        h = 0.01
        jac = np.stack([(bands_db([(fc[b], q, g[b] + h)], pts, fs) - base[:, b]) / h for b in range(len(fc))], axis=1)
        jw = jac.T * wts
        delta = np.linalg.solve(jw @ jac + 1e-9 * np.eye(len(fc)), jw @ r)
        g = np.clip(g + delta, -gmax, gmax)
    return g


def main():
    rng = np.random.default_rng(77)
    for layout in (31, 10):
        fc = centres(layout)
        opb = {31: 1 / 3, 15: 2 / 3, 10: 1.0}[layout]
        r = 2.0 ** (opb * 1.4)
        q = np.sqrt(r) / (r - 1)
        mids = np.sqrt(fc[:-1] * fc[1:])
        settings = [np.round(rng.uniform(-12, 12, len(fc)), 1) for _ in range(60)]
        print(f"\n{layout} bands, 48 kHz, 60 random settings")
        print(f"{'w_mid':>6} {'centre max':>10} {'centre p95':>10} {'mid max':>8} {'mid p95':>8} {'max |g|':>8}")
        for w in (0.0, 0.02, 0.05, 0.1, 0.25, 0.5, 1.0):
            ec, em, gm = [], [], []
            for t in settings:
                g = solve(fc, q, t, 48000.0, w)
                bands = [(fc[b], q, g[b]) for b in range(len(fc))]
                ec.append(np.max(np.abs(bands_db(bands, fc, 48000.0) - t)))
                em.append(np.max(np.abs(bands_db(bands, mids, 48000.0) - 0.5 * (t[:-1] + t[1:]))))
                gm.append(np.max(np.abs(g)))
            print(f"{w:6.2f} {np.max(ec):10.3f} {np.percentile(ec, 95):10.3f} {np.max(em):8.3f} {np.percentile(em, 95):8.3f} {np.max(gm):8.1f}")


if __name__ == "__main__":
    main()
