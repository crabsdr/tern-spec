/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

/* Rooms (SPEC §9.6): the host's and the radio's side. See rooms.h. */
#include <string.h>
#include "tern/rooms.h"

/* Numbers of texts count 1 … 65535 and then 1 again (SPEC §9.6): a ring of
 * 65535 places without the 0. 0 stands for "none yet" and is the place
 * before 1, as 65535 is. */
#define SEQ_RING 65535u

static unsigned seq_place(uint16_t seq)
{
    return ((unsigned)seq + SEQ_RING - 1u) % SEQ_RING;
}

/* a is ahead of b by this much, -32767 … 32767 */
static int ahead(uint16_t a, uint16_t b)
{
    const unsigned d = (seq_place(a) + SEQ_RING - seq_place(b)) % SEQ_RING;
    return d > SEQ_RING / 2u ? (int)d - (int)SEQ_RING : (int)d;
}

/* The number k places behind seq; never 0 for k > 0 */
static uint16_t seq_add(uint16_t seq, unsigned k)
{
    if (k == 0)
        return seq;
    return (uint16_t)((seq_place(seq) + k) % SEQ_RING + 1u);
}

static uint16_t seq_next(uint16_t seq)
{
    return seq_add(seq, 1);
}

static int32_t since(uint32_t now, uint32_t then)
{
    return (int32_t)(now - then);
}

/* ---------------------------------------------------------------- host */

void tern_host_init(struct tern_host *h, uint32_t seed)
{
    memset(h, 0, sizeof(*h));
    seed = seed * 1664525u + 1013904223u;
    h->run = (uint8_t)(seed >> 16);
}

void tern_host_set_run(struct tern_host *h, uint8_t run)
{
    h->run = run;
}

int tern_host_find(const struct tern_host *h, uint16_t group)
{
    for (unsigned i = 0; i < h->rooms; i++)
        if (h->room[i].group == group)
            return (int)i;
    return -1;
}

int tern_host_add(struct tern_host *h, const char *name)
{
    const uint16_t group = tern_room_group(name);
    if (group == 0 || h->rooms >= TERN_SVC_ROOMS || tern_host_find(h, group) >= 0)
        return -1;
    struct tern_host_room *r = &h->room[h->rooms];
    memset(r, 0, sizeof(*r));
    for (unsigned i = 0; name[i]; i++)
        r->name[i] = (char)(name[i] >= 'A' && name[i] <= 'Z' ? name[i] - 'A' + 'a' : name[i]);
    r->group = group;
    return h->rooms++;
}

void tern_host_groups(const struct tern_host *h, uint16_t groups[TERN_SVC_ROOMS])
{
    for (unsigned i = 0; i < TERN_SVC_ROOMS; i++)
        groups[i] = i < h->rooms ? h->room[i].group : 0;
}

static struct tern_host_text *place_of(struct tern_host_room *r, uint16_t seq)
{
    return &r->text[seq % TERN_HOST_KEEP];
}

static struct tern_host_text *store(struct tern_host_room *r, uint16_t seq, uint64_t writer,
                                    uint8_t writer_number, uint32_t time, const char *text)
{
    struct tern_host_text *t = place_of(r, seq);
    const uint32_t bit = 1u << (seq % TERN_HOST_KEEP);
    const size_t len = strlen(text);
    if (len == 0 || len > TERN_ROOM_TEXT_MAX)
        return NULL;
    memset(t, 0, sizeof(*t));
    t->seq = seq;
    t->writer = writer;
    t->writer_number = writer_number;
    t->time = time;
    memcpy(t->text, text, len);
    r->fresh &= ~bit;                       /* what stood in this place is gone */
    r->asked &= ~bit;
    r->last = seq;
    return t;
}

uint16_t tern_host_post(struct tern_host *h, unsigned room, uint64_t writer,
                        uint8_t writer_number, uint32_t time, const char *text)
{
    if (room >= h->rooms || text == NULL)
        return 0;
    struct tern_host_room *r = &h->room[room];
    const uint16_t seq = seq_next(r->last);
    if (store(r, seq, writer, writer_number, time, text) == NULL)
        return 0;
    r->fresh |= 1u << (seq % TERN_HOST_KEEP);
    return seq;
}

