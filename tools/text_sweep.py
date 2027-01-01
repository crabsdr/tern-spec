#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 Dirk Reich (DO1XX)

"""Texts on a weak and on a fading channel: what does a data frame with the
code of the Long range profile buy, and what does a receiver gain that adds
the soft bits of the copies it hears?

    python3 tools/text_sweep.py [--quick]

A text is a transmission of DATA frames: it has arrived when every frame is
right and one of its head and end frames was decoded. tools/tern_sim sends
such transmissions as frames of N information bits (--info), once or twice
(--copies: a text to all goes out twice, SPEC 9.2), and counts them both
ways: as a receiver of today takes them (a frame is there when one copy of
it decodes, the head when one of its copies decodes) and as a receiver
that, where no copy decodes, adds the soft bits of the copies, each frame
weighted with the inverse of its noise variance, and tries again.

Writes tools/results/text_sweep.csv and tools/results/text_sweep.md: the
share of texts that arrive, and the C/N at which nine of ten do. C/N in a
noise bandwidth of 12.5 kHz, with fading its mean.
"""
import csv, math, os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sim = os.path.join(root, "build", "tern_sim")
quick = "--quick" in sys.argv
tx = 60 if quick else 400

# name, profile (its sync word and width), information bits of a frame, payload bytes of a frame, spread
layouts = [
    ("DATA, as today (rate 0.48)", 1, 160, 17, 1),
    ("DATA spread over 4 (rate 0.48)", 0, 160, 17, 4),
    ("128 bits, spread over 4 (rate 0.39)", 0, 128, 13, 4),
    ("112 bits, spread over 4 (rate 0.34)", 0, 112, 11, 4),
    ("96 bits, spread over 4 (rate 0.30)", 0, 96, 9, 4),
    ("80 bits, spread over 4 (rate 0.25)", 0, 80, 7, 4),
    ("80 bits, not spread (rate 0.25)", 0, 80, 7, 1),
]
lengths = [40, 160]                     # bytes of text
copies = [1, 2]
channels = [("no fading", 0.0, [1, 2, 3, 4, 5, 6, 7, 8]),
            ("fading, 2 Hz", 2.0, [3, 6, 9, 12, 15, 18, 21, 24, 27, 30]),
            ("fading, 20 Hz", 20.0, [3, 6, 9, 12, 15, 18, 21, 24, 27, 30])]

