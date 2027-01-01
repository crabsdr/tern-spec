#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 Dirk Reich (DO1XX)

"""Run tern_sim over C/N for every profile and plot FER curves.

    tools/.venv/bin/python tools/sim_sweep.py [--quick]

Writes tools/results/sim_sweep.csv and output/tern_fer.png, and prints the
C/N at 1 % and 10 % frame error rate per profile (linear interpolation on
log FER). C/N is measured in a noise bandwidth equal to the channel width
(12.5 kHz narrow, 25 kHz wide), see SPEC.md Annex B.
"""
import csv, math, subprocess, sys, os
import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sim = os.path.join(root, "build", "tern_sim")
quick = "--quick" in sys.argv
tx, frames = (40, 24) if quick else (250, 24)
cns = np.arange(1.0, 14.5, 0.5 if not quick else 1.0)
names = {0: "L12", 2: "O12", 6: "P12", 3: "Q12", 5: "Q25"}
profiles = list(names)
from concurrent.futures import ThreadPoolExecutor

def run(job):
    p, cn = job
    out = subprocess.run([sim, "--profile", str(p), "--cn", f"{cn:.1f}", "--tx", str(tx),
                          "--frames", str(frames), "--delay", "-1", "--seed", str(int(cn * 10 + p))],
                         capture_output=True, text=True, check=True).stdout.strip()
    f = out.split(",")
    return dict(profile=p, width=int(f[1]), cn=float(f[2]), heads=int(f[3]), heads_ok=int(f[4]),
                frames=int(f[5]), frames_ok=int(f[6]), FER=float(f[9]), BER=float(f[10]),
                noise_var=float(f[11]), quality=float(f[12]))

with ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as pool:
    rows = list(pool.map(run, [(p, cn) for p in profiles for cn in cns]))
for row in rows:
    print(f"{names[row['profile']]:9s} C/N {row['cn']:5.1f} dB  FER {row['FER']:.4f}  heads {row['heads_ok']}/{row['heads']}  nv {row['noise_var']:.3f}", flush=True)

os.makedirs(os.path.join(root, "tools", "results"), exist_ok=True)
with open(os.path.join(root, "tools", "results", "sim_sweep.csv"), "w", newline="") as fh:
    w = csv.DictWriter(fh, fieldnames=list(rows[0].keys()))
    w.writeheader(); w.writerows(rows)

def threshold(prows, target):
    pts = sorted((r["cn"], max(r["FER"], 1.0 / (tx * frames * 10))) for r in prows)
    # the first crossing from above, read from the high side: curves are not monotonic in noise
    last = max((i for i, (c, f) in enumerate(pts) if f >= target), default=None)
    if last is None or last + 1 >= len(pts):
        return None
    pts = pts[last:last + 2]
    for (c0, f0), (c1, f1) in zip(pts, pts[1:]):
        if f0 >= target > f1:
            l0, l1, lt = math.log10(f0), math.log10(f1), math.log10(target)
            return c0 + (c1 - c0) * (l0 - lt) / (l0 - l1)
    return None

fig, ax = plt.subplots(figsize=(8, 5))
summary = []
for p in profiles:
    pr = [r for r in rows if r["profile"] == p]
    x = [r["cn"] for r in pr]; y = [max(r["FER"], 1e-3) for r in pr]
    ax.semilogy(x, y, marker="o", label=f"{names[p]} ({'25' if pr[0]['width'] else '12.5'} kHz)")
    t1, t10 = threshold(pr, 0.01), threshold(pr, 0.10)
    heads = [r for r in pr if r["heads"]]
    summary.append((names[p], t1, t10))
ax.axhline(0.01, color="grey", ls="--", lw=0.8)
ax.set_xlabel("C/N in the channel bandwidth (dB)"); ax.set_ylabel("frame error rate")
ax.set_title("Tern voice profiles, FM discriminator channel, AWGN")
ax.grid(True, which="both", alpha=0.3); ax.legend()
os.makedirs(os.path.join(root, "output"), exist_ok=True)
fig.tight_layout(); fig.savefig(os.path.join(root, "output", "tern_fer.png"), dpi=130)

# head frames: narrow, same for all profiles -> pool
hp = {}
for r in rows:
    if r["width"] == 0 or True:
        hp.setdefault(r["cn"], [0, 0]); hp[r["cn"]][0] += r["heads"]; hp[r["cn"]][1] += r["heads_ok"]
print("\nProfile   C/N@1%FER  C/N@10%FER")
for n, t1, t10 in summary:
    print(f"{n:9s} {t1 if t1 is None else round(t1, 1)!s:>9}  {t10 if t10 is None else round(t10, 1)!s:>9}")
print("\nHead frames (single head, narrow): C/N -> decoded fraction")
for cn in sorted(hp):
    h, ok = hp[cn]
    if h:
        print(f"  {cn:5.1f} dB: {ok}/{h} = {ok / h:.3f}")
