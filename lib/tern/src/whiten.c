/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

#include "tern/whiten.h"
#include "tern/tern.h"

static inline unsigned pn9_step(unsigned *reg)
{
    unsigned out = *reg & 1;
    unsigned nb = (*reg ^ (*reg >> 5)) & 1;
    *reg = (*reg >> 1) | (nb << 8);
    return out;
}

void tern_pn9(uint8_t *out, size_t n)
{
    unsigned reg = TERN_PN9_INIT;
    for (size_t i = 0; i < n; i++)
        out[i] = (uint8_t)pn9_step(&reg);
}

void tern_whiten_bits(uint8_t *bits, size_t n)
{
    unsigned reg = TERN_PN9_INIT;
    for (size_t i = 0; i < n; i++)
        bits[i] ^= (uint8_t)pn9_step(&reg);
}

void tern_whiten_soft(int8_t *soft, size_t n)
{
    unsigned reg = TERN_PN9_INIT;
    for (size_t i = 0; i < n; i++)
        if (pn9_step(&reg))
            soft[i] = (int8_t)-soft[i];
}
