/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

/* Transmitter -> modem -> demodulator -> receiver, clean channel, with a
 * text in the side channel and a late entry. 100 frames: the text needs
 * five side channel blocks of 18 frames (SPEC §5.3). */
#include <stdlib.h>
#include <string.h>
#include "check.h"
#include "tern/link.h"

static uint32_t rng = 4242;
static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }

struct ctx {
    int heads, voice, voice_ok, texts, ends, vias, via_before_head;
    struct tern_via via;
    char text[TERN_TEXT_MAX + 1];
    uint64_t src;
    unsigned profile;
    uint8_t codec_ref[64][64];
    int codec_match;
    const uint8_t *last_codec;      /* payload of the last voice event */
    size_t last_bytes;
    struct tern_rx rx;
};

static void on_ev(void *user, const struct tern_rx_ev *ev)
{
    struct ctx *c = user;
    switch (ev->type) {
    case TERN_RX_HEAD: c->heads++; c->src = ev->head->src; c->profile = ev->profile; break;
    case TERN_RX_VOICE:
        if (ev->ok && c->voice < 64 && memcmp(ev->codec, c->codec_ref[c->voice], ev->codec_bytes) == 0)
            c->codec_match++;
        c->last_codec = ev->codec; c->last_bytes = ev->codec_bytes;
        c->voice++; c->voice_ok += ev->ok; break;
    case TERN_RX_TEXT: c->texts++; strncpy(c->text, ev->text, TERN_TEXT_MAX); break;
    case TERN_RX_VIA:
        c->vias++; c->via = *ev->via;
        if (!ev->head_valid) c->via_before_head++;
        break;
    case TERN_RX_END: c->ends++; break;
    default: break;
    }
}

static void on_frame(void *user, const struct tern_demod_frame *f)
{
    struct ctx *c = user;
    tern_rx_frame(&c->rx, f, on_ev, c);
}

static int run_via(unsigned profile, int late_entry, int nframes, const char *text,
                   const struct tern_via *via, struct ctx *out);

static int run(unsigned profile, int late_entry, int nframes)
{
    static struct ctx c;
    return run_via(profile, late_entry, nframes, "Hello from the coast, Tern test 73", NULL, &c)
           && c.vias == 0;
}

static int run_via(unsigned profile, int late_entry, int nframes, const char *text,
                   const struct tern_via *via, struct ctx *out)
{
    struct tern_tx tx;
    struct tern_head h = { 0 };
    h.src = tern_call_encode("DO1XX"); h.dst = TERN_ADDR_ALL; h.kind = TERN_KIND_VOICE;
    h.profile = (uint8_t)profile; h.number = 7; h.quality = TERN_QUALITY_UNKNOWN;
    tern_tx_start(&tx, &h);
    if (text) tern_tx_set_text(&tx, text);
    if (via) tern_tx_set_via(&tx, via);
    enum tern_width w = tern_profile_width(profile);
    struct tern_mod mn, mw;
    tern_mod_init(&mn, TERN_NARROW);
    tern_mod_init(&mw, TERN_WIDE);
    static float tx_samples[600000];
    size_t n = 0;
    struct ctx *cp_ = out;
    memset(cp_, 0, sizeof(*cp_));
#define c (*cp_)
    tern_rx_init(&c.rx);
    unsigned cbytes = tern_profile_codec_bits(profile) / 8;
    int8_t sym[TERN_SYMBOLS_WIDE];
    enum tern_width fw;
    int sent = 0;
    size_t first_payload_sample = 0;
    for (;;) {
        uint8_t codec[64];
        const uint8_t *cp = NULL;
        if (tern_tx_wants_codec(&tx)) {
            for (unsigned i = 0; i < cbytes; i++) codec[i] = (uint8_t)rnd();
            if (sent < 64) memcpy(c.codec_ref[sent], codec, cbytes);
            cp = codec;
            if (++sent == nframes) tern_tx_end(&tx);
        }
        size_t ns = tern_tx_next(&tx, cp, sym, &fw);
        if (ns == 0) break;
        if (tx.stage == TERN_TX_PAYLOAD && first_payload_sample == 0 && sent == 1)
            first_payload_sample = n;
        n += tern_mod_symbols(fw == TERN_WIDE ? &mw : &mn, sym, ns, tx_samples + n);
    }
    n += tern_mod_flush(w == TERN_WIDE ? &mw : &mn, tx_samples + n);
    for (int i = 0; i < 5000; i++) tx_samples[n++] = 0;
    struct tern_demod d;
    tern_demod_init(&d, w);
    /* late entry: skip the preamble and the heads (and the switch frame) */
    size_t from = late_entry ? first_payload_sample + 400 : 0;
    tern_demod_process(&d, tx_samples + from, n - from, on_frame, &c);
    fprintf(stderr, "profile %u late %d: heads %d voice %d ok %d match %d texts %d ends %d text '%s'\n",
            profile, late_entry, c.heads, c.voice, c.voice_ok, c.codec_match, c.texts, c.ends, c.text);
    int ok = c.ends == 1 && c.voice_ok >= nframes - (late_entry ? 3 : 0)
             && c.src == tern_call_encode("DO1XX") && c.profile == profile;
    if (text) ok = ok && c.texts >= 1 && strcmp(c.text, text) == 0;
    if (!late_entry) ok = ok && c.heads >= 2 && c.codec_match == (nframes < 64 ? nframes : 64);
    return ok;
#undef c
}

