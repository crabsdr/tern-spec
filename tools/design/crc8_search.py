#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 Dirk Reich (DO1XX)

"""Choose the CRC-8 for voice frames (SPEC.md §4.2).

The checksum covers the side channel byte and the codec payload of a voice
frame: 72 bits in Range, 288 in HD narrow, 408 in HD, so the protected words
are 80, 296 and 416 bits long. For every polynomial of degree 8 with a
constant term the script finds the Hamming distance at each length (the
weight of the lightest error pattern that goes unnoticed, searched up to
weight 4) and the number of such patterns. Ranking: distance at 80 bits,
then at 296, then at 416, then the fewest lightest patterns at 416, 296, 80.
Every CRC-8 also catches each error burst of up to 8 bits, which is what a
Viterbi decoder produces when it fails briefly. Deterministic.
"""
import itertools, sys

LENGTHS = [80, 296, 416]

def syndromes(poly, n):
    """x^i mod poly for i = 0..n-1 (poly without the x^8 term, 8 bits)."""
    out, s = [], 1
    for _ in range(n):
        out.append(s)
        s <<= 1
        if s & 0x100:
            s ^= 0x100 | poly
    return out

def lightest(poly, n):
    """(weight, count) of the lightest undetected error patterns up to weight 4, else (5, 0)."""
    s = syndromes(poly, n)
    seen = {}
    for v in s:
        seen[v] = seen.get(v, 0) + 1
    w2 = sum(c * (c - 1) // 2 for c in seen.values())
    if w2:
        return 2, w2
    index = {v: i for i, v in enumerate(s)}
    pairs = {}
    w3 = 0
    for i in range(n):
        for j in range(i + 1, n):
            v = s[i] ^ s[j]
            k = index.get(v)
            if k is not None and k > j:
                w3 += 1
            pairs[v] = pairs.get(v, 0) + 1
    if w3:
        return 3, w3
    w4 = sum(c * (c - 1) // 2 for c in pairs.values())
    return (4, w4) if w4 else (5, 0)

rows = []
for poly in range(1, 256, 2):
    res = [lightest(poly, n) for n in LENGTHS]
    key = (tuple(-r[0] for r in res), tuple(r[1] for r in reversed(res)))
    rows.append((key, poly, res))
rows.sort()
print("polynomial (x^8 + ...)  " + "  ".join(f"{n:3d} bits: distance, patterns" for n in LENGTHS))
for key, poly, res in rows[:8]:
    print(f"0x{poly:02X}                    " + "  ".join(f"{r[0]:>19d}, {r[1]:<8d}" for r in res))
best = rows[0][1]
print(f"\nchosen: 0x{best:02X} (x^8 + " + " + ".join(
    ("x^%d" % b if b > 1 else "x" if b == 1 else "1") for b in range(7, -1, -1) if best >> b & 1) + ")")
