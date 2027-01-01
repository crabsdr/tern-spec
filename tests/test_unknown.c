/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

/* Speech in a profile the receiver does not know (SPEC §7.2).
 *
 * The receiver decodes the head, cannot follow the voice frames, loses the
 * sync and hunts on inside the transmission. Where a piece of payload looks
 * like the sync word of a profile it knows twice, one frame apart, the
 * demodulator delivers a frame. A receiver of 0.6 handed such a frame to the
 * codec; in the profile Voice (C12) that is played whatever the checksum
 * says. Checked here: the stray frame arises and is what it is said to be;
 * the link layer reports the heads and no voice frame; speech in a profile
 * it knows is heard again, with a head at once and without one (late entry)
 * from the third frame on. */
#include <string.h>
#include "check.h"
#include "tern/conv.h"
#include "tern/frame.h"
#include "tern/link.h"
#include "tern/modem.h"

#define UNKNOWN_PROFILE 7           /* free in SPEC §12.2 */
#define UNKNOWN_WORD    0xEE12      /* not in SPEC §3.2; keeps the distances to the words that are */

static uint32_t rng = 20261114;
static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }

struct ctx {
    struct tern_rx rx;
    struct tern_demod d;
    int heads, voice, voice_ok, ends;
    unsigned head_profile, voice_profile;
    int stray;                      /* VOICE frames of the profile Voice from the demodulator */
    int8_t stray_soft[TERN_CODED_BITS_NARROW];
};

static void on_ev(void *user, const struct tern_rx_ev *ev)
{
    struct ctx *c = user;
    switch (ev->type) {
    case TERN_RX_HEAD: c->heads++; c->head_profile = ev->head->profile; break;
    case TERN_RX_VOICE: c->voice++; c->voice_ok += ev->ok; c->voice_profile = ev->profile; break;
    case TERN_RX_END: c->ends++; break;
    default: break;
    }
}

static void on_frame(void *user, const struct tern_demod_frame *f)
{
    struct ctx *c = user;
    if (f->type == TERN_FT_VOICE_HDN && c->stray++ == 0)
        memcpy(c->stray_soft, f->soft, sizeof(c->stray_soft));
    tern_rx_frame(&c->rx, f, on_ev, c);
}

static float sig[400000];
static size_t nsig;
static struct tern_mod mod;

static void silence(int samples)
{
    nsig += tern_mod_flush(&mod, sig + nsig);
    for (int i = 0; i < samples; i++) sig[nsig++] = 0.0f;
    tern_mod_init(&mod, TERN_NARROW);
}

static void head_frame(enum tern_frame_type type, unsigned profile, uint8_t number)
{
    struct tern_head h = { 0 };
    uint8_t info[TERN_HEAD_BITS], chan[TERN_CODED_BITS_NARROW];
    int8_t sym[TERN_SYMBOLS_NARROW];
    h.src = tern_call_encode("DO1XX"); h.dst = TERN_ADDR_ALL; h.version = TERN_SPEC_VERSION;
    h.kind = TERN_KIND_VOICE; h.profile = (uint8_t)profile; h.number = number;
    h.quality = TERN_QUALITY_UNKNOWN;
    tern_head_pack(&h, info);
    tern_frame_encode(TERN_NARROW, info, TERN_HEAD_BITS, chan);
    tern_frame_symbols(TERN_NARROW, type, chan, sym);
    nsig += tern_mod_symbols(&mod, sym, TERN_SYMBOLS_NARROW, sig + nsig);
}

/* Speech in a profile nobody here knows: its own sync word and payload
 * symbols as whitened coded bits are, all four levels alike. In the frames
 * `stray` and `stray` + 1 sixteen payload symbols are the sync word of the
 * profile Voice. */
static void unknown_frames(int n, int stray)
{
    for (int k = 0; k < n; k++) {
        static const int8_t level[4] = { -3, -1, 1, 3 };
        int8_t sym[TERN_SYMBOLS_NARROW];
        for (int i = 0; i < TERN_SYNC_SYMBOLS; i++)
            sym[i] = ((UNKNOWN_WORD >> (15 - i)) & 1) ? 3 : -3;
        for (int i = TERN_SYNC_SYMBOLS; i < TERN_SYMBOLS_NARROW; i++)
            sym[i] = level[rnd() & 3];
        if (stray >= 0 && (k == stray || k == stray + 1))
            tern_sync_symbols(TERN_FT_VOICE_HDN, sym + 80);
        nsig += tern_mod_symbols(&mod, sym, TERN_SYMBOLS_NARROW, sig + nsig);
    }
}

