/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "check.h"
#include "tern/conv.h"
#include "tern/frame.h"
#include "tern/modem.h"

/* every case runs twice: hunting on every sample, and on every second one
 * (tern_demod_hunt_step) */
static int hunt_step = 1;
static uint32_t rng = 777;
static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }

struct ctx {
    int frames;
    int bad;
    uint8_t info[8][TERN_CONV_MAX_INFO];
    size_t ninfo;
    enum tern_width w;
    int types[8];
    float last_level, last_dc;
};

static void cb(void *user, const struct tern_demod_frame *f)
{
    struct ctx *c = user;
    if (c->frames < 8) {
        uint8_t out[TERN_CONV_MAX_INFO];
        tern_frame_decode(c->w, f->soft, c->ninfo, out);
        if (memcmp(out, c->info[c->frames], c->ninfo) != 0 || (int)f->type != c->types[c->frames])
            c->bad++;
    }
    c->last_level = f->level;
    c->last_dc = f->dc;
    c->frames++;
}

/* Build preamble + 8 frames + flush, run through an impairment, demodulate. */
static int run_m17(enum tern_width w, float offset_hz, float ppm, int invert, float scale, int m17)
{
    struct tern_mod m;
    tern_mod_init(&m, w);
    struct ctx c = { 0 };
    c.w = w;
    c.ninfo = TERN_HEAD_BITS;   /* the END frame is the only four-level frame of the wide width */
    static float tx[200000];
    size_t n = tern_mod_preamble(&m, TERN_PREAMBLE_SYMBOLS, tx);
    for (int fidx = 0; fidx < 8; fidx++) {
        uint8_t chan[TERN_CODED_BITS_MAX];
        int8_t sym[TERN_SYMBOLS_WIDE];
        for (size_t i = 0; i < c.ninfo; i++) c.info[fidx][i] = rnd() & 1;
        c.types[fidx] = fidx == 0 ? TERN_FT_HEAD : fidx == 7 ? TERN_FT_END : TERN_FT_VOICE;
        tern_frame_encode(w, c.info[fidx], c.ninfo, chan);
        tern_frame_symbols(w, (enum tern_frame_type)c.types[fidx], chan, sym);
        n += tern_mod_symbols(&m, sym, w == TERN_WIDE ? TERN_SYMBOLS_WIDE : TERN_SYMBOLS_NARROW, tx + n);
    }
    n += tern_mod_flush(&m, tx + n);
    for (int i = 0; i < 4000; i++) tx[n++] = 0.0f;   /* carrier off: silence */
    /* impairments: offset, inversion, scale, sample rate error by linear interpolation */
    static float rx[200000];
    size_t nr = 0;
    double step = 1.0 + ppm * 1e-6, pos = 0.0;
    while (pos + 1 < (double)n) {
        size_t i0 = (size_t)pos;
        double fr = pos - (double)i0;
        float v = (float)((1 - fr) * tx[i0] + fr * tx[i0 + 1]);
        v = (v + offset_hz) * scale * (invert ? -1.0f : 1.0f);
        rx[nr++] = v;
        pos += step;
    }
    struct tern_demod d;
    tern_demod_init(&d, w);
    tern_demod_hunt_step(&d, hunt_step);
    if (m17)
        tern_demod_m17(&d, 1, 1);   /* hunting M17 as well changes nothing for Tern */
    /* feed in odd chunks */
    size_t i = 0;
    while (i < nr) {
        size_t k = 37 + (i % 101);
        if (i + k > nr) k = nr - i;
        tern_demod_process(&d, rx + i, k, cb, &c);
        i += k;
    }
    fprintf(stderr, "width %d offset %.0f ppm %.0f inv %d scale %.2f: frames %d bad %d missed %u level %.1f dc %.1f\n",
            w, (double)offset_hz, (double)ppm, invert, (double)scale, c.frames, c.bad, d.missed,
            (double)c.last_level, (double)c.last_dc);
    return c.frames == 8 && c.bad == 0;
}

static int run(enum tern_width w, float offset_hz, float ppm, int invert, float scale)
{
    return run_m17(w, offset_hz, ppm, invert, scale, 0) && run_m17(w, offset_hz, ppm, invert, scale, 1);
}

/* ---- M17 beside Tern (SPEC §6.1) ---- */
struct m17ctx {
    int frames, bad, eot, tern;
    int8_t sym[16][TERN_M17_PAYLOAD_SYMBOLS];
    int types[16];
    int first;                  /* index of the first frame expected (late entry) */
};

