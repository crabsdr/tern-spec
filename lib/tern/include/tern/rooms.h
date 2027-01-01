/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

/* Rooms (SPEC §9.6): what a host and a radio in a room do with the
 * transmissions of the service layer.
 *
 * A host (a repeater or a gateway) offers rooms. A text for a room goes to
 * the host and is acknowledged; the host numbers it and hands it out to
 * the room once. A radio that sees a number missing asks the host for it.
 * So every text has an ack, and every radio in reach of the host sees the
 * same room.
 *
 * tern_host is the host's side, tern_guest the side of every radio. A
 * station may run both. Neither sends by itself: both use a tern_svc. */
#ifndef TERN_ROOMS_H
#define TERN_ROOMS_H

#include <stddef.h>
#include <stdint.h>
#include "tern/service.h"

#define TERN_HOST_KEEP      32      /* texts a host keeps for each room */
#define TERN_ROOM_NEWCOMER  5       /* texts a radio asks for when it first hears a room */
#define TERN_GUEST_ROOMS    8       /* rooms a radio follows at once */
#define TERN_GUEST_RECENT   16      /* texts remembered to know a second copy from another host */
#define TERN_ROOM_ASKS      3       /* requests for the same gap before it is given up */
#define TERN_HOST_HERE      8       /* stations a host remembers as being in a room */

/* Times, ms (SPEC §11) */
#define TERN_T_ROOM_ASK_MIN   1000  /* a gap seen in a beacon is asked for after 1 … 8 s */
#define TERN_T_ROOM_ASK_MAX   8000
#define TERN_T_ROOM_WAIT_MIN  4000  /* ... a gap while texts arrive after 4 … 8 s without one */
#define TERN_T_ROOM_AGAIN     20000 /* the same gap is asked for again after 20 … 28 s */
#define TERN_T_ROOM_OTHER     10000 /* somebody else asked: wait 10 … 15 s for the texts */
#define TERN_T_ROOM_QUIET     5000  /* a host does not answer a second request for a text within 5 s */
#define TERN_T_ROOM_HERE      1800000 /* who wrote or asked within 30 minutes counts as in the room */
#define TERN_T_ROOM_GONE      600000 /* no sign of a host for 10 minutes: out of reach */

/* ---- the host ---- */

struct tern_host_text {
    uint16_t seq;                   /* number in the room, 0: unused */
    uint8_t writer_number;
    uint8_t again;                  /* went out once more because a radio asked */
    uint64_t writer;
    uint32_t time;                  /* seconds since 1970, 0 unknown */
    uint32_t again_at;              /* ms, when it last went out for a request */
    char text[TERN_ROOM_TEXT_MAX + 1];
};

struct tern_host_room {
    char name[TERN_ROOM_NAME_MAX + 1];
    uint16_t group;
    uint16_t last;                  /* number of the last text, 0 none yet */
    uint32_t fresh;                 /* bit per place: waits to go out for the first time */
    uint32_t asked;                 /* bit per place: a radio asked for it */
    uint8_t who_due;                /* a radio asked who is in the room */
    struct {
        uint64_t call;              /* 0: unused */
        uint32_t at;                /* ms, when it last wrote or asked */
    } here[TERN_HOST_HERE];
    struct tern_host_text text[TERN_HOST_KEEP];
};

struct tern_host {
    uint8_t run;                    /* the run of the numbers of all rooms */
    uint8_t rooms;
    uint8_t turn;                   /* room named in the next beacon */
    uint8_t serve;                  /* room served first next time */
    struct tern_host_room room[TERN_SVC_ROOMS];
};

/** seed: any number that differs from start to start. A host that does not
 *  keep its texts over a restart counts anew then; the run of its numbers,
 *  drawn from the seed, tells the radios. A host that restores its texts
 *  sets the run it had with tern_host_set_run(). */
void tern_host_init(struct tern_host *h, uint32_t seed);
void tern_host_set_run(struct tern_host *h, uint8_t run);
/** Offer a room. Returns its place or -1 (bad name, twice, or full). */
int tern_host_add(struct tern_host *h, const char *name);
/** The group numbers of the rooms, for tern_svc_cfg.rooms. */
void tern_host_groups(const struct tern_host *h, uint16_t groups[TERN_SVC_ROOMS]);
/** The place of the room with this group number, or -1. */
int tern_host_find(const struct tern_host *h, uint16_t group);

/** A text enters a room: from the operator of the host, or from another
 *  host over the backbone. It gets the next number and goes out. Returns
 *  that number, 0 when the room or the text cannot be. */
uint16_t tern_host_post(struct tern_host *h, unsigned room, uint64_t writer,
                        uint8_t writer_number, uint32_t time, const char *text);
/** 1 when the room keeps this text of this writer already: the pair of
 *  writer and number names a text wherever it travels (§9.6), and the
 *  number comes round again, so the text itself is compared as well. */
int tern_host_has(const struct tern_host *h, unsigned room, uint64_t writer,
                  uint8_t writer_number, const char *text);
/** Put a text back after a restart, without sending it. Call in the order
 *  of the numbers. */
