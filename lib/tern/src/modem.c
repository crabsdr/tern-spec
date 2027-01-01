/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

#include <math.h>
#include <string.h>
#include "tern/modem.h"
#include "tern/frame.h"
#ifdef TERN_DEMOD_TRACE
#include <stdio.h>
#define TRACE(...) fprintf(stderr, __VA_ARGS__)
#include <stdlib.h>
static uint32_t trace_from = 0, trace_to = 0;
__attribute__((constructor)) static void trace_init(void) { const char *a = getenv("TERN_TRACE_FROM"), *b = getenv("TERN_TRACE_TO"); if (a) trace_from = (uint32_t)strtoul(a, NULL, 10); if (b) trace_to = (uint32_t)strtoul(b, NULL, 10); }
#else
#define TRACE(...) do { } while (0)
#endif

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static int sps_of(enum tern_width w) { return tern_width_wide(w) ? TERN_SPS_WIDE : TERN_SPS_NARROW; }

int tern_rrc_taps(enum tern_width w, float *taps)
{
    int sps = sps_of(w);
    int n = TERN_RRC_SPAN * sps + 1;
    const double a = TERN_RRC_ALPHA;
    double sum = 0.0;
    for (int i = 0; i < n; i++) {
        double t = (i - (n - 1) / 2.0) / sps;
        double h;
        if (fabs(t) < 1e-9) {
            h = 1.0 - a + 4.0 * a / M_PI;
        } else if (fabs(fabs(t) - 1.0 / (4.0 * a)) < 1e-9) {
            h = (a / sqrt(2.0)) * ((1 + 2 / M_PI) * sin(M_PI / (4 * a))
                                   + (1 - 2 / M_PI) * cos(M_PI / (4 * a)));
        } else {
            h = (sin(M_PI * t * (1 - a)) + 4 * a * t * cos(M_PI * t * (1 + a)))
                / (M_PI * t * (1 - 16 * a * a * t * t));
        }
        taps[i] = (float)h;
        sum += h;
    }
    /* Steady-state gain 1 for a constant symbol stream (impulses every sps) */
    for (int i = 0; i < n; i++)
        taps[i] = (float)((double)taps[i] * sps / sum);
    return n;
}

/* ---- modulator ---- */
void tern_mod_init(struct tern_mod *m, enum tern_width w)
{
    memset(m, 0, sizeof(*m));
    m->w = w;
    m->sps = sps_of(w);
    m->ntaps = tern_rrc_taps(w, m->taps);
    m->dev = tern_width_wide(w) ? TERN_DEV_INNER_WIDE : TERN_DEV_INNER_NARROW;
    m->dev8 = tern_width_wide(w) ? TERN_DEV_UNIT_WIDE8 : TERN_DEV_UNIT_NARROW8;
}

void tern_mod_dev8(struct tern_mod *m, float hz)
{
    m->dev8 = hz;
}

/* One symbol given as its deviation in Hz (the eight-level formats) */
static size_t mod_hz(struct tern_mod *m, float hz, float *out)
{
    memmove(m->hz + 1, m->hz, TERN_RRC_SPAN * sizeof(m->hz[0]));
    m->hz[0] = hz;
    for (int j = 0; j < m->sps; j++) {
        float acc = 0.0f;
        for (int i = 0; i <= TERN_RRC_SPAN; i++) {
            int k = i * m->sps + j;
            if (k < m->ntaps)
                acc += m->hz[i] * m->taps[k];
        }
        out[j] = acc;
    }
    return (size_t)m->sps;
}

static size_t mod_one(struct tern_mod *m, int8_t s, float *out)
{
    if (tern_width_eight(m->w))
        return mod_hz(m, (float)s * m->dev, out);
    memmove(m->hist + 1, m->hist, TERN_RRC_SPAN);
    m->hist[0] = s;
    for (int j = 0; j < m->sps; j++) {
        float acc = 0.0f;
        for (int i = 0; i <= TERN_RRC_SPAN; i++) {
            int k = i * m->sps + j;
            if (k < m->ntaps)
                acc += (float)m->hist[i] * m->taps[k];
        }
        out[j] = acc * m->dev;
    }
    return (size_t)m->sps;
}

size_t tern_mod_symbols(struct tern_mod *m, const int8_t *sym, size_t n, float *out)
{
    size_t o = 0;
    for (size_t i = 0; i < n; i++)
        o += mod_one(m, sym[i], out + o);
    return o;
}

size_t tern_mod_symbols8(struct tern_mod *m, const int8_t *sym, size_t n, float *out)
{
    size_t o = 0;
    if (!tern_width_eight(m->w))
        return 0;
    for (size_t i = 0; i < n; i++)
        o += mod_hz(m, (float)sym[i] * m->dev8, out + o);
    return o;
}

size_t tern_mod_flush(struct tern_mod *m, float *out)
{
    size_t o = 0;
    for (int i = 0; i < TERN_RRC_SPAN; i++)
        o += mod_one(m, 0, out + o);
    return o;
}

size_t tern_mod_preamble(struct tern_mod *m, size_t n, float *out)
{
    size_t o = 0;
    for (size_t i = 0; i < n; i++)
        o += mod_one(m, (i & 1) ? -3 : 3, out + o);
    return o;
}

/* ---- demodulator ---- */
static void sync_signs(void);

/* The eight levels and the three bits of each (tern_symbols8_to_bits) */
static const int8_t lev8[8] = { -7, -5, -3, -1, 1, 3, 5, 7 };
static uint8_t lev8_bits[8][3];