static void m17_cb(void *user, const struct tern_demod_frame *f)
{
    struct m17ctx *c = user;
    if ((int)f->type < TERN_FT_COUNT) { c->tern++; return; }
    if (f->type == TERN_FT_M17_EOT) { c->eot++; return; }
    if (c->frames == 0 && c->first < 0) {
        /* late entry: which frame is the first one delivered? */
        c->first = 0;
        for (int j = 0; j < 16; j++)
            if (memcmp(f->symbols, c->sym[j], TERN_M17_PAYLOAD_SYMBOLS) == 0)
                c->first = j;
    }
    const int k = c->first + c->frames;
    if (k >= 16 || f->nsym != TERN_M17_PAYLOAD_SYMBOLS || (int)f->type != c->types[k]
        || memcmp(f->symbols, c->sym[k], TERN_M17_PAYLOAD_SYMBOLS) != 0)
        c->bad++;
    /* the soft bits say the same as the symbols, in the M17 dibit order */
    for (int i = 0; i < TERN_M17_PAYLOAD_SYMBOLS && k < 16; i++) {
        const int s = c->sym[k][i];
        if ((f->soft[2 * i] > 0) != (s < 0) || (f->soft[2 * i + 1] > 0) != (s == 3 || s == -3)) { c->bad++; break; }
    }
    c->frames++;
}

static size_t m17_word(uint8_t word, int8_t *sym)
{
    for (int k = 0; k < TERN_M17_SYNC_SYMBOLS; k++)
        sym[k] = ((word >> (7 - k)) & 1) ? 3 : -3;
    return TERN_M17_SYNC_SYMBOLS;
}

/* An M17 transmission as the air carries it: preamble, LSF, stream frames,
 * end marker; payload symbols at random. skip: samples left out at the
 * start (late entry). */
static int told_pol = 0;     /* polarity told to the demodulator; 0: the true one */

static int run_stream(int nframes, size_t skip, float offset_hz, float ppm, int invert, float scale,
                      int on, float noise, struct m17ctx *out)
{
    static const int8_t levels[4] = { -3, -1, 1, 3 };
    struct tern_mod m;
    tern_mod_init(&m, TERN_NARROW);
    static struct m17ctx c;
    memset(&c, 0, sizeof(c));
    static float tx[200000], rx[200000];
    size_t n = tern_mod_preamble(&m, TERN_SYMBOLS_NARROW, tx);
    for (int f = 0; f <= nframes; f++) {
        int8_t sym[TERN_SYMBOLS_NARROW];
        c.types[f] = f == 0 ? TERN_FT_M17_LSF : TERN_FT_M17_STREAM;
        size_t k = m17_word(f == 0 ? TERN_M17_SYNC_LSF : TERN_M17_SYNC_STREAM, sym);
        for (int i = 0; i < TERN_M17_PAYLOAD_SYMBOLS; i++)
            sym[k + (size_t)i] = c.sym[f][i] = levels[rnd() & 3];
        n += tern_mod_symbols(&m, sym, TERN_SYMBOLS_NARROW, tx + n);
    }
    for (int r = 0; r < TERN_SYMBOLS_NARROW / TERN_M17_SYNC_SYMBOLS; r++) {
        int8_t sym[TERN_M17_SYNC_SYMBOLS];
        n += tern_mod_symbols(&m, sym, m17_word(TERN_M17_SYNC_EOT, sym), tx + n);
    }
    n += tern_mod_flush(&m, tx + n);
    for (int i = 0; i < 4000; i++) tx[n++] = 0.0f;
    size_t nr = 0;
    double step = 1.0 + ppm * 1e-6, pos = (double)skip;
    while (pos + 1 < (double)n) {
        size_t i0 = (size_t)pos;
        double fr = pos - (double)i0;
        float v = (float)((1 - fr) * tx[i0] + fr * tx[i0 + 1]);
        if (noise > 0.0f) {
            /* about Gaussian: twelve uniform numbers */
            float g = -6.0f;
            for (int j = 0; j < 12; j++) g += (float)(rnd() & 0xFFFF) / 65536.0f;
            v += g * noise;
        }
        rx[nr++] = (v + offset_hz) * scale * (invert ? -1.0f : 1.0f);
        pos += step;
    }
    c.first = skip == 0 ? 0 : -1;   /* late entry: found from the first frame delivered */
    struct tern_demod d;
    tern_demod_init(&d, TERN_NARROW);
    tern_demod_hunt_step(&d, hunt_step);
    tern_demod_m17(&d, on, told_pol ? told_pol : invert ? -1 : 1);
    size_t i = 0;
    while (i < nr) {
        size_t k = 41 + (i % 97);
        if (i + k > nr) k = nr - i;
        tern_demod_process(&d, rx + i, k, m17_cb, &c);
        i += k;
    }
    fprintf(stderr, "m17 skip %zu offset %.0f ppm %.0f inv %d scale %.2f noise %.0f on %d: frames %d bad %d eot %d tern %d locks %u missed %u\n",
            skip, (double)offset_hz, (double)ppm, invert, (double)scale, (double)noise, on, c.frames, c.bad,
            c.eot, c.tern, d.locks, d.missed);
    *out = c;
    return 1;
}

