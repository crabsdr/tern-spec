#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 Dirk Reich (DO1XX)

"""Hunting on every sample against hunting on every second one (tern_demod_hunt_step).

    tools/.venv/bin/python tools/hunt_step.py [transmissions] [more options for tern_sim]

For every profile and C/N: heads found (the acquisition, where the hunt matters) and the frame
error rate, with step 1 and step 2, same seeds. tools/results/hunt_step.md has a run.
"""
import os, subprocess, sys, concurrent.futures as cf
sim=os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "build", "tern_sim")
names={0:"L12",1:"C12",2:"O12",4:"O25"}
tx,frames=int(sys.argv[1]) if len(sys.argv)>1 else 400,24
extra=sys.argv[2:] 
def run(job):
    p,cn,h=job
    out=subprocess.run([sim,"--profile",str(p),"--cn",f"{cn:.1f}","--tx",str(tx),"--frames",str(frames),"--delay","-1","--seed",str(int(cn*10+p)),"--hunt",str(h)]+extra,capture_output=True,text=True,check=True).stdout.strip().split(",")
    return (p,cn,h,int(out[3]),int(out[4]),int(out[5]),int(out[6]),float(out[9]))
jobs=[(p,cn,h) for p in names for cn in [2,3,4,5,6,7,8,10,12,14] for h in (1,2)]
with cf.ThreadPoolExecutor(12) as ex: rows=list(ex.map(run,jobs))
res={(p,cn,h):r for (p,cn,h,*_),r in zip(jobs,rows)}
print("profile C/N   heads, step 1 and 2   FER, step 1 and 2")
for p in names:
    for cn in [2,3,4,5,6,7,8,10,12,14]:
        a=res[(p,cn,1)]; b=res[(p,cn,2)]
        print(f"{names[p]:5s} {cn:5.1f}  {a[4]:4d}/{a[3]:<4d} {b[4]:4d}/{b[3]:<4d}  {a[7]:.4f}   {b[7]:.4f}")
