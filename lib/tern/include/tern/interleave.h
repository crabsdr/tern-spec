/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

/* QPP interleaver, SPEC.md §4 step 4: pi(i) = (f1 i + f2 i^2) mod n. */
#ifndef TERN_INTERLEAVE_H
#define TERN_INTERLEAVE_H
#include <stddef.h>
#include <stdint.h>
#include "tern/tern.h"
#ifdef __cplusplus
extern "C" {
#endif
/** Position of input bit i after interleaving. */
unsigned tern_interleave_pos(enum tern_width w, unsigned i);
/** out[pi(i)] = in[i], n = coded bits of the width. */
void tern_interleave_bits(enum tern_width w, const uint8_t *in, uint8_t *out);
/** out[i] = in[pi(i)] for soft bits (the receiver). */
void tern_deinterleave_soft(enum tern_width w, const int8_t *in, int8_t *out);
#ifdef __cplusplus
}
#endif
#endif
