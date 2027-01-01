/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

/* Services (SPEC §9) between simulated stations: a table tells who hears
 * whom, transmissions take their real time on the air, a station that
 * transmits is deaf, and two transmissions a station hears at once destroy
 * each other. No modem: the link events are fed directly. */
#include <stdlib.h>
#include <string.h>
#include "check.h"
#include "tern/frame.h"
#include "tern/service.h"

#define N 4
enum { A = 0, B = 1, R = 2, Q = 3 };
static const char *names[N] = { "DO1AAA", "DO1BBB", "DO1RRR", "DO1QQQ" };

struct station {
    struct tern_svc svc;
    uint64_t call;
    /* what the user would see */
    int messages;
    char text[TERN_SVC_TEXT_MAX + 1];
    uint64_t from, via;
    int out_final;
    enum tern_svc_state out_state;
    uint64_t out_via;
    unsigned out_attempt;
    unsigned out_frames, out_blocks;    /* of the last attempt */
    uint8_t reported;           /* quality byte of the last head heard (§5.2) */
    int answers;
    uint64_t answer_from[N];
    int infos, beacons;         /* beacons with station information, and all beacons heard */
    struct tern_info info;
    int info_known, mail_known;
    struct tern_mail mail;
    uint64_t info_from;
    uint8_t info_head_flags;
    int present_known, room_known;  /* of the last INFO event */
    struct tern_present present;
    struct tern_room_info room;
    int notice_known;           /* of the last INFO event */
    struct tern_notice notice;
    int neighbours;             /* neighbours heard in beacons (format 6), all INFO events */
    struct tern_neighbour neighbour[8];
    int station_rooms_known;    /* of the last INFO event */
    struct tern_station_rooms station_rooms;
    int events;                 /* events of every type */
    int heard[16];              /* transmissions heard to their end, by kind */
    uint8_t heard_flags;        /* head flags of the last one */
    int presences;              /* reports of presence heard (§9.4) */
    uint8_t presence_interval;
    uint64_t presence_from, presence_to;
    int rreports;               /* reports of a repeater (§8.5) */
    int rreport_for_us;
    uint64_t rreport_from;
    struct tern_repeater_report rreport;
    /* data link (SPEC §9.5) */
    int segments;
    uint8_t bytes[4096];
    size_t nbytes;
    uint8_t last_seq, last_first, last_gap, last_reliable, last_port;
    uint64_t data_from;
    int heard_data_caps;
    int relayed;                /* our text came back from a relay */
    uint64_t relayed_via;
    int reports;                /* a repeater told that a message it held arrived */
    uint8_t report_number;
    uint64_t report_via;
    /* on the air */
    int sent[16];               /* transmissions by kind */
    int sent_relay_flag;        /* own messages sent with relay wanted */
    int active;
    uint32_t end;
    struct tern_svc_tx tx;
    uint8_t payload[TERN_SVC_BLOCKS_MAX][TERN_DATA_PAYLOAD_MAX];
    uint8_t block[TERN_SVC_BLOCKS_MAX];
    int spoiled[N];             /* receiver missed it: deaf or collision */
};

static struct station st[N];
static int hear[N][N];          /* hear[a][b]: b receives a */
static int drop[N][N];          /* DATA frames from a that b still loses */
static int headless[N][N];      /* transmissions of a whose head frames b loses (END gets through) */
static int miss[N][N];          /* transmissions of a that b does not hear at all */
static int jam;                 /* everybody finds the channel busy */
static uint32_t now;

static void on_ev(void *user, const struct tern_svc_ev *ev)
{
    struct station *s = user;
    s->events++;
    switch (ev->type) {
    case TERN_SVC_EV_MESSAGE:
        if (!ev->for_us)
            break;
        s->messages++;
        strncpy(s->text, ev->text, TERN_SVC_TEXT_MAX);
        s->from = ev->from;
        s->via = ev->via;
        break;
    case TERN_SVC_EV_OUT:
        s->out_attempt = ev->attempt;
        if (ev->state == TERN_SVC_SENDING) {
            s->out_frames = ev->frames;
            s->out_blocks = ev->blocks;
        }
        if (ev->state >= TERN_SVC_SENT) {
            s->out_final++;
            s->out_state = ev->state;
            s->out_via = ev->via;
        }
        break;
    case TERN_SVC_EV_DATA:
        s->segments++;
        if (s->nbytes + ev->len <= sizeof(s->bytes)) {
            memcpy(s->bytes + s->nbytes, ev->data, ev->len);
            s->nbytes += ev->len;
        }
        s->last_seq = ev->seq;
        s->last_first = ev->first;
        s->last_gap = ev->gap;
        s->last_reliable = ev->reliable;
        s->last_port = ev->port;
        s->data_from = ev->from;
        break;
    case TERN_SVC_EV_HEARD:
        if (ev->kind == TERN_KIND_DATA)
            s->heard_data_caps = ev->caps;
        if (ev->kind == TERN_KIND_BEACON)
            s->beacons++;
        s->heard[ev->kind & 15]++;
        s->heard_flags = ev->flags;
        s->reported = ev->reported;
        if (ev->presence) {
            s->presences++;
            s->presence_interval = ev->interval;
            s->presence_from = ev->from;
            s->presence_to = ev->to;
        }
        break;
    case TERN_SVC_EV_REPEATER_REPORT:
        s->rreports++;
        s->rreport_for_us = ev->for_us;
        s->rreport_from = ev->from;
        s->rreport = ev->report;
        break;
    case TERN_SVC_EV_INFO:
        s->infos++;
        s->info = ev->info;
        s->info_known = ev->info_known;
        s->mail_known = ev->mail_known;
        s->mail = ev->mail;
        s->present_known = ev->present_known;
        s->present = ev->present;
        s->room_known = ev->room_known;
        s->room = ev->room;
        s->notice_known = ev->notice_known;
        s->notice = ev->notice;
        if (ev->neighbour_known && s->neighbours < 8)
            s->neighbour[s->neighbours++] = ev->neighbour;
        s->station_rooms_known = ev->station_rooms_known;
        s->station_rooms = ev->station_rooms;
        s->info_from = ev->from;
        s->info_head_flags = ev->flags;
        break;
    case TERN_SVC_EV_RELAYED:
        s->relayed++;
        s->relayed_via = ev->via;
        break;
    case TERN_SVC_EV_REPORT:
        s->reports++;
        s->report_number = ev->number;
        s->report_via = ev->via;
        break;
    case TERN_SVC_EV_ANSWER:
        if (s->answers < N)
            s->answer_from[s->answers] = ev->from;
        s->answers++;
        break;
    default:
        break;
    }
}

static uint32_t since_start(uint32_t t0)
{
    return now - t0;
}

static void setup(int relay_r, int relay_q)
{
    memset(st, 0, sizeof(st));
    memset(hear, 0, sizeof(hear));
    memset(drop, 0, sizeof(drop));
    memset(headless, 0, sizeof(headless));
    memset(miss, 0, sizeof(miss));
    jam = 0;
    now = 1000;
    for (int i = 0; i < N; i++) {
        struct tern_svc_cfg cfg = { 0 };
        st[i].call = tern_call_encode(names[i]);
        cfg.call = st[i].call;
        cfg.ask_relay = 1;
        cfg.answer = 1;
        cfg.relay = (i == R && relay_r) || (i == Q && relay_q);
        cfg.data_ports = i == Q ? 0 : 1;        /* Q serves no data port */
        cfg.caps = TERN_CAP_WIDE;
        tern_svc_init(&st[i].svc, &cfg, 77u + (uint32_t)i * 1234567u);
    }
}

static void link2(int a, int b)
{
    hear[a][b] = hear[b][a] = 1;
}

static void deliver(int a)
{
    struct station *t = &st[a];
    for (int b = 0; b < N; b++) {
        if (b == a || !hear[a][b] || t->spoiled[b])
            continue;
        if (miss[a][b] > 0) {
            miss[a][b]--;
            continue;
        }
        /* head frames lost: the DATA frames come without an owner, the END
         * frame then brings the head, as the link layer delivers it */
        const int no_head = headless[a][b] > 0;
        if (no_head)
            headless[a][b]--;
        struct tern_rx_ev ev;
        memset(&ev, 0, sizeof(ev));
        ev.head = &t->tx.head;
        ev.ok = 1;
        ev.quality_byte = 20;
        if (!no_head) {
            ev.type = TERN_RX_HEAD;
            ev.head_valid = 1;
            tern_svc_rx(&st[b].svc, &ev, now, on_ev, &st[b]);
        }
        for (unsigned i = 0; i < t->tx.frames; i++) {
            if (drop[a][b] > 0) {
                drop[a][b]--;
                continue;
            }
            ev.type = TERN_RX_DATA;
            ev.head_valid = !no_head;
            ev.block = t->block[i];
            ev.data = t->payload[i];
            ev.data_bytes = tern_data_payload(t->tx.head.profile);
            tern_svc_rx(&st[b].svc, &ev, now, on_ev, &st[b]);
        }
        ev.data = NULL;
        if (no_head) {
            ev.type = TERN_RX_HEAD;
            ev.head_valid = 1;
            tern_svc_rx(&st[b].svc, &ev, now, on_ev, &st[b]);
        }
        ev.type = TERN_RX_END;
        ev.head_valid = 1;
        tern_svc_rx(&st[b].svc, &ev, now, on_ev, &st[b]);
    }
}

static void run(uint32_t ms)
{
    const uint32_t stop = now + ms;
    for (; now != stop; now += 10) {
        /* ends first: the answer timers start at the end of a transmission */
        for (int a = 0; a < N; a++) {
            if (st[a].active && now == st[a].end) {
                st[a].active = 0;
                deliver(a);
                tern_svc_tx_done(&st[a].svc, now, on_ev, &st[a]);
            }
        }
        /* who is spoiled for whom: deaf while sending, or two at once */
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
        for (int a = 0; a < N; a++) {
            if (st[a].active)
                continue;
            int busy = jam;
            for (int c = 0; c < N; c++)
                if (c != a && st[c].active && hear[c][a])
                    busy = 1;
            struct tern_svc_tx tx;
            if (!tern_svc_poll(&st[a].svc, now, busy, &tx, on_ev, &st[a]))
                continue;
            struct station *t = &st[a];
            t->tx = tx;
            t->active = 1;
            memset(t->spoiled, 0, sizeof(t->spoiled));
            for (unsigned i = 0; i < tx.frames; i++)
                memcpy(t->payload[i], tern_svc_tx_frame(&t->svc, i, &t->block[i]),
                       tern_data_payload(tx.head.profile));
            /* preamble 80 ms, two heads, the DATA frames, END */
            t->end = now + 80 + 80 + 40 * tx.frames + 40;
            t->sent[tx.head.kind & 15]++;
            if (tx.head.kind == TERN_KIND_MESSAGE && !(tx.head.flags & TERN_FLAG_RELAYED)
                && (tx.head.flags & TERN_FLAG_RELAY))
                t->sent_relay_flag++;
        }
    }
}

static const char *long_text =
    "This is a message of more than one hundred and sixty characters, so that it "
    "takes a good number of data frames and a lost one in the middle is a real "
    "case for the repeat request. 73 de DO1AAA";

