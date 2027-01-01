#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 Dirk Reich (DO1XX)

"""Voice frame layouts in Rayleigh fading: what do diversity and deeper
interleaving buy, and does mobile use need a profile with code rate 1/2?

    tools/.venv/bin/python tools/fade_sweep.py [--quick] [--final]

Without --final: the frame layouts that were candidates for 0.4, as voice
frames of N information bits (tern_sim --info), to decide the profile table
and the spreading. With --final: the four profiles as SPEC.md has them,
with one and with two receive branches; results in fade_final.csv / .md.

Runs tools/tern_sim over mean C/N for every frame layout, Doppler shift and
diversity scheme. Writes tools/results/fade_sweep.csv and
tools/results/fade_sweep.md (mean C/N at 5 % and at 1 % lost frames, linear
interpolation on log FER). C/N is the mean over the fading, in a noise
bandwidth equal to the channel width.
"""
import csv, math, os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sim = os.path.join(root, "build", "tern_sim")
quick = "--quick" in sys.argv
final = "--final" in sys.argv
out_name = "fade_final" if final else "fade_sweep"
tx, frames = (60, 24) if quick else (300, 24)
cns = [3, 6, 9, 12, 15, 18, 21, 24, 27, 30]

# name, profile (gives the width), information bits without the tail
layouts = [
    ("Range + CRC (rate 0.32)", 0, 104),
    ("Range, side channel 8 bits (rate 0.25)", 0, 80),
    ("Voice + CRC (rate 0.50)", 1, 168),
    ("HD narrow + CRC (rate 0.93)", 2, 320),
    ("HD narrow, side channel 8 bits (rate 0.86)", 2, 296),
    ("HD + CRC, 25 kHz (rate 0.61)", 4, 440),
]
if final:
    layouts = [("L12", 0, 0), ("O12", 2, 0), ("P12", 6, 0), ("Q12", 3, 0), ("Q25, 25 kHz", 5, 0)]
dopplers = [0.0, 2.0, 20.0, 40.0]
schemes = [
    ("one antenna each", []),
    ("two receive branches", ["--rx", "2"]),
    ("two transmit antennas, 25 Hz", ["--txant", "2", "--rot", "25"]),
    ("spread over 4 frames", ["--depth", "4"]),
    ("spread over 8 frames", ["--depth", "8"]),
    ("two transmit antennas, 25 Hz, spread over 4", ["--txant", "2", "--rot", "25", "--depth", "4"]),
]

if final:
    schemes = [("one antenna each", []), ("two receive branches", ["--rx", "2"])]

def run(job):
    li, di, si, cn = job
    name, profile, info = layouts[li]
    args = [sim, "--profile", str(profile), "--cn", str(cn), "--tx", str(tx),
            "--frames", str(frames), "--delay", "-1", "--seed", str(1000 * li + 100 * di + 10 * si + cn)]
    if info:
        args += ["--info", str(info)]
    if dopplers[di] > 0:
        args += ["--fade", str(dopplers[di])]
    # every scheme is counted by the frame's place in time, so that they compare
    extra = schemes[si][1]
    if "--depth" not in extra and not final:
        extra = extra + ["--depth", "1"]
    out = subprocess.run(args + extra, capture_output=True, text=True, check=True).stdout.strip().split(",")
    return dict(layout=name, doppler=dopplers[di], scheme=schemes[si][0], cn=cn,
                frames=int(out[5]), frames_ok=int(out[6]), FER=float(out[9]), heads=int(out[3]), heads_ok=int(out[4]))

jobs = []
for li in range(len(layouts)):
    for di in range(len(dopplers)):
        for si in range(len(schemes)):
            if dopplers[di] == 0.0 and si > 0 and not final:
                continue          # without fading only the plain link, as the reference
            for cn in cns:
                jobs.append((li, di, si, cn))
with ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as pool:
    rows = list(pool.map(run, jobs))

os.makedirs(os.path.join(root, "tools", "results"), exist_ok=True)
with open(os.path.join(root, "tools", "results", out_name + ".csv"), "w", newline="") as fh:
    w = csv.DictWriter(fh, fieldnames=list(rows[0].keys()))
    w.writeheader(); w.writerows(rows)

def threshold(prows, target):
    floor = 1.0 / (tx * frames * 4)
    pts = sorted((r["cn"], max(r["FER"], floor)) for r in prows)
    if pts[0][1] < target:
        return f"< {pts[0][0]}"
    for (c0, f0), (c1, f1) in zip(pts, pts[1:]):
        if f0 >= target > f1:
            l0, l1, lt = math.log10(f0), math.log10(f1), math.log10(target)
            return f"{c0 + (c1 - c0) * (l0 - lt) / (l0 - l1):.1f}"
    return f"> {pts[-1][0]}"

lines = ["# Voice profiles in Rayleigh fading" if final else "# Voice frames in Rayleigh fading", "",
         f"`tools/fade_sweep.py{' --final' if final else ''}`, {tx} transmissions of {frames} voice frames per point, random sampling",
         "offset per transmission. Mean C/N in dB at which 5 % / 1 % of the voice frames are lost.", ""]
for d in dopplers:
    lines += [f"## Doppler {d:g} Hz" if d else "## No fading (reference)", ""]
    used = [s for s in schemes if d or final or s is schemes[0]]
    lines.append("| Frame layout | " + " | ".join(s[0] for s in used) + " |")
    lines.append("|---|" + "---|" * len(used))
    for name, _, _ in layouts:
        cells = []
        for s in used:
            pr = [r for r in rows if r["layout"] == name and r["doppler"] == d and r["scheme"] == s[0]]
            cells.append(f"{threshold(pr, 0.05)} / {threshold(pr, 0.01)}")
        lines.append(f"| {name} | " + " | ".join(cells) + " |")
    lines.append("")
with open(os.path.join(root, "tools", "results", out_name + ".md"), "w") as fh:
    fh.write("\n".join(lines))
print("\n".join(lines))
