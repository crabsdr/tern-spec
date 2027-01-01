/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

#include <stdlib.h>
#include <string.h>
#include "check.h"
#include "tern/bits.h"
#include "tern/conv.h"
#include "tern/crc.h"
#include "tern/frame.h"
#include "tern/interleave.h"
#include "tern/whiten.h"

static uint32_t rng = 12345;
static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }

static void test_crc(void)
{
    CHECK_EQ(tern_crc16((const uint8_t *)"123456789", 9), 0x29B1);
}

static void test_pn9(void)
{
    uint8_t pn[16];
    tern_pn9(pn, 16);
    char s[17];
    for (int i = 0; i < 16; i++) s[i] = (char)('0' + pn[i]);
    s[16] = 0;
    fprintf(stderr, "PN9 first 16: %s\n", s);
    CHECK(strcmp(s, "1111111110000111") == 0);
}

static void test_interleaver(void)
{
    for (int w = 0; w < 2; w++) {
        unsigned n = tern_coded_bits((enum tern_width)w);
        uint8_t seen[TERN_CODED_BITS_MAX] = { 0 };
        for (unsigned i = 0; i < n; i++) seen[tern_interleave_pos((enum tern_width)w, i)]++;
        int ok = 1;
        for (unsigned i = 0; i < n; i++) if (seen[i] != 1) ok = 0;
        CHECK(ok);
    }
}

static void test_bits(void)
{
    uint8_t packed[4] = { 0 };
    size_t p = tern_bits_put(packed, 0, 0xABC, 12);
    p = tern_bits_put(packed, p, 0x5, 3);
    CHECK_EQ(p, 15);
    CHECK_EQ(tern_bits_get(packed, 0, 12), 0xABC);
    CHECK_EQ(tern_bits_get(packed, 12, 3), 5);
    uint8_t bits[15], re[4];
    tern_bits_unpack(packed, 15, bits);
    tern_bits_pack(bits, 15, re);
    CHECK(memcmp(packed, re, 2) == 0);
}

static void test_calls(void)
{
    char out[TERN_CALL_MAX];
    uint64_t v = tern_call_encode("DO1XX");
    tern_call_decode(v, out);
    CHECK(strcmp(out, "DO1XX") == 0);
    tern_call_decode(tern_call_encode("db0xyz-7"), out);
    CHECK(strcmp(out, "DB0XYZ-7") == 0);
    CHECK_EQ(tern_call_encode(""), TERN_ADDR_ALL);
    tern_call_decode(TERN_ADDR_ALL, out);
    CHECK(out[0] == 0);
    CHECK(tern_addr_is_group(tern_addr_from_group(42)));
    CHECK_EQ(tern_addr_group(tern_addr_from_group(42)), 42);
    CHECK_EQ(tern_addr_group(TERN_ADDR_ALL), 0);
    CHECK(!tern_addr_is_group(v));
}

/* Encode, corrupt a fraction of the channel bits, decode. Returns 1 when
 * the information came back unchanged. */
static int roundtrip(enum tern_width w, size_t ninfo, int flip_permille, int *q)
{
    uint8_t info[TERN_CONV_MAX_INFO], out[TERN_CONV_MAX_INFO];
    uint8_t chan[TERN_CODED_BITS_MAX];
    int8_t soft[TERN_CODED_BITS_MAX];
    size_t n = tern_coded_bits(w);
    for (size_t i = 0; i < ninfo; i++) info[i] = rnd() & 1;
    tern_frame_encode(w, info, ninfo, chan);
    for (size_t i = 0; i < n; i++) {
        int bit = chan[i];
        if ((int)(rnd() % 1000) < flip_permille) bit ^= 1;
        soft[i] = (int8_t)(bit ? 60 : -60);
    }
    *q = tern_frame_decode(w, soft, ninfo, out);
    return memcmp(info, out, ninfo) == 0;
}