void tern_demod_init(struct tern_demod *d, enum tern_width w)
{
    memset(d, 0, sizeof(*d));
    w = tern_width_wide(w) ? TERN_WIDE : TERN_NARROW;
    tern_symbols8_to_bits(lev8, 8, &lev8_bits[0][0]);
    d->dev8 = w == TERN_WIDE ? TERN_DEV_UNIT_WIDE8 : TERN_DEV_UNIT_NARROW8;
    d->w = w;
    d->sps = sps_of(w);
    d->ntaps = tern_rrc_taps(w, d->taps);
    d->frame_samples = (w == TERN_WIDE ? TERN_SYMBOLS_WIDE : TERN_SYMBOLS_NARROW) * d->sps;
    d->payload_syms = w == TERN_WIDE ? TERN_PAYLOAD_SYMBOLS_WIDE : TERN_PAYLOAD_SYMBOLS_NARROW;
    d->polarity = 1;
    d->best_type = -1;
    d->pending_type = -1;
    d->last_type = -1;
    d->m17_pol = 1;
    d->hunt_step = 1;
    sync_signs();
    d->m_type = -1;
}

void tern_demod_dev8(struct tern_demod *d, float hz)
{
    d->dev8 = hz;
}

void tern_demod_hunt_step(struct tern_demod *d, int step)
{
    d->hunt_step = (step == 2 && d->w == TERN_NARROW) ? 2 : 1;
}

void tern_demod_m17(struct tern_demod *d, int on, int polarity)
{
    d->m17_on = on && d->w == TERN_NARROW;
    d->m17_pol = polarity < 0 ? -1 : 1;
    d->m_type = -1;
}

void tern_demod_unlock(struct tern_demod *d)
{
    d->locked = 0;
    d->pending_type = -1;
    d->best_c = 0.0f;
    d->best_type = -1;
    d->m_type = -1;
    if (d->m17) {
        d->m17 = 0;
        d->payload_syms = TERN_PAYLOAD_SYMBOLS_NARROW;
    }
}

/* Sync symbols of the frame the demodulator is locked on */
static inline int sync_syms(const struct tern_demod *d)
{
    return d->m17 ? TERN_M17_SYNC_SYMBOLS : TERN_SYNC_SYMBOLS;
}

/* A frame of this type has eight levels in the width of this demodulator */
static inline int type_eight(const struct tern_demod *d, int type)
{
    const int p = tern_frame_type_profile((enum tern_frame_type)type);
    if (p < 0 || d->m17)
        return 0;
    const enum tern_width w = tern_profile_width((unsigned)p);
    return tern_width_eight(w) && tern_width_wide(w) == (d->w == TERN_WIDE);
}

/* The frame the demodulator is about to deliver has eight levels */
static inline int eight(const struct tern_demod *d)
{
    return type_eight(d, d->pending_type);
}

/* Units of the eight-level alphabet in one unit of the four-level one */
static inline float units8(const struct tern_demod *d)
{
    return (d->w == TERN_WIDE ? TERN_DEV_INNER_WIDE : TERN_DEV_INNER_NARROW) / d->dev8;
}

static inline float xat(const struct tern_demod *d, uint32_t i)
{
    return d->x[i & (TERN_DEMOD_HIST - 1)];
}

/* The matched filter output between two samples: cubic Lagrange through the
 * four samples around the instant pos + frac. The receiver's sample clock is
 * not the sender's; a symbol centre lies anywhere between two samples, and
 * at 5 samples per symbol (wide) half a sample is a tenth of a symbol. */
static float xtime(const struct tern_demod *d, uint32_t pos, float frac)
{
    const float whole = floorf(frac);
    const float mu = frac - whole;
    pos += (uint32_t)(int32_t)whole;
    if (mu < 1e-4f)
        return xat(d, pos);
    const float a = xat(d, pos - 1), b = xat(d, pos), c = xat(d, pos + 1), e = xat(d, pos + 2);
    return a * (-mu * (mu - 1.0f) * (mu - 2.0f) / 6.0f)
         + b * ((mu + 1.0f) * (mu - 1.0f) * (mu - 2.0f) / 2.0f)
         + c * (-(mu + 1.0f) * mu * (mu - 2.0f) / 2.0f)
         + e * ((mu + 1.0f) * mu * (mu - 1.0f) / 6.0f);
}

/* The sync words as signs, +1 for a one: a table in place of sixteen shifts
 * and tests for every word and every sample. A product with +-1 is exact,
 * so the correlation is the same number as before. */
/* Stored symbol by symbol, the words side by side (padded to a multiple of
 * four with zeros): sync_corr then adds one symbol to all words at once.
 * Each word still sums its 16 products in the same order, so every
 * correlation is bit for bit the number it was. */
#define SYNC_WORDS_PAD ((TERN_FT_COUNT + 3) & ~3)
static float sync_sign[TERN_SYNC_SYMBOLS][SYNC_WORDS_PAD];
static int sync_sign_ready;

static void sync_signs(void)
{
    if (sync_sign_ready)
        return;
    for (int t = 0; t < TERN_FT_COUNT; t++) {
        const uint16_t w = tern_sync_word((enum tern_frame_type)t);
        /* a number without a sync word (a withdrawn frame type) matches nothing */
        for (int k = 0; k < TERN_SYNC_SYMBOLS; k++)
            sync_sign[k][t] = w == 0 ? 0.0f : ((w >> (15 - k)) & 1) ? 1.0f : -1.0f;
    }
    sync_sign_ready = 1;
}

/* Correlate the 16 sync symbols ending at sample pos. Returns the best
 * normalised correlation over the sync words; *type, *pol, *raw, *mean set. */
