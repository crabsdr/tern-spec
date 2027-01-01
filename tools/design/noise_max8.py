#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 Dirk Reich (DO1XX)

"""TERN_DEMOD_NOISE_MAX8 (lib/tern/include/tern/modem.h): the noise variance
above which a frame of eight levels counts as noise.

The demodulator drops a frame of four levels when its noise variance (mean
squared distance to the nearest level, in symbol units) is above 1.8, a
value found on discriminator noise off the air. This script passes noise
without a carrier through the receive path of tools/tern_sim.c (IF filter
12.5 kHz, limiter-discriminator, audio low-pass 4.5 kHz, matched filter),
cuts it into frames of 176 symbols, estimates DC and level as the
demodulator does and prints how the noise variance of both alphabets is
distributed.

Result (2026-12-04): noise of this model stays below 1.8 in every frame of
four levels (median 0.65) and below 2.6 in every frame of eight (median
1.07). Neither limit is a detector of band-limited noise; both catch input
far outside the alphabet. The limit of eight levels, 4.0, is therefore not
taken from this distribution but scaled from 1.8 (modem.h).

    tools/.venv/bin/python tools/design/noise_max8.py
"""
import numpy as np

FS, SPS, SPAN, ALPHA = 48000, 10, 8, 0.5
rng = np.random.default_rng(1)

def lowpass(ntaps, fc):
    t = np.arange(ntaps) - (ntaps - 1) / 2
    h = np.where(np.abs(t) < 1e-9, 2 * fc / FS, np.sin(2 * np.pi * fc * t / FS) / (np.pi * np.where(t == 0, 1, t)))
    h = h * np.blackman(ntaps)
    return h / h.sum()

def rrc():
    n = SPAN * SPS + 1
    t = (np.arange(n) - (n - 1) / 2) / SPS
    h = np.empty(n)
    for i, x in enumerate(t):
        if abs(x) < 1e-9:
            h[i] = 1 - ALPHA + 4 * ALPHA / np.pi
        elif abs(abs(x) - 1 / (4 * ALPHA)) < 1e-9:
            h[i] = ALPHA / np.sqrt(2) * ((1 + 2 / np.pi) * np.sin(np.pi / (4 * ALPHA))
                                         + (1 - 2 / np.pi) * np.cos(np.pi / (4 * ALPHA)))
        else:
            h[i] = (np.sin(np.pi * x * (1 - ALPHA)) + 4 * ALPHA * x * np.cos(np.pi * x * (1 + ALPHA))) \
                   / (np.pi * x * (1 - 16 * ALPHA ** 2 * x ** 2))
    return h * SPS / h.sum()

n = FS * 400
iq = rng.standard_normal(n) + 1j * rng.standard_normal(n)
iq = np.convolve(iq, lowpass(129, 6250), mode="same")
disc = np.angle(iq[1:] * np.conj(iq[:-1])) * FS / (2 * np.pi)
x = np.convolve(np.convolve(disc, lowpass(65, 4500), mode="same"), rrc(), mode="same")
sym = x[::SPS]
frames = sym[: len(sym) // 176 * 176].reshape(-1, 176)
dc = frames.mean(axis=1, keepdims=True)
mag = np.abs(frames - dc).mean(axis=1, keepdims=True)

def nv(levels, mean_mag):
    v = (frames - dc) / (mag / mean_mag)
    d = np.abs(v[:, :, None] - np.array(levels)[None, None, :]).min(axis=2)
    return (d ** 2).mean(axis=1)

nv4 = nv([-3, -1, 1, 3], 2.0)
nv8 = nv([-7, -5, -3, -1, 1, 3, 5, 7], 4.0)
print(f"{len(nv4)} frames of noise")
for name, a in (("four levels", nv4), ("eight levels", nv8)):
    print(f"{name:12s} noise variance: 1 % {np.percentile(a, 1):.2f}  10 % {np.percentile(a, 10):.2f}  "
          f"median {np.median(a):.2f}  90 % {np.percentile(a, 90):.2f}")
print(f"four levels: {(nv4 <= 1.8).mean():.4f} of the noise frames lie at or below 1.8, largest {nv4.max():.2f}")
print(f"eight levels: {(nv8 <= 4.0).mean():.4f} of the noise frames lie at or below 4.0, largest {nv8.max():.2f}")
