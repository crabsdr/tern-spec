#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 Dirk Reich (DO1XX)

"""Find QPP interleaver parameters pi(i) = (f1*i + f2*i^2) mod n for the
Tern frame sizes. A valid pair gives a permutation; among those we prefer
the largest minimum spread: min over i<j of |i-j| + |pi(i)-pi(j)| (the
usual spread measure), checked for |i-j| <= 16, with f2 even and f1 odd."""
import sys
for n in ([int(a) for a in sys.argv[1:]] or (352, 736, 528, 1104)):
    best = None
    for f2 in range(2, n, 2):
        for f1 in range(1, n, 2):
            perm = [(f1 * i + f2 * i * i) % n for i in range(n)]
            if len(set(perm)) != n:
                continue
            spread = n
            for i in range(n):
                for d in range(1, 17):
                    j = i + d
                    if j >= n:
                        break
                    s = d + abs(perm[i] - perm[j])
                    if s < spread:
                        spread = s
                        if best and spread <= best[0]:
                            break
                if best and spread <= best[0]:
                    break
            if best is None or spread > best[0]:
                best = (spread, f1, f2)
    print(f"n={n}: f1={best[1]} f2={best[2]} min spread={best[0]}")
