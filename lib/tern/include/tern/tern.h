/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

/* Tern — constants of the air interface. Every value points at SPEC.md. */
#ifndef TERN_H
#define TERN_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TERN_SPEC_VERSION 3          /* SPEC.md §5.2 "version" */
#define TERN_SPEC_NAME "1.0"         /* the same as people write it */

/* §2.1. The value names the format of a frame on the air: the channel width
 * and the number of levels. TERN_NARROW8 and TERN_WIDE8 are the eight-level
 * formats: symbol rate, pulse shape and frame length of TERN_NARROW and
 * TERN_WIDE, three bits a symbol. */
enum tern_width { TERN_NARROW = 0, TERN_WIDE = 1, TERN_NARROW8 = 2, TERN_WIDE8 = 3 };
/** 1 for the formats of the wide channel (25 kHz, 9600 baud). */
static inline int tern_width_wide(enum tern_width w) { return w == TERN_WIDE || w == TERN_WIDE8; }
/** 1 for the formats with eight levels. */
static inline int tern_width_eight(enum tern_width w) { return w == TERN_NARROW8 || w == TERN_WIDE8; }

#define TERN_SAMPLE_RATE      48000
#define TERN_BAUD_NARROW      4800
#define TERN_BAUD_WIDE        9600
#define TERN_SPS_NARROW       (TERN_SAMPLE_RATE / TERN_BAUD_NARROW)   /* 10 */
#define TERN_SPS_WIDE         (TERN_SAMPLE_RATE / TERN_BAUD_WIDE)     /* 5 */
#define TERN_DEV_INNER_NARROW 800.0f    /* Hz, symbol +1 */
#define TERN_DEV_INNER_WIDE   1600.0f
/* Eight levels: symbols -7, -5 ... +7; Hz for the symbol +1 (half the
 * distance of two levels). The outer symbols lie at 2730 Hz; the RMS
 * deviation is that of the four-level alphabet (1787 against 1789 Hz) and
 * so is the occupied bandwidth (SPEC §2.1, Annex B). */
#define TERN_DEV_UNIT_NARROW8 390.0f
#define TERN_DEV_UNIT_WIDE8   780.0f    /* twice the narrow one, as for four levels */
#define TERN_RRC_ALPHA        0.5f
#define TERN_RRC_SPAN         8         /* symbols */

/* §3.1 */
#define TERN_FRAME_MS         40
#define TERN_SYNC_SYMBOLS     16
#define TERN_SYNC_BITS        32
#define TERN_SYMBOLS_NARROW   192
#define TERN_SYMBOLS_WIDE     384
#define TERN_PAYLOAD_SYMBOLS_NARROW (TERN_SYMBOLS_NARROW - TERN_SYNC_SYMBOLS) /* 176 */
#define TERN_PAYLOAD_SYMBOLS_WIDE   (TERN_SYMBOLS_WIDE - TERN_SYNC_SYMBOLS)   /* 368 */
#define TERN_CODED_BITS_NARROW (2 * TERN_PAYLOAD_SYMBOLS_NARROW)  /* 352 */
#define TERN_CODED_BITS_WIDE   (2 * TERN_PAYLOAD_SYMBOLS_WIDE)    /* 736 */
#define TERN_CODED_BITS_NARROW8 (3 * TERN_PAYLOAD_SYMBOLS_NARROW) /* 528 */
#define TERN_CODED_BITS_WIDE8   (3 * TERN_PAYLOAD_SYMBOLS_WIDE)   /* 1104 */
#define TERN_CODED_BITS_MAX    TERN_CODED_BITS_WIDE8

/* §2.2 */
#define TERN_PREAMBLE_SYMBOLS 384       /* 80 ms narrow */
#define TERN_SWITCH_SYMBOLS   384       /* 40 ms wide */

/* §3.2 sync words, bit 1 = symbol +3. A VOICE word names its profile. */
/* The numbers are fixed: programs pass them on (a repeater and its remote
 * receivers). 5 and 6 were the VOICE frames of the profiles HD (O25) and
 * Voice (C12), withdrawn with 1.0; their numbers stay out of use. */
