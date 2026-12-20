"""ZPBA prototype: accuracy of plain band summation (Classic) versus target-curve reconstruction
(Precision) for graphic-EQ layouts, as a function of band bandwidth, regularisation and the
number of fixed-Jacobian Gauss-Newton iterations.

This is an exploration script (M1/M3): it prints tables used to choose the C++ design. It uses only
NumPy/SciPy and closed-form biquad responses, independently of the C++ code.

    python -I Research/Python/zeq/zpba_prototype.py
"""
from __future__ import annotations

import numpy as np
from scipy.interpolate import PchipInterpolator

FS = 48000.0


def centres(layout: int) -> np.ndarray:
    if layout == 31:
        k = np.arange(-17, 14)
    elif layout == 15:
        k = np.arange(-16, 13, 2)
    else:
        k = np.arange(-15, 13, 3)
    return 1000.0 * 10.0 ** (k / 10.0)


def peaking(f0, q, g_db, fs=FS):
    a_lin = 10.0 ** (g_db / 40.0)
    w0 = 2 * np.pi * f0 / fs
    alpha = np.sin(w0) / (2 * q)
    b = np.array([1 + alpha * a_lin, -2 * np.cos(w0), 1 - alpha * a_lin])
    a = np.array([1 + alpha / a_lin, -2 * np.cos(w0), 1 - alpha / a_lin])
    return b / a[0], a / a[0]


def mag_db(b, a, f, fs=FS):
    z1 = np.exp(-1j * 2 * np.pi * f / fs)
    h = (b[0] + b[1] * z1 + b[2] * z1 * z1) / (a[0] + a[1] * z1 + a[2] * z1 * z1)
    return 20 * np.log10(np.abs(h))


def band_matrix(fc, q, f, g):
    """dB response of each band (columns) at frequencies f for per-band gains g."""
    return np.stack([mag_db(*peaking(fc[i], q, g[i]), f) for i in range(len(fc))], axis=1)


def total_db(fc, q, f, g):
    return band_matrix(fc, q, f, g).sum(axis=1)


def target_curve(fc, t, f):
    """PCHIP through (log2 fc, t); flat extension beyond the outer bands."""
    x = np.log2(fc)
    p = PchipInterpolator(x, t, extrapolate=False)
    xf = np.clip(np.log2(f), x[0], x[-1])
    return p(xf)


def grid(points_per_octave=12, fmin=20.0, fmax=20000.0):
    n = int(np.ceil(np.log2(fmax / fmin) * points_per_octave)) + 1
    return fmin * 2.0 ** (np.arange(n) / points_per_octave)


def solve_precision(fc, q, t, f, iters=4, lam=1e-3, proto=12.0, gmax=24.0, reg="slider"):
    s = band_matrix(fc, q, f, np.full(len(fc), proto)) / proto
    n = len(fc)
    if reg == "slider":
        r_mat = np.eye(n)
    else:  # second-difference smoothness of the filter gains
        d = np.diff(np.eye(n), 2, axis=0)
        r_mat = d.T @ d
    ata = s.T @ s
    scale = np.trace(ata) / n
    a_mat = ata + lam * scale * r_mat
    m = np.linalg.solve(a_mat, s.T)
    c = np.linalg.solve(a_mat, np.eye(n)) * lam * scale
    tf = target_curve(fc, t, f)
    g = t.astype(float).copy()
    for _ in range(iters):
        r = tf - total_db(fc, q, f, g)
        if reg == "slider":
            g = g + m @ r - c @ (g - t)
        else:
            g = g + m @ r - c @ (r_mat @ g)
        g = np.clip(g, -gmax, gmax)
    return g


def test_cases(n, rng):
    cases = {
        "single +12": np.where(np.arange(n) == n // 2, 12.0, 0.0),
        "all +12": np.full(n, 12.0),
        "all -12": np.full(n, -12.0),
        "zigzag +-12": np.where(np.arange(n) % 2 == 0, 12.0, -12.0),
        "pair +12": np.where((np.arange(n) == n // 2) | (np.arange(n) == n // 2 + 1), 12.0, 0.0),
        "step +-6": np.where(np.arange(n) < n // 2, 6.0, -6.0),
        "tilt +-9": np.linspace(-9, 9, n),
        "smile": 8.0 * (np.linspace(-1, 1, n) ** 2) - 3.0,
        "random +-12": rng.uniform(-12, 12, n),
        "random +-6": rng.uniform(-6, 6, n),
    }
    return cases


def report(layout=31, q_list=None, lam=1e-3, iters=4, reg="slider"):
    fc = centres(layout)
    oct_per_band = {31: 1 / 3, 15: 2 / 3, 10: 1.0}[layout]
    f = grid(24)
    f = f[(f >= fc[0]) & (f <= fc[-1])]
    rng = np.random.default_rng(7)
    cases = test_cases(len(fc), rng)
    if q_list is None:
        q_list = [1.0, 1.25, 1.5, 2.0]
    print(f"\n=== layout {layout} bands, lambda {lam:g}, iters {iters}, reg {reg} ===")
    for bw_scale in q_list:
        bw = oct_per_band * bw_scale
        r = 2.0 ** bw
        q = np.sqrt(r) / (r - 1)
        print(f"-- band bandwidth {bw_scale:.2f} x {oct_per_band:.3f} oct (Q = {q:.3f})")
        print(f"   {'case':<14} {'classic@fc':>10} {'classic grid':>12} {'prec@fc':>9} {'prec grid':>10} {'max|g|':>7}")
        for name, t in cases.items():
            tf = target_curve(fc, t, f)
            hc_fc = total_db(fc, q, fc, t)
            hc_f = total_db(fc, q, f, t)
            g = solve_precision(fc, q, t, f, iters=iters, lam=lam, reg=reg)
            hp_fc = total_db(fc, q, fc, g)
            hp_f = total_db(fc, q, f, g)
            print(f"   {name:<14} {np.max(np.abs(hc_fc - t)):10.2f} {np.max(np.abs(hc_f - tf)):12.2f}"
                  f" {np.max(np.abs(hp_fc - t)):9.2f} {np.max(np.abs(hp_f - tf)):10.2f} {np.max(np.abs(g)):7.1f}")


if __name__ == "__main__":
    report(31)
    report(15)
    report(10)