def frames_of(layout, length):
    return max(-(-length // layout[3]), layout[4])

def airtime_ms(layout, length):
    """preamble 80 ms, two heads, the frames, three more when they are spread, the end"""
    return 80 + 40 * (2 + frames_of(layout, length) + (layout[4] - 1 if layout[4] > 1 else 0) + 1)

def run(job):
    li, length, k, ci, cn = job
    name, profile, info, payload, spread = layouts[li]
    args = [sim, "--profile", str(profile), "--info", str(info), "--depth", str(spread), "--cn", str(cn),
            "--tx", str(tx), "--frames", str(frames_of(layouts[li], length)), "--copies", str(k),
            "--delay", "-1", "--seed", str(7 + 100000 * li + 1000 * length + 100 * k + 10 * ci + cn)]
    if channels[ci][1] > 0:
        args += ["--fade", str(channels[ci][1])]
    out = subprocess.run(args, capture_output=True, text=True, check=True).stdout.strip().split(",")
    n = int(out[13])
    return dict(layout=name, bytes=length, copies=k, channel=channels[ci][0], cn=cn, tx=n,
                frames=int(out[5]), frames_ok=int(out[6]), frames_comb=int(out[20]),
                head_any=int(out[16]), head_comb=int(out[17]), msg_ok=int(out[18]), msg_comb=int(out[19]))

jobs = [(li, length, k, ci, cn) for li in range(len(layouts)) for length in lengths for k in copies
        for ci in range(len(channels)) for cn in channels[ci][2]]
with ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as pool:
    rows = list(pool.map(run, jobs))

os.makedirs(os.path.join(root, "tools", "results"), exist_ok=True)
with open(os.path.join(root, "tools", "results", "text_sweep.csv"), "w", newline="") as fh:
    w = csv.DictWriter(fh, fieldnames=list(rows[0].keys()))
    w.writeheader(); w.writerows(rows)

def threshold(prows, key, lost=0.10):
    """C/N at which this share of the texts is lost, linear on the logarithm of the share"""
    floor = 0.25 / tx
    pts = sorted((r["cn"], max(1.0 - r[key] / r["tx"], floor)) for r in prows)
    if pts[0][1] < lost:
        return f"< {pts[0][0]}"
    for (c0, f0), (c1, f1) in zip(pts, pts[1:]):
        if f0 >= lost > f1:
            l0, l1, lt = math.log10(f0), math.log10(f1), math.log10(lost)
            return f"{c0 + (c1 - c0) * (l0 - lt) / (l0 - l1):.1f}"
    return f"> {pts[-1][0]}"

def pick(layout, length, k, channel):
    return [r for r in rows if r["layout"] == layout and r["bytes"] == length and r["copies"] == k
            and r["channel"] == channel]

lines = ["# Texts on a weak and on a fading channel", "",
         f"`tools/text_sweep.py`, {tx} texts per point, random sampling offset per transmission. A text has",
         "arrived when all its frames are right and a head or end frame was decoded. C/N in 12.5 kHz, with",
         "fading its mean.", "",
         "## C/N in dB at which nine of ten texts arrive", "",
         "\"As today\": a frame counts when one copy of it decodes. \"Added\": where no copy decodes, the soft",
         "bits of the copies of a frame, and of the head and end frames, are added, weighted with the inverse",
         "of the noise variance of each frame, and decoded again.", ""]
for length in lengths:
    for name, fade, _ in channels:
        lines += [f"### {length} bytes of text, {name}", "",
                  "| Frame | Frames | On the air | Sent once, as today | Sent once, added | Sent twice, as today | Sent twice, added |",
                  "|---|---|---|---|---|---|---|"]
        for layout in layouts:
            cells = []
            for k in copies:
                pr = pick(layout[0], length, k, name)
                cells += [threshold(pr, "msg_ok"), threshold(pr, "msg_comb")]
            lines.append(f"| {layout[0]} | {frames_of(layout, length)} | {airtime_ms(layout, length)} ms | "
                         + " | ".join(cells) + " |")
        lines.append("")

lines += ["## Share of the texts that arrive, in percent", "",
          "Sent twice; as today / added.", ""]
for length in lengths:
    for name, fade, cns in channels:
        show = cns if fade == 0 else [c for c in cns if c <= 21]
        lines += [f"### {length} bytes of text, {name}", "",
                  "| Frame | " + " | ".join(f"{c} dB" for c in show) + " |", "|---|" + "---|" * len(show)]
        for layout in layouts:
            pr = {r["cn"]: r for r in pick(layout[0], length, 2, name)}
            lines.append(f"| {layout[0]} | " + " | ".join(
                f"{100 * pr[c]['msg_ok'] / pr[c]['tx']:.0f} / {100 * pr[c]['msg_comb'] / pr[c]['tx']:.0f}" for c in show) + " |")
        lines.append("")

lines += ["## The head alone", "",
          "Share of the transmissions, in percent, of which a head or end frame was decoded (one copy of",
          "the transmission): one of the three as today / that, or their soft bits added.", ""]
for name, fade, cns in channels:
    show = cns if fade == 0 else [c for c in cns if c <= 21]
    pr = {r["cn"]: r for r in pick(layouts[0][0], 40, 1, name)}
    lines += [f"| {name} | " + " | ".join(f"{c} dB" for c in show) + " |", "|---|" + "---|" * len(show),
              "| head decoded | " + " | ".join(
                  f"{100 * pr[c]['head_any'] / pr[c]['tx']:.0f} / {100 * pr[c]['head_comb'] / pr[c]['tx']:.0f}" for c in show) + " |", ""]
with open(os.path.join(root, "tools", "results", "text_sweep.md"), "w") as fh:
    fh.write("\n".join(lines))
print("\n".join(lines))