static void known_frames(unsigned profile, int n)
{
    for (int k = 0; k < n; k++) {
        uint8_t codec[64], info[TERN_CONV_MAX_INFO], chan[TERN_CODED_BITS_NARROW];
        int8_t sym[TERN_SYMBOLS_NARROW];
        for (unsigned i = 0; i < sizeof(codec); i++) codec[i] = (uint8_t)rnd();
        tern_voice_pack(profile, (uint8_t)k, codec, info);
        tern_frame_encode(TERN_NARROW, info, tern_profile_voice_bits(profile), chan);
        tern_frame_symbols(TERN_NARROW, tern_profile_frame_type(profile), chan, sym);
        nsig += tern_mod_symbols(&mod, sym, TERN_SYMBOLS_NARROW, sig + nsig);
    }
}

/* The signal so far through the receiver, in blocks of 20 ms; the link layer
 * is told when the demodulator lets go, as a radio does */
static void receive(struct ctx *c)
{
    for (size_t at = 0; at < nsig; at += 960) {
        const int was = c->d.locked;
        tern_demod_process(&c->d, sig + at, nsig - at < 960 ? nsig - at : 960, on_frame, c);
        if (was && !c->d.locked)
            tern_rx_lost(&c->rx, on_ev, c);
    }
    nsig = 0;
}

static void through_the_modem(void)
{
    static struct ctx c;
    tern_demod_init(&c.d, TERN_NARROW);
    tern_rx_init(&c.rx);
    tern_mod_init(&mod, TERN_NARROW);
    CHECK_EQ(tern_profile_codec_bits(UNKNOWN_PROFILE), 0);

    /* 1. a transmission in the unknown profile with a stray frame in it */
    silence(2400);
    nsig += tern_mod_preamble(&mod, TERN_PREAMBLE_SYMBOLS, sig + nsig);
    head_frame(TERN_FT_HEAD, UNKNOWN_PROFILE, 1);
    head_frame(TERN_FT_HEAD, UNKNOWN_PROFILE, 1);
    unknown_frames(30, 10);
    silence(9600);
    receive(&c);
    CHECK_EQ(c.heads, 2);
    CHECK_EQ(c.head_profile, UNKNOWN_PROFILE);
    /* the demodulator took the piece of payload for a frame of the profile O12 ... */
    CHECK(c.stray >= 1);
    /* ... which a receiver of 0.6 reported; its checksum fails */
    {
        uint8_t info[TERN_CONV_MAX_INFO], side, codec[64];
        tern_frame_decode(TERN_NARROW, c.stray_soft, tern_profile_voice_bits(TERN_PROFILE_HDN), info);
        CHECK(!tern_voice_unpack(TERN_PROFILE_HDN, info, &side, codec));
    }
    /* ... and of which nothing reaches the codec now */
    CHECK_EQ(c.voice, 0);
    CHECK(!c.d.locked);
    CHECK(c.rx.unknown);

    /* 2. speech in a profile that is known, its heads not heard: from the third frame on */
    known_frames(TERN_PROFILE_HDN, 40);
    head_frame(TERN_FT_END, TERN_PROFILE_HDN, 2);
    silence(9600);
    receive(&c);
    CHECK_EQ(c.voice, 40 - (TERN_RX_FOLLOWED - 1));
    CHECK_EQ(c.voice_ok, c.voice);
    CHECK_EQ(c.voice_profile, TERN_PROFILE_HDN);
    CHECK(c.ends >= 1);
    CHECK(!c.rx.unknown);

    /* 3. the unknown profile again, then speech with its heads: every frame */
    nsig += tern_mod_preamble(&mod, TERN_PREAMBLE_SYMBOLS, sig + nsig);
    head_frame(TERN_FT_HEAD, UNKNOWN_PROFILE, 3);
    head_frame(TERN_FT_HEAD, UNKNOWN_PROFILE, 3);
    unknown_frames(8, -1);
    silence(9600);
    receive(&c);
    CHECK(c.rx.unknown);
    c.voice = c.voice_ok = 0;
    nsig += tern_mod_preamble(&mod, TERN_PREAMBLE_SYMBOLS, sig + nsig);
    head_frame(TERN_FT_HEAD, TERN_PROFILE_HDN, 4);
    head_frame(TERN_FT_HEAD, TERN_PROFILE_HDN, 4);
    known_frames(TERN_PROFILE_HDN, 10);
    head_frame(TERN_FT_END, TERN_PROFILE_HDN, 4);
    silence(9600);
    receive(&c);
    CHECK_EQ(c.voice, 10);
    CHECK_EQ(c.voice_ok, 10);
}

