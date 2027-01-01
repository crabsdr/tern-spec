#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 Dirk Reich (DO1XX)

"""Distance between the sync words of Tern and of M17 (SPEC.md §6.1).

Both modes share the physical layer and send sync words of outer symbols
only, so a sync word is a sign pattern: 16 symbols in Tern (§3.2), 8 symbols
in M17 (a 16-bit word whose dibits are 01 = +3 or 11 = -3). A receiver that
hunts both sets must not take one for the other. This prints, for every
M17 word and both polarities, the smallest Hamming distance to any window
of 8 consecutive symbols inside a Tern sync word, and the Tern words that
contain an M17 word exactly. Deterministic.
"""
TERN = {"HEAD": 0x88F9, "VOICE L12": 0x894F, "DATA": 0x93D4, "END": 0xA19D,
        "VOICE O12": 0xC68B, "VOICE O25": 0xDA8C, "VOICE C12": 0xF4C8, "DATA fast": 0x87B2,
        "DATA long": 0xF8A1}
M17 = {"LSF": 0x55F7, "BERT": 0xDF55, "STREAM": 0xFF5D, "PACKET": 0x75FF, "EOT": 0x555D}


def signs(word16):
    """M17 word of 8 dibits -> 8 sign bits (1 = +3)."""
    out = 0
    for k in range(8):
        dibit = (word16 >> (14 - 2 * k)) & 3
        assert dibit in (1, 3), "sync symbols are outer symbols"
        out = (out << 1) | (1 if dibit == 1 else 0)
    return out


def hd(a, b):
    return bin(a ^ b).count("1")


worst = 8
for mname, m in M17.items():
    s = signs(m)
    for pol, pat in (("", s), (" inverted", s ^ 0xFF)):
        best, where = 9, []
        for tname, t in TERN.items():
            for off in range(9):
                d = hd((t >> (8 - off)) & 0xFF, pat)
                if d < best:
                    best, where = d, [(tname, off)]
                elif d == best:
                    where.append((tname, off))
        worst = min(worst, best)
        print(f"M17 {mname}{pol}: signs {pat:08b}, smallest distance {best} "
              f"in {', '.join(f'{n} at symbol {o}' for n, o in where[:4])}")
print("smallest distance over all:", worst)
