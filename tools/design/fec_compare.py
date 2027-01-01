#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 Dirk Reich (DO1XX)

"""FEC comparison for the Tern narrow frame (SPEC.md section 4).

Decides the channel code for the 352-bit narrow payload by Monte Carlo
simulation. Every candidate is run at the same information size, so the
comparison is fair at equal spectral efficiency:

  k = 168  Voice frame (profile 1, Codec2 3200 + side channel + tail)
  k =  96  Range frame (profile 0, Codec2 1600 + side channel + tail)
           (the spec's 104 info bits include the 8 tail bits; the tail is
           added by the encoder here, so k counts information only)

Channel model
  BPSK over AWGN, bit 0 -> +1, bit 1 -> -1, Es = 1, noise variance
  sigma^2 = 1 / (2 Es/N0). Es/N0 is the SNR per coded channel bit.
  The receiver forms LLR = 2 y / sigma^2 (positive = bit 0) and quantises
  it to int8 the way the radio does: the scale is chosen so that |LLR|
  saturates at 127 where |y| = 3 sigma, i.e. q = clip(round(y * 127 /
  (3 sigma)), -127, 127). Viterbi (integer correlation metric) and
  normalised min-sum are both invariant to the LLR scale, so only the
  saturation and the rounding step matter. Interleaver and whitening of
  the spec are not simulated: on a memoryless AWGN channel they change
  nothing. Candidate "A_float" repeats A with unquantised LLRs to measure
  the quantisation loss.

Rate matching (SPEC.md section 4 step 3)
  N mother-coded bits, n = 352 frame bits. If N > n, D = N - n bits are
  punctured: coded bit i (from 0) is dropped when
  floor((i+1) D / N) != floor(i D / N). If N < n the first n - N coded bits
  are repeated at the end and the receiver adds their soft values (int16).
  Convolutional codes get K - 1 zero tail bits after the k information bits.

Candidates
  A  conv. K=5  rate 1/2, generators 0x19, 0x17 (M17, Tern v1)       k + 4 tail
  B  conv. K=7  rate 1/2, generators 0133, 0171 (octal)              k + 6 tail
  C  conv. K=9  rate 1/3, generators 0557, 0663, 0711, punctured     k + 8 tail
  D  conv. K=9  rate 1/2, generators 0561, 0753                       k + 8 tail
  E  LDPC n=352 k=168, column weight 3, PEG construction, min-sum
  F  LDPC n=352 k=96,  same construction (Range comparison only)
  All convolutional decoders are soft-input Viterbi with the int8 LLRs,
  traceback over the whole frame, terminated in state 0. The LDPC codes are
  built with the progressive edge growth algorithm (deterministic seed),
  encoded through a systematic generator from Gaussian elimination over
  GF(2) and decoded with normalised min-sum (factor 0.8), 30 iterations,
  early stop when the syndrome is zero.

Sweep: Es/N0 from -6.0 to 8.0 dB in 0.5 dB steps (the Range frame with k = 96
is already below 10 % FER at -2 dB, so the sweep starts lower than the
original -2 dB); a point stops after 200 frame errors or 20000 frames.
Points are independent and run in parallel processes; every point has its
own seed derived from (candidate, k, Es/N0), so the result does not depend
on the scheduling.

Decoder cost per frame (rough operation count, reported in the table):
  Viterbi:  states * trellis steps * 2 branch metrics + traceback steps
  LDPC:     edges * iterations * 4 (worst case 30 iterations, plus the
            mean number of iterations actually used at the 1 % FER point)

Outputs
  tools/design/results/fec_compare.csv  candidate,k,EsN0_dB,frames,frame_errors,FER,BER
  output/fec_compare.png               FER vs Es/N0, log y, one line per candidate
  stdout                                summary table (Es/N0 at 10 % and 1 % FER)

Usage: tools/.venv/bin/python tools/design/fec_compare.py [--quick] [--jobs N] [--plot-only]
"""
import argparse
import csv
import os
import sys
import time