/* The data link, SPEC §9.5 */
static void test_data_link(void)
{
    static uint8_t msg[3000];
    for (size_t i = 0; i < sizeof(msg); i++)
        msg[i] = (uint8_t)(i * 31 + (i >> 8));

    /* one segment in each format, bytes arrive unchanged, binary included */
    setup(0, 0);
    link2(A, B);
    CHECK_EQ(tern_svc_data_max(TERN_DATA_FORMAT_DATA), 541);
    CHECK_EQ(tern_svc_data_max(TERN_DATA_FORMAT_FAST), 1021);
    CHECK(tern_svc_data(&st[A].svc, st[B].call, 0, msg, 1022, 1, TERN_DATA_FORMAT_FAST, now) < 0);
    CHECK(tern_svc_data(&st[A].svc, TERN_ADDR_ALL, 0, msg, 10, 1, TERN_DATA_FORMAT_DATA, now) < 0);
    CHECK(tern_svc_data(&st[A].svc, st[B].call, 0, msg, 300, 1, TERN_DATA_FORMAT_FAST, now) >= 0);
    CHECK(tern_svc_data(&st[A].svc, st[B].call, 0, msg, 5, 1, TERN_DATA_FORMAT_FAST, now) < 0);
    run(6000);
    CHECK_EQ(st[B].segments, 1);
    CHECK(st[B].nbytes == 300 && memcmp(st[B].bytes, msg, 300) == 0);
    CHECK(st[B].last_first == 1 && st[B].last_reliable == 1 && st[B].last_gap == 0);
    CHECK(st[B].data_from == st[A].call && st[B].last_port == 0);
    CHECK(st[A].out_final == 1 && st[A].out_state == TERN_SVC_DELIVERED);
    CHECK_EQ(st[A].sent[TERN_KIND_DATA], 1);
    CHECK_EQ(st[B].heard_data_caps, TERN_CAP_WIDE);
    /* the second segment, robust frames, 1 byte: padding and order */
    CHECK(tern_svc_data(&st[A].svc, st[B].call, 0, msg + 300, 1, 1, TERN_DATA_FORMAT_DATA, now) >= 0);
    run(6000);
    CHECK_EQ(st[B].segments, 2);
    CHECK(st[B].nbytes == 301 && memcmp(st[B].bytes, msg, 301) == 0);
    CHECK(st[B].last_first == 0 && st[B].last_gap == 0 && st[B].last_seq == 1);

    /* a stream of segments handed over as each one is delivered: they
     * follow the acks without the channel access, in order */
    setup(0, 0);
    link2(A, B);
    size_t sent = 0;
    int finals = 0;
    const uint32_t t0 = now;
    while (sent < sizeof(msg) && since_start(t0) < 120000) {
        if (tern_svc_state(&st[A].svc) == TERN_SVC_FREE) {
            if (finals != st[A].out_final) {
                finals = st[A].out_final;
                CHECK(st[A].out_state == TERN_SVC_DELIVERED);
            }
            size_t n = sizeof(msg) - sent;
            if (n > tern_svc_data_max(TERN_DATA_FORMAT_FAST))
                n = tern_svc_data_max(TERN_DATA_FORMAT_FAST);
            CHECK(tern_svc_data(&st[A].svc, st[B].call, 0, msg + sent, n, 1,
                                TERN_DATA_FORMAT_FAST, now) >= 0);
            sent += n;
        }
        run(10);
    }
    run(5000);
    CHECK(st[B].nbytes == sizeof(msg) && memcmp(st[B].bytes, msg, sizeof(msg)) == 0);
    CHECK_EQ(st[B].segments, 3);
    /* 3000 bytes in three segments: with the turnaround well under 10 s */
    CHECK(since_start(t0) < 10000 + 5000);
    fprintf(stderr, "data link: 3000 bytes in %u ms\n", (unsigned)(since_start(t0) - 5000));

    /* the ack is lost: the segment comes again and is delivered once */
    setup(0, 0);
    link2(A, B);
    miss[B][A] = 1;
    CHECK(tern_svc_data(&st[A].svc, st[B].call, 0, msg, 100, 1, TERN_DATA_FORMAT_DATA, now) >= 0);
    run(12000);
    CHECK_EQ(st[B].segments, 1);
    CHECK_EQ(st[B].nbytes, 100);
    CHECK(st[A].out_state == TERN_SVC_DELIVERED && st[A].sent[TERN_KIND_DATA] == 2);
    CHECK_EQ(st[B].sent[TERN_KIND_ACK], 2);

    /* frames are lost: only they are repeated */
    setup(0, 0);
    link2(A, B);
    drop[A][B] = 3;
    CHECK(tern_svc_data(&st[A].svc, st[B].call, 0, msg, 500, 1, TERN_DATA_FORMAT_FAST, now) >= 0);
    run(12000);
    CHECK(st[B].segments == 1 && st[B].nbytes == 500 && memcmp(st[B].bytes, msg, 500) == 0);
    CHECK_EQ(st[B].sent[TERN_KIND_REPEAT], 1);
    CHECK(st[A].out_state == TERN_SVC_DELIVERED);

    /* nobody there: six attempts, the last four in robust frames, then the
     * link is broken and the next segment opens it anew */
    setup(0, 0);
    CHECK(tern_svc_data(&st[A].svc, st[B].call, 0, msg, 40, 1, TERN_DATA_FORMAT_FAST, now) >= 0);
    run(60000);
    CHECK(st[A].out_final == 1 && st[A].out_state == TERN_SVC_FAILED);
    CHECK_EQ(st[A].sent[TERN_KIND_DATA], TERN_DATA_ATTEMPTS);
    link2(A, B);
    CHECK(tern_svc_data(&st[A].svc, st[B].call, 0, msg, 40, 1, TERN_DATA_FORMAT_FAST, now) >= 0);
    run(8000);
    CHECK(st[B].segments == 1 && st[B].last_first == 1 && st[B].last_seq == 1);

    /* a station that does not serve the port answers nothing */
    setup(0, 0);
    link2(A, Q);
    CHECK(tern_svc_data(&st[A].svc, st[Q].call, 0, msg, 40, 1, TERN_DATA_FORMAT_DATA, now) >= 0);
    run(60000);
    CHECK(st[Q].segments == 0 && st[Q].sent[TERN_KIND_ACK] == 0);
    CHECK(st[A].out_state == TERN_SVC_FAILED);

    /* a port tied to one station answers nothing to another */
    setup(0, 0);
    link2(A, B);
    link2(R, B);
    {
        struct tern_svc_cfg cfg = st[B].svc.cfg;
        cfg.data_peer = st[A].call;
        tern_svc_config(&st[B].svc, &cfg);
    }
    CHECK(tern_svc_data(&st[R].svc, st[B].call, 0, msg, 40, 1, TERN_DATA_FORMAT_DATA, now) >= 0);
    run(60000);
    CHECK(st[B].segments == 0 && st[B].sent[TERN_KIND_ACK] == 0 && st[B].sent[TERN_KIND_REPEAT] == 0);
    CHECK(st[R].out_state == TERN_SVC_FAILED);
    CHECK(tern_svc_data(&st[A].svc, st[B].call, 0, msg, 40, 1, TERN_DATA_FORMAT_DATA, now) >= 0);
    run(8000);
    CHECK(st[B].segments == 1 && st[A].out_state == TERN_SVC_DELIVERED);

    /* a datagram to everyone: once, no answer */
    setup(0, 0);
    link2(A, B);
    link2(A, R);
    CHECK(tern_svc_data(&st[A].svc, TERN_ADDR_ALL, 0, msg, 77, 0, TERN_DATA_FORMAT_DATA, now) >= 0);
    run(8000);
    CHECK(st[B].segments == 1 && st[R].segments == 1 && st[B].nbytes == 77);
    CHECK(st[B].last_reliable == 0);
    CHECK(st[A].out_state == TERN_SVC_SENT && st[A].sent[TERN_KIND_DATA] == 1);
    CHECK(st[B].sent[TERN_KIND_ACK] == 0);
}

/* A head-only transmission as a repeater would send it, heard by station `to`. */
static void from_repeater(int to, uint64_t repeater, uint8_t kind, uint8_t flags, uint8_t number)
{
    struct tern_head head;
    struct tern_rx_ev ev;

    memset(&head, 0, sizeof(head));
    head.src = repeater;
    head.dst = st[to].call;
    head.version = TERN_SPEC_VERSION;
    head.kind = kind;
    head.flags = flags;
    head.number = number;
    memset(&ev, 0, sizeof(ev));
    ev.head = &head;
    ev.ok = 1;
    ev.quality_byte = 20;
    ev.head_valid = 1;
    ev.type = TERN_RX_HEAD;
    tern_svc_rx(&st[to].svc, &ev, now, on_ev, &st[to]);
    ev.type = TERN_RX_END;
    tern_svc_rx(&st[to].svc, &ev, now, on_ev, &st[to]);
}

/* §10.8: a repeater takes a message over, and reports when it has arrived */
static void test_held_by_repeater(void)
{
    const uint64_t repeater = tern_call_encode("DB0ABC");
    int number;

    setup(0, 0);                 /* B hears nothing: the message would fail after six attempts */
    number = tern_svc_send(&st[A].svc, st[B].call, "Hello B", 1, now);
    CHECK(number >= 0);
    run(1500);
    CHECK_EQ(st[A].sent[TERN_KIND_MESSAGE], 1);
    CHECK_EQ(st[A].out_final, 0);
    /* an ack of somebody else without the flag changes nothing */
    from_repeater(A, repeater, TERN_KIND_ACK, TERN_FLAG_REPEATED, (uint8_t)number);
    CHECK_EQ(st[A].out_final, 0);
    /* the repeater has it: our attempts end */
    from_repeater(A, repeater, TERN_KIND_ACK, TERN_FLAG_HELD | TERN_FLAG_REPEATED, (uint8_t)number);
    CHECK_EQ(st[A].out_final, 1);
    CHECK_EQ(st[A].out_state, TERN_SVC_HELD);
    CHECK(st[A].out_via == repeater);
    run(60000);
    CHECK_EQ(st[A].sent[TERN_KIND_MESSAGE], 1);
    CHECK(!tern_svc_pending(&st[A].svc));
    CHECK_EQ(st[A].reports, 0);
    /* later it arrived: the repeater says so, and says it again; each time it is told */
    from_repeater(A, repeater, TERN_KIND_ACK, TERN_FLAG_RELAYED | TERN_FLAG_REPEATED, (uint8_t)number);
    CHECK_EQ(st[A].reports, 1);
    CHECK_EQ(st[A].report_number, number);
    CHECK(st[A].report_via == repeater);
    /* while a message is under way, the same ack with its number delivers it as before (§9.1.1) */
    number = tern_svc_send(&st[A].svc, st[B].call, "second", 1, now);
    CHECK(number >= 0);
    run(1500);
    from_repeater(A, repeater, TERN_KIND_ACK, TERN_FLAG_RELAYED | TERN_FLAG_REPEATED, (uint8_t)number);
    CHECK_EQ(st[A].out_state, TERN_SVC_DELIVERED);
    CHECK_EQ(st[A].reports, 1);
}


/* A transmission with DATA frames as the link layer delivers it, heard by
 * station `to`: head, n frames of 17 bytes, END. */