/* Noise alone, as loud as a discriminator without a carrier: nothing is
 * delivered, neither as Tern nor as M17. */
static int noise_stays_quiet(void)
{
    static struct m17ctx c;
    memset(&c, 0, sizeof(c));
    struct tern_demod d;
    tern_demod_init(&d, TERN_NARROW);
    tern_demod_hunt_step(&d, hunt_step);
    tern_demod_m17(&d, 1, 1);
    static float buf[4800];
    for (int block = 0; block < 600; block++) {          /* one minute */
        for (int i = 0; i < 4800; i++) {
            float g = -6.0f;
            for (int j = 0; j < 12; j++) g += (float)(rnd() & 0xFFFF) / 65536.0f;
            buf[i] = g * 4000.0f;
        }
        tern_demod_process(&d, buf, 4800, m17_cb, &c);
    }
    fprintf(stderr, "noise: frames %d tern %d eot %d locks %u\n", c.frames, c.tern, c.eot, d.locks);
    return c.frames == 0 && c.tern == 0 && c.eot == 0;
}

static void all(void)
{
    struct m17ctx m;
    /* the whole transmission: LSF and six stream frames, then the end marker */
    CHECK(run_stream(6, 0, 0, 0, 0, 1.0f, 1, 0, &m) && m.frames == 7 && m.bad == 0 && m.eot == 1 && m.tern == 0);
    CHECK(run_stream(6, 0, 600, 30, 0, 0.4f, 1, 0, &m) && m.frames == 7 && m.bad == 0 && m.eot == 1 && m.tern == 0);
    CHECK(run_stream(6, 0, -500, -40, 1, 2.0f, 1, 0, &m) && m.frames == 7 && m.bad == 0 && m.eot == 1 && m.tern == 0);
    /* with noise the symbols need not all be right, the frames are all there */
    CHECK(run_stream(6, 0, 0, 0, 0, 1.0f, 1, 500.0f, &m) && m.frames == 7 && m.eot == 1 && m.tern == 0);
    /* late entry, two and a half frames in: the third sync word locks, so
     * the frames from the fifth on arrive (LSF 0, stream 1 to 8) */
    CHECK(run_stream(8, 4800, 200, 20, 0, 1.0f, 1, 0, &m) && m.frames == 5 && m.first == 4 && m.bad == 0
          && m.eot == 1 && m.tern == 0);
    /* told the wrong polarity: the LSF word behind the preamble puts it right */
    told_pol = 1;
    CHECK(run_stream(6, 0, 300, 10, 1, 1.0f, 1, 0, &m) && m.frames == 7 && m.bad == 0 && m.eot == 1 && m.tern == 0);
    told_pol = -1;
    CHECK(run_stream(6, 0, 0, 0, 0, 1.0f, 1, 300.0f, &m) && m.frames == 7 && m.eot == 1 && m.tern == 0);
    told_pol = 0;
    /* not asked for: nothing */
    CHECK(run_stream(6, 0, 0, 0, 0, 1.0f, 0, 0, &m) && m.frames == 0 && m.eot == 0 && m.tern == 0);
    CHECK(noise_stays_quiet());
    CHECK(run(TERN_NARROW, 0, 0, 0, 1.0f));
    CHECK(run(TERN_NARROW, 500, 30, 0, 1.0f));
    CHECK(run(TERN_NARROW, -700, -40, 1, 0.37f));
    CHECK(run(TERN_WIDE, 0, 0, 0, 1.0f));
    CHECK(run(TERN_WIDE, 900, 50, 1, 2.5f));
}

int main(void)
{
    for (hunt_step = 1; hunt_step <= 2; hunt_step++)
        all();
    return CHECK_DONE();
}
