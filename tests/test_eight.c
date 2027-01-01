/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

/* The eight-level formats and the profiles P12, Q12 and Q25
 * (SPEC.md §2.1, §3, §4, §6): symbol mapping, interleaver, frame coding,
 * modem and link layer. */
#include <math.h>
#include <string.h>
#include "check.h"
#include "tern/conv.h"
#include "tern/frame.h"
#include "tern/interleave.h"
#include "tern/link.h"
#include "tern/modem.h"

static uint32_t rng = 4242;
static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }

static void mapping(void)
{
    /* every tribit has its own level; neighbouring levels differ in one bit */
    static const int8_t levels[8] = { -7, -5, -3, -1, 1, 3, 5, 7 };
    uint8_t bits[24];
    int8_t back[8];
    tern_symbols8_to_bits(levels, 8, bits);
    tern_bits_to_symbols8(bits, 24, back);
    CHECK(memcmp(levels, back, 8) == 0);
    for (int i = 0; i + 1 < 8; i++) {
        int diff = 0;
        for (int b = 0; b < 3; b++) diff += bits[3 * i + b] != bits[3 * (i + 1) + b];
        CHECK_EQ(diff, 1);
    }
    /* the first bit is the sign, as in the four-level alphabet */
    for (int i = 0; i < 8; i++) CHECK_EQ(bits[3 * i], levels[i] < 0);
    /* the sync symbols are the outer symbols of the alphabet */
    uint8_t chan[TERN_CODED_BITS_NARROW8] = { 0 };
    int8_t sym[TERN_SYMBOLS_NARROW];
    tern_frame_symbols(TERN_NARROW8, TERN_FT_VOICE_Q12, chan, sym);
    for (int i = 0; i < TERN_SYNC_SYMBOLS; i++)
        CHECK_EQ(sym[i], ((TERN_SYNC_VOICE_Q12 >> (15 - i)) & 1) ? 7 : -7);
    CHECK_EQ(sym[TERN_SYNC_SYMBOLS], 1);
}

static void sizes(void)
{
    CHECK_EQ(tern_coded_bits(TERN_NARROW8), 528);
    CHECK_EQ(tern_profile_codec_bits(TERN_PROFILE_Q12), 400);
    CHECK_EQ(tern_profile_voice_bits(TERN_PROFILE_Q12), 416);
    CHECK(tern_profile_width(TERN_PROFILE_Q12) == TERN_NARROW8);
    CHECK(tern_profile_frame_type(TERN_PROFILE_Q12) == TERN_FT_VOICE_Q12);
    CHECK_EQ(tern_frame_type_profile(TERN_FT_VOICE_Q12), TERN_PROFILE_Q12);
    CHECK_EQ(tern_frame_rate_inv(TERN_NARROW8, 416), TERN_RATE_HALF);
    CHECK_EQ(tern_profile_codec_bits(TERN_PROFILE_P12), 320);
    CHECK_EQ(tern_profile_voice_bits(TERN_PROFILE_P12), 336);
    CHECK(tern_profile_width(TERN_PROFILE_P12) == TERN_NARROW8);
    CHECK_EQ(tern_frame_type_profile(TERN_FT_VOICE_P12), TERN_PROFILE_P12);
    CHECK_EQ(tern_frame_rate_inv(TERN_NARROW8, 336), TERN_RATE_HALF);
    CHECK_EQ(tern_coded_bits(TERN_WIDE8), 1104);
    CHECK_EQ(tern_profile_codec_bits(TERN_PROFILE_Q25), 640);
    CHECK_EQ(tern_profile_voice_bits(TERN_PROFILE_Q25), 656);
    CHECK(tern_profile_width(TERN_PROFILE_Q25) == TERN_WIDE8);
    CHECK_EQ(tern_frame_type_profile(TERN_FT_VOICE_Q25), TERN_PROFILE_Q25);
    CHECK_EQ(tern_frame_rate_inv(TERN_WIDE8, 656), TERN_RATE_HALF);
    CHECK(tern_width_wide(TERN_WIDE8) && tern_width_eight(TERN_WIDE8) && !tern_width_wide(TERN_NARROW8)
          && tern_width_eight(TERN_NARROW8) && !tern_width_eight(TERN_WIDE) && !tern_width_eight(TERN_NARROW));
    /* the interleavers are permutations of the 528 and the 1104 bits */
    static const enum tern_width eights[2] = { TERN_NARROW8, TERN_WIDE8 };
    for (int e = 0; e < 2; e++) {
        static uint8_t seen[TERN_CODED_BITS_WIDE8];
        const unsigned n = tern_coded_bits(eights[e]);
        memset(seen, 0, sizeof(seen));
        for (unsigned i = 0; i < n; i++) {
            const unsigned p = tern_interleave_pos(eights[e], i);
            CHECK(p < n);
            if (p < n) seen[p]++;
        }
        for (unsigned i = 0; i < n; i++) CHECK_EQ(seen[i], 1);
    }
    /* the words differ from every other in at least 6 places, inverted too */
    static const int words[3] = { TERN_FT_VOICE_Q12, TERN_FT_VOICE_Q25, TERN_FT_VOICE_P12 };
    for (int e = 0; e < 3; e++) {
        for (int t = 0; t < TERN_FT_COUNT; t++) {
            if (t == words[e]) continue;
            const unsigned x = (unsigned)(tern_sync_word((enum tern_frame_type)t)
                                          ^ tern_sync_word((enum tern_frame_type)words[e]));
            int d = 0;
            for (int b = 0; b < 16; b++) d += (x >> b) & 1;
            CHECK(d >= 6 && 16 - d >= 6);
        }
    }
}

