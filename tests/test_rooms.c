/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

/* Rooms (SPEC §9.6) between simulated stations: two hosts and three
 * radios. As in test_service.c a table tells who hears whom, transmissions
 * take their time on the air, a station that transmits is deaf and two
 * transmissions heard at once destroy each other. */
#include <stdlib.h>
#include <string.h>
#include "check.h"
#include "tern/frame.h"
#include "tern/rooms.h"

#define N 5
enum { H = 0, A = 1, B = 2, C = 3, G = 4 };
static const char *names[N] = { "DB0HHH", "DO1AAA", "DO1BBB", "DO1CCC", "DO1GGG-13" };
#define SHOWN 64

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
    uint16_t group[SHOWN];
    uint32_t time[SHOWN];
    int taken;                  /* host: texts taken into a room */
    int asked;                  /* host: requests for texts, and the numbers of the last one */
    uint16_t asked_first, asked_last;
    int out_final;
    enum tern_svc_state out_state;
    /* on the air */
    int sent[16];
    uint32_t started[16], ended[16];    /* when the last transmission of a kind began and ended */
    int active;
    uint32_t end;
    struct tern_svc_tx tx;
    uint8_t payload[TERN_SVC_BLOCKS_MAX][TERN_DATA_PAYLOAD_MAX];
    uint8_t block[TERN_SVC_BLOCKS_MAX];
    int spoiled[N];
};

static struct station st[N];
static int hear[N][N];
static int miss[N][N];          /* transmissions of a that b does not hear at all */
static int miss_kind[N][N];     /* ... only of this kind, 0 any */
static uint32_t now;

static void on_ev(void *user, const struct tern_svc_ev *ev)
{
    struct station *s = user;
    if (ev->type == TERN_SVC_EV_OUT && ev->state >= TERN_SVC_SENT
        && ev->kind == TERN_KIND_ROOM_TEXT) {
        s->out_final++;
        s->out_state = ev->state;
    }
    if (s->hosts && ev->type == TERN_SVC_EV_ROOM_REQUEST && ev->for_us && ev->room_seq != 0) {
        s->asked++;
        s->asked_first = ev->room_seq;
        s->asked_last = ev->room_last;
    }
    if (s->hosts && tern_host_event(&s->host, ev, now, 1700000000u + now / 1000u))
        s->taken++;
    if (tern_guest_event(&s->guest, ev, now) && s->shown < SHOWN) {
        strcpy(s->text[s->shown], ev->text);
        s->writer[s->shown] = ev->writer;
        s->group[s->shown] = ev->group;
        s->time[s->shown] = ev->time;
        s->shown++;
    }
}

static void setup(void)
{
    memset(st, 0, sizeof(st));
    memset(hear, 0, sizeof(hear));
    memset(miss, 0, sizeof(miss));
    memset(miss_kind, 0, sizeof(miss_kind));
    now = 1000;
    for (int i = 0; i < N; i++) {
        struct tern_svc_cfg cfg = { 0 };
        st[i].call = tern_call_encode(names[i]);
        cfg.call = st[i].call;
        cfg.answer = 1;
        tern_host_init(&st[i].host, 1000u + (uint32_t)i);
        if (i == H || i == G) {
            st[i].hosts = 1;
            tern_host_add(&st[i].host, "de");
            if (i == H)
                tern_host_add(&st[i].host, "Hamburg");
            tern_host_groups(&st[i].host, cfg.rooms);
        }
        tern_svc_init(&st[i].svc, &cfg, 99u + (uint32_t)i * 7654321u);
        tern_guest_init(&st[i].guest, st[i].call, 5u + (uint32_t)i);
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
        if (miss[a][b] > 0 && (miss_kind[a][b] == 0 || miss_kind[a][b] == t->tx.head.kind)) {
            miss[a][b]--;
            continue;
        }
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
                st[a].ended[st[a].tx.head.kind & 15] = now;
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
            t->started[tx.head.kind & 15] = now;
            if (getenv("TRACE"))
                fprintf(stderr, "%7u %s kind %u n %u frames %u\n", (unsigned)now, names[a],
                        tx.head.kind, tx.head.number, tx.frames);
        }
    }
}

/* The host's beacon, with the next room in turn */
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

static const struct tern_guest_room *room_at(int a, int host, const char *name)
{
    for (unsigned i = 0; i < TERN_GUEST_ROOMS; i++) {
        const struct tern_guest_room *r = &st[a].guest.room[i];
        if (r->used && r->host == st[host].call && r->group == tern_room_group(name))
            return r;
    }
    return NULL;
}

static int write_room(int a, int host, const char *name, const char *text)
{
    return tern_svc_room_text(&st[a].svc, st[host].call, tern_room_group(name), text, now);
}