static void inject(int to, const struct tern_head *head, const uint8_t *frames, unsigned n)
{
    struct tern_rx_ev ev;

    memset(&ev, 0, sizeof(ev));
    ev.head = head;
    ev.ok = 1;
    ev.quality_byte = 20;
    ev.head_valid = 1;
    ev.type = TERN_RX_HEAD;
    tern_svc_rx(&st[to].svc, &ev, now, on_ev, &st[to]);
    for (unsigned i = 0; i < n; i++) {
        ev.type = TERN_RX_DATA;
        ev.block = (uint8_t)i;
        ev.data = frames + (size_t)i * TERN_DATA_PAYLOAD;
        ev.data_bytes = TERN_DATA_PAYLOAD;
        tern_svc_rx(&st[to].svc, &ev, now, on_ev, &st[to]);
    }
    ev.data = NULL;
    ev.type = TERN_RX_END;
    tern_svc_rx(&st[to].svc, &ev, now, on_ev, &st[to]);
}

static int sent_total(int a)
{
    int n = 0;
    for (int k = 0; k < 16; k++)
        n += st[a].sent[k];
    return n;
}

/* §9.4, station information of format 4: the stations in reach of a repeater */
static void test_present(void)
{
    const uint64_t x = tern_call_encode("DL9XYZ"), y = tern_call_encode("DO1XX");
    uint8_t r[TERN_DATA_PAYLOAD];
    struct tern_present out;

    /* the layout: two names, each with how it is heard, and the count */
    {
        const struct tern_present two = { .call = { x, y }, .quality = { 27, 0x40 | 9 }, .total = 255 };
        uint8_t cx[TERN_DATA_PAYLOAD], cy[TERN_DATA_PAYLOAD];
        const struct tern_mail m = { .call = { x, y }, .total = 0 };
        tern_mail_pack(&m, cx);                 /* callsigns as the mail frame writes them */
        memcpy(cy, cx + 7, 6);
        tern_present_pack(&two, r);
        CHECK_EQ(r[0], 4);
        CHECK(memcmp(r + 1, cx + 1, 6) == 0);
        CHECK_EQ(r[7], 27);
        CHECK(memcmp(r + 8, cy, 6) == 0);
        CHECK_EQ(r[14], 0x49);
        CHECK_EQ(r[15], 255);
        CHECK_EQ(r[16], 0);
        memset(&out, 0xAA, sizeof(out));
        CHECK(tern_present_parse(r, &out) == 1);
        CHECK(out.call[0] == x && out.call[1] == y);
        CHECK_EQ(out.quality[0], 27);
        CHECK_EQ(out.quality[1], 0x49);
        CHECK_EQ(out.total, 255);
    }
    /* one name: the second place is all zero and its quality unknown */
    {
        const struct tern_present one = { .call = { y, 0 }, .quality = { 12, 33 }, .total = 1 };
        tern_present_pack(&one, r);
        for (unsigned i = 8; i < 14; i++)
            CHECK_EQ(r[i], 0);
        CHECK_EQ(r[14], TERN_QUALITY_UNKNOWN);
        CHECK(tern_present_parse(r, &out) == 1);
        CHECK(out.call[0] == y && out.call[1] == 0);
        CHECK_EQ(out.quality[0], 12);
        CHECK_EQ(out.quality[1], TERN_QUALITY_UNKNOWN);
        CHECK_EQ(out.total, 1);
        /* a sender that leaves the byte of an empty place 0 means the same */
        r[14] = 0;
        CHECK(tern_present_parse(r, &out) == 1);
        CHECK_EQ(out.quality[1], TERN_QUALITY_UNKNOWN);
    }
    /* none */
    {
        const struct tern_present none = { .total = 0 };
        tern_present_pack(&none, r);
        CHECK_EQ(r[0], 4);
        for (unsigned i = 1; i < 7; i++)
            CHECK_EQ(r[i], 0);
        CHECK_EQ(r[15], 0);
        CHECK(tern_present_parse(r, &out) == 1);
        CHECK(out.call[0] == 0 && out.call[1] == 0 && out.total == 0);
        CHECK_EQ(out.quality[0], TERN_QUALITY_UNKNOWN);
    }
    /* another format is not this list, and this list is not another frame */
    {
        const struct tern_present two = { .call = { x, y }, .quality = { 1, 2 }, .total = 2 };
        struct tern_mail mail;
        struct tern_info info;
        struct tern_room_info room;
        tern_present_pack(&two, r);
        CHECK(tern_mail_parse(r, &mail) == 0);
        CHECK(tern_info_parse(r, &info) == 0);
        CHECK(tern_room_parse(r, &room) == 0);
        for (unsigned f = 0; f < 256; f++) {
            r[0] = (uint8_t)f;
            CHECK_EQ(tern_present_parse(r, &out), f == 4);
        }
    }

    /* a repeater's beacon with the list: it arrives as INFO with both frames */
    setup(0, 0);
    link2(A, B);
    {
        const struct tern_info info = { .time = 1794445200u, .locator = "JO53AA", .heard = 3,
                                        .flags = TERN_INFO_PRESENCE };
        const struct tern_present present = { .call = { st[B].call, x }, .quality = { 31, 8 },
                                              .total = 7 };
        const struct tern_mail mail = { .call = { x, 0 }, .total = 1 };
        struct tern_room_info room;
        unsigned taken = 9;
        int before = st[B].infos;

        memset(&room, 0, sizeof(room));
        room.count = 1;
        room.last = 12;
        strcpy(room.name, "de");

        CHECK(tern_svc_beacon_present(&st[A].svc, now, 0, &info, NULL, &present, NULL, 0, NULL,
                                      TERN_FLAG_REPEATED) >= 0);
        run(5000);
        CHECK_EQ(st[A].sent[TERN_KIND_BEACON], 1);
        CHECK_EQ(st[A].tx.frames, 2);
        CHECK_EQ(st[A].tx.head.profile, TERN_DATA_FORMAT_DATA);
        CHECK_EQ(st[B].infos, before + 1);
        CHECK_EQ(st[B].info_known, 1);
        CHECK_EQ(st[B].info.flags, TERN_INFO_PRESENCE);
        CHECK_EQ(st[B].present_known, 1);
        CHECK_EQ(st[B].mail_known, 0);
        CHECK_EQ(st[B].room_known, 0);
        CHECK(st[B].present.call[0] == st[B].call && st[B].present.call[1] == x);
        CHECK_EQ(st[B].present.quality[0], 31);
        CHECK_EQ(st[B].present.quality[1], 8);
        CHECK_EQ(st[B].present.total, 7);
        CHECK(st[B].info_from == st[A].call);
        CHECK_EQ(st[B].sent[TERN_KIND_BEACON], 0);      /* the list asks nothing of a radio */

        /* with the mail frame: three frames, both lists known, no room fits */
        before = st[B].infos;
        CHECK(tern_svc_beacon_present(&st[A].svc, now, 0, &info, &mail, &present, &room, 1, &taken,
                                      TERN_FLAG_REPEATED) >= 0);
        CHECK_EQ(taken, 0);
        run(5000);
        CHECK_EQ(st[A].tx.frames, 3);
        CHECK_EQ(st[B].infos, before + 1);
        CHECK_EQ(st[B].info_known, 1);
        CHECK_EQ(st[B].mail_known, 1);
        CHECK(st[B].mail.call[0] == x && st[B].mail.total == 1);
        CHECK_EQ(st[B].present_known, 1);
        CHECK_EQ(st[B].present.total, 7);
        CHECK_EQ(st[B].room_known, 0);

        /* with a room instead: one fits, all three in one event */
        before = st[B].infos;
        taken = 9;
        CHECK(tern_svc_beacon_present(&st[A].svc, now, 0, &info, NULL, &present, &room, 1, &taken,
                                      TERN_FLAG_REPEATED) >= 0);
        CHECK_EQ(taken, 1);
        run(5000);
        CHECK_EQ(st[A].tx.frames, 3);
        CHECK_EQ(st[B].infos, before + 1);
        CHECK_EQ(st[B].present_known, 1);
        CHECK_EQ(st[B].room_known, 1);
        CHECK(strcmp(st[B].room.name, "de") == 0);
        CHECK_EQ(st[B].room.last, 12);
        CHECK_EQ(st[B].mail_known, 0);

        /* the first frame is lost: the list stands on its own */
        before = st[B].infos;
        drop[A][B] = 1;
        CHECK(tern_svc_beacon_present(&st[A].svc, now, 0, &info, NULL, &present, NULL, 0, NULL,
                                      TERN_FLAG_REPEATED) >= 0);
        run(5000);
        CHECK_EQ(st[B].infos, before + 1);
        CHECK_EQ(st[B].info_known, 0);
        CHECK_EQ(st[B].present_known, 1);
        CHECK(st[B].present.call[0] == st[B].call);
        CHECK_EQ(st[B].sent[TERN_KIND_REPEAT], 0);

        /* the calls there were before send what they sent, without the list */
        before = st[B].infos;
        CHECK(tern_svc_beacon_list(&st[A].svc, now, 0, &info, &mail, &room, 1, &taken,
                                   TERN_FLAG_REPEATED) >= 0);
        CHECK_EQ(taken, 1);
        run(5000);
        CHECK_EQ(st[B].infos, before + 1);
        CHECK_EQ(st[B].present_known, 0);
        CHECK_EQ(st[B].mail_known, 1);
        CHECK_EQ(st[B].room_known, 1);
        /* the list needs the station information, as the mail frame does */
        CHECK(tern_svc_beacon_present(&st[A].svc, now, 0, NULL, NULL, &present, NULL, 0, NULL,
                                      0) >= 0);
        run(5000);
        CHECK_EQ(st[A].tx.frames, 0);

        /* behind the first frame the order is free: room, list, and list, mail */
        {
            uint8_t frames[3 * TERN_DATA_PAYLOAD];
            struct tern_head head;
            memset(&head, 0, sizeof(head));
            head.src = st[A].call;
            head.dst = TERN_ADDR_ALL;
            head.version = TERN_SPEC_VERSION;
            head.kind = TERN_KIND_BEACON;
            head.flags = TERN_FLAG_REPEATED;
            head.count = 3;
            head.quality = TERN_QUALITY_UNKNOWN;

            head.number = 200;
            tern_info_pack(&info, frames);
            tern_room_pack(&room, frames + TERN_DATA_PAYLOAD);
            tern_present_pack(&present, frames + 2 * TERN_DATA_PAYLOAD);
            before = st[B].infos;
            inject(B, &head, frames, 3);
            CHECK_EQ(st[B].infos, before + 1);
            CHECK(st[B].info_known && st[B].room_known && st[B].present_known && !st[B].mail_known);
            CHECK_EQ(st[B].present.total, 7);

            head.number = 201;
            tern_present_pack(&present, frames + TERN_DATA_PAYLOAD);
            tern_mail_pack(&mail, frames + 2 * TERN_DATA_PAYLOAD);
            before = st[B].infos;
            inject(B, &head, frames, 3);
            CHECK_EQ(st[B].infos, before + 1);
            CHECK(st[B].info_known && st[B].present_known && st[B].mail_known && !st[B].room_known);
            CHECK(st[B].present.call[1] == x);
            CHECK_EQ(st[B].present.quality[1], 8);

            /* a frame of a format nobody knows yet is passed over */
            head.number = 202;
            frames[2 * TERN_DATA_PAYLOAD] = 9;
            before = st[B].infos;
            inject(B, &head, frames, 3);
            CHECK_EQ(st[B].infos, before + 1);
            CHECK(st[B].info_known && st[B].present_known && !st[B].mail_known && !st[B].room_known);
        }
    }
}