static float sync_corr(const struct tern_demod *d, uint32_t pos, int *type, int *pol,
                       float *raw, float *mean)
{
    float v[TERN_SYNC_SYMBOLS];
    float energy = 0.0f, sum = 0.0f;
    for (int k = 0; k < TERN_SYNC_SYMBOLS; k++) {
        v[k] = xat(d, pos - (uint32_t)((TERN_SYNC_SYMBOLS - 1 - k) * d->sps));
        energy += fabsf(v[k]);
        sum += v[k];
    }
    *type = -1;
    *pol = 1;
    *raw = 0.0f;
    *mean = sum / TERN_SYNC_SYMBOLS;
    if (energy < 1e-6f)
        return 0.0f;
    float best = 0.0f;
    float cs[SYNC_WORDS_PAD];
    for (int t = 0; t < SYNC_WORDS_PAD; t++)
        cs[t] = 0.0f;
    for (int k = 0; k < TERN_SYNC_SYMBOLS; k++) {
        const float *sg = sync_sign[k];
        const float vk = v[k];
        for (int t = 0; t < SYNC_WORDS_PAD; t++)
            cs[t] += sg[t] * vk;
    }
    /* The best word is the first whose normalised correlation is the
     * largest. Dividing by the same positive energy keeps the order, so the
     * largest quotient belongs to the largest magnitude: one division finds
     * it. A word before it wins only if its quotient rounds to the same
     * number; that takes a magnitude within a rounding step of the largest
     * and is settled by its own division. The result is, bit for bit, what
     * ten divisions and ten comparisons gave. */
    float a[TERN_FT_COUNT];
    float amax = 0.0f;
    for (int t = 0; t < TERN_FT_COUNT; t++) {
        a[t] = fabsf(cs[t]);
        amax = a[t] > amax ? a[t] : amax;
    }
    if (!(amax > 0.0f))
        return 0.0f;
    best = amax / energy;
    if (!(best > 0.0f))
        return 0.0f;
    const float nearly = amax * 0.99999f;
    int first = 0;
    while (!(a[first] >= nearly && a[first] / energy == best))
        first++;
    *type = first;
    *pol = cs[first] >= 0 ? 1 : -1;
    *raw = a[first];
    return best;
}

static int sync_hard_errors(const struct tern_demod *d, uint32_t pos, int type, int pol,
                            float dc)
{
    uint16_t w = tern_sync_word((enum tern_frame_type)type);
    int err = 0;
    for (int k = 0; k < TERN_SYNC_SYMBOLS; k++) {
        float v = (xat(d, pos - (uint32_t)((TERN_SYNC_SYMBOLS - 1 - k) * d->sps)) - dc) * (float)pol;
        int bit = v > 0.0f;
        if (bit != (int)((w >> (15 - k)) & 1))
            err++;
    }
    return err;
}

/* How unlike the magnitudes of the 16 sync symbols are, around their mean:
 * variance of |v - dc| over its squared mean. Small for a real sync word
 * (all outer symbols), large for noise that happens to have its signs. */
static float sync_spread(const struct tern_demod *d, uint32_t pos, float dc)
{
    float a[TERN_SYNC_SYMBOLS];
    float sum = 0.0f;
    for (int k = 0; k < TERN_SYNC_SYMBOLS; k++) {
        a[k] = fabsf(xat(d, pos - (uint32_t)((TERN_SYNC_SYMBOLS - 1 - k) * d->sps)) - dc);
        sum += a[k];
    }
    const float m = sum / TERN_SYNC_SYMBOLS;
    if (m < 1e-6f)
        return 1.0f;
    float var = 0.0f;
    for (int k = 0; k < TERN_SYNC_SYMBOLS; k++)
        var += (a[k] - m) * (a[k] - m);
    return var / (TERN_SYNC_SYMBOLS * m * m);
}

/* Mean (DC) over the 192/384 symbol centres of the frame at sync_pos, and
 * the mean magnitude of the payload symbols around that mean (2 x level for
 * equiprobable 4FSK symbols). The whitened payload has zero mean, so the
 * whole frame gives a far better DC estimate than the 16 sync symbols. */
static void frame_stats(const struct tern_demod *d, float frac, float *dc, float *level)
{
    const int ns = sync_syms(d);
    int total = ns + d->payload_syms;
    uint32_t first = d->sync_pos - (uint32_t)((ns - 1) * d->sps);
    float sum = 0.0f;
    for (int k = 0; k < total; k++)
        sum += xtime(d, first + (uint32_t)(k * d->sps), frac);
    float m = sum / (float)total;
    float mag = 0.0f;
    for (int k = ns; k < total; k++)
        mag += fabsf(xtime(d, first + (uint32_t)(k * d->sps), frac) - m);
    *dc = m;
    *level = mag / (float)d->payload_syms / 2.0f;
    /* eight levels: the mean magnitude is 4 units of that alphabet; the
     * level stays that of the four-level alphabet, whatever the frame */
    if (eight(d))
        *level = mag / (float)d->payload_syms / 4.0f * units8(d);
}

/* How open the eye of the frame at sync_pos is when sampled frac samples
 * late: the mean distance of its symbols from their mean. It is largest at
 * the symbol centres and needs no decisions, so it also works in noise. */
static float eye_opening(const struct tern_demod *d, float frac)
{
    float dc, level;
    frame_stats(d, frac, &dc, &level);
    return level;
}

/* Sampling instant of the frame at sync_pos, in samples relative to it
 * (-1 .. 1): the widest eye on a grid of 1/8 sample, refined by a parabola
 * through the best point and its neighbours. */
