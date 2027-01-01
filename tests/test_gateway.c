/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

#include <stdio.h>
/* A gateway with a link (SPEC §9.7) between simulated stations on two
 * channels. The gateway is one station with a service layer for each
 * channel; here both listen all the time, so this tests what the library
 * does for it and not how a radio with one receiver divides its time.
 * As in test_rooms.c a table tells who hears whom, transmissions take
 * their time on the air and a station that transmits is deaf. */
#include <stdlib.h>
#include <string.h>
#include "check.h"
#include "tern/frame.h"
#include "tern/rooms.h"

#define N 7
/* channel 1: a host H, two radios O and A, the gateway's side GA.
 * channel 2: two radios D and W, the gateway's side GB. */
enum { H = 0, O = 1, A = 2, GA = 3, GB = 4, D = 5, W = 6 };
static const char *names[N] = { "DB0HHH", "DO1OOO", "DO1AAA", "DO1GGG", "DO1GGG", "DO1DDD", "DO1WWW" };
#define SHOWN 16

struct station {
    struct tern_svc svc;
    struct tern_host host;
    struct tern_guest guest;
    int hosts;
    uint64_t call;
    /* what the operator would see */
    int shown;
    char text[SHOWN][TERN_ROOM_TEXT_MAX + 1];
    uint64_t writer[SHOWN];
    int messages;
    char message[TERN_ROOM_TEXT_MAX + 1];
    uint64_t message_from, message_via;
    int taken;
    int out_final;
    enum tern_svc_state out_state;
    uint64_t out_via;
    int relay_done, relay_failed;
    /* on the air */
    int sent[16];
    int sent_passed;            /* acks with the flag `relayed copy` */
    int active;
    uint32_t end;
    struct tern_svc_tx tx;
    uint8_t payload[TERN_SVC_BLOCKS_MAX][TERN_DATA_PAYLOAD_MAX];
    uint8_t block[TERN_SVC_BLOCKS_MAX];
    int spoiled[N];
};

static struct station st[N];
static int hear[N][N];
static uint32_t now;

/* what the gateway has to do on its other channel as soon as that service layer is free */
static struct {
    int used;
    uint16_t group;
    uint64_t host, writer;
    uint8_t number;
    char text[TERN_ROOM_TEXT_MAX + 1];
} write_for;

static void on_ev(void *user, const struct tern_svc_ev *ev)
{
    struct station *s = user;
    const int me = (int)(s - st);
    const int gateway = me == GA || me == GB;
    struct station *other = me == GA ? &st[GB] : &st[GA];
    uint16_t number;

    if (ev->type == TERN_SVC_EV_OUT && ev->state >= TERN_SVC_SENT && ev->kind != TERN_KIND_ROOM_COPY) {
        s->out_final++;
        s->out_state = ev->state;
        s->out_via = ev->via;
    }
    if (ev->type == TERN_SVC_EV_MESSAGE && ev->for_us && ev->kind == TERN_KIND_MESSAGE) {
        s->messages++;
        strcpy(s->message, ev->text);
        s->message_from = ev->from;
        s->message_via = ev->via;
    }
    /* the gateway: a message for a station that is not us goes to the other channel ... */
    if (gateway && ev->type == TERN_SVC_EV_MESSAGE && !ev->for_us && ev->kind == TERN_KIND_MESSAGE
        && ev->via == 0 && !tern_addr_is_group(ev->to) && ev->to != s->call)
        CHECK(tern_svc_relay_far(&other->svc, ev->to, ev->from, ev->number, ev->text, now) >= 0);
    /* ... and the ack comes back to the channel of its origin */
    if (gateway && ev->type == TERN_SVC_EV_RELAY_DONE) {
        s->relay_done++;
        CHECK(tern_svc_pass_ack(&other->svc, ev->from, ev->number, now) == 0);
    }
    if (gateway && ev->type == TERN_SVC_EV_RELAY_FAILED)
        s->relay_failed++;

    number = s->hosts ? tern_host_event(&s->host, ev, now, 1700000000u + now / 1000u) : 0;
    if (number != 0) {
        s->taken++;
        if (me == GB) {
            /* a text for the room we mirror: it goes to the room's host on the other channel */
            const struct tern_host_text *t = tern_host_text(&s->host, 0, number);
            write_for.used = 1;
            write_for.group = ev->group;
            write_for.host = st[H].call;
            write_for.writer = t->writer;
            write_for.number = t->writer_number;
            strcpy(write_for.text, t->text);
        }
    }
    if (tern_guest_event(&s->guest, ev, now)) {
        if (s->shown < SHOWN) {
            strcpy(s->text[s->shown], ev->text);
            s->writer[s->shown] = ev->writer;
            s->shown++;
        }
        /* the gateway: what the host hands out on channel 1 goes into our room on channel 2 */
        if (me == GA && !tern_host_has(&st[GB].host, 0, ev->writer, ev->writer_number, ev->text))
            CHECK(tern_host_post(&st[GB].host, 0, ev->writer, ev->writer_number, ev->time, ev->text) != 0);
    }
}

