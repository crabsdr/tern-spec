/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

/* Services (SPEC.md §8.4, §9): messages with acknowledgement and repeats,
 * texts to all, relaying with loop protection, query and answer, the data
 * link (§9.5). Sits on
 * the link layer: it is fed the receiver's events and hands out the
 * transmissions to make, one at a time. No OS, no heap; the caller brings
 * the clock (milliseconds, may wrap) and tells whether the channel is busy.
 *
 *   radio receives  -> tern_rx_frame() -> tern_svc_rx()
 *   every few ms    -> tern_svc_poll() -> a transmission to send, or nothing
 *   radio sent it   -> tern_svc_tx_done()
 */
#ifndef TERN_SERVICE_H
#define TERN_SERVICE_H
#include <stddef.h>
#include <stdint.h>
#include "tern/link.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Longest text accepted and sent, bytes of UTF-8. SPEC §5.4 asks for at
 * least 1024; a build that is short of memory may lower it. */
#ifndef TERN_SVC_TEXT_MAX
#define TERN_SVC_TEXT_MAX 1024
#endif
#define TERN_SVC_ORIGIN_BYTES 7     /* relayed copy: callsign 6, number 1 (§9.1.1) */
#define TERN_SVC_DATA_MAX   (TERN_SVC_TEXT_MAX + TERN_SVC_ORIGIN_BYTES)
/* blocks of the longest text in the format with the smallest frames, and
 * room for it in the one with the largest */
#define TERN_SVC_BLOCKS_MAX ((TERN_SVC_DATA_MAX + TERN_DATA_PAYLOAD_MIN - 1) / TERN_DATA_PAYLOAD_MIN)
#define TERN_SVC_BUFFER     (TERN_SVC_DATA_MAX + TERN_DATA_PAYLOAD_MAX)
#define TERN_SVC_BITMAP     ((TERN_SVC_BLOCKS_MAX + 7) / 8)
#define TERN_SVC_JOBS       4
#define TERN_SVC_JOB_FRAMES 3       /* DATA frames a short transmission carries at most */
#define TERN_SVC_ROOMS      8       /* rooms a station can host (§9.6) */
#define TERN_ROOM_NAME_MAX  12      /* characters of a room's name */
#define TERN_ROOM_TEXT_MAX  160     /* bytes of a text in a room */
#define TERN_SVC_LINKS      4       /* data links remembered (§9.5): station and port */
#define TERN_SVC_HEARD_Q    8       /* stations whose quality we report in our heads (§5.2) */
#define TERN_DATA_HEADER    3       /* §9.5: port and first, sequence number, padding */
#define TERN_DATA_SEG_FRAMES 32     /* S_max */
#define TERN_DATA_ATTEMPTS  6
#define TERN_DATA_RUN       8       /* N_run */
#define TERN_SVC_SEEN       64      /* §9.1.1 pairs remembered: what was shown or relayed is not again; with
                                       many stations and a gateway 32 were gone round within the 10 minutes */

/* Times, ms (SPEC §12) */
#define TERN_T_FREE          300
#define TERN_T_SLOT          100
#define TERN_BACKOFF_SLOTS   16
#define TERN_T_DROP          30000
#define TERN_T_ACK_MIN       100
#define TERN_T_ACK_MAX       500
#define TERN_T_RETRY_MIN     2000
#define TERN_T_RETRY_MAX     3000
#define TERN_T_RETRY_RELAY_MIN 8000
#define TERN_T_RETRY_RELAY_MAX 10000
#define TERN_T_RELAY_MIN     800
#define TERN_T_RELAY_MAX     2500
#define TERN_T_ANSWER        500    /* query: answer not before, after its end */
#define TERN_T_SEEN          600000 /* pairs are forgotten after 10 minutes */
#define TERN_T_ORPHAN        1000   /* blocks heard without a head belong to the END frame that follows
                                       within this long, or to nobody */
#define TERN_ATTEMPTS_DIRECT 3
#define TERN_ATTEMPTS_RELAY  3
#define TERN_ATTEMPTS_RELAY_LINK 9  /* ... where a gateway with a link was heard (§9.7) */
#define TERN_T_LINK_KEPT     900000 /* such a gateway counts as there for 15 minutes after its beacon */
#define TERN_RELAY_ATTEMPTS  2
#define TERN_TEXT_COPIES     2      /* a text to all goes out this often (§9.2) */
#define TERN_T_COPY_MIN      1000   /* ... the next copy after this long */
#define TERN_T_COPY_MAX      2000
#define TERN_TEXT_COPIES_LINK 4     /* ... where a gateway with a link was heard (§9.7): more copies, */
#define TERN_T_COPY_LINK_MIN 3000   /* ... further apart, so that they fall into more of its visits */
#define TERN_T_COPY_LINK_MAX 5000
#define TERN_QUERY_COPIES_LINK 10   /* "who is there?" goes out at most this often where such a gateway was
                                       heard, apart as the copies of a text, until the gateway answers it;
                                       a station answers it once */

/** What became of a message this station sends. */
enum tern_svc_state {
    TERN_SVC_FREE = 0,
    TERN_SVC_QUEUED,        /* waits for its turn or a free channel */
    TERN_SVC_SENDING,       /* on the air, attempt in ev->attempt */
    TERN_SVC_WAITING,       /* sent, waits for the answer */
    /* final states */
    TERN_SVC_SENT,          /* text to all: sent, nobody acknowledges */
    TERN_SVC_DELIVERED,     /* acknowledged; ev->via names a relay or is 0 */
    TERN_SVC_FAILED,        /* no answer after the last attempt */
    TERN_SVC_BUSY,          /* the channel never became free (§8.4) */
    TERN_SVC_HELD           /* a repeater took the message over and delivers it (§10.8);
                               ev->via names it. TERN_SVC_EV_REPORT follows when it arrived */
};

