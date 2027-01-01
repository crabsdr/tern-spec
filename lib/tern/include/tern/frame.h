/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

/* Frame coding (SPEC.md §3–§5): information bits <-> channel bits, symbol
 * mapping, and the field layouts of head, data and side channel. */
#ifndef TERN_FRAME_H
#define TERN_FRAME_H
#include <stddef.h>
#include <stdint.h>
#include "tern/tern.h"
#ifdef __cplusplus
extern "C" {
#endif

/** Mother code for a frame of ninfo information bits in width w (SPEC §4
 *  step 2): rate 1/3 when 9 * (ninfo + 8) <= 4 * frame bits, else 1/2. */
unsigned tern_frame_rate_inv(enum tern_width w, size_t ninfo);

/** Information bits (one per byte, without tail) -> coded, rate matched,
 *  interleaved, whitened channel bits (tern_coded_bits(w) of them). */
void tern_frame_encode(enum tern_width w, const uint8_t *info, size_t ninfo,
                       uint8_t *chan);

/** Steps 1 to 4 of SPEC §4 only: coded, rate matched and interleaved, not
 *  yet whitened. For frames that are spread over frames before whitening. */
void tern_frame_code(enum tern_width w, const uint8_t *info, size_t ninfo,
                     uint8_t *chan);
/** Step 6: whiten tern_coded_bits(w) channel bits in place. */
void tern_frame_whiten(enum tern_width w, uint8_t *chan);

/** Inverse from soft channel bits. Returns the decoder quality (per mille)
 *  or -1 on a size error. */
int tern_frame_decode(enum tern_width w, const int8_t *soft, size_t ninfo,
                      uint8_t *info);

/** Dibits -> symbols (-3,-1,+1,+3), SPEC §2.1. nbits must be even. */
void tern_bits_to_symbols(const uint8_t *bits, size_t nbits, int8_t *symbols);
/** Hard symbols -> dibits. */
void tern_symbols_to_bits(const int8_t *symbols, size_t nsym, uint8_t *bits);
/** Tribits -> symbols of the eight-level format (-7, -5 ... +7). Of three
 *  consecutive channel bits the first is the sign (1 = negative); the other
 *  two give the magnitude in Gray order: 00 -> 1, 01 -> 3, 11 -> 5, 10 -> 7.
 *  nbits must be a multiple of three. */
void tern_bits_to_symbols8(const uint8_t *bits, size_t nbits, int8_t *symbols);
/** Hard symbols of the eight-level format -> tribits. */
void tern_symbols8_to_bits(const int8_t *symbols, size_t nsym, uint8_t *bits);
/** The 16 sync symbols of a frame type (+3 / -3). */
void tern_sync_symbols(enum tern_frame_type t, int8_t *symbols);
/** Whole frame: sync + payload symbols. symbols gets 192 or 384 entries. In
 *  the format TERN_NARROW8 they are symbols of the eight-level alphabet,
 *  the sync symbols +7 / -7. */
void tern_frame_symbols(enum tern_width w, enum tern_frame_type t,
                        const uint8_t *chan, int8_t *symbols);

/* ---- §5.1 callsigns ---- */
uint64_t tern_call_encode(const char *call);           /* "" -> everyone */
void tern_call_decode(uint64_t v, char out[TERN_CALL_MAX]); /* addresses -> "" */
static inline int tern_addr_is_group(uint64_t v)
{
    return v == TERN_ADDR_ALL || (v & 0xFFFF00000000ULL) == TERN_ADDR_GROUP;
}
static inline unsigned tern_addr_group(uint64_t v)
{
    return v == TERN_ADDR_ALL ? 0 : (unsigned)(v & 0xFFFF);
}
static inline uint64_t tern_addr_from_group(unsigned g)
{
    return g == 0 ? TERN_ADDR_ALL : (TERN_ADDR_GROUP | (g & 0xFFFF));
}

/* ---- §5.2 head ---- */
struct tern_head {
    uint64_t src, dst;
    uint8_t version, kind, profile, flags, number, count, quality;
    uint8_t caps;                  /* TERN_CAP_* */
};
/** Pack into 160 bits (20 bytes) with CRC; bits one per byte. */
void tern_head_pack(const struct tern_head *h, uint8_t *bits);
/** Unpack 160 bits; returns 0 on CRC error, 1 when good. */
int tern_head_unpack(const uint8_t *bits, struct tern_head *h);

/* ---- §5.3 voice ---- */
/** Information bits of a voice frame: side channel byte, codec payload
 *  (NULL: zeros) and the CRC-8 where the profile has one.
 *  tern_profile_voice_bits(profile) bits. */
void tern_voice_pack(unsigned profile, uint8_t side, const uint8_t *codec, uint8_t *bits);
/** Inverse; codec gets codec bits / 8 bytes. Returns 1 when the checksum is
 *  good, and always in a profile without one (Long range). */
int tern_voice_unpack(unsigned profile, const uint8_t *bits, uint8_t *side, uint8_t *codec);

/* ---- §5.4 data ---- */
/** Payload bytes of a DATA frame of this format (TERN_DATA_FORMAT_*): 17, 32 or 9; 0 unknown. */
unsigned tern_data_payload(unsigned format);
/** Information bits of such a frame: 160, 280 or 96. */
unsigned tern_data_bits(unsigned format);
enum tern_frame_type tern_data_frame_type(unsigned format);
/** Frames over which a frame of this format is spread (§4 step 5): TERN_SPREAD for DATA long, else 1. */
unsigned tern_data_spread(unsigned format);
/** The format a DATA frame type names, -1 when it is not a DATA type. */
int tern_frame_type_data_format(enum tern_frame_type t);
void tern_data_pack(unsigned format, uint8_t block, const uint8_t *payload, uint8_t *bits);
int tern_data_unpack(unsigned format, const uint8_t *bits, uint8_t *block, uint8_t *payload);

/* ---- §5.3 side channel ---- */
enum tern_side_type { TERN_SIDE_HEAD = 0, TERN_SIDE_TEXT = 1, TERN_SIDE_VIA = 2 };
/** Build an 18 byte block: type, 15 content bytes, CRC. */
void tern_side_block(uint8_t type, const uint8_t content[15], uint8_t block[18]);
/** Check a block's CRC; 1 when good. */
int tern_side_block_ok(const uint8_t block[18]);
/** Content of a head block from a head structure (15 bytes). */
void tern_side_head_content(const struct tern_head *h, uint8_t content[15]);
int tern_side_head_parse(const uint8_t content[15], struct tern_head *h);
/** Via block (§5.3, §10.11): the repeater where a transmission entered
 *  a network of repeaters, the network's name and the repeaters passed. */
#define TERN_VIA_NETWORK 8             /* bytes of the network name */
struct tern_via {
    uint64_t entry;                    /* callsign of the entry repeater, as src (§5.1) */
    char network[TERN_VIA_NETWORK + 1];   /* ASCII, NUL terminated */
    uint8_t hops;                      /* 1 for a direct neighbour */
};
/** Content of a via block (15 bytes); a longer network name is cut, bytes
 *  outside printable ASCII become '?'. */
void tern_side_via_content(const struct tern_via *v, uint8_t content[15]);
/** Read a via block's content; 0 when the entry is not a callsign or the
 *  name holds bytes outside printable ASCII. */
int tern_side_via_parse(const uint8_t content[15], struct tern_via *v);

#ifdef __cplusplus
}
#endif
#endif