static float frame_timing(const struct tern_demod *d)
{
    float m[2 * TERN_DEMOD_TIME_STEPS + 1];
    int best = 0;
    for (int j = 0; j <= 2 * TERN_DEMOD_TIME_STEPS; j++) {
        m[j] = eye_opening(d, (float)(j - TERN_DEMOD_TIME_STEPS) / (float)TERN_DEMOD_TIME_GRID);
        if (m[j] > m[best])
            best = j;
    }
    float tau = (float)(best - TERN_DEMOD_TIME_STEPS) / (float)TERN_DEMOD_TIME_GRID;
    if (best > 0 && best < 2 * TERN_DEMOD_TIME_STEPS) {
        const float den = m[best - 1] - 2.0f * m[best] + m[best + 1];
        if (den < -1e-9f)
            tau += 0.5f * (m[best - 1] - m[best + 1]) / den / (float)TERN_DEMOD_TIME_GRID;
    }
    return tau;
}

/* ---- M17 beside Tern (SPEC §6.1) ---- */
static const struct { uint8_t word; int type; } m17_words[] = {
    { TERN_M17_SYNC_LSF, TERN_FT_M17_LSF },
    { TERN_M17_SYNC_STREAM, TERN_FT_M17_STREAM },
    { TERN_M17_SYNC_EOT, TERN_FT_M17_EOT },
};

/* Fit one M17 sync word to the 8 symbols ending at sample pos:
 * v_k = dc + 3 * level * s_k. The words are not balanced, so level and DC
 * are solved together (least squares). Returns the symbols on the wrong
 * side of the DC; *spread says how unlike their magnitudes are (as
 * sync_spread). */
static int m17_fit(const struct tern_demod *d, uint32_t pos, uint8_t word, int max_errs,
                   float *level, float *dc, float *spread)
{
    float v[TERN_M17_SYNC_SYMBOLS];
    int sg[TERN_M17_SYNC_SYMBOLS];
    float sum = 0.0f, corr = 0.0f;
    int ssum = 0;
    for (int k = 0; k < TERN_M17_SYNC_SYMBOLS; k++) {
        v[k] = xat(d, pos - (uint32_t)((TERN_M17_SYNC_SYMBOLS - 1 - k) * d->sps));
        sg[k] = (((word >> (7 - k)) & 1) ? 1 : -1) * d->m17_pol;
        sum += v[k];
        corr += (float)sg[k] * v[k];
        ssum += sg[k];
    }
    const float n = (float)TERN_M17_SYNC_SYMBOLS;
    const float a = (n * corr - (float)ssum * sum) / (n * n - (float)(ssum * ssum));   /* 3 * level */
    const float b = (sum - a * (float)ssum) / n;
    int errs = 0;
    float msum = 0.0f;
    for (int k = 0; k < TERN_M17_SYNC_SYMBOLS; k++) {
        if (((v[k] - b) > 0.0f) != (sg[k] > 0))
            errs++;
        msum += fabsf(v[k] - b);
    }
    *level = a / 3.0f;
    *dc = b;
    if (errs > max_errs) {
        /* the caller drops this word whatever its spread is: in noise that
         * is nearly every word, and the spread is a third of the work */
        *spread = 1.0f;
        return errs;
    }
    const float m = msum / n;
    float var = 0.0f;
    for (int k = 0; k < TERN_M17_SYNC_SYMBOLS; k++) {
        const float e = fabsf(v[k] - b) - m;
        var += e * e;
    }
    *spread = m > 1e-6f ? var / (n * m * m) : 1.0f;
    return errs;
}

/* The M17 word that fits best at pos among those named in `types` (bit i:
 * m17_words[i]): at most max_errs symbols wrong, magnitudes alike, level at
 * least min_level. Returns its frame type or -1. */
static int m17_best(const struct tern_demod *d, uint32_t pos, unsigned types, int max_errs,
                    float max_spread, float min_level, float *level, float *dc, int *errs)
{
    int best = -1;
    *level = 0.0f;
    for (unsigned i = 0; i < sizeof(m17_words) / sizeof(m17_words[0]); i++) {
        if (!(types & (1u << i)))
            continue;
        float lv, b, sp;
        const int e = m17_fit(d, pos, m17_words[i].word, max_errs, &lv, &b, &sp);
        if (e > max_errs || sp > max_spread || lv < min_level || lv <= *level)
            continue;
        best = m17_words[i].type;
        *level = lv;
        *dc = b;
        *errs = e;
    }
    return best;
}

/* Does a Tern sync word end within the 8 symbols after pos? M17 words are
 * half as long as Tern's and most Tern words contain a pattern within one
 * symbol of an M17 word (tools/design/m17_sync_check.py): where a Tern word
 * fits, the frame is a Tern frame. It has to fit as for a late entry, all
 * 16 symbols outer ones with the right sign: behind an M17 word lie payload
 * symbols, and eight of those agree with some Tern word within two signs
 * in one frame out of ten. */
static int tern_word_follows(const struct tern_demod *d, uint32_t pos)
{
    for (int o = 0; o <= TERN_SYNC_SYMBOLS - TERN_M17_SYNC_SYMBOLS; o++) {
        int type, pol;
        float raw, mean;
        const uint32_t at = pos + (uint32_t)(o * d->sps);
        if (sync_corr(d, at, &type, &pol, &raw, &mean) >= TERN_DEMOD_LATE_NC
            && sync_hard_errors(d, at, type, pol, mean) == 0
            && sync_spread(d, at, mean) <= TERN_DEMOD_LATE_SPREAD)
            return 1;
    }
    return 0;
}