/* Via block content: the entry repeater as src in the head (§5.1), the
 * network name zero padded, the hops; the layout crabRepeater writes. */
static int via_content(void)
{
    struct tern_via v = { 0 }, back;
    v.entry = tern_call_encode("DB0XYZ");
    strcpy(v.network, "nord");
    v.hops = 1;
    uint8_t content[15], block[TERN_SIDE_BLOCK];
    tern_side_via_content(&v, content);
    int ok = 1;
    for (int i = 0; i < 6; i++)
        ok = ok && content[i] == (uint8_t)(v.entry >> (40 - 8 * i));
    ok = ok && memcmp(content + 6, "nord\0\0\0\0", 8) == 0 && content[14] == 1;
    tern_side_block(TERN_SIDE_VIA, content, block);
    ok = ok && block[0] == 2 && tern_side_block_ok(block);
    ok = ok && tern_side_via_parse(block + 1, &back) && back.entry == v.entry
         && strcmp(back.network, "nord") == 0 && back.hops == 1;
    /* a full name of 8 bytes, no NUL in the block */
    strcpy(v.network, "hamburg1");
    tern_side_via_content(&v, content);
    ok = ok && tern_side_via_parse(content, &back) && strcmp(back.network, "hamburg1") == 0;
    /* bytes after the first zero, a control byte, no callsign: not a via block */
    uint8_t bad[15];
    memcpy(bad, content, 15); bad[7] = 0;
    ok = ok && !tern_side_via_parse(bad, &back);
    memcpy(bad, content, 15); bad[8] = 0x07;
    ok = ok && !tern_side_via_parse(bad, &back);
    memcpy(bad, content, 15); memset(bad, 0xff, 6);
    ok = ok && !tern_side_via_parse(bad, &back);
    return ok;
}

/* A repeater's transmission from the network: the via block arrives with
 * and without a text beside it, from the start and on a late entry. */
static int via_on_air(unsigned profile, int late_entry, const char *text)
{
    static struct ctx c;
    struct tern_via v = { 0 };
    v.entry = tern_call_encode("DB0XYZ");
    strcpy(v.network, "nord");
    v.hops = 2;
    int ok = run_via(profile, late_entry, 160, text, &v, &c);
    fprintf(stderr, "  via: %d events, entry ok %d\n", c.vias, c.via.entry == v.entry);
    return ok && c.vias == 1 && c.via.entry == v.entry && strcmp(c.via.network, "nord") == 0
           && c.via.hops == 2;
}