/* Coded frame through hard decisions without a channel */
static void coding(enum tern_width w, unsigned profile)
{
    static uint8_t info[656], out[656], chan[TERN_CODED_BITS_WIDE8], bits[TERN_CODED_BITS_WIDE8];
    static int8_t sym[TERN_SYMBOLS_WIDE], soft[TERN_CODED_BITS_WIDE8];
    const unsigned ninfo = tern_profile_voice_bits(profile), n = tern_coded_bits(w);
    for (unsigned i = 0; i < ninfo; i++) info[i] = rnd() & 1;
    tern_frame_encode(w, info, ninfo, chan);
    tern_frame_symbols(w, tern_profile_frame_type(profile), chan, sym);
    CHECK(sym[0] == 7 || sym[0] == -7);
    tern_symbols8_to_bits(sym + TERN_SYNC_SYMBOLS, n / 3, bits);
    CHECK(memcmp(bits, chan, n) == 0);
    for (unsigned i = 0; i < n; i++) soft[i] = bits[i] ? 60 : -60;
    CHECK(tern_frame_decode(w, soft, ninfo, out) >= 0);
    CHECK(memcmp(info, out, ninfo) == 0);
}

/* A voice transmission in the profile through the link layer and the modem */
struct lctx {
    int heads, voices, good, oks, ends, wrong;
    unsigned profile, bytes;
    enum tern_width w;
    uint8_t codec[16][TERN_CODEC_BYTES_MAX];
};

static struct tern_rx rx;
static struct lctx *lc;

static void on_ev(void *user, const struct tern_rx_ev *ev)
{
    struct lctx *c = user;
    if (ev->type == TERN_RX_HEAD) {
        c->heads++;
        if (ev->head->profile != c->profile) c->wrong++;
    } else if (ev->type == TERN_RX_VOICE) {
        if (ev->w != c->w || ev->profile != c->profile || ev->codec_bytes != c->bytes) c->wrong++;
        c->oks += ev->ok != 0;
        if (ev->ok && c->voices < 16 && memcmp(ev->codec, c->codec[c->voices], c->bytes) == 0) c->good++;
        c->voices++;
    } else if (ev->type == TERN_RX_END) {
        c->ends++;
    }
}

