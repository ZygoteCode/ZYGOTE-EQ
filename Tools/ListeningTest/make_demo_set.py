"""Writes a tiny synthetic stimulus set for the listening-test page (Tools/ListeningTest/index.html).

    demo/abx/     manifest.json, pink.wav, pink_bell3k_p3db.wav, pink_lp3k5.wav
    demo/mushra/  manifest.json, reference.wav, bell3k_p3db.wav, bell3k_p1p5db.wav, anchor_lp3k5.wav

Every file is 48 kHz, 16-bit, stereo, 4 s long and has the same RMS (over both channels, -23 dBFS). The signal is
stereo pink noise (independent channels, 20 Hz - 24 kHz) built in the frequency domain, so it is exactly periodic:
the whole file loops without a click and the filters below are applied as exact circular filters:

    bell     RBJ peaking biquad at 3 kHz, Q 1, +3 dB (or +1.5 dB), evaluated on the FFT bins
    anchor   3.5 kHz brick-wall low-pass, the low anchor of ITU-R BS.1534-3 §5.1 (no pass-band ripple,
             infinite attenuation from 3.5 kHz up)

Only numpy and the standard library are used. Run from the repository root:

    .venv\\Scripts\\python.exe -I Tools\\ListeningTest\\make_demo_set.py
"""
from __future__ import annotations

import json
import wave
from pathlib import Path

import numpy as np

FS = 48_000
SECONDS = 4.0
CHANNELS = 2
TARGET_RMS_DBFS = -23.0
SEED = 20261222
BELL_F0 = 3000.0
BELL_Q = 1.0
ANCHOR_FC = 3500.0
HIGH_PASS = 20.0

OUT = Path(__file__).resolve().parent / "demo"
LOUDNESS = f"RMS-normalised to {TARGET_RMS_DBFS:.1f} dBFS over both channels (synthetic demo set, not BS.1770)"


def pink_spectrum(n: int, rng: np.random.Generator) -> tuple[np.ndarray, np.ndarray]:
    """Random complex spectrum with 1/f power above HIGH_PASS (one row per channel)."""
    freqs = np.fft.rfftfreq(n, d=1.0 / FS)
    spec = rng.standard_normal((CHANNELS, freqs.size)) + 1j * rng.standard_normal((CHANNELS, freqs.size))
    shape = np.zeros_like(freqs)
    band = freqs >= HIGH_PASS
    shape[band] = 1.0 / np.sqrt(freqs[band])
    spec *= shape
    spec[:, -1] = spec[:, -1].real  # the Nyquist bin of an even-length real signal is real
    return freqs, spec


def peaking_response(freqs: np.ndarray, f0: float, gain_db: float, q: float) -> np.ndarray:
    """Complex response of the RBJ cookbook peaking biquad on the unit circle."""
    a = 10.0 ** (gain_db / 40.0)
    w0 = 2.0 * np.pi * f0 / FS
    alpha = np.sin(w0) / (2.0 * q)
    b = np.array([1.0 + alpha * a, -2.0 * np.cos(w0), 1.0 - alpha * a])
    d = np.array([1.0 + alpha / a, -2.0 * np.cos(w0), 1.0 - alpha / a])
    z1 = np.exp(-1j * 2.0 * np.pi * freqs / FS)
    return (b[0] + b[1] * z1 + b[2] * z1 * z1) / (d[0] + d[1] * z1 + d[2] * z1 * z1)


def to_time(spec: np.ndarray, n: int) -> np.ndarray:
    return np.fft.irfft(spec, n=n, axis=-1)


def rms_dbfs(x: np.ndarray) -> float:
    return 20.0 * np.log10(np.sqrt(np.mean(np.square(x, dtype=np.float64))))


def normalise(x: np.ndarray) -> np.ndarray:
    return x * 10.0 ** ((TARGET_RMS_DBFS - rms_dbfs(x)) / 20.0)


def to_int16(x: np.ndarray) -> np.ndarray:
    peak = float(np.max(np.abs(x)))
    if peak * 32768.0 >= 32767.0:
        raise ValueError(f"the signal would clip (peak {20 * np.log10(peak):.2f} dBFS)")
    return np.round(x * 32768.0).astype("<i2")


def write_wav(path: Path, x: np.ndarray) -> None:
    pcm = to_int16(x)
    with wave.open(str(path), "wb") as w:
        w.setnchannels(CHANNELS)
        w.setsampwidth(2)
        w.setframerate(FS)
        w.writeframes(np.ascontiguousarray(pcm.T).tobytes())  # interleaved frames