int tern_host_has(const struct tern_host *h, unsigned room, uint64_t writer,
                  uint8_t writer_number, const char *text)
{
    if (room >= h->rooms || text == NULL)
        return 0;
    for (unsigned i = 0; i < TERN_HOST_KEEP; i++) {
        const struct tern_host_text *t = &h->room[room].text[i];
        if (t->seq != 0 && t->writer == writer && t->writer_number == writer_number
            && strcmp(t->text, text) == 0)
            return 1;
    }
    return 0;
}

void tern_host_restore(struct tern_host *h, unsigned room, uint16_t seq, uint64_t writer,
                       uint8_t writer_number, uint32_t time, const char *text)
{
    if (room >= h->rooms || text == NULL || seq == 0)
        return;
    store(&h->room[room], seq, writer, writer_number, time, text);
}

const struct tern_host_text *tern_host_text(const struct tern_host *h, unsigned room,
                                            uint16_t seq)
{
    if (room >= h->rooms || seq == 0)
        return NULL;
    const struct tern_host_text *t = &h->room[room].text[seq % TERN_HOST_KEEP];
    return t->seq == seq ? t : NULL;
}

/* A station wrote or asked in a room: it is there */
static void here(struct tern_host_room *r, uint64_t call, uint32_t now)
{
    unsigned place = 0;
    for (unsigned i = 0; i < TERN_HOST_HERE; i++) {
        if (r->here[i].call == call) {
            place = i;
            break;
        }
        /* else the place unused, or the one seen longest ago */
        if (r->here[place].call != 0
            && (r->here[i].call == 0 || since(now, r->here[i].at) > since(now, r->here[place].at)))
            place = i;
    }
    r->here[place].call = call;
    r->here[place].at = now;
}

size_t tern_host_who(const struct tern_host *h, unsigned room, uint32_t now, char *text,
                     size_t size)
{
    size_t n = 0;
    unsigned found = 0;
    if (room >= h->rooms || size < 24)
        return 0;
    memcpy(text, "Here:", 6);
    n = 5;
    for (unsigned i = 0; i < TERN_HOST_HERE; i++) {
        char call[TERN_CALL_MAX + 1];
        const struct tern_host_room *r = &h->room[room];
        if (r->here[i].call == 0 || since(now, r->here[i].at) > TERN_T_ROOM_HERE)
            continue;
        tern_call_decode(r->here[i].call, call);
        if (n + 1 + strlen(call) + 1 > size)
            break;
        text[n++] = ' ';
        memcpy(text + n, call, strlen(call) + 1);
        n += strlen(call);
        found++;
    }
    if (found == 0) {
        memcpy(text, "Nobody wrote here lately", 25);
        n = 24;
    }
    return n;
}

uint16_t tern_host_event(struct tern_host *h, const struct tern_svc_ev *ev, uint32_t now,
                         uint32_t time)
{
    if (!ev->for_us)
        return 0;
    const int room = tern_host_find(h, ev->group);
    if (room < 0)
        return 0;
    struct tern_host_room *r = &h->room[room];
    if (ev->type == TERN_SVC_EV_ROOM_TEXT) {
        /* the writer is the sender, or the station a gateway wrote it for (§9.7) */
        const uint64_t writer = ev->writer != 0 ? ev->writer : ev->from;
        const uint8_t number = ev->writer != 0 ? ev->writer_number : ev->number;
        here(r, writer, now);
        if (tern_host_has(h, (unsigned)room, writer, number, ev->text))
            return 0;                       /* it came over another way already */
        return tern_host_post(h, (unsigned)room, writer, number, time, ev->text);
    }
    if (ev->type == TERN_SVC_EV_ROOM_REQUEST && ev->room_seq == 0 && ev->room_last == 0) {
        /* number 0 is no text: the radio asks who is in the room */
        here(r, ev->from, now);
        r->who_due = 1;
        return 0;
    }
    if (ev->type == TERN_SVC_EV_ROOM_REQUEST && ev->room_run == h->run) {
        here(r, ev->from, now);
        /* first … last, as far as we keep them */
        int n = ahead(ev->room_last, ev->room_seq) + 1;
        if (n < 1 || n > TERN_HOST_KEEP)
            n = n < 1 ? 0 : TERN_HOST_KEEP;
        uint16_t seq = ev->room_seq;
        for (int i = 0; i < n; i++, seq = seq_next(seq)) {
            const struct tern_host_text *t = place_of(r, seq);
            if (t->seq != seq || seq == 0)
                continue;
            /* Two radios that ask for the same text get it once: the second
             * request finds it waiting, or on its way since a moment ago */
            if (t->again && since(now, t->again_at) < TERN_T_ROOM_QUIET)
                continue;
            r->asked |= 1u << (seq % TERN_HOST_KEEP);
        }
    }
    return 0;
}

