/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

#include <string.h>
#include "tern/frame.h"
#include "tern/bits.h"
#include "tern/conv.h"
#include "tern/crc.h"
#include "tern/interleave.h"
#include "tern/whiten.h"

unsigned tern_frame_rate_inv(enum tern_width w, size_t ninfo)
{
    /* code rate up to 4/9: the rate-1/3 code, repeated or punctured */
    return 9 * (ninfo + TERN_TAIL_BITS) <= 4 * tern_coded_bits(w) ? TERN_RATE_THIRD
                                                                   : TERN_RATE_HALF;
}

/* Scratch buffers are static: the library is used from one thread at a
 * time, and radio firmware threads have small stacks (a rule of this
 * library, not of the specification). */
static uint8_t s_coded[TERN_CONV_MAX_CODED];
static uint8_t s_matched[TERN_CODED_BITS_MAX];
static int8_t s_white[TERN_CODED_BITS_MAX];
static int8_t s_deint[TERN_CODED_BITS_MAX];
static int8_t s_full[TERN_CONV_MAX_CODED];

void tern_frame_code(enum tern_width w, const uint8_t *info, size_t ninfo,
                       uint8_t *chan)
{
    uint8_t *coded = s_coded;
    uint8_t *matched = s_matched;
    size_t n = tern_coded_bits(w);
    size_t N = tern_conv_encode(info, ninfo, tern_frame_rate_inv(w, ninfo), coded);
    tern_rate_match(coded, N, matched, n);
    tern_interleave_bits(w, matched, chan);
}

void tern_frame_whiten(enum tern_width w, uint8_t *chan)
{
    tern_whiten_bits(chan, tern_coded_bits(w));
}

void tern_frame_encode(enum tern_width w, const uint8_t *info, size_t ninfo,
                       uint8_t *chan)
{
    tern_frame_code(w, info, ninfo, chan);
    tern_frame_whiten(w, chan);
}

int tern_frame_decode(enum tern_width w, const int8_t *soft, size_t ninfo,
                      uint8_t *info)
{
    int8_t *white = s_white;
    int8_t *deint = s_deint;
    int8_t *full = s_full;
    size_t n = tern_coded_bits(w);
    unsigned r = tern_frame_rate_inv(w, ninfo);
    size_t N = tern_conv_coded_len(ninfo, r);
    if (N > TERN_CONV_MAX_CODED)
        return -1;
    memcpy(white, soft, n);
    tern_whiten_soft(white, n);
    tern_deinterleave_soft(w, white, deint);
    tern_rate_dematch(deint, n, full, N);
    return tern_conv_decode(full, ninfo, r, info);
}

/* §2.1: dibit b1 b0 -> symbol */
static const int8_t dibit_to_sym[4] = { +1, +3, -1, -3 };

void tern_bits_to_symbols(const uint8_t *bits, size_t nbits, int8_t *symbols)
{
    for (size_t i = 0; i + 1 < nbits; i += 2)
        symbols[i / 2] = dibit_to_sym[(bits[i] << 1) | bits[i + 1]];
}

void tern_symbols_to_bits(const int8_t *symbols, size_t nsym, uint8_t *bits)
{
    for (size_t i = 0; i < nsym; i++) {
        int8_t s = symbols[i];
        bits[2 * i] = s < 0;
        bits[2 * i + 1] = (s == 3 || s == -3);
    }
}

/* eight levels: sign, then the magnitude in Gray order */
static const int8_t tribit_to_sym[8] = { +1, +3, +7, +5, -1, -3, -7, -5 };

void tern_bits_to_symbols8(const uint8_t *bits, size_t nbits, int8_t *symbols)
{
    for (size_t i = 0; i + 2 < nbits; i += 3)
        symbols[i / 3] = tribit_to_sym[(bits[i] << 2) | (bits[i + 1] << 1) | bits[i + 2]];
}

void tern_symbols8_to_bits(const int8_t *symbols, size_t nsym, uint8_t *bits)
{
    for (size_t i = 0; i < nsym; i++) {
        const int8_t s = symbols[i];
        const int m = s < 0 ? -s : s;
        bits[3 * i] = s < 0;
        bits[3 * i + 1] = m >= 5;
        bits[3 * i + 2] = m == 3 || m == 5;
    }
}

void tern_sync_symbols(enum tern_frame_type t, int8_t *symbols)
{
    uint16_t w = tern_sync_word(t);
    for (int i = 0; i < TERN_SYNC_SYMBOLS; i++)
        symbols[i] = ((w >> (15 - i)) & 1) ? 3 : -3;
}

void tern_frame_symbols(enum tern_width w, enum tern_frame_type t,
                        const uint8_t *chan, int8_t *symbols)
{
    tern_sync_symbols(t, symbols);
    if (tern_width_eight(w)) {
        /* the outer symbols of this alphabet */
        for (int i = 0; i < TERN_SYNC_SYMBOLS; i++)
            symbols[i] = symbols[i] > 0 ? 7 : -7;
        tern_bits_to_symbols8(chan, tern_coded_bits(w), symbols + TERN_SYNC_SYMBOLS);
        return;
    }
    tern_bits_to_symbols(chan, tern_coded_bits(w), symbols + TERN_SYNC_SYMBOLS);
}