static void on_frame(void *user, const struct tern_demod_frame *f)
{
    (void)user;
    if (f->type == TERN_FT_VOICE_Q12 || f->type == TERN_FT_VOICE_P12) {
        if (f->nsoft != TERN_CODED_BITS_NARROW8 || f->nsym != TERN_PAYLOAD_SYMBOLS_NARROW) lc->wrong++;
    } else if (f->type == TERN_FT_VOICE_Q25) {
        if (f->nsoft != TERN_CODED_BITS_WIDE8 || f->nsym != TERN_PAYLOAD_SYMBOLS_WIDE) lc->wrong++;
    } else if (f->nsoft != 2 * f->nsym) {
        lc->wrong++;
    }
    tern_rx_frame(&rx, f, on_ev, lc);
}

/* offset in Hz, clock error in ppm, inversion, any linear scale; skip: the
 * receiver starts this many samples into the transmission (late entry);
 * dev8: Hz for the symbol +1 at the sender, 0 as specified */
static int transmission_in(unsigned profile, float offset_hz, float ppm, int invert, float scale, size_t skip,
                           float dev8, int hunt_step);

static int transmission(float offset_hz, float ppm, int invert, float scale, size_t skip, float dev8,
                        int hunt_step)
{
    return transmission_in(TERN_PROFILE_Q12, offset_hz, ppm, invert, scale, skip, dev8, hunt_step);
}

/* profile: one of the narrow eight-level profiles */
static int transmission_in(unsigned profile, float offset_hz, float ppm, int invert, float scale, size_t skip,
                           float dev8, int hunt_step)
{
    const unsigned bytes = tern_profile_codec_bits(profile) / 8;
    static float tx[120000], in[120000];
    struct tern_tx t;
    struct tern_mod m;
    struct tern_demod d;
    struct lctx c;
    struct tern_head h = { 0 };
    memset(&c, 0, sizeof(c));
    c.profile = profile;
    c.bytes = bytes;
    c.w = TERN_NARROW8;
    lc = &c;
    h.src = tern_call_encode("DO1XX");
    h.dst = TERN_ADDR_ALL;
    h.kind = TERN_KIND_VOICE;
    h.profile = (uint8_t)profile;
    h.caps = TERN_CAP_EIGHT;
    h.quality = TERN_QUALITY_UNKNOWN;
    tern_tx_start(&t, &h);
    tern_mod_init(&m, TERN_NARROW8);
    if (dev8 > 0.0f) tern_mod_dev8(&m, dev8);
    size_t n = 0;
    int sent = 0, eight = 0, four = 0;
    for (;;) {
        int8_t sym[TERN_SYMBOLS_WIDE];
        enum tern_width w;
        const uint8_t *codec = NULL;
        if (tern_tx_wants_codec(&t) && sent < 16) {
            for (unsigned i = 0; i < bytes; i++) c.codec[sent][i] = (uint8_t)rnd();
            codec = c.codec[sent++];
            if (sent == 16) tern_tx_end(&t);
        }
        const size_t ns = tern_tx_next(&t, codec, sym, &w);
        if (ns == 0) break;
        CHECK_EQ(ns, TERN_SYMBOLS_NARROW);
        if (w == TERN_NARROW8) {
            eight++;
            n += tern_mod_symbols8(&m, sym, ns, tx + n);
        } else {
            four++;
            CHECK(w == TERN_NARROW);
            n += tern_mod_symbols(&m, sym, ns, tx + n);
        }
    }
    /* two frames of preamble, two heads and the END frame have four levels */
    CHECK_EQ(eight, 16);
    CHECK_EQ(four, 5);
    n += tern_mod_flush(&m, tx + n);
    for (int i = 0; i < 4000; i++) tx[n++] = 0.0f;
    size_t nr = 0;
    double step = 1.0 + (double)ppm * 1e-6, pos = (double)skip;
    while (pos + 1 < (double)n) {
        const size_t i0 = (size_t)pos;
        const double fr = pos - (double)i0;
        const float v = (float)((1 - fr) * (double)tx[i0] + fr * (double)tx[i0 + 1]);
        in[nr++] = (v + offset_hz) * scale * (invert ? -1.0f : 1.0f);
        pos += step;
    }
    tern_demod_init(&d, TERN_NARROW);
    tern_demod_hunt_step(&d, hunt_step);
    tern_rx_init(&rx);
    for (size_t i = 0; i < nr;) {
        size_t k = 41 + (i % 97);
        if (i + k > nr) k = nr - i;
        tern_demod_process(&d, in + i, k, on_frame, NULL);
        i += k;
    }
    fprintf(stderr, "offset %.0f ppm %.0f inv %d scale %.2f skip %u dev8 %.0f hunt %d: heads %d voices %d good %d ends %d wrong %d\n",
            (double)offset_hz, (double)ppm, invert, (double)scale, (unsigned)skip, (double)dev8, hunt_step,
            c.heads, c.voices, c.good, c.ends, c.wrong);
    if (skip == 0)
        return c.heads >= 1 && c.voices == 16 && c.good == 16 && c.ends == 1 && c.wrong == 0;
    /* late entry: every frame from the lock on with a good checksum, and the end */
    return c.voices >= 8 && c.oks == c.voices && c.ends == 1 && c.wrong == 0;
}