/* The oldest text of the room that waits in this set */
static struct tern_host_text *oldest(struct tern_host_room *r, uint32_t set)
{
    uint16_t seq = (uint16_t)(r->last - (TERN_HOST_KEEP - 1));
    for (unsigned i = 0; i < TERN_HOST_KEEP; i++, seq++) {
        struct tern_host_text *t = place_of(r, seq);
        if (seq != 0 && t->seq == seq && (set & (1u << (seq % TERN_HOST_KEEP))))
            return t;
    }
    return NULL;
}

void tern_host_poll(struct tern_host *h, struct tern_svc *s, uint32_t now)
{
    if (h->rooms == 0 || s->out.state != TERN_SVC_FREE)
        return;
    /* the writer waits for its ack: that goes first */
    for (unsigned i = 0; i < TERN_SVC_JOBS; i++)
        if (s->job[i].used && s->job[i].kind == TERN_KIND_ACK)
            return;
    /* who is here: a notice of the host, a text with the number 0 that is not kept */
    for (unsigned i = 0; i < h->rooms; i++) {
        struct tern_host_room *r = &h->room[i];
        char text[TERN_ROOM_TEXT_MAX + 1];
        if (!r->who_due)
            continue;
        tern_host_who(h, i, now, text, sizeof(text));
        if (tern_svc_room_copy(s, r->group, h->run, 0, s->cfg.call, tern_svc_number(s), 0, text,
                               now) >= 0)
            r->who_due = 0;
        return;
    }
    /* new texts first, in every room; then what was asked for */
    for (int pass = 0; pass < 2; pass++) {
        for (unsigned i = 0; i < h->rooms; i++) {
            struct tern_host_room *r = &h->room[(h->serve + i) % h->rooms];
            const uint32_t set = pass == 0 ? r->fresh : r->asked;
            if (set == 0)
                continue;
            struct tern_host_text *t = oldest(r, set);
            if (t == NULL) {                /* places whose text is gone */
                if (pass == 0)
                    r->fresh = 0;
                else
                    r->asked = 0;
                continue;
            }
            if (tern_svc_room_copy(s, r->group, h->run, t->seq, t->writer, t->writer_number,
                                   t->time, t->text, now) < 0)
                return;
            const uint32_t bit = 1u << (t->seq % TERN_HOST_KEEP);
            r->fresh &= ~bit;
            r->asked &= ~bit;
            if (pass == 1) {
                t->again = 1;
                t->again_at = now;
            }
            h->serve = (uint8_t)((h->serve + i + 1) % h->rooms);
            return;
        }
    }
}

int tern_host_beacon_room(struct tern_host *h, struct tern_room_info *info)
{
    if (h->rooms == 0)
        return 0;
    if (h->turn >= h->rooms)
        h->turn = 0;
    const struct tern_host_room *r = &h->room[h->turn];
    memset(info, 0, sizeof(*info));
    info->place = h->turn;
    info->count = h->rooms;
    info->last = r->last;
    info->run = h->run;
    memcpy(info->name, r->name, sizeof(info->name));
    h->turn = (uint8_t)((h->turn + 1) % h->rooms);
    return 1;
}

/* --------------------------------------------------------------- guest */