/* §9.4 format 5: a notice of a repeater */
static void notice_check(const uint8_t *text, size_t len, const char *want)
{
    uint8_t r[TERN_DATA_PAYLOAD];
    struct tern_notice out;
    memset(r, 0, sizeof(r));
    r[0] = 5;
    r[1] = 6;
    memcpy(r + 2, text, len);
    CHECK_EQ(tern_notice_parse(r, &out), 1);
    CHECK_EQ(out.holds, 6);
    CHECK(strcmp(out.text, want) == 0);
}

static void test_notice(void)
{
    uint8_t r[TERN_DATA_PAYLOAD];
    struct tern_notice in, out;
    memset(&in, 0, sizeof(in));

    /* there and back, bytes where the spec puts them */
    in.holds = 6;
    strcpy(in.text, "Serial DO1XX");
    tern_notice_pack(&in, r);
    CHECK_EQ(r[0], 5);
    CHECK_EQ(r[1], 6);
    CHECK(memcmp(r + 2, "Serial DO1XX", 12) == 0);
    CHECK(r[14] == 0 && r[15] == 0 && r[16] == 0);
    CHECK_EQ(tern_notice_parse(r, &out), 1);
    CHECK_EQ(out.holds, 6);
    CHECK(strcmp(out.text, "Serial DO1XX") == 0);

    /* 15 bytes in full, no terminator on the air */
    strcpy(in.text, "ABCDEFGHIJKLMNO");
    tern_notice_pack(&in, r);
    CHECK(memcmp(r + 2, "ABCDEFGHIJKLMNO", 15) == 0);
    CHECK_EQ(tern_notice_parse(r, &out), 1);
    CHECK(strcmp(out.text, "ABCDEFGHIJKLMNO") == 0);

    /* withdrawn: holds 0, the text may be empty */
    in.holds = 0;
    in.text[0] = 0;
    tern_notice_pack(&in, r);
    CHECK_EQ(r[1], 0);
    CHECK_EQ(tern_notice_parse(r, &out), 1);
    CHECK_EQ(out.holds, 0);
    CHECK_EQ(out.text[0], 0);

    /* the sender cuts between whole characters: a character cut off at the
     * end of the text stays out */
    in.holds = 1;
    strcpy(in.text, "ABCDEFGHIJKLMN\xC3");
    tern_notice_pack(&in, r);
    CHECK(memcmp(r + 2, "ABCDEFGHIJKLMN", 14) == 0);
    CHECK_EQ(r[16], 0);
    {
        struct tern_notice u;
        memset(&u, 0, sizeof(u));
        u.holds = 3;
        strcpy(u.text, "Gr\xC3\xBC\xC3\x9F" "e");      /* "Grüße", 7 bytes */
        tern_notice_pack(&u, r);
        CHECK(memcmp(r + 2, "Gr\xC3\xBC\xC3\x9F" "e", 7) == 0);
        CHECK_EQ(tern_notice_parse(r, &out), 1);
        CHECK(strcmp(out.text, u.text) == 0);
        /* control characters go out as spaces */
        strcpy(u.text, "a\tb\x7F" "c");
        tern_notice_pack(&u, r);
        CHECK(memcmp(r + 2, "a b c", 5) == 0);
    }

    /* the receiver: the text ends at the first zero byte */
    notice_check((const uint8_t *)"AB\0CD", 5, "AB");
    /* control characters become spaces */
    notice_check((const uint8_t *)"A\x01" "B\x1F" "C", 5, "A B C");
    /* a character cut off at the end is dropped */
    notice_check((const uint8_t *)"ABCDEFGHIJKLM\xE2\x82", 15, "ABCDEFGHIJKLM");
    notice_check((const uint8_t *)"ABCDEFGHIJKLMN\xC3", 15, "ABCDEFGHIJKLMN");
    /* a whole one at the end stays */
    notice_check((const uint8_t *)"ABCDEFGHIJKL\xE2\x82\xAC", 15, "ABCDEFGHIJKL\xE2\x82\xAC");
    /* stray bytes become '?': a lone continuation, a lead without its rest,
     * an overlong form, a surrogate */
    notice_check((const uint8_t *)"A\x80" "B", 3, "A?B");
    notice_check((const uint8_t *)"A\xC3" "B", 3, "A?B");
    notice_check((const uint8_t *)"\xC0\xAF", 2, "??");
    notice_check((const uint8_t *)"\xE0\x80\xAF", 3, "???");
    notice_check((const uint8_t *)"\xED\xA0\x80", 3, "???");
    notice_check((const uint8_t *)"\xFF", 1, "?");

    /* another format is not a notice, and a notice is not another frame */
    {
        struct tern_mail mail;
        struct tern_info info;
        struct tern_room_info room;
        struct tern_present present;
        in.holds = 6;
        strcpy(in.text, "x");
        tern_notice_pack(&in, r);
        CHECK(tern_mail_parse(r, &mail) == 0);
        CHECK(tern_info_parse(r, &info) == 0);
        CHECK(tern_room_parse(r, &room) == 0);
        CHECK(tern_present_parse(r, &present) == 0);
        for (unsigned f = 0; f < 256; f++) {
            r[0] = (uint8_t)f;
            CHECK_EQ(tern_notice_parse(r, &out), f == 5);
        }
    }

    /* in a beacon: behind the list, before the rooms; it arrives in the
     * INFO event, and stands on its own */
    setup(0, 0);
    link2(A, B);
    {
        const uint64_t x = tern_call_encode("DL1ABC");
        const struct tern_info info = { .time = 1794445200u, .locator = "JO53AA", .heard = 3,
                                        .flags = TERN_INFO_PRESENCE };
        const struct tern_present present = { .call = { x, 0 }, .quality = { 31, 0 }, .total = 1 };
        const struct tern_mail mail = { .call = { x, 0 }, .total = 1 };
        struct tern_room_info room;
        unsigned taken = 9;
        int before;

        memset(&room, 0, sizeof(room));
        room.count = 1;
        room.last = 3;
        strcpy(room.name, "de");
        in.holds = 6;
        strcpy(in.text, "Serial DO1XX");

        before = st[B].infos;
        CHECK(tern_svc_beacon_notice(&st[A].svc, now, 0, &info, NULL, NULL, &in, &room, 1, &taken,
                                     TERN_FLAG_REPEATED) >= 0);
        run(5000);
        CHECK_EQ(taken, 1);
        CHECK_EQ(st[A].tx.frames, 3);
        CHECK_EQ(st[B].infos, before + 1);
        CHECK_EQ(st[B].notice_known, 1);
        CHECK_EQ(st[B].notice.holds, 6);
        CHECK(strcmp(st[B].notice.text, "Serial DO1XX") == 0);
        CHECK_EQ(st[B].room_known, 1);

        /* mail and list fill the beacon: the notice does not fit, no room either */
        before = st[B].infos;
        taken = 9;
        CHECK(tern_svc_beacon_notice(&st[A].svc, now, 0, &info, &mail, &present, &in, &room, 1,
                                     &taken, TERN_FLAG_REPEATED) >= 0);
        run(5000);
        CHECK_EQ(taken, 0);
        CHECK_EQ(st[A].tx.frames, 3);
        CHECK_EQ(st[B].notice_known, 0);
        CHECK_EQ(st[B].mail_known, 1);
        CHECK_EQ(st[B].present_known, 1);

        /* the list and the notice */
        before = st[B].infos;
        CHECK(tern_svc_beacon_notice(&st[A].svc, now, 0, &info, NULL, &present, &in, NULL, 0, NULL,
                                     TERN_FLAG_REPEATED) >= 0);
        run(5000);
        CHECK_EQ(st[B].infos, before + 1);
        CHECK_EQ(st[B].present_known, 1);
        CHECK_EQ(st[B].notice_known, 1);

        /* the first frame is lost: the notice stands on its own */
        before = st[B].infos;
        drop[A][B] = 1;
        CHECK(tern_svc_beacon_notice(&st[A].svc, now, 0, &info, NULL, NULL, &in, NULL, 0, NULL,
                                     TERN_FLAG_REPEATED) >= 0);
        run(5000);
        CHECK_EQ(st[B].infos, before + 1);
        CHECK_EQ(st[B].info_known, 0);
        CHECK_EQ(st[B].notice_known, 1);
        CHECK(strcmp(st[B].notice.text, "Serial DO1XX") == 0);

        /* beacon_present sends no notice */
        before = st[B].infos;
        CHECK(tern_svc_beacon_present(&st[A].svc, now, 0, &info, NULL, &present, NULL, 0, NULL,
                                      TERN_FLAG_REPEATED) >= 0);
        run(5000);
        CHECK_EQ(st[B].infos, before + 1);
        CHECK_EQ(st[B].notice_known, 0);
    }
}