static void test_names(void)
{
    CHECK_EQ(tern_room_group("de"), 59106);
    CHECK_EQ(tern_room_group("hamburg"), 1631);
    CHECK_EQ(tern_room_group("Hamburg"), 1631);
    CHECK_EQ(tern_room_group("ccchh"), 35098);
    CHECK_EQ(tern_room_group(""), 0);
    CHECK_EQ(tern_room_group("with blank"), 0);
    CHECK_EQ(tern_room_group("thirteen-char"), 0);
    CHECK(tern_room_group("twelve-chars") != 0);

    struct tern_room_info in = { .place = 3, .count = 16, .last = 0xBEEF, .run = 0x5A,
                                 .name = "twelve-chars" };
    struct tern_room_info out;
    uint8_t frame[TERN_DATA_PAYLOAD];
    tern_room_pack(&in, frame);
    CHECK_EQ(frame[0], 3);
    CHECK(tern_room_parse(frame, &out));
    CHECK_EQ(out.place, 3);
    CHECK_EQ(out.count, 16);
    CHECK_EQ(out.last, 0xBEEF);
    CHECK_EQ(out.run, 0x5A);
    CHECK(strcmp(out.name, "twelve-chars") == 0);
    frame[0] = 2;
    CHECK(!tern_room_parse(frame, &out));
}

/* A text goes to the host, is acknowledged and handed out; the room is the
 * same for everybody */
static void test_write(void)
{
    setup();
    link2(H, A); link2(H, B); link2(A, B);
    beacon(H);
    beacon(H);
    /* both rooms are known, by name */
    CHECK(room_at(A, H, "de") != NULL);
    CHECK(room_at(A, H, "hamburg") != NULL);
    CHECK(room_at(B, H, "de") != NULL && strcmp(room_at(B, H, "de")->name, "de") == 0);
    CHECK(tern_guest_host(&st[A].guest, tern_room_group("de"), now) == room_at(A, H, "de"));

    CHECK(write_room(A, H, "de", "Moin in die Runde") >= 0);
    run(8000);
    CHECK_EQ(st[A].out_final, 1);
    CHECK_EQ(st[A].out_state, TERN_SVC_DELIVERED);
    CHECK_EQ(st[H].taken, 1);
    CHECK_EQ(st[H].sent[TERN_KIND_ACK], 1);
    CHECK_EQ(st[H].sent[TERN_KIND_ROOM_COPY], 1);
    /* B reads it, with who wrote it and when; A wrote it and is not shown it again */
    CHECK_EQ(st[B].shown, 1);
    CHECK(strcmp(st[B].text[0], "Moin in die Runde") == 0);
    CHECK(st[B].writer[0] == st[A].call);
    CHECK_EQ(st[B].group[0], tern_room_group("de"));
    CHECK(st[B].time[0] > 1700000000u);
    CHECK_EQ(st[A].shown, 0);
    CHECK_EQ(room_at(A, H, "de")->base, 1);
    CHECK_EQ(room_at(B, H, "de")->base, 1);

    /* the host's own operator writes: no ack needed, it is in the room */
    CHECK_EQ(tern_host_post(&st[H].host, 1, st[H].call, 7, 0, "Hier das Relais"), 1);
    run(5000);
    CHECK_EQ(st[A].shown, 1);
    CHECK_EQ(st[B].shown, 2);
    CHECK_EQ(st[B].group[1], tern_room_group("hamburg"));
    CHECK(st[B].writer[1] == st[H].call);

    /* a long text, all 160 characters */
    char longest[TERN_ROOM_TEXT_MAX + 1];
    memset(longest, 'x', TERN_ROOM_TEXT_MAX);
    longest[TERN_ROOM_TEXT_MAX] = 0;
    CHECK(write_room(B, H, "de", longest) >= 0);
    run(12000);
    CHECK_EQ(st[B].out_state, TERN_SVC_DELIVERED);
    CHECK_EQ(st[A].shown, 2);
    CHECK(strcmp(st[A].text[1], longest) == 0);
}

/* The ack is lost: the text comes again and is in the room once */
static void test_lost_ack(void)
{
    setup();
    link2(H, A); link2(H, B);               /* A and B do not hear each other */
    beacon(H);
    miss[H][A] = 1;
    miss_kind[H][A] = TERN_KIND_ACK;
    CHECK(write_room(A, H, "de", "einmal") >= 0);
    run(15000);
    CHECK_EQ(st[A].out_state, TERN_SVC_DELIVERED);
    CHECK_EQ(st[A].sent[TERN_KIND_ROOM_TEXT], 2);
    CHECK_EQ(st[H].sent[TERN_KIND_ACK], 2);
    CHECK_EQ(st[H].taken, 1);
    CHECK_EQ(st[H].sent[TERN_KIND_ROOM_COPY], 1);
    CHECK_EQ(st[B].shown, 1);
}

