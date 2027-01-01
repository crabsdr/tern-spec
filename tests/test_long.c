/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

/* DATA long (SPEC §5.4): the frame format of texts and messages, with the
 * code of the Long range profile and spread over four frames. Checked here:
 * the format on its own, a transmission through modulator, noise and
 * demodulator, and that the service layer uses it for texts and messages
 * and not for the short kinds. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "check.h"
#include "tern/link.h"
#include "tern/service.h"

static uint32_t rng = 20261113;
static float uniform(void)
{
    rng = rng * 1664525u + 1013904223u;
    return (float)((rng >> 8) + 1) / 16777217.0f;
}
static float gauss(void)
{
    return sqrtf(-2.0f * logf(uniform())) * cosf(6.2831853f * uniform());
}

struct got {
    struct tern_rx rx;
    int heads, ends, blocks;
    unsigned format, bytes_wrong, order_wrong;
    uint8_t seen[256];
    const uint8_t (*want)[TERN_LONG_PAYLOAD];
};

static void on_ev(void *user, const struct tern_rx_ev *ev)
{
    struct got *g = user;
    if (ev->type == TERN_RX_HEAD) {
        g->heads++;
        g->format = ev->head->profile;
    } else if (ev->type == TERN_RX_DATA) {
        if (ev->data_bytes != TERN_LONG_PAYLOAD || memcmp(ev->data, g->want[ev->block], TERN_LONG_PAYLOAD) != 0)
            g->bytes_wrong++;
        if (g->seen[ev->block])
            g->order_wrong++;
        g->seen[ev->block] = 1;
        g->blocks++;
    } else if (ev->type == TERN_RX_END) {
        g->ends++;
    }
}

static void on_frame(void *user, const struct tern_demod_frame *f)
{
    struct got *g = user;
    tern_rx_frame(&g->rx, f, on_ev, g);
}

/* A message of `count` blocks through the modem; noise in Hz of deviation. Returns the blocks that arrived. */
static int through_the_air(unsigned count, float noise_hz, unsigned *frames_on_air)
{
    static uint8_t blocks[255][TERN_LONG_PAYLOAD];
    static float samples[48000 * 12];
    static int8_t symbols[TERN_SYMBOLS_WIDE];
    struct tern_head h = { 0 };
    struct tern_tx tx;
    struct tern_mod mod;
    struct tern_demod demod;
    struct got g;
    enum tern_width w;
    size_t n = 0, count_symbols;
    unsigned sent = 0, frames = 0;

    for (unsigned b = 0; b < count; b++)
        for (unsigned i = 0; i < TERN_LONG_PAYLOAD; i++)
            blocks[b][i] = (uint8_t)(uniform() * 255.0f);
    h.src = tern_call_encode("DO1XX");
    h.dst = tern_call_encode("DB0XYZ");
    h.kind = TERN_KIND_MESSAGE;
    h.profile = TERN_DATA_FORMAT_LONG;
    h.flags = TERN_FLAG_ACK;
    h.number = 42;
    h.count = (uint8_t)count;
    h.quality = TERN_QUALITY_UNKNOWN;
    tern_tx_start(&tx, &h);
    tern_mod_init(&mod, TERN_NARROW);
    for (unsigned i = 0; i < 4800; i++)
        samples[n++] = 0.0f;
    for (;;) {
        const uint8_t *data = NULL;
        if (tern_tx_wants_data(&tx)) {
            CHECK_EQ(tern_tx_data_bytes(&tx), TERN_LONG_PAYLOAD);
            data = blocks[sent++];
        }
        count_symbols = tern_tx_next(&tx, data, symbols, &w);
        if (count_symbols == 0)
            break;
        CHECK(w == TERN_NARROW);
        frames++;
        n += tern_mod_symbols(&mod, symbols, count_symbols, samples + n);
    }
    n += tern_mod_flush(&mod, samples + n);
    for (unsigned i = 0; i < 9600; i++)
        samples[n++] = 0.0f;
    for (size_t i = 0; i < n; i++)
        samples[i] += noise_hz * gauss();
    *frames_on_air = frames;

    memset(&g, 0, sizeof(g));
    g.want = (const uint8_t (*)[TERN_LONG_PAYLOAD])blocks;
    tern_rx_init(&g.rx);
    tern_demod_init(&demod, TERN_NARROW);
    tern_demod_process(&demod, samples, n, on_frame, &g);
    tern_rx_lost(&g.rx, on_ev, &g);
    CHECK_EQ(sent, count);
    CHECK_EQ(g.bytes_wrong, 0);
    CHECK_EQ(g.order_wrong, 0);
    CHECK(g.heads >= 1);
    CHECK_EQ(g.format, TERN_DATA_FORMAT_LONG);
    return g.blocks;
}