#define M17_HUNT_TYPES 0x3u
/* The 16 symbols before the M17 candidate are a preamble: outer symbols of
 * alternating sign, at most one of them wrong. */
static int m17_after_preamble(const struct tern_demod *d)
{
    int wrong[2] = { 0, 0 };
    if (d->m_pos < (uint32_t)((TERN_M17_SYNC_SYMBOLS + 16) * d->sps))
        return 0;
    for (int j = 0; j < 16; j++) {
        const float v = xat(d, d->m_pos - (uint32_t)((TERN_M17_SYNC_SYMBOLS + j) * d->sps)) - d->m_dc;
        if (fabsf(v) < 1.5f * d->m_level)
            return 0;                       /* an inner symbol, or nothing */
        wrong[(v > 0.0f) == ((j & 1) == 0)]++;
    }
    return wrong[0] <= 1 || wrong[1] <= 1;
}

/* An LSF or STREAM word `frames` frames before the M17 candidate, as clean
 * as the candidate itself and as loud. The place is known to a sample or
 * two: the clocks of two radios drift a tenth of a sample in a frame. */
static int m17_word_before(const struct tern_demod *d, int frames)
{
    /* not heard that long yet, or no longer in the history */
    const uint32_t back = (uint32_t)(frames * d->frame_samples + (TERN_M17_SYNC_SYMBOLS + 1) * d->sps);
    if (d->m_pos < back || d->written - d->m_pos + back >= TERN_DEMOD_HIST)
        return 0;
    for (int o = -2; o <= 2; o++) {
        float lv, dc;
        int e;
        if (m17_best(d, d->m_pos - (uint32_t)(frames * d->frame_samples) + (uint32_t)o, M17_HUNT_TYPES, 0,
                     TERN_DEMOD_M17_SPREAD, 0.6f * d->m_level, &lv, &dc, &e) >= 0
            && lv <= 1.6f * d->m_level)
            return 1;
    }
    return 0;
}

#define M17_HUNT  0x3u      /* LSF and STREAM open a reception */
#define M17_TRACK 0x6u      /* STREAM and EOT follow */

static inline int8_t sat(float v)
{
    return (int8_t)(v > 127.0f ? 127 : v < -127.0f ? -127 : (int)lrintf(v));
}

/* Returns 1 when the frame was delivered, 0 when it looked like noise. */
static int deliver(struct tern_demod *d, tern_demod_cb cb, void *user)
{
    struct tern_demod_frame *fp = &d->frame;
    fp->type = (enum tern_frame_type)d->pending_type;
    fp->pos = d->sync_pos + (uint32_t)d->sps;
    fp->polarity = d->polarity;
    fp->level = d->level;
    fp->dc = d->dc;
    fp->sync_errors = d->pending_errors;
    fp->confirmed = d->confirmed;
    fp->nsym = (size_t)d->payload_syms;
    fp->nsoft = 2 * fp->nsym;
    float nv = 0.0f;
    if (eight(d)) {
        float lv = d->level / units8(d);
        fp->nsoft = 3 * fp->nsym;
        /* DC and level from the decisions. The mean of a frame is the DC
         * only as far as its symbols add up to zero, and 176 symbols of
         * eight levels miss that by a third of a unit (four levels: a sixth,
         * of twice the distance to the next level). So the frame is decided
         * with the estimates of frame_stats(), then the line x = dc + lv * s
         * is fitted through samples and decisions (least squares), twice. A
         * wrong decision lies one level off and moves the fit little. */
        for (int pass = 0; pass < TERN_DEMOD_FIT_PASSES; pass++) {
            float sx = 0.0f, ss = 0.0f, sxs = 0.0f, s2 = 0.0f;
            const float n = (float)d->payload_syms;
            for (int k = 0; k < d->payload_syms; k++) {
                const float x = xtime(d, fp->pos + (uint32_t)(k * d->sps), d->frac);
                const float v = (x - d->dc) / lv * (float)d->polarity;
                int h = 2 * (int)floorf(v * 0.5f) + 1;
                h = h > 7 ? 7 : h < -7 ? -7 : h;
                const float s = (float)(h * d->polarity);
                sx += x;
                ss += s;
                sxs += x * s;
                s2 += s * s;
            }
            const float den = n * s2 - ss * ss;
            if (den <= 0.0f)
                break;
            const float fit = (n * sxs - sx * ss) / den;
            /* a fit far from the estimate it started from is no fit */
            if (!(fit > 0.7f * lv && fit < 1.4f * lv))
                break;
            lv = fit;
            d->dc = (sx - fit * ss) / n;
        }
        d->level = lv * units8(d);
        fp->level = d->level;
        fp->dc = d->dc;
        for (int k = 0; k < d->payload_syms; k++) {
            const float v = (xtime(d, fp->pos + (uint32_t)(k * d->sps), d->frac) - d->dc) / lv * (float)d->polarity;
            /* squared distance to every level; for each bit the nearest
             * level with a 0 against the nearest with a 1 */
            float d0[3] = { 1e9f, 1e9f, 1e9f }, d1[3] = { 1e9f, 1e9f, 1e9f };
            float dmin = 1e9f;
            int hard = 0;
            for (int t = 0; t < 8; t++) {
                const float e = v - (float)lev8[t];
                const float e2 = e * e;
                if (e2 < dmin) {
                    dmin = e2;
                    hard = t;
                }
                for (int b = 0; b < 3; b++) {
                    if (lev8_bits[t][b]) {
                        if (e2 < d1[b])
                            d1[b] = e2;
                    } else if (e2 < d0[b]) {
                        d0[b] = e2;
                    }
                }
            }
            fp->symbols[k] = lev8[hard];
            nv += dmin;
            for (int b = 0; b < 3; b++)
                fp->soft[3 * k + b] = sat((d0[b] - d1[b]) * TERN_DEMOD_SOFT_SCALE8);
        }
        fp->noise_var = nv / (float)d->payload_syms;
        if (fp->noise_var > TERN_DEMOD_NOISE_MAX8)
            return 0;
        d->frames++;
        if (cb)
            cb(user, fp);
        return 1;
    }
    for (int k = 0; k < d->payload_syms; k++) {
        float v = (xtime(d, fp->pos + (uint32_t)(k * d->sps), d->frac) - d->dc) / d->level * (float)d->polarity;
        int8_t hard = v > 2.0f ? 3 : v > 0.0f ? 1 : v > -2.0f ? -1 : -3;
        fp->symbols[k] = hard;
        float e = v - (float)hard;
        nv += e * e;
        fp->soft[2 * k] = sat(-v * TERN_DEMOD_SOFT_SCALE);
        fp->soft[2 * k + 1] = sat((fabsf(v) - 2.0f) * TERN_DEMOD_SOFT_SCALE);
    }
    fp->noise_var = nv / (float)d->payload_syms;
    if (fp->noise_var > TERN_DEMOD_NOISE_MAX)
        return 0;
    d->frames++;
    if (cb)
        cb(user, fp);
    return 1;
}