/* Nobody hosts the room there: no ack, the writer learns it */
static void test_no_room(void)
{
    setup();
    link2(H, A); link2(G, A);
    CHECK(write_room(A, G, "hamburg", "wer da?") >= 0);     /* G has only "de" */
    run(20000);
    CHECK_EQ(st[A].out_final, 1);
    CHECK_EQ(st[A].out_state, TERN_SVC_FAILED);
    CHECK_EQ(st[G].taken, 0);
    CHECK_EQ(st[G].sent[TERN_KIND_ACK], 0);
    CHECK_EQ(st[H].taken, 0);               /* H has the room but was not asked */
}

/* A copy is lost: the radio sees the gap with the next text and asks */
static void test_gap(void)
{
    setup();
    link2(H, A); link2(H, B); link2(H, C);
    beacon(H); beacon(H);
    tern_guest_follow(&st[B].guest, tern_room_group("de"), 1, now);
    tern_guest_follow(&st[C].guest, tern_room_group("de"), 1, now);
    CHECK(write_room(A, H, "de", "eins") >= 0);
    run(6000);
    miss[H][B] = miss[H][C] = 1;            /* both lose the second text */
    miss_kind[H][B] = miss_kind[H][C] = TERN_KIND_ROOM_COPY;
    CHECK(write_room(A, H, "de", "zwei") >= 0);
    run(6000);
    CHECK_EQ(st[B].shown, 1);
    CHECK(write_room(A, H, "de", "drei") >= 0);
    run(40000);
    /* both have all three; the second came last */
    CHECK_EQ(st[B].shown, 3);
    CHECK_EQ(st[C].shown, 3);
    CHECK(strcmp(st[B].text[1], "drei") == 0);
    CHECK(strcmp(st[B].text[2], "zwei") == 0);
    CHECK_EQ(room_at(B, H, "de")->base, 3);
    CHECK_EQ(room_at(B, H, "de")->ask_due, 0);
    /* B and C do not hear each other and both asked at most once; the host
     * sent the text once more, not once for each */
    CHECK(st[B].sent[TERN_KIND_ROOM_REQUEST] + st[C].sent[TERN_KIND_ROOM_REQUEST] >= 1);
    CHECK(st[B].sent[TERN_KIND_ROOM_REQUEST] <= 1 && st[C].sent[TERN_KIND_ROOM_REQUEST] <= 1);
    CHECK_EQ(st[H].sent[TERN_KIND_ROOM_COPY], 4);
    /* nobody reads the room at A's: A wrote the texts and asks for nothing */
    CHECK_EQ(st[A].sent[TERN_KIND_ROOM_REQUEST], 0);
}

/* The numbers of a room pass 65535 and go on with 1; there is no text 0
 * (SPEC §9.6). A radio that has every text asks for nothing, and one that
 * missed the text 65535 asks for that one, never for a text 0. */
static void test_wrap(void)
{
    setup();
    link2(H, A); link2(H, B); link2(H, C);
    st[H].host.room[0].last = 65533;        /* the room "de" has come this far */
    beacon(H); beacon(H);
    tern_guest_follow(&st[B].guest, tern_room_group("de"), 1, now);
    tern_guest_follow(&st[C].guest, tern_room_group("de"), 1, now);
    run(150000);                            /* the texts before are gone: both give them up */
    const int asked_before = st[H].asked;
    const int b_before = st[B].sent[TERN_KIND_ROOM_REQUEST], c_before = st[C].sent[TERN_KIND_ROOM_REQUEST];
    CHECK(write_room(A, H, "de", "a") >= 0);            /* 65534 */
    run(6000);
    miss[H][C] = 1;                                     /* C loses the text 65535 */
    miss_kind[H][C] = TERN_KIND_ROOM_COPY;
    CHECK(write_room(A, H, "de", "b") >= 0);            /* 65535 */
    run(6000);
    CHECK(write_room(A, H, "de", "c") >= 0);            /* 1 */
    run(6000);
    CHECK(write_room(A, H, "de", "d") >= 0);            /* 2 */
    run(60000);
    CHECK_EQ(st[H].host.room[0].last, 2);
    /* B heard them all: nothing to ask for */
    CHECK_EQ(st[B].shown, 4);
    CHECK_EQ(st[B].sent[TERN_KIND_ROOM_REQUEST], b_before);
    CHECK_EQ(room_at(B, H, "de")->base, 2);
    /* C asked once, for the text 65535 alone */
    CHECK_EQ(st[C].shown, 4);
    CHECK_EQ(st[C].sent[TERN_KIND_ROOM_REQUEST], c_before + 1);
    CHECK_EQ(st[H].asked, asked_before + 1);
    CHECK_EQ(st[H].asked_first, 65535);
    CHECK_EQ(st[H].asked_last, 65535);
    CHECK_EQ(room_at(C, H, "de")->base, 2);
    CHECK_EQ(room_at(C, H, "de")->ask_due, 0);
}