/* ---- callsigns ---- */
static const char b40[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-/.";

uint64_t tern_call_encode(const char *call)
{
    if (call == NULL || call[0] == '\0')
        return TERN_ADDR_ALL;
    uint64_t v = 0;
    size_t len = strlen(call);
    if (len > 9)
        len = 9;
    for (size_t i = len; i-- > 0;) {
        char c = call[i];
        if (c >= 'a' && c <= 'z')
            c = (char)(c - 'a' + 'A');
        const char *p = strchr(b40, c);
        unsigned d = p ? (unsigned)(p - b40) : 0;
        v = v * 40 + d;
    }
    return v;
}

void tern_call_decode(uint64_t v, char out[TERN_CALL_MAX])
{
    const uint64_t max = 262144000000000ULL; /* 40^9 */
    if (v >= max) {
        out[0] = '\0';
        return;
    }
    int n = 0;
    while (v > 0 && n < 9) {
        out[n++] = b40[v % 40];
        v /= 40;
    }
    while (n > 0 && out[n - 1] == ' ')
        n--;
    out[n] = '\0';
}

/* ---- head ---- */
void tern_head_pack(const struct tern_head *h, uint8_t *bits)
{
    uint8_t b[TERN_HEAD_BYTES] = { 0 };
    size_t p = 0;
    p = tern_bits_put(b, p, h->src, 48);
    p = tern_bits_put(b, p, h->dst, 48);
    p = tern_bits_put(b, p, h->version, 4);
    p = tern_bits_put(b, p, h->kind, 4);
    p = tern_bits_put(b, p, h->profile, 4);
    p = tern_bits_put(b, p, h->flags, 8);
    p = tern_bits_put(b, p, h->number, 8);
    p = tern_bits_put(b, p, h->count, 8);
    p = tern_bits_put(b, p, h->quality, 8);
    p = tern_bits_put(b, p, h->caps & 15u, 4);
    tern_bits_put(b, p, tern_crc16(b, 18), 16);
    tern_bits_unpack(b, TERN_HEAD_BITS, bits);
}

int tern_head_unpack(const uint8_t *bits, struct tern_head *h)
{
    uint8_t b[TERN_HEAD_BYTES];
    tern_bits_pack(bits, TERN_HEAD_BITS, b);
    if (tern_crc16(b, 18) != (uint16_t)tern_bits_get(b, 144, 16))
        return 0;
    h->src = tern_bits_get(b, 0, 48);
    h->dst = tern_bits_get(b, 48, 48);
    h->version = (uint8_t)tern_bits_get(b, 96, 4);
    h->kind = (uint8_t)tern_bits_get(b, 100, 4);
    h->profile = (uint8_t)tern_bits_get(b, 104, 4);
    h->flags = (uint8_t)tern_bits_get(b, 108, 8);
    h->number = (uint8_t)tern_bits_get(b, 116, 8);
    h->count = (uint8_t)tern_bits_get(b, 124, 8);
    h->quality = (uint8_t)tern_bits_get(b, 132, 8);
    h->caps = (uint8_t)tern_bits_get(b, 140, 4);
    return 1;
}

/* ---- voice ---- */
void tern_voice_pack(unsigned profile, uint8_t side, const uint8_t *codec, uint8_t *bits)
{
    uint8_t b[1 + TERN_CODEC_BYTES_MAX + 1];
    const unsigned cbytes = tern_profile_codec_bits(profile) / 8;
    b[0] = side;
    if (codec)
        memcpy(b + 1, codec, cbytes);
    else
        memset(b + 1, 0, cbytes);
    b[1 + cbytes] = tern_crc8(b, 1 + cbytes);
    tern_bits_unpack(b, tern_profile_voice_bits(profile), bits);
}

int tern_voice_unpack(unsigned profile, const uint8_t *bits, uint8_t *side, uint8_t *codec)
{
    uint8_t b[1 + TERN_CODEC_BYTES_MAX + 1];
    const unsigned cbytes = tern_profile_codec_bits(profile) / 8;
    tern_bits_pack(bits, tern_profile_voice_bits(profile), b);
    *side = b[0];
    memcpy(codec, b + 1, cbytes);
    /* Long range has no checksum (§5.3): every frame counts as good */
    return !tern_profile_checksum(profile) || tern_crc8(b, 1 + cbytes) == b[1 + cbytes];
}

/* ---- data ---- */
unsigned tern_data_payload(unsigned format)
{
    return format == TERN_DATA_FORMAT_DATA ? TERN_DATA_PAYLOAD
         : format == TERN_DATA_FORMAT_FAST ? TERN_FAST_PAYLOAD
         : format == TERN_DATA_FORMAT_LONG ? TERN_LONG_PAYLOAD : 0;
}

unsigned tern_data_bits(unsigned format)
{
    return format == TERN_DATA_FORMAT_FAST ? TERN_FAST_BITS
         : format == TERN_DATA_FORMAT_LONG ? TERN_LONG_BITS : TERN_DATA_BITS;
}

enum tern_frame_type tern_data_frame_type(unsigned format)
{
    return format == TERN_DATA_FORMAT_FAST ? TERN_FT_DATA_FAST
         : format == TERN_DATA_FORMAT_LONG ? TERN_FT_DATA_LONG : TERN_FT_DATA;
}

unsigned tern_data_spread(unsigned format)
{
    return format == TERN_DATA_FORMAT_LONG ? TERN_SPREAD : 1;
}

int tern_frame_type_data_format(enum tern_frame_type t)
{
    return t == TERN_FT_DATA ? TERN_DATA_FORMAT_DATA : t == TERN_FT_DATA_FAST ? TERN_DATA_FORMAT_FAST
         : t == TERN_FT_DATA_LONG ? TERN_DATA_FORMAT_LONG : -1;
}

void tern_data_pack(unsigned format, uint8_t block, const uint8_t *payload, uint8_t *bits)
{
    uint8_t b[1 + TERN_DATA_PAYLOAD_MAX + 2];
    const unsigned n = tern_data_payload(format);
    b[0] = block;
    memcpy(b + 1, payload, n);
    uint16_t crc = tern_crc16(b, 1 + n);
    b[1 + n] = (uint8_t)(crc >> 8);
    b[2 + n] = (uint8_t)crc;
    tern_bits_unpack(b, tern_data_bits(format), bits);
}

int tern_data_unpack(unsigned format, const uint8_t *bits, uint8_t *block, uint8_t *payload)
{
    uint8_t b[1 + TERN_DATA_PAYLOAD_MAX + 2];
    const unsigned n = tern_data_payload(format);
    tern_bits_pack(bits, tern_data_bits(format), b);
    if (tern_crc16(b, 1 + n) != (uint16_t)((b[1 + n] << 8) | b[2 + n]))
        return 0;
    *block = b[0];
    memcpy(payload, b + 1, n);
    return 1;
}

/* ---- side channel ---- */
void tern_side_block(uint8_t type, const uint8_t content[15], uint8_t block[18])
{
    block[0] = type;
    memcpy(block + 1, content, 15);
    uint16_t crc = tern_crc16(block, 16);
    block[16] = (uint8_t)(crc >> 8);
    block[17] = (uint8_t)crc;
}

int tern_side_block_ok(const uint8_t block[18])
{
    return tern_crc16(block, 16) == (uint16_t)((block[16] << 8) | block[17]);
}

void tern_side_head_content(const struct tern_head *h, uint8_t content[15])
{
    memset(content, 0, 15);
    tern_bits_put(content, 0, h->src, 48);
    tern_bits_put(content, 48, h->dst, 48);
    content[12] = (uint8_t)((h->version << 4) | (h->kind & 15));
    content[13] = h->flags;
    content[14] = h->number;
}

int tern_side_head_parse(const uint8_t content[15], struct tern_head *h)
{
    memset(h, 0, sizeof(*h));
    h->src = tern_bits_get(content, 0, 48);
    h->dst = tern_bits_get(content, 48, 48);
    h->version = content[12] >> 4;
    h->kind = content[12] & 15;
    h->flags = content[13];
    h->number = content[14];
    h->count = 0;
    h->quality = TERN_QUALITY_UNKNOWN;
    return h->version == TERN_SPEC_VERSION;
}

void tern_side_via_content(const struct tern_via *v, uint8_t content[15])
{
    memset(content, 0, 15);
    tern_bits_put(content, 0, v->entry, 48);
    for (unsigned i = 0; i < TERN_VIA_NETWORK && v->network[i]; i++) {
        const uint8_t c = (uint8_t)v->network[i];
        content[6 + i] = (c >= 0x20 && c < 0x7f) ? c : (uint8_t)'?';
    }
    content[14] = v->hops;
}

int tern_side_via_parse(const uint8_t content[15], struct tern_via *v)
{
    memset(v, 0, sizeof(*v));
    v->entry = tern_bits_get(content, 0, 48);
    char call[TERN_CALL_MAX];
    tern_call_decode(v->entry, call);
    if (call[0] == '\0')
        return 0;
    unsigned i = 0;
    for (; i < TERN_VIA_NETWORK && content[6 + i]; i++) {
        if (content[6 + i] < 0x20 || content[6 + i] >= 0x7f)
            return 0;
        v->network[i] = (char)content[6 + i];
    }
    for (; i < TERN_VIA_NETWORK; i++)
        if (content[6 + i])
            return 0;               /* zero padded: nothing after the first zero */
    v->hops = content[14];
    return 1;
}
