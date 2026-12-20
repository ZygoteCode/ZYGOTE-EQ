"""Group delay of an example vocal curve in the minimum-phase mode (docs/PHASE_BEHAVIOUR.md).

Same curve as the UI snapshot: +2 dB at 160 Hz, -3.5 dB at 350 Hz, +4 dB at 3.5 kHz, +3 dB at 12 kHz
(Gaussian bumps sampled at the 31 band centres), Precision mode, 12 dB/oct high-pass at 35 Hz, 48 kHz.
The band filters are solved by the C++ renderer; group delays are computed here with SciPy.

    python -I phase_example.py
"""
from __future__ import annotations

import json
import subprocess
import tempfile
from pathlib import Path

import numpy as np
from scipy import signal

from validate_cpp import RENDER, bell, centres


def main():
    fs = 48000.0
    fc = centres(31)
    lf = np.log2(fc)
    g = (2.0 * np.exp(-0.5 * ((lf - np.log2(160)) / 0.5) ** 2) - 3.5 * np.exp(-0.5 * ((lf - np.log2(350)) / 0.45) ** 2)
         + 4.0 * np.exp(-0.5 * ((lf - np.log2(3500)) / 0.6) ** 2) + 3.0 * np.exp(-0.5 * ((lf - np.log2(12000)) / 0.5) ** 2))
    g = np.round(g, 1)
    with tempfile.TemporaryDirectory() as t:
        pre = Path(t) / "v"
        subprocess.run([str(RENDER), str(pre), "--fs", str(fs), "--layout", "31", "--mode", "precision",
                        "--gains", ",".join(f"{x:.1f}" for x in g), "--hp", "35,12"], check=True, capture_output=True)
        info = json.loads(Path(str(pre) + ".json").read_text())
    f = np.geomspace(20, 20000, 400)
    gd = np.zeros_like(f)
    for b in info["bands"]:
        bb, aa = bell(b["centreHz"], b["q"], b["gainDb"], fs)
        gd += signal.group_delay((bb, aa), w=f, fs=fs)[1]
    for s in signal.butter(2, 35, btype="highpass", fs=fs, output="sos"):
        gd += signal.group_delay((s[:3], s[3:]), w=f, fs=fs)[1]
    ms = gd / fs * 1000.0
    for fq in (30, 50, 100, 160, 350, 1000, 3500, 12000):
        i = int(np.argmin(abs(f - fq)))
        print(f"{fq:6d} Hz  group delay {ms[i]:7.3f} ms")
    print(f"max {ms.max():.3f} ms at {f[np.argmax(ms)]:.1f} Hz; above 200 Hz max {ms[f > 200].max():.3f} ms")


if __name__ == "__main__":
    main()