void tern_host_restore(struct tern_host *h, unsigned room, uint16_t seq, uint64_t writer,
                       uint8_t writer_number, uint32_t time, const char *text);
/** The text with this number, or NULL when the host does not keep it. */
const struct tern_host_text *tern_host_text(const struct tern_host *h, unsigned room,
                                            uint16_t seq);

/** Feed every event of the service layer. time: seconds since 1970, 0
 *  unknown. Returns the number the text got when the event was a new text
 *  for a room (ev->group, ev->from, ev->text), else 0. */
uint16_t tern_host_event(struct tern_host *h, const struct tern_svc_ev *ev, uint32_t now,
                         uint32_t time);
/** Hands the next text to the service layer when that is free. Call often. */
void tern_host_poll(struct tern_host *h, struct tern_svc *s, uint32_t now);
/** The line a host answers "who is here?" with: the stations that wrote or
 *  asked in the room within TERN_T_ROOM_HERE. Returns its length. */
size_t tern_host_who(const struct tern_host *h, unsigned room, uint32_t now, char *text,
                     size_t size);
/** The room to name in the next beacon, in turn. Returns 0 without rooms. */
int tern_host_beacon_room(struct tern_host *h, struct tern_room_info *info);

/* ---- a radio in rooms ---- */

struct tern_guest_room {
    uint8_t used;
    uint8_t follow;                 /* the operator reads this room: gaps are asked for */
    uint8_t asks;                   /* requests made for the gap that is open */
    uint8_t ask_due;                /* a request is planned for ask_at */
    uint8_t run;                    /* the run of the host's numbers that this state is of */
    uint8_t kept;                   /* put back after a restart: the host was not heard since */
    uint16_t group;
    uint16_t last;                  /* highest number the host named or sent */
    uint16_t base;                  /* every text up to this number is settled */
    uint32_t window;                /* bit i: text base+1+i is here */
    uint64_t host;
    uint32_t heard_at;              /* ms, last sign of the host for this room */
    uint32_t ask_at;
    char name[TERN_ROOM_NAME_MAX + 1];  /* "" until a beacon named the room */
};

struct tern_guest {
    uint64_t call;
    uint32_t rng;
    struct tern_guest_room room[TERN_GUEST_ROOMS];
    struct {
        uint64_t writer;
        uint16_t group;
        uint8_t number;
        uint8_t used;
    } recent[TERN_GUEST_RECENT];
    uint8_t recent_next;
};

/* What a radio keeps of a room over switching off: which texts of which
 * run of the host's numbers it has. With it the radio asks, when it hears
 * the host again, for the texts that came since and not for those it read
 * before. */
struct tern_guest_kept {
    uint64_t host;
    uint16_t group;
    uint16_t base;                  /* every text up to this number is here */
    uint32_t window;                /* bit i: text base+1+i is here */
    uint8_t run;
};

void tern_guest_init(struct tern_guest *g, uint64_t call, uint32_t seed);
/** What to keep of the room in this place, 0 … TERN_GUEST_ROOMS - 1.
 *  Returns 0 when the place is unused. */
int tern_guest_keep(const struct tern_guest *g, unsigned place, struct tern_guest_kept *kept);
/** Put a room back after tern_guest_init(). Its host counts as out of
 *  reach and nothing is asked of it until it is heard: then, with the run
 *  unchanged, only the texts behind those kept are missing; with another
 *  run the room starts as for a newcomer. Returns 1, or 0 when the room is
 *  known already (what the radio heard since counts) or no place is free. */
int tern_guest_restore(struct tern_guest *g, const struct tern_guest_kept *kept, uint32_t now);
/** Feed every event of the service layer. Returns 1 when the event is a
 *  text of a room to show: ev->group the room, ev->writer who wrote it,
 *  ev->time when, ev->text the text. A text this station wrote itself, a
 *  text it has already and the same text from a second host return 0. */
int tern_guest_event(struct tern_guest *g, const struct tern_svc_ev *ev, uint32_t now);
/** Asks hosts for missing texts of the rooms that are followed. Call often. */
void tern_guest_poll(struct tern_guest *g, struct tern_svc *s, uint32_t now);
/** Asks the host of a room who is in it; the answer comes as a notice of the
 *  host: a text of the room with the number 0. Returns the number of the
 *  transmission, -1 when no host of the room is in reach. */
int tern_guest_who(struct tern_guest *g, struct tern_svc *s, uint16_t group, uint32_t now);
/** Follow a room or not: only for a followed room missing texts are asked
 *  for. Every host of the room is meant. */
void tern_guest_follow(struct tern_guest *g, uint16_t group, int follow, uint32_t now);
/** The host to write to for a room: the one heard last, in reach. NULL
 *  when there is none. */
const struct tern_guest_room *tern_guest_host(const struct tern_guest *g, uint16_t group,
                                              uint32_t now);
/** 1 when the entry is used and its host was heard within TERN_T_ROOM_GONE;
 *  a room put back is not until its host is heard. */
int tern_guest_alive(const struct tern_guest_room *r, uint32_t now);

#endif