static void setup(void)
{
    memset(st, 0, sizeof(st));
    memset(hear, 0, sizeof(hear));
    memset(&write_for, 0, sizeof(write_for));
    now = 1000;
    for (int i = 0; i < N; i++) {
        struct tern_svc_cfg cfg = { 0 };
        st[i].call = tern_call_encode(names[i]);
        cfg.call = st[i].call;
        cfg.answer = 1;
        tern_host_init(&st[i].host, 1000u + (uint32_t)i);
        if (i == H || i == GB) {
            st[i].hosts = 1;
            tern_host_add(&st[i].host, "de");
            tern_host_groups(&st[i].host, cfg.rooms);
        }
        tern_svc_init(&st[i].svc, &cfg, 99u + (uint32_t)i * 7654321u);
        tern_guest_init(&st[i].guest, st[i].call, 5u + (uint32_t)i);
    }
    /* channel 1 and channel 2: everybody hears everybody on his own */
    for (int a = 0; a < N; a++)
        for (int b = 0; b < N; b++)
            hear[a][b] = a != b && (a <= GA) == (b <= GA);
}

static void deliver(int a)
{
    struct station *t = &st[a];
    for (int b = 0; b < N; b++) {
        if (b == a || !hear[a][b] || t->spoiled[b])
            continue;
        struct tern_rx_ev ev;
        memset(&ev, 0, sizeof(ev));
        ev.head = &t->tx.head;
        ev.ok = 1;
        ev.quality_byte = 20;
        ev.type = TERN_RX_HEAD;
        ev.head_valid = 1;
        tern_svc_rx(&st[b].svc, &ev, now, on_ev, &st[b]);
        for (unsigned i = 0; i < t->tx.frames; i++) {
            ev.type = TERN_RX_DATA;
            ev.block = t->block[i];
            ev.data = t->payload[i];
            ev.data_bytes = tern_data_payload(t->tx.head.profile);
            tern_svc_rx(&st[b].svc, &ev, now, on_ev, &st[b]);
        }
        ev.data = NULL;
        ev.type = TERN_RX_END;
        tern_svc_rx(&st[b].svc, &ev, now, on_ev, &st[b]);
    }
}