enum tern_svc_ev_type {
    TERN_SVC_EV_MESSAGE,    /* a message or a text arrived complete */
    TERN_SVC_EV_OUT,        /* our message: state changed */
    TERN_SVC_EV_ANSWER,     /* a station answered our query */
    TERN_SVC_EV_RELAYED,    /* a relay passed our text or message on: number, via */
    TERN_SVC_EV_HEARD,      /* a transmission of another station ended */
    TERN_SVC_EV_DATA,       /* a data segment or datagram arrived (§9.5) */
    TERN_SVC_EV_INFO,       /* a beacon with station information arrived (§9.4) */
    /* rooms (§9.6) */
    TERN_SVC_EV_ROOM_TEXT,  /* host: a text for one of our rooms arrived and is acknowledged */
    TERN_SVC_EV_ROOM_COPY,  /* a host handed a text out to a room */
    TERN_SVC_EV_ROOM_REQUEST, /* a radio asked a host for texts of a room; for_us: we are that host */
    TERN_SVC_EV_REPORT,     /* a repeater tells that a message of ours it held has arrived (§10.8):
                               number is ours, via the repeater */
    TERN_SVC_EV_REPEATER_REPORT, /* a repeater tells a station how it arrived (kind 13, §8.5, §10.10): from the repeater, to the station, for_us, report */
    /* a gateway with a link (§9.7): what became of a copy handed over with tern_svc_relay_far() */
    TERN_SVC_EV_RELAY_DONE, /* its destination acknowledged it: from the origin, to the destination,
                               number the origin's */
    TERN_SVC_EV_RELAY_FAILED, /* nobody did: the same fields */
    TERN_SVC_EV_RELAY_HELD  /* a repeater took it over (§10.8): the same fields, via the
                               repeater; its report comes as TERN_SVC_EV_REPORT with the number
                               tern_svc_relay_far() returned */
};

/** Station information a beacon may carry (§9.4), 17 bytes on the air. */
struct tern_info {
    uint32_t time;          /* seconds since 1970-01-01 UTC, 0 unknown */
    char locator[7];        /* Maidenhead locator, zero terminated, "" unknown */
    uint8_t modes;          /* TERN_INFO_*: what a repeater repeats */
    uint8_t heard;          /* stations heard in the last 10 minutes, 255 = 255 or more */
    uint8_t flags;          /* TERN_INFO_MAIL, _ROOMS, _SHIFT, _PRESENCE */
    uint8_t local_known;    /* local_quarters is valid */
    int8_t local_quarters;  /* local time of the sender: quarter hours ahead
                               of UTC, -48 to 56 */
    uint8_t sched_period;   /* schedule of beacons (§9.9): period in units of 10 s,
                               1 … 255; 0 none */
    uint8_t sched_offset;   /* ... a beacon begins when the time since 1970, modulo the
                               period, is this many units of 100 ms, 0 … 99; read only
                               where sched_period is not 0 */
};
#define TERN_INFO_L12   0x01
#define TERN_INFO_M17   0x02
#define TERN_INFO_O12   0x04
/* 0x08 was O25: withdrawn, sent as 0 and not read */
#define TERN_INFO_Q12   0x10
#define TERN_INFO_Q25   0x20
#define TERN_INFO_P12   0x40
#define TERN_INFO_MAIL  0x01    /* flags: the repeater holds messages for stations */
#define TERN_INFO_ROOMS 0x02    /* flags: the sender hosts rooms (§9.6) */
#define TERN_INFO_SHIFT 0x04    /* flags: a repeater that listens with the repeater shift of its band (§10) */
#define TERN_INFO_PRESENCE 0x08 /* flags: a repeater that counts who is in reach (§9.4) */
#define TERN_INFO_WRITES_FOR 0x10 /* flags: a host that takes a text a gateway writes for a station
                                     on its other channel (§9.6 format 2, §9.7) */
#define TERN_INFO_LINK  0x20    /* flags: the sender is a gateway with a link (§9.7): it is on this
                                   channel only part of the time */

/** A room a host names in its beacon, the third kind of frame of its
 *  station information (§9.6): one room in a frame, in turn. */
struct tern_room_info {
    uint8_t place;                      /* of this room in the host's list, 0 … 15 */
    uint8_t count;                      /* rooms in that list, 1 … 16 */
    uint16_t last;                      /* number of the last text in the room, 0 none yet */
    uint8_t run;                        /* the run of the numbers: another one each time the
                                           host starts to count anew */
    char name[TERN_ROOM_NAME_MAX + 1];
};
void tern_room_pack(const struct tern_room_info *room, uint8_t *payload);
/** Inverse; returns 0 when the format is not known. */
int tern_room_parse(const uint8_t *payload, struct tern_room_info *room);
/** The group number of a room (§9.6): the CRC-16 of its name in small
 *  letters, 1 … 65534. 0 for a name that cannot be: empty, too long, or
 *  with a character other than a-z, 0-9 and the hyphen. */
uint16_t tern_room_group(const char *name);

/** Stations a repeater holds messages for, the second frame of its station
 *  information (§9.4): up to two callsigns, and how many there are in all. */