/* The copy a host hands out is not sent by hand: it takes the back-off of
 * the channel access (SPEC §8.4), so that two hosts of a room that took
 * the same text do not send their copies at the same instant. */
static void test_copy_backoff(void)
{
    setup();
    link2(H, A); link2(H, B);
    beacon(H); beacon(H);
    uint32_t least = 0xFFFFFFFFu, most = 0;
    for (int i = 0; i < 8; i++) {
        char text[4] = { 'k', (char)('0' + i), 0 };
        CHECK(write_room(A, H, "de", text) >= 0);
        run(6000);
        const uint32_t gap = st[H].started[TERN_KIND_ROOM_COPY] - st[H].ended[TERN_KIND_ACK];
        CHECK(gap >= TERN_T_FREE);
        if (gap < least) least = gap;
        if (gap > most) most = gap;
    }
    CHECK_EQ(st[H].sent[TERN_KIND_ROOM_COPY], 8);
    /* the wait differs from copy to copy by whole slots: a back-off is drawn */
    CHECK(most - least >= 2 * TERN_T_SLOT);
    CHECK(most <= TERN_T_FREE + (TERN_BACKOFF_SLOTS - 1) * TERN_T_SLOT + 20);
}

/* A radio comes into reach: it gets the last five texts, not the whole past */
static void test_newcomer(void)
{
    setup();
    link2(H, A);
    beacon(H); beacon(H);
    char text[8];
    for (int i = 1; i <= 8; i++) {
        text[0] = 'n';
        text[1] = (char)('0' + i);
        text[2] = 0;
        CHECK(write_room(A, H, "de", text) >= 0);
        run(6000);
    }
    CHECK_EQ(st[H].taken, 8);
    link2(H, C);
    tern_guest_follow(&st[C].guest, tern_room_group("de"), 1, now);     /* not known yet: nothing */
    beacon(H); beacon(H);
    CHECK(room_at(C, H, "de") != NULL);
    tern_guest_follow(&st[C].guest, tern_room_group("de"), 1, now);
    run(40000);
    CHECK_EQ(st[C].shown, TERN_ROOM_NEWCOMER);
    CHECK(strcmp(st[C].text[0], "n4") == 0);
    CHECK(strcmp(st[C].text[4], "n8") == 0);
    CHECK_EQ(st[C].sent[TERN_KIND_ROOM_REQUEST], 1);
    CHECK_EQ(room_at(C, H, "de")->base, 8);

    /* a room nobody reads is not asked for */
    CHECK_EQ(tern_host_post(&st[H].host, 1, st[H].call, 1, 0, "still"), 1);
    miss[H][C] = 1;
    miss_kind[H][C] = TERN_KIND_ROOM_COPY;
    run(5000);
    beacon(H); beacon(H);
    run(30000);
    CHECK_EQ(st[C].sent[TERN_KIND_ROOM_REQUEST], 1);
    CHECK_EQ(st[C].shown, TERN_ROOM_NEWCOMER);
}

/* The host no longer keeps what is asked for: the radio gives up after
 * three requests and the room goes on */
static void test_gone(void)
{
    setup();
    link2(H, C);
    beacon(H); beacon(H);
    tern_guest_follow(&st[C].guest, tern_room_group("de"), 1, now);
    /* C believes the room is at text 40; the host has nothing */
    st[C].guest.room[0].last = st[C].guest.room[0].group == tern_room_group("de") ? 40 : 0;
    st[C].guest.room[1].last = st[C].guest.room[1].group == tern_room_group("de") ? 40 : 0;
    tern_guest_follow(&st[C].guest, tern_room_group("de"), 1, now);
    run(120000);
    CHECK_EQ(st[C].sent[TERN_KIND_ROOM_REQUEST], TERN_ROOM_ASKS);
    CHECK_EQ(st[H].sent[TERN_KIND_ROOM_COPY], 0);
    CHECK_EQ(room_at(C, H, "de")->ask_due, 0);
    beacon(H); beacon(H);
    CHECK_EQ(room_at(C, H, "de")->last, 0);
    CHECK_EQ(tern_host_post(&st[H].host, 0, st[H].call, 2, 0, "neu"), 1);
    run(5000);
    CHECK_EQ(st[C].shown, 1);
}

/* The host is started again and counts anew: a radio that was at a higher
 * number takes the new texts at once, before any beacon, by the run */
