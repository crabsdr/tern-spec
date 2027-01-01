/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

/* A message with its ack, a repeat request and a query through the whole
 * chain: service -> link transmitter -> modulator -> demodulator -> link
 * receiver -> service, clean channel. Packets are short (two heads, a few
 * DATA frames, END), so this also checks that the demodulator delivers
 * every frame of a short transmission. */
#include <stdlib.h>
#include <string.h>
#include "check.h"
#include "tern/modem.h"
#include "tern/service.h"

struct station {
    struct tern_svc svc;
    struct tern_rx rx;
    struct tern_demod demod;
    uint32_t now;
    int messages, delivered, answers, data_frames, lose;
    unsigned impl, hardware, release;       /* of the last answer */
    unsigned attempt;
    char text[TERN_SVC_TEXT_MAX + 1];
};

static struct station st[2];
static uint32_t now = 5000;

static void on_svc(void *user, const struct tern_svc_ev *ev)
{
    struct station *s = user;
    if (ev->type == TERN_SVC_EV_MESSAGE && ev->for_us) {
        s->messages++;
        strncpy(s->text, ev->text, TERN_SVC_TEXT_MAX);
    } else if (ev->type == TERN_SVC_EV_OUT) {
        s->attempt = ev->attempt;
        if (ev->state == TERN_SVC_DELIVERED)
            s->delivered++;
    } else if (ev->type == TERN_SVC_EV_ANSWER) {
        s->answers++;
        s->impl = ev->their_impl;
        s->hardware = ev->their_hardware;
        s->release = ev->their_release;
    }
}

static void on_link(void *user, const struct tern_rx_ev *ev)
{
    struct station *s = user;
    if (ev->type == TERN_RX_DATA) {
        s->data_frames++;
        if (s->lose > 0) {              /* a frame the channel destroyed */
            s->lose--;
            return;
        }
    }
    tern_svc_rx(&s->svc, ev, now, on_svc, s);
}

static void on_frame(void *user, const struct tern_demod_frame *f)
{
    struct station *s = user;
    tern_rx_frame(&s->rx, f, on_link, s);
}

/* Station a sends the transmission the service handed out; b receives it */
static unsigned on_air(int a, const struct tern_svc_tx *t)
{
    static float samples[400000];
    struct tern_tx tx;
    struct tern_mod mod;
    int8_t sym[TERN_SYMBOLS_WIDE];
    enum tern_width w;
    size_t n = 0;
    unsigned frame = 0;

    tern_tx_start(&tx, &t->head);
    tern_tx_set_frames(&tx, t->frames);
    tern_mod_init(&mod, TERN_NARROW);
    for (;;) {
        const uint8_t *payload = NULL;
        if (tern_tx_wants_data(&tx)) {
            uint8_t block;
            payload = tern_svc_tx_frame(&st[a].svc, frame++, &block);
            tern_tx_set_block(&tx, block);
        }
        const size_t ns = tern_tx_next(&tx, payload, sym, &w);
        if (ns == 0)
            break;
        CHECK(w == TERN_NARROW);
        n += tern_mod_symbols(&mod, sym, ns, samples + n);
    }
    n += tern_mod_flush(&mod, samples + n);
    for (int i = 0; i < 9600; i++)      /* 200 ms of silence */
        samples[n++] = 0;
    CHECK_EQ(frame, t->frames);

    struct station *b = &st[1 - a];
    tern_demod_process(&b->demod, samples, n, on_frame, b);
    if (b->demod.locked) {              /* the carrier is gone */
        tern_demod_unlock(&b->demod);
        tern_rx_lost(&b->rx, on_link, b);
    }
    return (unsigned)(n / 48);          /* ms */
}

static void run(uint32_t ms)
{
    const uint32_t stop = now + ms;
    while ((int32_t)(stop - now) > 0) {
        for (int a = 0; a < 2; a++) {
            struct tern_svc_tx t;
            if (!tern_svc_poll(&st[a].svc, now, 0, &t, on_svc, &st[a]))
                continue;
            now += on_air(a, &t);
            tern_svc_tx_done(&st[a].svc, now, on_svc, &st[a]);
        }
        now += 10;
    }
}