/* Head blocks stay at least every third block, via blocks never first. */
static int via_placement(void)
{
    struct tern_tx tx;
    struct tern_head h = { 0 };
    h.src = tern_call_encode("DO1XX"); h.dst = TERN_ADDR_ALL; h.kind = TERN_KIND_VOICE;
    h.profile = TERN_PROFILE_HDN; h.quality = TERN_QUALITY_UNKNOWN;
    struct tern_via v = { 0 };
    v.entry = tern_call_encode("DB0XYZ"); v.hops = 1;
    int ok = 1;
    for (int with_text = 0; with_text < 2; with_text++) {
        tern_tx_start(&tx, &h);
        tern_tx_set_via(&tx, &v);
        if (with_text) tern_tx_set_text(&tx, "a text of more than thirteen bytes");
        uint8_t types[30];
        types[0] = tx.block[0];
        uint8_t codec[64] = { 0 };
        int8_t sym[TERN_SYMBOLS_WIDE];
        enum tern_width fw;
        int n = 1, vias = 0;
        while (n < 30) {
            unsigned before = tx.blocks;
            tern_tx_next(&tx, tern_tx_wants_codec(&tx) ? codec : NULL, sym, &fw);
            if (tx.blocks != before) types[n++] = tx.block[0];
        }
        ok = ok && types[0] == TERN_SIDE_HEAD;
        for (int i = 0; i < 30; i++) {
            vias += types[i] == TERN_SIDE_VIA;
            if (i + 2 < 30)
                ok = ok && (types[i] == TERN_SIDE_HEAD || types[i + 1] == TERN_SIDE_HEAD
                            || types[i + 2] == TERN_SIDE_HEAD);
        }
        /* without text every third block is a via block. A text fills every
         * gap between heads (head, text, text), so no head block is ever
         * followed by another one and no via block goes out while a text
         * rides along: the rule of §5.3 as it stands */
        ok = ok && vias == (with_text ? 0 : 10);
    }
    return ok;
}

/* A voice frame whose checksum fails still reaches the codec's side of the
 * interface, marked as not ok (SPEC §5.3, §6): what is played is decided
 * there, the link layer hides nothing. */
static int broken_frame_is_handed_over(void)
{
    static struct tern_demod_frame f;
    static struct ctx c;
    static uint8_t info[512], chan[TERN_CODED_BITS_WIDE];
    const unsigned profile = TERN_PROFILE_HDN;
    const size_t nbits = tern_profile_voice_bits(profile);
    uint8_t codec[50];
    for (unsigned i = 0; i < sizeof(codec); i++) codec[i] = (uint8_t)(i * 7 + 3);
    memset(&c, 0, sizeof(c));
    tern_rx_init(&c.rx);
    int seen = 0, seen_ok = 0, with_payload = 0;
    for (int k = 0; k < 2; k++) {
        tern_voice_pack(profile, 0x11, codec, info);
        if (k == 1)
            info[40] ^= 1;              /* a wrong bit under a checksum that no longer fits */
        tern_frame_encode(TERN_NARROW, info, nbits, chan);
        memset(&f, 0, sizeof(f));
        f.type = tern_profile_frame_type(profile);
        f.confirmed = 1; f.polarity = 1; f.level = 1.0f;
        f.nsym = TERN_CODED_BITS_NARROW / 2;
        for (size_t i = 0; i < TERN_CODED_BITS_NARROW; i++)
            f.soft[i] = chan[i] ? 100 : -100;
        const int before = c.voice, before_ok = c.voice_ok;
        c.codec_match = 0;
        memcpy(c.codec_ref[c.voice], codec, sizeof(codec));
        tern_rx_frame(&c.rx, &f, on_ev, &c);
        seen += c.voice - before;
        seen_ok += c.voice_ok - before_ok;
        with_payload += c.last_bytes == tern_profile_codec_bits(profile) / 8 && c.last_codec != NULL;
    }
    return seen == 2 && seen_ok == 1 && with_payload == 2;
}

int main(void)
{
    CHECK(broken_frame_is_handed_over());
    CHECK(run(TERN_PROFILE_RANGE, 0, 100));
    CHECK(run(TERN_PROFILE_HDN, 0, 100));
    CHECK(run(TERN_PROFILE_HDN, 1, 100));
    CHECK(run(TERN_PROFILE_RANGE, 1, 100));
    CHECK(via_content());
    CHECK(via_placement());
    CHECK(via_on_air(TERN_PROFILE_HDN, 1, NULL));
    CHECK(via_on_air(TERN_PROFILE_HDN, 0, NULL));
    CHECK(via_on_air(TERN_PROFILE_RANGE, 1, NULL));
    CHECK_EQ(tern_quality_cn(tern_quality_byte(0.2f, TERN_NARROW)), 6);
    CHECK_EQ(tern_quality_cn(TERN_QUALITY_UNKNOWN), -1);
    return CHECK_DONE();
}