/* The rule itself, frame by frame as a demodulator hands them over */
static struct tern_demod_frame frame;

static void give(struct ctx *c, enum tern_frame_type type, unsigned profile, int confirmed, int sync_errors)
{
    uint8_t info[TERN_CONV_MAX_INFO], chan[TERN_CODED_BITS_NARROW], codec[64] = { 0 };
    size_t nbits = TERN_HEAD_BITS;
    if (type == TERN_FT_HEAD || type == TERN_FT_END) {
        struct tern_head h = { 0 };
        h.src = tern_call_encode("DO1XX"); h.dst = TERN_ADDR_ALL; h.version = TERN_SPEC_VERSION;
        h.kind = TERN_KIND_VOICE; h.profile = (uint8_t)profile;
        tern_head_pack(&h, info);
    } else {
        tern_voice_pack(profile, 0, codec, info);
        nbits = tern_profile_voice_bits(profile);
    }
    tern_frame_encode(TERN_NARROW, info, nbits, chan);
    memset(&frame, 0, sizeof(frame));
    frame.type = type;
    frame.confirmed = confirmed;
    frame.sync_errors = sync_errors;
    frame.polarity = 1;
    frame.level = 1.0f;
    frame.nsym = TERN_PAYLOAD_SYMBOLS_NARROW;
    for (size_t i = 0; i < TERN_CODED_BITS_NARROW; i++)
        frame.soft[i] = chan[i] ? 100 : -100;
    tern_rx_frame(&c->rx, &frame, on_ev, c);
}

static void frame_by_frame(void)
{
    static struct ctx c;
    const enum tern_frame_type hdn = TERN_FT_VOICE_HDN, v = TERN_FT_VOICE;   /* O12 and L12 */
    tern_rx_init(&c.rx);
    /* a head with a profile that is known: frames count from the first, as ever */
    give(&c, TERN_FT_HEAD, TERN_PROFILE_HDN, 0, 0);
    give(&c, hdn, TERN_PROFILE_HDN, 1, 0);
    CHECK_EQ(c.voice, 1);
    /* a head with one that is not */
    give(&c, TERN_FT_HEAD, UNKNOWN_PROFILE, 0, 0);
    CHECK(c.rx.unknown);
    c.voice = 0;
    /* a false lock: a frame, the one behind it, two that the demodulator guessed */
    give(&c, v, TERN_PROFILE_RANGE, 0, 0);
    give(&c, v, TERN_PROFILE_RANGE, 1, 2);
    give(&c, v, TERN_PROFILE_RANGE, 1, TERN_SYNC_SYMBOLS);
    give(&c, v, TERN_PROFILE_RANGE, 1, TERN_SYNC_SYMBOLS);
    CHECK_EQ(c.voice, 0);
    /* the demodulator letting go changes nothing */
    tern_rx_lost(&c.rx, on_ev, &c);
    CHECK(c.rx.unknown);
    /* two in a row and then another profile: no run */
    give(&c, v, TERN_PROFILE_RANGE, 0, 0);
    give(&c, v, TERN_PROFILE_RANGE, 1, 0);
    give(&c, hdn, TERN_PROFILE_HDN, 2, 0);
    give(&c, hdn, TERN_PROFILE_HDN, 3, 0);
    CHECK_EQ(c.voice, 0);
    /* ... the third of that profile makes one, and from then on every frame counts */
    give(&c, hdn, TERN_PROFILE_HDN, 4, 0);
    CHECK_EQ(c.voice, 1);
    CHECK(!c.rx.unknown);
    give(&c, hdn, TERN_PROFILE_HDN, 4, TERN_SYNC_SYMBOLS);
    CHECK_EQ(c.voice, 2);
    /* an END frame ends the unknown transmission too */
    give(&c, TERN_FT_HEAD, UNKNOWN_PROFILE, 0, 0);
    CHECK(c.rx.unknown);
    give(&c, TERN_FT_END, UNKNOWN_PROFILE, 1, 0);
    CHECK(!c.rx.unknown);
    c.voice = 0;
    give(&c, hdn, TERN_PROFILE_HDN, 0, 0);
    CHECK_EQ(c.voice, 1);
    /* ... and so does the carrier going, for a receiver that sees it */
    give(&c, TERN_FT_HEAD, UNKNOWN_PROFILE, 0, 0);
    tern_rx_lost(&c.rx, on_ev, &c);
    CHECK(c.rx.unknown);
    tern_rx_carrier_gone(&c.rx);
    CHECK(!c.rx.unknown);
    c.voice = 0;
    give(&c, hdn, TERN_PROFILE_HDN, 0, 0);
    CHECK_EQ(c.voice, 1);
    /* data kinds name a frame format in the same field: no profile, nothing unknown */
    {
        struct tern_head h = { 0 };
        uint8_t info[TERN_HEAD_BITS], chan[TERN_CODED_BITS_NARROW];
        h.src = tern_call_encode("DO1XX"); h.dst = TERN_ADDR_ALL; h.version = TERN_SPEC_VERSION;
        h.kind = TERN_KIND_TEXT; h.profile = UNKNOWN_PROFILE;
        tern_head_pack(&h, info);
        tern_frame_encode(TERN_NARROW, info, TERN_HEAD_BITS, chan);
        memset(&frame, 0, sizeof(frame));
        frame.type = TERN_FT_HEAD; frame.polarity = 1; frame.level = 1.0f;
        frame.nsym = TERN_PAYLOAD_SYMBOLS_NARROW;
        for (size_t i = 0; i < TERN_CODED_BITS_NARROW; i++)
            frame.soft[i] = chan[i] ? 100 : -100;
        tern_rx_frame(&c.rx, &frame, on_ev, &c);
        CHECK(!c.rx.unknown);
    }
}