static uint32_t rnd(struct tern_guest *g, uint32_t lo, uint32_t hi)
{
    g->rng = g->rng * 1664525u + 1013904223u;
    return lo + (g->rng >> 8) % (hi - lo + 1u);
}

void tern_guest_init(struct tern_guest *g, uint64_t call, uint32_t seed)
{
    memset(g, 0, sizeof(*g));
    g->call = call;
    g->rng = seed ^ (uint32_t)call ^ (uint32_t)(call >> 32);
}

int tern_guest_alive(const struct tern_guest_room *r, uint32_t now)
{
    return r->used && !r->kept && since(now, r->heard_at) < TERN_T_ROOM_GONE;
}

/* A sign of the host of this room */
static void heard(struct tern_guest_room *r, uint32_t now)
{
    r->heard_at = now;
    r->kept = 0;
}

int tern_guest_keep(const struct tern_guest *g, unsigned place, struct tern_guest_kept *kept)
{
    if (place >= TERN_GUEST_ROOMS || !g->room[place].used)
        return 0;
    const struct tern_guest_room *r = &g->room[place];
    memset(kept, 0, sizeof(*kept));
    kept->host = r->host;
    kept->group = r->group;
    kept->run = r->run;
    kept->base = r->base;
    kept->window = r->window;
    return 1;
}

static struct tern_guest_room *room_of(struct tern_guest *g, uint64_t host, uint16_t group)
{
    for (unsigned i = 0; i < TERN_GUEST_ROOMS; i++)
        if (g->room[i].used && g->room[i].host == host && g->room[i].group == group)
            return &g->room[i];
    return NULL;
}

/* A place for a room heard for the first time: a free one, else the one
 * whose host was silent longest, a room nobody reads before one that is read */
static struct tern_guest_room *room_new(struct tern_guest *g, uint64_t host, uint16_t group,
                                        uint32_t now)
{
    struct tern_guest_room *best = NULL;
    int follow = 0;
    for (unsigned i = 0; i < TERN_GUEST_ROOMS; i++) {
        struct tern_guest_room *r = &g->room[i];
        if (!r->used) {
            best = r;
            break;
        }
        if (r->group == group)
            follow |= r->follow;
        if (best == NULL || (best->follow && !r->follow)
            || (best->follow == r->follow && since(now, r->heard_at) > since(now, best->heard_at)))
            best = r;
    }
    for (unsigned i = 0; i < TERN_GUEST_ROOMS; i++)
        if (g->room[i].used && g->room[i].group == group)
            follow |= g->room[i].follow;
    memset(best, 0, sizeof(*best));
    best->used = 1;
    best->host = host;
    best->group = group;
    best->follow = (uint8_t)follow;         /* the room is read, whoever hosts it */
    best->heard_at = now;
    return best;
}

int tern_guest_restore(struct tern_guest *g, const struct tern_guest_kept *kept, uint32_t now)
{
    struct tern_guest_room *r = NULL;
    int follow = 0;
    if (kept->host == 0 || kept->group == 0 || room_of(g, kept->host, kept->group) != NULL)
        return 0;
    for (unsigned i = 0; i < TERN_GUEST_ROOMS; i++) {
        if (!g->room[i].used && r == NULL)
            r = &g->room[i];
        if (g->room[i].used && g->room[i].group == kept->group)
            follow |= g->room[i].follow;
    }
    if (r == NULL)
        return 0;                           /* the rooms heard since go first */
    memset(r, 0, sizeof(*r));
    r->used = 1;
    r->kept = 1;
    r->follow = (uint8_t)follow;
    r->host = kept->host;
    r->group = kept->group;
    r->run = kept->run;
    r->base = kept->base;
    r->window = kept->window;
    while (r->window & 1u) {
        r->base = seq_next(r->base);
        r->window >>= 1;
    }
    /* the highest number that is here; what the host is at, its beacon tells */
    r->last = r->base;
    for (unsigned i = 0; i < 32; i++)
        if (r->window & (1u << i))
            r->last = seq_add(r->base, 1u + i);
    /* silent as long as a host just out of reach: among the first to give way */
    r->heard_at = now - TERN_T_ROOM_GONE;
    return 1;
}