/* Q25: preamble and heads narrow, then the switch frame, the VOICE frames
 * of eight levels and the END frame in the wide width. The wide demodulator
 * hears the signal from the switch frame on, as a receiver's does. */
static int transmission_wide(float offset_hz, float ppm, int invert, float scale)
{
    static float tx[120000], in[120000];
    struct tern_tx t;
    struct tern_mod mn, mw;
    static struct tern_demod dn, dw;
    static struct lctx c;
    struct tern_head h = { 0 };
    memset(&c, 0, sizeof(c));
    c.profile = TERN_PROFILE_Q25;
    c.bytes = 80;
    c.w = TERN_WIDE8;
    lc = &c;
    h.src = tern_call_encode("DO1XX");
    h.dst = TERN_ADDR_ALL;
    h.kind = TERN_KIND_VOICE;
    h.profile = TERN_PROFILE_Q25;
    h.caps = TERN_CAP_EIGHT | TERN_CAP_WIDE;
    h.quality = TERN_QUALITY_UNKNOWN;
    tern_tx_start(&t, &h);
    tern_mod_init(&mn, TERN_NARROW);
    tern_mod_init(&mw, TERN_WIDE8);
    size_t n = 0, switch_at = 0;
    int sent = 0, eight = 0, wide4 = 0, narrow = 0;
    for (;;) {
        static int8_t sym[TERN_SYMBOLS_WIDE];
        enum tern_width w;
        const uint8_t *codec = NULL;
        if (tern_tx_wants_codec(&t) && sent < 16) {
            for (int i = 0; i < 80; i++) c.codec[sent][i] = (uint8_t)rnd();
            codec = c.codec[sent++];
            if (sent == 16) tern_tx_end(&t);
        }
        const size_t ns = tern_tx_next(&t, codec, sym, &w);
        if (ns == 0) break;
        if (tern_width_wide(w) && switch_at == 0) {
            n += tern_mod_flush(&mn, tx + n);
            switch_at = n;
        }
        if (w == TERN_WIDE8) {
            eight++;
            CHECK_EQ(ns, TERN_SYMBOLS_WIDE);
            n += tern_mod_symbols8(&mw, sym, ns, tx + n);
        } else if (w == TERN_WIDE) {
            wide4++;
            n += tern_mod_symbols(&mw, sym, ns, tx + n);
        } else {
            narrow++;
            CHECK(w == TERN_NARROW);
            n += tern_mod_symbols(&mn, sym, ns, tx + n);
        }
    }
    /* two frames of preamble and two heads narrow; switch frame and END wide with four levels */
    CHECK_EQ(narrow, 4);
    CHECK_EQ(wide4, 2);
    CHECK_EQ(eight, 16);
    n += tern_mod_flush(&mw, tx + n);
    for (int i = 0; i < 4000; i++) tx[n++] = 0.0f;
    size_t nr = 0;
    double step = 1.0 + (double)ppm * 1e-6, pos = 0.0;
    while (pos + 1 < (double)n) {
        const size_t i0 = (size_t)pos;
        const double fr = pos - (double)i0;
        const float v = (float)((1 - fr) * (double)tx[i0] + fr * (double)tx[i0 + 1]);
        in[nr++] = (v + offset_hz) * scale * (invert ? -1.0f : 1.0f);
        pos += step;
    }
    tern_demod_init(&dn, TERN_NARROW);
    tern_demod_init(&dw, TERN_WIDE);
    tern_rx_init(&rx);
    size_t from = (size_t)((double)switch_at / step);
    tern_demod_process(&dn, in, from, on_frame, NULL);
    for (size_t i = from; i < nr;) {
        size_t k = 41 + (i % 97);
        if (i + k > nr) k = nr - i;
        tern_demod_process(&dw, in + i, k, on_frame, NULL);
        i += k;
    }
    fprintf(stderr, "Q25 offset %.0f ppm %.0f inv %d scale %.2f: heads %d voices %d good %d ends %d wrong %d\n",
            (double)offset_hz, (double)ppm, invert, (double)scale, c.heads, c.voices, c.good, c.ends, c.wrong);
    return c.heads >= 1 && c.voices == 16 && c.good == 16 && c.ends == 1 && c.wrong == 0;
}

