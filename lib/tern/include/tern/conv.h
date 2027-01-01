/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

/* Convolutional code K = 9, mother rate 1/3, rate matching and soft Viterbi
 * decoding. SPEC.md §4 steps 1–3. */
#ifndef TERN_CONV_H
#define TERN_CONV_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/** Largest number of information bits (with tail) a frame carries: Q25, 664. */
#define TERN_CONV_MAX_INFO 672
#define TERN_CONV_MAX_CODED (3 * TERN_CONV_MAX_INFO)

/** Mother code rate as 1/rate_inv: 2 (generators 0561, 0753) or 3
 *  (0557, 0663, 0711), SPEC.md §4 step 2. */
#define TERN_RATE_HALF  2
#define TERN_RATE_THIRD 3

/** Encode n information bits (one per byte) plus 8 zero tail bits with the
 *  rate 1/rate_inv mother code. out receives rate_inv * (n + 8) coded bits.
 *  Returns that count. */
size_t tern_conv_encode(const uint8_t *info, size_t n, unsigned rate_inv, uint8_t *out);

/** Number of mother coded bits for n information bits. */
static inline size_t tern_conv_coded_len(size_t n, unsigned rate_inv) { return rate_inv * (n + 8); }

/** Rate matching (puncture or repeat) of N coded bits to n frame bits. With
 *  n > 2 N, which no frame of the specification has, the repetition goes
 *  round the coded bits again (used by trials of smaller frames). */
void tern_rate_match(const uint8_t *coded, size_t N, uint8_t *out, size_t n);

/** Inverse for soft bits: punctured positions get 0, repeated positions are
 *  added (saturated). softN receives N values. */
void tern_rate_dematch(const int8_t *soft, size_t n, int8_t *softN, size_t N);

/** Soft Viterbi decoder for rate_inv * (n + 8) soft bits (positive = 1).
 *  Writes n information bits. Returns a quality figure: the ratio of the surviving
 *  path metric to the maximum possible, in per mille (1000 = every soft bit
 *  agreed with the decision, lower = noisier). */
int tern_conv_decode(const int8_t *soft, size_t n, unsigned rate_inv, uint8_t *info);

#ifdef __cplusplus
}
#endif
#endif