/* §9.4 formats 6 and 7, format 1 bytes 15-16, §9.9: what roaming reads */
static void test_roaming_frames(void)
{
    uint8_t r[TERN_DATA_PAYLOAD];

    /* a neighbour, at its ends */
    {
        struct tern_neighbour in, out;
        memset(&in, 0, sizeof(in));
        in.place = 2; in.count = 3; in.same_network = 1;
        in.call = tern_call_encode("QR0RPT");
        in.output_100hz = 4384000;          /* 438.400 MHz */
        in.shift_100k = -76;                /* 7.6 MHz below */
        in.sched_offset = 35; in.modes = TERN_INFO_L12 | TERN_INFO_P12;
        in.balance_db = -4;
        strcpy(in.locator, "JO43");
        tern_neighbour_pack(&in, r);
        static const uint8_t want[TERN_DATA_PAYLOAD] = {
            6, 0x92, 0x00, 0x00, 0x7C, 0x95, 0x3F, 0xA1, 0x42, 0xE5, 0x00, 0xB4, 35, 0x41, 0xFC,
            0x44, 0xEB };   /* JO43: ((9 · 18 + 14) · 10 + 4) · 10 + 3 = 17643 */
        CHECK(memcmp(r, want, sizeof(want)) == 0);
        CHECK_EQ(tern_neighbour_parse(r, &out), 1);
        CHECK_EQ(out.place, 2);
        CHECK_EQ(out.count, 3);
        CHECK_EQ(out.same_network, 1);
        CHECK(out.call == in.call);
        CHECK_EQ(out.output_100hz, 4384000u);
        CHECK_EQ(out.shift_100k, -76);
        CHECK_EQ(out.sched_offset, 35);
        CHECK_EQ(out.modes, TERN_INFO_L12 | TERN_INFO_P12);
        CHECK_EQ(out.balance_db, -4);
        CHECK(strcmp(out.locator, "JO43") == 0);
        /* unknown values */
        memset(&in, 0, sizeof(in));
        in.count = 1; in.shift_100k = TERN_SHIFT_UNKNOWN; in.sched_offset = 120;
        in.balance_db = TERN_BALANCE_UNKNOWN; strcpy(in.locator, "XX99");
        tern_neighbour_pack(&in, r);
        CHECK_EQ(r[11], 0x80);
        CHECK_EQ(r[12], TERN_SCHED_NONE);
        CHECK_EQ(r[15], 0xFF);
        CHECK_EQ(r[16], 0xFF);
        CHECK_EQ(tern_neighbour_parse(r, &out), 1);
        CHECK_EQ(out.shift_100k, TERN_SHIFT_UNKNOWN);
        CHECK_EQ(out.balance_db, TERN_BALANCE_UNKNOWN);
        CHECK_EQ(out.locator[0], '\0');
    }
    /* locators of four characters: the corners and small letters */
    {
        char loc[5];
        CHECK_EQ(tern_locator4_pack("AA00"), 0);
        CHECK_EQ(tern_locator4_pack("RR99"), 32399);
        CHECK_EQ(tern_locator4_pack("jo53"), tern_locator4_pack("JO53"));
        CHECK_EQ(tern_locator4_pack("JO5"), 0xFFFF);
        CHECK_EQ(tern_locator4_pack("JS53"), 0xFFFF);
        tern_locator4_unpack(32399, loc);
        CHECK(strcmp(loc, "RR99") == 0);
        tern_locator4_unpack(32400, loc);
        CHECK_EQ(loc[0], '\0');
    }
    /* the rooms of a station */
    {
        struct tern_station_rooms in = { .group = { 1631, 59106 } }, out;
        tern_station_rooms_pack(&in, r);
        CHECK_EQ(r[0], 7);
        CHECK_EQ(r[1], 0x06);
        CHECK_EQ(r[2], 0x5F);
        CHECK_EQ(r[3], 0xE6);
        CHECK_EQ(r[4], 0xE2);
        CHECK_EQ(r[5], 0);
        CHECK_EQ(tern_station_rooms_parse(r, &out), 1);
        CHECK_EQ(out.group[0], 1631);
        CHECK_EQ(out.group[1], 59106);
        CHECK_EQ(out.group[2], 0);
        for (unsigned f = 0; f < 256; f++) {
            r[0] = (uint8_t)f;
            CHECK_EQ(tern_station_rooms_parse(r, &out), f == 7);
        }
    }
    /* the schedule of beacons in format 1, and a sender of 0.6 without one */
    {
        struct tern_info in = { .time = 1794445200u, .locator = "JO43XH", .sched_period = 3,
                                .sched_offset = 42 }, out;
        tern_info_pack(&in, r);
        CHECK_EQ(r[15], 3);
        CHECK_EQ(r[16], 42);
        CHECK_EQ(tern_info_parse(r, &out), 1);
        CHECK_EQ(out.sched_period, 3);
        CHECK_EQ(out.sched_offset, 42);
        in.sched_period = 0;
        tern_info_pack(&in, r);
        CHECK_EQ(r[15], 0);
        CHECK_EQ(r[16], TERN_SCHED_NONE);
        r[16] = 0;                          /* as 0.6 sent it */
        CHECK_EQ(tern_info_parse(r, &out), 1);
        CHECK_EQ(out.sched_period, 0);
    }

    /* over the air: a repeater names two neighbours */
    setup(0, 0);
    link2(A, B);
    {
        const struct tern_info info = { .time = 1794445200u, .locator = "JO43XH",
                                        .modes = TERN_INFO_L12, .sched_period = 1,
                                        .sched_offset = 20 };
        struct tern_neighbour n0, n1;
        uint8_t frames[3 * TERN_DATA_PAYLOAD];
        memset(&n0, 0, sizeof(n0));
        memset(&n1, 0, sizeof(n1));
        n0.place = 0; n0.count = 2; n0.same_network = 1; n0.call = tern_call_encode("QR0AAA");
        n0.output_100hz = 4387500; n0.shift_100k = -76; n0.sched_offset = 50;
        n1.place = 1; n1.count = 2; n1.call = tern_call_encode("QR0BBB");
        n1.output_100hz = 1457000; n1.shift_100k = -6; n1.sched_offset = TERN_SCHED_NONE;
        tern_info_pack(&info, frames);
        tern_neighbour_pack(&n0, frames + TERN_DATA_PAYLOAD);
        tern_neighbour_pack(&n1, frames + 2 * TERN_DATA_PAYLOAD);
        const int before = st[B].infos;
        CHECK(tern_svc_beacon_frames(&st[A].svc, TERN_ADDR_ALL, now, 0, frames, 3,
                                     TERN_FLAG_REPEATED) >= 0);
        run(5000);
        CHECK_EQ(st[A].tx.frames, 3);
        CHECK_EQ(st[B].infos, before + 2);  /* the second neighbour comes alone */
        CHECK_EQ(st[B].neighbours, 2);
        CHECK(st[B].neighbour[0].call == n0.call);
        CHECK_EQ(st[B].neighbour[0].same_network, 1);
        CHECK_EQ(st[B].neighbour[0].sched_offset, 50);
        CHECK(st[B].neighbour[1].call == n1.call);
        CHECK_EQ(st[B].neighbour[1].output_100hz, 1457000u);
        CHECK_EQ(st[B].neighbour[1].shift_100k, -6);
        CHECK_EQ(st[B].info.sched_period, 1);
        CHECK_EQ(st[B].info.sched_offset, 20);
        CHECK(tern_svc_beacon_frames(&st[A].svc, TERN_ADDR_ALL, now, 0, frames, 4, 0) < 0);
    }
    /* after a change of repeater: a beacon to the repeater with the rooms
     * the station follows, alone; it is a report of presence */
    {
        const struct tern_station_rooms rooms = { .group = { 1631 } };
        uint8_t frame[TERN_DATA_PAYLOAD];
        tern_station_rooms_pack(&rooms, frame);
        const int presences = st[A].presences, infos = st[A].infos;
        CHECK(tern_svc_beacon_frames(&st[B].svc, st[A].call, now, 0, frame, 1, 0) >= 0);
        run(5000);
        CHECK_EQ(st[A].presences, presences + 1);
        CHECK(st[A].presence_from == st[B].call);
        CHECK(st[A].presence_to == st[A].call);
        CHECK_EQ(st[A].presence_interval, 0);
        CHECK_EQ(st[A].infos, infos + 1);
        CHECK_EQ(st[A].info_known, 0);
        CHECK_EQ(st[A].station_rooms_known, 1);
        CHECK_EQ(st[A].station_rooms.group[0], 1631);
    }
}

/* §9.4 rule 8: how often a radio reports, as a code and back */
static void test_presence_codes(void)
{
    static const uint32_t seconds[TERN_PRESENCE_CODES] = { 60, 120, 300, 600, 900 };
    static const unsigned minutes[TERN_PRESENCE_CODES] = { 1, 2, 5, 10, 15 };
    for (unsigned c = 0; c < TERN_PRESENCE_CODES; c++) {
        CHECK_EQ(tern_presence_seconds(c), seconds[c]);
        CHECK_EQ(tern_presence_minutes(c), minutes[c]);
        CHECK_EQ(tern_presence_code(seconds[c]), c);
        CHECK_EQ(tern_presence_code_minutes(minutes[c]), c);
    }
    /* a code nobody assigned names no interval */
    for (unsigned c = TERN_PRESENCE_CODES; c < 16; c++)
        CHECK_EQ(tern_presence_seconds(c), 60);
    CHECK_EQ(tern_presence_seconds(255), 60);
    CHECK_EQ(tern_presence_minutes(9), 1);
    /* the nearest code; of two equally near the one that reports more often */
    CHECK_EQ(tern_presence_code(0), 0);
    CHECK_EQ(tern_presence_code(59), 0);
    CHECK_EQ(tern_presence_code(90), 0);
    CHECK_EQ(tern_presence_code(91), 1);
    CHECK_EQ(tern_presence_code(210), 1);
    CHECK_EQ(tern_presence_code(211), 2);
    CHECK_EQ(tern_presence_code(450), 2);
    CHECK_EQ(tern_presence_code(451), 3);
    CHECK_EQ(tern_presence_code(750), 3);
    CHECK_EQ(tern_presence_code(751), 4);
    CHECK_EQ(tern_presence_code(86400), 4);
    CHECK_EQ(tern_presence_code(0xFFFFFFFFu), 4);
    CHECK_EQ(tern_presence_code_minutes(0), 0);
    CHECK_EQ(tern_presence_code_minutes(3), 1);
    CHECK_EQ(tern_presence_code_minutes(4), 2);
    CHECK_EQ(tern_presence_code_minutes(7), 2);
    CHECK_EQ(tern_presence_code_minutes(8), 3);
    CHECK_EQ(tern_presence_code_minutes(12), 3);
    CHECK_EQ(tern_presence_code_minutes(13), 4);
    CHECK_EQ(tern_presence_code_minutes(60), 4);
    CHECK_EQ(tern_presence_code_minutes(0xFFFFFFFFu), 4);
}

struct link_seen {
    int heads, voice, data, text, ends;
    struct tern_head head;
    unsigned profile;
    int to;                     /* the station whose services get the events */
};

static void on_link(void *user, const struct tern_rx_ev *ev)
{
    struct link_seen *c = user;
    switch (ev->type) {
    case TERN_RX_HEAD:  c->heads++; c->head = *ev->head; c->profile = ev->profile; break;
    case TERN_RX_VOICE: c->voice++; break;
    case TERN_RX_DATA:  c->data++; break;
    case TERN_RX_TEXT:  c->text++; break;
    case TERN_RX_END:   c->ends++; break;
    default: break;
    }
    tern_svc_rx(&st[c->to].svc, ev, now, on_ev, &st[c->to]);
}

/* A report of presence through the link layer of both sides: what the
 * services hand out is sent frame by frame, and the frames a receiver gets
 * from its demodulator go through its link layer into its services. The
 * `profile` field names how often the report comes; codes 1, 2 and 4 are
 * also the numbers of voice profiles, 4 of the wide one, and 1 and 2 of
 * DATA formats. It must stay a beacon of 200 ms in the narrow width. */
static void presence_on_the_air(unsigned code)
{
    static struct tern_demod_frame f;
    static struct tern_rx rx;
    static uint8_t info[512], chan[TERN_CODED_BITS_WIDE];
    static int8_t sym[TERN_SYMBOLS_WIDE];
    struct tern_svc_tx tx;
    struct tern_tx t;
    struct link_seen seen;
    enum tern_width w = TERN_WIDE;
    int got = 0, frames = 0;
    const int presences = st[A].presences, beacons = st[A].beacons, events = st[A].events;

    CHECK(tern_svc_presence(&st[B].svc, st[A].call, now, 0, code) >= 0);
    for (int i = 0; i < 400 && !got; i++, now += 10)
        got = tern_svc_poll(&st[B].svc, now, 0, &tx, on_ev, &st[B]);
    CHECK(got);
    if (!got)
        return;
    CHECK_EQ(tx.head.kind, TERN_KIND_BEACON);
    CHECK_EQ(tx.head.profile, code);
    CHECK_EQ(tx.head.count, 0);
    CHECK_EQ(tx.frames, 0);
    CHECK(tx.head.dst == st[A].call);
    CHECK_EQ(tx.head.flags, 0);

    /* the transmitter: preamble, two heads, END; never wide, never a payload */
    tern_tx_start(&t, &tx.head);
    tern_tx_set_frames(&t, tx.frames);
    for (;;) {
        CHECK(!tern_tx_wants_codec(&t));
        CHECK(!tern_tx_wants_data(&t));
        const size_t n = tern_tx_next(&t, NULL, sym, &w);
        if (n == 0)
            break;
        CHECK_EQ(n, TERN_SYMBOLS_NARROW);
        CHECK_EQ(w, TERN_NARROW);
        frames++;
        if (frames > 20)
            break;
    }
    CHECK_EQ(frames, 5);
    tern_svc_tx_done(&st[B].svc, now, on_ev, &st[B]);

    /* the receiver: HEAD, HEAD, END */
    memset(&seen, 0, sizeof(seen));
    seen.to = A;
    tern_rx_init(&rx);
    tern_head_pack(&t.head, info);
    tern_frame_encode(TERN_NARROW, info, TERN_HEAD_BITS, chan);
    for (int k = 0; k < 3; k++) {
        memset(&f, 0, sizeof(f));
        f.type = k < 2 ? TERN_FT_HEAD : TERN_FT_END;
        f.confirmed = 1;
        f.polarity = 1;
        f.level = 1.0f;
        f.nsym = TERN_CODED_BITS_NARROW / 2;
        for (size_t i = 0; i < TERN_CODED_BITS_NARROW; i++)
            f.soft[i] = chan[i] ? 100 : -100;
        tern_rx_frame(&rx, &f, on_link, &seen);
        if (k < 2) {
            CHECK(!rx.profile_known);       /* no speech is expected behind this head */
            CHECK_EQ(rx.w, TERN_NARROW);
        }
    }
    CHECK_EQ(seen.heads, 3);
    CHECK_EQ(seen.ends, 1);
    CHECK_EQ(seen.voice + seen.data + seen.text, 0);
    CHECK_EQ(seen.head.kind, TERN_KIND_BEACON);
    CHECK_EQ(seen.head.profile, code);
    CHECK_EQ(seen.head.count, 0);
    CHECK(!rx.open);
    /* ... and the services of the repeater: a beacon heard, a presence, nothing else */
    CHECK_EQ(st[A].events, events + 1);
    CHECK_EQ(st[A].beacons, beacons + 1);
    CHECK_EQ(st[A].presences, presences + 1);
    CHECK_EQ(st[A].presence_interval, code);
    CHECK(st[A].presence_from == st[B].call);
    CHECK(st[A].presence_to == st[A].call);
    CHECK(!tern_svc_pending(&st[A].svc));
    CHECK(!tern_svc_pending(&st[B].svc));
}

