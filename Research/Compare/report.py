"""Comparative bench report: reads Research/Compare/results/*.json (zygote_eq_bench run) and writes
results/REPORT.md (Italian). Usage:

    .venv\\Scripts\\python.exe -I Research\\Compare\\report.py
"""
from __future__ import annotations

import json
from pathlib import Path

ROOT = Path(__file__).resolve().parent
RESULTS = ROOT / "results"
CONFIG = json.loads((ROOT / "config.json").read_text(encoding="utf-8"))


def load() -> list[dict]:
    out = []
    for rel in CONFIG["recipes"]:
        key = Path(rel).stem
        f = RESULTS / f"{key}.json"
        if f.exists():
            d = json.loads(f.read_text(encoding="utf-8"))
            d.setdefault("id", key)
            out.append(d)
    return out


def fmt(v, digits=2, unit=""):
    if v is None:
        return "—"
    if isinstance(v, (int, float)):
        if v <= -299:
            return "−∞"
        return f"{v:.{digits}f}{unit}".replace("-", "−")
    return str(v)


def main() -> None:
    data = load()
    lines = ["# Banco comparativo — risultati", "",
             "Misure nere (black box) con `zygote_eq_bench` (Tools/CompareBench): stesso host JUCE VST3, 48 kHz, blocchi da 256, "
             "stessi segnali per tutti. Metodo in `docs/COMPARISON.md`. Plug-in nelle versioni installate su questo PC.", ""]
    failed = [d for d in data if d.get("error")]
    ok = [d for d in data if not d.get("error")]

    lines += ["## 1. Stato neutro (una banda a 0 dB o impostazioni predefinite)", "",
              "| plug-in | modo | latenza dichiarata / misurata (campioni) | null test (dB) | THD+N 1 kHz −6 dBFS (dB) | CPU (% di un core) |",
              "|---|---|---|---|---|---|"]
    for d in ok:
        for m in d.get("modes", []):
            lines.append(f"| {d['label']} | {m['label']} | {m['latencyReported']} / {m['latencyMeasured']} | {fmt(m['nullDb'], 1)} | "
                         f"{fmt(m['thdnDb'], 1)} | {fmt(m['cpuFlat'])} |")
    lines += ["", "Null test: uscita meno ingresso ritardato della latenza misurata, rispetto all'ingresso (più basso = più "
              "trasparente). THD+N: residuo dopo il fit del tono a 1 kHz.", ""]

    lines += ["## 2. Campana +12 dB: guadagno al centro e forma vicino a Nyquist", "",
              "Ogni plug-in è confrontato con sé stesso: la forma della campana a 5 / 10 / 16 / 18 kHz contro la stessa campana a "
              "1 kHz, sullo stesso asse di rapporti f/f0 (da 1/2 a 2, fino a 0.49 fs). 0 dB = forma identica (nessuna "
              "deformazione); indipendente dalla definizione di Q di ciascuno. Per gli equalizzatori grafici si usa il fader "
              "più vicino alla frequenza.", "",
              "| plug-in | modo | centro 1k / 5k / 10k / 16k / 18k (dB) | errore di forma 5k / 10k / 16k / 18k (dB) |",
              "|---|---|---|---|"]
    for d in ok:
        for m in d.get("modes", []):
            bells = {round(b["f0"]): b for b in m.get("bells", [])}
            if not bells:
                continue
            centres = " / ".join(fmt(bells[f]["centreDb"]) if f in bells else "—" for f in (1000, 5000, 10000, 16000, 18000))
            shapes = " / ".join(fmt(bells[f]["shapeErrorDb"]) if f in bells else "—" for f in (5000, 10000, 16000, 18000))
            lines.append(f"| {d['label']} | {m['label']} | {centres} | {shapes} |")
    lines.append("")

    lines += ["## 3. Fase lineare: pre-ringing di una campana +12 dB a 100 Hz", "",
              "| plug-in | modo | latenza (ms) | pre-ringing sopra −60 dB (ms) | energia prima del picco (dB) |", "|---|---|---|---|---|"]
    for d in ok:
        for m in d.get("modes", []):
            pr = m.get("preRing")
            if pr:
                lines.append(f"| {d['label']} | {m['label']} | {fmt(1000.0 * m['latencyMeasured'] / 48000.0, 1)} | {fmt(pr['preRingMs'], 1)} | "
                             f"{fmt(pr['preEnergyDb'], 1)} |")
    lines.append("")

    lines += ["## 4. CPU con molte bande attive", "",
              "| plug-in | modo | bande | CPU (% di un core) |", "|---|---|---|---|"]
    for d in ok:
        for m in d.get("modes", []):
            if "cpuMany" in m:
                lines.append(f"| {d['label']} | {m['label']} | {m['manyCount']} campane ±3 dB | {fmt(m['cpuMany'])} |")
            for g in m.get("graphic", []):
                if "cpu" in g:
                    lines.append(f"| {d['label']} | {m['label']} | 31 fader (curva liscia) | {fmt(g['cpu'])} |")
    lines.append("")

    graphic = [(d, m) for d in ok for m in d.get("modes", []) if m.get("graphic")]
    if graphic:
        lines += ["## 5. Equalizzatori grafici: risposta ai fader contro il valore del fader", "",
                  "| plug-in | modo | liscia 6 dB | alternata ±6 | alternata ±12 | casuale ±12 |", "|---|---|---|---|---|---|"]
        for d, m in graphic:
            cells = " | ".join(f"{fmt(g['maxCentreErrorDb'])} (rms {fmt(g['rmsCentreErrorDb'])})" for g in m["graphic"])
            lines.append(f"| {d['label']} | {m['label']} | {cells} |")
        lines += ["", "Errore massimo (e rms) ai centri dei fader, dB.", ""]

    if failed:
        lines += ["## 6. Non misurati", ""]
        for d in failed:
            lines.append(f"- {d.get('label', d['id'])}: {d['error']}")
        lines.append("")
    (RESULTS / "REPORT.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"report: {len(ok)} measured, {len(failed)} failed -> {RESULTS / 'REPORT.md'}")


if __name__ == "__main__":
    main()