#define TERN_MAIL_NAMES 2
struct tern_mail {
    uint64_t call[TERN_MAIL_NAMES];     /* 0: no further one */
    uint8_t total;                      /* stations with messages waiting */
};
void tern_mail_pack(const struct tern_mail *mail, uint8_t *payload);
/** Inverse; returns 0 when the format is not known. */
int tern_mail_parse(const uint8_t *payload, struct tern_mail *mail);

/** Stations in reach of a repeater that counts them, a further frame of its
 *  station information (format 4, §9.4): up to two callsigns with how the
 *  repeater heard each of them last, and how many there are in all. With
 *  more than two the repeater names them in turn from beacon to beacon. */
#define TERN_PRESENT_NAMES 2
struct tern_present {
    uint64_t call[TERN_PRESENT_NAMES];      /* 0: no further one */
    uint8_t quality[TERN_PRESENT_NAMES];    /* quality byte (§7.3): how the repeater heard it
                                               last; TERN_QUALITY_UNKNOWN where call is 0 */
    uint8_t total;                          /* stations in reach in all, 255 = 255 or more */
};
/** The list -> the 17 payload bytes of a DATA frame of the beacon. The
 *  quality of a place without a callsign is sent as TERN_QUALITY_UNKNOWN. */
void tern_present_pack(const struct tern_present *present, uint8_t *payload);
/** Inverse; returns 0 when the format is not known. */
int tern_present_parse(const uint8_t *payload, struct tern_present *present);

/** A notice of a repeater for the radios in reach (format 5, §9.4): a short
 *  text and how long it holds from the beacon that carried it. */
#define TERN_NOTICE_TEXT_MAX 15     /* bytes of UTF-8 text */
#define TERN_NOTICE_UNIT_S   10     /* seconds in one unit of `holds` */
struct tern_notice {
    uint8_t holds;                          /* units of 10 s, 1 … 255; 0: withdrawn */
    char text[TERN_NOTICE_TEXT_MAX + 1];    /* UTF-8, zero terminated */
};
/** Notice -> the 17 payload bytes of a DATA frame of the beacon. The text is
 *  cut between whole characters to 15 bytes; control characters go out as
 *  spaces (rule 2). */
void tern_notice_pack(const struct tern_notice *notice, uint8_t *payload);
/** Inverse; returns 0 when the format is not known. The text ends at the
 *  first zero byte; a control character becomes a space, a byte that does
 *  not belong to a whole UTF-8 character becomes '?', and a character cut
 *  off at the end is dropped (rule 2). */
int tern_notice_parse(const uint8_t *payload, struct tern_notice *notice);

/** A repeater a station in reach can change to (format 6, §9.4, §9.9). */
#define TERN_NEIGHBOURS_MAX     8
#define TERN_SHIFT_UNKNOWN      (-128)  /* shift_100k: not known */
#define TERN_BALANCE_UNKNOWN    127     /* balance_db: not known */
#define TERN_SCHED_NONE         255     /* sched_offset of a neighbour: no schedule */
struct tern_neighbour {
    uint8_t place;          /* of this neighbour in the sender's list, 0 … 7 */
    uint8_t count;          /* neighbours in that list, 1 … 8 */
    uint8_t same_network;   /* it belongs to the network of the sender (§10.11) */
    uint64_t call;
    uint32_t output_100hz;  /* output frequency in units of 100 Hz, below 2^24 */
    int8_t shift_100k;      /* input less output, in units of 100 kHz; TERN_SHIFT_UNKNOWN */
    uint8_t sched_offset;   /* offset of its beacons as tern_info; TERN_SCHED_NONE */
    uint8_t modes;          /* TERN_INFO_L12 …: what it repeats */
    int8_t balance_db;      /* how much better stations hear it than it hears them;
                               TERN_BALANCE_UNKNOWN */
    char locator[5];        /* four characters, "" unknown */
};
/** Neighbour -> the 17 payload bytes of a DATA frame of the beacon. A
 *  locator that is not two letters A … R and two digits goes out as
 *  unknown. */
void tern_neighbour_pack(const struct tern_neighbour *n, uint8_t *payload);
/** Inverse; returns 0 when the format is not known. */
int tern_neighbour_parse(const uint8_t *payload, struct tern_neighbour *n);
/** A four-character locator as format 6 carries it, 0xFFFF for one that is
 *  not two letters A … R (also a … r) and two digits; and back, "" for
 *  0xFFFF or a value beyond 32 399. */
uint16_t tern_locator4_pack(const char *locator);
void tern_locator4_unpack(uint16_t v, char out[5]);

/** The rooms a station follows (format 7, §9.4): up to eight group
 *  numbers (§9.6), 0 none. */
#define TERN_STATION_ROOMS 8
struct tern_station_rooms {
    uint16_t group[TERN_STATION_ROOMS];
};
void tern_station_rooms_pack(const struct tern_station_rooms *r, uint8_t *payload);
/** Inverse; returns 0 when the format is not known. */
int tern_station_rooms_parse(const uint8_t *payload, struct tern_station_rooms *r);

/* How often a radio reports its presence to a repeater (§9.4 rule 8): the
 * code it names in the `profile` field of the head of its report. Radio and
 * repeater reckon with the same functions: the radio sends about every
 * tern_presence_seconds(code), shifted by up to a sixth of it either way,
 * and the repeater counts it as present for three times that. */
#define TERN_PRESENCE_CODES 5       /* codes 0 … 4 are assigned, 5 … 15 are free */
/** Seconds between two reports for a code: 0 60, 1 120, 2 300, 3 600,
 *  4 900. A code nobody assigned counts as 60 (no interval named). */
