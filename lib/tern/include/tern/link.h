/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

/* Link layer (SPEC.md §5.3, §7): builds a transmission frame by frame and
 * turns received frames into events. Sits between the modem and the
 * application; no OS, no heap. */
#ifndef TERN_LINK_H
#define TERN_LINK_H
#include <stddef.h>
#include <stdint.h>
#include "tern/frame.h"
#include "tern/modem.h"
#ifdef __cplusplus
extern "C" {
#endif

/* ---- transmitter ---- */
enum tern_tx_stage {
    TERN_TX_IDLE = 0,
    TERN_TX_PREAMBLE,
    TERN_TX_HEAD1,
    TERN_TX_HEAD2,
    TERN_TX_SWITCH,
    TERN_TX_PAYLOAD,
    TERN_TX_FLUSH,                 /* spread profile: the last frames' rest */
    TERN_TX_END,
    TERN_TX_DONE
};

struct tern_tx {
    struct tern_head head;
    enum tern_width w;             /* width of the payload frames */
    enum tern_tx_stage stage;
    unsigned preamble_left;        /* 40 ms units of preamble still to send */
    int end_requested;
    unsigned frames;               /* payload frames sent */
    unsigned data_frames;          /* data kinds: DATA frames to send */
    int block_set;                 /* data kinds: block number given */
    uint8_t block_number;
    /* side channel */
    uint8_t block[TERN_SIDE_BLOCK];
    unsigned side_pos;             /* next byte of the block, 0..17 */
    unsigned blocks_since_head;
    unsigned blocks;               /* side channel blocks begun */
    int last_was_head;             /* the block before this one was a head block */
    int via_set;                   /* via blocks go out (tern_tx_set_via) */
    struct tern_via via;
    unsigned data_format;          /* data kinds: TERN_DATA_FORMAT_* */
    unsigned flush_left;
    /* spread profile: coded bits of the last voice frames, [0] the newest */
    uint8_t spread[TERN_SPREAD - 1][TERN_CODED_BITS_NARROW];
    char text[TERN_TEXT_MAX + 1];
    unsigned text_len;
    uint8_t text_number;
    unsigned text_segment;         /* next segment to send */
};

/** Start a transmission described by its head (kind, profile, callsigns).
 *  Voice kinds get payload frames from tern_tx_next(); other kinds end
 *  after the heads (count = 0) or after `count` data frames. */
void tern_tx_start(struct tern_tx *t, const struct tern_head *head);
/** Text that rides in the side channel of a voice transmission. May change
 *  while transmitting (typing); a new text gets a new number. */
void tern_tx_set_text(struct tern_tx *t, const char *text);
/** A repeater sending a transmission from a network of repeaters (§5.3,
 *  §10.11): via blocks take the place of head blocks, never the first
 *  block, only block 1, 4, 7 ... and only when the block before was a head
 *  block, so at least every third block stays a head block. NULL: none. */
void tern_tx_set_via(struct tern_tx *t, const struct tern_via *via);
/** End the transmission (PTT released): the voice frame handed to the next
 *  tern_tx_next() still goes out, then the END frame. */
void tern_tx_end(struct tern_tx *t);
/** 1 when the next tern_tx_next() needs codec bytes. */
int tern_tx_wants_codec(const struct tern_tx *t);
/** Data kinds: how many DATA frames this transmission carries, when that
 *  differs from head.count (a repeat of missing blocks, SPEC §9.1). Call
 *  after tern_tx_start(). */
void tern_tx_set_frames(struct tern_tx *t, unsigned frames);
/** A longer preamble than the 80 ms of SPEC §2.2, in frames of 40 ms: for
 *  packets to receivers that need time after the carrier comes up. Call
 *  after tern_tx_start(). */
void tern_tx_set_preamble(struct tern_tx *t, unsigned frames);
/** 1 when the next tern_tx_next() needs the payload bytes of a DATA frame
 *  (passed as `codec`): tern_tx_data_bytes() of them. */
int tern_tx_wants_data(const struct tern_tx *t);
/** Payload bytes of one DATA frame of this transmission: 17 or 32 (§5.4). */
unsigned tern_tx_data_bytes(const struct tern_tx *t);
/** Data kinds: block number of the next DATA frame (SPEC §5.4). Without
 *  this call the frames count from 0. */
void tern_tx_set_block(struct tern_tx *t, uint8_t block);
/** Produce the next 40 ms: symbols (192 narrow or 384 wide), *w tells which.
 *  With *w = TERN_NARROW8 or TERN_WIDE8 they are symbols of the eight-level
 *  alphabet (tern_mod_symbols8). Head frames are always TERN_NARROW; the END
 *  frame and the switch frame have four levels (TERN_NARROW, TERN_WIDE).
 *  codec: the codec payload for a voice frame (profile bits / 8 bytes),
 *  NULL for silence; for a DATA frame its 17 payload bytes. Returns the symbol count, 0 when the transmission is
 *  over. */
size_t tern_tx_next(struct tern_tx *t, const uint8_t *codec, int8_t *symbols,
                    enum tern_width *w);

/* ---- receiver ---- */
enum tern_rx_event {
    TERN_RX_HEAD,       /* a head (or end) frame decoded: ev->head */
    TERN_RX_VOICE,      /* codec bytes of one frame: ev->codec, ev->ok */
    TERN_RX_TEXT,       /* side channel text complete or grown: ev->text */
    TERN_RX_DATA,       /* a data frame: ev->block, ev->data */
    TERN_RX_VIA,        /* a via block, first or changed: ev->via (§5.3) */
    TERN_RX_END,        /* END frame or lock lost: transmission over */
};

struct tern_rx_ev {
    enum tern_rx_event type;
    const struct tern_head *head;  /* valid for HEAD, and for others once known */
    int head_valid;
    unsigned profile;
    enum tern_width w;
    const uint8_t *codec;          /* voice: the payload as decoded, also when ok is 0 */
    size_t codec_bytes;
    int ok;                        /* voice: checksum good, or a profile without one; data: always 1 */
    unsigned good_run;             /* voice: good frames in a row, this one included */
    int quality;                   /* Viterbi quality, per mille */
    uint8_t quality_byte;          /* §7.3 estimate for this transmission so far */
    const char *text;
    uint8_t block;
    const uint8_t *data;
    unsigned data_bytes;           /* 17 or 32 */
    const struct tern_via *via;    /* VIA, and for others once one came; else NULL */
};

typedef void (*tern_rx_cb)(void *user, const struct tern_rx_ev *ev);

/* SPEC §7.2: after a head that names a voice profile this library does not
 * know, VOICE frames count again with the last of this many that follow one
 * another in one profile, each with its own sync word found. */
#ifndef TERN_RX_FOLLOWED
#define TERN_RX_FOLLOWED 3
#endif

struct tern_rx {
    int open;                      /* inside a transmission */
    struct tern_head head;
    int head_valid;
    int profile_known;
    unsigned profile;
    int unknown;                   /* a head named a voice profile that is not known here: no VOICE
                                    * frame is reported until that transmission is over (SPEC §7.2).
                                    * Outlives tern_rx_lost(). */
    int run, run_type, run_at;     /* ... and the VOICE frames in a row since: how many, their type,
                                    * the demodulator's count at the last one */
    int foreign;                   /* a head or a head block named another version of the
                                    * specification: no VOICE and no DATA frame is reported until
                                    * the END frame, the loss of sync or the end of the carrier
                                    * (SPEC §5.2, §7.2) */
    enum tern_width w;
    unsigned frames, bad;
    /* side channel */
    uint8_t block[TERN_SIDE_BLOCK];    /* the last 18 side channel bytes */
    unsigned side_have;            /* how many of them are in a row */
    unsigned good_run;
    /* spread profile: soft bits of the last frames, [0] the newest */
    int8_t spread[TERN_SPREAD][TERN_CODED_BITS_NARROW];
    unsigned spread_frames;
    uint8_t data[TERN_DATA_PAYLOAD_MAX];
    char text[TERN_TEXT_MAX + 1];
    uint8_t text_number;
    unsigned text_len;
    uint16_t text_have;            /* bit per segment received */
    struct tern_via via;           /* the last via block of this transmission */
    int via_valid;
    /* quality */
    float nv_sum;
    unsigned nv_n;
    uint8_t codec[TERN_CODEC_BYTES_MAX];
};

void tern_rx_init(struct tern_rx *r);
/** Feed a frame from the demodulator. A frame of the format DATA whose sync
 *  word was not found (sync_errors 16) is the END frame when it holds the
 *  head of the transmission, and is not taken when no head is known: an END
 *  frame read as a DATA frame has a good CRC-16 (SPEC §3.2). */
void tern_rx_frame(struct tern_rx *r, const struct tern_demod_frame *f,
                   tern_rx_cb cb, void *user);
/** The demodulator lost the signal without an END frame. After a head with an
 *  unknown voice profile that happens three frames behind the head, while
 *  the transmission goes on: what the receiver knows about it is kept. */
void tern_rx_lost(struct tern_rx *r, tern_rx_cb cb, void *user);
/** The carrier is gone, so whatever was on the channel is over (SPEC §7.2):
 *  VOICE frames count again from the first, also behind a head that named
 *  an unknown voice profile. For receivers that see the carrier; one that
 *  does not need not call this. */
void tern_rx_carrier_gone(struct tern_rx *r);
/** Quality byte (§7.3) from the demodulator's noise variance (with
 *  TERN_NARROW8: counted in units of the eight-level alphabet). Provisional
 *  mapping from the channel simulator: C/N ~ 10 log10(0.8 / noise_var). */
uint8_t tern_quality_byte(float noise_var, enum tern_width w);
/** C/N in dB from a quality byte, -1 when unknown. */
int tern_quality_cn(uint8_t q);

#ifdef __cplusplus
}
#endif
#endif
