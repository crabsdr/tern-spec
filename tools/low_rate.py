#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 Dirk Reich (DO1XX)

"""How much range would a slower voice profile buy? A trial, nothing of it
is in the specification.

    python3 tools/low_rate.py [--quick]

Two ways to go below Long range (L12: Codec2 1600 in a 12.5 kHz channel):

A. The same channel and symbol rate, a slower codec: fewer information bits
   in the 352 coded bits of a 40 ms frame (tern_sim --info).

B. Half the channel: 2400 baud, half the deviation, 6.25 kHz. With every
   filter scaled alike this is the 12.5 kHz system played at half speed: a
   frame of 80 ms with the same 352 coded bits, carrying two codec frames
   and one side channel byte. Its error rate at a C/N measured in 6.25 kHz
   is that of the 12.5 kHz system at the same C/N, so the simulator is run
   as it is and 3.0 dB are taken off: the noise in half the bandwidth. A
   Doppler shift of f Hz is simulated as 2 f for the same reason.

All layouts as Long range: spread over 4 frames, no checksum, 8 side
channel bits. C/N throughout: in 12.5 kHz, at the same transmit power.
Writes tools/results/low_rate.md and .csv.
"""
import csv, math, os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sim = os.path.join(root, "build", "tern_sim")
quick = "--quick" in sys.argv
TX = 60 if quick else 300
FRAMES = 24
SIDE = 8
HALF = 10 * math.log10(2)

# name, channel, codec, information bits per coded frame, 6.25 kHz
LAYOUTS = [
    ("L12 today",            "12.5", "1600", SIDE + 64, False),
    ("A: Codec2 1300",       "12.5", "1300", SIDE + 52, False),
    ("A: Codec2 700C",       "12.5", "700C", SIDE + 28, False),
    ("B: Codec2 1600",       "6.25", "1600", SIDE + 2 * 64, True),
    ("B: Codec2 1300",       "6.25", "1300", SIDE + 2 * 52, True),
    ("B: Codec2 700C",       "6.25", "700C", SIDE + 2 * 28, True),
]
# Doppler in Hz as on the air; 0 no fading
FADES = [0.0, 2.0, 20.0]


def cns(fade):
    if fade == 0.0:
        lo, hi, step = -3.0, 9.0, 0.5
    else:
        lo, hi, step = 2.0, 30.0, 2.0
    if quick:
        step *= 2
    out, x = [], lo
    while x <= hi + 1e-9:
        out.append(round(x, 1))
        x += step
    return out


def run(job):
    li, fade, cn = job
    name, chan, codec, info, half = LAYOUTS[li]
    args = [sim, "--profile", "0", "--info", str(info), "--cn", f"{cn:.1f}", "--tx", str(TX),
            "--frames", str(FRAMES), "--delay", "-1",
            "--seed", str(int(1000 + li * 97 + fade * 13 + cn * 10))]
    if fade > 0.0:
        args += ["--fade", str(fade * (2 if half else 1))]
    f = subprocess.run(args, capture_output=True, text=True, check=True).stdout.strip().split(",")
    return dict(layout=name, channel=chan, codec=codec, info=info, fade=fade,
                cn_sim=cn, cn=cn - (HALF if half else 0.0),
                heads=int(f[3]), heads_ok=int(f[4]), frames=int(f[5]), frames_ok=int(f[6]),
                FER=1.0 - int(f[6]) / int(f[5]))


def threshold(rows, target):
    """C/N at which the frame loss falls to `target`: linear on log FER"""
    rows = sorted(rows, key=lambda r: r["cn"])
    for a, b in zip(rows, rows[1:]):
        if a["FER"] > target >= b["FER"]:
            fa, fb = max(a["FER"], 1e-5), max(b["FER"], 1e-5)
            t = (math.log(fa) - math.log(target)) / (math.log(fa) - math.log(fb))
            return a["cn"] + t * (b["cn"] - a["cn"])
    if rows and rows[0]["FER"] <= target:
        return -math.inf        # better than the range tried
    return math.inf


def show(x):
    if x == math.inf:
        return "> range"
    if x == -math.inf:
        return "< range"
    return f"{x:.1f}"


jobs = [(li, fade, cn) for li in range(len(LAYOUTS)) for fade in FADES for cn in cns(fade)]
with ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as pool:
    rows = list(pool.map(run, jobs))

os.makedirs(os.path.join(root, "tools", "results"), exist_ok=True)
with open(os.path.join(root, "tools", "results", "low_rate.csv"), "w", newline="") as fh:
    wr = csv.DictWriter(fh, fieldnames=list(rows[0].keys()))
    wr.writeheader()
    for r in rows:
        wr.writerow({k: (f"{v:.4f}" if isinstance(v, float) else v) for k, v in r.items()})

lines = ["# A slower voice profile: what would it buy?", "",
         "`tools/low_rate.py`" + (" --quick" if quick else "") +
         f", {TX} transmissions of {FRAMES} voice frames per point, random sampling offset per",
         "transmission. A trial: none of these layouts is in the specification.", "",
         "C/N in dB **in 12.5 kHz at the same transmit power**, at which 5 % / 1 % of the voice",
         "frames are lost. The 6.25 kHz layouts are the 12.5 kHz system at half speed (see the",
         "script): simulated as they are, 3.0 dB taken off.", ""]
base = {}
for fade in FADES:
    lines += [f"## {'No fading' if fade == 0 else f'Rayleigh fading, Doppler {fade:g} Hz'}", "",
              "| Layout | Channel | Information bits per 40 ms | 5 % | 1 % | against L12 at 5 % |",
              "|---|---|---|---|---|---|"]
    for li, (name, chan, codec, info, half) in enumerate(LAYOUTS):
        sel = [r for r in rows if r["layout"] == name and r["fade"] == fade]
        t5, t1 = threshold(sel, 0.05), threshold(sel, 0.01)
        if li == 0:
            base[fade] = t5
        gain = ""
        if li > 0 and math.isfinite(t5) and math.isfinite(base[fade]):
            gain = f"{base[fade] - t5:+.1f} dB"
        per40 = info / (2 if half else 1)
        lines.append(f"| {name} | {chan} kHz | {per40:g} | {show(t5)} | {show(t1)} | {gain} |")
    lines.append("")
lines += ["## Heads", "",
          "The head frame is not changed by any of this. Share of head frames that decoded,",
          "no fading, C/N as simulated (12.5 kHz layouts; for 6.25 kHz at 3 dB less power):", "",
          "| C/N | heads decoded |", "|---|---|"]
for cn in cns(0.0):
    sel = [r for r in rows if r["fade"] == 0.0 and r["cn_sim"] == cn]
    ok, n = sum(r["heads_ok"] for r in sel), sum(r["heads"] for r in sel)
    lines.append(f"| {cn:.1f} | {100.0 * ok / n:.0f} % |")
lines.append("")
with open(os.path.join(root, "tools", "results", "low_rate.md"), "w") as fh:
    fh.write("\n".join(lines))
print("\n".join(lines))
