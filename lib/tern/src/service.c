/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

/* Services, SPEC.md §8.4 and §9. See service.h. */
#include <string.h>
#include "tern/service.h"
#include "tern/crc.h"

#define SEEN_SHOWN   1
#define SEEN_RELAYED 2
#define SEEN_ANSWERED 4  /* a query of this origin and number was answered */

enum { SRC_NONE = 0, SRC_OUT = 1, SRC_RELAY = 2, SRC_JOB = 3 };
enum { ACCESS_ANSWER = 0, ACCESS_BACKOFF = 1, ACCESS_FREE = 2 };

static void heard_quality_set(struct tern_svc *s, uint64_t call, uint8_t quality);

/* ---- small helpers ---- */

static int32_t since(uint32_t now, uint32_t t)
{
    return (int32_t)(now - t);
}

static uint32_t rnd(struct tern_svc *s, uint32_t lo, uint32_t hi)
{
    s->rng = s->rng * 1664525u + 1013904223u;
    return lo + (s->rng >> 8) % (hi - lo + 1u);
}

static int bit_get(const uint8_t *map, unsigned b)
{
    return (map[b / 8] >> (b % 8)) & 1;
}

static void bit_set(uint8_t *map, unsigned b)
{
    map[b / 8] = (uint8_t)(map[b / 8] | (1u << (b % 8)));
}

static void call_put(uint64_t v, uint8_t out[6])
{
    for (int i = 0; i < 6; i++)
        out[i] = (uint8_t)(v >> (40 - 8 * i));
}

static uint64_t call_get(const uint8_t in[6])
{
    uint64_t v = 0;
    for (int i = 0; i < 6; i++)
        v = (v << 8) | in[i];
    return v;
}

static unsigned hops_left(uint8_t flags)
{
    return (unsigned)(flags & TERN_FLAG_HOPS_MASK) >> TERN_FLAG_HOPS_SHIFT;
}

static void emit(tern_svc_cb cb, void *user, const struct tern_svc_ev *ev)
{
    if (cb)
        cb(user, ev);
}

/* ---- pairs seen (§9.1 item 6, §9.1.1 loop protection) ---- */

static struct tern_svc_seen *seen_find(struct tern_svc *s, uint64_t origin, uint8_t number,
                                       uint32_t now)
{
    for (unsigned i = 0; i < TERN_SVC_SEEN; i++) {
        struct tern_svc_seen *e = &s->seen[i];
        if (e->flags && e->origin == origin && e->number == number
            && since(now, e->at) < TERN_T_SEEN)
            return e;
    }
    return NULL;
}

static int seen_has(struct tern_svc *s, uint64_t origin, uint8_t number, uint8_t flag,
                    uint32_t now)
{
    const struct tern_svc_seen *e = seen_find(s, origin, number, now);
    return e != NULL && (e->flags & flag) != 0;
}

static void seen_add(struct tern_svc *s, uint64_t origin, uint8_t number, uint8_t flag,
                     uint32_t now)
{
    struct tern_svc_seen *e = seen_find(s, origin, number, now);
    if (e == NULL) {
        e = &s->seen[s->seen_next];
        s->seen_next = (s->seen_next + 1) % TERN_SVC_SEEN;
        e->origin = origin;
        e->number = number;
        e->flags = 0;
    }
    e->flags = (uint8_t)(e->flags | flag);
    e->at = now;
}

/* ---- jobs ---- */

static struct tern_svc_job *job_add(struct tern_svc *s, uint8_t kind, uint8_t flags,
                                    uint8_t number, uint64_t dst, uint32_t due, uint8_t access)
{
    for (unsigned i = 0; i < TERN_SVC_JOBS; i++) {
        struct tern_svc_job *j = &s->job[i];
        if (j->used && j->kind == kind && j->dst == dst && j->number == number)
            return NULL;                    /* already on its way */
    }
    for (unsigned i = 0; i < TERN_SVC_JOBS; i++) {
        struct tern_svc_job *j = &s->job[i];
        if (j->used)
            continue;
        memset(j, 0, sizeof(*j));
        j->used = 1;
        j->kind = kind;
        j->flags = flags;
        j->number = number;
        j->dst = dst;
        j->due = due;
        j->access = access;
        return j;
    }
    return NULL;                            /* full: the other side asks again */
}

/* ---- data links (§9.5) ---- */

static struct tern_svc_link *link_get(struct tern_svc *s, uint64_t peer, unsigned port)
{
    for (unsigned i = 0; i < TERN_SVC_LINKS; i++)
        if (s->link[i].used && s->link[i].peer == peer && s->link[i].port == port)
            return &s->link[i];
    struct tern_svc_link *l = &s->link[s->link_next];
    s->link_next = (s->link_next + 1) % TERN_SVC_LINKS;
    memset(l, 0, sizeof(*l));
    l->used = 1;
    l->peer = peer;
    l->port = (uint8_t)port;
    return l;
}

static unsigned item_payload(const struct tern_svc_item *it)
{
    return tern_data_payload(it->format);
}

/* Cut the item's bytes into blocks of its format; a data item's third
 * byte tells how many bytes of the last block are padding */
static void item_blocks(struct tern_svc_item *it)
{
    const unsigned p = item_payload(it);
    it->count = (uint8_t)((it->len + p - 1) / p);
    if (it->kind == TERN_KIND_DATA)
        it->data[2] = (uint8_t)(it->count * p - it->len);
}

/* ---- our messages ---- */

static void finish(struct tern_svc *s, struct tern_svc_item *it, enum tern_svc_state state,
                   uint64_t via, tern_svc_cb cb, void *user)
{
    if (it == &s->out) {
        struct tern_svc_ev ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = TERN_SVC_EV_OUT;
        ev.state = state;
        ev.attempt = it->attempt;
        ev.number = it->number;
        ev.to = it->dst;
        ev.via = via;
        ev.kind = it->kind;
        if (it->kind == TERN_KIND_DATA && (it->flags & TERN_FLAG_ACK)) {
            if (state == TERN_SVC_DELIVERED) {
                /* the next segment may follow the ack directly */
                s->run++;
                s->run_peer = it->dst;
                s->run_until = s->run_now + TERN_T_ACK_MAX;
            } else {
                /* the link is broken: the next segment opens it anew */
                link_get(s, it->dst, it->data[0] >> 4)->tx_open = 0;
                s->run = 0;
            }
        }
        /* free before the event: the next segment may be handed over in it */
        it->state = TERN_SVC_FREE;
        emit(cb, user, &ev);
    } else if (it == &s->relay && it->far && it->state != TERN_SVC_FREE) {
        /* a gateway's copy on its other channel: the gateway hears what became of it */
        struct tern_svc_ev ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = state == TERN_SVC_DELIVERED || state == TERN_SVC_SENT ? TERN_SVC_EV_RELAY_DONE
            : state == TERN_SVC_HELD ? TERN_SVC_EV_RELAY_HELD : TERN_SVC_EV_RELAY_FAILED;
        ev.from = it->origin;
        ev.to = it->dst;
        ev.via = via;
        ev.number = it->origin_number;
        ev.kind = it->kind;
        it->state = TERN_SVC_FREE;
        emit(cb, user, &ev);
    }
    it->state = TERN_SVC_FREE;
}

void tern_svc_init(struct tern_svc *s, const struct tern_svc_cfg *cfg, uint32_t seed)
{
    memset(s, 0, sizeof(*s));
    s->cfg = *cfg;
    s->rng = seed ^ (uint32_t)cfg->call ^ (uint32_t)(cfg->call >> 32);
    s->next_number = (uint8_t)rnd(s, 0, 255);
    s->battery = 255;
}

void tern_svc_config(struct tern_svc *s, const struct tern_svc_cfg *cfg)
{
    s->cfg = *cfg;
}

uint8_t tern_svc_number(struct tern_svc *s)
{
    return ++s->next_number;
}

int tern_svc_send(struct tern_svc *s, uint64_t dst, const char *text, int relay, uint32_t now)
{
    const size_t len = text ? strlen(text) : 0;
    struct tern_svc_item *o = &s->out;
    if (len == 0 || len > TERN_SVC_TEXT_MAX || o->state != TERN_SVC_FREE)
        return -1;
    const int group = tern_addr_is_group(dst);
    const int link = s->link_heard && since(now, s->link_at) < TERN_T_LINK_KEPT;
    memset(o, 0, sizeof(*o));
    if (group) {
        o->kind = TERN_KIND_TEXT;
        o->flags = relay ? (uint8_t)(TERN_FLAG_RELAY | (1u << TERN_FLAG_HOPS_SHIFT)) : 0;
        /* nobody acknowledges a text: say it twice; where a gateway with a link is, more often
         * and further apart (§9.7) */
        o->direct = link ? TERN_TEXT_COPIES_LINK : TERN_TEXT_COPIES;
        o->spread = (uint8_t)link;
    } else {
        o->kind = TERN_KIND_MESSAGE;
        o->flags = TERN_FLAG_ACK;
        o->direct = TERN_ATTEMPTS_DIRECT;
        /* a gateway with a link is on this channel part of the time only: it gets more chances
         * to hear the message and take it over (§9.7) */
        o->relayed = !s->cfg.ask_relay ? 0 : link ? TERN_ATTEMPTS_RELAY_LINK : TERN_ATTEMPTS_RELAY;
    }
    o->format = TERN_DATA_FORMAT_LONG;      /* texts and messages always go in DATA long (§5.4) */
    memcpy(o->data, text, len);
    o->len = (uint16_t)len;
    item_blocks(o);
    o->number = tern_svc_number(s);
    o->dst = dst;
    o->due = now;
    o->state = TERN_SVC_QUEUED;
    return o->number;
}

size_t tern_svc_data_max(unsigned format)
{
    const unsigned p = tern_data_payload(format);
    return p ? (size_t)TERN_DATA_SEG_FRAMES * p - TERN_DATA_HEADER : 0;
}

int tern_svc_data(struct tern_svc *s, uint64_t dst, unsigned port, const uint8_t *bytes,
                  size_t len, int reliable, unsigned format, uint32_t now)
{
    struct tern_svc_item *o = &s->out;
    if (bytes == NULL || len == 0 || len > tern_svc_data_max(format) || port > 15
        || o->state != TERN_SVC_FREE || (reliable && tern_addr_is_group(dst)))
        return -1;
    memset(o, 0, sizeof(*o));
    o->kind = TERN_KIND_DATA;
    o->format = (uint8_t)format;
    o->dst = dst;
    uint8_t seq, first = 0;
    if (reliable) {
        struct tern_svc_link *l = link_get(s, dst, port);
        first = !l->tx_open;
        l->tx_open = 1;
        seq = l->tx_seq++;
        o->flags = TERN_FLAG_ACK;
        o->direct = TERN_DATA_ATTEMPTS;
    } else {
        seq = s->dgram_seq++;
        o->direct = 1;
    }
    o->data[0] = (uint8_t)((port << 4) | first);
    o->data[1] = seq;
    memcpy(o->data + TERN_DATA_HEADER, bytes, len);
    o->len = (uint16_t)(TERN_DATA_HEADER + len);
    item_blocks(o);
    o->number = tern_svc_number(s);
    o->due = now;
    /* §9.5 turnaround: right after the ack of the segment before, to the
     * same station, the next one goes out as an answer */
    if (reliable && s->run > 0 && s->run < TERN_DATA_RUN && s->run_peer == dst
        && since(now, s->run_until) <= 0) {
        o->answer = 1;
        o->due = now + rnd(s, TERN_T_ACK_MIN, TERN_T_ACK_MAX);
    } else {
        s->run = 0;
    }
    o->state = TERN_SVC_QUEUED;
    return o->number;
}