static inline uint32_t tern_presence_seconds(unsigned code)
{
    switch (code) {
    case 1:  return 120;
    case 2:  return 300;
    case 3:  return 600;
    case 4:  return 900;
    default: return 60;
    }
}
/** The code whose interval is nearest to this many seconds, 0 … 4; of two
 *  that are equally near, the one that reports more often. */
static inline unsigned tern_presence_code(uint32_t seconds)
{
    unsigned best = 0;
    for (unsigned code = 1; code < TERN_PRESENCE_CODES; code++) {
        const uint32_t a = tern_presence_seconds(code), b = tern_presence_seconds(best);
        const uint32_t da = seconds > a ? seconds - a : a - seconds;
        const uint32_t db = seconds > b ? seconds - b : b - seconds;
        if (da < db)
            best = code;
    }
    return best;
}
/** The same in minutes, as an operator sets it: 1, 2, 5, 10 or 15 for a code … */
static inline unsigned tern_presence_minutes(unsigned code)
{
    return (unsigned)(tern_presence_seconds(code) / 60u);
}
/** … and the code nearest to this many minutes. */
static inline unsigned tern_presence_code_minutes(unsigned minutes)
{
    return tern_presence_code(minutes > 1000u ? 60000u : (uint32_t)minutes * 60u);
}

/** What a repeater tells a station about the transmission it has just
 *  repeated (kind 13, §8.5, §10.10): the numbers of its own log. Not
 *  the report of an answer (§8.2), which is struct tern_report. */
#define TERN_LEVEL_UNKNOWN 127      /* level_dbm: not measured */
struct tern_repeater_report {
    uint8_t quality;        /* quality byte (§7.3) of the transmission, over its whole length */
    int8_t level_dbm;       /* level at the repeater's input, dBm; TERN_LEVEL_UNKNOWN */
    int16_t offset_hz;      /* carrier offset */
    uint16_t frames;        /* frames of the transmission */
    uint16_t bad;           /* of them with a wrong checksum */
    uint16_t filled;        /* frames the repeater did not have and filled in */
    uint16_t remote;        /* frames it had only through another receiver of its own */
    uint8_t number;         /* number of the transmission reported (§5.2) */
    uint8_t kind;           /* its kind, 0 … 15 */
    uint8_t profile;        /* its profile, 0 … 15 */
};
/** Report -> the 17 payload bytes of its DATA frame. */
void tern_repeater_report_pack(const struct tern_repeater_report *r, uint8_t *payload);
/** Inverse; returns 0 when the format is not known. */
int tern_repeater_report_parse(const uint8_t *payload, struct tern_repeater_report *r);

/** What speaks Tern, and on what (§12.3). 0 is "not told". */
#define TERN_IMPL_OPENRTX       1   /* OpenRTX with the Tern mode */
#define TERN_IMPL_CRABREPEATER  2   /* repeater and network node */
#define TERN_IMPL_TOOLS         3   /* the host tools of the Tern repository */
#define TERN_IMPL_CRABOS        4   /* crabOS, firmware for handheld radios */
#define TERN_HW_C62             1   /* Retevis C62 */
#define TERN_HW_PLUTO           2   /* SDR of the ADALM-Pluto kind */
#define TERN_HW_SOUNDCARD       3   /* sound card at an FM transceiver */
#define TERN_HW_SX1255          4   /* SDR board with the SX1255 at a small computer */
/** The names of §12.3, "" for a number without one. */
const char *tern_impl_name(unsigned impl);
const char *tern_hw_name(unsigned hardware);

/** The report an answer carries (§8.2): how the query was heard, and what
 *  is answering. */
struct tern_report {
    uint8_t quality;        /* quality byte (§7.3) of the query as heard */
    int8_t rssi;            /* dBm */
    int16_t carrier_hz;     /* carrier offset of the query */
    uint8_t battery;        /* %, 255 unknown */
    uint8_t impl;           /* TERN_IMPL_*, 0 not told */
    uint8_t hardware;       /* TERN_HW_*, 0 not told */
    uint16_t release;       /* release of the implementation, 0 not told */
    uint8_t services;       /* byte 10: TERN_SERVICE_FILES ... */
};
#define TERN_SERVICE_FILES 0x01 /* §8.2 byte 10: the station takes files (§9.8) */
/** Report -> the 17 payload bytes of the answer's DATA frame. */
void tern_report_pack(const struct tern_report *r, uint8_t *payload);
/** Inverse; returns 0 when the format is not known. */
int tern_report_parse(const uint8_t *payload, struct tern_report *r);

/** Station information -> the 17 payload bytes of the beacon's DATA frame. */
void tern_info_pack(const struct tern_info *info, uint8_t *payload);
/** Inverse; returns 0 when the format is not known. */
int tern_info_parse(const uint8_t *payload, struct tern_info *info);