static void run(uint32_t ms)
{
    const uint32_t stop = now + ms;
    for (; now != stop; now += 10) {
        for (int a = 0; a < N; a++) {
            if (st[a].active && now == st[a].end) {
                st[a].active = 0;
                deliver(a);
                tern_svc_tx_done(&st[a].svc, now, on_ev, &st[a]);
            }
        }
        for (int a = 0; a < N; a++) {
            if (!st[a].active)
                continue;
            for (int b = 0; b < N; b++) {
                if (st[b].active)
                    st[a].spoiled[b] = 1;
                for (int c = 0; c < N; c++)
                    if (c != a && st[c].active && hear[c][b])
                        st[a].spoiled[b] = 1;
            }
        }
        if (write_for.used
            && tern_svc_room_text_for(&st[GA].svc, write_for.host, write_for.group, write_for.writer,
                                      write_for.number, write_for.text, now) >= 0)
            write_for.used = 0;
        for (int a = 0; a < N; a++) {
            struct station *t = &st[a];
            if (t->active)
                continue;
            if (t->hosts)
                tern_host_poll(&t->host, &t->svc, now);
            tern_guest_poll(&t->guest, &t->svc, now);
            int busy = 0;
            for (int c = 0; c < N; c++)
                if (c != a && st[c].active && hear[c][a])
                    busy = 1;
            struct tern_svc_tx tx;
            if (!tern_svc_poll(&t->svc, now, busy, &tx, on_ev, t))
                continue;
            t->tx = tx;
            t->active = 1;
            memset(t->spoiled, 0, sizeof(t->spoiled));
            for (unsigned i = 0; i < tx.frames; i++)
                memcpy(t->payload[i], tern_svc_tx_frame(&t->svc, i, &t->block[i]),
                       tern_data_payload(tx.head.profile));
            t->end = now + 80 + 80 + 40 * tx.frames + 40;
            t->sent[tx.head.kind & 15]++;
            t->sent_passed += tx.head.kind == TERN_KIND_ACK && (tx.head.flags & TERN_FLAG_RELAYED) != 0;
            if (getenv("TRACE"))
                fprintf(stderr, "%7u %s%s kind %u n %u flags %02x frames %u\n", (unsigned)now, names[a],
                        a == GA ? "/1" : a == GB ? "/2" : "", tx.head.kind, tx.head.number,
                        tx.head.flags, tx.frames);
        }
    }
}

static void beacon(int a)
{
    struct tern_info info;
    struct tern_room_info room;
    memset(&info, 0, sizeof(info));
    info.flags = TERN_INFO_ROOMS;
    const int any = tern_host_beacon_room(&st[a].host, &room);
    CHECK(tern_svc_beacon_rooms(&st[a].svc, now, 0, &info, NULL, any ? &room : NULL, 0) >= 0);
    run(3000);
}

/* A message from channel 1 to a station on channel 2: the gateway passes a
 * copy on there at once, and the ack back to the origin, which has not
 * asked for a relay. */
static void test_message(void)
{
    setup();
    CHECK(tern_svc_send(&st[O].svc, st[D].call, "over the link", 0, now) >= 0);
    run(6000);
    CHECK_EQ(st[D].messages, 1);
    CHECK(strcmp(st[D].message, "over the link") == 0);
    CHECK(st[D].message_from == st[O].call);
    CHECK(st[D].message_via == st[GB].call);
    CHECK_EQ(st[GB].relay_done, 1);
    CHECK_EQ(st[GB].sent[TERN_KIND_ACK], 0);        /* no ack passed on where the origin is not */
    CHECK_EQ(st[GA].sent_passed, 1);
    CHECK_EQ(st[O].out_final, 1);
    CHECK_EQ(st[O].out_state, TERN_SVC_DELIVERED);
    CHECK(st[O].out_via == st[GA].call);
    CHECK_EQ(st[O].sent[TERN_KIND_MESSAGE], 1);     /* its first attempt was enough */
    /* the gateway itself was not the destination and shows nothing */
    CHECK_EQ(st[GA].messages + st[GB].messages, 0);

    /* and the other way */
    CHECK(tern_svc_send(&st[D].svc, st[O].call, "and back", 0, now) >= 0);
    run(6000);
    CHECK_EQ(st[O].messages, 1);
    CHECK(st[O].message_from == st[D].call);
    CHECK_EQ(st[D].out_state, TERN_SVC_DELIVERED);
}

/* Nobody there: the copy is tried twice and given up, the origin fails as ever */
static void test_message_nobody(void)
{
    setup();
    for (int b = 0; b < N; b++)
        hear[GB][b] = hear[b][GB] = 0;
    CHECK(tern_svc_send(&st[O].svc, st[D].call, "nobody", 0, now) >= 0);
    run(60000);
    CHECK_EQ(st[D].messages, 0);
    CHECK_EQ(st[GB].relay_failed, 1);
    CHECK_EQ(st[GB].relay_done, 0);
    CHECK_EQ(st[GB].sent[TERN_KIND_MESSAGE], TERN_RELAY_ATTEMPTS);
    CHECK_EQ(st[GA].sent_passed, 0);
    CHECK_EQ(st[O].out_state, TERN_SVC_FAILED);
}