void tern_svc_cancel(struct tern_svc *s)
{
    s->out.state = TERN_SVC_FREE;
}

enum tern_svc_state tern_svc_state(const struct tern_svc *s)
{
    return (enum tern_svc_state)s->out.state;
}

/* ---- the report of an answer (§8.2) ---- */

void tern_report_pack(const struct tern_report *r, uint8_t *payload)
{
    memset(payload, 0, TERN_DATA_PAYLOAD);
    payload[0] = 1;                         /* format */
    payload[1] = r->quality;
    payload[2] = (uint8_t)r->rssi;
    payload[3] = (uint8_t)((uint16_t)r->carrier_hz >> 8);
    payload[4] = (uint8_t)((uint16_t)r->carrier_hz & 0xFF);
    payload[5] = r->battery;
    payload[6] = r->impl;
    payload[7] = r->hardware;
    payload[8] = (uint8_t)(r->release >> 8);
    payload[9] = (uint8_t)(r->release & 0xFF);
    payload[10] = (uint8_t)(r->services & TERN_SERVICE_FILES);
}

const char *tern_impl_name(unsigned impl)
{
    switch (impl) {
    case TERN_IMPL_OPENRTX:      return "OpenRTX";
    case TERN_IMPL_CRABREPEATER: return "crabRepeater";
    case TERN_IMPL_TOOLS:        return "Tern tools";
    case TERN_IMPL_CRABOS:       return "crabOS";
    default:                     return "";
    }
}

const char *tern_hw_name(unsigned hardware)
{
    switch (hardware) {
    case TERN_HW_C62:       return "C62";
    case TERN_HW_PLUTO:     return "Pluto";
    case TERN_HW_SOUNDCARD: return "Sound card";
    case TERN_HW_SX1255:    return "SX1255";
    default:                return "";
    }
}

int tern_report_parse(const uint8_t *payload, struct tern_report *r)
{
    memset(r, 0, sizeof(*r));
    if (payload[0] != 1)
        return 0;
    r->quality = payload[1];
    r->rssi = (int8_t)payload[2];
    r->carrier_hz = (int16_t)(((uint16_t)payload[3] << 8) | payload[4]);
    r->battery = payload[5];
    r->impl = payload[6];
    r->hardware = payload[7];
    r->release = (uint16_t)(((uint16_t)payload[8] << 8) | payload[9]);
    r->services = (uint8_t)(payload[10] & TERN_SERVICE_FILES);
    return 1;
}

/* ---- station information (§9.4) ---- */

void tern_info_pack(const struct tern_info *info, uint8_t *payload)
{
    memset(payload, 0, TERN_DATA_PAYLOAD);
    payload[0] = 1;                         /* format */
    payload[1] = (uint8_t)(info->time >> 24);
    payload[2] = (uint8_t)(info->time >> 16);
    payload[3] = (uint8_t)(info->time >> 8);
    payload[4] = (uint8_t)info->time;
    for (unsigned i = 0; i < 6; i++)
        payload[5 + i] = ' ';
    for (unsigned i = 0; i < 6 && info->locator[i] != '\0'; i++)
        payload[5 + i] = (uint8_t)info->locator[i];
    payload[11] = info->modes;
    payload[12] = info->heard;
    payload[13] = info->flags;
    if (info->local_known && info->local_quarters >= -48 && info->local_quarters <= 56)
        payload[14] = (uint8_t)(0x80 | (info->local_quarters + 48));
    /* bytes 15-16: the schedule of beacons (§9.9); 0 and 255 where there is none */
    if (info->sched_period != 0 && info->sched_offset <= 99) {
        payload[15] = info->sched_period;
        payload[16] = info->sched_offset;
    } else {
        payload[16] = TERN_SCHED_NONE;
    }
}

int tern_info_parse(const uint8_t *payload, struct tern_info *info)
{
    memset(info, 0, sizeof(*info));
    if (payload[0] != 1)
        return 0;
    info->time = ((uint32_t)payload[1] << 24) | ((uint32_t)payload[2] << 16)
                 | ((uint32_t)payload[3] << 8) | payload[4];
    unsigned n = 0;
    for (unsigned i = 0; i < 6; i++) {
        const uint8_t c = payload[5 + i];
        if (c > ' ' && c < 127)
            info->locator[n++] = (char)c;
    }
    info->locator[n] = '\0';
    info->modes = payload[11];
    info->heard = payload[12];
    info->flags = payload[13];
    if ((payload[14] & 0x80) && (payload[14] & 0x7F) <= 104) {
        info->local_known = 1;
        info->local_quarters = (int8_t)((payload[14] & 0x7F) - 48);
    }
    /* a sender of 0.6 sent bytes 15-16 as 0: no schedule */
    if (payload[15] != 0 && payload[16] <= 99) {
        info->sched_period = payload[15];
        info->sched_offset = payload[16];
    } else {
        info->sched_offset = TERN_SCHED_NONE;
    }
    return 1;
}

void tern_mail_pack(const struct tern_mail *mail, uint8_t *payload)
{
    memset(payload, 0, TERN_DATA_PAYLOAD);
    payload[0] = 2;                         /* format */
    for (unsigned i = 0; i < TERN_MAIL_NAMES; i++)
        call_put(mail->call[i], payload + 1 + 6 * i);
    payload[13] = mail->total;
}

int tern_mail_parse(const uint8_t *payload, struct tern_mail *mail)
{
    memset(mail, 0, sizeof(*mail));
    if (payload[0] != 2)
        return 0;
    for (unsigned i = 0; i < TERN_MAIL_NAMES; i++)
        mail->call[i] = call_get(payload + 1 + 6 * i);
    mail->total = payload[13];
    return 1;
}

void tern_present_pack(const struct tern_present *present, uint8_t *payload)
{
    memset(payload, 0, TERN_DATA_PAYLOAD);
    payload[0] = 4;                         /* format */
    for (unsigned i = 0; i < TERN_PRESENT_NAMES; i++) {
        call_put(present->call[i], payload + 1 + 7 * i);
        payload[7 + 7 * i] = present->call[i] != 0 ? present->quality[i] : TERN_QUALITY_UNKNOWN;
    }
    payload[15] = present->total;
}

int tern_present_parse(const uint8_t *payload, struct tern_present *present)
{
    memset(present, 0, sizeof(*present));
    if (payload[0] != 4)
        return 0;
    for (unsigned i = 0; i < TERN_PRESENT_NAMES; i++) {
        present->call[i] = call_get(payload + 1 + 7 * i);
        present->quality[i] = present->call[i] != 0 ? payload[7 + 7 * i] : TERN_QUALITY_UNKNOWN;
    }
    present->total = payload[15];
    return 1;
}

/* ---- a neighbour (format 6, §9.4) and the rooms of a station (format 7) ---- */

uint16_t tern_locator4_pack(const char *loc)
{
    if (loc == NULL)
        return 0xFFFF;
    unsigned v[4];
    for (unsigned i = 0; i < 4; i++) {
        char c = loc[i];
        if (i < 2) {
            if (c >= 'a' && c <= 'r')
                c = (char)(c - 'a' + 'A');
            if (c < 'A' || c > 'R')
                return 0xFFFF;
            v[i] = (unsigned)(c - 'A');
        } else {
            if (c < '0' || c > '9')
                return 0xFFFF;
            v[i] = (unsigned)(c - '0');
        }
    }
    return (uint16_t)(((v[0] * 18u + v[1]) * 10u + v[2]) * 10u + v[3]);
}

void tern_locator4_unpack(uint16_t v, char out[5])
{
    if (v >= 18u * 18u * 100u) {
        out[0] = '\0';
        return;
    }
    out[3] = (char)('0' + v % 10u);
    v /= 10u;
    out[2] = (char)('0' + v % 10u);
    v /= 10u;
    out[1] = (char)('A' + v % 18u);
    out[0] = (char)('A' + v / 18u);
    out[4] = '\0';
}

void tern_neighbour_pack(const struct tern_neighbour *n, uint8_t *payload)
{
    memset(payload, 0, TERN_DATA_PAYLOAD);
    payload[0] = 6;                         /* format */
    const unsigned count = n->count >= 1 && n->count <= TERN_NEIGHBOURS_MAX ? n->count : 1u;
    payload[1] = (uint8_t)((n->same_network ? 0x80u : 0u) | ((n->place & 7u) << 3)
                           | ((count - 1u) & 7u));
    call_put(n->call, payload + 2);
    const uint32_t f = n->output_100hz & 0xFFFFFFu;
    payload[8] = (uint8_t)(f >> 16);
    payload[9] = (uint8_t)(f >> 8);
    payload[10] = (uint8_t)f;
    payload[11] = (uint8_t)n->shift_100k;
    payload[12] = n->sched_offset <= 99 ? n->sched_offset : TERN_SCHED_NONE;
    payload[13] = n->modes;
    payload[14] = (uint8_t)n->balance_db;
    const uint16_t loc = tern_locator4_pack(n->locator);
    payload[15] = (uint8_t)(loc >> 8);
    payload[16] = (uint8_t)loc;
}

int tern_neighbour_parse(const uint8_t *payload, struct tern_neighbour *n)
{
    memset(n, 0, sizeof(*n));
    if (payload[0] != 6)
        return 0;
    n->same_network = (uint8_t)(payload[1] >> 7);
    n->place = (uint8_t)((payload[1] >> 3) & 7u);
    n->count = (uint8_t)((payload[1] & 7u) + 1u);
    n->call = call_get(payload + 2);
    n->output_100hz = ((uint32_t)payload[8] << 16) | ((uint32_t)payload[9] << 8) | payload[10];
    n->shift_100k = (int8_t)payload[11];
    n->sched_offset = payload[12] <= 99 ? payload[12] : TERN_SCHED_NONE;
    n->modes = payload[13];
    n->balance_db = (int8_t)payload[14];
    tern_locator4_unpack((uint16_t)((payload[15] << 8) | payload[16]), n->locator);
    return 1;
}

void tern_station_rooms_pack(const struct tern_station_rooms *r, uint8_t *payload)
{
    memset(payload, 0, TERN_DATA_PAYLOAD);
    payload[0] = 7;                         /* format */
    for (unsigned i = 0; i < TERN_STATION_ROOMS; i++) {
        payload[1 + 2 * i] = (uint8_t)(r->group[i] >> 8);
        payload[2 + 2 * i] = (uint8_t)r->group[i];
    }
}

int tern_station_rooms_parse(const uint8_t *payload, struct tern_station_rooms *r)
{
    memset(r, 0, sizeof(*r));
    if (payload[0] != 7)
        return 0;
    for (unsigned i = 0; i < TERN_STATION_ROOMS; i++)
        r->group[i] = (uint16_t)((payload[1 + 2 * i] << 8) | payload[2 + 2 * i]);
    return 1;
}

