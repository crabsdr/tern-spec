#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 Dirk Reich (DO1XX)

"""Throughput of the data link (SPEC.md §9.5) over C/N and in fading.

    tools/.venv/bin/python tools/link_sweep.py

Runs tools/tern_link: station A sends 10 000 random bytes to station B
through the channel model, three runs per point. Writes
tools/results/link_sweep.csv and tools/results/link_sweep.md: net bytes per
second from the first byte handed over to the last acknowledgement, and
whether every run delivered the file complete and unchanged.
"""
import csv, os, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
tool = os.path.join(root, "build", "tern_link")
data = os.path.join(tempfile.gettempdir(), "tern_link_10000.bin")
with open(data, "wb") as fh:
    fh.write(bytes((i * 197 + (i >> 5)) & 255 for i in range(10000)))

SEEDS = [1, 2, 3]
static = [("fast", 240), ("data", 240), ("fast", 80), ("data", 80)]
cns = [4, 5, 6, 7, 8, 9, 10, 12, 15, 20]
fades = [(2, 15), (2, 20), (2, 25), (20, 15), (20, 20), (20, 25)]

def run(job):
    fmt, pre, cn, fade, seed = job
    args = [tool, "--send", data, "--cn", str(cn), "--format", fmt, "--preamble", str(pre), "--seed", str(seed)]
    if fade:
        args += ["--fade", str(fade)]
    r = subprocess.run(args, capture_output=True, text=True)
    last = r.stdout.strip().splitlines()[-1] if r.stdout.strip() else ""
    rate = float(last.split(" bytes/s")[0].split()[-1]) if "bytes/s" in last else 0.0
    return dict(format=fmt, preamble=pre, cn=cn, fade=fade, seed=seed, complete=int(r.returncode == 0),
                bytes_per_s=rate if r.returncode == 0 else 0.0)

jobs = [(f, p, cn, 0, s) for f, p in static for cn in cns for s in SEEDS]
jobs += [(f, 240, cn, fd, s) for f in ("fast", "data") for fd, cn in fades for s in SEEDS]
with ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as pool:
    rows = list(pool.map(run, jobs))
with open(os.path.join(root, "tools", "results", "link_sweep.csv"), "w", newline="") as fh:
    w = csv.DictWriter(fh, fieldnames=list(rows[0].keys()))
    w.writeheader(); w.writerows(rows)

def cell(fmt, pre, cn, fade):
    rs = [r for r in rows if (r["format"], r["preamble"], r["cn"], r["fade"]) == (fmt, pre, cn, fade)]
    ok = sum(r["complete"] for r in rs)
    if ok == 0:
        return "no link"
    mean = sum(r["bytes_per_s"] for r in rs if r["complete"]) / ok
    return f"{mean:.0f}" + ("" if ok == len(rs) else f" ({ok} of {len(rs)} runs)")

names = {"fast": "DATA fast", "data": "DATA"}
lines = ["# Data link: net bytes per second", "",
         "`tools/link_sweep.py`: 10 000 bytes from one station to the other through the channel model of",
         "`tools/tern_sim`, segments of up to 32 frames, three runs per point. \"no link\": no run",
         "delivered the file.", "", "## Steady channel", "",
         "| C/N | " + " | ".join(f"{names[f]}, preamble {p} ms" for f, p in static) + " |",
         "|---|" + "---|" * len(static)]
for cn in cns:
    lines.append(f"| {cn} dB | " + " | ".join(cell(f, p, cn, 0) for f, p in static) + " |")
lines += ["", "## Rayleigh fading, preamble 240 ms", "", "| Doppler | mean C/N | DATA fast | DATA |", "|---|---|---|---|"]
for fd, cn in fades:
    lines.append(f"| {fd} Hz | {cn} dB | {cell('fast', 240, cn, fd)} | {cell('data', 240, cn, fd)} |")
text = "\n".join(lines) + "\n"
with open(os.path.join(root, "tools", "results", "link_sweep.md"), "w") as fh:
    fh.write(text)
print(text)