/* §9.4 rule 8: a report of presence that names how often it comes */
static void test_presence(void)
{
    int n1, n2;

    test_presence_codes();

    setup(0, 0);
    link2(A, B);
    link2(B, R);
    /* B reports to the repeater A every 15 minutes; R listens on the channel */
    n1 = tern_svc_presence(&st[B].svc, st[A].call, now, 2000, 4);
    CHECK(n1 >= 0);
    run(1500);
    CHECK_EQ(st[B].sent[TERN_KIND_BEACON], 0);      /* not before its delay */
    run(5000);
    CHECK_EQ(st[B].sent[TERN_KIND_BEACON], 1);
    CHECK_EQ(sent_total(B), 1);
    /* the head carries the field, and nothing follows it */
    CHECK_EQ(st[B].tx.head.kind, TERN_KIND_BEACON);
    CHECK_EQ(st[B].tx.head.profile, 4);
    CHECK_EQ(st[B].tx.head.count, 0);
    CHECK_EQ(st[B].tx.frames, 0);
    CHECK(st[B].tx.head.dst == st[A].call);
    CHECK_EQ(st[B].tx.head.number, n1);
    /* the repeater: a beacon heard, told as a presence with its interval */
    CHECK_EQ(st[A].events, 1);
    CHECK_EQ(st[A].beacons, 1);
    CHECK_EQ(st[A].heard[TERN_KIND_BEACON], 1);
    CHECK_EQ(st[A].heard[TERN_KIND_VOICE], 0);
    CHECK_EQ(st[A].presences, 1);
    CHECK_EQ(st[A].presence_interval, 4);
    CHECK_EQ(tern_presence_seconds(st[A].presence_interval), 900);
    CHECK(st[A].presence_from == st[B].call && st[A].presence_to == st[A].call);
    CHECK_EQ(st[A].infos + st[A].messages + st[A].segments + st[A].answers, 0);
    /* a third station hears whom it was for */
    CHECK_EQ(st[R].presences, 1);
    CHECK(st[R].presence_to == st[A].call);
    /* nobody answers */
    run(30000);
    CHECK_EQ(sent_total(A) + sent_total(R), 0);
    CHECK_EQ(sent_total(B), 1);
    CHECK(!tern_svc_pending(&st[A].svc) && !tern_svc_pending(&st[B].svc));

    /* a code that is not assigned and a report to everyone are refused,
     * and take no number */
    CHECK(tern_svc_presence(&st[B].svc, st[A].call, now, 0, TERN_PRESENCE_CODES) < 0);
    CHECK(tern_svc_presence(&st[B].svc, st[A].call, now, 0, 15) < 0);
    CHECK(tern_svc_presence(&st[B].svc, TERN_ADDR_ALL, now, 0, 1) < 0);
    CHECK(tern_svc_presence(&st[B].svc, tern_addr_from_group(7), now, 0, 1) < 0);
    CHECK(!tern_svc_pending(&st[B].svc));
    n2 = tern_svc_presence(&st[B].svc, st[A].call, now, 0, 0);
    CHECK_EQ(n2, (n1 + 1) & 255);
    run(5000);
    CHECK_EQ(st[A].presences, 2);
    CHECK_EQ(st[A].presence_interval, 0);

    /* the call there was before: about every minute, the field 0 */
    CHECK(tern_svc_beacon_to(&st[B].svc, st[A].call, now, 0) >= 0);
    run(5000);
    CHECK_EQ(st[B].tx.head.profile, 0);
    CHECK_EQ(st[A].presences, 3);
    CHECK_EQ(st[A].presence_interval, 0);
    /* a beacon to everyone is no report of presence, with or without frames */
    {
        const struct tern_info info = { .heard = 1 };
        CHECK(tern_svc_beacon(&st[B].svc, now, 0, NULL, 0) >= 0);
        run(5000);
        CHECK(tern_svc_beacon(&st[B].svc, now, 0, &info, 0) >= 0);
        run(5000);
        CHECK_EQ(st[B].tx.head.profile, 0);
        CHECK_EQ(st[A].beacons, 5);
        CHECK_EQ(st[A].presences, 3);
    }

    /* every code through the link layer of both sides */
    setup(0, 0);
    for (unsigned code = 0; code < TERN_PRESENCE_CODES; code++)
        presence_on_the_air(code);
}

/* §8.5, §10.10: a repeater tells a station how it arrived */
static void test_repeater_report(void)
{
    uint8_t r[TERN_DATA_PAYLOAD];
    struct tern_repeater_report out;

    /* the layout, at its ends */
    {
        const struct tern_repeater_report rep = { .quality = 27, .level_dbm = -113,
            .offset_hz = -300, .frames = 65535, .bad = 258, .filled = 3, .remote = 0x1234,
            .number = 201, .kind = TERN_KIND_VOICE, .profile = TERN_PROFILE_Q25 };
        static const uint8_t bytes[TERN_DATA_PAYLOAD] = {
            1, 27, 0x8F, 0xFE, 0xD4, 0xFF, 0xFF, 0x01, 0x02, 0x00, 0x03, 0x12, 0x34, 201, 0x15, 0, 0 };
        tern_repeater_report_pack(&rep, r);
        CHECK(memcmp(r, bytes, sizeof(bytes)) == 0);
        memset(&out, 0xAA, sizeof(out));
        CHECK(tern_repeater_report_parse(r, &out) == 1);
        CHECK_EQ(out.quality, 27);
        CHECK_EQ(out.level_dbm, -113);
        CHECK_EQ(out.offset_hz, -300);
        CHECK_EQ(out.frames, 65535);
        CHECK_EQ(out.bad, 258);
        CHECK_EQ(out.filled, 3);
        CHECK_EQ(out.remote, 0x1234);
        CHECK_EQ(out.number, 201);
        CHECK_EQ(out.kind, TERN_KIND_VOICE);
        CHECK_EQ(out.profile, TERN_PROFILE_Q25);
    }
    {
        /* level unknown, the other ends, and kind and profile kept to their four bits */
        const struct tern_repeater_report rep = { .quality = TERN_QUALITY_UNKNOWN,
            .level_dbm = TERN_LEVEL_UNKNOWN, .offset_hz = 32767, .frames = 0, .bad = 65535,
            .filled = 65535, .remote = 65535, .number = 255, .kind = 0xF1, .profile = 0xF2 };
        tern_repeater_report_pack(&rep, r);
        CHECK_EQ(r[0], 1);
        CHECK_EQ(r[2], 127);
        CHECK_EQ(r[14], 0x12);
        CHECK_EQ(r[15], 0);
        CHECK_EQ(r[16], 0);
        CHECK(tern_repeater_report_parse(r, &out) == 1);
        CHECK_EQ(out.quality, TERN_QUALITY_UNKNOWN);
        CHECK_EQ(out.level_dbm, TERN_LEVEL_UNKNOWN);
        CHECK_EQ(out.offset_hz, 32767);
        CHECK_EQ(out.frames, 0);
        CHECK_EQ(out.bad, 65535);
        CHECK_EQ(out.filled, 65535);
        CHECK_EQ(out.remote, 65535);
        CHECK_EQ(out.number, 255);
        CHECK_EQ(out.kind, 1);
        CHECK_EQ(out.profile, 2);
        r[3] = 0x80; r[4] = 0x00; r[2] = 0x80;
        CHECK(tern_repeater_report_parse(r, &out) == 1);
        CHECK_EQ(out.offset_hz, -32768);
        CHECK_EQ(out.level_dbm, -128);
        for (unsigned f = 0; f < 256; f++) {
            r[0] = (uint8_t)f;
            CHECK_EQ(tern_repeater_report_parse(r, &out), f == 1);
        }
    }

    /* A is the repeater and tells B; R hears it too and relays for others */
    setup(1, 0);
    link2(A, B);
    link2(A, R);
    link2(B, R);
    {
        const struct tern_repeater_report rep = { .quality = 0x40 | 27, .level_dbm = -87,
            .offset_hz = 140, .frames = 312, .bad = 4, .filled = 1, .remote = 20, .number = 66,
            .kind = TERN_KIND_VOICE, .profile = TERN_PROFILE_Q25 };
        int number;

        CHECK(tern_svc_report(&st[A].svc, st[B].call, now, NULL, 0) < 0);
        CHECK(tern_svc_report(&st[A].svc, TERN_ADDR_ALL, now, &rep, 0) < 0);
        CHECK(tern_svc_report(&st[A].svc, tern_addr_from_group(3), now, &rep, 0) < 0);
        CHECK(!tern_svc_pending(&st[A].svc));
        /* flags that would ask for an answer or a relay do not go out */
        number = tern_svc_report(&st[A].svc, st[B].call, now, &rep,
                                 TERN_FLAG_REPEATED | TERN_FLAG_ACK | TERN_FLAG_RELAY
                                 | (1u << TERN_FLAG_HOPS_SHIFT));
        CHECK(number >= 0);
        run(20);                                    /* behind the transmission, as an answer */
        CHECK_EQ(st[A].sent[TERN_KIND_REPORT], 1);
        CHECK_EQ(st[A].tx.head.kind, TERN_KIND_REPORT);
        CHECK_EQ(st[A].tx.head.flags, TERN_FLAG_REPEATED);
        CHECK_EQ(st[A].tx.head.count, 1);
        CHECK_EQ(st[A].tx.frames, 1);
        CHECK_EQ(st[A].tx.head.profile, TERN_DATA_FORMAT_DATA);
        CHECK_EQ(st[A].tx.head.number, number);
        CHECK(st[A].tx.head.dst == st[B].call);
        run(1000);
        /* B: it is for us, with everything the repeater said */
        CHECK_EQ(st[B].rreports, 1);
        CHECK_EQ(st[B].rreport_for_us, 1);
        CHECK(st[B].rreport_from == st[A].call);
        CHECK(memcmp(&st[B].rreport, &rep, sizeof(rep)) == 0);
        CHECK_EQ(st[B].rreport.frames, 312);
        CHECK_EQ(st[B].rreport.number, 66);
        /* ... and the repeater is heard as with every head of it */
        CHECK_EQ(st[B].heard[TERN_KIND_REPORT], 1);
        CHECK_EQ(st[B].heard_flags, TERN_FLAG_REPEATED);
        CHECK_EQ(st[B].events, 2);
        /* R: the same report, not for it */
        CHECK_EQ(st[R].rreports, 1);
        CHECK_EQ(st[R].rreport_for_us, 0);
        CHECK(st[R].rreport_from == st[A].call);
        CHECK_EQ(st[R].rreport.bad, 4);
        CHECK_EQ(st[R].heard[TERN_KIND_REPORT], 1);
        CHECK_EQ(st[B].reports + st[R].reports, 0);     /* not the report of a message held */
        CHECK_EQ(st[B].messages + st[R].messages + st[B].answers + st[R].answers, 0);
        /* nobody answers, acknowledges or passes it on */
        run(30000);
        CHECK_EQ(sent_total(A), 1);
        CHECK_EQ(sent_total(B) + sent_total(R), 0);
        CHECK(!tern_svc_pending(&st[A].svc) && !tern_svc_pending(&st[B].svc)
              && !tern_svc_pending(&st[R].svc));

        /* its frame is lost: no event, and nobody asks for it again */
        drop[A][B] = 1;
        CHECK(tern_svc_report(&st[A].svc, st[B].call, now, &rep, TERN_FLAG_REPEATED) >= 0);
        run(30000);
        CHECK_EQ(st[A].sent[TERN_KIND_REPORT], 2);
        CHECK_EQ(st[B].rreports, 1);
        CHECK_EQ(st[B].heard[TERN_KIND_REPORT], 2);
        CHECK_EQ(st[R].rreports, 2);
        CHECK_EQ(sent_total(B) + sent_total(R), 0);

        /* a report that does carry such flags, as some other sender might
         * build it: still nobody answers, and the relay R leaves it alone */
        {
            struct tern_head head;
            memset(&head, 0, sizeof(head));
            head.src = tern_call_encode("DB0ABC");
            head.dst = st[B].call;
            head.version = TERN_SPEC_VERSION;
            head.kind = TERN_KIND_REPORT;
            head.flags = TERN_FLAG_REPEATED | TERN_FLAG_ACK | TERN_FLAG_RELAY
                         | (1u << TERN_FLAG_HOPS_SHIFT);
            head.number = 9;
            head.count = 1;
            head.quality = TERN_QUALITY_UNKNOWN;
            tern_repeater_report_pack(&rep, r);
            inject(B, &head, r, 1);
            inject(R, &head, r, 1);
            CHECK_EQ(st[B].rreports, 2);
            CHECK_EQ(st[B].rreport_for_us, 1);
            CHECK(st[B].rreport_from == head.src);
            CHECK_EQ(st[R].rreports, 3);
            CHECK_EQ(st[R].rreport_for_us, 0);
            CHECK(!tern_svc_pending(&st[B].svc) && !tern_svc_pending(&st[R].svc));
            run(30000);
            CHECK_EQ(sent_total(B) + sent_total(R), 0);

            /* a format of the report nobody knows yet: heard, not shown */
            head.number = 10;
            r[0] = 2;
            inject(B, &head, r, 1);
            CHECK_EQ(st[B].rreports, 2);
            CHECK_EQ(st[B].heard[TERN_KIND_REPORT], 4);
            r[0] = 1;

            /* a station that does not know the kind takes this path: a kind
             * without a meaning, with a frame and with every flag that asks
             * for something. It hears the station and stays quiet. */
            {
                const int events = st[B].events, events_r = st[R].events;
                head.kind = 14;
                head.number = 11;
                inject(B, &head, r, 1);
                inject(R, &head, r, 1);
                CHECK_EQ(st[B].events, events + 1);
                CHECK_EQ(st[B].heard[14], 1);
                CHECK_EQ(st[R].events, events_r + 1);
                CHECK_EQ(st[B].rreports, 2);
                CHECK(!tern_svc_pending(&st[B].svc) && !tern_svc_pending(&st[R].svc));
                run(30000);
                CHECK_EQ(sent_total(B) + sent_total(R), 0);
                CHECK_EQ(st[B].messages + st[R].messages, 0);
            }
        }
    }
}