/* What the service layer hands out for a text, a message and a query. */
static struct tern_svc_tx first_transmission(int what)
{
    static struct tern_svc svc;
    struct tern_svc_cfg cfg = { 0 };
    struct tern_svc_tx tx;
    uint32_t now = 10000;
    int got = 0;

    memset(&tx, 0, sizeof(tx));
    cfg.call = tern_call_encode("DO1XX");
    tern_svc_init(&svc, &cfg, 99);
    if (what == 0)
        CHECK(tern_svc_send(&svc, tern_call_encode("DB0XYZ"), "ein Text mit einunddreissig Zeichen", 0, now) >= 0);
    else if (what == 1)
        CHECK(tern_svc_send(&svc, TERN_ADDR_ALL, "an alle", 0, now) >= 0);
    else
        CHECK(tern_svc_query(&svc, TERN_ADDR_ALL, now) >= 0);
    for (int i = 0; i < 400 && !got; i++, now += 10)
        got = tern_svc_poll(&svc, now, 0, &tx, NULL, NULL);
    CHECK(got);
    return tx;
}

int main(void)
{
    uint8_t bits[TERN_FAST_BITS], payload[TERN_DATA_PAYLOAD_MAX], back[TERN_DATA_PAYLOAD_MAX], block = 0;
    unsigned frames = 0;
    struct tern_svc_tx tx;

    /* the format on its own */
    CHECK_EQ(tern_data_payload(TERN_DATA_FORMAT_LONG), 9);
    CHECK_EQ(tern_data_bits(TERN_DATA_FORMAT_LONG), 96);
    CHECK_EQ(tern_data_spread(TERN_DATA_FORMAT_LONG), TERN_SPREAD);
    CHECK_EQ(tern_data_spread(TERN_DATA_FORMAT_DATA), 1);
    CHECK(tern_data_frame_type(TERN_DATA_FORMAT_LONG) == TERN_FT_DATA_LONG);
    CHECK_EQ(tern_frame_type_data_format(TERN_FT_DATA_LONG), TERN_DATA_FORMAT_LONG);
    CHECK_EQ(tern_frame_type_data_format(TERN_FT_VOICE), -1);
    CHECK_EQ(tern_sync_word(TERN_FT_DATA_LONG), 0xF8A1);
    /* the strong mother code: (96 + 8) / 352 is below 4/9 */
    CHECK_EQ(tern_frame_rate_inv(TERN_NARROW, TERN_LONG_BITS), 3);
    for (unsigned i = 0; i < TERN_LONG_PAYLOAD; i++)
        payload[i] = (uint8_t)(17 * i + 3);
    tern_data_pack(TERN_DATA_FORMAT_LONG, 200, payload, bits);
    CHECK(tern_data_unpack(TERN_DATA_FORMAT_LONG, bits, &block, back));
    CHECK_EQ(block, 200);
    CHECK(memcmp(payload, back, TERN_LONG_PAYLOAD) == 0);
    bits[40] ^= 1;
    CHECK(!tern_data_unpack(TERN_DATA_FORMAT_LONG, bits, &block, back));

    /* through the air: every block arrives, in a transmission three frames
     * longer than its blocks (preamble 2, heads 2, blocks, 3, end) */
    CHECK_EQ(through_the_air(1, 0.0f, &frames), 1);
    CHECK_EQ(frames, 2 + 2 + 1 + 3 + 1);
    CHECK_EQ(through_the_air(5, 0.0f, &frames), 5);
    CHECK_EQ(frames, 2 + 2 + 5 + 3 + 1);
    CHECK_EQ(through_the_air(115, 0.0f, &frames), 115);
    /* with noise that the frames of today's DATA would not all survive:
     * 900 Hz against an inner deviation of 800 Hz */
    CHECK_EQ(through_the_air(18, 900.0f, &frames), 18);

    /* the service layer: texts and messages in DATA long, the short kinds as they were */
    tx = first_transmission(0);
    CHECK_EQ(tx.head.kind, TERN_KIND_MESSAGE);
    CHECK_EQ(tx.head.profile, TERN_DATA_FORMAT_LONG);
    CHECK_EQ(tx.frames, 4);                 /* 35 bytes in blocks of 9 */
    tx = first_transmission(1);
    CHECK_EQ(tx.head.kind, TERN_KIND_TEXT);
    CHECK_EQ(tx.head.profile, TERN_DATA_FORMAT_LONG);
    tx = first_transmission(2);
    CHECK_EQ(tx.head.kind, TERN_KIND_QUERY);
    CHECK_EQ(tx.head.profile, TERN_DATA_FORMAT_DATA);
    return CHECK_DONE();
}