/* A transmission of another version of the specification is ignored and
 * counts as a busy channel (SPEC §5.2, §7.2): its head is not reported, and
 * neither are the VOICE and DATA frames behind it, although their sync
 * words and their coding are known here. The END frame ends it. */
static struct tern_demod_frame fv;

static void fv_head(struct ctx *c, enum tern_frame_type type, unsigned version, uint8_t kind,
                    unsigned profile)
{
    struct tern_head h = { 0 };
    uint8_t info[TERN_HEAD_BITS], chan[TERN_CODED_BITS_NARROW];
    h.src = tern_call_encode("QA1AAA"); h.dst = TERN_ADDR_ALL; h.version = (uint8_t)version;
    h.kind = kind; h.profile = (uint8_t)profile; h.number = 5; h.quality = TERN_QUALITY_UNKNOWN;
    tern_head_pack(&h, info);
    tern_frame_encode(TERN_NARROW, info, TERN_HEAD_BITS, chan);
    memset(&fv, 0, sizeof(fv));
    fv.type = type; fv.polarity = 1; fv.level = 1.0f; fv.confirmed = 1;
    fv.nsym = TERN_PAYLOAD_SYMBOLS_NARROW;
    for (size_t i = 0; i < TERN_CODED_BITS_NARROW; i++)
        fv.soft[i] = chan[i] ? 100 : -100;
    tern_rx_frame(&c->rx, &fv, on_ev, c);
}

static void fv_voice(struct ctx *c, int k)
{
    const unsigned profile = TERN_PROFILE_HDN;
    uint8_t codec[64], info[TERN_CONV_MAX_INFO], chan[TERN_CODED_BITS_NARROW];
    for (unsigned i = 0; i < sizeof(codec); i++) codec[i] = (uint8_t)rnd();
    tern_voice_pack(profile, (uint8_t)k, codec, info);
    tern_frame_encode(TERN_NARROW, info, tern_profile_voice_bits(profile), chan);
    memset(&fv, 0, sizeof(fv));
    fv.type = tern_profile_frame_type(profile); fv.polarity = 1; fv.level = 1.0f;
    fv.confirmed = k + 3; fv.nsym = TERN_PAYLOAD_SYMBOLS_NARROW;
    for (size_t i = 0; i < TERN_CODED_BITS_NARROW; i++)
        fv.soft[i] = chan[i] ? 100 : -100;
    tern_rx_frame(&c->rx, &fv, on_ev, c);
}

