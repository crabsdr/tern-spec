#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 Dirk Reich (DO1XX)

"""The eight-level profiles Q12 and Q25 (SPEC.md §2.1, §6, Annex B) in the
channel simulator: thresholds over the deviation and beside HD narrow and
HD, and what impairments of a transmitter and a channel cost.

    tools/.venv/bin/python tools/eight_sweep.py

Writes tools/results/eight_sweep.md. C/N is measured in a noise bandwidth
equal to the channel width (12.5 kHz narrow, 25 kHz wide), as in Annex B.
"""
import math, os, re, subprocess
from concurrent.futures import ThreadPoolExecutor

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sim = os.path.join(root, "build", "tern_sim")
TX, FRAMES = 250, 24

def run(args):
    out = subprocess.run([sim, "--tx", str(TX), "--frames", str(FRAMES), "--delay", "-1", "--seed", "7"] + args,
                         capture_output=True, text=True, check=True)
    f = out.stdout.strip().split(",")
    m = re.search(r"(\d+) Hz", out.stderr)
    return float(f[9]), float(f[11]), int(m.group(1)) if m else None

def curve(args, cns):
    with ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as pool:
        return list(zip(cns, pool.map(lambda cn: run(args + ["--cn", f"{cn:.1f}"])[0], cns)))

def threshold(pts, target):
    floor = 1.0 / (TX * FRAMES * 10)
    pts = [(c, max(f, floor)) for c, f in pts]
    last = max((i for i, (c, f) in enumerate(pts) if f >= target), default=None)
    if last is None or last + 1 >= len(pts):
        return None
    (c0, f0), (c1, f1) = pts[last], pts[last + 1]
    return c0 + (c1 - c0) * (math.log10(f0) - math.log10(target)) / (math.log10(f0) - math.log10(f1))

def fmt(v):
    return "–" if v is None else f"{v:.1f} dB"

cns = [x / 2 for x in range(12, 37)]          # 6 ... 18 dB
lines = ["# Eight-level profiles in the channel simulator", "",
         f"`tools/eight_sweep.py`, {TX} transmissions of {FRAMES} voice frames per point, a random sampling",
         "offset per transmission. C/N in the channel width.", "",
         "## Deviation, Q12", "",
         "| Symbol +1 | Outer symbol | Occupied bandwidth (99 %) | C/N at 1 % lost frames | C/N at 10 % |",
         "|---|---|---|---|---|"]
for dev in (342.86, 370.0, 390.0, 410.0, 428.57):
    pts = curve(["--profile", "3", "--dev8", f"{dev}"], cns)
    obw = run(["--profile", "3", "--dev8", f"{dev}", "--cn", "40", "--obw"])[2]
    lines.append(f"| {dev:.0f} Hz | {7 * dev:.0f} Hz | {obw / 1000:.1f} kHz | {fmt(threshold(pts, 0.01))} | {fmt(threshold(pts, 0.10))} |")
obw4 = run(["--profile", "2", "--cn", "40", "--obw"])[2]
lines += ["", f"The four-level signal measured the same way: {obw4 / 1000:.1f} kHz.", "",
          "## Beside the other Opus profiles", "",
          "| Profile | Channel | Speech | Code rate | C/N at 1 % lost frames | C/N at 10 % |", "|---|---|---|---|---|---|"]
for p, name, ch, sp, rate in ((2, "O12", "12.5 kHz", "Opus 7 kbit/s, to 6 kHz", "0.864"),
                               (3, "Q12", "12.5 kHz", "Opus 10 kbit/s, to 8 kHz", "0.803"),
                               (5, "Q25", "25 kHz", "Opus 16 kbit/s, to 20 kHz", "0.601"),
                               (6, "P12", "12.5 kHz", "Opus 8 kbit/s, to 8 kHz", "0.652")):
    pts = curve(["--profile", str(p)], cns)
    lines.append(f"| {name} | {ch} | {sp} | {rate} | {fmt(threshold(pts, 0.01))} | {fmt(threshold(pts, 0.10))} |")
lines += ["", "For the same transmitter power a wide channel has 3 dB more noise.",
          "", "## Impairments, Q12", "",
          "| Case | C/N at 1 % lost frames |", "|---|---|"]
for name, args in (("none", []),
                   ("carrier offset +500 Hz", ["--offset", "500"]),
                   ("carrier offset −800 Hz", ["--offset", "-800"]),
                   ("sample clock 30 ppm off", ["--ppm", "30"]),
                   ("discriminator inverted", ["--invert"]),
                   ("transmitter cuts the deviation off at 3150 Hz", ["--clip", "3150"]),
                   ("transmitter's eight-level deviation 10 % low", ["--dev8tx", "351"]),
                   ("transmitter's eight-level deviation 10 % high", ["--dev8tx", "429"])):
    lines.append(f"| {name} | {fmt(threshold(curve(['--profile', '3'] + args, cns), 0.01))} |")
lines += ["", "## Impairments, Q25", "",
          "| Case | C/N at 1 % lost frames |", "|---|---|"]
for name, args in (("none", []),
                   ("carrier offset +900 Hz, sample clock 30 ppm off", ["--offset", "900", "--ppm", "30"]),
                   ("transmitter cuts the deviation off at 6300 Hz", ["--clip", "6300"]),
                   ("transmitter's eight-level deviation 10 % low", ["--dev8tx", "702"]),
                   ("transmitter's eight-level deviation 10 % high", ["--dev8tx", "858"])):
    lines.append(f"| {name} | {fmt(threshold(curve(['--profile', '5'] + args, cns), 0.01))} |")
lines += ["", "## Rayleigh fading", "",
          "| Profile | Doppler | lost frames at mean C/N 20 dB | 25 dB | 30 dB |", "|---|---|---|---|---|"]
for p, name in ((3, "Q12"), (5, "Q25"), (6, "P12"), (2, "O12")):
    for dop in (2, 20):
        with ThreadPoolExecutor(max_workers=3) as pool:
            row = list(pool.map(lambda cn: run(["--profile", str(p), "--fade", str(dop), "--cn", str(cn)])[0], (20, 25, 30)))
        lines.append(f"| {name} | {dop} Hz | " + " | ".join(f"{100 * r:.1f} %" for r in row) + " |")
with open(os.path.join(root, "tools", "results", "eight_sweep.md"), "w") as fh:
    fh.write("\n".join(lines) + "\n")
print("\n".join(lines))