struct tern_svc_ev {
    enum tern_svc_ev_type type;
    uint64_t from;          /* MESSAGE: origin. ANSWER, HEARD: the station */
    uint64_t to;            /* MESSAGE, HEARD: destination address */
    uint64_t via;           /* MESSAGE, OUT, RELAYED: relay, 0 none */
    uint8_t kind;           /* MESSAGE: text or message. HEARD: kind heard */
    uint8_t flags, caps;    /* HEARD: of its head (repeated, what it receives). MESSAGE: the flags */
    uint8_t presence;       /* HEARD: 1 for a report of presence (§9.4): a beacon that is
                               addressed to one station, `to`; with frames (format 7 after
                               a change of repeater, §9.9) it names no interval */
    uint8_t interval;       /* HEARD with presence: the code its head names for how often
                               the station reports (rule 8), as sent, 0 … 15;
                               tern_presence_seconds() makes seconds of it */
    /* DATA: the bytes, valid during the call */
    const uint8_t *data;
    uint16_t len;
    uint8_t port;
    uint8_t seq;            /* sequence number of the segment */
    uint8_t reliable;       /* 1 a segment of a link, 0 a datagram */
    uint8_t first;          /* the sender opened the link anew */
    uint8_t gap;            /* segments before this one are missing */
    uint8_t number;         /* MESSAGE: origin's number. OUT, RELAYED: ours */
    const char *text;       /* MESSAGE: zero terminated */
    int for_us;             /* MESSAGE: addressed to this station or to all.
                               REPEATER_REPORT: addressed to this station */
    uint8_t quality;        /* quality byte (§7.3): how we heard it */
    enum tern_svc_state state;   /* OUT */
    uint8_t attempt;        /* OUT: 1 … 6 */
    uint8_t frames, blocks; /* OUT SENDING: frames of this attempt, blocks in all */
    uint8_t reported;       /* HEARD: the head's quality byte (§5.2): how the sender heard `to`
                               last, 0xFF unknown; for one addressed to us, how it hears us */
    /* INFO (§9.4): what the beacon says; flags of its head in `flags` */
    struct tern_info info;
    uint8_t info_known;     /* INFO: the first frame was there, `info` is valid */
    uint8_t mail_known;     /* INFO: the second frame was there, `mail` is valid */
    struct tern_mail mail;  /* INFO: stations the sender holds messages for */
    uint8_t room_known;     /* INFO: a room frame was there, `room` is valid */
    struct tern_room_info room; /* INFO: a room the sender hosts */
    uint8_t present_known;  /* INFO: a frame of format 4 was there, `present` is valid */
    struct tern_present present; /* INFO: stations in reach of the sender, and how it hears them */
    uint8_t notice_known;   /* INFO: a frame of format 5 was there, `notice` is valid */
    struct tern_notice notice; /* INFO: a notice of the sender for the radios in reach */
    uint8_t neighbour_known; /* INFO: a frame of format 6 was there, `neighbour` is valid; a
                                beacon with two of them gives a second INFO event with only
                                that one */
    struct tern_neighbour neighbour; /* INFO: a repeater a station can change to (§9.9) */
    uint8_t station_rooms_known; /* INFO: a frame of format 7 was there */
    struct tern_station_rooms station_rooms; /* INFO: the rooms the sender follows */
    /* REPEATER_REPORT (§8.5): `from` is the repeater, `to` the station it tells, `number`
     * and `flags` are of the report's own head, `quality` is how we heard the report */
    struct tern_repeater_report report;
    /* ROOM_TEXT, ROOM_COPY, ROOM_REQUEST (§9.6); `from` is who sent it, `text` the text */
    uint16_t group;         /* the room, as its group number */
    uint16_t room_seq;      /* ROOM_COPY: number of the text in the room; ROOM_REQUEST: first wanted */
    uint16_t room_last;     /* ROOM_REQUEST: last wanted */
    uint8_t room_run;       /* ROOM_COPY, ROOM_REQUEST: the run of the numbers (struct tern_room_info) */
    uint64_t writer;        /* ROOM_COPY, ROOM_TEXT: who wrote the text */
    uint8_t writer_number;  /* ROOM_COPY, ROOM_TEXT: the writer's transmission number */
    uint32_t time;          /* ROOM_COPY: when the host took it, seconds since 1970; 0 unknown */
    /* ANSWER (§8.2): how the other station heard our query */
    uint8_t their_quality;
    int8_t their_rssi;
    int16_t their_carrier;
    uint8_t battery;
    /* ... and what answered (§8.2 bytes 6–9), 0 not told */
    uint8_t their_impl, their_hardware;
    uint16_t their_release;
    uint8_t their_services; /* §8.2 byte 10: TERN_SERVICE_FILES ... */
};

typedef void (*tern_svc_cb)(void *user, const struct tern_svc_ev *ev);

struct tern_svc_cfg {
    uint64_t call;          /* this station */
    int relay;              /* relay for others (§9.1.1), off by default */
    int ask_relay;          /* attempts 4–6 ask for a relay */
    int answer;             /* answer queries (§9.4) */
    uint8_t caps;           /* TERN_CAP_*: what this station receives (§5.2) */
    uint16_t rooms[TERN_SVC_ROOMS]; /* group numbers of the rooms this station hosts (§9.6); 0 unused */
    uint16_t data_ports;    /* bit p set: data port p is served (§9.5) */
    uint64_t data_peer;     /* segments are taken from this station only; 0: from anyone */
    /* what this station tells about itself in its answers (§8.2, §12.3) */
    uint8_t impl, hardware; /* TERN_IMPL_*, TERN_HW_*; 0 not told */
    uint16_t release;       /* 0: not told, or not a release */
    uint8_t services;       /* TERN_SERVICE_*: what this station takes (§8.2 byte 10) */
};

/* A message this station sends: its own or a relayed copy */
struct tern_svc_item {
    uint8_t state;          /* enum tern_svc_state */
    uint8_t kind, flags, number, count;
    uint8_t attempt;        /* transmissions made */
    uint8_t direct, relayed;    /* attempts allowed without / with relay wanted */
    uint8_t resend_any;     /* next transmission: only the blocks in resend */
    uint8_t format;         /* TERN_DATA_FORMAT_* of its frames */
    uint8_t answer;         /* data link: goes out as an answer (§9.5 turnaround) */
    uint8_t far;            /* relayed copy: its origin is on the other channel of a gateway (§9.7) */
    uint8_t spread;         /* text to all: the copies go further apart (§9.7) */
    uint64_t dst;
    uint64_t origin;        /* relayed copy: whose message it is */
    uint8_t origin_number;
    uint16_t len;           /* bytes in data */
    uint8_t data[TERN_SVC_BUFFER];
    uint8_t resend[TERN_SVC_BITMAP];
    uint32_t due;           /* next attempt not before */
    uint32_t waiting_since; /* channel access began, 0 not yet */
    uint32_t deadline;      /* answer expected until */
};