static void test_restart(void)
{
    setup();
    link2(H, A); link2(H, C);
    beacon(H); beacon(H);
    tern_guest_follow(&st[C].guest, tern_room_group("de"), 1, now);
    for (int i = 0; i < 3; i++) {
        CHECK(write_room(A, H, "de", "vor dem Neustart") >= 0);
        run(6000);
    }
    CHECK_EQ(st[C].shown, 3);
    CHECK_EQ(room_at(C, H, "de")->base, 3);
    const uint8_t before = st[H].host.run;
    tern_host_init(&st[H].host, 4711);
    tern_host_add(&st[H].host, "de");
    tern_host_add(&st[H].host, "hamburg");
    CHECK(st[H].host.run != before);
    CHECK(write_room(A, H, "de", "nach dem Neustart") >= 0);
    run(6000);
    CHECK_EQ(st[C].shown, 4);
    CHECK(strcmp(st[C].text[3], "nach dem Neustart") == 0);
    CHECK_EQ(room_at(C, H, "de")->base, 1);
    CHECK_EQ(room_at(C, H, "de")->ask_due, 0);
    /* a request with the old run is not answered */
    CHECK(tern_svc_room_request(&st[C].svc, st[H].call, tern_room_group("de"), before, 1, 3, now, 0) >= 0);
    run(5000);
    CHECK_EQ(st[H].sent[TERN_KIND_ROOM_COPY], 4);
    CHECK_EQ(st[C].sent[TERN_KIND_ROOM_REQUEST], 1);
}

/* A beacon names two rooms at once; "who is here?" is answered by a notice */
static void test_list_and_who(void)
{
    setup();
    link2(H, A); link2(H, B);
    struct tern_info info;
    struct tern_room_info rooms[2];
    unsigned taken = 0;
    memset(&info, 0, sizeof(info));
    info.flags = TERN_INFO_ROOMS;
    CHECK(tern_host_beacon_room(&st[H].host, &rooms[0]));
    CHECK(tern_host_beacon_room(&st[H].host, &rooms[1]));
    CHECK(tern_svc_beacon_list(&st[H].svc, now, 0, &info, NULL, rooms, 2, &taken, 0) >= 0);
    CHECK_EQ(taken, 2);
    run(3000);
    /* one beacon, both rooms known */
    CHECK(room_at(A, H, "de") != NULL);
    CHECK(room_at(A, H, "hamburg") != NULL);
    CHECK(room_at(B, H, "hamburg") != NULL && strcmp(room_at(B, H, "hamburg")->name, "hamburg") == 0);
    /* with a mail frame there is room for one */
    struct tern_mail mail;
    memset(&mail, 0, sizeof(mail));
    CHECK(tern_svc_beacon_list(&st[H].svc, now, 0, &info, &mail, rooms, 2, &taken, 0) >= 0);
    CHECK_EQ(taken, 1);
    run(3000);

    /* nobody wrote yet */
    CHECK(tern_guest_who(&st[B].guest, &st[B].svc, tern_room_group("de"), now) >= 0);
    run(5000);
    CHECK_EQ(st[B].shown, 1);
    CHECK(strcmp(st[B].text[0], "Here: DO1BBB") == 0);     /* who asks is there */
    CHECK(st[B].writer[0] == st[H].call);
    CHECK_EQ(st[A].shown, 1);                               /* the notice goes to the room */
    CHECK_EQ(room_at(B, H, "de")->base, 0);                 /* and has no number */
    CHECK(write_room(A, H, "de", "bin da") >= 0);
    run(6000);
    CHECK_EQ(room_at(B, H, "de")->base, 1);
    CHECK(tern_guest_who(&st[B].guest, &st[B].svc, tern_room_group("de"), now) >= 0);
    run(5000);
    CHECK_EQ(st[B].shown, 3);
    CHECK(strstr(st[B].text[2], "DO1AAA") != NULL && strstr(st[B].text[2], "DO1BBB") != NULL);
    CHECK_EQ(room_at(B, H, "de")->base, 1);
    CHECK_EQ(room_at(B, H, "de")->ask_due, 0);
    /* a room without a host in reach cannot be asked */
    CHECK(tern_guest_who(&st[C].guest, &st[C].svc, tern_room_group("de"), now) < 0);
    /* who was there is forgotten after half an hour */
    char text[64];
    tern_host_who(&st[H].host, 0, now + TERN_T_ROOM_HERE + 60000, text, sizeof(text));
    CHECK(strcmp(text, "Nobody wrote here lately") == 0);
}

/* Two hosts offer the same room and pass the texts to each other: a radio
 * that hears both reads each text once */
