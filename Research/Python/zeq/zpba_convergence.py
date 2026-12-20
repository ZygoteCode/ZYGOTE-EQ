"""Convergence study for the ZPBA Precision solve: exact-Jacobian Gauss-Newton versus the
fixed-Jacobian (interaction-matrix) iteration, per iteration, for a few hard cases.

    python -I Research/Python/zeq/zpba_convergence.py
"""
from __future__ import annotations

import numpy as np

from zpba_prototype import band_matrix, centres, grid, target_curve, total_db


def jacobian(fc, q, f, g, h=1e-3):
    base = band_matrix(fc, q, f, g)
    plus = band_matrix(fc, q, f, g + h)
    return (plus - base) / h  # column b only depends on g_b


def gauss_newton(fc, q, t, f, iters, lam_rel, exact, w=None, gmax=30.0):
    n = len(fc)
    tf = target_curve(fc, t, f)
    w = np.ones_like(f) if w is None else w
    s_fixed = band_matrix(fc, q, f, np.full(n, 12.0)) / 12.0
    g = t.astype(float).copy()
    errs = []
    for _ in range(iters):
        r = tf - total_db(fc, q, f, g)
        errs.append(np.max(np.abs(r)))
        j = jacobian(fc, q, f, g) if exact else s_fixed
        jtw = j.T * w
        a = jtw @ j
        lam = lam_rel * np.trace(a) / n
        delta = np.linalg.solve(a + lam * np.eye(n), jtw @ r - lam * (g - t) * 0.0)
        g = np.clip(g + delta, -gmax, gmax)
    r = tf - total_db(fc, q, f, g)
    errs.append(np.max(np.abs(r)))
    return g, errs


def main():
    fc = centres(31)
    f = grid(24)
    f = f[(f >= fc[0]) & (f <= fc[-1])]
    n = len(fc)
    cases = {
        "all +12": np.full(n, 12.0),
        "tilt +-9": np.linspace(-9, 9, n),
        "step +-6": np.where(np.arange(n) < n // 2, 6.0, -6.0),
        "random +-12": np.random.default_rng(7).uniform(-12, 12, n),
        "zigzag +-12": np.where(np.arange(n) % 2 == 0, 12.0, -12.0),
    }
    for bw_scale in (1.0, 1.5, 2.0):
        bw = bw_scale / 3.0
        r = 2.0 ** bw
        q = np.sqrt(r) / (r - 1)
        print(f"\n-- 31 bands, bandwidth {bw_scale} x 1/3 oct (Q {q:.3f})")
        for name, t in cases.items():
            _, e_exact = gauss_newton(fc, q, t, f, 12, 1e-6, True)
            _, e_fixed = gauss_newton(fc, q, t, f, 12, 1e-6, False)
            print(f"   {name:<12} exact : " + " ".join(f"{e:5.2f}" for e in e_exact[:9]))
            print(f"   {'':<12} fixed : " + " ".join(f"{e:5.2f}" for e in e_fixed[:9]))


if __name__ == "__main__":
    main()