/* A short transmission to make: ack, repeat request, query, answer */
struct tern_svc_job {
    uint8_t used;
    uint8_t kind, flags, number, count;
    uint8_t profile;        /* the `profile` field of its head (§5.2): 0, or how often a
                               report of presence comes (§9.4 rule 8) */
    uint8_t access;         /* 1: channel access with back-off, 0: answer */
    uint8_t passed_ack;     /* an ack passed on for a relay-wanted message */
    uint64_t dst;
    uint32_t due;
    uint32_t waiting_since;
    uint8_t payload[TERN_SVC_JOB_FRAMES * TERN_DATA_PAYLOAD];
};

/* The message being received */
struct tern_svc_in {
    uint8_t open;           /* 1 head known, 2 blocks kept while the head is still missing */
    uint8_t payload;        /* bytes per block: 17 or 32 */
    uint8_t adopted;        /* blocks kept before the head were taken as this transmission's (§9.1) */
    struct tern_head head;
    uint32_t at;
    uint8_t have[TERN_SVC_BITMAP];
    uint8_t data[TERN_SVC_BUFFER + 1];
};

/* One direction pair of a data link (§9.5) */
struct tern_svc_link {
    uint64_t peer;
    uint8_t used, port;
    uint8_t tx_open, tx_seq;        /* our segments to the peer */
    uint8_t rx_open, rx_expect;     /* theirs to us */
    uint8_t rx_last_seq, rx_last_number;
};

struct tern_svc_seen {
    uint64_t origin;
    uint32_t at;
    uint8_t number;
    uint8_t flags;          /* 1 shown to the user, 2 relayed */
};

/** A transmission handed out by tern_svc_poll(). */
struct tern_svc_tx {
    struct tern_head head;
    unsigned frames;        /* DATA frames to send, 0 for kinds without */
};

struct tern_svc {
    struct tern_svc_cfg cfg;
    uint32_t rng;
    uint8_t next_number;
    struct tern_svc_item out, relay;
    struct tern_svc_job job[TERN_SVC_JOBS];
    struct tern_svc_in in;
    struct tern_svc_seen seen[TERN_SVC_SEEN];
    unsigned seen_next;
    struct tern_svc_link link[TERN_SVC_LINKS];
    unsigned link_next;
    uint8_t dgram_seq;
    uint8_t run;            /* segments delivered in a row as answers */
    uint64_t run_peer;
    uint32_t run_until;
    uint32_t run_now;       /* the clock as last given, for finish() */
    /* the transmission being received */
    struct tern_head cur;
    int cur_valid;
    /* channel */
    int is_free;
    uint32_t free_since;
    int backoff_drawn;
    uint32_t backoff_until;
    /* the transmission being sent */
    int sending;            /* 0 none, 1 out, 2 relay, 3 + job index */
    uint8_t tx_block[TERN_SVC_BLOCKS_MAX];
    unsigned tx_frames;
    /* a gateway with a link was heard (§9.7): when, whether ever, and which */
    uint32_t link_at;
    uint8_t link_heard;
    /* how we heard stations last (§5.2 quality of our heads) */
    struct { uint64_t call; uint8_t quality; } heard_q[TERN_SVC_HEARD_Q];
    unsigned heard_q_next;
    uint64_t link_from;
    /* "who is there?" asked again where such a gateway is (§9.7): how often still, when, which */
    uint8_t ask_left, ask_number;
    uint64_t ask_dst;
    uint32_t ask_due;
    /* what the answer to a query reports (§8.2), set by the radio */
    int8_t rssi;
    int16_t carrier_hz;
    uint8_t battery;        /* %, 255 unknown */
};

/** Start. seed: anything that differs between stations (the callsign, a
 *  noise sample), for the random delays. */
void tern_svc_init(struct tern_svc *s, const struct tern_svc_cfg *cfg, uint32_t seed);
/** Change the settings (relay on or off, …) while running. */
void tern_svc_config(struct tern_svc *s, const struct tern_svc_cfg *cfg);

/** The number for the next transmission of this station (§5.2): voice
 *  transmissions take theirs here too, so that numbers never repeat. */
uint8_t tern_svc_number(struct tern_svc *s);

/** Send a message to one station (with acknowledgement, §9.1) or a text
 *  to all or a group (dst an address, §9.2; relay: ask relays to pass it
 *  on). One at a time. Returns the number of the transmission, or -1 while
 *  the previous one is not finished or the text is too long or empty. */
int tern_svc_send(struct tern_svc *s, uint64_t dst, const char *text, int relay,
                  uint32_t now);
/** Largest number of bytes one data segment takes in this frame format
 *  (TERN_DATA_FORMAT_*): 541 or 1021. */
size_t tern_svc_data_max(unsigned format);
/** Send bytes over the data link (§9.5): reliable, to one station, as the
 *  next segment in order; or, reliable 0, as a datagram to a station, a
 *  group or everyone. One at a time, as tern_svc_send(): the outcome comes
 *  as TERN_SVC_EV_OUT, and the next segment handed over right then follows
 *  the ack without waiting for the channel. Returns the number of the
 *  transmission or -1. */