static void test_two_hosts(void)
{
    setup();
    link2(H, A); link2(G, B); link2(H, C); link2(G, C);
    beacon(H); beacon(H); beacon(G);
    CHECK(room_at(C, H, "de") != NULL && room_at(C, G, "de") != NULL);
    CHECK(write_room(A, H, "de", "ueber zwei Hosts") >= 0);
    run(6000);
    CHECK_EQ(st[C].shown, 1);
    /* the backbone: what H took goes to G, with writer and number as they were */
    const struct tern_host_text *t = tern_host_text(&st[H].host, 0, 1);
    CHECK(t != NULL);
    if (t != NULL)
        CHECK_EQ(tern_host_post(&st[G].host, 0, t->writer, t->writer_number, t->time, t->text), 1);
    run(6000);
    CHECK_EQ(st[B].shown, 1);
    CHECK(st[B].writer[0] == st[A].call);
    CHECK_EQ(st[C].shown, 1);
    CHECK_EQ(st[G].sent[TERN_KIND_ROOM_COPY], 1);
}

/* Radio a is switched off and on: of its rooms it has what it kept */
static void off_and_on(int a)
{
    struct tern_guest_kept kept[TERN_GUEST_ROOMS];
    const struct tern_svc_cfg cfg = st[a].svc.cfg;
    unsigned n = 0;
    for (unsigned i = 0; i < TERN_GUEST_ROOMS; i++)
        n += (unsigned)tern_guest_keep(&st[a].guest, i, &kept[n]);
    tern_svc_init(&st[a].svc, &cfg, 31u + (uint32_t)a);
    tern_guest_init(&st[a].guest, st[a].call, 17u + (uint32_t)a);
    for (unsigned i = 0; i < n; i++)
        CHECK(tern_guest_restore(&st[a].guest, &kept[i], now));
}

static void write_numbered(int a, int host, const char *name, char letter, int from, int to)
{
    char text[8];
    for (int i = from; i <= to; i++) {
        snprintf(text, sizeof(text), "%c%d", letter, i);
        CHECK(write_room(a, host, name, text) >= 0);
        run(6000);
    }
}

/* A radio that knew a room is switched off and on: it asks for the texts
 * that came meanwhile, not for those it read before */
static void test_kept(void)
{
    const uint16_t de = tern_room_group("de");
    setup();
    link2(H, A); link2(H, C);
    beacon(H); beacon(H);
    tern_guest_follow(&st[C].guest, de, 1, now);
    write_numbered(A, H, "de", 'k', 1, 3);
    CHECK_EQ(st[C].shown, 3);

    off_and_on(C);
    /* the room is back, its host is not: no writing, no asking */
    CHECK(room_at(C, H, "de") != NULL);
    CHECK_EQ(room_at(C, H, "de")->base, 3);
    CHECK(!tern_guest_alive(room_at(C, H, "de"), now));
    CHECK(tern_guest_host(&st[C].guest, de, now) == NULL);
    CHECK(tern_guest_who(&st[C].guest, &st[C].svc, de, now) < 0);
    tern_guest_follow(&st[C].guest, de, 1, now);
    run(20000);
    CHECK_EQ(st[C].sent[TERN_KIND_ROOM_REQUEST], 0);
    /* the beacon names the number the radio is at: nothing is missing */
    beacon(H); beacon(H);
    CHECK(tern_guest_host(&st[C].guest, de, now) == room_at(C, H, "de"));
    CHECK(strcmp(room_at(C, H, "de")->name, "de") == 0);
    run(30000);
    CHECK_EQ(st[C].sent[TERN_KIND_ROOM_REQUEST], 0);
    CHECK_EQ(st[H].asked, 0);
    CHECK_EQ(st[C].shown, 3);
    CHECK_EQ(st[H].sent[TERN_KIND_ROOM_COPY], 3);

    /* two texts come while it is off */
    hear[H][C] = hear[C][H] = 0;
    write_numbered(A, H, "de", 'k', 4, 5);
    off_and_on(C);
    link2(H, C);
    beacon(H); beacon(H);
    CHECK_EQ(room_at(C, H, "de")->last, 5);
    CHECK_EQ(room_at(C, H, "de")->base, 3);
    /* the operator has not opened the room yet: nothing is asked */
    run(20000);
    CHECK_EQ(st[C].sent[TERN_KIND_ROOM_REQUEST], 0);
    /* he does: exactly the two new ones are asked for */
    tern_guest_follow(&st[C].guest, de, 1, now);
    run(40000);
    CHECK_EQ(st[C].sent[TERN_KIND_ROOM_REQUEST], 1);
    CHECK_EQ(st[H].asked, 1);
    CHECK_EQ(st[H].asked_first, 4);
    CHECK_EQ(st[H].asked_last, 5);
    CHECK_EQ(st[C].shown, 5);
    CHECK(strcmp(st[C].text[3], "k4") == 0);
    CHECK(strcmp(st[C].text[4], "k5") == 0);
    CHECK_EQ(room_at(C, H, "de")->base, 5);
    CHECK_EQ(st[H].sent[TERN_KIND_ROOM_COPY], 7);

    /* off and on once more; a newcomer has the host send the old texts
     * again: the radio that kept them shows none a second time */
    off_and_on(C);
    link2(H, B);
    beacon(H); beacon(H);
    tern_guest_follow(&st[B].guest, de, 1, now);
    run(40000);
    CHECK_EQ(st[B].shown, TERN_ROOM_NEWCOMER);
    CHECK_EQ(st[H].asked_first, 1);
    CHECK_EQ(st[H].sent[TERN_KIND_ROOM_COPY], 12);
    CHECK_EQ(st[C].shown, 5);
    CHECK_EQ(st[C].sent[TERN_KIND_ROOM_REQUEST], 1);
    /* the same for a single copy, right after switching on */
    off_and_on(C);
    struct tern_svc_ev ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = TERN_SVC_EV_ROOM_COPY;
    ev.from = st[H].call;
    ev.group = de;
    ev.room_run = st[H].host.run;
    ev.room_seq = 2;
    ev.writer = st[A].call;
    ev.writer_number = 200;
    ev.text = "k2";
    CHECK_EQ(tern_guest_event(&st[C].guest, &ev, now), 0);
    CHECK(tern_guest_alive(room_at(C, H, "de"), now));     /* but it is a sign of the host */
    CHECK_EQ(room_at(C, H, "de")->base, 5);
    ev.room_seq = 6;
    ev.text = "k6";
    CHECK_EQ(tern_guest_event(&st[C].guest, &ev, now), 1);
    CHECK_EQ(room_at(C, H, "de")->base, 6);
}

