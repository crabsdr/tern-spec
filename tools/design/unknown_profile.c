/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

/* What does a receiver make of speech in a profile it does not know?
 * (SPEC §7.2.)
 *
 * Builds transmissions whose head names a voice profile that lib/tern does
 * not have, with voice frames under a sync word that is not in SPEC §3.2 and
 * random payload symbols, and hands them to the demodulator and the link
 * layer as they are. Counts what comes out: the receiver decodes the heads,
 * loses the sync three frames later and hunts on inside the transmission,
 * where pieces of payload look like a sync word now and then. Clean signal,
 * or with white noise on the discriminator signal (no channel model: this is
 * about what is delivered, not about a threshold).
 *
 * Not built by CMake: it is meant to be built against the library of any
 * commit, to compare receivers.
 *
 *   cc -O2 -Ilib/tern/include -o build/unknown_profile \
 *      tools/design/unknown_profile.c lib/tern/src/[!m]*.c lib/tern/src/modem.c -lm
 *   build/unknown_profile [transmissions] [voice frames] [noise in Hz rms]
 *      [sync word, hex] [profile] [M17 polarity of the receiver, 1 or -1]
 *
 * Without arguments: 2000 transmissions of 100 voice frames (8000 s of
 * speech), no noise, the word 0xEE12 (it keeps the distances of SPEC §3.2
 * to the words in use, tools/design/sync_search.py), profile 7.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tern/frame.h"
#include "tern/link.h"
#include "tern/modem.h"

static uint64_t rs = 0x9E3779B97F4A7C15ULL;
static double urand(void)
{
    rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17;
    return (double)(rs >> 11) / 9007199254740992.0;
}
static double grand(void)
{
    double u1 = urand(), u2 = urand();
    if (u1 < 1e-300) u1 = 1e-300;
    return sqrt(-2.0 * log(u1)) * cos(2 * 3.14159265358979323846 * u2);
}

struct count {
    struct tern_rx rx;
    int frames[32];             /* from the demodulator, by type */
    int heads, heads_named, voice, voice_ok, data, text, ends;
    unsigned profile;
};

static void on_ev(void *user, const struct tern_rx_ev *ev)
{
    struct count *c = user;
    switch (ev->type) {
    case TERN_RX_HEAD:
        c->heads++;
        c->heads_named += ev->head->kind == TERN_KIND_VOICE && ev->head->profile == c->profile;
        break;
    case TERN_RX_VOICE: c->voice++; c->voice_ok += ev->ok; break;
    case TERN_RX_DATA: c->data++; break;
    case TERN_RX_TEXT: c->text++; break;
    case TERN_RX_END: c->ends++; break;
    }
}

static void on_frame(void *user, const struct tern_demod_frame *f)
{
    struct count *c = user;
    c->frames[(int)f->type & 31]++;
    tern_rx_frame(&c->rx, f, on_ev, c);
}

