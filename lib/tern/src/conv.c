/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

#include <string.h>
#include "tern/conv.h"
#include "tern/tern.h"

#define NSTATES 256
#define MAX_STEPS (TERN_CONV_MAX_INFO)

/*
 * The decisions of the Viterbi decoder are the largest scratch buffer of the
 * library (14 KB). A build can name a linker section for it, for instance
 * external RAM on a radio: -DTERN_BIG_BSS_SECTION=.name . It needs no
 * initial value, and it is written and read in whole rows only.
 */
#ifdef TERN_BIG_BSS_SECTION
#define TERN_STR2(x) #x
#define TERN_STR(x) TERN_STR2(x)
#define TERN_BIG_BSS __attribute__((section(TERN_STR(TERN_BIG_BSS_SECTION))))
#else
#define TERN_BIG_BSS
#endif

static const unsigned polys3[3] = { TERN_CONV_G0, TERN_CONV_G1, TERN_CONV_G2 };
static const unsigned polys2[2] = { TERN_CONV_H0, TERN_CONV_H1 };

static inline unsigned parity9(unsigned x)
{
    x ^= x >> 8;
    x ^= x >> 4;
    x ^= x >> 2;
    x ^= x >> 1;
    return x & 1;
}

/* Output pattern (generator 0 in the top used bit) for state s and input b,
 * for the rate 1/2 and the rate 1/3 code */
static uint8_t opat2[NSTATES][2], opat3[NSTATES][2];
static int tables_ready;

static void tables(void)
{
    if (tables_ready)
        return;
    for (unsigned s = 0; s < NSTATES; s++) {
        for (unsigned b = 0; b < 2; b++) {
            unsigned reg = ((s << 1) | b) & 0x1FF;
            unsigned p = 0;
            for (int j = 0; j < 3; j++)
                p = (p << 1) | parity9(reg & polys3[j]);
            opat3[s][b] = (uint8_t)p;
            p = 0;
            for (int j = 0; j < 2; j++)
                p = (p << 1) | parity9(reg & polys2[j]);
            opat2[s][b] = (uint8_t)p;
        }
    }
    tables_ready = 1;
}

size_t tern_conv_encode(const uint8_t *info, size_t n, unsigned rate_inv, uint8_t *out)
{
    tables();
    unsigned s = 0;
    size_t o = 0;
    for (size_t i = 0; i < n + TERN_TAIL_BITS; i++) {
        unsigned b = i < n ? (info[i] & 1) : 0;
        unsigned p = rate_inv == 3 ? opat3[s][b] : opat2[s][b];
        for (unsigned j = rate_inv; j-- > 0;)
            out[o++] = (p >> j) & 1;
        s = ((s << 1) | b) & 0xFF;
    }
    return o;
}

static inline int punctured(size_t i, size_t N, size_t D)
{
    return ((i + 1) * D / N) != (i * D / N);
}

void tern_rate_match(const uint8_t *coded, size_t N, uint8_t *out, size_t n)
{
    if (N >= n) {
        size_t D = N - n, o = 0;
        for (size_t i = 0; i < N; i++)
            if (!punctured(i, N, D))
                out[o++] = coded[i];
    } else {
        /* n - N <= N in every frame of the specification; with fewer coded
         * bits (trials of smaller frames) the repetition goes round again */
        memcpy(out, coded, N);
        for (size_t i = 0; i < n - N; i++)
            out[N + i] = coded[i % N];
    }
}

static inline int8_t sat8(int v)
{
    return (int8_t)(v > 127 ? 127 : v < -127 ? -127 : v);
}

void tern_rate_dematch(const int8_t *soft, size_t n, int8_t *softN, size_t N)
{
    if (N >= n) {
        size_t D = N - n, k = 0;
        for (size_t i = 0; i < N; i++)
            softN[i] = punctured(i, N, D) ? 0 : soft[k++];
    } else {
        memcpy(softN, soft, N);
        for (size_t i = 0; i < n - N; i++)
            softN[i % N] = sat8((int)softN[i % N] + soft[N + i]);
    }
}

int tern_conv_decode(const int8_t *soft, size_t n, unsigned rate_inv, uint8_t *info)
{
    tables();
    size_t steps = n + TERN_TAIL_BITS;
    if (steps > MAX_STEPS || (rate_inv != 2 && rate_inv != 3))
        return -1;
    const uint8_t (*opat)[2] = rate_inv == 3 ? opat3 : opat2;
    unsigned npat = 1u << rate_inv;

    static int32_t pm[NSTATES], npm[NSTATES];
    static uint32_t dec[MAX_STEPS][NSTATES / 32] TERN_BIG_BSS;

    const int32_t neg_inf = -(1 << 28);
    for (unsigned s = 0; s < NSTATES; s++)
        pm[s] = neg_inf;
    pm[0] = 0;

    int32_t maxsum = 0;
    for (size_t t = 0; t < steps; t++) {
        const int8_t *y = soft + rate_inv * t;
        int32_t bm[8];
        for (unsigned p = 0; p < npat; p++) {
            int32_t m = 0;
            for (unsigned j = 0; j < rate_inv; j++)
                m += ((p >> (rate_inv - 1 - j)) & 1) ? y[j] : -y[j];
            bm[p] = m;
        }
        for (unsigned j = 0; j < rate_inv; j++)
            maxsum += y[j] < 0 ? -y[j] : y[j];
        uint32_t row[NSTATES / 32] = { 0 };
        for (unsigned ns = 0; ns < NSTATES; ns++) {
            unsigned b = ns & 1;
            unsigned s0 = ns >> 1, s1 = s0 | 0x80;
            int32_t m0 = pm[s0] + bm[opat[s0][b]];
            int32_t m1 = pm[s1] + bm[opat[s1][b]];
            if (m1 > m0) {
                npm[ns] = m1;
                row[ns >> 5] |= 1u << (ns & 31);
            } else {
                npm[ns] = m0;
            }
        }
        memcpy(dec[t], row, sizeof(row));
        memcpy(pm, npm, sizeof(pm));
    }

    unsigned state = 0;
    for (size_t t = steps; t-- > 0;) {
        unsigned x = (dec[t][state >> 5] >> (state & 31)) & 1;
        if (t < n)
            info[t] = (uint8_t)(state & 1);
        state = (state >> 1) | (x << 7);
    }
    if (maxsum <= 0)
        return 0;
    int64_t q = (int64_t)pm[0] * 1000 / maxsum;
    return q < 0 ? 0 : (int)q;
}