/* A room of a host on channel 1, mirrored by the gateway on channel 2 */
static void test_room(void)
{
    setup();
    beacon(H);
    beacon(GB);
    /* down: A writes at the host, W reads it at the gateway, with A as its writer */
    CHECK(tern_svc_room_text(&st[A].svc, st[H].call, tern_room_group("de"), "from channel one", now) >= 0);
    run(8000);
    CHECK_EQ(st[H].taken, 1);
    CHECK_EQ(st[W].shown, 1);
    CHECK(strcmp(st[W].text[0], "from channel one") == 0);
    CHECK(st[W].writer[0] == st[A].call);
    CHECK_EQ(st[D].shown, 1);

    /* up: W writes at the gateway, which writes it at the host for W */
    CHECK(tern_svc_room_text(&st[W].svc, st[GB].call, tern_room_group("de"), "from channel two", now) >= 0);
    run(10000);
    CHECK_EQ(st[W].out_state, TERN_SVC_DELIVERED);
    CHECK_EQ(st[GB].taken, 1);
    CHECK_EQ(st[H].taken, 2);
    CHECK_EQ(st[A].shown, 1);                       /* its own text it does not read again */
    CHECK(strcmp(st[A].text[0], "from channel two") == 0);
    CHECK(st[A].writer[0] == st[W].call);
    CHECK_EQ(st[O].shown, 2);
    CHECK(st[O].writer[1] == st[W].call);
    CHECK_EQ(st[D].shown, 2);                       /* once, though the host handed it out too */
    CHECK_EQ(st[GB].sent[TERN_KIND_ROOM_COPY], 2);
    CHECK_EQ(st[GA].out_state, TERN_SVC_DELIVERED);

    /* the host keeps it under the name of who wrote it */
    const struct tern_host_text *t = tern_host_text(&st[H].host, 0, 2);
    CHECK(t != NULL && t->writer == st[W].call);
    /* a second copy over another way is not taken again */
    CHECK(tern_host_has(&st[H].host, 0, st[W].call, t != NULL ? t->writer_number : 0, "from channel two"));
    CHECK(!tern_host_has(&st[H].host, 0, st[W].call, t != NULL ? t->writer_number : 0, "another text"));
}

/* Blocks heard without a head, whose END was not heard either, are not
 * taken for the blocks of a later transmission of which only the END came */
static int orphan_messages;
static void orphan_event(void *user, const struct tern_svc_ev *ev)
{
    (void)user;
    orphan_messages += ev->type == TERN_SVC_EV_MESSAGE;
}