/* The host was started again while the radio was off and counts anew:
 * what the radio kept is of another run, and it starts as a newcomer */
static void test_kept_other_run(void)
{
    const uint16_t de = tern_room_group("de");
    setup();
    link2(H, A); link2(H, C);
    beacon(H); beacon(H);
    tern_guest_follow(&st[C].guest, de, 1, now);
    write_numbered(A, H, "de", 'k', 1, 3);
    CHECK_EQ(st[C].shown, 3);

    hear[H][C] = hear[C][H] = 0;
    const uint8_t before = st[H].host.run;
    tern_host_init(&st[H].host, 4711);
    tern_host_add(&st[H].host, "de");
    tern_host_add(&st[H].host, "hamburg");
    CHECK(st[H].host.run != before);
    write_numbered(A, H, "de", 'r', 1, 12);
    CHECK_EQ(st[H].taken, 15);

    off_and_on(C);
    CHECK_EQ(room_at(C, H, "de")->run, before);
    link2(H, C);
    tern_guest_follow(&st[C].guest, de, 1, now);
    beacon(H); beacon(H);
    run(40000);
    /* the last five of the new run, not 4 to 12 */
    CHECK_EQ(st[C].sent[TERN_KIND_ROOM_REQUEST], 1);
    CHECK_EQ(st[H].asked_first, 12 - TERN_ROOM_NEWCOMER + 1);
    CHECK_EQ(st[H].asked_last, 12);
    CHECK_EQ(st[C].shown, 3 + TERN_ROOM_NEWCOMER);
    CHECK(strcmp(st[C].text[3], "r8") == 0);
    CHECK(strcmp(st[C].text[7], "r12") == 0);
    CHECK_EQ(room_at(C, H, "de")->run, st[H].host.run);
    CHECK_EQ(room_at(C, H, "de")->base, 12);
}