def read_wav(path: Path) -> np.ndarray:
    with wave.open(str(path), "rb") as w:
        assert (w.getnchannels(), w.getsampwidth(), w.getframerate()) == (CHANNELS, 2, FS)
        data = np.frombuffer(w.readframes(w.getnframes()), dtype="<i2")
    return data.reshape(-1, CHANNELS).T.astype(np.float64) / 32768.0


def write_manifest(folder: Path, manifest: dict) -> None:
    text = json.dumps(manifest, indent=2, ensure_ascii=False) + "\n"
    (folder / "manifest.json").write_text(text, encoding="utf-8")


def prepare(folder: Path) -> None:
    folder.mkdir(parents=True, exist_ok=True)
    for old in list(folder.glob("*.wav")) + [folder / "manifest.json"]:
        if old.is_file():
            old.unlink()


def main() -> None:
    n = int(round(SECONDS * FS))
    rng = np.random.default_rng(SEED)
    freqs, spec = pink_spectrum(n, rng)

    pink = to_time(spec, n)
    bell3 = to_time(spec * peaking_response(freqs, BELL_F0, 3.0, BELL_Q), n)
    bell15 = to_time(spec * peaking_response(freqs, BELL_F0, 1.5, BELL_Q), n)
    lowpass = to_time(spec * (freqs < ANCHOR_FC), n)
    signals = {name: normalise(x) for name, x in
               {"pink": pink, "bell3": bell3, "bell15": bell15, "lowpass": lowpass}.items()}

    abx = OUT / "abx"
    mushra = OUT / "mushra"
    prepare(abx)
    prepare(mushra)
    files = {
        abx / "pink.wav": "pink",
        abx / "pink_bell3k_p3db.wav": "bell3",
        abx / "pink_lp3k5.wav": "lowpass",
        mushra / "reference.wav": "pink",
        mushra / "bell3k_p3db.wav": "bell3",
        mushra / "bell3k_p1p5db.wav": "bell15",
        mushra / "anchor_lp3k5.wav": "lowpass",
    }
    for path, name in files.items():
        write_wav(path, signals[name])

    write_manifest(abx, {
        "title": "ZYGOTE EQ demo: ABX on pink noise",
        "type": "abx",
        "loudness": LOUDNESS,
        "trials": [
            {"name": "Bell +3 dB at 3 kHz (Q 1)", "a": "pink.wav", "b": "pink_bell3k_p3db.wav", "repetitions": 16},
            {"name": "Low-pass 3.5 kHz (easy control)", "a": "pink.wav", "b": "pink_lp3k5.wav", "repetitions": 8},
        ],
    })
    stimuli = [
        {"id": "bell3k_+3dB", "file": "bell3k_p3db.wav", "anchor": False},
        {"id": "bell3k_+1.5dB", "file": "bell3k_p1p5db.wav", "anchor": False},
        {"id": "anchor_lp3k5", "file": "anchor_lp3k5.wav", "anchor": True},
    ]
    write_manifest(mushra, {
        "title": "ZYGOTE EQ demo: MUSHRA on pink noise",
        "type": "mushra",
        "loudness": LOUDNESS,
        "trials": [
            {"name": "Pink noise", "reference": "reference.wav", "stimuli": stimuli},
            {"name": "Pink noise (repeat)", "reference": "reference.wav", "stimuli": stimuli},
        ],
    })

    # Check what was written: format, length and equal RMS after 16-bit rounding.
    print(f"{'file':<34}{'RMS dBFS':>10}{'peak dBFS':>11}")
    levels = []
    for path in files:
        x = read_wav(path)
        assert x.shape == (CHANNELS, n), x.shape
        level = rms_dbfs(x)
        levels.append(level)
        peak = 20.0 * np.log10(np.max(np.abs(x)))
        print(f"{path.relative_to(OUT).as_posix():<34}{level:>10.3f}{peak:>11.2f}")
    spread = max(levels) - min(levels)
    assert spread < 0.01, f"RMS spread {spread:.4f} dB"
    gain = 20.0 * np.log10(np.abs(peaking_response(np.array([BELL_F0]), BELL_F0, 3.0, BELL_Q))[0])
    print(f"RMS spread {spread:.4f} dB; bell gain at {BELL_F0:.0f} Hz before normalisation {gain:+.2f} dB")
    print(f"written to {OUT}")


if __name__ == "__main__":
    main()