/* Is a text missing between base and last? The oldest and the newest one */
static int missing(struct tern_guest_room *r, uint16_t *first, uint16_t *last)
{
    int n = ahead(r->last, r->base);
    if (n <= 0)
        return 0;
    if (n > 32) {                           /* further back than we keep track of */
        const unsigned skip = (unsigned)n - 32u;
        r->base = seq_add(r->base, skip);
        r->window = skip >= 32 ? 0 : r->window >> skip;
        n = 32;
    }
    int top = -1;
    for (int i = 0; i < n; i++)
        if (!(r->window & (1u << i)))
            top = i;
    if (top < 0)
        return 0;
    *first = seq_add(r->base, 1u);
    *last = seq_add(r->base, 1u + (unsigned)top);
    return 1;
}

/* Plan a request not before `wait` from now; an earlier plan stays when it is later */
static void plan(struct tern_guest_room *r, uint32_t now, uint32_t wait)
{
    if (!r->ask_due || since(now + wait, r->ask_at) > 0)
        r->ask_at = now + wait;
    r->ask_due = 1;
}

static int recent_has(struct tern_guest *g, uint64_t writer, uint8_t number, uint16_t group)
{
    for (unsigned i = 0; i < TERN_GUEST_RECENT; i++)
        if (g->recent[i].used && g->recent[i].writer == writer && g->recent[i].number == number
            && g->recent[i].group == group)
            return 1;
    g->recent[g->recent_next].used = 1;
    g->recent[g->recent_next].writer = writer;
    g->recent[g->recent_next].number = number;
    g->recent[g->recent_next].group = group;
    g->recent_next = (uint8_t)((g->recent_next + 1) % TERN_GUEST_RECENT);
    return 0;
}

int tern_guest_event(struct tern_guest *g, const struct tern_svc_ev *ev, uint32_t now)
{
    uint16_t first, last;
    if (ev->type == TERN_SVC_EV_INFO && ev->room_known) {
        const struct tern_room_info *info = &ev->room;
        const uint16_t group = tern_room_group(info->name);
        struct tern_guest_room *r = room_of(g, ev->from, group);
        if (r == NULL || r->run != info->run) {
            /* first contact, or the host counts anew (it was started again):
             * the last few texts are wanted, not the whole past */
            if (r == NULL)
                r = room_new(g, ev->from, group, now);
            r->run = info->run;
            r->last = info->last;
            r->base = (uint16_t)(info->last > TERN_ROOM_NEWCOMER
                                 ? info->last - TERN_ROOM_NEWCOMER : 0);
            r->window = 0;
            r->ask_due = 0;
            r->asks = 0;
        } else if (ahead(info->last, r->base) < 0) {
            r->last = r->base = info->last;     /* cannot be: take the host's word */
            r->window = 0;
            r->ask_due = 0;
            r->asks = 0;
        } else if (ahead(info->last, r->last) > 0) {
            r->last = info->last;
        }
        memcpy(r->name, info->name, sizeof(r->name));
        heard(r, now);
        if (r->follow && !r->ask_due && missing(r, &first, &last))
            plan(r, now, rnd(g, TERN_T_ROOM_ASK_MIN, TERN_T_ROOM_ASK_MAX));
        return 0;
    }
    if (ev->type == TERN_SVC_EV_ROOM_REQUEST) {
        /* somebody asks the host: the texts come for all, wait for them */
        struct tern_guest_room *r = room_of(g, ev->to, ev->group);
        if (r != NULL && r->ask_due)
            plan(r, now, TERN_T_ROOM_OTHER + rnd(g, 0, 5000));
        return 0;
    }
    if (ev->type != TERN_SVC_EV_ROOM_COPY)
        return 0;

    if (ev->room_seq == 0) {
        /* a notice of the host: shown, but no text of the room and without a number */
        struct tern_guest_room *known = room_of(g, ev->from, ev->group);
        if (known != NULL)
            heard(known, now);
        return 1;
    }
    struct tern_guest_room *r = room_of(g, ev->from, ev->group);
    if (r == NULL || r->run != ev->room_run) {
        /* a room no beacon has named yet, or one whose host counts anew:
         * it starts with this text */
        if (r == NULL)
            r = room_new(g, ev->from, ev->group, now);
        r->run = ev->room_run;
        r->last = r->base = (uint16_t)(ev->room_seq - 1u);    /* 0 before the text 1 */
        r->window = 0;
        r->ask_due = 0;
        r->asks = 0;
    }
    heard(r, now);
    int d = ahead(ev->room_seq, r->base);
    if (d <= 0)
        return 0;                           /* we have it */
    if (d > 32) {
        const unsigned skip = (unsigned)d - 32u;
        r->base = seq_add(r->base, skip);
        r->window = skip >= 32 ? 0 : r->window >> skip;
        d = 32;
    }
    const uint32_t bit = 1u << (d - 1);
    const int had = (r->window & bit) != 0;
    r->window |= bit;
    if (ahead(ev->room_seq, r->last) > 0)
        r->last = ev->room_seq;
    while (r->window & 1u) {
        r->base = seq_next(r->base);
        r->window >>= 1;
    }
    if (!had)
        r->asks = 0;
    if (!missing(r, &first, &last))
        r->ask_due = 0;
    else if (r->follow)
        plan(r, now, rnd(g, TERN_T_ROOM_WAIT_MIN, TERN_T_ROOM_ASK_MAX));
    if (had || ev->writer == g->call)
        return 0;
    return !recent_has(g, ev->writer, ev->writer_number, ev->group);
}