/* ---- a notice of a repeater (format 5, §9.4) ---- */

/* Length of the UTF-8 character that begins with byte c, 0 for a byte that
 * cannot begin one. */
static unsigned utf8_len(uint8_t c)
{
    if (c < 0x80)
        return 1;
    if (c >= 0xC2 && c <= 0xDF)
        return 2;
    if (c >= 0xE0 && c <= 0xEF)
        return 3;
    if (c >= 0xF0 && c <= 0xF4)
        return 4;
    return 0;
}

/* Whether the n bytes from p are one whole character: continuation bytes,
 * no overlong form of three or four bytes, no surrogate, nothing above
 * U+10FFFF. */
static int utf8_whole(const uint8_t *p, unsigned n)
{
    for (unsigned i = 1; i < n; i++)
        if ((p[i] & 0xC0) != 0x80)
            return 0;
    if (n == 3 && ((p[0] == 0xE0 && p[1] < 0xA0) || (p[0] == 0xED && p[1] >= 0xA0)))
        return 0;
    if (n == 4 && ((p[0] == 0xF0 && p[1] < 0x90) || (p[0] == 0xF4 && p[1] >= 0x90)))
        return 0;
    return 1;
}

/* text of up to `len` bytes -> out (room for TERN_NOTICE_TEXT_MAX bytes, not
 * terminated); returns the bytes written. Stops at a zero byte. Control
 * characters become spaces; a byte that is not part of a whole character
 * becomes '?', or ends the text where the character is cut off at the end. */
static size_t notice_text(const uint8_t *in, size_t len, uint8_t *out)
{
    size_t i = 0, o = 0;
    while (i < len && in[i] != 0 && o < TERN_NOTICE_TEXT_MAX) {
        const unsigned n = utf8_len(in[i]);
        if (n == 0) {
            out[o++] = '?';
            i++;
            continue;
        }
        if (i + n > len || o + n > TERN_NOTICE_TEXT_MAX) {
            /* cut off: in the input or at the 15 bytes. A broken sequence
             * that is cut off is dropped all the same */
            break;
        }
        if (n > 1 && !utf8_whole(in + i, n)) {
            out[o++] = '?';
            i++;
            continue;
        }
        if (n == 1 && (in[i] < 0x20 || in[i] == 0x7F))
            out[o++] = ' ';
        else
            for (unsigned k = 0; k < n; k++)
                out[o++] = in[i + k];
        i += n;
    }
    return o;
}

void tern_notice_pack(const struct tern_notice *notice, uint8_t *payload)
{
    memset(payload, 0, TERN_DATA_PAYLOAD);
    payload[0] = 5;                         /* format */
    payload[1] = notice->holds;
    size_t len = 0;
    while (len < sizeof(notice->text) && notice->text[len] != 0)
        len++;
    notice_text((const uint8_t *)notice->text, len, payload + 2);
}

int tern_notice_parse(const uint8_t *payload, struct tern_notice *notice)
{
    memset(notice, 0, sizeof(*notice));
    if (payload[0] != 5)
        return 0;
    notice->holds = payload[1];
    notice_text(payload + 2, TERN_NOTICE_TEXT_MAX, (uint8_t *)notice->text);
    return 1;
}

/* ---- the report of a repeater (§8.5) ---- */

void tern_repeater_report_pack(const struct tern_repeater_report *r, uint8_t *payload)
{
    memset(payload, 0, TERN_DATA_PAYLOAD);
    payload[0] = 1;                         /* format */
    payload[1] = r->quality;
    payload[2] = (uint8_t)r->level_dbm;
    payload[3] = (uint8_t)((uint16_t)r->offset_hz >> 8);
    payload[4] = (uint8_t)((uint16_t)r->offset_hz & 0xFF);
    payload[5] = (uint8_t)(r->frames >> 8);
    payload[6] = (uint8_t)(r->frames & 0xFF);
    payload[7] = (uint8_t)(r->bad >> 8);
    payload[8] = (uint8_t)(r->bad & 0xFF);
    payload[9] = (uint8_t)(r->filled >> 8);
    payload[10] = (uint8_t)(r->filled & 0xFF);
    payload[11] = (uint8_t)(r->remote >> 8);
    payload[12] = (uint8_t)(r->remote & 0xFF);
    payload[13] = r->number;
    payload[14] = (uint8_t)(((r->kind & 15u) << 4) | (r->profile & 15u));
}

int tern_repeater_report_parse(const uint8_t *payload, struct tern_repeater_report *r)
{
    memset(r, 0, sizeof(*r));
    if (payload[0] != 1)
        return 0;
    r->quality = payload[1];
    r->level_dbm = (int8_t)payload[2];
    r->offset_hz = (int16_t)(((uint16_t)payload[3] << 8) | payload[4]);
    r->frames = (uint16_t)(((uint16_t)payload[5] << 8) | payload[6]);
    r->bad = (uint16_t)(((uint16_t)payload[7] << 8) | payload[8]);
    r->filled = (uint16_t)(((uint16_t)payload[9] << 8) | payload[10]);
    r->remote = (uint16_t)(((uint16_t)payload[11] << 8) | payload[12]);
    r->number = payload[13];
    r->kind = payload[14] >> 4;
    r->profile = payload[14] & 15u;
    return 1;
}

/* ---- rooms (§9.6) ---- */

void tern_room_pack(const struct tern_room_info *room, uint8_t *payload)
{
    memset(payload, 0, TERN_DATA_PAYLOAD);
    payload[0] = 3;                         /* format */
    payload[1] = (uint8_t)(((room->place & 15u) << 4) | ((room->count ? room->count - 1u : 0u) & 15u));
    payload[2] = (uint8_t)(room->last >> 8);
    payload[3] = (uint8_t)room->last;
    payload[4] = room->run;
    for (unsigned i = 0; i < TERN_ROOM_NAME_MAX && room->name[i]; i++)
        payload[5 + i] = (uint8_t)room->name[i];
}

int tern_room_parse(const uint8_t *payload, struct tern_room_info *room)
{
    memset(room, 0, sizeof(*room));
    if (payload[0] != 3)
        return 0;
    room->place = payload[1] >> 4;
    room->count = (uint8_t)((payload[1] & 15u) + 1u);
    room->last = (uint16_t)((payload[2] << 8) | payload[3]);
    room->run = payload[4];
    memcpy(room->name, payload + 5, TERN_ROOM_NAME_MAX);
    return tern_room_group(room->name) != 0;
}