int main(int argc, char **argv)
{
    const int ntx = argc > 1 ? atoi(argv[1]) : 2000;
    const int nframes = argc > 2 ? atoi(argv[2]) : 100;
    const double noise = argc > 3 ? atof(argv[3]) : 0.0;
    const unsigned word = argc > 4 ? (unsigned)strtoul(argv[4], NULL, 16) : 0xEE12;
    const unsigned profile = argc > 5 ? (unsigned)atoi(argv[5]) : 7;
    const int m17_pol = argc > 6 ? atoi(argv[6]) : 1;
    static float s[400000];
    static struct count c;
    struct tern_demod d;
    if (nframes < 1 || nframes > 180 || profile > 15) {
        fprintf(stderr, "1 to 180 voice frames, profile 0 to 15\n");
        return 2;
    }
    if (tern_profile_codec_bits(profile) != 0)
        fprintf(stderr, "note: this library knows profile %u\n", profile);
    c.profile = profile;
    tern_demod_init(&d, TERN_NARROW);
    tern_demod_m17(&d, 1, m17_pol);     /* as the radios run it (SPEC §6.1) */
    tern_rx_init(&c.rx);
    for (int t = 0; t < ntx; t++) {
        struct tern_mod m;
        struct tern_head h = { 0 };
        uint8_t info[TERN_HEAD_BITS], chan[TERN_CODED_BITS_MAX];
        int8_t sym[TERN_SYMBOLS_NARROW];
        size_t n = 0;
        tern_mod_init(&m, TERN_NARROW);
        for (int i = 0; i < 2400; i++) s[n++] = 0;
        n += tern_mod_preamble(&m, TERN_PREAMBLE_SYMBOLS, s + n);
        h.src = tern_call_encode("DO1XX"); h.dst = TERN_ADDR_ALL; h.version = TERN_SPEC_VERSION;
        h.kind = TERN_KIND_VOICE; h.profile = (uint8_t)profile; h.number = (uint8_t)t;
        h.quality = TERN_QUALITY_UNKNOWN;
        tern_head_pack(&h, info);
        tern_frame_encode(TERN_NARROW, info, TERN_HEAD_BITS, chan);
        tern_frame_symbols(TERN_NARROW, TERN_FT_HEAD, chan, sym);
        n += tern_mod_symbols(&m, sym, TERN_SYMBOLS_NARROW, s + n);
        n += tern_mod_symbols(&m, sym, TERN_SYMBOLS_NARROW, s + n);
        for (int k = 0; k < nframes; k++) {
            /* whitened coded bits are as good as random ones */
            for (int i = 0; i < TERN_CODED_BITS_NARROW; i++) chan[i] = urand() < 0.5;
            for (int i = 0; i < TERN_SYNC_SYMBOLS; i++)
                sym[i] = ((word >> (15 - i)) & 1) ? 3 : -3;
            tern_bits_to_symbols(chan, TERN_CODED_BITS_NARROW, sym + TERN_SYNC_SYMBOLS);
            n += tern_mod_symbols(&m, sym, TERN_SYMBOLS_NARROW, s + n);
        }
        tern_frame_encode(TERN_NARROW, info, TERN_HEAD_BITS, chan);
        tern_frame_symbols(TERN_NARROW, TERN_FT_END, chan, sym);
        n += tern_mod_symbols(&m, sym, TERN_SYMBOLS_NARROW, s + n);
        n += tern_mod_flush(&m, s + n);
        for (int i = 0; i < 9600; i++) s[n++] = 0;
        if (noise > 0.0)
            for (size_t i = 0; i < n; i++) s[i] += (float)(noise * grand());
        /* in blocks of 20 ms, and the link layer is told when the demodulator
         * lets go, as a radio does */
        for (size_t at = 0; at < n; at += 960) {
            const int was = d.locked;
            tern_demod_process(&d, s + at, n - at < 960 ? n - at : 960, on_frame, &c);
            if (was && !d.locked)
                tern_rx_lost(&c.rx, on_ev, &c);
        }
    }
    printf("%d transmissions: preamble, 2 heads naming profile %u, %d voice frames with the sync word 0x%04X, END;"
           " noise %.0f Hz rms, M17 polarity %d\n", ntx, profile, nframes, word, noise, m17_pol);
    printf("demodulator delivered: HEAD %d (sent %d), END %d (sent %d), VOICE L12 %d, C12 %d, O12 %d, O25 %d,"
           " DATA %d, DATA fast %d, DATA long %d, M17 LSF %d, STREAM %d, EOT %d\n",
           c.frames[TERN_FT_HEAD], 2 * ntx, c.frames[TERN_FT_END], ntx,
           c.frames[TERN_FT_VOICE], 0, c.frames[TERN_FT_VOICE_HDN], 0,
           c.frames[TERN_FT_DATA], c.frames[TERN_FT_DATA_FAST], c.frames[TERN_FT_DATA_LONG],
           c.frames[TERN_FT_M17_LSF], c.frames[TERN_FT_M17_STREAM], c.frames[TERN_FT_M17_EOT]);
    printf("link layer reported: heads %d (of them speech in profile %u: %d), voice frames %d (checksum good or"
           " none: %d), data frames %d, texts %d\n",
           c.heads, profile, c.heads_named, c.voice, c.voice_ok, c.data, c.text);
    return 0;
}