static void test_orphan_blocks(void)
{
    struct tern_svc s;
    struct tern_svc_cfg cfg = { 0 };
    struct tern_head h;
    struct tern_rx_ev ev;
    uint8_t block[TERN_DATA_PAYLOAD_MAX];

    cfg.call = tern_call_encode("DO1XX");
    tern_svc_init(&s, &cfg, 1);
    memset(&ev, 0, sizeof(ev));
    /* a DATA frame of somebody's transmission whose head was missed: kept for its END */
    memset(block, 0, sizeof(block));
    ev.type = TERN_RX_DATA;
    ev.block = 0;
    ev.data = block;
    ev.data_bytes = (uint8_t)tern_data_payload(TERN_DATA_FORMAT_LONG);   /* as a message has it */
    tern_svc_rx(&s, &ev, 1000, orphan_event, NULL);
    CHECK_EQ(s.in.open, 2);
    /* ... its END is not heard. Seconds later only the END of a message of one block comes */
    memset(&h, 0, sizeof(h));
    h.src = tern_call_encode("DL1ABC");
    h.dst = tern_call_encode("DL2XYZ");
    h.kind = TERN_KIND_MESSAGE;
    h.number = 7;
    h.count = 1;
    h.profile = TERN_DATA_FORMAT_LONG;
    ev.type = TERN_RX_HEAD;
    ev.head = &h;
    ev.head_valid = 1;
    ev.data = NULL;
    tern_svc_rx(&s, &ev, 4000, orphan_event, NULL);
    ev.type = TERN_RX_END;
    tern_svc_rx(&s, &ev, 4040, orphan_event, NULL);
    /* nothing of it was heard whole: no message (with the old block it was one with an empty text) */
    CHECK_EQ(orphan_messages, 0);
    /* the same within the time of one transmission is its block, and the message is there */
    ev.type = TERN_RX_DATA;
    ev.head = NULL;
    ev.head_valid = 0;
    ev.data = block;
    memcpy(block, "hello", 6);
    h.number = 8;
    tern_svc_rx(&s, &ev, 6000, orphan_event, NULL);
    ev.type = TERN_RX_HEAD;
    ev.head = &h;
    ev.head_valid = 1;
    ev.data = NULL;
    tern_svc_rx(&s, &ev, 6040, orphan_event, NULL);
    ev.type = TERN_RX_END;
    tern_svc_rx(&s, &ev, 6040, orphan_event, NULL);
    CHECK_EQ(orphan_messages, 1);
    /* and tern_svc_rx_gone() drops blocks without a head at once */
    ev.type = TERN_RX_DATA;
    ev.head = NULL;
    ev.head_valid = 0;
    ev.data = block;
    tern_svc_rx(&s, &ev, 7000, orphan_event, NULL);
    CHECK_EQ(s.in.open, 2);
    tern_svc_rx_gone(&s);
    CHECK(s.in.open == 0 && !s.cur_valid);
}

/*
 * Two transmissions overlap: of one only a DATA frame is heard, of the other
 * only its END and not all its blocks. The kept block is not this message's
 * own for sure: the receiver must not keep it and ask only for the rest, or
 * the message is made of another one's block (an empty text from the wrong
 * origin, acknowledged as delivered). It asks for all blocks again.
 */
static int mixed_messages;
static char mixed_text[64];
static void mixed_event(void *user, const struct tern_svc_ev *ev)
{
    (void)user;
    if (ev->type == TERN_SVC_EV_MESSAGE) {
        mixed_messages++;
        snprintf(mixed_text, sizeof(mixed_text), "%s", ev->text ? ev->text : "");
    }
}

static void test_orphan_mixed(void)
{
    struct tern_svc s;
    struct tern_svc_cfg cfg = { 0 };
    struct tern_head h;
    struct tern_rx_ev ev;
    uint8_t block[TERN_DATA_PAYLOAD_MAX];
    const unsigned pb = tern_data_payload(TERN_DATA_FORMAT_LONG);
    const char *text = "fourteen bytes";   /* two blocks of a message */
    const struct tern_svc_job *ask = NULL;

    cfg.call = tern_call_encode("DO1XX");
    tern_svc_init(&s, &cfg, 1);
    memset(&ev, 0, sizeof(ev));
    /* block 0 of another station's text, its head lost in the overlap */
    memset(block, 0, sizeof(block));
    memcpy(block, "m20 other", 9);
    ev.type = TERN_RX_DATA;
    ev.block = 0;
    ev.data = block;
    ev.data_bytes = (uint8_t)pb;
    tern_svc_rx(&s, &ev, 1000, mixed_event, NULL);
    CHECK_EQ(s.in.open, 2);
    /* the END of a message of two blocks to us, with an ack wanted: block 1 is missing */
    memset(&h, 0, sizeof(h));
    h.src = tern_call_encode("DL1ABC");
    h.dst = cfg.call;
    h.kind = TERN_KIND_MESSAGE;
    h.number = 3;
    h.count = 2;
    h.flags = TERN_FLAG_ACK;
    h.profile = TERN_DATA_FORMAT_LONG;
    ev.type = TERN_RX_HEAD;
    ev.head = &h;
    ev.head_valid = 1;
    ev.data = NULL;
    tern_svc_rx(&s, &ev, 1080, mixed_event, NULL);
    ev.type = TERN_RX_END;
    tern_svc_rx(&s, &ev, 1080, mixed_event, NULL);
    CHECK_EQ(mixed_messages, 0);
    for (unsigned i = 0; i < TERN_SVC_JOBS; i++)
        if (s.job[i].used && s.job[i].kind == TERN_KIND_REPEAT)
            ask = &s.job[i];
    CHECK(ask != NULL);
    /* both blocks are asked for, not only block 1 */
    CHECK_EQ(ask->payload[1] & 3, 3);
    /* the sender repeats both: the message is its own text */
    ev.type = TERN_RX_HEAD;
    ev.head = &h;
    ev.head_valid = 1;
    ev.data = NULL;
    tern_svc_rx(&s, &ev, 3000, mixed_event, NULL);
    for (unsigned b = 0; b < 2; b++) {
        const size_t left = strlen(text) - b * pb;

        memset(block, 0, sizeof(block));
        memcpy(block, text + b * pb, left < pb ? left : pb);
        ev.type = TERN_RX_DATA;
        ev.head = NULL;
        ev.head_valid = 0;
        ev.block = (uint8_t)b;
        ev.data = block;
        tern_svc_rx(&s, &ev, 3040 + b * 40, mixed_event, NULL);
    }
    ev.type = TERN_RX_END;
    ev.head = &h;
    ev.head_valid = 1;
    ev.data = NULL;
    tern_svc_rx(&s, &ev, 3200, mixed_event, NULL);
    CHECK_EQ(mixed_messages, 1);
    CHECK(strcmp(mixed_text, text) == 0);
}