uint16_t tern_room_group(const char *name)
{
    uint8_t small[TERN_ROOM_NAME_MAX];
    size_t n = 0;
    for (; name[n]; n++) {
        char c = name[n];
        if (c >= 'A' && c <= 'Z')
            c = (char)(c - 'A' + 'a');
        if (n >= TERN_ROOM_NAME_MAX || !((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'))
            return 0;
        small[n] = (uint8_t)c;
    }
    if (n == 0)
        return 0;
    const uint16_t g = tern_crc16(small, n);
    return g == 0 ? 1 : g == 0xFFFF ? 0xFFFE : g;
}

#define TERN_ROOM_FOR_BYTES 10       /* §9.6 format 2: format, group, writer, the writer's number */

/* Is this group one of the rooms we host? */
static int hosts_room(const struct tern_svc *s, uint16_t group)
{
    for (unsigned i = 0; i < TERN_SVC_ROOMS; i++)
        if (group != 0 && s->cfg.rooms[i] == group)
            return 1;
    return 0;
}

int tern_svc_room_text(struct tern_svc *s, uint64_t host, uint16_t group, const char *text,
                       uint32_t now)
{
    const size_t len = text ? strlen(text) : 0;
    struct tern_svc_item *o = &s->out;
    if (len == 0 || len > TERN_ROOM_TEXT_MAX || group == 0 || tern_addr_is_group(host)
        || o->state != TERN_SVC_FREE)
        return -1;
    memset(o, 0, sizeof(*o));
    o->kind = TERN_KIND_ROOM_TEXT;
    o->flags = TERN_FLAG_ACK;
    /* a host is in reach or it is not: no relay. A gateway with a link that
     * offers the room hears this channel part of the time only (§9.7) */
    o->direct = s->link_heard && host == s->link_from && since(now, s->link_at) < TERN_T_LINK_KEPT
        ? TERN_ATTEMPTS_DIRECT + TERN_ATTEMPTS_RELAY_LINK : TERN_ATTEMPTS_DIRECT;
    o->format = TERN_DATA_FORMAT_LONG;
    o->data[0] = 1;                         /* format */
    o->data[1] = (uint8_t)(group >> 8);
    o->data[2] = (uint8_t)group;
    memcpy(o->data + 3, text, len);
    o->len = (uint16_t)(3 + len);
    item_blocks(o);
    o->number = tern_svc_number(s);
    o->dst = host;
    o->due = now;
    o->state = TERN_SVC_QUEUED;
    return o->number;
}

int tern_svc_room_text_for(struct tern_svc *s, uint64_t host, uint16_t group, uint64_t writer,
                           uint8_t writer_number, const char *text, uint32_t now)
{
    const size_t len = text ? strlen(text) : 0;
    struct tern_svc_item *o = &s->out;
    if (len == 0 || len > TERN_ROOM_TEXT_MAX || group == 0 || tern_addr_is_group(host)
        || writer == 0 || o->state != TERN_SVC_FREE)
        return -1;
    memset(o, 0, sizeof(*o));
    o->kind = TERN_KIND_ROOM_TEXT;
    o->flags = TERN_FLAG_ACK;
    o->direct = TERN_ATTEMPTS_DIRECT;
    o->format = TERN_DATA_FORMAT_LONG;
    o->data[0] = 2;                         /* format: written for another station */
    o->data[1] = (uint8_t)(group >> 8);
    o->data[2] = (uint8_t)group;
    call_put(writer, o->data + 3);
    o->data[9] = writer_number;
    memcpy(o->data + TERN_ROOM_FOR_BYTES, text, len);
    o->len = (uint16_t)(TERN_ROOM_FOR_BYTES + len);
    item_blocks(o);
    o->number = tern_svc_number(s);
    o->dst = host;
    o->due = now;
    o->state = TERN_SVC_QUEUED;
    return o->number;
}

int tern_svc_room_copy(struct tern_svc *s, uint16_t group, uint8_t run, uint16_t seq,
                       uint64_t writer, uint8_t writer_number, uint32_t time, const char *text,
                       uint32_t now)
{
    const size_t len = text ? strlen(text) : 0;
    struct tern_svc_item *o = &s->out;
    if (len == 0 || len > TERN_ROOM_TEXT_MAX || group == 0 || o->state != TERN_SVC_FREE)
        return -1;
    memset(o, 0, sizeof(*o));
    o->kind = TERN_KIND_ROOM_COPY;
    o->direct = 1;                          /* once: what is missed is asked for */
    o->format = TERN_DATA_FORMAT_LONG;
    o->data[0] = 1;                         /* format */
    o->data[1] = run;
    o->data[2] = (uint8_t)(seq >> 8);
    o->data[3] = (uint8_t)seq;
    call_put(writer, o->data + 4);
    o->data[10] = writer_number;
    o->data[11] = (uint8_t)(time >> 24);
    o->data[12] = (uint8_t)(time >> 16);
    o->data[13] = (uint8_t)(time >> 8);
    o->data[14] = (uint8_t)time;
    memcpy(o->data + 15, text, len);
    o->len = (uint16_t)(15 + len);
    item_blocks(o);
    o->number = tern_svc_number(s);
    o->dst = tern_addr_from_group(group);
    o->due = now;
    o->state = TERN_SVC_QUEUED;
    return o->number;
}

int tern_svc_room_request(struct tern_svc *s, uint64_t host, uint16_t group, uint8_t run,
                          uint16_t first, uint16_t last, uint32_t now, uint32_t delay_ms)
{
    const uint8_t number = tern_svc_number(s);
    struct tern_svc_job *j = job_add(s, TERN_KIND_ROOM_REQUEST, 0, number, host, now + delay_ms,
                                     ACCESS_BACKOFF);
    if (j == NULL)
        return -1;
    j->count = 1;
    j->payload[0] = 1;                      /* format */
    j->payload[1] = (uint8_t)(group >> 8);
    j->payload[2] = (uint8_t)group;
    j->payload[3] = (uint8_t)(first >> 8);
    j->payload[4] = (uint8_t)first;
    j->payload[5] = (uint8_t)(last >> 8);
    j->payload[6] = (uint8_t)last;
    j->payload[7] = run;
    return number;
}

int tern_svc_beacon_present(struct tern_svc *s, uint32_t now, uint32_t delay_ms,
                            const struct tern_info *info, const struct tern_mail *mail,
                            const struct tern_present *present,
                            const struct tern_room_info *room, unsigned rooms, unsigned *taken,
                            uint8_t flags)
{
    return tern_svc_beacon_notice(s, now, delay_ms, info, mail, present, NULL, room, rooms, taken,
                                  flags);
}

int tern_svc_beacon_notice(struct tern_svc *s, uint32_t now, uint32_t delay_ms,
                           const struct tern_info *info, const struct tern_mail *mail,
                           const struct tern_present *present,
                           const struct tern_notice *notice,
                           const struct tern_room_info *room, unsigned rooms, unsigned *taken,
                           uint8_t flags)
{
    const uint8_t number = tern_svc_number(s);
    struct tern_svc_job *j = job_add(s, TERN_KIND_BEACON, flags, number, TERN_ADDR_ALL,
                                     now + delay_ms, ACCESS_BACKOFF);
    if (taken != NULL)
        *taken = 0;
    if (j == NULL)
        return -1;
    if (info != NULL) {
        /* the frames stand on their own: each tells by its first byte what it is */
        tern_info_pack(info, j->payload);
        j->count = 1;
        if (mail != NULL)
            tern_mail_pack(mail, j->payload + TERN_DATA_PAYLOAD * j->count++);
        if (present != NULL && j->count < TERN_SVC_JOB_FRAMES)
            tern_present_pack(present, j->payload + TERN_DATA_PAYLOAD * j->count++);
        if (notice != NULL && j->count < TERN_SVC_JOB_FRAMES)
            tern_notice_pack(notice, j->payload + TERN_DATA_PAYLOAD * j->count++);
        for (unsigned i = 0; room != NULL && i < rooms && j->count < TERN_SVC_JOB_FRAMES; i++) {
            tern_room_pack(&room[i], j->payload + TERN_DATA_PAYLOAD * j->count++);
            if (taken != NULL)
                (*taken)++;
        }
    }
    return number;
}

int tern_svc_beacon_list(struct tern_svc *s, uint32_t now, uint32_t delay_ms,
                         const struct tern_info *info, const struct tern_mail *mail,
                         const struct tern_room_info *room, unsigned rooms, unsigned *taken,
                         uint8_t flags)
{
    return tern_svc_beacon_present(s, now, delay_ms, info, mail, NULL, room, rooms, taken, flags);
}

int tern_svc_beacon_rooms(struct tern_svc *s, uint32_t now, uint32_t delay_ms,
                          const struct tern_info *info, const struct tern_mail *mail,
                          const struct tern_room_info *room, uint8_t flags)
{
    return tern_svc_beacon_list(s, now, delay_ms, info, mail, room, room != NULL ? 1 : 0, NULL,
                                flags);
}

int tern_svc_beacon_mail(struct tern_svc *s, uint32_t now, uint32_t delay_ms,
                         const struct tern_info *info, const struct tern_mail *mail,
                         uint8_t flags)
{
    return tern_svc_beacon_rooms(s, now, delay_ms, info, mail, NULL, flags);
}

int tern_svc_beacon(struct tern_svc *s, uint32_t now, uint32_t delay_ms,
                    const struct tern_info *info, uint8_t flags)
{
    return tern_svc_beacon_mail(s, now, delay_ms, info, NULL, flags);
}

int tern_svc_beacon_frames(struct tern_svc *s, uint64_t dst, uint32_t now, uint32_t delay_ms,
                           const uint8_t *frames, unsigned n, uint8_t flags)
{
    if (n > TERN_SVC_JOB_FRAMES || (n > 0 && frames == NULL))
        return -1;
    const uint8_t number = tern_svc_number(s);
    struct tern_svc_job *j = job_add(s, TERN_KIND_BEACON, flags, number, dst, now + delay_ms,
                                     ACCESS_BACKOFF);
    if (j == NULL)
        return -1;
    if (n > 0)
        memcpy(j->payload, frames, (size_t)n * TERN_DATA_PAYLOAD);
    j->count = (uint8_t)n;
    return number;
}

/* A beacon without frames to one address; profile: what its head names in
 * that field (§5.2) */
static int beacon_plain(struct tern_svc *s, uint64_t dst, uint32_t now, uint32_t delay_ms,
                        uint8_t profile)
{
    const uint8_t number = tern_svc_number(s);
    struct tern_svc_job *j = job_add(s, TERN_KIND_BEACON, 0, number, dst, now + delay_ms,
                                     ACCESS_BACKOFF);
    if (j == NULL)
        return -1;
    j->profile = profile;
    return number;
}

int tern_svc_beacon_to(struct tern_svc *s, uint64_t dst, uint32_t now, uint32_t delay_ms)
{
    return beacon_plain(s, dst, now, delay_ms, 0);
}

int tern_svc_presence(struct tern_svc *s, uint64_t dst, uint32_t now, uint32_t delay_ms,
                      unsigned interval)
{
    /* the field tells how often only in a beacon addressed to a repeater (§5.2) */
    if (interval >= TERN_PRESENCE_CODES || tern_addr_is_group(dst))
        return -1;
    return beacon_plain(s, dst, now, delay_ms, (uint8_t)interval);
}

int tern_svc_report(struct tern_svc *s, uint64_t dst, uint32_t now,
                    const struct tern_repeater_report *report, uint8_t flags)
{
    if (report == NULL || tern_addr_is_group(dst))
        return -1;
    /* nobody answers a report and nobody passes it on (§10.10) */
    flags = (uint8_t)(flags & ~(TERN_FLAG_RELAY | TERN_FLAG_HOPS_MASK | TERN_FLAG_ACK));
    const uint8_t number = tern_svc_number(s);
    struct tern_svc_job *j = job_add(s, TERN_KIND_REPORT, flags, number, dst, now, ACCESS_ANSWER);
    if (j == NULL)
        return -1;
    j->count = 1;
    tern_repeater_report_pack(report, j->payload);
    return number;
}

int tern_svc_query(struct tern_svc *s, uint64_t dst, uint32_t now)
{
    const uint8_t number = tern_svc_number(s);
    /* asked by hand: goes out once the channel is free, without back-off (§8.4) */
    if (job_add(s, TERN_KIND_QUERY, 0, number, dst, now, ACCESS_FREE) == NULL)
        return -1;
    /* a gateway with a link hears this channel part of the time only: the
     * same question again, so that it falls into one of its visits (§9.7) */
    s->ask_left = s->link_heard && since(now, s->link_at) < TERN_T_LINK_KEPT ? TERN_QUERY_COPIES_LINK - 1 : 0;
    s->ask_number = number;
    s->ask_dst = dst;
    s->ask_due = now + rnd(s, TERN_T_COPY_LINK_MIN, TERN_T_COPY_LINK_MAX);
    return number;
}

int tern_svc_pending(const struct tern_svc *s)
{
    if (s->out.state != TERN_SVC_FREE || s->relay.state != TERN_SVC_FREE || s->sending)
        return 1;
    for (unsigned i = 0; i < TERN_SVC_JOBS; i++)
        if (s->job[i].used)
            return 1;
    return 0;
}

/* ---- receiving ---- */

static int data_kind(uint8_t kind)
{
    return kind == TERN_KIND_TEXT || kind == TERN_KIND_MESSAGE || kind == TERN_KIND_ANSWER
           || kind == TERN_KIND_REPEAT || kind == TERN_KIND_DATA || kind == TERN_KIND_BEACON
           || kind == TERN_KIND_ROOM_TEXT || kind == TERN_KIND_ROOM_COPY
           || kind == TERN_KIND_ROOM_REQUEST || kind == TERN_KIND_REPORT;
}

static int in_is(const struct tern_svc_in *in, const struct tern_head *h)
{
    return in->open == 1 && in->head.src == h->src && in->head.number == h->number
           && in->head.kind == h->kind && in->head.count == h->count;
}

static int in_complete(const struct tern_svc_in *in)
{
    for (unsigned b = 0; b < in->head.count; b++)
        if (!bit_get(in->have, b))
            return 0;
    return in->head.count > 0;
}

/* Bytes per block of a transmission with DATA frames: its head names the
 * format (§5.2) */
static unsigned head_payload(const struct tern_head *h)
{
    return tern_data_payload(h->profile);
}

static int in_fits(const struct tern_svc_in *in, unsigned count, unsigned payload)
{
    return payload > 0 && count <= TERN_SVC_BLOCKS_MAX
           && (size_t)count * payload < sizeof(in->data);
}

static void in_open(struct tern_svc *s, const struct tern_head *h, uint32_t now)
{
    struct tern_svc_in *in = &s->in;
    const unsigned payload = head_payload(h);
    if (in_is(in, h) && in->payload == payload) {   /* a repeat: keep the blocks we have */
        in->head = *h;
        in->at = now;
        return;
    }
    if (in->open == 2 && in->payload == payload && in_fits(in, h->count, payload)
        && since(now, in->at) <= TERN_T_ORPHAN) {
        /* blocks of this transmission came before any head of it (the head
         * frames were lost, this is the END frame's): they are its blocks,
         * unless one of them lies beyond its count */
        int fits = 1;
        for (unsigned b = h->count; b < TERN_SVC_BLOCKS_MAX; b++)
            if (bit_get(in->have, b))
                fits = 0;
        if (fits) {
            in->open = 1;
            in->adopted = 1;
            in->head = *h;
            in->at = now;
            return;
        }
    }
    memset(in, 0, sizeof(*in));
    if (!in_fits(in, h->count, payload))
        return;                     /* longer than this build accepts */
    in->open = 1;
    in->payload = (uint8_t)payload;
    in->head = *h;
    in->at = now;
}

/* Ask the sender for the blocks that are missing (§8.3) */
static void ask_repeat(struct tern_svc *s, const struct tern_head *h, uint32_t now)
{
    struct tern_svc_in *in = &s->in;
    if (in->adopted) {
        /* blocks kept before its head and still not all there: they may be
         * of another transmission that overlapped this one. Not to be mixed
         * with what comes again, so all of it is asked for. */
        memset(in->have, 0, sizeof(in->have));
        memset(in->data, 0, sizeof(in->data));
        in->adopted = 0;
    }
    struct tern_svc_job *j = job_add(s, TERN_KIND_REPEAT, 0, h->number, h->src,
                                     now + rnd(s, TERN_T_ACK_MIN, TERN_T_ACK_MAX),
                                     ACCESS_ANSWER);
    if (j == NULL)
        return;
    j->count = h->count > 128 ? 2 : 1;
    j->payload[0] = 1;
    j->payload[TERN_DATA_PAYLOAD] = 1;
    for (unsigned b = 0; b < h->count; b++) {
        if (bit_get(in->have, b))
            continue;
        uint8_t *map = b < 128 ? j->payload + 1 : j->payload + TERN_DATA_PAYLOAD + 1;
        bit_set(map, b % 128);
    }
}

static int queue_relay(struct tern_svc *s, uint8_t kind, uint64_t dst, unsigned hops,
                       uint64_t origin, uint8_t onum, const char *text, uint32_t due, uint32_t now)
{
    struct tern_svc_item *r = &s->relay;
    const size_t tlen = strlen(text);
    const size_t len = TERN_SVC_ORIGIN_BYTES + tlen;
    if (len > TERN_SVC_DATA_MAX)
        return -1;
    memset(r, 0, sizeof(*r));
    r->kind = kind;
    r->format = TERN_DATA_FORMAT_LONG;
    r->flags = (uint8_t)(TERN_FLAG_RELAY | TERN_FLAG_RELAYED | (hops << TERN_FLAG_HOPS_SHIFT)
                         | (kind == TERN_KIND_MESSAGE ? TERN_FLAG_ACK : 0));
    r->dst = dst;
    r->origin = origin;
    r->origin_number = onum;
    call_put(origin, r->data);
    r->data[6] = onum;
    memcpy(r->data + TERN_SVC_ORIGIN_BYTES, text, tlen);
    r->len = (uint16_t)len;
    item_blocks(r);
    r->number = tern_svc_number(s);
    r->direct = kind == TERN_KIND_MESSAGE ? TERN_RELAY_ATTEMPTS : 1;
    r->due = due;
    r->state = TERN_SVC_QUEUED;
    seen_add(s, origin, onum, SEEN_RELAYED, now);
    return r->number;
}

static void make_relay(struct tern_svc *s, const struct tern_head *h, uint64_t origin,
                       uint8_t onum, const char *text, uint32_t now)
{
    queue_relay(s, h->kind, h->dst, hops_left(h->flags) - 1u, origin, onum, text,
                now + rnd(s, TERN_T_RELAY_MIN, TERN_T_RELAY_MAX), now);
}

int tern_svc_relay_far(struct tern_svc *s, uint64_t dst, uint64_t origin, uint8_t origin_number,
                       const char *text, uint32_t now)
{
    int number;
    if (text == NULL || text[0] == 0 || origin == 0 || tern_addr_is_group(dst)
        || s->relay.state != TERN_SVC_FREE || s->sending == SRC_RELAY)
        return -1;
    /* the copy waits for a free channel like an answer does: its origin's attempts go on meanwhile */
    number = queue_relay(s, TERN_KIND_MESSAGE, dst, 0, origin, origin_number, text,
                         now + rnd(s, TERN_T_ACK_MIN, TERN_T_ACK_MAX), now);
    if (number >= 0)
        s->relay.far = 1;
    return number;
}

int tern_svc_relay_text_far(struct tern_svc *s, uint64_t dst, uint64_t origin,
                            uint8_t origin_number, const char *text, uint32_t now)
{
    int number;
    if (text == NULL || text[0] == 0 || origin == 0 || s->relay.state != TERN_SVC_FREE
        || s->sending == SRC_RELAY)
        return -1;
    number = queue_relay(s, TERN_KIND_TEXT, dst, 0, origin, origin_number, text,
                         now + rnd(s, TERN_T_ACK_MIN, TERN_T_ACK_MAX), now);
    if (number >= 0)
        s->relay.far = 1;
    return number;
}

int tern_svc_hold(struct tern_svc *s, uint64_t origin, uint8_t number, uint32_t due)
{
    return job_add(s, TERN_KIND_ACK, TERN_FLAG_HELD, number, origin, due, ACCESS_ANSWER) != NULL
        ? 0 : -1;
}

int tern_svc_pass_ack(struct tern_svc *s, uint64_t origin, uint8_t number, uint32_t now)
{
    return job_add(s, TERN_KIND_ACK, TERN_FLAG_RELAYED, number, origin,
                   now + rnd(s, TERN_T_ACK_MIN, TERN_T_ACK_MAX), ACCESS_FREE) != NULL ? 0 : -1;
}

/* A message (kind 3) or text (kind 2) ended */
static void on_text(struct tern_svc *s, const struct tern_head *h, uint8_t quality,
                    uint32_t now, tern_svc_cb cb, void *user)
{
    struct tern_svc_in *in = &s->in;
    struct tern_svc_item *r = &s->relay;
    const int mine = in_is(in, h);
    /* a message to us with an ack wanted is never made of blocks kept before
     * its head (§9.1): they may be of another transmission that overlapped
     * it, both heads lost. All of it is asked for again instead. */
    const int unsure = mine && in->adopted && (h->flags & TERN_FLAG_ACK) && h->dst == s->cfg.call;
    int complete = mine && in_complete(in) && !unsure;
    const int relayed = (h->flags & TERN_FLAG_RELAYED) != 0;
    uint64_t origin = h->src;
    uint8_t onum = h->number;
    const char *text = (const char *)in->data;
    int origin_known = 1;

    if (mine)
        in->data[(size_t)in->head.count * in->payload] = 0;
    if (relayed) {
        origin_known = mine && bit_get(in->have, 0);
        if (origin_known) {
            origin = call_get(in->data);
            onum = in->data[6];
            text = (const char *)in->data + TERN_SVC_ORIGIN_BYTES;
            if (origin == 0 || tern_addr_is_group(origin)) {
                /* no station: not a copy of anything, but blocks that do not belong together */
                in->open = 0;
                return;
            }
        }
    }

    /* §9.1.1 step 2: our waiting copy against what was just heard */
    if (r->state == TERN_SVC_QUEUED && r->attempt == 0 && !r->far && origin_known
        && origin == r->origin && onum == r->origin_number && h->kind == r->kind) {
        if (relayed)
            r->state = TERN_SVC_FREE;       /* another relay was first */
        else
            r->due = now + rnd(s, TERN_T_RELAY_MIN, TERN_T_RELAY_MAX);
    }
    if (origin_known && origin == s->cfg.call) {
        /* a relay's copy of our own text or message: nothing to show, but
         * the operator may want to know that it went further */
        struct tern_svc_ev ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = TERN_SVC_EV_RELAYED;
        ev.via = h->src;
        ev.to = h->dst;
        ev.kind = h->kind;
        ev.number = onum;
        ev.quality = quality;
        emit(cb, user, &ev);
        if (mine)
            in->open = 0;
        return;
    }

    if (h->kind == TERN_KIND_MESSAGE && h->dst == s->cfg.call) {
        if (complete) {
            if (!seen_has(s, origin, onum, SEEN_SHOWN, now)) {
                struct tern_svc_ev ev;
                memset(&ev, 0, sizeof(ev));
                ev.type = TERN_SVC_EV_MESSAGE;
                ev.from = origin;
                ev.to = h->dst;
                ev.via = relayed ? h->src : 0;
                ev.kind = h->kind;
                ev.number = onum;
                ev.flags = h->flags;
                ev.text = text;
                ev.for_us = 1;
                ev.quality = quality;
                emit(cb, user, &ev);
                seen_add(s, origin, onum, SEEN_SHOWN, now);
            }
            if (h->flags & TERN_FLAG_ACK)
                job_add(s, TERN_KIND_ACK, 0, h->number, h->src,
                        now + rnd(s, TERN_T_ACK_MIN, TERN_T_ACK_MAX), ACCESS_ANSWER);
            in->open = 0;
        } else if (mine && (h->flags & TERN_FLAG_ACK)) {
            ask_repeat(s, h, now);
        }
        return;
    }

    if (!complete) {
        if (mine)
            in->open = 0;                   /* nobody repeats this for us */
        return;
    }

    const int group = tern_addr_is_group(h->dst);
    if (!seen_has(s, origin, onum, SEEN_SHOWN, now)) {
        struct tern_svc_ev ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = TERN_SVC_EV_MESSAGE;
        ev.from = origin;
        ev.to = h->dst;
        ev.via = relayed ? h->src : 0;
        ev.kind = h->kind;
        ev.number = onum;
        ev.flags = h->flags;
        ev.text = text;
        ev.for_us = group;
        ev.quality = quality;
        emit(cb, user, &ev);
        seen_add(s, origin, onum, SEEN_SHOWN, now);
    }
    /* relay it? §9.1.1, §9.2 */
    if (s->cfg.relay && (h->flags & TERN_FLAG_RELAY) && hops_left(h->flags) > 0
        && r->state == TERN_SVC_FREE
        /* a relayed copy of a known pair never again (loop protection); a
         * text only once, its sender repeats it without being asked */
        && !((relayed || h->kind == TERN_KIND_TEXT)
             && seen_has(s, origin, onum, SEEN_RELAYED, now)))
        make_relay(s, h, origin, onum, text, now);
    in->open = 0;
}

static void on_ack(struct tern_svc *s, const struct tern_head *h, uint32_t now, tern_svc_cb cb,
                   void *user)
{
    struct tern_svc_item *o = &s->out, *r = &s->relay;
    const int passed = (h->flags & TERN_FLAG_RELAYED) != 0;

    if (h->dst == s->cfg.call) {
        if (o->state != TERN_SVC_FREE && (o->flags & TERN_FLAG_ACK) && h->number == o->number
            && ((passed && o->kind == TERN_KIND_MESSAGE) || h->src == o->dst)) {
            finish(s, o, TERN_SVC_DELIVERED, passed ? h->src : 0, cb, user);
            return;
        }
        if (o->state != TERN_SVC_FREE && o->kind == TERN_KIND_MESSAGE && (o->flags & TERN_FLAG_ACK)
            && h->number == o->number && (h->flags & TERN_FLAG_HELD) && !passed) {
            /* a repeater took it over (§10.8): it is in good hands, our attempts end */
            finish(s, o, TERN_SVC_HELD, h->src, cb, user);
            return;
        }
        if (r->state != TERN_SVC_FREE && r->far && r->kind == TERN_KIND_MESSAGE && !passed
            && (h->flags & TERN_FLAG_HELD) && h->number == r->number) {
            /* a gateway's copy: a repeater took it over and reports later (§10.8) */
            finish(s, r, TERN_SVC_HELD, h->src, cb, user);
            return;
        }
        if (passed && !(h->flags & TERN_FLAG_HELD)) {
            /* no message of ours waits for this ack: a repeater reports one it held (§10.8) */
            struct tern_svc_ev ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = TERN_SVC_EV_REPORT;
            ev.from = h->src;
            ev.via = h->src;
            ev.number = h->number;
            emit(cb, user, &ev);
            return;
        }
        if (r->state != TERN_SVC_FREE && r->kind == TERN_KIND_MESSAGE && !passed
            && h->src == r->dst && h->number == r->number) {
            if (r->far) {
                /* ... which is on the other channel: the gateway does that there (§9.7) */
                finish(s, r, TERN_SVC_DELIVERED, 0, cb, user);
                return;
            }
            /* our copy arrived: tell the origin (§9.1.1 step 5) */
            job_add(s, TERN_KIND_ACK, TERN_FLAG_RELAYED, r->origin_number, r->origin,
                    now + rnd(s, TERN_T_ACK_MIN, TERN_T_ACK_MAX), ACCESS_ANSWER);
            r->state = TERN_SVC_FREE;
        }
        return;
    }

    if (!passed) {
        /* The destination answered the sender itself while our copy waits:
         * pass the ack on instead (§9.1.1 step 2) */
        if (r->state == TERN_SVC_QUEUED && r->attempt == 0 && !r->far
            && r->kind == TERN_KIND_MESSAGE
            && h->src == r->dst && h->dst == r->origin && h->number == r->origin_number) {
            struct tern_svc_job *j = job_add(s, TERN_KIND_ACK, TERN_FLAG_RELAYED,
                                             r->origin_number, r->origin,
                                             now + rnd(s, TERN_T_RELAY_MIN, TERN_T_RELAY_MAX),
                                             ACCESS_FREE);
            if (j != NULL)
                j->passed_ack = 1;
            r->state = TERN_SVC_FREE;
        }
        return;
    }
    /* another relay passed this ack on: ours is not needed any more */
    for (unsigned i = 0; i < TERN_SVC_JOBS; i++) {
        struct tern_svc_job *j = &s->job[i];
        if (j->used && j->passed_ack && j->dst == h->dst && j->number == h->number
            && s->sending != SRC_JOB + (int)i)
            j->used = 0;
    }
}

static void on_repeat(struct tern_svc *s, const struct tern_head *h, uint32_t now,
                      tern_svc_cb cb, void *user)
{
    struct tern_svc_in *in = &s->in;
    struct tern_svc_item *o = &s->out, *r = &s->relay, *it = NULL;

    /* the destination of a message we want to relay asks its sender for
     * blocks: let the two finish first (§9.1.1 step 2) */
    if (r->state == TERN_SVC_QUEUED && r->attempt == 0 && h->src == r->dst
        && h->dst == r->origin && h->number == r->origin_number)
        r->due = now + rnd(s, TERN_T_RELAY_MIN, TERN_T_RELAY_MAX);

    if (h->dst != s->cfg.call || !in_is(in, h) || !in_complete(in))
        return;
    in->open = 0;
    if (in->data[0] != 1)
        return;
    if (o->state != TERN_SVC_FREE && (o->flags & TERN_FLAG_ACK) && h->src == o->dst
        && h->number == o->number)
        it = o;
    else if (r->state != TERN_SVC_FREE && r->kind == TERN_KIND_MESSAGE && h->src == r->dst
             && h->number == r->number)
        it = r;
    if (it == NULL)
        return;
    if (it->attempt >= it->direct + it->relayed) {
        finish(s, it, TERN_SVC_FAILED, 0, cb, user);
        return;
    }
    memset(it->resend, 0, sizeof(it->resend));
    it->resend_any = 0;
    for (unsigned b = 0; b < it->count; b++) {
        const uint8_t *map = b < 128 ? in->data + 1 : in->data + TERN_DATA_PAYLOAD + 1;
        if (b >= 128 && h->count < 2)
            break;
        if (bit_get(map, b % 128)) {
            bit_set(it->resend, b);
            it->resend_any = 1;
        }
    }
    it->state = TERN_SVC_QUEUED;
    it->due = now + rnd(s, TERN_T_ACK_MIN, TERN_T_ACK_MAX);
    it->waiting_since = 0;
}

/* A data segment or datagram (kind 9) ended, §9.5 */
static void on_data(struct tern_svc *s, const struct tern_head *h, uint8_t quality,
                    uint32_t now, tern_svc_cb cb, void *user)
{
    struct tern_svc_in *in = &s->in;
    const int reliable = (h->flags & TERN_FLAG_ACK) != 0;
    const int to_us = h->dst == s->cfg.call;
    if (!in_is(in, h))
        return;
    if (reliable ? !to_us : !(to_us || tern_addr_is_group(h->dst))) {
        in->open = 0;                       /* somebody else's */
        return;
    }
    /* a port we do not serve gets no answer, also no repeat request; nor
     * does a station other than the one our port is tied to */
    if ((bit_get(in->have, 0) && !((s->cfg.data_ports >> (in->data[0] >> 4)) & 1))
        || (reliable && s->cfg.data_peer != 0 && h->src != s->cfg.data_peer)) {
        in->open = 0;
        return;
    }
    if (!in_complete(in)) {
        if (reliable)
            ask_repeat(s, h, now);          /* the blocks we have are kept */
        else
            in->open = 0;
        return;
    }
    const size_t total = (size_t)h->count * in->payload;
    const unsigned port = in->data[0] >> 4, pad = in->data[2];
    const uint8_t first = in->data[0] & 1, seq = in->data[1];
    in->open = 0;
    if (total < (size_t)TERN_DATA_HEADER + pad)
        return;
    struct tern_svc_ev ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = TERN_SVC_EV_DATA;
    ev.from = h->src;
    ev.to = h->dst;
    ev.number = h->number;
    ev.quality = quality;
    ev.data = in->data + TERN_DATA_HEADER;
    ev.len = (uint16_t)(total - TERN_DATA_HEADER - pad);
    ev.port = (uint8_t)port;
    ev.seq = seq;
    ev.reliable = (uint8_t)reliable;
    ev.for_us = 1;
    if (!reliable) {
        if (seen_has(s, h->src, h->number, SEEN_SHOWN, now))
            return;
        seen_add(s, h->src, h->number, SEEN_SHOWN, now);
        emit(cb, user, &ev);
        return;
    }
    job_add(s, TERN_KIND_ACK, 0, h->number, h->src,
            now + rnd(s, TERN_T_ACK_MIN, TERN_T_ACK_MAX), ACCESS_ANSWER);
    struct tern_svc_link *l = link_get(s, h->src, port);
    if (l->rx_open && h->number == l->rx_last_number && seq == l->rx_last_seq)
        return;                             /* a copy: our ack was lost */
    ev.first = first;
    ev.gap = (uint8_t)(!first && l->rx_open && seq != l->rx_expect);
    l->rx_open = 1;
    l->rx_expect = (uint8_t)(seq + 1u);
    l->rx_last_seq = seq;
    l->rx_last_number = h->number;
    emit(cb, user, &ev);
}

static void on_query(struct tern_svc *s, const struct tern_head *h, uint8_t quality,
                     uint32_t now)
{
    if (!s->cfg.answer || !(h->dst == s->cfg.call || tern_addr_is_group(h->dst)))
        return;
    /* the same question again (§9.7): answered once */
    if (seen_has(s, h->src, h->number, SEEN_ANSWERED, now))
        return;
    struct tern_svc_job *j = job_add(s, TERN_KIND_ANSWER, 0, h->number, h->src,
                                     now + TERN_T_ANSWER, ACCESS_BACKOFF);
    if (j == NULL)
        return;
    seen_add(s, h->src, h->number, SEEN_ANSWERED, now);
    j->count = 1;
    const struct tern_report report = { .quality = quality, .rssi = s->rssi,
                                        .carrier_hz = s->carrier_hz, .battery = s->battery,
                                        .impl = s->cfg.impl, .hardware = s->cfg.hardware,
                                        .release = s->cfg.release, .services = s->cfg.services };
    tern_report_pack(&report, j->payload);
}

static void on_answer(struct tern_svc *s, const struct tern_head *h, uint8_t quality,
                      tern_svc_cb cb, void *user)
{
    struct tern_svc_in *in = &s->in;
    if (!in_is(in, h))
        return;
    struct tern_report report;
    if (h->dst == s->cfg.call && s->ask_left && h->number == s->ask_number && h->src == s->link_from)
        s->ask_left = 0;            /* the gateway has the question (§9.7): no more copies */
    if (h->dst == s->cfg.call && in_complete(in) && tern_report_parse(in->data, &report)) {
        struct tern_svc_ev ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = TERN_SVC_EV_ANSWER;
        ev.from = h->src;
        ev.number = h->number;
        ev.quality = quality;
        ev.their_quality = report.quality;
        ev.their_rssi = report.rssi;
        ev.their_carrier = report.carrier_hz;
        ev.battery = report.battery;
        ev.their_impl = report.impl;
        ev.their_hardware = report.hardware;
        ev.their_release = report.release;
        ev.their_services = report.services;
        emit(cb, user, &ev);
    }
    in->open = 0;
}

/* A beacon with station information (§9.4) */
static void on_beacon(struct tern_svc *s, const struct tern_head *h, uint8_t quality,
                      tern_svc_cb cb, void *user)
{
    struct tern_svc_in *in = &s->in;
    if (!in_is(in, h))
        return;
    struct tern_svc_ev ev;
    memset(&ev, 0, sizeof(ev));
    /* The frames stand on their own (§9.4): either is used without the other */
    if (in->head.count >= 1 && bit_get(in->have, 0))
        ev.info_known = (uint8_t)tern_info_parse(in->data, &ev.info);
    if (ev.info_known && (ev.info.flags & TERN_INFO_LINK) && h->src != s->cfg.call) {
        s->link_at = s->run_now;
        s->link_heard = 1;
        s->link_from = h->src;
    }
    /* the others: frames that tell by their first byte what they are. A
     * beacon may name more than one room or neighbour: each further one is
     * an event of its own, with that frame alone. A station's beacon may
     * begin with the rooms it follows (format 7) in place of format 1. */
    struct tern_room_info more[TERN_SVC_JOB_FRAMES];
    struct tern_neighbour more_n[TERN_SVC_JOB_FRAMES];
    unsigned extra = 0, extra_n = 0;
    for (unsigned f = 0; f < in->head.count && f < TERN_SVC_JOB_FRAMES; f++) {
        const uint8_t *frame = in->data + (size_t)f * TERN_DATA_PAYLOAD;
        if (!bit_get(in->have, f) || frame[0] == 1)
            continue;
        if (frame[0] == 6 && !ev.neighbour_known)
            ev.neighbour_known = (uint8_t)tern_neighbour_parse(frame, &ev.neighbour);
        else if (frame[0] == 6 && tern_neighbour_parse(frame, &more_n[extra_n]))
            extra_n++;
        else if (frame[0] == 7)
            ev.station_rooms_known = (uint8_t)tern_station_rooms_parse(frame, &ev.station_rooms);
        else if (frame[0] == 2)
            ev.mail_known = (uint8_t)tern_mail_parse(frame, &ev.mail);
        else if (frame[0] == 4)
            ev.present_known = (uint8_t)tern_present_parse(frame, &ev.present);
        else if (frame[0] == 5)
            ev.notice_known = (uint8_t)tern_notice_parse(frame, &ev.notice);
        else if (frame[0] == 3 && !ev.room_known)
            ev.room_known = (uint8_t)tern_room_parse(frame, &ev.room);
        else if (frame[0] == 3 && tern_room_parse(frame, &more[extra]))
            extra++;
    }
    ev.type = TERN_SVC_EV_INFO;
    ev.from = h->src;
    ev.number = h->number;
    ev.flags = h->flags;
    ev.quality = quality;
    if (ev.info_known || ev.mail_known || ev.room_known || ev.present_known ||
        ev.notice_known || ev.neighbour_known || ev.station_rooms_known)
        emit(cb, user, &ev);
    ev.info_known = ev.mail_known = ev.present_known = ev.notice_known = 0;
    ev.neighbour_known = ev.station_rooms_known = 0;
    for (unsigned i = 0; i < extra; i++) {
        ev.room_known = 1;
        ev.room = more[i];
        emit(cb, user, &ev);
    }
    ev.room_known = 0;
    for (unsigned i = 0; i < extra_n; i++) {
        ev.neighbour_known = 1;
        ev.neighbour = more_n[i];
        emit(cb, user, &ev);
    }
    in->open = 0;
}

/* A text for a room ended (kind 10, §9.6): we are its host or it is not ours */
static void on_room_text(struct tern_svc *s, const struct tern_head *h, uint8_t quality,
                         uint32_t now, tern_svc_cb cb, void *user)
{
    struct tern_svc_in *in = &s->in;
    if (!in_is(in, h))
        return;
    if (h->dst != s->cfg.call) {
        in->open = 0;                       /* for another host */
        return;
    }
    /* the first block names the room: one we do not host gets no answer at all */
    if (bit_get(in->have, 0)
        && ((in->data[0] != 1 && in->data[0] != 2)
            || !hosts_room(s, (uint16_t)((in->data[1] << 8) | in->data[2])))) {
        in->open = 0;
        return;
    }
    if (!in_complete(in)) {
        ask_repeat(s, h, now);              /* the blocks we have are kept */
        return;
    }
    in->data[(size_t)in->head.count * in->payload] = 0;
    if (!seen_has(s, h->src, h->number, SEEN_SHOWN, now)) {
        struct tern_svc_ev ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = TERN_SVC_EV_ROOM_TEXT;
        ev.from = h->src;
        ev.to = h->dst;
        ev.kind = h->kind;
        ev.number = h->number;
        ev.group = (uint16_t)((in->data[1] << 8) | in->data[2]);
        ev.text = (const char *)in->data + 3;
        ev.writer = h->src;
        ev.writer_number = h->number;
        if (in->data[0] == 2) {
            /* a gateway wrote it for a station on its other channel (§9.7) */
            ev.writer = call_get(in->data + 3);
            ev.writer_number = in->data[9];
            ev.text = (const char *)in->data + TERN_ROOM_FOR_BYTES;
        }
        ev.for_us = 1;
        ev.quality = quality;
        if (ev.writer != 0 && ev.text[0] != 0)
            emit(cb, user, &ev);
        seen_add(s, h->src, h->number, SEEN_SHOWN, now);
    }
    /* every copy is acknowledged: the ack says that the room has the text */
    job_add(s, TERN_KIND_ACK, 0, h->number, h->src, now + rnd(s, TERN_T_ACK_MIN, TERN_T_ACK_MAX),
            ACCESS_ANSWER);
    in->open = 0;
}

/* A host handed a text out (kind 11), or a radio asked a host for texts (kind 12) */
static void on_room_copy(struct tern_svc *s, const struct tern_head *h, uint8_t quality,
                         tern_svc_cb cb, void *user)
{
    struct tern_svc_in *in = &s->in;
    if (!in_is(in, h))
        return;
    if (in_complete(in) && in->data[0] == 1) {
        struct tern_svc_ev ev;
        memset(&ev, 0, sizeof(ev));
        ev.from = h->src;
        ev.to = h->dst;
        ev.kind = h->kind;
        ev.number = h->number;
        ev.quality = quality;
        if (h->kind == TERN_KIND_ROOM_COPY && tern_addr_is_group(h->dst)
            && (size_t)in->head.count * in->payload > 15) {
            in->data[(size_t)in->head.count * in->payload] = 0;
            ev.type = TERN_SVC_EV_ROOM_COPY;
            ev.group = (uint16_t)tern_addr_group(h->dst);
            ev.room_run = in->data[1];
            ev.room_seq = (uint16_t)((in->data[2] << 8) | in->data[3]);
            ev.writer = call_get(in->data + 4);
            ev.writer_number = in->data[10];
            ev.time = ((uint32_t)in->data[11] << 24) | ((uint32_t)in->data[12] << 16)
                      | ((uint32_t)in->data[13] << 8) | in->data[14];
            ev.text = (const char *)in->data + 15;
            ev.for_us = 1;
            emit(cb, user, &ev);
        } else if (h->kind == TERN_KIND_ROOM_REQUEST) {
            ev.type = TERN_SVC_EV_ROOM_REQUEST;
            ev.group = (uint16_t)((in->data[1] << 8) | in->data[2]);
            ev.room_seq = (uint16_t)((in->data[3] << 8) | in->data[4]);
            ev.room_last = (uint16_t)((in->data[5] << 8) | in->data[6]);
            ev.room_run = in->data[7];
            ev.for_us = h->dst == s->cfg.call && hosts_room(s, ev.group);
            emit(cb, user, &ev);
        }
    }
    in->open = 0;
}

/* A repeater tells a station how it arrived (§8.5, §10.10). It is shown
 * and nothing else: no ack, no repeat request and no relay, whatever its
 * flags say, and a report that came with a frame missing is gone. */
static void on_report(struct tern_svc *s, const struct tern_head *h, uint8_t quality,
                      tern_svc_cb cb, void *user)
{
    struct tern_svc_in *in = &s->in;
    if (!in_is(in, h))
        return;
    if (in->payload == TERN_DATA_PAYLOAD && bit_get(in->have, 0)) {
        struct tern_svc_ev ev;
        memset(&ev, 0, sizeof(ev));
        if (tern_repeater_report_parse(in->data, &ev.report)) {
            ev.type = TERN_SVC_EV_REPEATER_REPORT;
            ev.from = h->src;
            ev.to = h->dst;
            ev.for_us = h->dst == s->cfg.call;
            ev.kind = h->kind;
            ev.number = h->number;
            ev.flags = h->flags;
            ev.quality = quality;
            emit(cb, user, &ev);
        }
    }
    in->open = 0;
}

static void on_end(struct tern_svc *s, uint8_t quality, uint32_t now, tern_svc_cb cb,
                   void *user)
{
    const struct tern_head h = s->cur;
    struct tern_svc_ev ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = TERN_SVC_EV_HEARD;
    ev.from = h.src;
    ev.to = h.dst;
    ev.kind = h.kind;
    ev.number = h.number;
    ev.quality = quality;
    ev.reported = h.quality;
    heard_quality_set(s, h.src, quality);
    ev.flags = h.flags;
    ev.caps = h.caps;
    if (h.kind == TERN_KIND_BEACON && !tern_addr_is_group(h.dst)) {
        /* a report of presence (§9.4): its `profile` field is how often it
         * comes; one with frames (the rooms of the station, after a change
         * of repeater, §9.9) names no interval */
        ev.presence = 1;
        ev.interval = h.count == 0 ? h.profile : 0;
    }
    emit(cb, user, &ev);

    switch (h.kind) {
    case TERN_KIND_DATA:
        on_data(s, &h, quality, now, cb, user);
        break;
    case TERN_KIND_TEXT:
    case TERN_KIND_MESSAGE:
        on_text(s, &h, quality, now, cb, user);
        break;
    case TERN_KIND_ACK:
        on_ack(s, &h, now, cb, user);
        break;
    case TERN_KIND_REPEAT:
        on_repeat(s, &h, now, cb, user);
        break;
    case TERN_KIND_QUERY:
        on_query(s, &h, quality, now);
        break;
    case TERN_KIND_ANSWER:
        on_answer(s, &h, quality, cb, user);
        break;
    case TERN_KIND_BEACON:
        on_beacon(s, &h, quality, cb, user);
        break;
    case TERN_KIND_ROOM_TEXT:
        on_room_text(s, &h, quality, now, cb, user);
        break;
    case TERN_KIND_ROOM_COPY:
    case TERN_KIND_ROOM_REQUEST:
        on_room_copy(s, &h, quality, cb, user);
        break;
    case TERN_KIND_REPORT:
        on_report(s, &h, quality, cb, user);
        break;
    default:
        break;
    }
}

void tern_svc_rx_gone(struct tern_svc *s)
{
    s->cur_valid = 0;
    if (s->in.open == 2)
        s->in.open = 0;
}

void tern_svc_rx(struct tern_svc *s, const struct tern_rx_ev *ev, uint32_t now, tern_svc_cb cb,
                 void *user)
{
    s->run_now = now;
    switch (ev->type) {
    case TERN_RX_HEAD:
        if (!ev->head_valid || ev->head == NULL)
            break;
        if (ev->head->src == s->cfg.call) {     /* our own callsign: not for us */
            s->cur_valid = 0;
            if (s->in.open == 2)
                s->in.open = 0;
            break;
        }
        s->cur = *ev->head;
        s->cur_valid = 1;
        if (data_kind(s->cur.kind) && s->cur.count > 0)
            in_open(s, &s->cur, now);
        else if (s->in.open == 2)
            s->in.open = 0;
        break;
    case TERN_RX_DATA: {
        struct tern_svc_in *in = &s->in;
        const unsigned pb = ev->data_bytes ? ev->data_bytes : TERN_DATA_PAYLOAD;
        if (ev->data == NULL)
            break;
        if (!s->cur_valid) {
            /* No head of this transmission yet: keep the block, the END
             * frame may still name its owner (§9.1). A message that waits
             * for its repeat is not disturbed. */
            if (in->open == 1 || !in_fits(in, ev->block + 1u, pb))
                break;
            if (in->open != 2 || since(now, in->at) > TERN_T_ORPHAN) {
                /* new, or what was kept is of a transmission long over */
                memset(in, 0, sizeof(*in));
                in->open = 2;
                in->payload = (uint8_t)pb;
            }
            if (pb != in->payload)
                break;
            memcpy(in->data + (size_t)ev->block * pb, ev->data, pb);
            bit_set(in->have, ev->block);
            in->at = now;
            break;
        }
        if (!in_is(in, &s->cur) || pb != in->payload)
            break;
        if (ev->block >= in->head.count)
            break;
        memcpy(in->data + (size_t)ev->block * pb, ev->data, pb);
        bit_set(in->have, ev->block);
        in->at = now;
        break;
    }
    case TERN_RX_END:
        if (s->cur_valid)
            on_end(s, ev->quality_byte, now, cb, user);
        else if (s->in.open == 2)
            s->in.open = 0;         /* blocks that nobody claimed */
        s->cur_valid = 0;
        break;
    default:
        break;
    }
}

/* ---- sending ---- */

/* §5.2: the head tells `dst` how we heard it last */
static uint8_t heard_quality(const struct tern_svc *s, uint64_t dst)
{
    if (tern_addr_is_group(dst))
        return TERN_QUALITY_UNKNOWN;
    for (unsigned i = 0; i < TERN_SVC_HEARD_Q; i++)
        if (s->heard_q[i].call == dst && dst != 0)
            return s->heard_q[i].quality;
    return TERN_QUALITY_UNKNOWN;
}

static void heard_quality_set(struct tern_svc *s, uint64_t call, uint8_t quality)
{
    if (call == 0 || tern_addr_is_group(call) || quality == TERN_QUALITY_UNKNOWN)
        return;
    for (unsigned i = 0; i < TERN_SVC_HEARD_Q; i++)
        if (s->heard_q[i].call == call) {
            s->heard_q[i].quality = quality;
            return;
        }
    s->heard_q[s->heard_q_next].call = call;
    s->heard_q[s->heard_q_next].quality = quality;
    s->heard_q_next = (s->heard_q_next + 1) % TERN_SVC_HEARD_Q;
}

static void head_for(const struct tern_svc *s, struct tern_head *h, uint8_t kind,
                     uint8_t flags, uint8_t number, uint8_t count, uint64_t dst)
{
    memset(h, 0, sizeof(*h));
    h->src = s->cfg.call;
    h->dst = dst;
    h->version = TERN_SPEC_VERSION;
    h->kind = kind;
    h->flags = flags;
    h->number = number;
    h->count = count;
    h->quality = heard_quality(s, dst);
    h->caps = s->cfg.caps;
}

static int start_item(struct tern_svc *s, struct tern_svc_item *it, struct tern_svc_tx *tx,
                      tern_svc_cb cb, void *user)
{
    uint8_t flags = it->flags;
    if (it->kind == TERN_KIND_DATA && it->format == TERN_DATA_FORMAT_FAST && it->attempt >= 2) {
        /* §9.5: from the third attempt on the robust frames, cut anew */
        it->format = TERN_DATA_FORMAT_DATA;
        item_blocks(it);
        it->resend_any = 0;
    }
    it->attempt++;
    if (it == &s->out && it->kind == TERN_KIND_MESSAGE && it->attempt > it->direct)
        flags = (uint8_t)(flags | TERN_FLAG_RELAY | (1u << TERN_FLAG_HOPS_SHIFT));
    head_for(s, &tx->head, it->kind, flags, it->number, it->count, it->dst);
    tx->head.profile = it->format;

    unsigned n = 0;
    for (unsigned b = 0; b < it->count; b++)
        if (!it->resend_any || bit_get(it->resend, b))
            s->tx_block[n++] = (uint8_t)b;
    it->resend_any = 0;
    memset(it->resend, 0, sizeof(it->resend));
    s->tx_frames = n;
    tx->frames = n;
    it->state = TERN_SVC_SENDING;
    it->waiting_since = 0;
    s->sending = it == &s->out ? SRC_OUT : SRC_RELAY;

    if (it == &s->out) {
        struct tern_svc_ev ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = TERN_SVC_EV_OUT;
        ev.state = TERN_SVC_SENDING;
        ev.attempt = it->attempt;
        ev.frames = (uint8_t)n;
        ev.blocks = it->count;
        ev.number = it->number;
        ev.to = it->dst;
        ev.kind = it->kind;
        emit(cb, user, &ev);
    }
    return 1;
}

static int start_job(struct tern_svc *s, unsigned i, struct tern_svc_tx *tx)
{
    const struct tern_svc_job *j = &s->job[i];
    head_for(s, &tx->head, j->kind, j->flags, j->number, j->count, j->dst);
    tx->head.profile = j->profile;
    for (unsigned b = 0; b < j->count; b++)
        s->tx_block[b] = (uint8_t)b;
    s->tx_frames = j->count;
    tx->frames = j->count;
    s->sending = SRC_JOB + (int)i;
    return 1;
}

const uint8_t *tern_svc_tx_frame(const struct tern_svc *s, unsigned i, uint8_t *block)
{
    if (i >= s->tx_frames)
        return NULL;
    const uint8_t b = s->tx_block[i];
    if (block)
        *block = b;
    if (s->sending == SRC_OUT)
        return s->out.data + (size_t)b * item_payload(&s->out);
    if (s->sending == SRC_RELAY)
        return s->relay.data + (size_t)b * item_payload(&s->relay);
    if (s->sending >= SRC_JOB)
        return s->job[s->sending - SRC_JOB].payload + (size_t)b * TERN_DATA_PAYLOAD;
    return NULL;
}

void tern_svc_tx_done(struct tern_svc *s, uint32_t now, tern_svc_cb cb, void *user)
{
    const int which = s->sending;
    s->sending = SRC_NONE;
    s->is_free = 0;                 /* the free time starts again after us */
    s->backoff_drawn = 0;
    if (which == SRC_OUT || which == SRC_RELAY) {
        struct tern_svc_item *it = which == SRC_OUT ? &s->out : &s->relay;
        if (it->state != TERN_SVC_SENDING)
            return;                 /* cancelled while on the air */
        if (!(it->flags & TERN_FLAG_ACK)) {
            if (it->attempt < it->direct) {
                /* §9.2: the next copy of the text. The operator is told
                 * "sent" with the first one. */
                if (it == &s->out && it->attempt == 1) {
                    struct tern_svc_ev ev;
                    memset(&ev, 0, sizeof(ev));
                    ev.type = TERN_SVC_EV_OUT;
                    ev.state = TERN_SVC_SENT;
                    ev.attempt = it->attempt;
                    ev.number = it->number;
                    ev.to = it->dst;
                    ev.kind = it->kind;
                    emit(cb, user, &ev);
                }
                it->state = TERN_SVC_QUEUED;
                it->due = now + (it->spread ? rnd(s, TERN_T_COPY_LINK_MIN, TERN_T_COPY_LINK_MAX)
                                            : rnd(s, TERN_T_COPY_MIN, TERN_T_COPY_MAX));
                it->waiting_since = 0;
                return;
            }
            if (it == &s->out && it->direct > 1) {
                it->state = TERN_SVC_FREE;      /* "sent" was said already */
                return;
            }
            finish(s, it, TERN_SVC_SENT, 0, cb, user);
            return;
        }
        const int asked = it == &s->out && it->attempt > it->direct;
        it->state = TERN_SVC_WAITING;
        it->deadline = now + (asked ? rnd(s, TERN_T_RETRY_RELAY_MIN, TERN_T_RETRY_RELAY_MAX)
                                    : rnd(s, TERN_T_RETRY_MIN, TERN_T_RETRY_MAX));
    } else if (which >= SRC_JOB) {
        s->job[which - SRC_JOB].used = 0;
    }
}

/* 1 when the item is due; counts the wait for the channel and drops the
 * item after TERN_T_DROP (§8.4) */
static int item_ready(struct tern_svc *s, struct tern_svc_item *it, uint32_t now,
                      tern_svc_cb cb, void *user)
{
    if (it->state == TERN_SVC_WAITING && since(now, it->deadline) >= 0) {
        if (it->attempt >= it->direct + it->relayed) {
            finish(s, it, TERN_SVC_FAILED, 0, cb, user);
            return 0;
        }
        it->state = TERN_SVC_QUEUED;
        it->due = now;
        it->waiting_since = 0;
    }
    if (it->state != TERN_SVC_QUEUED || since(now, it->due) < 0)
        return 0;
    if (it->waiting_since == 0)
        it->waiting_since = now ? now : 1;
    if (since(now, it->waiting_since) > TERN_T_DROP) {
        finish(s, it, TERN_SVC_BUSY, 0, cb, user);
        return 0;
    }
    return 1;
}

static int job_ready(struct tern_svc_job *j, uint32_t now)
{
    if (!j->used || since(now, j->due) < 0)
        return 0;
    if (j->waiting_since == 0)
        j->waiting_since = now ? now : 1;
    if (since(now, j->waiting_since) > TERN_T_DROP) {
        j->used = 0;
        return 0;
    }
    return 1;
}

int tern_svc_poll(struct tern_svc *s, uint32_t now, int busy, struct tern_svc_tx *tx,
                  tern_svc_cb cb, void *user)
{
    if (busy) {
        s->is_free = 0;
        s->backoff_drawn = 0;
    } else if (!s->is_free) {
        s->is_free = 1;
        s->free_since = now;
    }
    s->run_now = now;
    if (s->sending)
        return 0;
    if (s->in.open && since(now, s->in.at) > TERN_T_DROP)
        s->in.open = 0;
    if (s->ask_left && since(now, s->ask_due) >= 0
        && job_add(s, TERN_KIND_QUERY, 0, s->ask_number, s->ask_dst, now, ACCESS_FREE) != NULL) {
        s->ask_left--;
        s->ask_due = now + rnd(s, TERN_T_COPY_LINK_MIN, TERN_T_COPY_LINK_MAX);
    }

    const int out_ready = item_ready(s, &s->out, now, cb, user);
    const int relay_ready = item_ready(s, &s->relay, now, cb, user);
    int ready[TERN_SVC_JOBS];
    for (unsigned i = 0; i < TERN_SVC_JOBS; i++)
        ready[i] = job_ready(&s->job[i], now);

    /* answers first: only the channel must not be in use (§8.4) */
    if (!busy) {
        for (unsigned i = 0; i < TERN_SVC_JOBS; i++)
            if (ready[i] && s->job[i].access == ACCESS_ANSWER)
                return start_job(s, i, tx);
        /* the next segment of a running data link is an answer too (§9.5) */
        if (out_ready && s->out.answer && s->out.attempt == 0)
            return start_item(s, &s->out, tx, cb, user);
    }

    const int free_ok = s->is_free && since(now, s->free_since) >= TERN_T_FREE;
    if (!free_ok)
        return 0;

    /* What the operator has just sent by hand needs no back-off, nothing
     * makes two operators press at the same instant. It does wait for the
     * 300 ms: a station that has just transmitted or received is still
     * turning round (tern24 sent at once and a chat line was lost). */
    if (out_ready && s->out.attempt == 0 && s->out.kind != TERN_KIND_DATA
        && s->out.kind != TERN_KIND_ROOM_COPY)   /* a host hands its copy out by itself (§8.4) */
        return start_item(s, &s->out, tx, cb, user);

    /* a relay's turn: its own random delay is over, no further back-off */
    if (relay_ready)
        return start_item(s, &s->relay, tx, cb, user);
    for (unsigned i = 0; i < TERN_SVC_JOBS; i++)
        if (ready[i] && s->job[i].access == ACCESS_FREE)
            return start_job(s, i, tx);

    /* everything else draws a back-off once the channel is free */
    int any = out_ready;
    for (unsigned i = 0; i < TERN_SVC_JOBS; i++)
        any |= ready[i] && s->job[i].access == ACCESS_BACKOFF;
    if (!any)
        return 0;
    if (!s->backoff_drawn) {
        s->backoff_drawn = 1;
        s->backoff_until = now + rnd(s, 0, TERN_BACKOFF_SLOTS - 1) * TERN_T_SLOT;
    }
    if (since(now, s->backoff_until) < 0)
        return 0;
    s->backoff_drawn = 0;
    if (out_ready)
        return start_item(s, &s->out, tx, cb, user);
    for (unsigned i = 0; i < TERN_SVC_JOBS; i++)
        if (ready[i] && s->job[i].access == ACCESS_BACKOFF)
            return start_job(s, i, tx);
    return 0;
}
