#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 Dirk Reich (DO1XX)

"""Search 16-symbol sync words for Tern (SPEC.md §3.2).

Sync symbols are outer symbols only (+3/-3), so a sync word is a 16-bit
pattern (1 = +3, 0 = -3). Requirements:
  - balanced (eight 1s), so the word has zero mean (DC estimate)
  - Hamming distance >= DMIN to every other chosen word and to every
    inverted word (the C62 receive path may invert), and to the preamble
    (1010... / 0101...)
  - aperiodic autocorrelation sidelobes (over +-1 values) <= AMAX
  - low cross-correlation between words
Prints the chosen set as hex. Deterministic.
"""
import itertools, sys

N = 16
DMIN = 6
AMAX = 4
PRE = [0xAAAA, 0x5555]

def bits(w):
    return [(w >> (N - 1 - i)) & 1 for i in range(N)]

def pm(w):
    return [1 if b else -1 for b in bits(w)]

def hd(a, b):
    return bin(a ^ b).count("1")

def acorr_max(w):
    s = pm(w)
    m = 0
    for k in range(1, N):
        c = sum(s[i] * s[i + k] for i in range(N - k))
        m = max(m, abs(c))
    return m

def xcorr_max(a, b):
    sa, sb = pm(a), pm(b)
    m = 0
    for k in range(-(N - 1), N):
        c = 0
        for i in range(N):
            j = i + k
            if 0 <= j < N:
                c += sa[i] * sb[j]
        m = max(m, abs(c))
    return m

cands = []
for w in range(1 << N):
    if bin(w).count("1") != N // 2:
        continue
    if w & 0x8000 == 0:      # canonical: start with 1 (inverse covered by rules)
        continue
    if min(hd(w, p) for p in PRE) < DMIN or min(hd(w ^ 0xFFFF, p) for p in PRE) < DMIN:
        continue
    a = acorr_max(w)
    if a > AMAX:
        continue
    cands.append((a, w))
cands.sort()
print(f"{len(cands)} candidates with autocorrelation sidelobe <= {AMAX}", file=sys.stderr)

# SPEC 0.4 needs eight words (one VOICE word per profile, a second DATA
# word). The first four are the words of 0.2 and stay, so that the receiver
# rules measured on the air keep their meaning. With sidelobes <= 3 at most
# seven words keep the distances; the search takes the best three of those
# and adds one word with a sidelobe of 4, each time the set with the
# smallest sum of sidelobes and cross-correlations.
KEEP = [0x88F9, 0x894F, 0x93D4, 0xA19D]
SIDE = 3
XMAX = 8
WANT = 7

def ok(w, chosen):
    for c in chosen:
        if hd(w, c) < DMIN or hd(w, c ^ 0xFFFF) < DMIN:
            return False
        if xcorr_max(w, c) > XMAX:
            return False
    return True

pool = [w for a, w in cands if a <= SIDE and w not in KEEP and ok(w, KEEP)]
print(f"{len(pool)} words fit the kept four (sidelobe <= {SIDE}, cross-correlation <= {XMAX})",
      file=sys.stderr)
assert all(acorr_max(w) <= SIDE for w in KEEP) and all(ok(w, [k for k in KEEP if k != w]) for w in KEEP)

def score(ws):
    return sum(acorr_max(w) for w in ws) + sum(xcorr_max(x, y) for x, y in itertools.combinations(ws, 2))

best = None
for extra in itertools.combinations(pool, WANT - len(KEEP)):
    if all(ok(x, [y]) for x, y in itertools.combinations(extra, 2)):
        ws = KEEP + list(extra)
        sc = score(ws)
        if best is None or sc < best[0]:
            best = (sc, ws)
if best is None:
    sys.exit(f"no set of {WANT} words")
chosen = best[1]
# the eighth word: sidelobe 4 allowed
last = None
for a, w in cands:
    if w not in chosen and ok(w, chosen):
        sc = score(chosen + [w])
        if last is None or sc < last[0]:
            last = (sc, w)