/*
 * Both heads lost in an overlap: the blocks kept fill the transmission whose
 * END comes, but they may be anybody's. A message to us with an ack wanted
 * is not made of them: all of it is asked for again.
 */
static void test_orphan_whole(void)
{
    struct tern_svc s;
    struct tern_svc_cfg cfg = { 0 };
    struct tern_head h;
    struct tern_rx_ev ev;
    uint8_t block[TERN_DATA_PAYLOAD_MAX];
    const unsigned pb = tern_data_payload(TERN_DATA_FORMAT_LONG);
    const struct tern_svc_job *ask = NULL;

    mixed_messages = 0;
    cfg.call = tern_call_encode("DO1XX");
    tern_svc_init(&s, &cfg, 1);
    memset(&ev, 0, sizeof(ev));
    for (unsigned b = 0; b < 2; b++) {
        memset(block, 0, sizeof(block));
        memcpy(block, b == 0 ? "m20 othe" : "rs", b == 0 ? 8 : 2);
        ev.type = TERN_RX_DATA;
        ev.block = (uint8_t)b;
        ev.data = block;
        ev.data_bytes = (uint8_t)pb;
        tern_svc_rx(&s, &ev, 1000 + b * 40, mixed_event, NULL);
    }
    memset(&h, 0, sizeof(h));
    h.src = tern_call_encode("DL1ABC");
    h.dst = cfg.call;
    h.kind = TERN_KIND_MESSAGE;
    h.number = 5;
    h.count = 2;
    h.flags = TERN_FLAG_ACK;
    h.profile = TERN_DATA_FORMAT_LONG;
    ev.type = TERN_RX_HEAD;
    ev.head = &h;
    ev.head_valid = 1;
    ev.data = NULL;
    tern_svc_rx(&s, &ev, 1120, mixed_event, NULL);
    ev.type = TERN_RX_END;
    tern_svc_rx(&s, &ev, 1120, mixed_event, NULL);
    CHECK_EQ(mixed_messages, 0);
    for (unsigned i = 0; i < TERN_SVC_JOBS; i++) {
        CHECK(!(s.job[i].used && s.job[i].kind == TERN_KIND_ACK));   /* not acknowledged */
        if (s.job[i].used && s.job[i].kind == TERN_KIND_REPEAT)
            ask = &s.job[i];
    }
    CHECK(ask != NULL);
    CHECK_EQ(ask->payload[1] & 3, 3);
}

int main(void)
{
    test_orphan_whole();
    test_orphan_mixed();
    test_orphan_blocks();
    test_message();
    test_message_nobody();
    test_room();
    return CHECK_DONE();
}
