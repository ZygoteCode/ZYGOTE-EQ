"""Matched second-order peaking filter (after M. Vicanek, "Matched Second Order Digital Filters",
2016): poles by the impulse-invariant mapping z = exp(sT) of the analog poles, numerator chosen
so that |H| equals the analog magnitude exactly at DC, at f0 and at Nyquist. Compared here
against the analog prototype and against the bilinear (Cookbook) design.

    python -I matched_bell.py
"""
from __future__ import annotations

import numpy as np


def analog_bell_mag2(f, f0, q, g_db):
    a = 10.0 ** (g_db / 40.0)
    w = np.asarray(f, dtype=float) / f0
    num = (1 - w * w) ** 2 + (a * w / q) ** 2
    den = (1 - w * w) ** 2 + (w / (a * q)) ** 2
    return num / den


def matched_bell(f0, q, g_db, fs):
    a = 10.0 ** (g_db / 40.0)
    w0 = 2 * np.pi * f0 / fs
    zeta = 1.0 / (2.0 * a * q)
    if zeta <= 1.0:
        a1 = -2.0 * np.exp(-zeta * w0) * np.cos(w0 * np.sqrt(1.0 - zeta * zeta))
    else:
        a1 = -2.0 * np.exp(-zeta * w0) * np.cosh(w0 * np.sqrt(zeta * zeta - 1.0))
    a2 = np.exp(-2.0 * zeta * w0)
    A0 = (1 + a1 + a2) ** 2
    A1 = (1 - a1 + a2) ** 2
    A2 = -4 * a2
    s = np.sin(w0 / 2) ** 2
    phi0, phi1 = 1 - s, s
    phi2 = 4 * phi0 * phi1
    B0 = A0 * analog_bell_mag2(0.0, f0, q, g_db)
    B1 = A1 * analog_bell_mag2(fs / 2, f0, q, g_db)
    B2 = (analog_bell_mag2(f0, f0, q, g_db) * (A0 * phi0 + A1 * phi1 + A2 * phi2) - B0 * phi0 - B1 * phi1) / phi2
    W = 0.5 * (np.sqrt(B0) + np.sqrt(B1))
    disc = max(W * W + B2, 0.0)
    b0 = 0.5 * (W + np.sqrt(disc))
    b1 = 0.5 * (np.sqrt(B0) - np.sqrt(B1))
    b2 = -B2 / (4 * b0)
    return np.array([b0, b1, b2]), np.array([1.0, a1, a2])


def bilinear_bell(f0, q, g_db, fs):
    a = 10.0 ** (g_db / 40.0)
    w0 = 2 * np.pi * f0 / fs
    alpha = np.sin(w0) / (2 * q)
    b = np.array([1 + alpha * a, -2 * np.cos(w0), 1 - alpha * a])
    d = np.array([1 + alpha / a, -2 * np.cos(w0), 1 - alpha / a])
    return b / d[0], d / d[0]


def digital_mag_db(b, a, f, fs):
    z1 = np.exp(-1j * 2 * np.pi * np.asarray(f) / fs)
    h = (b[0] + b[1] * z1 + b[2] * z1 * z1) / (a[0] + a[1] * z1 + a[2] * z1 * z1)
    return 20 * np.log10(np.abs(h))


def main():
    for fs in (44100.0, 48000.0, 96000.0):
        f = np.geomspace(20, fs / 2 * 0.999, 2000)
        print(f"\n-- fs {fs:.0f}")
        for f0, q, g in ((1000, 2.871, 12), (8000, 2.871, 12), (12589, 2.871, -12), (15849, 4.318, 12),
                         (19953, 2.871, 12), (19953, 4.318, -12), (5000, 0.7, 18), (100, 10, 12)):
            ref = 10 * np.log10(analog_bell_mag2(f, f0, q, g))
            bm, am = matched_bell(f0, q, g, fs)
            bb, ab = bilinear_bell(f0, q, g, fs)
            em = np.max(np.abs(digital_mag_db(bm, am, f, fs) - ref))
            eb = np.max(np.abs(digital_mag_db(bb, ab, f, fs) - ref))
            at = digital_mag_db(bm, am, np.array([1e-6, f0, fs / 2 * 0.999999]), fs) - 10 * np.log10(
                analog_bell_mag2(np.array([1e-6, f0, fs / 2 * 0.999999]), f0, q, g))
            poles = np.abs(np.roots(am))
            print(f"   f0 {f0:6.0f} Q {q:5.3f} G {g:+5.1f}: max |err| matched {em:6.3f} dB, bilinear {eb:6.3f} dB;"
                  f" match points err {np.max(np.abs(at)):.1e}; |poles| max {poles.max():.4f}")


if __name__ == "__main__":
    main()
