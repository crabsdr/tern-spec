/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

/* Checksums, SPEC.md §4.2: CRC-16/CCITT-FALSE for heads, data and side
 * channel blocks; CRC-8 (x^8 + x^4 + x + 1, start 0xFF) for voice frames;
 * CRC-32 of IEEE 802.3 (as zlib computes it) for files, §9.8. */
#ifndef TERN_CRC_H
#define TERN_CRC_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
uint16_t tern_crc16(const uint8_t *data, size_t len);
uint8_t tern_crc8(const uint8_t *data, size_t len);
/** CRC-32 of a file (§9.8), in parts: start with crc 0 and pass each result
 *  on with the next part; the last result is the checksum. */
uint32_t tern_crc32(uint32_t crc, const uint8_t *data, size_t len);
#ifdef __cplusplus
}
#endif
#endif
