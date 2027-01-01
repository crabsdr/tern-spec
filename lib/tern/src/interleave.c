/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

#include "tern/interleave.h"

unsigned tern_interleave_pos(enum tern_width w, unsigned i)
{
    unsigned n = tern_coded_bits(w);
    static const unsigned f[4][2] = {
        [TERN_NARROW] = { TERN_QPP_F1_NARROW, TERN_QPP_F2_NARROW },
        [TERN_WIDE] = { TERN_QPP_F1_WIDE, TERN_QPP_F2_WIDE },
        [TERN_NARROW8] = { TERN_QPP_F1_NARROW8, TERN_QPP_F2_NARROW8 },
        [TERN_WIDE8] = { TERN_QPP_F1_WIDE8, TERN_QPP_F2_WIDE8 },
    };
    unsigned f1 = f[w][0], f2 = f[w][1];
    /* 64-bit intermediate: i^2 up to 1104^2 * 552 fits easily */
    uint64_t v = (uint64_t)f1 * i + (uint64_t)f2 * i * i;
    return (unsigned)(v % n);
}

void tern_interleave_bits(enum tern_width w, const uint8_t *in, uint8_t *out)
{
    unsigned n = tern_coded_bits(w);
    for (unsigned i = 0; i < n; i++)
        out[tern_interleave_pos(w, i)] = in[i];
}

void tern_deinterleave_soft(enum tern_width w, const int8_t *in, int8_t *out)
{
    unsigned n = tern_coded_bits(w);
    for (unsigned i = 0; i < n; i++)
        out[i] = in[tern_interleave_pos(w, i)];
}