os.environ.setdefault("OMP_NUM_THREADS", "1")
os.environ.setdefault("OPENBLAS_NUM_THREADS", "1")
os.environ.setdefault("VECLIB_MAXIMUM_THREADS", "1")

import numpy as np  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
RESULTS_DIR = os.path.join(ROOT, "tools", "design", "results")
PLOT_PATH = os.path.join(ROOT, "output", "fec_compare.png")
CSV_PATH = os.path.join(RESULTS_DIR, "fec_compare.csv")

N_FRAME = 352
ESN0_DB = [x / 2.0 for x in range(-12, 17)]  # -6.0 .. 8.0 in 0.5 dB steps
MAX_FRAMES = 20000
MAX_FRAME_ERRORS = 200
BATCH = 1000
BASE_SEED = 20261109
LDPC_ITERS = 30
LDPC_ALPHA = 0.8
LDPC_SEED = 1

# candidate name -> (kind, parameters)
CANDIDATES = {
    "A": ("conv", dict(K=5, gens=(0x19, 0x17))),
    "A_float": ("conv", dict(K=5, gens=(0x19, 0x17), quantise=False)),
    "B": ("conv", dict(K=7, gens=(0o133, 0o171))),
    "C": ("conv", dict(K=9, gens=(0o557, 0o663, 0o711))),
    "D": ("conv", dict(K=9, gens=(0o561, 0o753))),
    "E": ("ldpc", dict(k=168)),
    "F": ("ldpc", dict(k=96)),
}
# which (candidate, k) pairs are run
RUNS = [
    ("A", 168), ("A_float", 168), ("B", 168), ("C", 168), ("D", 168), ("E", 168),
    ("A", 96), ("B", 96), ("C", 96), ("D", 96), ("F", 96),
]


# --------------------------------------------------------------------------
# helpers
# --------------------------------------------------------------------------
def parity(x):
    """Bitwise parity of every element of an integer array."""
    x = np.asarray(x, dtype=np.int64)
    p = np.zeros_like(x)
    while np.any(x):
        p ^= x & 1
        x >>= 1
    return p.astype(np.uint8)


def rate_match(N, n):
    """Return ('punct', keep_indices) or ('repeat', count) for N mother bits."""
    if N > n:
        D = N - n
        i = np.arange(N, dtype=np.int64)
        drop = ((i + 1) * D) // N != (i * D) // N
        keep = np.flatnonzero(~drop)
        assert keep.size == n, (keep.size, n)
        return ("punct", keep)
    return ("repeat", n - N)


def tx_rate_match(coded, rm):
    """Apply rate matching to a batch of mother codewords (B, N)."""
    kind, arg = rm
    if kind == "punct":
        return coded[:, arg]
    if arg == 0:
        return coded
    return np.concatenate([coded, coded[:, :arg]], axis=1)


def rx_rate_match(soft, rm, N):
    """Undo rate matching on int8 soft bits (B, n) -> int16 mother soft (B, N)."""
    kind, arg = rm
    B = soft.shape[0]
    if kind == "punct":
        out = np.zeros((B, N), dtype=np.int16)
        out[:, arg] = soft
        return out
    out = soft[:, :N].astype(np.int16)
    if arg:
        out[:, :arg] += soft[:, N:]
    return out


def quantise_llr(y, sigma):
    """int8 soft bits: |LLR| saturates at 127 where |y| = 3 sigma."""
    q = np.rint(y * (127.0 / (3.0 * sigma)))
    return np.clip(q, -127, 127).astype(np.int8)