static void test_frames(void)
{
    int q;
    /* clean */
    CHECK(roundtrip(TERN_NARROW, TERN_HEAD_BITS, 0, &q));
    CHECK_EQ(q, 1000);
    CHECK(roundtrip(TERN_NARROW, TERN_DATA_BITS, 0, &q));
    for (unsigned p = 0; p < TERN_PROFILE_COUNT; p++)
        CHECK(roundtrip(tern_profile_width(p), tern_profile_voice_bits(p), 0, &q));
    /* 5 % hard errors on a frame of the size of a head (rate 0.48): K=9 must cope */
    int good = 0;
    for (int i = 0; i < 50; i++)
        good += roundtrip(TERN_NARROW, TERN_HEAD_BITS, 50, &q);
    fprintf(stderr, "Head frames correct at 5%% hard errors: %d/50 (last q=%d)\n", good, q);
    CHECK(good >= 48);
    /* 10 % on the Range frame (rate 0.30) */
    good = 0;
    for (int i = 0; i < 50; i++)
        good += roundtrip(TERN_NARROW, tern_profile_voice_bits(TERN_PROFILE_RANGE), 100, &q);
    fprintf(stderr, "Range frames correct at 10%% hard errors: %d/50\n", good);
    CHECK(good >= 45);
    /* quality drops with errors */
    roundtrip(TERN_NARROW, TERN_HEAD_BITS, 50, &q);
    CHECK(q < 1000 && q > 700);
}

/* Bit by bit, as SPEC §4.2 words it: x^8 + x^4 + x + 1, start 0xFF */
static uint8_t crc8_reference(const uint8_t *data, size_t len)
{
    unsigned reg = 0xFF;
    for (size_t i = 0; i < len; i++)
        for (int b = 7; b >= 0; b--) {
            const unsigned in = (data[i] >> b) & 1u;
            const unsigned top = (reg >> 7) & 1u;
            reg = (reg << 1) & 0xFFu;
            if (top ^ in)
                reg ^= 0x13u;
        }
    return (uint8_t)reg;
}

