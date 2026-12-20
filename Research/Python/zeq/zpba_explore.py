"""Design-space exploration for the ZPBA Precision solve (matched bells, fixed-Jacobian iteration).

Varies the solve-grid density, band bandwidth, centre weighting, regularisation and iteration count;
evaluates on a dense 1/24-octave grid over a battery of targets (fixed shapes + random smooth and
random rough curves). Prints aggregated max/95th-percentile errors.

    python -I zpba_explore.py
"""
from __future__ import annotations

import itertools

import numpy as np

import zpba_prototype as zp
from matched_bell import matched_bell


def bell(f0, q, g, fs):
    b, a = matched_bell(f0, q, abs(g), fs)
    if g >= 0:
        return b, a
    return a / b[0], b / b[0]


def mag2(b, a, cw, c2w):
    num = b[0] ** 2 + b[1] ** 2 + b[2] ** 2 + 2 * (b[0] * b[1] + b[1] * b[2]) * cw + 2 * b[0] * b[2] * c2w
    den = 1 + a[1] ** 2 + a[2] ** 2 + 2 * (a[1] + a[1] * a[2]) * cw + 2 * a[2] * c2w
    return num / den


class Bank:
    def __init__(self, fc, q, fs):
        self.fc, self.q, self.fs = fc, q, fs

    def total_db(self, f, g):
        w = 2 * np.pi * f / self.fs
        cw, c2w = np.cos(w), np.cos(2 * w)
        prod = np.ones_like(f)
        for i in range(len(self.fc)):
            prod *= mag2(*bell(self.fc[i], self.q, g[i], self.fs), cw, c2w)
        return 10 * np.log10(prod)

    def shape(self, f, proto=12.0):
        w = 2 * np.pi * f / self.fs
        cw, c2w = np.cos(w), np.cos(2 * w)
        cols = [10 * np.log10(mag2(*bell(self.fc[i], self.q, proto, self.fs), cw, c2w)) / proto for i in range(len(self.fc))]
        return np.stack(cols, axis=1)


def make_solver(bank, fsolve, centre_weight, lam, reg):
    s = bank.shape(fsolve)
    n = s.shape[1]
    w = np.ones(len(fsolve))
    for c in bank.fc:
        w[np.argmin(np.abs(np.log2(fsolve / c)))] = centre_weight
    stw = s.T * w
    ata = stw @ s
    scale = np.trace(ata) / n
    if reg == "slider":
        r = np.eye(n)
    else:
        d = np.diff(np.eye(n), 2, axis=0)
        r = d.T @ d + 1e-3 * np.eye(n)
    a = ata + lam * scale * r
    m = np.linalg.solve(a, stw)
    c = np.linalg.solve(a, r) * lam * scale
    return m, c


def solve(bank, fsolve, m, c, t, iters, reg, gmax=24.0):
    tf = zp.target_curve(bank.fc, t, fsolve)
    g = t.astype(float).copy()
    for _ in range(iters):
        res = tf - bank.total_db(fsolve, g)
        g = g + m @ res - (c @ (g - t) if reg == "slider" else c @ g)
        g = np.clip(g, -gmax, gmax)
    return g


def targets(n, rng, count=40):
    fixed = list(zp.test_cases(n, rng).values())
    smooth = []
    for _ in range(count):
        raw = rng.uniform(-12, 12, n)
        k = np.exp(-0.5 * (np.arange(-4, 5) / 1.5) ** 2)
        k /= k.sum()
        sm = np.convolve(np.pad(raw, 4, mode="edge"), k, mode="valid")
        smooth.append(np.clip(sm * 12 / max(1e-9, np.max(np.abs(sm))), -12, 12))
    rough = [rng.uniform(-12, 12, n) for _ in range(count)]
    return {"fixed": fixed, "smooth": smooth, "rough": rough}


def evaluate(layout, fs, ppo, bw_scale, cw, lam, reg, iters, sets):
    fc = zp.centres(layout)
    opb = {31: 1 / 3, 15: 2 / 3, 10: 1.0}[layout]
    r = 2.0 ** (opb * bw_scale)
    q = np.sqrt(r) / (r - 1)
    bank = Bank(fc, q, fs)
    fsolve = zp.grid(ppo)
    fsolve = fsolve[(fsolve >= fc[0] * 0.999) & (fsolve <= fc[-1] * 1.001)]
    fdense = zp.grid(24)
    fdense = fdense[(fdense >= fc[0]) & (fdense <= fc[-1])]
    m, c = make_solver(bank, fsolve, cw, lam, reg)
    out = {}
    for name, ts in sets.items():
        e_fc, e_grid, gm = [], [], []
        for t in ts:
            if name == "fixed" and np.all(np.diff(np.sign(t))[::1] != 0) and np.max(np.abs(t)) == 12:
                continue  # skip the infeasible zigzag in aggregate stats
            g = solve(bank, fsolve, m, c, t, iters, reg)
            e_fc.append(np.max(np.abs(bank.total_db(fc, g) - t)))
            e_grid.append(np.max(np.abs(bank.total_db(fdense, g) - zp.target_curve(fc, t, fdense))))
            gm.append(np.max(np.abs(g)))
        out[name] = (np.max(e_fc), np.percentile(e_grid, 95), np.max(e_grid), np.max(gm))
    return out


def main():
    rng = np.random.default_rng(11)
    for layout in (31, 15, 10):
        sets = targets(layout, rng)
        print(f"\n=== {layout} bands ===")
        print(f"{'fs':>6} {'ppo':>3} {'bw':>5} {'cw':>3} {'lam':>7} {'reg':>6} {'it':>2} | "
              f"{'fixed fc/grid95/max':>22} | {'smooth fc/grid95/max':>22} | {'rough fc/grid95/max':>22}")
        for fs, ppo, bw, cw, lam, reg, it in itertools.product((44100.0, 48000.0), (6, 12), (1.25, 1.4, 1.5), (1, 4),
                                                              (1e-4,), ("slider",), (6,)):
            res = evaluate(layout, fs, ppo, bw, cw, lam, reg, it, sets)
            cells = " | ".join(f"{v[0]:6.2f} {v[1]:6.2f} {v[2]:6.2f}" for v in res.values())
            print(f"{fs:6.0f} {ppo:3d} {bw:5.2f} {cw:3d} {lam:7.0e} {reg:>6} {it:2d} | {cells}")


if __name__ == "__main__":
    main()