# --------------------------------------------------------------------------
# convolutional code with soft Viterbi
# --------------------------------------------------------------------------
class ConvCode:
    """Feed-forward convolutional code, rate 1/len(gens), constraint length K.

    Register r = (state << 1) | u with the newest input bit at bit 0; output j
    is the parity of r & gens[j]; the next state drops the oldest bit.
    """

    def __init__(self, K, gens, k, quantise=True):
        self.K, self.gens, self.k = K, tuple(gens), k
        self.rate = len(gens)
        self.quantise = quantise
        self.L = k + K - 1                     # trellis steps incl. tail
        self.N = self.L * self.rate            # mother coded bits
        S = 1 << (K - 1)
        self.S = S
        s = np.arange(S)[:, None]
        u = np.arange(2)[None, :]
        r = (s << 1) | u
        self.next_state = (r & (S - 1)).astype(np.int64)                # (S, 2)
        bits = np.stack([parity(r & g) for g in self.gens], axis=-1)    # (S, 2, rate)
        self.out_bits = bits
        label = np.zeros((S, 2), dtype=np.int64)
        for j in range(self.rate):
            label |= bits[:, :, j].astype(np.int64) << j
        ns = np.arange(S)[:, None]
        d = np.arange(2)[None, :]
        self.prev = (ns >> 1) | (d << (K - 2))                           # (S, 2)
        prev_in = np.broadcast_to(ns & 1, (S, 2))
        self.prev_label = label[self.prev, prev_in]                      # (S, 2)
        # label -> +-1 pattern of the coded bits (bit 0 -> +1)
        lab = np.arange(1 << self.rate)
        self.signs = np.stack([1 - 2 * ((lab >> j) & 1) for j in range(self.rate)],
                              axis=1).astype(np.int32)                   # (2^rate, rate)
        self.rm = rate_match(self.N, N_FRAME)
        self.cost = S * self.L * 2 + self.L

    def encode(self, info):
        """info (B, k) uint8 -> frame bits (B, 352) uint8."""
        B = info.shape[0]
        bits = np.zeros((B, self.L), dtype=np.uint8)
        bits[:, :self.k] = info
        coded = np.zeros((B, self.L, self.rate), dtype=np.uint8)
        state = np.zeros(B, dtype=np.int64)
        for t in range(self.L):
            u = bits[:, t]
            coded[:, t, :] = self.out_bits[state, u]
            state = self.next_state[state, u]
        assert not state.any()
        return tx_rate_match(coded.reshape(B, self.N), self.rm)

    def decode(self, soft):
        """soft (B, 352) int8 or float -> info bits (B, k) uint8."""
        B = soft.shape[0]
        if self.quantise:
            mother = rx_rate_match(soft, self.rm, self.N).astype(np.int32)
        else:
            mother = rx_rate_match_float(soft, self.rm, self.N)
        llr = mother.reshape(B, self.L, self.rate)
        # metric of every branch label at every step: (B, L, 2^rate)
        lm = llr @ self.signs.T
        if self.quantise:
            pm = np.full((B, self.S), -(1 << 30), dtype=np.int32)
        else:
            pm = np.full((B, self.S), -1e30, dtype=np.float64)
        pm[:, 0] = 0
        p0, p1 = self.prev[:, 0], self.prev[:, 1]
        l0, l1 = self.prev_label[:, 0], self.prev_label[:, 1]
        dec = np.empty((self.L, B, self.S), dtype=bool)
        for t in range(self.L):
            lt = lm[:, t, :]
            c0 = pm[:, p0] + lt[:, l0]
            c1 = pm[:, p1] + lt[:, l1]
            d = c1 > c0
            dec[t] = d
            pm = np.where(d, c1, c0)
        # traceback from the zero state (tail terminated)
        ar = np.arange(B)
        state = np.zeros(B, dtype=np.int64)
        bits = np.empty((B, self.L), dtype=np.uint8)
        for t in range(self.L - 1, -1, -1):
            bits[:, t] = state & 1
            d = dec[t][ar, state]
            state = self.prev[state, d.astype(np.int64)]
        return bits[:, :self.k]


def rx_rate_match_float(soft, rm, N):
    kind, arg = rm
    B = soft.shape[0]
    if kind == "punct":
        out = np.zeros((B, N), dtype=np.float64)
        out[:, arg] = soft
        return out
    out = soft[:, :N].astype(np.float64)
    if arg:
        out[:, :arg] += soft[:, N:]
    return out


