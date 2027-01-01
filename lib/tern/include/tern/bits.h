/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

/* Bit helpers. Bits are stored one per byte (0 or 1) in the coding path and
 * packed most significant first in field buffers (SPEC.md conventions). */
#ifndef TERN_BITS_H
#define TERN_BITS_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/** Unpack n bits of a packed buffer (MSB first) into one bit per byte. */
void tern_bits_unpack(const uint8_t *packed, size_t nbits, uint8_t *bits);
/** Pack n one-per-byte bits into a buffer (MSB first); trailing bits of the
 *  last byte are zero. */
void tern_bits_pack(const uint8_t *bits, size_t nbits, uint8_t *packed);
/** Write v (MSB first) into packed buffer at bit offset pos, returns pos + n. */
size_t tern_bits_put(uint8_t *packed, size_t pos, uint64_t v, unsigned n);
/** Read n bits (MSB first) at bit offset pos. */
uint64_t tern_bits_get(const uint8_t *packed, size_t pos, unsigned n);

#ifdef __cplusplus
}
#endif
#endif
