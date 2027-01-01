/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

#include "tern/bits.h"

void tern_bits_unpack(const uint8_t *packed, size_t nbits, uint8_t *bits)
{
    for (size_t i = 0; i < nbits; i++)
        bits[i] = (packed[i >> 3] >> (7 - (i & 7))) & 1;
}

void tern_bits_pack(const uint8_t *bits, size_t nbits, uint8_t *packed)
{
    size_t nbytes = (nbits + 7) / 8;
    for (size_t i = 0; i < nbytes; i++)
        packed[i] = 0;
    for (size_t i = 0; i < nbits; i++)
        if (bits[i])
            packed[i >> 3] |= (uint8_t)(0x80 >> (i & 7));
}

size_t tern_bits_put(uint8_t *packed, size_t pos, uint64_t v, unsigned n)
{
    for (unsigned i = 0; i < n; i++) {
        size_t p = pos + i;
        uint8_t mask = (uint8_t)(0x80 >> (p & 7));
        if ((v >> (n - 1 - i)) & 1)
            packed[p >> 3] |= mask;
        else
            packed[p >> 3] &= (uint8_t)~mask;
    }
    return pos + n;
}

uint64_t tern_bits_get(const uint8_t *packed, size_t pos, unsigned n)
{
    uint64_t v = 0;
    for (unsigned i = 0; i < n; i++) {
        size_t p = pos + i;
        v = (v << 1) | ((packed[p >> 3] >> (7 - (p & 7))) & 1);
    }
    return v;
}