int tern_svc_data(struct tern_svc *s, uint64_t dst, unsigned port, const uint8_t *bytes,
                  size_t len, int reliable, unsigned format, uint32_t now);
/** Give up the message being sent; no event follows. */
void tern_svc_cancel(struct tern_svc *s);
/** State of the message being sent, TERN_SVC_FREE when none. */
enum tern_svc_state tern_svc_state(const struct tern_svc *s);

/** A gateway passes a message on that it heard on its other channel
 *  (§9.7): a relayed copy to dst that names its origin and the origin's
 *  number, with acknowledgement and TERN_RELAY_ATTEMPTS attempts. What
 *  becomes of it comes as TERN_SVC_EV_RELAY_DONE or _FAILED, and no ack is
 *  passed on here: the origin does not listen on this channel. One at a
 *  time. Returns the number of the transmission or -1. */
int tern_svc_relay_far(struct tern_svc *s, uint64_t dst, uint64_t origin, uint8_t origin_number,
                       const char *text, uint32_t now);
/** ... and tells the origin, on the origin's channel, that its message
 *  number `number` arrived: the ack a relay passes on (§9.1.1 step 5).
 *  Returns 0 or -1. */
int tern_svc_pass_ack(struct tern_svc *s, uint64_t origin, uint8_t number, uint32_t now);
/** A text to all or to a group heard on the other channel of a gateway
 *  (§9.7), sent once as a relayed copy that names its origin. What became of
 *  it comes as TERN_SVC_EV_RELAY_DONE. One at a time, with
 *  tern_svc_relay_far(). Returns the number of the transmission or -1. */
int tern_svc_relay_text_far(struct tern_svc *s, uint64_t dst, uint64_t origin,
                            uint8_t origin_number, const char *text, uint32_t now);
/** A gateway takes a message over (§9.7): the ack with `held` (§10.8)
 *  to its origin for its number, not before `due`. The origin's attempts
 *  end; the report that it arrived follows with tern_svc_pass_ack().
 *  Returns 0 or -1. */
int tern_svc_hold(struct tern_svc *s, uint64_t origin, uint8_t number, uint32_t due);

/** Ask who is there (§9.4): everyone (TERN_ADDR_ALL) or one station. The
 *  answers arrive as TERN_SVC_EV_ANSWER. Returns the number or -1. */
int tern_svc_query(struct tern_svc *s, uint64_t dst, uint32_t now);

/** Send a beacon (§9.4) once the channel is free, not before delay_ms from
 *  now. info: station information to send along, NULL for the plain beacon
 *  of 200 ms. flags: head flags (a repeater sets TERN_FLAG_REPEATED, §10).
 *  Returns the number or -1. */
int tern_svc_beacon(struct tern_svc *s, uint32_t now, uint32_t delay_ms,
                    const struct tern_info *info, uint8_t flags);
/** Send a beacon (§9.4) with frames the caller has packed: n frames of
 *  TERN_DATA_PAYLOAD bytes each, 0 … 3 (TERN_SVC_JOB_FRAMES), one after
 *  the other in `frames`. dst: TERN_ADDR_ALL, or a repeater (a report of
 *  presence that names no interval, as after a change of repeater, §9.9).
 *  Sent once the channel is free, not before delay_ms from now. Returns the
 *  number or -1. */
int tern_svc_beacon_frames(struct tern_svc *s, uint64_t dst, uint32_t now, uint32_t delay_ms,
                           const uint8_t *frames, unsigned n, uint8_t flags);
/** Tell a repeater that this station is in reach (§9.4, presence at a
 *  repeater): a plain beacon addressed to dst, sent once the channel is
 *  free, not before delay_ms from now. The caller keeps the rules of §9.4
 *  (not into speech, the slot behind the repeater's beacon, about a
 *  minute). Returns the number or -1. */
int tern_svc_beacon_to(struct tern_svc *s, uint64_t dst, uint32_t now, uint32_t delay_ms);
/** The same for a radio that reports less often (§9.4 rule 8): interval is
 *  the code the head of the report names in its `profile` field, 0 … 4
 *  (tern_presence_code()); with 0 this is tern_svc_beacon_to(). The report
 *  has no frames, so the field is never the format of DATA frames, and its
 *  kind is beacon, so it is never the profile of speech. Returns the number,
 *  or -1 for a code that is not assigned, for a dst that is a group or
 *  everyone, and when no transmission can be taken. */
int tern_svc_presence(struct tern_svc *s, uint64_t dst, uint32_t now, uint32_t delay_ms,
                      unsigned interval);
/** The same with the stations messages are held for as a second frame
 *  (§9.4); mail NULL: as tern_svc_beacon(). Needs info. */
int tern_svc_beacon_mail(struct tern_svc *s, uint32_t now, uint32_t delay_ms,
                         const struct tern_info *info, const struct tern_mail *mail,
                         uint8_t flags);

/** The same with a room this station hosts as a further frame (§9.6);
 *  mail and room may each be NULL. Needs info. */
int tern_svc_beacon_rooms(struct tern_svc *s, uint32_t now, uint32_t delay_ms,
                          const struct tern_info *info, const struct tern_mail *mail,
                          const struct tern_room_info *room, uint8_t flags);
/** ... and with as many rooms as fit behind the other frames: `rooms` of
 *  them are offered, the return value tells through *taken how many went in
 *  (two without a mail frame, one with it). */