int main(void)
{
    test_held_by_repeater();
    test_data_link();
    test_present();
    test_notice();
    test_roaming_frames();
    test_presence();
    test_repeater_report();
    /* 1. direct, clean: one attempt, shown once */
    setup(0, 0);
    link2(A, B);
    CHECK(tern_svc_send(&st[A].svc, st[B].call, "Hello B", 0, now) >= 0);
    CHECK(tern_svc_send(&st[A].svc, st[B].call, "second", 0, now) < 0);   /* one at a time */
    run(350);
    CHECK_EQ(st[A].sent[TERN_KIND_MESSAGE], 1);     /* sent by hand: after the 300 ms, no back-off */
    run(5000);
    CHECK_EQ(st[B].messages, 1);
    CHECK(strcmp(st[B].text, "Hello B") == 0);
    CHECK(st[B].from == st[A].call);
    CHECK(st[B].via == 0);
    CHECK_EQ(st[A].out_final, 1);
    CHECK_EQ(st[A].out_state, TERN_SVC_DELIVERED);
    CHECK_EQ(st[A].out_attempt, 1);
    CHECK_EQ(st[A].sent[TERN_KIND_MESSAGE], 1);
    CHECK_EQ(st[B].sent[TERN_KIND_ACK], 1);
    CHECK(!tern_svc_pending(&st[A].svc) && !tern_svc_pending(&st[B].svc));
    /* §5.2: B's ack tells A how B heard it (the harness hears everything with quality 20) */
    CHECK_EQ(st[A].reported, 20);
    CHECK(st[A].out_frames > 0 && st[A].out_frames == st[A].out_blocks);

    /* 2. three frames lost: repeat request, only those are sent again */
    setup(0, 0);
    link2(A, B);
    drop[A][B] = 3;
    CHECK(tern_svc_send(&st[A].svc, st[B].call, long_text, 0, now) >= 0);
    run(10000);
    CHECK_EQ(st[B].messages, 1);
    CHECK(strcmp(st[B].text, long_text) == 0);
    CHECK_EQ(st[B].sent[TERN_KIND_REPEAT], 1);
    CHECK_EQ(st[B].sent[TERN_KIND_ACK], 1);
    CHECK_EQ(st[A].sent[TERN_KIND_MESSAGE], 2);
    CHECK_EQ(st[A].out_state, TERN_SVC_DELIVERED);
    CHECK_EQ(st[A].out_attempt, 2);
    CHECK(st[A].out_frames == 3 && st[A].out_blocks > 3);   /* the repeat: only the frames lost */

    /* 3. nobody there: three direct, three asking for a relay, then failed */
    setup(1, 0);
    CHECK(tern_svc_send(&st[A].svc, st[B].call, "anyone?", 0, now) >= 0);
    run(70000);
    CHECK_EQ(st[A].out_final, 1);
    CHECK_EQ(st[A].out_state, TERN_SVC_FAILED);
    CHECK_EQ(st[A].sent[TERN_KIND_MESSAGE], 6);
    CHECK_EQ(st[A].sent_relay_flag, 3);
    CHECK_EQ(st[B].messages, 0);

    /* 4. B hears A, A does not hear B; R hears both: B gets it at once,
     * R passes B's ack on from attempt 4 */
    setup(1, 0);
    hear[A][B] = 1;
    link2(A, R);
    link2(B, R);
    CHECK(tern_svc_send(&st[A].svc, st[B].call, "one way", 0, now) >= 0);
    run(40000);
    CHECK_EQ(st[B].messages, 1);                /* shown once, acknowledged every time */
    CHECK_EQ(st[A].out_state, TERN_SVC_DELIVERED);
    CHECK(st[A].out_via == st[R].call);
    CHECK_EQ(st[A].out_attempt, 4);
    CHECK_EQ(st[B].sent[TERN_KIND_ACK], 4);
    CHECK_EQ(st[R].sent[TERN_KIND_MESSAGE], 0); /* no copy needed */
    CHECK_EQ(st[R].sent[TERN_KIND_ACK], 1);

    /* 5. A and B out of reach, R in the middle: copy and ack through R */
    setup(1, 0);
    link2(A, R);
    link2(B, R);
    CHECK(tern_svc_send(&st[A].svc, st[B].call, long_text, 0, now) >= 0);
    run(40000);
    CHECK_EQ(st[B].messages, 1);
    CHECK(strcmp(st[B].text, long_text) == 0);
    CHECK(st[B].from == st[A].call);
    CHECK(st[B].via == st[R].call);
    CHECK_EQ(st[A].out_state, TERN_SVC_DELIVERED);
    CHECK(st[A].out_via == st[R].call);
    CHECK_EQ(st[A].out_attempt, 4);
    CHECK_EQ(st[R].sent[TERN_KIND_MESSAGE], 1);
    CHECK_EQ(st[R].sent[TERN_KIND_ACK], 1);
    CHECK_EQ(st[R].messages, 0);                /* not for R */

    /* 6. the same with relaying switched off: not delivered */
    setup(0, 0);
    link2(A, R);
    link2(B, R);
    CHECK(tern_svc_send(&st[A].svc, st[B].call, "no relay", 0, now) >= 0);
    run(70000);
    CHECK_EQ(st[A].out_state, TERN_SVC_FAILED);
    CHECK_EQ(st[B].messages, 0);
    CHECK_EQ(st[R].sent[TERN_KIND_MESSAGE], 0);

    /* 7. two relays that hear each other: one copy, shown once */
    setup(1, 1);
    link2(A, R);
    link2(A, Q);
    link2(B, R);
    link2(B, Q);
    link2(R, Q);
    CHECK(tern_svc_send(&st[A].svc, st[B].call, "two relays", 0, now) >= 0);
    run(40000);
    CHECK_EQ(st[B].messages, 1);
    CHECK_EQ(st[A].out_state, TERN_SVC_DELIVERED);
    CHECK_EQ(st[R].sent[TERN_KIND_MESSAGE] + st[Q].sent[TERN_KIND_MESSAGE], 1);
    CHECK_EQ(st[R].sent[TERN_KIND_ACK] + st[Q].sent[TERN_KIND_ACK], 1);

    /* 8. a frame of the relayed copy is lost: B asks R, not A */
    setup(1, 0);
    link2(A, R);
    link2(B, R);
    drop[R][B] = 2;
    CHECK(tern_svc_send(&st[A].svc, st[B].call, long_text, 0, now) >= 0);
    run(40000);
    CHECK_EQ(st[B].messages, 1);
    CHECK(strcmp(st[B].text, long_text) == 0);
    CHECK_EQ(st[B].sent[TERN_KIND_REPEAT], 1);
    CHECK_EQ(st[R].sent[TERN_KIND_MESSAGE], 2);
    CHECK_EQ(st[A].out_state, TERN_SVC_DELIVERED);

    /* 9. text to all with relay wanted: Q is out of A's reach and gets it
     * through R, once; nothing circulates */
    setup(1, 1);
    link2(A, B);
    link2(A, R);
    link2(R, Q);
    link2(R, B);
    CHECK(tern_svc_send(&st[A].svc, TERN_ADDR_ALL, "CQ chat", 1, now) >= 0);
    run(30000);
    CHECK_EQ(st[A].out_state, TERN_SVC_SENT);
    CHECK_EQ(st[B].messages, 1);
    CHECK_EQ(st[R].messages, 1);
    CHECK_EQ(st[Q].messages, 1);
    CHECK(st[Q].from == st[A].call && st[Q].via == st[R].call);
    CHECK_EQ(st[A].messages, 0);                /* not its own text back */
    CHECK_EQ(st[A].relayed, 1);                 /* but told that R passed it on */
    CHECK(st[A].relayed_via == st[R].call);
    CHECK_EQ(st[A].sent[TERN_KIND_TEXT], 2);    /* a text goes out twice */
    CHECK_EQ(st[A].out_final, 1);               /* "sent" is said once */
    CHECK_EQ(st[R].sent[TERN_KIND_TEXT], 1);    /* and is relayed once */
    CHECK_EQ(st[Q].sent[TERN_KIND_TEXT], 0);    /* no hop left */
    CHECK_EQ(st[B].sent[TERN_KIND_TEXT], 0);    /* relaying off */

    /* 10. who is there? every station in reach answers, one after another */
    setup(0, 0);
    link2(A, B);
    link2(A, R);
    link2(A, Q);
    link2(B, R);
    link2(B, Q);
    link2(R, Q);
    st[B].svc.battery = 80;
    CHECK(tern_svc_query(&st[A].svc, TERN_ADDR_ALL, now) >= 0);
    run(350);
    CHECK_EQ(st[A].sent[TERN_KIND_QUERY], 1);       /* asked by hand: no back-off */
    run(20000);
    CHECK_EQ(st[A].answers, 3);
    CHECK_EQ(st[B].sent[TERN_KIND_ANSWER], 1);
    CHECK_EQ(st[B].answers, 0);

    /* 10a. beacons (§9.4): the plain one of a station, and a repeater's with
     * its station information */
    setup(0, 0);
    link2(A, B);
    CHECK(tern_svc_beacon(&st[A].svc, now, 2000, NULL, 0) >= 0);
    run(1500);
    CHECK_EQ(st[A].sent[TERN_KIND_BEACON], 0);      /* not before its delay */
    run(5000);
    CHECK_EQ(st[A].sent[TERN_KIND_BEACON], 1);
    CHECK_EQ(st[B].beacons, 1);
    CHECK_EQ(st[B].infos, 0);
    {
        struct tern_info info = { .time = 1794445200u, .locator = "JO43XH",
                                  .modes = TERN_INFO_L12 | TERN_INFO_M17 | TERN_INFO_O12 | TERN_INFO_Q12 | TERN_INFO_P12,
                                  .heard = 3, .flags = TERN_INFO_MAIL };
        CHECK(tern_svc_beacon(&st[A].svc, now, 0, &info, TERN_FLAG_REPEATED) >= 0);
        run(5000);
        CHECK_EQ(st[A].sent[TERN_KIND_BEACON], 2);
        CHECK_EQ(st[B].infos, 1);
        CHECK(st[B].info_from == st[A].call);
        CHECK_EQ(st[B].info_head_flags & TERN_FLAG_REPEATED, TERN_FLAG_REPEATED);
        CHECK_EQ(st[B].info.time, 1794445200u);
        CHECK(strcmp(st[B].info.locator, "JO43XH") == 0);
        CHECK_EQ(st[B].info.modes, 0x57);
        CHECK_EQ(st[B].info.heard, 3);
        CHECK_EQ(st[B].info.flags, TERN_INFO_MAIL);
        CHECK_EQ(st[B].info.local_known, 0);    /* not told: the radio's own setting counts */
        /* the flags of a repeater: shift of the band, counts who is in reach */
        {
            uint8_t r[TERN_DATA_PAYLOAD];
            struct tern_info in = info, out;
            in.flags = TERN_INFO_MAIL | TERN_INFO_SHIFT | TERN_INFO_PRESENCE;
            tern_info_pack(&in, r);
            CHECK_EQ(r[13], 0x0D);
            CHECK(tern_info_parse(r, &out) == 1);
            CHECK_EQ(out.flags, 0x0D);
        }
        /* presence at a repeater: a plain beacon addressed to it goes out by its delay */
        CHECK(tern_svc_beacon_to(&st[B].svc, st[A].call, now, 2000) >= 0);
        run(1500);
        CHECK_EQ(st[B].sent[TERN_KIND_BEACON], 0);
        run(5000);
        CHECK_EQ(st[B].sent[TERN_KIND_BEACON], 1);
        /* the local time of the sender (byte 14): UTC+1:00, UTC-3:30, UTC, the ends */
        {
            static const int q[] = { 4, -14, 0, -48, 56 };
            for (unsigned i = 0; i < sizeof(q) / sizeof(q[0]); i++) {
                uint8_t r[TERN_DATA_PAYLOAD];
                struct tern_info in = info, out;
                in.local_known = 1;
                in.local_quarters = (int8_t)q[i];
                tern_info_pack(&in, r);
                CHECK_EQ(r[14], 0x80 | (q[i] + 48));
                CHECK(tern_info_parse(r, &out) == 1);
                CHECK_EQ(out.local_known, 1);
                CHECK_EQ(out.local_quarters, q[i]);
                CHECK_EQ(out.time, info.time);
            }
            /* out of range is not sent, and a value nobody defined is not read */
            uint8_t r[TERN_DATA_PAYLOAD];
            struct tern_info in = info, out;
            in.local_known = 1;
            in.local_quarters = 60;
            tern_info_pack(&in, r);
            CHECK_EQ(r[14], 0);
            r[14] = 0x80 | 110;
            CHECK(tern_info_parse(r, &out) == 1);
            CHECK_EQ(out.local_known, 0);
        }
        /* a repeater that holds messages names for whom in a second frame */
        {
            const int before = st[B].infos;
            struct tern_mail mail = { .call = { tern_call_encode("DL9XYZ"), st[B].call }, .total = 5 };
            CHECK(tern_svc_beacon_mail(&st[A].svc, now, 0, &info, &mail, TERN_FLAG_REPEATED) >= 0);
            run(5000);
            CHECK_EQ(st[B].infos, before + 1);
            CHECK_EQ(st[B].info_known, 1);
            CHECK_EQ(st[B].mail_known, 1);
            CHECK(st[B].mail.call[0] == tern_call_encode("DL9XYZ"));
            CHECK(st[B].mail.call[1] == st[B].call);
            CHECK_EQ(st[B].mail.total, 5);
            CHECK_EQ(st[B].info.time, 1794445200u);
            /* without the list the frame before stays what it was */
            CHECK(tern_svc_beacon(&st[A].svc, now, 0, &info, TERN_FLAG_REPEATED) >= 0);
            run(5000);
            CHECK_EQ(st[B].mail_known, 0);
            /* pack and parse, and an unknown format */
            uint8_t r[TERN_DATA_PAYLOAD];
            struct tern_mail one = { .call = { st[A].call, 0 }, .total = 1 }, out;
            tern_mail_pack(&one, r);
            CHECK_EQ(r[0], 2);
            CHECK(tern_mail_parse(r, &out) == 1 && out.call[0] == st[A].call && out.call[1] == 0
                  && out.total == 1);
            r[0] = 7;
            CHECK(tern_mail_parse(r, &out) == 0);
        }
        /* an unknown locator stays empty, an unknown format is no information */
        uint8_t raw[TERN_DATA_PAYLOAD];
        struct tern_info none = { 0 }, back;
        tern_info_pack(&none, raw);
        CHECK(tern_info_parse(raw, &back) && back.locator[0] == '\0' && back.time == 0);
        raw[0] = 9;
        CHECK(!tern_info_parse(raw, &back));
    }

    /* 11. the channel never becomes free: dropped after 30 s */
    setup(0, 0);
    link2(A, B);
    jam = 1;
    CHECK(tern_svc_send(&st[A].svc, st[B].call, "busy", 0, now) >= 0);
    run(35000);
    CHECK_EQ(st[A].out_final, 1);
    CHECK_EQ(st[A].out_state, TERN_SVC_BUSY);
    CHECK_EQ(st[A].sent[TERN_KIND_MESSAGE], 0);

    /* 12. the longest text goes through whole */
    setup(0, 0);
    link2(A, B);
    static char big[TERN_SVC_TEXT_MAX + 1];
    for (int i = 0; i < TERN_SVC_TEXT_MAX; i++)
        big[i] = (char)('a' + i % 26);
    drop[A][B] = 5;
    CHECK(tern_svc_send(&st[A].svc, st[B].call, big, 0, now) >= 0);
    run(20000);
    CHECK_EQ(st[B].messages, 1);
    CHECK(strcmp(st[B].text, big) == 0);
    CHECK_EQ(st[A].out_state, TERN_SVC_DELIVERED);

    /* 13. the head frames of a message are lost, the END frame gets through:
     * the blocks kept may be of another transmission that overlapped it, so
     * a message to B with an ack wanted is not made of them; B asks for all
     * blocks once, and the message arrives whole and right */
    setup(0, 0);
    link2(A, B);
    headless[A][B] = 1;
    CHECK(tern_svc_send(&st[A].svc, st[B].call, long_text, 0, now) >= 0);
    run(8000);
    CHECK_EQ(st[B].messages, 1);
    CHECK(strcmp(st[B].text, long_text) == 0);
    CHECK_EQ(st[B].sent[TERN_KIND_REPEAT], 1);
    CHECK_EQ(st[A].sent[TERN_KIND_MESSAGE], 2);
    CHECK_EQ(st[A].out_state, TERN_SVC_DELIVERED);

    /* 14. a text to all: B does not hear the first copy, the second arrives */
    setup(0, 0);
    link2(A, B);
    link2(A, R);
    miss[A][B] = 1;
    CHECK(tern_svc_send(&st[A].svc, TERN_ADDR_ALL, "chat, said twice", 0, now) >= 0);
    run(10000);
    CHECK_EQ(st[A].sent[TERN_KIND_TEXT], 2);
    CHECK_EQ(st[B].messages, 1);
    CHECK(strcmp(st[B].text, "chat, said twice") == 0);
    CHECK_EQ(st[R].messages, 1);                /* heard both, shown once */
    CHECK(!tern_svc_pending(&st[A].svc));

    /* 15. a text whose head frames are lost both times still arrives */
    setup(0, 0);
    link2(A, B);
    headless[A][B] = 2;
    CHECK(tern_svc_send(&st[A].svc, TERN_ADDR_ALL, long_text, 0, now) >= 0);
    run(10000);
    CHECK_EQ(st[B].messages, 1);
    CHECK(strcmp(st[B].text, long_text) == 0);

    /* 16. blocks without owner do not disturb a message that waits for its repeat */
    setup(0, 0);
    link2(A, B);
    link2(R, B);
    drop[A][B] = 2;
    headless[R][B] = 1;
    CHECK(tern_svc_send(&st[A].svc, st[B].call, long_text, 0, now) >= 0);
    CHECK(tern_svc_send(&st[R].svc, TERN_ADDR_ALL, "in between", 0, now + 0) >= 0);
    run(15000);
    CHECK(st[B].messages >= 1);
    CHECK_EQ(st[A].out_state, TERN_SVC_DELIVERED);

    return CHECK_DONE();
}
