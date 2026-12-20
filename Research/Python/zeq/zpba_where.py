"""Where is the ZPBA residual? Location of the maximum error and error restricted to bands, at
48 and 96 kHz (bilinear bells cramp near Nyquist).

    python -I zpba_where.py
"""
from __future__ import annotations

import numpy as np

import zpba_prototype as zp
from zpba_convergence import jacobian


def solve(fc, q, t, f, fs, iters=8):
    n = len(fc)
    tf = zp.target_curve(fc, t, f)
    g = t.astype(float).copy()
    for _ in range(iters):
        r = tf - total(fc, q, f, g, fs)
        j = jac(fc, q, f, g, fs)
        a = j.T @ j
        g = np.clip(g + np.linalg.solve(a + 1e-9 * np.trace(a) / n * np.eye(n), j.T @ r), -30, 30)
    return g


def total(fc, q, f, g, fs):
    return sum(zp.mag_db(*zp.peaking(fc[i], q, g[i], fs), f, fs) for i in range(len(fc)))


def jac(fc, q, f, g, fs, h=1e-3):
    cols = []
    for i in range(len(fc)):
        a = zp.mag_db(*zp.peaking(fc[i], q, g[i], fs), f, fs)
        b = zp.mag_db(*zp.peaking(fc[i], q, g[i] + h, fs), f, fs)
        cols.append((b - a) / h)
    return np.stack(cols, axis=1)


def main():
    fc = zp.centres(31)
    n = len(fc)
    t_all = np.full(n, 12.0)
    t_tilt = np.linspace(-9, 9, n)
    for fs in (48000.0, 96000.0):
        f = zp.grid(24)
        f = f[(f >= fc[0]) & (f <= fc[-1])]
        for bw_scale in (1.0, 1.5):
            r = 2.0 ** (bw_scale / 3.0)
            q = np.sqrt(r) / (r - 1)
            for name, t in (("all +12", t_all), ("tilt", t_tilt)):
                g = solve(fc, q, t, f, fs)
                err = zp.target_curve(fc, t, f) - total(fc, q, f, g, fs)
                i = np.argmax(np.abs(err))
                inner = (f >= fc[1]) & (f <= fc[-3])
                print(f"fs {fs:6.0f} bw {bw_scale} {name:<8} max {np.max(np.abs(err)):5.2f} dB at {f[i]:8.1f} Hz;"
                      f" without outer bands {np.max(np.abs(err[inner])):5.2f} dB; g_end {g[0]:5.1f} {g[-1]:5.1f}")


if __name__ == "__main__":
    main()
