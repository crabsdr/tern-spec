/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

/* SPEC §3.2: frames whose sync word is not found behind DATA frames. An END
 * frame is coded as a DATA frame is and has its CRC-16 over the same 18
 * bytes; decoded as a DATA frame it would be block 0 with the bytes of the
 * head as payload. Transmitter -> modem -> demodulator -> receiver with
 * wrong bits in one sync word, and the receiver alone with frames as a
 * demodulator delivers them. */
#include <string.h>
#include "check.h"
#include "tern/link.h"

struct ctx {
    int heads, data, ends;
    uint8_t block[8];               /* block number of every DATA event */
    uint8_t payload[8][TERN_DATA_PAYLOAD_MAX];
    struct tern_head last_head;
    struct tern_rx rx;
};

static void on_ev(void *user, const struct tern_rx_ev *ev)
{
    struct ctx *c = user;
    switch (ev->type) {
    case TERN_RX_HEAD:
        c->heads++;
        c->last_head = *ev->head;
        break;
    case TERN_RX_DATA:
        if (c->data < 8) {
            c->block[c->data] = ev->block;
            memcpy(c->payload[c->data], ev->data, ev->data_bytes);
        }
        c->data++;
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

static struct tern_head head(unsigned format, unsigned count)
{
    struct tern_head h = { 0 };
    h.src = tern_call_encode("QA1AAA");
    h.dst = tern_call_encode("QB2BBB");
    h.version = TERN_SPEC_VERSION;
    h.kind = TERN_KIND_DATA;
    h.profile = (uint8_t)format;
    h.number = 7;
    h.count = (uint8_t)count;
    h.quality = 0x11;
    h.caps = TERN_CAP_WIDE;
    return h;
}

static void payload_of(unsigned block, uint8_t *p, unsigned n)
{
    for (unsigned i = 0; i < n; i++)
        p[i] = (uint8_t)(0x40 + 0x10 * block + i);
}

/* A transmission of `count` DATA frames through modulator and demodulator.
 * damage: index of the frame behind the second HEAD whose sync word gets
 * four wrong bits (count = the END frame), -1 for none. */
static void on_air(unsigned format, unsigned count, int damage, struct ctx *c)
{
    static struct tern_tx tx;
    static struct tern_mod m;
    static struct tern_demod d;
    static float samples[200000];
    int8_t sym[TERN_SYMBOLS_WIDE];
    uint8_t payload[TERN_DATA_PAYLOAD_MAX];
    const struct tern_head h = head(format, count);
    enum tern_width w;
    size_t n = 0;
    int frame = 0;
    memset(c, 0, sizeof(*c));
    tern_rx_init(&c->rx);
    tern_mod_init(&m, TERN_NARROW);
    tern_demod_init(&d, TERN_NARROW);
    tern_tx_start(&tx, &h);
    for (;;) {
        const int behind_heads = tx.stage == TERN_TX_PAYLOAD || tx.stage == TERN_TX_END;
        const int data = tern_tx_wants_data(&tx);
        if (data)
            payload_of(tx.frames, payload, tern_tx_data_bytes(&tx));
        const size_t k = tern_tx_next(&tx, data ? payload : NULL, sym, &w);
        if (k == 0)
            break;
        if (behind_heads && frame++ == damage)
            for (int i = 0; i < 4; i++)
                sym[3 * i] = (int8_t)-sym[3 * i];
        n += tern_mod_symbols(&m, sym, k, samples + n);
    }
    n += tern_mod_flush(&m, samples + n);
    memset(samples + n, 0, 5000 * sizeof(float));
    n += 5000;
    tern_demod_process(&d, samples, n, on_frame, c);
    tern_rx_lost(&c->rx, on_ev, c);
    fprintf(stderr, "format %u, %u frames, damage %d: heads %d data %d ends %d\n", format, count,
            damage, c->heads, c->data, c->ends);
}

/* Every DATA event is one of the blocks sent, once */
static void check_blocks(const struct ctx *c, unsigned format, unsigned count)
{
    uint8_t want[TERN_DATA_PAYLOAD_MAX];
    CHECK_EQ(c->data, (int)count);
    for (unsigned k = 0; k < count && k < (unsigned)c->data; k++) {
        payload_of(k, want, tern_data_payload(format));
        CHECK_EQ(c->block[k], k);
        CHECK(memcmp(c->payload[k], want, tern_data_payload(format)) == 0);
    }
}

/* A frame as a demodulator without noise delivers it: `info` coded as a
 * narrow frame of four levels, handed over as type t */
static void feed(struct ctx *c, enum tern_frame_type t, const uint8_t *info, size_t ninfo,
                 int sync_errors)
{
    static struct tern_demod_frame f;
    static uint8_t chan[TERN_CODED_BITS_NARROW];
    static int count;
    tern_frame_encode(TERN_NARROW, info, ninfo, chan);
    memset(&f, 0, sizeof(f));
    f.type = t;
    f.confirmed = ++count;
    f.polarity = 1;
    f.level = 1.0f;
    f.noise_var = 0.01f;
    f.sync_errors = sync_errors;
    f.nsym = TERN_PAYLOAD_SYMBOLS_NARROW;
    f.nsoft = TERN_CODED_BITS_NARROW;
    for (size_t i = 0; i < f.nsoft; i++)
        f.soft[i] = chan[i] ? 64 : -64;
    tern_rx_frame(&c->rx, &f, on_ev, c);
}

int main(void)
{
    static struct ctx c;
    const unsigned DATA = TERN_DATA_FORMAT_DATA, FAST = TERN_DATA_FORMAT_FAST;
    uint8_t info[TERN_FAST_BITS], payload[TERN_DATA_PAYLOAD_MAX];
    struct tern_head h = head(DATA, 2);

    /* clean: two blocks, the head three times (two HEAD frames and END) */
    on_air(DATA, 2, -1, &c);
    check_blocks(&c, DATA, 2);
    CHECK_EQ(c.heads, 3);
    CHECK_EQ(c.ends, 1);

    /* the END frame without its sync word: it is the END frame all the
     * same, and no block */
    on_air(DATA, 2, 2, &c);
    check_blocks(&c, DATA, 2);
    CHECK_EQ(c.heads, 3);
    CHECK_EQ(c.ends, 1);
    CHECK(c.last_head.src == h.src && c.last_head.number == h.number);

    /* a DATA frame without its sync word is still a DATA frame */
    on_air(DATA, 3, 1, &c);
    check_blocks(&c, DATA, 3);
    CHECK_EQ(c.ends, 1);

    /* DATA fast: an END frame read as a DATA fast frame fails its CRC-16 */
    on_air(FAST, 2, 2, &c);
    check_blocks(&c, FAST, 2);
    CHECK_EQ(c.ends, 1);

    /* The receiver alone. With the head known: the END frame handed over as
     * a DATA frame whose sync word was not found, its quality another one
     * than the head's (§5.5), ends the transmission; what is decoded the
     * same way behind it opens nothing. */
    memset(&c, 0, sizeof(c));
    tern_rx_init(&c.rx);
    tern_head_pack(&h, info);
    feed(&c, TERN_FT_HEAD, info, TERN_HEAD_BITS, 0);
    payload_of(0, payload, TERN_DATA_PAYLOAD);
    tern_data_pack(DATA, 0, payload, info);
    feed(&c, TERN_FT_DATA, info, TERN_DATA_BITS, 0);
    h.quality = 0x15;
    tern_head_pack(&h, info);
    feed(&c, TERN_FT_DATA, info, TERN_DATA_BITS, TERN_SYNC_SYMBOLS);
    CHECK_EQ(c.data, 1);
    CHECK_EQ(c.heads, 2);
    CHECK_EQ(c.ends, 1);
    CHECK_EQ(c.last_head.quality, 0x15);
    feed(&c, TERN_FT_DATA, info, TERN_DATA_BITS, TERN_SYNC_SYMBOLS);
    tern_rx_lost(&c.rx, on_ev, &c);
    CHECK_EQ(c.data, 1);
    CHECK_EQ(c.ends, 1);

    /* A DATA frame without its sync word that is not the head is a block */
    memset(&c, 0, sizeof(c));
    tern_rx_init(&c.rx);
    h = head(DATA, 2);
    tern_head_pack(&h, info);
    feed(&c, TERN_FT_HEAD, info, TERN_HEAD_BITS, 0);
    for (unsigned k = 0; k < 2; k++) {
        payload_of(k, payload, TERN_DATA_PAYLOAD);
        tern_data_pack(DATA, (uint8_t)k, payload, info);
        feed(&c, TERN_FT_DATA, info, TERN_DATA_BITS, k ? TERN_SYNC_SYMBOLS : 0);
    }
    check_blocks(&c, DATA, 2);
    CHECK_EQ(c.ends, 0);

    /* Without a head (the HEAD frames were missed): the frame cannot be
     * told from the END frame and is not taken, whatever it holds */
    memset(&c, 0, sizeof(c));
    tern_rx_init(&c.rx);
    payload_of(0, payload, TERN_DATA_PAYLOAD);
    tern_data_pack(DATA, 0, payload, info);
    feed(&c, TERN_FT_DATA, info, TERN_DATA_BITS, 0);
    tern_head_pack(&h, info);
    feed(&c, TERN_FT_DATA, info, TERN_DATA_BITS, TERN_SYNC_SYMBOLS);
    payload_of(1, payload, TERN_DATA_PAYLOAD);
    tern_data_pack(DATA, 1, payload, info);
    feed(&c, TERN_FT_DATA, info, TERN_DATA_BITS, TERN_SYNC_SYMBOLS);
    CHECK_EQ(c.data, 1);
    CHECK_EQ(c.heads, 0);
    /* ... and with its sync word found the END frame names the head (§9.1) */
    tern_head_pack(&h, info);
    feed(&c, TERN_FT_END, info, TERN_HEAD_BITS, 0);
    CHECK_EQ(c.heads, 1);
    CHECK_EQ(c.ends, 1);

    return CHECK_DONE();
}