void tern_demod_process(struct tern_demod *d, const float *in, size_t n,
                        tern_demod_cb cb, void *user)
{
    for (size_t i = 0; i < n; i++) {
        /* matched filter */
        /* each input is kept twice, ntaps apart: the newest ntaps inputs
         * then lie in one piece, and the loop needs no wrap */
        d->raw[d->raw_pos] = in[i];
        d->raw[d->raw_pos + d->ntaps] = in[i];
        const float *newest = d->raw + d->raw_pos + d->ntaps;
        float acc = 0.0f;
        for (int k = 0; k < d->ntaps; k++)
            acc += newest[-k] * d->taps[k];
        d->raw_pos = d->raw_pos + 1 == d->ntaps ? 0 : d->raw_pos + 1;
        d->x[d->written & (TERN_DEMOD_HIST - 1)] = acc;
        d->written++;
        uint32_t now = d->written - 1;
        if (now < (uint32_t)(TERN_SYNC_SYMBOLS * d->sps + 1))
            continue;

        if (!d->locked) {
            /* hunting on a coarser grid (tern_demod_hunt_step) */
            if (d->hunt_step > 1 && (now & 1u) != 0)
                continue;
            /* Preamble: alternating +3/-3. Seeing it arms the sync hunt
             * (SPEC §2.2); noise through a limiter-discriminator is full
             * scale and would otherwise produce false syncs all the time. */
            if (now >= (uint32_t)(TERN_DEMOD_PRE_SYMBOLS * d->sps)) {
                float pre = 0.0f, pe = 0.0f;
                for (int k = 0; k < TERN_DEMOD_PRE_SYMBOLS; k++) {
                    float v = xat(d, now - (uint32_t)(k * d->sps));
                    pre += (k & 1) ? -v : v;
                    pe += fabsf(v);
                }
                int like = 0;
                if (pe > 1e-6f && fabsf(pre) / pe >= TERN_DEMOD_PRE_MIN) {
                    /* the pattern is there: are its magnitudes alike? The
                     * mean of an alternating pattern is its DC */
                    float sum = 0.0f, m = 0.0f, var = 0.0f;
                    for (int k = 0; k < TERN_DEMOD_PRE_SYMBOLS; k++)
                        sum += xat(d, now - (uint32_t)(k * d->sps));
                    const float dc = sum / TERN_DEMOD_PRE_SYMBOLS;
                    for (int k = 0; k < TERN_DEMOD_PRE_SYMBOLS; k++)
                        m += fabsf(xat(d, now - (uint32_t)(k * d->sps)) - dc);
                    m /= TERN_DEMOD_PRE_SYMBOLS;
                    for (int k = 0; k < TERN_DEMOD_PRE_SYMBOLS; k++) {
                        const float e = fabsf(xat(d, now - (uint32_t)(k * d->sps)) - dc) - m;
                        var += e * e;
                    }
                    like = m > 1e-6f
                           && var / (TERN_DEMOD_PRE_SYMBOLS * m * m) <= TERN_DEMOD_PRE_SPREAD;
                }
                if (like) {
                    float lvl = pe / (TERN_DEMOD_PRE_SYMBOLS * 3.0f);
                    if (now >= d->armed_until) {
                        d->preambles++;
                        d->pre_level = lvl;
                    } else if (lvl > d->pre_level) {
                        d->pre_level = lvl;   /* symbol-centre phase gives the largest value */
                    }
                    d->armed_until = now + (uint32_t)(TERN_SAMPLE_RATE / 1000 * TERN_DEMOD_ARM_MS);
                }
            }
            int armed = now < d->armed_until;
            int type, pol;
            float raw, mean;
            float c = sync_corr(d, now, &type, &pol, &raw, &mean);
            if (!armed && c < TERN_DEMOD_LATE_NC)
                c = 0.0f;
            /* armed: the sync must be about as loud as the preamble; this
             * rejects the near-zero samples between the preamble's symbols */
            if (armed && raw < TERN_DEMOD_ACQ_LEVEL * TERN_SYNC_SYMBOLS * 3.0f * d->pre_level)
                c = 0.0f;
            if (c >= TERN_DEMOD_SYNC_MIN) {
                if (d->best_type < 0) {
                    d->best_first = now;
                    d->best_c = 0.0f;
                }
                if (raw > d->best_c) {
                    d->best_c = raw;
                    d->best_pos = now;
                    d->best_type = type;
                    d->best_pol = pol;
                }
            }
            /* Evaluate a peak one symbol after its first candidate sample,
             * so that a false candidate cannot hide a real sync behind it */
            if (d->best_type >= 0 && now >= d->best_first + (uint32_t)d->sps) {
                float mraw, mmean;
                int t2, p2;
                sync_corr(d, d->best_pos, &t2, &p2, &mraw, &mmean);
                int errs = sync_hard_errors(d, d->best_pos, d->best_type, d->best_pol, mmean);
                int max_errs = armed ? TERN_DEMOD_ACQ_ERRS : 0;
                /* without a preamble a sync word must also look like one */
                if (!armed && sync_spread(d, d->best_pos, mmean) > TERN_DEMOD_LATE_SPREAD)
                    errs = TERN_SYNC_SYMBOLS;
                /* an M17 word was just seen whole: the symbols after it are
                 * M17 payload, and only a Tern word without an error among
                 * them is taken for one */
                if (d->m_type >= 0 && errs > 0)
                    errs = TERN_SYNC_SYMBOLS;
                TRACE("w%d hunt: candidate pos %u type %d raw %.0f errs %d armed %d -> %s\n", (int)d->w, d->best_pos,
                      d->best_type, (double)mraw, errs, armed, errs <= max_errs ? "lock" : "drop");
                if (errs <= max_errs) {
                    d->locked = 1;
                    d->locks++;
                    d->sync_pos = d->best_pos;
                    d->polarity = d->best_pol;
                    d->dc = mmean;
                    d->level = mraw / (TERN_SYNC_SYMBOLS * 3.0f);
                    /* the sync symbols of an eight-level frame are the
                     * outer symbols of its alphabet */
                    if (type_eight(d, d->best_type))
                        d->level = mraw / (TERN_SYNC_SYMBOLS * 7.0f) * units8(d);
                    d->pending_type = d->best_type;
                    d->pending_errors = errs;
                    d->lost = 0;
                    d->confirmed = 0;
                    d->frac = 0.0f;
                    d->m_type = -1;
                }
                d->best_c = 0.0f;
                d->best_type = -1;
            }
            if (d->m17_on && !d->locked && now >= (uint32_t)(40 * d->sps)) {
                /* M17: a word of 8 symbols, right to the symbol and with like
                 * magnitudes. Eight symbols alone match noise and payload far
                 * too often, so the word needs company: the preamble right
                 * before an LSF word, or (late entry) the words one and two
                 * frames earlier. */
                float lv, dc;
                int e;
                const int t = m17_best(d, now, M17_HUNT, 0, TERN_DEMOD_M17_SPREAD, 1e-6f, &lv, &dc, &e);
                if (t >= 0) {
                    if (d->m_type < 0) {
                        d->m_first = now;
                        d->m_level = 0.0f;
                    }
                    if (lv > d->m_level) {
                        d->m_level = lv;
                        d->m_dc = dc;
                        d->m_pos = now;
                        d->m_type = t;
                    }
                }
                /* judged when a Tern word that began with these symbols would
                 * be complete */
                const int wait = (TERN_SYNC_SYMBOLS - TERN_M17_SYNC_SYMBOLS + 1) * d->sps;
                if (d->m_type >= 0 && now >= d->m_first + (uint32_t)wait) {
                    int ok = !tern_word_follows(d, d->m_pos);
                    if (ok && m17_after_preamble(d)) {
                        /* Behind a preamble comes an LSF, never a stream frame.
                         * What reads as the STREAM word there is the LSF word
                         * upside down: the discriminator inverts, and the
                         * demodulator knows it from now on. */
                        if (d->m_type == TERN_FT_M17_STREAM) {
                            d->m17_pol = -d->m17_pol;
                            d->m_type = TERN_FT_M17_LSF;
                        }
                    } else if (ok) {
                        ok = m17_word_before(d, 1) && m17_word_before(d, 2);
                    }
                    TRACE("m17 hunt: candidate pos %u type %d level %.0f armed %d -> %s\n", d->m_pos, d->m_type,
                          (double)d->m_level, d->m_pos < d->armed_until, ok ? "lock" : "drop");
                    if (ok) {
                        d->locked = 1;
                        d->locks++;
                        d->m17 = 1;
                        d->payload_syms = TERN_M17_PAYLOAD_SYMBOLS;
                        d->sync_pos = d->m_pos;
                        d->polarity = d->m17_pol;
                        d->dc = d->m_dc;
                        d->level = d->m_level;
                        d->pending_type = d->m_type;
                        d->pending_errors = 0;
                        d->lost = 0;
                        d->confirmed = 0;
                        d->frac = 0.0f;
                        d->best_c = 0.0f;
                        d->best_type = -1;
                    }
                    d->m_type = -1;
                }
            }
            continue;
        }

        /* Locked: wait for the whole frame plus the position of the next
         * sync, refine DC and level from the whole frame, check that sync,
         * then deliver the frame. A lock whose first frame is not followed
         * by a sync was noise and is dropped. */
        uint32_t frame_end = d->sync_pos + (uint32_t)(d->payload_syms * d->sps);
        uint32_t expect = d->sync_pos + (uint32_t)d->frame_samples;
        int win = d->sps / 2 + 2;
        /* M17: the symbols after the next word are looked at as well */
        const uint32_t beyond = d->m17 ? (uint32_t)((TERN_SYNC_SYMBOLS - TERN_M17_SYNC_SYMBOLS) * d->sps) : 0;
        if (now < frame_end || now < expect + (uint32_t)win + beyond)
            continue;
        if (d->pending_type >= 0) {
            /* sampling instant between the samples: the first frame sets it,
             * the following ones pull it (clock drift between two radios is
             * a few hundredths of a sample per frame) */
            const float tau = frame_timing(d);
            if (d->confirmed == 0)
                d->frac = tau;
            else
                d->frac += TERN_DEMOD_TIME_GAIN * (tau - d->frac);
            float dcf, lvf;
            frame_stats(d, d->frac, &dcf, &lvf);
            if (d->confirmed == 0) {
                d->dc = dcf;
                d->level = lvf;
            } else {
                d->dc = 0.5f * d->dc + 0.5f * dcf;
                d->level = 0.5f * d->level + 0.5f * lvf;
            }
        }
        float best = 0.0f, braw = 0.0f, bmean = 0.0f;
        uint32_t bpos = expect;
        int btype = -1, bpol = 1;
        int m17_found = 0, m17_errs = TERN_M17_SYNC_SYMBOLS;
        if (d->m17) {
            float blv = 0.0f;
            /* the next word is where the last one was, to a few samples */
            for (int o = -3; o <= 3; o++) {
                float lv, dc;
                int e = 0;
                const int t = m17_best(d, expect + (uint32_t)o, M17_TRACK, TERN_DEMOD_M17_TRACK_ERRS,
                                       2.0f * TERN_DEMOD_M17_SPREAD, 0.5f * d->level, &lv, &dc, &e);
                if (t == TERN_FT_M17_EOT && e > 0)
                    continue;               /* the end is taken on a whole word only */
                if (t >= 0 && lv > blv) {
                    blv = lv;
                    bpos = expect + (uint32_t)o;
                    btype = t;
                    m17_errs = e;
                }
            }
            m17_found = btype >= 0;
            if (m17_found && tern_word_follows(d, bpos)) {
                /* this is a Tern transmission after all */
                TRACE("m17 track: a Tern word at %u, unlock\n", bpos);
                tern_demod_unlock(d);
                continue;
            }
        }
        for (int o = -win; o <= win && !d->m17; o++) {
            int type, pol;
            float raw, mean;
            float c = sync_corr(d, expect + (uint32_t)o, &type, &pol, &raw, &mean);
            if (c >= TERN_DEMOD_SYNC_TRACK && raw > braw) {
                best = c;
                bpos = expect + (uint32_t)o;
                btype = type;
                bpol = pol;
                braw = raw;
                bmean = mean;
            }
        }
        (void)bmean;
        int errs, found;
        if (d->m17) {
            errs = m17_errs;
            found = m17_found;
        } else {
            errs = btype >= 0 ? sync_hard_errors(d, bpos, btype, bpol, d->dc) : 16;
            found = btype >= 0 && best >= TERN_DEMOD_SYNC_TRACK && errs <= TERN_DEMOD_TRACK_ERRS
                    && bpol == d->polarity;
        }
        TRACE("w%d track: expect %u best nc %.2f type %d pos %u errs %d pol %d/%d -> %s\n", (int)d->w, expect,
              (double)best, btype, bpos, errs, bpol, d->polarity, found ? "found" : "MISS");
        if (!found && d->confirmed == 0) {
            tern_demod_unlock(d);
            continue;
        }
        if (d->pending_type >= 0) {
            int was_end = d->pending_type == TERN_FT_END;
            int ok = deliver(d, cb, user);
            if (ok)
                d->last_type = d->pending_type;
            d->pending_type = -1;
            if (!ok) {
                /* noise where a frame should be: the signal is gone */
                tern_demod_unlock(d);
                continue;
            }
            if (was_end) {
                /* SPEC §5.5: the transmission ends with the END frame */
                tern_demod_unlock(d);
                continue;
            }
        }
        if (found && btype == TERN_FT_M17_EOT) {
            /* the end marker follows the last frame: say so and hunt again */
            struct tern_demod_frame *fp = &d->frame;
            fp->type = TERN_FT_M17_EOT;
            fp->pos = bpos + (uint32_t)d->sps;
            fp->sync_errors = errs;
            fp->confirmed = d->confirmed;
            fp->nsym = 0;
            fp->nsoft = 0;
            if (cb)
                cb(user, fp);
            tern_demod_unlock(d);
            continue;
        }
        if (found) {
            /* the instant itself has not jumped: what the whole position
             * moves, the fraction gives back */
            d->frac -= (float)(int32_t)(bpos - expect);
            d->sync_pos = bpos;
            d->pending_type = btype;
            d->pending_errors = errs;
            d->lost = 0;
            d->confirmed++;
        } else {
            d->missed++;
            d->sync_pos = expect;
            if (++d->lost >= TERN_DEMOD_LOST_MAX) {
                tern_demod_unlock(d);
                continue;
            }
            /* coast: the frame is still there, only its sync word was not
             * recognised; voice and data streams continue with the same type */
            if (d->m17) {
                d->pending_type = TERN_FT_M17_STREAM;
                d->pending_errors = TERN_M17_SYNC_SYMBOLS;
            } else if (d->last_type >= 0 && d->last_type != TERN_FT_HEAD && d->last_type != TERN_FT_END) {
                d->pending_type = d->last_type;
                d->pending_errors = 16;
            }
        }
    }
}