int tern_svc_beacon_list(struct tern_svc *s, uint32_t now, uint32_t delay_ms,
                         const struct tern_info *info, const struct tern_mail *mail,
                         const struct tern_room_info *room, unsigned rooms, unsigned *taken,
                         uint8_t flags);
/** ... and with the stations in reach (format 4, §9.4) for a repeater that
 *  counts them; present NULL: as tern_svc_beacon_list(). Needs info. A
 *  beacon carries at most three frames (TERN_SVC_JOB_FRAMES), filled in
 *  this order: the station information, the mail frame, the stations in
 *  reach, then as many rooms as still fit (*taken tells how many: two with
 *  neither mail nor present, one with one of them, none with both). What
 *  does not fit is left out, never one of the frames before it: a sender
 *  with more frames than a beacon holds offers them in turn from beacon to
 *  beacon (§9.4) by passing NULL for those whose turn it is not. */
int tern_svc_beacon_present(struct tern_svc *s, uint32_t now, uint32_t delay_ms,
                            const struct tern_info *info, const struct tern_mail *mail,
                            const struct tern_present *present,
                            const struct tern_room_info *room, unsigned rooms, unsigned *taken,
                            uint8_t flags);
/** The same with a notice (format 5, §9.4), NULL for none: it stands behind
 *  the list of stations in reach and before the rooms. A frame that does not
 *  fit is left out, as above; the sender chooses which frames take their
 *  turn (rule 3). */
int tern_svc_beacon_notice(struct tern_svc *s, uint32_t now, uint32_t delay_ms,
                           const struct tern_info *info, const struct tern_mail *mail,
                           const struct tern_present *present,
                           const struct tern_notice *notice,
                           const struct tern_room_info *room, unsigned rooms, unsigned *taken,
                           uint8_t flags);

/** A repeater tells a station how it arrived (kind 13, §8.5, §10.10):
 *  one DATA frame addressed to dst, sent as an answer is (§8.4), as soon as
 *  the channel is not in use. flags: head flags, a repeater sets
 *  TERN_FLAG_REPEATED; relay wanted, hops and ack wanted are never sent
 *  with a report. Nobody answers it. Radios send no reports. Returns the
 *  number of the transmission, or -1 without a report, for a dst that is a
 *  group or everyone, and when no transmission can be taken. */
int tern_svc_report(struct tern_svc *s, uint64_t dst, uint32_t now,
                    const struct tern_repeater_report *report, uint8_t flags);

/** Write into a room (§9.6): the text goes to the room's host, which
 *  acknowledges it as a message is acknowledged; the outcome comes as
 *  TERN_SVC_EV_OUT. One at a time, as tern_svc_send(). Returns the number
 *  of the transmission or -1. */
int tern_svc_room_text(struct tern_svc *s, uint64_t host, uint16_t group, const char *text,
                       uint32_t now);
/** A gateway writes into a room for a station on its other channel (§9.7):
 *  as tern_svc_room_text(), and the host takes `writer` and its number
 *  `writer_number` for who wrote the text. */
int tern_svc_room_text_for(struct tern_svc *s, uint64_t host, uint16_t group, uint64_t writer,
                           uint8_t writer_number, const char *text, uint32_t now);
/** Host: hand a text out to a room, once. run, seq: the run of its numbers
 *  and its number in the room; writer, writer_number: who wrote it and that
 *  station's transmission number; time: seconds since 1970, 0 unknown. One
 *  at a time. Returns the number of the transmission or -1. */
int tern_svc_room_copy(struct tern_svc *s, uint16_t group, uint8_t run, uint16_t seq,
                       uint64_t writer, uint8_t writer_number, uint32_t time, const char *text,
                       uint32_t now);
/** Ask a host for the texts first … last of a room in this run of its
 *  numbers, not before delay_ms from now. Returns the number or -1. */
int tern_svc_room_request(struct tern_svc *s, uint64_t host, uint16_t group, uint8_t run,
                          uint16_t first, uint16_t last, uint32_t now, uint32_t delay_ms);

/** The receiver has left the channel (a gateway goes to its other one,
 *  §9.7): what it heard of a transmission that has not ended is dropped,
 *  except a message that waits for the repeat of its blocks. */
void tern_svc_rx_gone(struct tern_svc *s);

/** Feed an event of the link receiver. */
void tern_svc_rx(struct tern_svc *s, const struct tern_rx_ev *ev, uint32_t now,
                 tern_svc_cb cb, void *user);

/** Call every few milliseconds while not transmitting. busy: the channel
 *  is in use (Tern sync or RSSI above the busy threshold, §8.4). Returns 1
 *  with a transmission to send now in *tx: start it with tern_tx_start()
 *  and tern_tx_set_frames(), take the DATA frames from
 *  tern_svc_tx_frame(), then call tern_svc_tx_done(). */
int tern_svc_poll(struct tern_svc *s, uint32_t now, int busy, struct tern_svc_tx *tx,
                  tern_svc_cb cb, void *user);
/** The i-th DATA frame of the transmission handed out: its payload bytes
 *  (17 or 32, tern_data_payload(tx.head.profile)), and its block number
 *  in *block. */
const uint8_t *tern_svc_tx_frame(const struct tern_svc *s, unsigned i, uint8_t *block);
/** The transmission handed out is on the air completely. */
void tern_svc_tx_done(struct tern_svc *s, uint32_t now, tern_svc_cb cb, void *user);

/** 1 while there is something to send or an answer is awaited: the radio
 *  should not go to sleep. */
int tern_svc_pending(const struct tern_svc *s);

#ifdef __cplusplus
}
#endif
#endif