# --------------------------------------------------------------------------
# LDPC: PEG construction, GF(2) elimination, normalised min-sum
# --------------------------------------------------------------------------
def peg(n, m, dv, rng):
    """Progressive edge growth (Hu, Eleftheriou, Arnold 2005) for a regular
    column weight dv. Returns the variable adjacency list (n lists of checks).
    Candidate checks are the lowest-degree ones among those that maximise the
    local girth; ties are broken with the seeded rng."""
    var_adj = [[] for _ in range(n)]
    chk_adj = [[] for _ in range(m)]
    deg = np.zeros(m, dtype=np.int64)
    for j in range(n):
        for e in range(dv):
            if e == 0:
                cands = np.flatnonzero(deg == deg.min())
            else:
                reached = set()
                cur_vars = {j}
                seen_vars = {j}
                while True:
                    new_reached = set(reached)
                    for v in cur_vars:
                        new_reached.update(var_adj[v])
                    if len(new_reached) == m:
                        cands = [c for c in range(m) if c not in reached]
                        break
                    if len(new_reached) == len(reached):
                        cands = [c for c in range(m) if c not in new_reached]
                        break
                    nxt = set()
                    for c in new_reached - reached:
                        nxt.update(chk_adj[c])
                    cur_vars = nxt - seen_vars
                    seen_vars |= nxt
                    reached = new_reached
                cands = np.asarray(cands)
                cands = cands[deg[cands] == deg[cands].min()]
            c = int(rng.choice(cands))
            var_adj[j].append(c)
            chk_adj[c].append(j)
            deg[c] += 1
    return var_adj


def gf2_rref(H):
    """Reduced row echelon form over GF(2). Returns (R, pivot_cols)."""
    R = H.copy().astype(np.uint8)
    m, n = R.shape
    pivots = []
    row = 0
    for col in range(n):
        if row >= m:
            break
        rows = np.flatnonzero(R[row:, col]) + row
        if rows.size == 0:
            continue
        piv = rows[0]
        if piv != row:
            R[[row, piv]] = R[[piv, row]]
        others = np.flatnonzero(R[:, col])
        others = others[others != row]
        R[others] ^= R[row]
        pivots.append(col)
        row += 1
    return R[:row], pivots