enum tern_frame_type {
    TERN_FT_HEAD = 0,
    TERN_FT_VOICE = 1,        /* profile L12 */
    TERN_FT_DATA = 2,
    TERN_FT_END = 3,
    TERN_FT_VOICE_HDN = 4,    /* profile O12 */
    TERN_FT_WITHDRAWN_5 = 5,  /* no frame type: no sync word, never delivered */
    TERN_FT_WITHDRAWN_6 = 6,  /* no frame type: no sync word, never delivered */
    TERN_FT_DATA_FAST = 7,
    TERN_FT_DATA_LONG = 8,
    TERN_FT_VOICE_Q12 = 9,    /* profile Q12, frames in the format TERN_NARROW8 */
    TERN_FT_VOICE_Q25 = 10,   /* profile Q25, frames in the format TERN_WIDE8 */
    TERN_FT_VOICE_P12 = 11,   /* profile P12, frames in the format TERN_NARROW8 */
    TERN_FT_COUNT = 12,
    /* M17 frames, which a narrow demodulator delivers beside Tern's when
     * asked to (SPEC §6.1). They are not Tern frames: no sync word of §3.2
     * and no coding of §4; the payload is handed over as M17 sent it. */
    TERN_FT_M17_LSF = 16,
    TERN_FT_M17_STREAM,
    TERN_FT_M17_EOT           /* the end marker of an M17 transmission; no payload */
};
#define TERN_SYNC_HEAD      0x88F9
#define TERN_SYNC_VOICE     0x894F
#define TERN_SYNC_DATA      0x93D4
#define TERN_SYNC_END       0xA19D
#define TERN_SYNC_VOICE_HDN 0xC68B
/* 0xDA8C (HD) and 0xF4C8 (Voice) are withdrawn and not assigned again (SPEC §12.2) */
#define TERN_SYNC_DATA_FAST 0x87B2
#define TERN_SYNC_DATA_LONG 0xF8A1
#define TERN_SYNC_VOICE_Q12 0xCB70
#define TERN_SYNC_VOICE_Q25 0xC725
#define TERN_SYNC_VOICE_P12 0xF12C

/* §4 coding */
#define TERN_CONV_K       9
#define TERN_TAIL_BITS    (TERN_CONV_K - 1)
#define TERN_CONV_H0      0561          /* octal, rate 1/2 mother code, SPEC §4 step 2 */
#define TERN_CONV_H1      0753
#define TERN_CONV_G0      0557          /* octal, rate 1/3 mother code (Range) */
#define TERN_CONV_G1      0663
#define TERN_CONV_G2      0711
#define TERN_QPP_F1_NARROW 139
#define TERN_QPP_F2_NARROW 176
#define TERN_QPP_F1_WIDE   65
#define TERN_QPP_F2_WIDE   368
#define TERN_QPP_F1_NARROW8 59
#define TERN_QPP_F2_NARROW8 264
#define TERN_QPP_F1_WIDE8   97
#define TERN_QPP_F2_WIDE8   552
#define TERN_PN9_INIT      0x1FF

/* §5 frame contents, information bits without tail */
#define TERN_HEAD_BITS     160
#define TERN_HEAD_BYTES    (TERN_HEAD_BITS / 8)   /* 20 */
#define TERN_DATA_BITS     160
#define TERN_DATA_PAYLOAD  17
#define TERN_FAST_BITS     280          /* §5.4 DATA fast */
#define TERN_FAST_PAYLOAD  32
#define TERN_LONG_BITS     96           /* §5.4 DATA long */
#define TERN_LONG_PAYLOAD  9
#define TERN_DATA_PAYLOAD_MAX TERN_FAST_PAYLOAD
#define TERN_DATA_PAYLOAD_MIN TERN_LONG_PAYLOAD
#define TERN_SIDE_BITS     8            /* §5.3: one byte of the side channel per voice frame */
#define TERN_CODEC_BYTES_MAX 80         /* codec bytes of a voice frame: Q25 */
#define TERN_SIDE_BLOCK    18           /* ... and 18 of them make a block */
#define TERN_VOICE_CRC_BITS 8
#define TERN_SIDE_HEAD_EVERY 3          /* at least every third block is a head block */
#define TERN_CALL_MAX      10           /* 9 characters + NUL */
#define TERN_TEXT_MAX      208          /* side channel text: 16 segments of 13 bytes */

#define TERN_ADDR_ALL      0xFFFFFFFFFFFFULL
#define TERN_ADDR_GROUP    0xFFFF00000000ULL