if last is None:
    sys.exit("no eighth word")
chosen = chosen + [last[1]]

# The ninth word (SPEC 0.6, DATA long): again a sidelobe of 4 is allowed.
# Of the words that keep the distances, those that contain an M17 sync word
# exactly are left out (M17 words are 8 outer symbols, a receiver hunts both
# sets, SPEC 6.1); the best of the rest by the same score.
M17 = [0x55F7, 0xDF55, 0xFF5D, 0x75FF, 0x555D]

def m17_signs(word16):
    out = 0
    for k in range(8):
        out = (out << 1) | (1 if (word16 >> (14 - 2 * k)) & 3 == 1 else 0)
    return out

def m17_distance(w):
    best = 9
    for m in M17:
        s = m17_signs(m)
        for pat in (s, s ^ 0xFF):
            for off in range(9):
                best = min(best, hd((w >> (8 - off)) & 0xFF, pat))
    return best

ninth = None
for a, w in cands:
    if w not in chosen and ok(w, chosen) and m17_distance(w) >= 1:
        sc = score(chosen + [w])
        if ninth is None or sc < ninth[0]:
            ninth = (sc, w)
if ninth is None:
    sys.exit("no ninth word")
chosen = chosen + [ninth[1]]

# The tenth word (SPEC.md §3.2): the VOICE word of the
# eight-level narrow profile (Q12), chosen as the ninth was.
tenth = None
for a, w in cands:
    if w not in chosen and ok(w, chosen) and m17_distance(w) >= 1:
        sc = score(chosen + [w])
        if tenth is None or sc < tenth[0]:
            tenth = (sc, w)
if tenth is None:
    sys.exit("no tenth word")
chosen = chosen + [tenth[1]]

# The eleventh word: the VOICE word of the eight-level wide profile (Q25).
eleventh = None
for a, w in cands:
    if w not in chosen and ok(w, chosen) and m17_distance(w) >= 1:
        sc = score(chosen + [w])
        if eleventh is None or sc < eleventh[0]:
            eleventh = (sc, w)
if eleventh is None:
    sys.exit("no eleventh word")
chosen = chosen + [eleventh[1]]

# The twelfth word: the VOICE word of the profile P12 (eight levels, narrow).
# Eleven words are all that keep the distances with a cross-correlation of 8
# or less and a sidelobe of 4 or less. The twelfth keeps the Hamming
# distances and may have a cross-correlation of 9 with the others.
XMAX12 = 9

def ok12(w, chosen):
    return all(hd(w, c) >= DMIN and hd(w, c ^ 0xFFFF) >= DMIN and xcorr_max(w, c) <= XMAX12 for c in chosen)

twelfth = None
for a, w in cands:
    if w not in chosen and ok12(w, chosen) and m17_distance(w) >= 1:
        sc = score(chosen + [w])
        if twelfth is None or sc < twelfth[0]:
            twelfth = (sc, w)
if twelfth is None:
    sys.exit("no twelfth word")
chosen = chosen + [twelfth[1]]
names = ["HEAD", "VOICE Range", "DATA", "END", "VOICE HD narrow", "VOICE HD", "VOICE Voice", "DATA fast",
         "DATA long", "VOICE Q12", "VOICE Q25", "VOICE P12"]
for n, w in zip(names, chosen):
    print(f"{n:16s} 0x{w:04X} {''.join(map(str, bits(w)))} acorr {acorr_max(w)}")
print("min pairwise distance (incl. inversions):",
      min(min(hd(x, y), hd(x, y ^ 0xFFFF)) for x, y in itertools.combinations(chosen, 2)))
print("min distance to preamble:", min(min(hd(w, p), hd(w ^ 0xFFFF, p)) for w in chosen for p in PRE))
print("max cross-correlation:", max(xcorr_max(x, y) for x, y in itertools.combinations(chosen, 2)))