static void test_head_data_side(void)
{
    struct tern_head h = { 0 }, r;
    h.src = tern_call_encode("DO1XX");
    h.dst = tern_addr_from_group(7);
    h.version = TERN_SPEC_VERSION;
    h.kind = TERN_KIND_VOICE;
    h.profile = TERN_PROFILE_Q25;
    h.flags = TERN_FLAG_RELAY | (2 << TERN_FLAG_HOPS_SHIFT);
    h.number = 200;
    h.count = 0;
    h.quality = 0x4A;
    uint8_t bits[TERN_HEAD_BITS];
    tern_head_pack(&h, bits);
    CHECK(tern_head_unpack(bits, &r));
    CHECK(r.src == h.src && r.dst == h.dst && r.kind == h.kind && r.profile == h.profile
          && r.flags == h.flags && r.number == h.number && r.quality == h.quality
          && r.version == TERN_SPEC_VERSION);
    bits[3] ^= 1;
    CHECK(!tern_head_unpack(bits, &r));

    uint8_t payload[TERN_DATA_PAYLOAD], pl2[TERN_DATA_PAYLOAD], blk;
    for (int i = 0; i < TERN_DATA_PAYLOAD; i++) payload[i] = (uint8_t)(i * 7);
    uint8_t dbits[TERN_DATA_BITS];
    tern_data_pack(TERN_DATA_FORMAT_DATA, 9, payload, dbits);
    CHECK(tern_data_unpack(TERN_DATA_FORMAT_DATA, dbits, &blk, pl2));
    CHECK_EQ(blk, 9);
    CHECK(memcmp(payload, pl2, TERN_DATA_PAYLOAD) == 0);
    dbits[40] ^= 1;
    CHECK(!tern_data_unpack(TERN_DATA_FORMAT_DATA, dbits, &blk, pl2));

    /* DATA fast: 32 bytes, 280 information bits (SPEC §5.4) */
    uint8_t fast[TERN_FAST_PAYLOAD], fast2[TERN_FAST_PAYLOAD], fbits[TERN_FAST_BITS];
    for (int i = 0; i < TERN_FAST_PAYLOAD; i++) fast[i] = (uint8_t)(255 - i * 5);
    CHECK_EQ(tern_data_bits(TERN_DATA_FORMAT_FAST), 280);
    CHECK_EQ(tern_data_payload(TERN_DATA_FORMAT_FAST), 32);
    tern_data_pack(TERN_DATA_FORMAT_FAST, 200, fast, fbits);
    CHECK(tern_data_unpack(TERN_DATA_FORMAT_FAST, fbits, &blk, fast2));
    CHECK_EQ(blk, 200);
    CHECK(memcmp(fast, fast2, TERN_FAST_PAYLOAD) == 0);
    fbits[279] ^= 1;
    CHECK(!tern_data_unpack(TERN_DATA_FORMAT_FAST, fbits, &blk, fast2));

    /* voice frames: side byte, codec, CRC-8 but in Long range (SPEC §5.3, §4.2) */
    /* 1 (Voice) and 4 (HD) are withdrawn: no profile, no bits */
    static const unsigned vbits[TERN_PROFILE_COUNT] = { 72, 0, 296, 416, 0, 656, 336 };
    for (unsigned p = 0; p < TERN_PROFILE_COUNT; p++) {
        CHECK_EQ(tern_profile_voice_bits(p), vbits[p]);
        if (!vbits[p])
            continue;
        uint8_t codec[TERN_CODEC_BYTES_MAX], codec2[TERN_CODEC_BYTES_MAX], vb[656], side;
        const unsigned cb = tern_profile_codec_bits(p) / 8;
        for (unsigned i = 0; i < cb; i++) codec[i] = (uint8_t)(i * 13 + p);
        tern_voice_pack(p, 0xA5, codec, vb);
        CHECK(tern_voice_unpack(p, vb, &side, codec2));
        CHECK_EQ(side, 0xA5);
        CHECK(memcmp(codec, codec2, cb) == 0);
        CHECK_EQ((unsigned)tern_profile_checksum(p), p == TERN_PROFILE_RANGE ? 0u : 1u);
        if (!tern_profile_checksum(p)) {
            /* no checksum: a wrong bit comes through as it is */
            vb[20] ^= 1;
            CHECK(tern_voice_unpack(p, vb, &side, codec2));
            CHECK(memcmp(codec, codec2, cb) != 0);
            CHECK(tern_frame_type_profile(tern_profile_frame_type(p)) == (int)p);
            continue;
        }
        /* every single wrong bit and every burst of up to 8 is seen */
        for (unsigned i = 0; i < vbits[p]; i += 7) {
            vb[i] ^= 1;
            CHECK(!tern_voice_unpack(p, vb, &side, codec2));
            for (unsigned j = 1; j < 8 && i + j < vbits[p]; j++) {
                vb[i + j] ^= 1;
                CHECK(!tern_voice_unpack(p, vb, &side, codec2));
            }
            for (unsigned j = 0; j < 8 && i + j < vbits[p]; j++) vb[i + j] ^= 1;
        }
        CHECK(tern_frame_type_profile(tern_profile_frame_type(p)) == (int)p);
    }
    CHECK(tern_profile_frame_type(7) == TERN_FT_COUNT && tern_frame_type_profile(TERN_FT_DATA) == -1);
    CHECK_EQ(tern_profile_spread(TERN_PROFILE_RANGE), 4);
    CHECK_EQ(tern_profile_spread(TERN_PROFILE_Q25), 1);
    /* CRC-8, polynomial 0x13, start 0xFF: check value over "123456789" */
    CHECK_EQ(tern_crc8((const uint8_t *)"123456789", 9), crc8_reference((const uint8_t *)"123456789", 9));

    uint8_t content[15], block[18];
    h.flags |= TERN_FLAG_REPEATED;
    h.caps = TERN_CAP_WIDE | TERN_CAP_LINEAR;
    tern_head_pack(&h, bits);
    CHECK(tern_head_unpack(bits, &r) && r.caps == h.caps && r.flags == h.flags);
    tern_side_head_content(&h, content);
    tern_side_block(TERN_SIDE_HEAD, content, block);
    CHECK(tern_side_block_ok(block));
    struct tern_head sh;
    CHECK(tern_side_head_parse(block + 1, &sh));
    CHECK(sh.src == h.src && sh.dst == h.dst && sh.kind == h.kind && sh.number == h.number
          && sh.flags == h.flags);
    block[5] ^= 0x10;
    CHECK(!tern_side_block_ok(block));
}

int main(void)
{
    test_crc();
    test_pn9();
    test_interleaver();
    test_bits();
    test_calls();
    test_frames();
    test_head_data_side();
    return CHECK_DONE();
}