static void setup(void)
{
    static const char *names[2] = { "DO1XX", "DL0TERN" };
    memset(st, 0, sizeof(st));
    for (int i = 0; i < 2; i++) {
        struct tern_svc_cfg cfg = { 0 };
        cfg.call = tern_call_encode(names[i]);
        cfg.answer = 1;
        cfg.ask_relay = 1;
        if (i == 1) {       /* the second one says what it is (§8.2, §12.3) */
            cfg.impl = TERN_IMPL_CRABREPEATER;
            cfg.hardware = TERN_HW_PLUTO;
            cfg.release = 0x1234;
        }
        tern_svc_init(&st[i].svc, &cfg, 99u + (uint32_t)i);
        tern_rx_init(&st[i].rx);
        tern_demod_init(&st[i].demod, TERN_NARROW);
    }
}

int main(void)
{
    static const char *text =
        "Moin! Treffen um 19 Uhr am Relais, bring bitte das Kabel mit. 73 de DO1XX";

    setup();
    CHECK(tern_svc_send(&st[0].svc, st[1].svc.cfg.call, text, 0, now) >= 0);
    run(8000);
    CHECK_EQ(st[1].messages, 1);
    CHECK(strcmp(st[1].text, text) == 0);
    CHECK_EQ(st[1].data_frames, 9);         /* 73 bytes in the 9-byte blocks of DATA long */
    CHECK_EQ(st[0].delivered, 1);
    CHECK_EQ(st[0].attempt, 1);

    /* two frames lost: the repeat carries exactly those two */
    setup();
    st[1].lose = 2;
    CHECK(tern_svc_send(&st[0].svc, st[1].svc.cfg.call, text, 0, now) >= 0);
    run(12000);
    CHECK_EQ(st[1].messages, 1);
    CHECK(strcmp(st[1].text, text) == 0);
    CHECK_EQ(st[1].data_frames, 9 + 2);
    CHECK_EQ(st[0].delivered, 1);
    CHECK_EQ(st[0].attempt, 2);

    /* query and answer */
    setup();
    CHECK(tern_svc_query(&st[0].svc, TERN_ADDR_ALL, now) >= 0);
    run(8000);
    CHECK_EQ(st[0].answers, 1);
    /* the answer tells what answered (§8.2 bytes 6–9) */
    CHECK_EQ(st[0].impl, TERN_IMPL_CRABREPEATER);
    CHECK_EQ(st[0].hardware, TERN_HW_PLUTO);
    CHECK_EQ(st[0].release, 0x1234);
    /* ... and one that tells nothing sends zeros, as before */
    setup();
    CHECK(tern_svc_query(&st[1].svc, TERN_ADDR_ALL, now) >= 0);
    run(8000);
    CHECK_EQ(st[1].answers, 1);
    CHECK_EQ(st[1].impl, 0);
    CHECK_EQ(st[1].release, 0);
    {
        /* the layout itself */
        const struct tern_report r = { .quality = 77, .rssi = -91, .carrier_hz = -300,
                                       .battery = 80, .impl = TERN_IMPL_OPENRTX,
                                       .hardware = TERN_HW_C62, .release = 47 };
        uint8_t pl[TERN_DATA_PAYLOAD];
        struct tern_report back;
        tern_report_pack(&r, pl);
        CHECK_EQ(pl[0], 1);
        CHECK_EQ(pl[6], 1);
        CHECK_EQ(pl[7], 1);
        CHECK_EQ(pl[8], 0);
        CHECK_EQ(pl[9], 47);
        CHECK_EQ(pl[10], 0);
        CHECK(tern_report_parse(pl, &back));
        CHECK_EQ(back.release, 47);
        CHECK_EQ(back.carrier_hz, -300);
        CHECK(strcmp(tern_impl_name(back.impl), "OpenRTX") == 0);
        CHECK(strcmp(tern_hw_name(back.hardware), "C62") == 0);
        CHECK(strcmp(tern_impl_name(200), "") == 0);
        CHECK(strcmp(tern_hw_name(TERN_HW_SX1255), "SX1255") == 0);
        CHECK(strcmp(tern_hw_name(5), "") == 0);
    }

    return CHECK_DONE();
}