/* §6 profiles */
enum tern_profile {
    TERN_PROFILE_RANGE = 0,   /* L12: Codec2 1600, four levels, spread over four frames */
    /* 1 was Voice (C12): withdrawn, not a profile */
    TERN_PROFILE_HDN   = 2,   /* O12: Opus 7 kbit/s, four levels */
    TERN_PROFILE_Q12   = 3,   /* Q12: Opus 10 kbit/s, eight levels, narrow */
    /* 4 was HD (O25): withdrawn, not a profile */
    TERN_PROFILE_Q25   = 5,   /* Q25: Opus 16 kbit/s, eight levels, wide */
    TERN_PROFILE_P12   = 6,   /* P12: Opus 8 kbit/s under a strong code, eight levels, narrow */
    TERN_PROFILE_COUNT = 7    /* ids below this */
};
#define TERN_SPREAD 4         /* §4 step 5: Range voice frames travel in this many frames */

/* §8.1 kinds */
enum tern_kind {
    TERN_KIND_VOICE = 1,
    TERN_KIND_TEXT = 2,
    TERN_KIND_MESSAGE = 3,
    TERN_KIND_ACK = 4,
    TERN_KIND_QUERY = 5,
    TERN_KIND_ANSWER = 6,
    TERN_KIND_BEACON = 7,
    TERN_KIND_REPEAT = 8,
    TERN_KIND_DATA = 9,
    TERN_KIND_ROOM_TEXT = 10,     /* a text for a room, to its host (§9.6) */
    TERN_KIND_ROOM_COPY = 11,     /* the host hands it out to the room */
    TERN_KIND_ROOM_REQUEST = 12,  /* a radio asks the host for texts it missed */
    TERN_KIND_REPORT = 13         /* a repeater tells a station how it arrived (§8.5, §10.10) */
};

/* §5.2 flags */
#define TERN_FLAG_RELAY      0x80
#define TERN_FLAG_HOPS_SHIFT 5
#define TERN_FLAG_HOPS_MASK  0x60
#define TERN_FLAG_RELAYED    0x10
#define TERN_FLAG_ACK        0x08
#define TERN_FLAG_REPEATED   0x04       /* set by a repeater, §10 */
#define TERN_FLAG_HELD       0x02       /* in an ack: a repeater took the message over, §10.8 */

/* §5.2 capabilities: what the sender can receive */
#define TERN_CAP_LINEAR      0x1
#define TERN_CAP_WIDE        0x2
#define TERN_CAP_40K         0x4
#define TERN_CAP_EIGHT       0x8        /* the eight-level formats: the narrow one, and with
                                         * TERN_CAP_WIDE the wide one */

/* §5.2 "profile" of a transmission with DATA frames. In a beacon without
 * frames that is addressed to a repeater the field names instead how often
 * the radio reports (§9.4 rule 8, tern_presence_seconds() in service.h): it
 * is the profile of a voice transmission only where the kind is voice. */
#define TERN_DATA_FORMAT_DATA 0
#define TERN_DATA_FORMAT_FAST 1
#define TERN_DATA_FORMAT_LONG 2

#define TERN_QUALITY_UNKNOWN 0xFF

/** Codec payload bits per frame for a profile (§6), 0 for an invalid id. */
unsigned tern_profile_codec_bits(unsigned profile);
/** Format of the voice frames of a profile (§6): its channel width, and
 *  TERN_NARROW8 or TERN_WIDE8 where they have eight levels. */
enum tern_width tern_profile_width(unsigned profile);
/** 1 when the voice frames of this profile carry a CRC-8 (§5.3): every
 *  profile but Long range. */
int tern_profile_checksum(unsigned profile);
/** Information bits (without tail) of a voice frame in this profile: side
 *  channel byte, codec payload and, where the profile has one, the CRC-8. */
unsigned tern_profile_voice_bits(unsigned profile);
/** Frames over which a voice frame of this profile is spread (§4 step 5): 1 or TERN_SPREAD. */
unsigned tern_profile_spread(unsigned profile);
/** The VOICE frame type (sync word) of a profile, TERN_FT_COUNT when invalid. */
enum tern_frame_type tern_profile_frame_type(unsigned profile);
/** The profile a VOICE frame type names, -1 when it is not a VOICE type. */
int tern_frame_type_profile(enum tern_frame_type t);
/** Coded bits per frame for a format: 352, 736, 528 or 1104. */
unsigned tern_coded_bits(enum tern_width w);
/** Sync word of a frame type. */
uint16_t tern_sync_word(enum tern_frame_type t);

#ifdef __cplusplus
}
#endif
#endif