/* A gap that was open when the radio went off is still open afterwards */
static void test_kept_gap(void)
{
    const uint16_t de = tern_room_group("de");
    setup();
    link2(H, A); link2(H, C);
    beacon(H); beacon(H);                   /* nobody reads the room at C's: nothing is asked */
    CHECK(write_room(A, H, "de", "eins") >= 0);
    run(6000);
    miss[H][C] = 1;
    miss_kind[H][C] = TERN_KIND_ROOM_COPY;
    CHECK(write_room(A, H, "de", "zwei") >= 0);
    run(6000);
    CHECK(write_room(A, H, "de", "drei") >= 0);
    run(6000);
    CHECK_EQ(st[C].shown, 2);
    CHECK_EQ(room_at(C, H, "de")->base, 1);
    CHECK_EQ(room_at(C, H, "de")->window, 2);

    struct tern_guest_kept kept;
    unsigned found = 0;
    CHECK(!tern_guest_keep(&st[C].guest, TERN_GUEST_ROOMS, &kept));
    for (unsigned i = 0; i < TERN_GUEST_ROOMS; i++) {
        if (!tern_guest_keep(&st[C].guest, i, &kept) || kept.group != de)
            continue;
        found++;
        CHECK(kept.host == st[H].call);
        CHECK_EQ(kept.run, st[H].host.run);
        CHECK_EQ(kept.base, 1);
        CHECK_EQ(kept.window, 2);
    }
    CHECK_EQ(found, 1);

    /* off and on twice without hearing the host between: what was kept is kept on */
    off_and_on(C);
    off_and_on(C);
    const struct tern_guest_room *r = room_at(C, H, "de");
    CHECK(r != NULL && r->kept);
    CHECK_EQ(r->base, 1);
    CHECK_EQ(r->window, 2);
    CHECK_EQ(r->last, 3);
    /* the room is read, but the host is silent: the gap waits */
    tern_guest_follow(&st[C].guest, de, 1, now);
    CHECK_EQ(r->ask_due, 0);
    run(30000);
    CHECK_EQ(st[C].sent[TERN_KIND_ROOM_REQUEST], 0);
    beacon(H); beacon(H);
    CHECK(!r->kept);
    run(40000);
    CHECK_EQ(st[C].sent[TERN_KIND_ROOM_REQUEST], 1);
    CHECK_EQ(st[H].asked_first, 2);
    CHECK_EQ(st[H].asked_last, 2);
    CHECK_EQ(st[C].shown, 3);
    CHECK(strcmp(st[C].text[2], "zwei") == 0);
    CHECK_EQ(r->base, 3);
    CHECK_EQ(st[H].sent[TERN_KIND_ROOM_COPY], 4);
}

/* What can be put back, and where */
static void test_kept_places(void)
{
    struct tern_guest g;
    struct tern_guest_kept kept = { .host = tern_call_encode("DB0HHH"), .group = 100, .base = 4,
                                    .window = 0x17, .run = 9 };
    tern_guest_init(&g, tern_call_encode("DO1CCC"), 1);
    CHECK(tern_guest_restore(&g, &kept, 5000));
    /* texts 5, 6 and 7 are settled, 9 is here, 8 is missing */
    CHECK_EQ(g.room[0].base, 7);
    CHECK_EQ(g.room[0].window, 2);
    CHECK_EQ(g.room[0].last, 9);
    CHECK_EQ(g.room[0].run, 9);
    CHECK_EQ(g.room[0].follow, 0);
    CHECK(!tern_guest_alive(&g.room[0], 5000));
    CHECK(!tern_guest_alive(&g.room[0], 5000 + 2 * TERN_T_ROOM_GONE));
    /* ... however long the radio stays on: not even when its clock has gone round */
    CHECK(!tern_guest_alive(&g.room[0], 5000u - TERN_T_ROOM_GONE - 1000u));
    /* twice, or without a host or a room: not taken */
    CHECK(!tern_guest_restore(&g, &kept, 5000));
    kept.host = 0;
    CHECK(!tern_guest_restore(&g, &kept, 5000));
    kept.host = tern_call_encode("DB0HHH");
    kept.group = 0;
    CHECK(!tern_guest_restore(&g, &kept, 5000));
    /* a room that is read is read at every host */
    tern_guest_follow(&g, 100, 1, 5000);
    kept.host = tern_call_encode("DO1GGG-13");
    kept.group = 100;
    CHECK(tern_guest_restore(&g, &kept, 5000));
    CHECK_EQ(g.room[1].follow, 1);
    /* no more than there are places */
    for (unsigned i = 2; i < TERN_GUEST_ROOMS; i++) {
        kept.group = (uint16_t)(100 + i);
        CHECK(tern_guest_restore(&g, &kept, 5000));
    }
    kept.group = 99;
    CHECK(!tern_guest_restore(&g, &kept, 5000));
    /* a host heard now takes the place of one that was only put back */
    struct tern_svc_ev ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = TERN_SVC_EV_INFO;
    ev.from = tern_call_encode("DB0XYZ");
    ev.room_known = 1;
    ev.room.last = 3;
    ev.room.run = 1;
    memcpy(ev.room.name, "de", 3);
    CHECK_EQ(tern_guest_event(&g, &ev, 6000), 0);
    CHECK(tern_guest_host(&g, tern_room_group("de"), 6000) != NULL);
}

int main(void)
{
    test_names();
    test_write();
    test_lost_ack();
    test_no_room();
    test_gap();
    test_wrap();
    test_copy_backoff();
    test_newcomer();
    test_gone();
    test_restart();
    test_list_and_who();
    test_two_hosts();
    test_kept();
    test_kept_other_run();
    test_kept_gap();
    test_kept_places();
    return CHECK_DONE();
}