static void another_version(void)
{
    static struct ctx c;
    const unsigned other = TERN_SPEC_VERSION + 1;
    tern_rx_init(&c.rx);

    /* speech in a profile this receiver knows, behind a head of another version */
    fv_head(&c, TERN_FT_HEAD, other, TERN_KIND_VOICE, TERN_PROFILE_HDN);
    fv_head(&c, TERN_FT_HEAD, other, TERN_KIND_VOICE, TERN_PROFILE_HDN);
    CHECK_EQ(c.heads, 0);
    CHECK(c.rx.foreign);
    for (int k = 0; k < 12; k++)
        fv_voice(&c, k);
    CHECK_EQ(c.voice, 0);                   /* also behind many frames in a row */
    fv_head(&c, TERN_FT_END, other, TERN_KIND_VOICE, TERN_PROFILE_HDN);
    CHECK_EQ(c.heads, 0);
    CHECK_EQ(c.ends, 1);                    /* the channel was busy until here */
    CHECK(!c.rx.foreign);

    /* the next transmission is of this version: heard as ever */
    fv_head(&c, TERN_FT_HEAD, TERN_SPEC_VERSION, TERN_KIND_VOICE, TERN_PROFILE_HDN);
    CHECK_EQ(c.heads, 1);
    for (int k = 0; k < 3; k++)
        fv_voice(&c, k);
    CHECK_EQ(c.voice, 3);
    fv_head(&c, TERN_FT_END, TERN_SPEC_VERSION, TERN_KIND_VOICE, TERN_PROFILE_HDN);
    CHECK_EQ(c.ends, 2);

    /* another version again, and the carrier goes without an END frame */
    fv_head(&c, TERN_FT_HEAD, other, TERN_KIND_VOICE, TERN_PROFILE_HDN);
    fv_voice(&c, 0);
    CHECK_EQ(c.voice, 3);
    tern_rx_lost(&c.rx, on_ev, &c);
    tern_rx_carrier_gone(&c.rx);
    CHECK(!c.rx.foreign);
    fv_voice(&c, 0);                        /* late entry into a transmission of ours */
    CHECK_EQ(c.voice, 4);
}

/* The profiles Voice (1) and HD (4) are withdrawn with 1.0. A station of an
 * older state that still sends one is shown and not played, like any
 * profile that is not known here; the numbers of the frame types did not
 * move, and the two that are out of use have no sync word. */
static void withdrawn(void)
{
    static struct ctx c;
    CHECK_EQ(tern_profile_codec_bits(1), 0);
    CHECK_EQ(tern_profile_codec_bits(4), 0);
    CHECK_EQ(tern_sync_word(TERN_FT_WITHDRAWN_5), 0);
    CHECK_EQ(tern_sync_word(TERN_FT_WITHDRAWN_6), 0);
    CHECK_EQ(tern_frame_type_profile(TERN_FT_WITHDRAWN_5), -1);
    CHECK_EQ(tern_frame_type_profile(TERN_FT_WITHDRAWN_6), -1);
    CHECK_EQ(TERN_FT_VOICE_HDN, 4);
    CHECK_EQ(TERN_FT_DATA_FAST, 7);
    CHECK_EQ(TERN_FT_DATA_LONG, 8);
    CHECK_EQ(TERN_FT_VOICE_Q12, 9);
    CHECK_EQ(TERN_FT_VOICE_Q25, 10);
    CHECK_EQ(TERN_FT_VOICE_P12, 11);
    tern_rx_init(&c.rx);
    for (unsigned old = 1; old <= 4; old += 3) {
        c.heads = c.voice = 0;
        give(&c, TERN_FT_HEAD, old, 0, 0);
        CHECK_EQ(c.heads, 1);               /* who transmits is told */
        CHECK_EQ(c.head_profile, old);
        CHECK(c.rx.unknown);
        give(&c, TERN_FT_VOICE_HDN, TERN_PROFILE_HDN, 1, 0);
        CHECK_EQ(c.voice, 0);
        give(&c, TERN_FT_END, old, 2, 0);
        CHECK(!c.rx.unknown);
    }
}

int main(void)
{
    through_the_modem();
    frame_by_frame();
    withdrawn();
    another_version();
    return CHECK_DONE();
}