void tern_guest_poll(struct tern_guest *g, struct tern_svc *s, uint32_t now)
{
    for (unsigned i = 0; i < TERN_GUEST_ROOMS; i++) {
        struct tern_guest_room *r = &g->room[i];
        uint16_t first, last;
        if (!r->used || !r->ask_due || since(now, r->ask_at) < 0)
            continue;
        if (!r->follow || !tern_guest_alive(r, now) || !missing(r, &first, &last)) {
            r->ask_due = 0;
            continue;
        }
        if (r->asks >= TERN_ROOM_ASKS) {
            /* the host does not have them any more: the room goes on from here */
            r->base = r->last;
            r->window = 0;
            r->ask_due = 0;
            r->asks = 0;
            continue;
        }
        if (tern_svc_room_request(s, r->host, r->group, r->run, first, last, now, 0) < 0) {
            r->ask_at = now + 1000;         /* no place for it right now */
            continue;
        }
        r->asks++;
        r->ask_at = now + TERN_T_ROOM_AGAIN + rnd(g, 0, TERN_T_ROOM_ASK_MAX);
    }
}

int tern_guest_who(struct tern_guest *g, struct tern_svc *s, uint16_t group, uint32_t now)
{
    const struct tern_guest_room *r = tern_guest_host(g, group, now);
    if (r == NULL)
        return -1;
    return tern_svc_room_request(s, r->host, group, r->run, 0, 0, now, 0);
}

void tern_guest_follow(struct tern_guest *g, uint16_t group, int follow, uint32_t now)
{
    for (unsigned i = 0; i < TERN_GUEST_ROOMS; i++) {
        struct tern_guest_room *r = &g->room[i];
        uint16_t first, last;
        if (!r->used || r->group != group)
            continue;
        r->follow = (uint8_t)(follow != 0);
        /* a room put back waits for its host: the beacon plans the request */
        if (follow && !r->kept && !r->ask_due && missing(r, &first, &last))
            plan(r, now, rnd(g, TERN_T_ROOM_ASK_MIN, TERN_T_ROOM_ASK_MAX));
    }
}

const struct tern_guest_room *tern_guest_host(const struct tern_guest *g, uint16_t group,
                                              uint32_t now)
{
    const struct tern_guest_room *best = NULL;
    for (unsigned i = 0; i < TERN_GUEST_ROOMS; i++) {
        const struct tern_guest_room *r = &g->room[i];
        if (!tern_guest_alive(r, now) || r->group != group)
            continue;
        if (best == NULL || since(now, r->heard_at) < since(now, best->heard_at))
            best = r;
    }
    return best;
}