class LdpcCode:
    def __init__(self, n, k, dv=3, seed=LDPC_SEED, iters=LDPC_ITERS, alpha=LDPC_ALPHA):
        self.n, self.k, self.dv = n, k, dv
        self.iters, self.alpha = iters, alpha
        m = n - k
        self.m = m
        self.notes = []
        rng = np.random.default_rng([BASE_SEED, seed, n, k])
        var_adj = peg(n, m, dv, rng)
        H = np.zeros((m, n), dtype=np.uint8)
        for j, cs in enumerate(var_adj):
            H[cs, j] = 1
        self.H = H
        R, piv = gf2_rref(H)
        self.rank = len(piv)
        if self.rank < m:
            self.notes.append(f"H is rank deficient: rank {self.rank} of {m} rows; "
                              f"the code has {n - self.rank} dimensions, the extra "
                              f"{n - self.rank - k} information positions are fixed to 0.")
        piv = np.asarray(piv)
        free = np.setdiff1d(np.arange(n), piv)
        # systematic encoder: c[free] = u (first k free positions carry the data,
        # the remaining free positions, if any, are 0), c[piv] = R[:, free] u
        self.info_pos = free[:k]
        self.fixed_pos = free[k:]
        self.par_pos = piv
        self.P = R[:, free[:k]].astype(np.int32)        # (rank, k)
        # edge layout: variable-major, edge e = dv*j + i
        self.E = n * dv
        chk_of_edge = np.asarray(var_adj).reshape(-1)
        chk_edges = [[] for _ in range(m)]
        for e, c in enumerate(chk_of_edge):
            chk_edges[c].append(e)
        self.dc_max = max(len(x) for x in chk_edges)
        self.dc = np.array([len(x) for x in chk_edges])
        idx = np.full((m, self.dc_max), self.E, dtype=np.int64)  # sentinel edge E
        for c, es in enumerate(chk_edges):
            idx[c, :len(es)] = es
        self.chk_edge_idx = idx
        self.chk_mask = idx < self.E
        var_of_edge = np.repeat(np.arange(n), dv)
        self.chk_var_idx = np.where(self.chk_mask, var_of_edge[np.minimum(idx, self.E - 1)], n)
        self.girth = self._girth(var_adj, chk_edges)
        self.cost = self.E * iters * 4
        self.rm = None

    @staticmethod
    def _girth(var_adj, chk_edges):
        """Girth of the Tanner graph by BFS from every variable node."""
        n = len(var_adj)
        m = len(chk_edges)
        dv = len(var_adj[0])
        chk_vars = [[e // dv for e in es] for es in chk_edges]
        best = 10 ** 9
        for s in range(n):
            # node ids: variables 0..n-1, checks n..n+m-1
            dist = {s: 0}
            parent = {s: -1}
            frontier = [s]
            while frontier and best > 2 * dist[frontier[0]]:
                nxt = []
                for u in frontier:
                    nb = [n + c for c in var_adj[u]] if u < n else chk_vars[u - n]
                    for v in nb:
                        if v == parent[u]:
                            continue
                        if v in dist:
                            best = min(best, dist[u] + dist[v] + 1)
                        else:
                            dist[v] = dist[u] + 1
                            parent[v] = u
                            nxt.append(v)
                frontier = nxt
        return best

    def encode(self, info):
        B = info.shape[0]
        c = np.zeros((B, self.n), dtype=np.uint8)
        c[:, self.info_pos] = info
        par = (info.astype(np.int32) @ self.P.T) & 1
        c[:, self.par_pos] = par.astype(np.uint8)
        return c

    def syndrome_ok(self, hard):
        hard_ext = np.concatenate([hard, np.zeros((hard.shape[0], 1), dtype=hard.dtype)], axis=1)
        s = hard_ext[:, self.chk_var_idx].sum(axis=2) & 1
        return ~s.any(axis=1)

    def decode(self, soft, return_iters=False):
        """Normalised min-sum, LLR positive = bit 0. soft (B, n) int8/float."""
        B = soft.shape[0]
        L_all = soft.astype(np.float32)
        E, dv, n = self.E, self.dv, self.n
        hard_out = np.zeros((B, n), dtype=np.uint8)
        iters_used = np.full(B, self.iters, dtype=np.int64)
        active = np.arange(B)
        L = L_all
        c2v = np.zeros((B, E), dtype=np.float32)
        idx = self.chk_edge_idx
        mask = self.chk_mask
        pos = np.arange(self.dc_max)[None, None, :]
        for it in range(self.iters):
            nb = L.shape[0]
            c2v3 = c2v.reshape(nb, n, dv)
            tot = L + c2v3.sum(axis=2)
            v2c = (tot[:, :, None] - c2v3).reshape(nb, E)
            v2c_ext = np.concatenate([v2c, np.full((nb, 1), 1e30, dtype=np.float32)], axis=1)
            M = v2c_ext[:, idx]                               # (nb, m, dc_max)
            sgn = np.where(M < 0, -1.0, 1.0).astype(np.float32)
            mag = np.abs(M)
            sgn_prod = np.prod(sgn, axis=2)
            i1 = np.argmin(mag, axis=2)
            min1 = np.take_along_axis(mag, i1[:, :, None], axis=2)
            mag2 = np.where(pos == i1[:, :, None], np.float32(1e30), mag)
            min2 = mag2.min(axis=2, keepdims=True)
            out_mag = np.where(pos == i1[:, :, None], min2, min1)
            new = self.alpha * sgn_prod[:, :, None] * sgn * out_mag
            c2v = np.empty((nb, E), dtype=np.float32)
            c2v[:, idx[mask]] = new[:, mask]
            tot = L + c2v.reshape(nb, n, dv).sum(axis=2)
            hard = (tot < 0).astype(np.uint8)
            ok = self.syndrome_ok(hard)
            if ok.any():
                hard_out[active[ok]] = hard[ok]
                iters_used[active[ok]] = it + 1
                keep = ~ok
                active = active[keep]
                if active.size == 0:
                    break
                L = L[keep]
                c2v = c2v[keep]
                hard = hard[keep]
        if active.size:
            hard_out[active] = hard
        info = hard_out[:, self.info_pos]
        if return_iters:
            return info, iters_used
        return info


# --------------------------------------------------------------------------
# simulation
# --------------------------------------------------------------------------
_CACHE = {}


def build(name, k):
    key = (name, k)
    if key not in _CACHE:
        kind, par = CANDIDATES[name]
        if kind == "conv":
            _CACHE[key] = ConvCode(par["K"], par["gens"], k, par.get("quantise", True))
        else:
            assert par["k"] == k
            _CACHE[key] = LdpcCode(N_FRAME, k)
    return _CACHE[key]


def run_point(args):
    name, k, snr_idx, max_frames, max_errors, batch = args
    esn0 = ESN0_DB[snr_idx]
    code = build(name, k)
    kind, par = CANDIDATES[name]
    quantise = par.get("quantise", True)
    rng = np.random.default_rng([BASE_SEED, list(CANDIDATES).index(name), k, snr_idx])
    sigma = np.sqrt(1.0 / (2.0 * 10 ** (esn0 / 10.0)))
    frames = ferr = berr = 0
    iters_sum = 0
    t0 = time.time()
    while frames < max_frames and ferr < max_errors:
        info = rng.integers(0, 2, size=(batch, k), dtype=np.uint8)
        tx = code.encode(info)
        y = (1.0 - 2.0 * tx) + sigma * rng.standard_normal(tx.shape)
        if quantise:
            soft = quantise_llr(y, sigma)
        else:
            soft = 2.0 * y / sigma ** 2
        if kind == "ldpc":
            dec, it = code.decode(soft, return_iters=True)
            iters_sum += int(it.sum())
        else:
            dec = code.decode(soft)
        errs = (dec != info).sum(axis=1)
        ferr += int((errs > 0).sum())
        berr += int(errs.sum())
        frames += batch
    return dict(candidate=name, k=k, EsN0_dB=esn0, frames=frames, frame_errors=ferr,
                FER=ferr / frames, BER=berr / (frames * k),
                mean_iters=(iters_sum / frames if kind == "ldpc" else float("nan")),
                seconds=time.time() - t0)


def interp_esn0(points, target):
    """Es/N0 where FER crosses target, linear in log10(FER). None if never."""
    pts = sorted(points, key=lambda p: p["EsN0_dB"])
    xs = [p["EsN0_dB"] for p in pts]
    fs = [max(p["FER"], 0.5 / p["frames"]) for p in pts]
    for i in range(1, len(xs)):
        if fs[i - 1] > target >= fs[i]:
            la, lb, lt = np.log10(fs[i - 1]), np.log10(fs[i]), np.log10(target)
            return xs[i - 1] + (xs[i] - xs[i - 1]) * (la - lt) / (la - lb)
    if fs and fs[0] <= target:
        return xs[0]
    return None


def self_test():
    """Encoder/decoder round trip without noise for every candidate."""
    rng = np.random.default_rng(0)
    for name, k in RUNS:
        code = build(name, k)
        info = rng.integers(0, 2, size=(8, k), dtype=np.uint8)
        tx = code.encode(info)
        assert tx.shape == (8, N_FRAME), (name, tx.shape)
        if isinstance(code, LdpcCode):
            assert not ((tx.astype(np.int32) @ code.H.T.astype(np.int32)) & 1).any(), name
        soft = (1 - 2 * tx.astype(np.int32)) * 100
        soft = soft.astype(np.int8) if CANDIDATES[name][1].get("quantise", True) else soft.astype(float)
        dec = code.decode(soft)
        assert (dec == info).all(), f"round trip failed for {name} k={k}"


def describe(name, k):
    code = build(name, k)
    if isinstance(code, ConvCode):
        kind, arg = code.rm
        rmtxt = f"puncture {code.N - N_FRAME} of {code.N}" if kind == "punct" else f"repeat {arg} of {code.N}"
        return (f"{name:8s} k={k:3d}: conv K={code.K} rate 1/{code.rate} gens "
                f"{', '.join(f'{g:o}o' for g in code.gens)}, {code.L} steps, {rmtxt}, "
                f"cost {code.cost} ops/frame")
    txt = (f"{name:8s} k={k:3d}: LDPC n={code.n} m={code.m} dv={code.dv} dc={code.dc.min()}..{code.dc.max()} "
           f"edges {code.E} girth {code.girth} rank {code.rank}/{code.m}, "
           f"cost {code.cost} ops/frame at {code.iters} iterations")
    for note in code.notes:
        txt += "\n          " + note
    return txt


def make_plot(rows, path):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt

    colors = {"A": "#2a78d6", "B": "#eb6834", "C": "#1baf7a", "D": "#eda100",
              "E": "#e87ba4", "F": "#e87ba4"}
    labels = {"A": "A  conv K=5 r=1/2 (Tern v1)", "B": "B  conv K=7 r=1/2",
              "C": "C  conv K=9 r=1/3 rate-matched", "D": "D  conv K=9 r=1/2",
              "E": "E  LDPC PEG dv=3 min-sum", "F": "F  LDPC PEG dv=3 min-sum"}
    fig, ax = plt.subplots(figsize=(9.5, 6.2), dpi=150)
    fig.patch.set_facecolor("#fcfcfb")
    ax.set_facecolor("#fcfcfb")
    for (name, k) in RUNS:
        if name not in colors:
            continue
        pts = sorted([r for r in rows if r["candidate"] == name and r["k"] == k],
                     key=lambda r: r["EsN0_dB"])
        xs = [p["EsN0_dB"] for p in pts if p["FER"] > 0]
        ys = [p["FER"] for p in pts if p["FER"] > 0]
        style = "-" if k == 168 else "--"
        marker = "o" if k == 168 else "s"
        ax.plot(xs, ys, style, color=colors[name], marker=marker, markersize=3.5,
                linewidth=2, label=f"{labels[name]}, k = {k}")
    for lvl, txt in ((0.1, "10 %"), (0.01, "1 %")):
        ax.axhline(lvl, color="#c3c2b7", linewidth=1, linestyle=":")
        ax.text(4.05, lvl, txt, color="#898781", fontsize=8, va="center")
    ax.set_yscale("log")
    ax.set_ylim(1e-4, 1)
    ax.set_xlim(ESN0_DB[0], 4)
    ax.set_xlabel("Es/N0 per coded bit (dB)", color="#52514e")
    ax.set_ylabel("Frame error rate", color="#52514e")
    ax.set_title("Tern narrow frame (n = 352): FER of the FEC candidates, BPSK/AWGN, int8 soft bits",
                 color="#0b0b0b", fontsize=11)
    ax.grid(True, which="major", color="#e1e0d9", linewidth=0.8)
    ax.grid(True, which="minor", color="#e1e0d9", linewidth=0.4)
    for sp in ax.spines.values():
        sp.set_color("#c3c2b7")
    ax.tick_params(colors="#52514e")
    ax.legend(fontsize=8, frameon=False, loc="upper right", ncol=1,
              title="solid: Voice k = 168, dashed: Range k = 96", title_fontsize=8)
    fig.tight_layout()
    os.makedirs(os.path.dirname(path), exist_ok=True)
    fig.savefig(path)
    plt.close(fig)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--quick", action="store_true", help="fewer frames (smoke test)")
    ap.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) - 2))
    ap.add_argument("--only", nargs="*", help="candidate names to run (default all)")
    ap.add_argument("--plot-only", action="store_true", help="re-plot from the existing CSV")
    args = ap.parse_args()
    if args.plot_only:
        with open(CSV_PATH) as fh:
            rows = [dict(candidate=r["candidate"], k=int(r["k"]), EsN0_dB=float(r["EsN0_dB"]),
                         frames=int(r["frames"]), frame_errors=int(r["frame_errors"]),
                         FER=float(r["FER"]), BER=float(r["BER"])) for r in csv.DictReader(fh)]
        make_plot(rows, PLOT_PATH)
        print(f"wrote {PLOT_PATH}")
        return
    max_frames = 2000 if args.quick else MAX_FRAMES
    max_errors = 50 if args.quick else MAX_FRAME_ERRORS
    batch = 500 if args.quick else BATCH

    t0 = time.time()
    self_test()
    runs = [(n, k) for (n, k) in RUNS if not args.only or n in args.only]
    for name, k in runs:
        print(describe(name, k), flush=True)

    jobs = [(name, k, i, max_frames, max_errors, batch)
            for (name, k) in runs for i in range(len(ESN0_DB))]
    # heavy jobs first for better load balance
    weight = {"A": 1, "A_float": 1, "B": 2, "C": 6, "D": 5, "E": 4, "F": 4}
    jobs.sort(key=lambda j: (-weight[j[0]], j[2]))
    rows = []
    import multiprocessing as mp
    ctx = mp.get_context("spawn")
    with ctx.Pool(processes=args.jobs) as pool:
        for r in pool.imap_unordered(run_point, jobs):
            rows.append(r)
            print(f"  {r['candidate']:8s} k={r['k']:3d} Es/N0={r['EsN0_dB']:5.1f} dB  "
                  f"frames={r['frames']:6d} errors={r['frame_errors']:4d}  FER={r['FER']:.2e}  "
                  f"BER={r['BER']:.2e}  ({r['seconds']:.1f} s)", flush=True)
    rows.sort(key=lambda r: (list(CANDIDATES).index(r["candidate"]), -r["k"], r["EsN0_dB"]))

    os.makedirs(RESULTS_DIR, exist_ok=True)
    with open(CSV_PATH, "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["candidate", "k", "EsN0_dB", "frames", "frame_errors", "FER", "BER"])
        for r in rows:
            w.writerow([r["candidate"], r["k"], f"{r['EsN0_dB']:.1f}", r["frames"],
                        r["frame_errors"], f"{r['FER']:.6g}", f"{r['BER']:.6g}"])
    make_plot(rows, PLOT_PATH)

    print("\nSummary (Es/N0 in dB at the FER level, interpolated in log FER):")
    print(f"{'cand':8s} {'k':>4s} {'FER 10%':>8s} {'FER 1%':>8s} {'cost/frame':>11s}  mean LDPC iterations at 1 %")
    for name, k in runs:
        pts = [r for r in rows if r["candidate"] == name and r["k"] == k]
        e10 = interp_esn0(pts, 0.10)
        e1 = interp_esn0(pts, 0.01)
        code = build(name, k)
        extra = ""
        if isinstance(code, LdpcCode) and e1 is not None:
            near = min(pts, key=lambda p: abs(p["EsN0_dB"] - e1))
            extra = f"{near['mean_iters']:.1f} at {near['EsN0_dB']:.1f} dB"
        f = lambda v: "   >8.0" if v is None else f"{v:8.2f}"
        print(f"{name:8s} {k:4d} {f(e10)} {f(e1)} {code.cost:11d}  {extra}")
    print(f"\nwrote {CSV_PATH}\nwrote {PLOT_PATH}\ntotal {time.time() - t0:.0f} s")


if __name__ == "__main__":
    main()