static void quality(void)
{
    /* the same noise in Hz gives the same quality byte in both alphabets */
    const float u = TERN_DEV_UNIT_NARROW8 / TERN_DEV_INNER_NARROW;
    CHECK_EQ(tern_quality_byte(0.05f, TERN_NARROW), tern_quality_byte(0.05f / (u * u), TERN_NARROW8));
    CHECK_EQ(tern_quality_byte(0.05f, TERN_NARROW8) >> 6, 0);
    CHECK_EQ(tern_quality_byte(0.05f, TERN_WIDE8) >> 6, 1);
}

int main(void)
{
    mapping();
    sizes();
    coding(TERN_NARROW8, TERN_PROFILE_Q12);
    coding(TERN_WIDE8, TERN_PROFILE_Q25);
    coding(TERN_NARROW8, TERN_PROFILE_P12);
    CHECK(transmission_in(TERN_PROFILE_P12, 0, 0, 0, 1.0f, 0, 0, 1));
    CHECK(transmission_in(TERN_PROFILE_P12, -600, 20, 1, 0.01f, 0, 0, 2));
    CHECK(transmission_in(TERN_PROFILE_P12, 200, 0, 0, 1.0f, 48000 * 9 / 25, 0, 1));
    CHECK(transmission_wide(0, 0, 0, 1.0f));
    CHECK(transmission_wide(900, 20, 0, 1.0f));
    CHECK(transmission_wide(-900, -20, 1, 0.02f));
    quality();
    for (int hunt = 1; hunt <= 2; hunt++) {
        CHECK(transmission(0, 0, 0, 1.0f, 0, 0, hunt));
        CHECK(transmission(600, 0, 0, 1.0f, 0, 0, hunt));
        CHECK(transmission(-600, 20, 1, 0.01f, 0, 0, hunt));
        CHECK(transmission(300, -20, 0, 37.0f, 0, 0, hunt));
        /* the sender's eight-level deviation 8 % off */
        CHECK(transmission(0, 0, 0, 1.0f, 0, 360.0f, hunt));
        CHECK(transmission(0, 0, 0, 1.0f, 0, 420.0f, hunt));
        /* late entry in the middle of the voice frames */
        CHECK(transmission(200, 0, 0, 1.0f, 48000 * 9 / 25, 0, hunt));
    }
    return CHECK_DONE();
}
