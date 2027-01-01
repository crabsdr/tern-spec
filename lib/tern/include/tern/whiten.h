/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

/* PN9 whitening, SPEC.md §4 step 5. Restarted for every frame. */
#ifndef TERN_WHITEN_H
#define TERN_WHITEN_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/** XOR n hard bits (one per byte) with the PN9 sequence, in place. */
void tern_whiten_bits(uint8_t *bits, size_t n);
/** Flip the sign of the soft bits where the PN9 bit is 1, in place. */
void tern_whiten_soft(int8_t *soft, size_t n);
/** The PN9 sequence itself, n bits one per byte (for tests and tools). */
void tern_pn9(uint8_t *out, size_t n);
#ifdef __cplusplus
}
#endif
#endif
