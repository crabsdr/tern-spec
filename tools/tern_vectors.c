/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 Dirk Reich (DO1XX) */
/* Test vectors of the air interface (SPEC.md §2 to §5 and §7.1), produced by
 * lib/tern: checksums, the whitening sequence, sync words, callsigns, and
 * for every frame format the coding chain of SPEC.md §4 step by step, from
 * the information bits to the symbols.
 *
 *   tern_vectors DIR
 *       Write the vector files into DIR (tests/vectors).
 *
 *   tern_vectors --check DIR
 *       Generate the files again in memory and compare them with those in
 *       DIR. Exit code 1 and the first differing line on a difference. This
 *       is the ctest test "vectors".
 *
 *   tern_vectors --random SEED COUNT
 *       COUNT transmissions with pseudo random content in the format of
 *       transmission.txt, to stdout: frames of lib/tern for a decoder under
 *       test.
 *
 *   tern_vectors --rx FILE
 *       Read transmissions in that format (only the segments are used),
 *       hand them to the receiver of lib/tern (tern_rx_frame) and print what
 *       it reports: frames of an encoder under test.
 *
 * Every chain is computed twice: with the single steps (tern_conv_encode,
 * tern_rate_match, tern_interleave_bits, tern_whiten_bits) and with the
 * functions a transmitter calls (tern_frame_encode, tern_tx_next). A
 * difference between the two ends the program with an error.
 *
 * File format: see the head of every file (file_head below).
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tern/bits.h"
#include "tern/conv.h"
#include "tern/crc.h"
#include "tern/frame.h"
#include "tern/interleave.h"
#include "tern/link.h"
#include "tern/whiten.h"

#define MAX_FRAMES 64                  /* payload frames of one transmission */
#define MAX_SEGMENTS (MAX_FRAMES + 12) /* preamble, heads, switch frame, flush, END */
#define MAX_UNIT TERN_CODEC_BYTES_MAX  /* payload bytes of a frame: Q25 */

static FILE *out;

static void die(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    fputs("tern_vectors: ", stderr);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
    exit(2);
}

/* ---- output ---- */

static const char *const type_name[TERN_FT_COUNT] = {
    [TERN_FT_HEAD] = "HEAD",           [TERN_FT_VOICE] = "VOICE_L12",
    [TERN_FT_DATA] = "DATA",           [TERN_FT_END] = "END",
    [TERN_FT_VOICE_HDN] = "VOICE_O12", [TERN_FT_DATA_FAST] = "DATA_FAST",
    [TERN_FT_DATA_LONG] = "DATA_LONG", [TERN_FT_VOICE_Q12] = "VOICE_Q12",
    [TERN_FT_VOICE_Q25] = "VOICE_Q25", [TERN_FT_VOICE_P12] = "VOICE_P12",
};

/* The frame types that have a sync word, in the order of the table in
 * SPEC.md §3.2. The numbers 5 and 6 of enum tern_frame_type are withdrawn. */
static const enum tern_frame_type sync_order[] = {
    TERN_FT_HEAD,      TERN_FT_VOICE,     TERN_FT_DATA,      TERN_FT_END,
    TERN_FT_VOICE_HDN, TERN_FT_DATA_FAST, TERN_FT_DATA_LONG, TERN_FT_VOICE_Q12,
    TERN_FT_VOICE_Q25, TERN_FT_VOICE_P12,
};
#define SYNC_WORDS (sizeof(sync_order) / sizeof(sync_order[0]))

/* Format of the frames of a type: that of its profile for a VOICE type,
 * narrow with four levels for every other one. The END frame is also sent
 * wide (four levels); the caller names that format itself. */
static enum tern_width type_width(enum tern_frame_type t)
{
    const int profile = tern_frame_type_profile(t);
    return profile < 0 ? TERN_NARROW : tern_profile_width((unsigned)profile);
}

/* "width = ..." and "levels = ..." of a vector */
static void put_format(enum tern_width w);

/* "key" or "key.index" */
static const char *key(const char *base, int index)
{
    static char buf[4][48];
    static unsigned turn;
    char *b = buf[turn++ & 3];
    if (index < 0)
        snprintf(b, sizeof(buf[0]), "%s", base);
    else
        snprintf(b, sizeof(buf[0]), "%s.%d", base, index);
    return b;
}

static void put_hex(const uint8_t *b, size_t n)
{
    if (n <= 32) {
        if (n)
            fputc(' ', out);
        for (size_t i = 0; i < n; i++)
            fprintf(out, "%02X", b[i]);
    } else {
        for (size_t i = 0; i < n; i++) {
            if (i % 32 == 0)
                fputs("\n    ", out);
            fprintf(out, "%02X", b[i]);
        }
    }
    fputc('\n', out);
}

static void put_bytes(const char *k, const uint8_t *b, size_t n)
{
    fprintf(out, "%s =", k);
    put_hex(b, n);
}

static void put_bits(const char *k, const uint8_t *bits, size_t n)
{
    uint8_t packed[TERN_CONV_MAX_CODED / 8 + 1];
    tern_bits_pack(bits, n, packed);
    fprintf(out, "%s[%zu] =", k, n);
    put_hex(packed, (n + 7) / 8);
}

static void put_symbols(const char *k, const int8_t *s, size_t n)
{
    fprintf(out, "%s[%zu] =", k, n);
    for (size_t i = 0; i < n; i++) {
        if (i % 16 == 0)
            fputs("\n   ", out);
        fprintf(out, " %+d", s[i]);
    }
    fputc('\n', out);
}

static void put_number(const char *k, unsigned long long v, int hex_digits)
{
    if (hex_digits)
        fprintf(out, "%s = %0*llX\n", k, hex_digits, v);
    else
        fprintf(out, "%s = %llu\n", k, v);
}

static void file_head(const char *title)
{
    fprintf(out,
        "# Tern test vectors: %s\n"
        "# Generated by tools/tern_vectors from lib/tern, SPEC.md version %s (head field\n"
        "# version %d). Do not edit: ctest generates this file again and compares it\n"
        "# (test \"vectors\").\n"
        "#\n"
        "# \"#\" starts a comment, \"[name]\" a vector, \"key = value\" one item of it. A line\n"
        "# that begins with white space continues the value of the line before.\n"
        "# Numbers and bytes are hexadecimal; only the counts levels, frames, blocks,\n"
        "# air_frames, unit and segments, and the n of \"key[n]\", are decimal. \"key[n]\"\n"
        "# with hexadecimal digits is a string of n bits in the order of transmission,\n"
        "# packed most significant bit first; with signed numbers it is n symbols (+3 +1\n"
        "# -1 -3 in a frame of four levels, +7 +5 +3 +1 -1 -3 -5 -7 in a frame of eight,\n"
        "# SPEC.md §2.1), 16 to a line, so that the first line of a frame is its sync\n"
        "# word.\n",
        title, TERN_SPEC_NAME, TERN_SPEC_VERSION);
}

static void put_format(enum tern_width w)
{
    fprintf(out, "width = %s\nlevels = %d\n", tern_width_wide(w) ? "wide" : "narrow",
            tern_width_eight(w) ? 8 : 4);
}

/* ---- the coding chain of SPEC.md §4, step by step ---- */

struct chain {
    size_t ninfo, N, n;
    unsigned rate;
    uint8_t tail[TERN_CONV_MAX_INFO];
    uint8_t coded[TERN_CONV_MAX_CODED];
    uint8_t matched[TERN_CODED_BITS_MAX];
    uint8_t inter[TERN_CODED_BITS_MAX];
    uint8_t white[TERN_CODED_BITS_MAX];
    int8_t sym[TERN_SYMBOLS_WIDE];
    size_t nsym;
};

/* Steps 1 to 4: tail, mother code, rate matching, interleaver */
static void chain_code(enum tern_width w, const uint8_t *info, size_t ninfo, struct chain *c)
{
    static uint8_t ref[TERN_CODED_BITS_MAX];
    c->ninfo = ninfo;
    c->n = tern_coded_bits(w);
    c->rate = tern_frame_rate_inv(w, ninfo);
    memcpy(c->tail, info, ninfo);
    memset(c->tail + ninfo, 0, TERN_TAIL_BITS);
    c->N = tern_conv_encode(info, ninfo, c->rate, c->coded);
    tern_rate_match(c->coded, c->N, c->matched, c->n);
    tern_interleave_bits(w, c->matched, c->inter);
    tern_frame_code(w, info, ninfo, ref);
    if (memcmp(ref, c->inter, c->n) != 0)
        die("tern_frame_code differs from the single steps (%zu information bits)", ninfo);
}

/* The 16 symbols of a sync word in a frame of the format w (SPEC.md §3.1):
 * the outer symbols of its alphabet, +3 / -3 with four levels and +7 / -7
 * with eight */
static void sync_symbols(enum tern_width w, enum tern_frame_type t, int8_t *sym)
{
    tern_sync_symbols(t, sym);
    if (tern_width_eight(w))
        for (unsigned i = 0; i < TERN_SYNC_SYMBOLS; i++)
            sym[i] = sym[i] > 0 ? 7 : -7;
}

/* Step 6 and the symbols, from the bits of one frame on the air before
 * whitening: the interleaved bits, or what step 5 made of them */
static void chain_air(enum tern_width w, enum tern_frame_type t, const uint8_t *air, struct chain *c)
{
    c->n = tern_coded_bits(w);
    memcpy(c->white, air, c->n);
    tern_whiten_bits(c->white, c->n);
    sync_symbols(w, t, c->sym);
    if (tern_width_eight(w)) {
        tern_bits_to_symbols8(c->white, c->n, c->sym + TERN_SYNC_SYMBOLS);
        c->nsym = TERN_SYNC_SYMBOLS + c->n / 3;
    } else {
        tern_bits_to_symbols(c->white, c->n, c->sym + TERN_SYNC_SYMBOLS);
        c->nsym = TERN_SYNC_SYMBOLS + c->n / 2;
    }
}

/* A frame that is not spread: all steps */
static void chain_frame(enum tern_width w, enum tern_frame_type t, const uint8_t *info,
                        size_t ninfo, struct chain *c)
{
    static uint8_t ref[TERN_CODED_BITS_MAX];
    static int8_t ref_sym[TERN_SYMBOLS_WIDE];
    chain_code(w, info, ninfo, c);
    chain_air(w, t, c->inter, c);
    tern_frame_encode(w, info, ninfo, ref);
    tern_frame_symbols(w, t, ref, ref_sym);
    if (memcmp(ref, c->white, c->n) != 0 || memcmp(ref_sym, c->sym, c->nsym) != 0)
        die("tern_frame_encode differs from the single steps (%s)", type_name[t]);
}

/* Print steps 1 to 4. index < 0: keys without a number, and with comments */
static void put_code(const struct chain *c, int index)
{
    const int notes = index <= 0;
    if (notes)
        fputs("# step 1 (SPEC.md §4): information bits and 8 tail bits\n", out);
    put_bits(key("info_tail", index), c->tail, c->ninfo + TERN_TAIL_BITS);
    if (notes)
        fprintf(out, "# step 2: mother code of rate 1/%u, 9 * %zu %s 4 * %zu\n", c->rate,
                c->ninfo + TERN_TAIL_BITS, c->rate == TERN_RATE_THIRD ? "<=" : ">", c->n);
    put_bits(key("coded", index), c->coded, c->N);
    if (notes) {
        if (c->N > c->n)
            fprintf(out, "# step 3: %zu of %zu bits punctured\n", c->N - c->n, c->N);
        else if (c->N < c->n)
            fprintf(out, "# step 3: the first %zu bits repeated at the end\n", c->n - c->N);
        else
            fputs("# step 3: nothing punctured, nothing repeated\n", out);
    }
    put_bits(key("matched", index), c->matched, c->n);
    if (notes)
        fputs("# step 4: interleaved\n", out);
    put_bits(key("interleaved", index), c->inter, c->n);
}

/* Print step 6 and the symbols */
static void put_air(const struct chain *c, int index)
{
    const int notes = index <= 0;
    if (notes)
        fputs("# step 6: whitened\n", out);
    put_bits(key("whitened", index), c->white, c->n);
    if (notes)
        fputs("# sync word and payload as symbols (SPEC.md §3.1, §2.1)\n", out);
    put_symbols(key("symbols", index), c->sym, c->nsym);
}

/* Step 5: bit i of spread frame k travels in frame k + (i mod 4) on the air.
 * Returns the bits of frame f on the air, before whitening. */
static void spread_air(uint8_t inter[][TERN_CODED_BITS_NARROW], unsigned frames, unsigned f,
                       uint8_t *air)
{
    for (unsigned i = 0; i < TERN_CODED_BITS_NARROW; i++) {
        const int k = (int)f - (int)(i % TERN_SPREAD);
        air[i] = (k >= 0 && k < (int)frames) ? inter[k][i] : 0;
    }
}

/* ---- contents used by several files ---- */

static const char CALL_A[] = "QA1AAA", CALL_B[] = "QB2BBB", CALL_R[] = "QR0RPT";

static struct tern_head example_head(unsigned kind, unsigned profile, unsigned count)
{
    struct tern_head h = { 0 };
    h.src = tern_call_encode(CALL_A);
    /* speech goes to everyone (§9.3) */
    h.dst = kind == TERN_KIND_VOICE ? TERN_ADDR_ALL : tern_call_encode(CALL_B);
    h.version = TERN_SPEC_VERSION;
    h.kind = (uint8_t)kind;
    h.profile = (uint8_t)profile;
    h.flags = kind == TERN_KIND_MESSAGE ? TERN_FLAG_ACK : 0;
    h.number = 7;
    h.count = (uint8_t)count;
    /* how dst was heard last: narrow, 17 dB (§7.3); speech names no station */
    h.quality = kind == TERN_KIND_VOICE ? TERN_QUALITY_UNKNOWN : 0x11;
    /* a radio with the profile Q25 (§13.2) */
    h.caps = TERN_CAP_WIDE | TERN_CAP_EIGHT;
    return h;
}

/* Fixed codec payload: byte j of frame k */
static void example_payload(unsigned k, uint8_t *b, unsigned n)
{
    for (unsigned j = 0; j < n; j++)
        b[j] = (uint8_t)(0x11 + 0x35 * (j + 1) + 0x5B * k);
}

static void put_call(const char *k, uint64_t v)
{
    char call[TERN_CALL_MAX];
    tern_call_decode(v, call);
    fprintf(out, "%s = %012llX", k, (unsigned long long)v);
    if (call[0])
        fprintf(out, "    # %s\n", call);
    else if (v == TERN_ADDR_ALL)
        fputs("    # everyone\n", out);
    else if (tern_addr_is_group(v))
        fprintf(out, "    # group %u\n", tern_addr_group(v));
    else
        fputs("    # reserved\n", out);
}

static void put_head_fields(const struct tern_head *h)
{
    put_call("src", h->src);
    put_call("dst", h->dst);
    put_number("version", h->version, 1);
    put_number("kind", h->kind, 1);
    put_number("profile", h->profile, 1);
    put_number("flags", h->flags, 2);
    put_number("number", h->number, 2);
    put_number("count", h->count, 2);
    put_number("quality", h->quality, 2);
    put_number("capabilities", h->caps, 1);
}

/* ---- crc.txt ---- */

static void gen_crc(void)
{
    static uint8_t ramp[32], head_bits[TERN_HEAD_BITS], head_bytes[TERN_HEAD_BYTES];
    const struct tern_head h = example_head(TERN_KIND_VOICE, TERN_PROFILE_RANGE, 0);
    for (unsigned i = 0; i < sizeof(ramp); i++)
        ramp[i] = (uint8_t)i;
    tern_head_pack(&h, head_bits);
    tern_bits_pack(head_bits, TERN_HEAD_BITS, head_bytes);
    const struct { const uint8_t *d; size_t n; const char *note; } in[] = {
        { (const uint8_t *)"", 0, "no bytes" },
        { (const uint8_t *)"123456789", 9, "the ASCII digits 1 to 9, the usual check input" },
        { (const uint8_t *)"\x00", 1, NULL },
        { (const uint8_t *)"\xFF\xFF", 2, NULL },
        { ramp, sizeof(ramp), NULL },
        { head_bytes, 18, "the first 18 bytes of the head in head.txt" },
    };
    const unsigned cases = sizeof(in) / sizeof(in[0]);
    file_head("checksums (SPEC.md §4.2, §9.8)");
    fputs("\n# CRC-16/CCITT-FALSE: polynomial 1021, start FFFF, not reflected, no final XOR\n"
          "[crc16]\n", out);
    for (unsigned i = 0; i < cases; i++) {
        if (in[i].note)
            fprintf(out, "# %s\n", in[i].note);
        put_bytes(key("data", (int)i), in[i].d, in[i].n);
        put_number(key("crc", (int)i), tern_crc16(in[i].d, in[i].n), 4);
    }
    fputs("\n# CRC-8: polynomial x^8 + x^4 + x + 1 (13), start FF, not reflected, no final XOR\n"
          "[crc8]\n", out);
    for (unsigned i = 0; i < cases; i++) {
        put_bytes(key("data", (int)i), in[i].d, in[i].n);
        put_number(key("crc", (int)i), tern_crc8(in[i].d, in[i].n), 2);
    }
    fputs("\n# CRC-32 of files (§9.8): IEEE 802.3, as zlib computes it\n"
          "[crc32]\n", out);
    for (unsigned i = 0; i < cases; i++) {
        put_bytes(key("data", (int)i), in[i].d, in[i].n);
        put_number(key("crc", (int)i), tern_crc32(0, in[i].d, in[i].n), 8);
    }
}

/* ---- pn9.txt ---- */

static void gen_pn9(void)
{
    static uint8_t bits[TERN_CODED_BITS_MAX];
    tern_pn9(bits, TERN_CODED_BITS_MAX);
    file_head("whitening sequence (SPEC.md §4 step 6)");
    fprintf(out, "\n# PN9, x^9 + x^5 + 1, register preset to 1FF at the start of every frame. A frame\n"
                 "# uses as many bits from the start as it has payload bits (SPEC.md §3.1): %d\n"
                 "# (narrow, four levels), %d (narrow, eight levels), %d (wide, four levels) or\n"
                 "# all %d (wide, eight levels). The sequence repeats after 511 bits.\n"
                 "[pn9]\n", TERN_CODED_BITS_NARROW, TERN_CODED_BITS_NARROW8, TERN_CODED_BITS_WIDE,
            TERN_CODED_BITS_WIDE8);
    put_bits("bits", bits, TERN_CODED_BITS_MAX);
}

/* ---- sync.txt ---- */

static void gen_sync(void)
{
    static int8_t sym[TERN_PREAMBLE_SYMBOLS];
    file_head("sync words, preamble and switch frame (SPEC.md §3.2, §2.2)");
    fputs("\n# A sync word is 16 symbols, one for each bit, the most significant bit first:\n"
          "# the outer symbols of the alphabet of its frame. Bit 1 is +3 and bit 0 is -3 in a\n"
          "# frame of four levels, +7 and -7 in a frame of eight levels (SPEC.md §3.1).\n", out);
    for (unsigned i = 0; i < SYNC_WORDS; i++) {
        const enum tern_frame_type t = sync_order[i];
        fprintf(out, "\n[%s]\n", type_name[t]);
        put_number("word", tern_sync_word(t), 4);
        fprintf(out, "levels = %d\n", tern_width_eight(type_width(t)) ? 8 : 4);
        sync_symbols(type_width(t), t, sym);
        put_symbols("symbols", sym, TERN_SYNC_SYMBOLS);
    }
    for (unsigned i = 0; i < TERN_PREAMBLE_SYMBOLS; i++)
        sym[i] = (i & 1) ? -3 : 3;
    fputs("\n# 80 ms at the narrow rate (4800 baud), four levels\n[preamble]\n", out);
    put_symbols("symbols", sym, TERN_PREAMBLE_SYMBOLS);
    fputs("\n# 40 ms at the wide rate (9600 baud), four levels: before the wide frames of the\n"
          "# profile Q25\n[switch]\n", out);
    put_symbols("symbols", sym, TERN_SWITCH_SYMBOLS);
}

/* ---- callsign.txt ---- */

static void gen_callsign(void)
{
    static const char *const calls[] = {
        CALL_A, CALL_B, CALL_R, "Q", "QA1AAA/P", "QA1AAA-15", "QA1AAA.BB", ".........",
    };
    file_head("callsigns and addresses (SPEC.md §5.1)");
    fputs("\n# Base 40, the first character is the least significant digit. The value is 48\n"
          "# bits, the most significant first. The callsigns are invented: the letter Q\n"
          "# begins no callsign series.\n"
          "[callsigns]\n", out);
    for (unsigned i = 0; i < sizeof(calls) / sizeof(calls[0]); i++) {
        fprintf(out, "%s = %s\n", key("call", (int)i), calls[i]);
        put_number(key("value", (int)i), tern_call_encode(calls[i]), 12);
    }
    fputs("\n# Values from 40^9 = EE6B28000000 up are addresses, not callsigns\n"
          "[addresses]\n", out);
    put_call("everyone", TERN_ADDR_ALL);
    put_call("group.0", tern_addr_from_group(1));
    put_call("group.1", tern_addr_from_group(65534));
}

/* ---- head.txt ---- */

static void put_head_vector(const char *name, const char *note, enum tern_width w,
                            enum tern_frame_type t, const struct tern_head *h)
{
    static struct chain c;
    static uint8_t info[TERN_HEAD_BITS];
    tern_head_pack(h, info);
    fprintf(out, "\n# %s\n[%s]\n", note, name);
    fprintf(out, "type = %s\n", type_name[t]);
    put_format(w);
    put_head_fields(h);
    fputs("# the fields as 20 bytes, the last two the CRC-16 over the 18 before them\n", out);
    put_bits("info", info, TERN_HEAD_BITS);
    chain_frame(w, t, info, TERN_HEAD_BITS, &c);
    put_code(&c, -1);
    put_air(&c, -1);
}

static void gen_head(void)
{
    struct tern_head h = example_head(TERN_KIND_VOICE, TERN_PROFILE_RANGE, 0);
    file_head("head and end frames (SPEC.md §5.2, §5.5)");
    put_head_vector("head", "Head of a voice transmission in the profile L12 (the example of SPEC.md\n"
                    "# §5.2)", TERN_NARROW, TERN_FT_HEAD, &h);
    put_head_vector("end-narrow", "The same content as END frame behind narrow frames",
                    TERN_NARROW, TERN_FT_END, &h);
    h = example_head(TERN_KIND_VOICE, TERN_PROFILE_Q25, 0);
    put_head_vector("end-wide", "END frame behind the wide frames of the profile Q25: wide with four\n"
                    "# levels, 160 information bits in a frame of 736 bits, hence the mother code of\n"
                    "# rate 1/3 (SPEC.md §5.5)",
                    TERN_WIDE, TERN_FT_END, &h);
    h = example_head(TERN_KIND_MESSAGE, TERN_DATA_FORMAT_LONG, 3);
    put_head_vector("head-message", "Head of a message of three DATA long frames, ack wanted",
                    TERN_NARROW, TERN_FT_HEAD, &h);
}

/* ---- voice.txt ---- */

static void put_voice_single(const char *name, const char *note, unsigned profile)
{
    static struct chain c;
    static uint8_t info[TERN_CONV_MAX_INFO];
    uint8_t codec[MAX_UNIT];
    const unsigned bytes = tern_profile_codec_bits(profile) / 8, nbits = tern_profile_voice_bits(profile);
    const uint8_t side = 0xA5;
    example_payload(0, codec, bytes);
    tern_voice_pack(profile, side, codec, info);
    fprintf(out, "\n# %s\n[%s]\n", note, name);
    fprintf(out, "type = %s\n", type_name[tern_profile_frame_type(profile)]);
    put_format(tern_profile_width(profile));
    put_number("profile", profile, 1);
    put_number("side", side, 2);
    put_bytes("codec", codec, bytes);
    fputs("# side channel byte, codec payload, CRC-8 over both\n", out);
    put_bits("info", info, nbits);
    chain_frame(tern_profile_width(profile), tern_profile_frame_type(profile), info, nbits, &c);
    put_code(&c, -1);
    put_air(&c, -1);
}

/* A run of spread frames: steps 1 to 4 per frame, then the frames on the air */
static void put_spread(enum tern_frame_type t, uint8_t info[][TERN_CONV_MAX_INFO], size_t nbits,
                       unsigned frames)
{
    static struct chain c;
    static uint8_t inter[MAX_FRAMES][TERN_CODED_BITS_NARROW], air[TERN_CODED_BITS_NARROW];
    for (unsigned k = 0; k < frames; k++) {
        chain_code(TERN_NARROW, info[k], nbits, &c);
        memcpy(inter[k], c.inter, TERN_CODED_BITS_NARROW);
        put_code(&c, (int)k);
    }
    fprintf(out, "# step 5: bit i of frame k above travels in frame k + (i mod 4) on the air, at\n"
                 "# position i; positions without a frame carry 0. %u frames above make %u on the\n"
                 "# air.\n", frames, frames + TERN_SPREAD - 1);
    put_number("air_frames", frames + TERN_SPREAD - 1, 0);
    for (unsigned f = 0; f < frames + TERN_SPREAD - 1; f++) {
        spread_air(inter, frames, f, air);
        put_bits(key("air", (int)f), air, TERN_CODED_BITS_NARROW);
        chain_air(TERN_NARROW, t, air, &c);
        put_air(&c, (int)f);
    }
}

static void gen_voice(void)
{
    static uint8_t info[MAX_FRAMES][TERN_CONV_MAX_INFO];
    static const uint8_t side[5] = { 0x00, 0x4B, 0x13, 0xD1, 0x06 };
    const unsigned frames = 5, profile = TERN_PROFILE_RANGE;
    const unsigned bytes = tern_profile_codec_bits(profile) / 8;
    file_head("voice frames (SPEC.md §5.3, §6)");
    fprintf(out, "\n# The codec payload is a fixed pattern, not speech: byte j of frame k is\n"
                 "# 11 + 35 * (j + 1) + 5B * k modulo 100 (hexadecimal).\n");
    fprintf(out, "\n# Profile L12: %u voice frames, spread over four frames each (SPEC.md §4 step\n"
                 "# 5). No CRC-8.\n[voice-L12]\n", frames);
    fprintf(out, "type = %s\n", type_name[TERN_FT_VOICE]);
    put_format(TERN_NARROW);
    put_number("profile", profile, 1);
    put_number("frames", frames, 0);
    for (unsigned k = 0; k < frames; k++) {
        uint8_t codec[MAX_UNIT];
        example_payload(k, codec, bytes);
        tern_voice_pack(profile, side[k], codec, info[k]);
        put_number(key("side", (int)k), side[k], 2);
        put_bytes(key("codec", (int)k), codec, bytes);
        put_bits(key("info", (int)k), info[k], tern_profile_voice_bits(profile));
    }
    put_spread(TERN_FT_VOICE, info, tern_profile_voice_bits(profile), frames);
    put_voice_single("voice-O12", "Profile O12: narrow, four levels", TERN_PROFILE_HDN);
    put_voice_single("voice-P12", "Profile P12: narrow, eight levels, three bits a symbol", TERN_PROFILE_P12);
    put_voice_single("voice-Q12", "Profile Q12: narrow, eight levels", TERN_PROFILE_Q12);
    put_voice_single("voice-Q25", "Profile Q25: a wide frame of eight levels", TERN_PROFILE_Q25);
}

/* ---- data.txt ---- */

static void put_data_single(const char *name, const char *note, unsigned format, uint8_t block)
{
    static struct chain c;
    static uint8_t info[TERN_CONV_MAX_INFO];
    uint8_t payload[TERN_DATA_PAYLOAD_MAX];
    example_payload(block, payload, tern_data_payload(format));
    tern_data_pack(format, block, payload, info);
    fprintf(out, "\n# %s\n[%s]\n", note, name);
    fprintf(out, "type = %s\n", type_name[tern_data_frame_type(format)]);
    put_format(TERN_NARROW);
    put_number("format", format, 1);
    put_number("block", block, 2);
    put_bytes("payload", payload, tern_data_payload(format));
    fputs("# block number, payload, CRC-16 over both\n", out);
    put_bits("info", info, tern_data_bits(format));
    chain_frame(TERN_NARROW, tern_data_frame_type(format), info, tern_data_bits(format), &c);
    put_code(&c, -1);
    put_air(&c, -1);
}

static void gen_data(void)
{
    static uint8_t info[MAX_FRAMES][TERN_CONV_MAX_INFO];
    static const char text[] = "Tern DATA long test vector";
    uint8_t bytes[3 * TERN_LONG_PAYLOAD] = { 0 };
    const unsigned frames = 3;
    file_head("data frames (SPEC.md §5.4)");
    put_data_single("data", "DATA, block 1", TERN_DATA_FORMAT_DATA, 1);
    put_data_single("data-fast", "DATA fast, block 2", TERN_DATA_FORMAT_FAST, 2);
    memcpy(bytes, text, sizeof(text) - 1);
    fprintf(out, "\n# DATA long: %u frames, spread over four frames each (SPEC.md §4 step 5). The\n"
                 "# payload is the text \"%s\", the last block zero padded.\n[data-long]\n",
            frames, text);
    fprintf(out, "type = %s\n", type_name[TERN_FT_DATA_LONG]);
    put_format(TERN_NARROW);
    put_number("format", TERN_DATA_FORMAT_LONG, 1);
    put_number("frames", frames, 0);
    for (unsigned k = 0; k < frames; k++) {
        tern_data_pack(TERN_DATA_FORMAT_LONG, (uint8_t)k, bytes + k * TERN_LONG_PAYLOAD, info[k]);
        put_number(key("block", (int)k), k, 2);
        put_bytes(key("payload", (int)k), bytes + k * TERN_LONG_PAYLOAD, TERN_LONG_PAYLOAD);
        put_bits(key("info", (int)k), info[k], TERN_LONG_BITS);
    }
    put_spread(TERN_FT_DATA_LONG, info, TERN_LONG_BITS, frames);
}

/* ---- side.txt ---- */

static void gen_side_order(void);

static void gen_side(void)
{
    static const char text[] = "Tern side channel text";
    const struct tern_head h = example_head(TERN_KIND_VOICE, TERN_PROFILE_RANGE, 0);
    const struct tern_via via = { .entry = tern_call_encode(CALL_R), .network = "QNET", .hops = 2 };
    const unsigned len = sizeof(text) - 1, number = 1;
    uint8_t content[15], block[TERN_SIDE_BLOCK];
    file_head("side channel blocks (SPEC.md §5.3)");
    fputs("\n# A block is 18 bytes: type, 15 bytes of content, CRC-16 over these 16. Byte i\n"
          "# of block k is the side channel byte of voice frame 18 * k + i.\n", out);

    fputs("\n# Head block: src, dst, version * 16 + kind, flags, number\n[side-head]\n", out);
    put_number("type", TERN_SIDE_HEAD, 2);
    put_call("src", h.src);
    put_call("dst", h.dst);
    put_number("version", h.version, 1);
    put_number("kind", h.kind, 1);
    put_number("flags", h.flags, 2);
    put_number("number", h.number, 2);
    tern_side_head_content(&h, content);
    tern_side_block(TERN_SIDE_HEAD, content, block);
    put_bytes("content", content, 15);
    put_bytes("block", block, TERN_SIDE_BLOCK);

    fprintf(out, "\n# Text blocks: the text \"%s\" (%u bytes) in two segments\n"
                 "[side-text]\n", text, len);
    put_number("type", TERN_SIDE_TEXT, 2);
    put_number("text_number", number, 1);
    put_number("total_length", len, 2);
    put_bytes("text", (const uint8_t *)text, len);
    for (unsigned seg = 0; seg * 13 < len; seg++) {
        const unsigned n = len - seg * 13 > 13 ? 13 : len - seg * 13;
        memset(content, 0, sizeof(content));
        content[0] = (uint8_t)((number << 4) | seg);
        content[1] = (uint8_t)len;
        memcpy(content + 2, text + seg * 13, n);
        tern_side_block(TERN_SIDE_TEXT, content, block);
        put_number(key("text_segment", (int)seg), seg, 1);
        put_bytes(key("content", (int)seg), content, 15);
        put_bytes(key("block", (int)seg), block, TERN_SIDE_BLOCK);
    }

    fputs("\n# Via block: entry repeater, network name, hops\n[side-via]\n", out);
    put_number("type", TERN_SIDE_VIA, 2);
    put_call("entry", via.entry);
    fprintf(out, "network = %s\n", via.network);
    put_number("hops", via.hops, 2);
    tern_side_via_content(&via, content);
    tern_side_block(TERN_SIDE_VIA, content, block);
    put_bytes("content", content, 15);
    put_bytes("block", block, TERN_SIDE_BLOCK);
    gen_side_order();
}

/* A text set, changed or taken away while block `block` of a transmission
 * is sent; text NULL takes it away */
struct side_change {
    unsigned block;
    const char *text;
};

/* The side channel blocks of the first `blocks` blocks of a voice
 * transmission, as the transmitter of lib/tern orders them (SPEC.md §5.3) */
static void put_side_order(const char *name, const char *note, const char *text,
                           const struct tern_via *via, unsigned blocks,
                           const struct side_change *changes, unsigned nchanges)
{
    static struct tern_tx tx;
    static int8_t sym[TERN_SYMBOLS_WIDE];
    static uint8_t all[16][TERN_SIDE_BLOCK];
    const struct tern_head h = example_head(TERN_KIND_VOICE, TERN_PROFILE_HDN, 0);
    unsigned numbers[8] = { 0 };
    enum tern_width w;
    if (blocks > 16 || nchanges > 8)
        die("%s: too many blocks or changes", name);
    tern_tx_start(&tx, &h);
    if (text)
        tern_tx_set_text(&tx, text);
    tern_tx_set_via(&tx, via);
    while (!tern_tx_wants_codec(&tx))
        if (tern_tx_next(&tx, NULL, sym, &w) == 0)
            die("%s: no voice frames", name);
    fprintf(out, "\n# %s\n[%s]\n", note, name);
    put_call("src", h.src);
    put_call("dst", h.dst);
    put_number("version", h.version, 1);
    put_number("kind", h.kind, 1);
    put_number("flags", h.flags, 2);
    put_number("number", h.number, 2);
    if (text) {
        put_number("text_number", tx.text_number, 1);
        put_bytes("text", (const uint8_t *)text, strlen(text));
    }
    if (via) {
        put_call("entry", via->entry);
        fprintf(out, "network = %s\n", via->network);
        put_number("hops", via->hops, 2);
    }
    for (unsigned b = 0; b < blocks; b++)
        for (unsigned i = 0; i < TERN_SIDE_BLOCK; i++) {
            /* a change in the middle of the block it is named with */
            for (unsigned c = 0; c < nchanges; c++)
                if (changes[c].block == b && i == TERN_SIDE_BLOCK / 2) {
                    tern_tx_set_text(&tx, changes[c].text);
                    numbers[c] = tx.text_number;
                }
            tern_tx_next(&tx, NULL, sym, &w);
            all[b][i] = tx.block[tx.side_pos - 1];
        }
    for (unsigned c = 0; c < nchanges; c++) {
        fprintf(out, "# while block %u is sent: %s\n", changes[c].block,
                changes[c].text ? "this text is set" : "the text is taken away");
        put_number(key("change_block", (int)c), changes[c].block, 2);
        if (changes[c].text) {
            put_number(key("change_number", (int)c), numbers[c], 1);
            put_bytes(key("change_text", (int)c), (const uint8_t *)changes[c].text,
                      strlen(changes[c].text));
        }
    }
    put_number("blocks", blocks, 0);
    for (unsigned b = 0; b < blocks; b++) {
        if (all[b][0] == TERN_SIDE_TEXT)
            fprintf(out, "# text %u, segment %u\n", all[b][1] >> 4, all[b][1] & 15u);
        else
            fprintf(out, "# %s\n", all[b][0] == TERN_SIDE_HEAD ? "head" : "via");
        put_bytes(key("block", (int)b), all[b], TERN_SIDE_BLOCK);
    }
}

static void gen_side_order(void)
{
    static const char text[] = "Tern side channel text";
    static const struct side_change changes[] = {
        { 1, "Tern" }, { 4, "Tern side channel text" }, { 7, "New" }, { 9, NULL },
    };
    const struct tern_via via = { .entry = tern_call_encode(CALL_R), .network = "QNET", .hops = 2 };
    fputs("\n# The order of the blocks in a voice transmission (SPEC.md §5.3): block k is\n"
          "# the side channel bytes of the voice frames 18 * k to 18 * k + 17.\n", out);
    put_side_order("order", "Without text: every block is a head block", NULL, NULL, 3, NULL, 0);
    put_side_order("order-text", "With a text of two segments: two text blocks behind every head block", text,
                   NULL, 7, NULL, 0);
    put_side_order("order-via", "A repeater in a network, without text: a via block in the blocks 1, 4, 7, ...",
                   NULL, &via, 7, NULL, 0);
    put_side_order("order-text-via", "A repeater in a network, with text: no via block", text, &via, 4,
                   NULL, 0);
    put_side_order("order-change", "A repeater in a network; the text is set behind the start, grows, is\n"
                   "# replaced by another one and taken away. A change counts from the next block.",
                   NULL, &via, 12, changes, sizeof(changes) / sizeof(changes[0]));
}

/* ---- transmission.txt ---- */

struct txn {
    const char *name, *note;
    struct tern_head h;
    unsigned frames;                   /* voice frames or DATA frames */
    const uint8_t *payload;            /* frames * unit bytes */
    const char *text;                  /* side channel text of a voice transmission, or NULL */
    const struct tern_via *via;        /* via block of a repeater in a network, or NULL */
};

struct segments {
    unsigned n;
    size_t len[MAX_SEGMENTS];
    const char *what[MAX_SEGMENTS];
    int8_t sym[MAX_SEGMENTS][TERN_SYMBOLS_WIDE];
};

static unsigned txn_unit(const struct txn *x)
{
    if (x->h.kind == TERN_KIND_VOICE)
        return tern_profile_codec_bits(x->h.profile) / 8;
    return tern_data_payload(tern_data_payload(x->h.profile) ? x->h.profile : TERN_DATA_FORMAT_DATA);
}

static void seg_add(struct segments *s, const int8_t *sym, size_t n, const char *what)
{
    if (s->n >= MAX_SEGMENTS)
        die("too many segments");
    memcpy(s->sym[s->n], sym, n);
    s->len[s->n] = n;
    s->what[s->n] = what;
    s->n++;
}

/* The transmitter of lib/tern, frame by frame. side receives the side
 * channel byte of every voice frame. */
static unsigned text_number;            /* of the text of the last run_tx() */

static void run_tx(const struct txn *x, struct segments *s, uint8_t *side)
{
    static struct tern_tx tx;
    static int8_t sym[TERN_SYMBOLS_WIDE], pre[TERN_PREAMBLE_SYMBOLS];
    const unsigned unit = txn_unit(x);
    unsigned k = 0, pre_have = 0;
    s->n = 0;
    tern_tx_start(&tx, &x->h);
    if (x->text)
        tern_tx_set_text(&tx, x->text);
    tern_tx_set_via(&tx, x->via);
    text_number = tx.text_number;
    for (;;) {
        enum tern_width w;
        enum tern_tx_stage stage = tx.stage;
        int voice = tern_tx_wants_codec(&tx);
        const int data = tern_tx_wants_data(&tx);
        const uint8_t *p = NULL;
        if (voice && x->frames == 0) {
            /* ended before the first voice frame: the END frame comes now */
            tern_tx_end(&tx);
            voice = 0;
            stage = TERN_TX_END;
        } else if (voice || data) {
            if (k >= x->frames)
                die("%s: the transmitter asks for more frames than given", x->name);
            p = x->payload + k * unit;
            if (voice && k + 1 == x->frames)
                tern_tx_end(&tx);
        }
        const size_t n = tern_tx_next(&tx, p, sym, &w);
        if (n == 0)
            break;
        if (voice)
            side[k] = tx.block[tx.side_pos - 1];
        if (voice || data)
            k++;
        if (stage == TERN_TX_PREAMBLE) {
            /* two calls of 40 ms make the preamble of 80 ms: one segment */
            memcpy(pre + pre_have, sym, n);
            pre_have += (unsigned)n;
            if (pre_have == TERN_PREAMBLE_SYMBOLS)
                seg_add(s, pre, pre_have, "preamble (SPEC.md §2.2)");
            continue;
        }
        seg_add(s, sym, n,
                stage == TERN_TX_HEAD1 || stage == TERN_TX_HEAD2 ? "HEAD"
                : stage == TERN_TX_SWITCH ? "switch frame (SPEC.md §2.2)"
                : stage == TERN_TX_FLUSH ? "no new frame, the rest of the last three (SPEC.md §4 step 5)"
                : stage == TERN_TX_END ? "END" : voice ? "VOICE" : "DATA");
    }
    if (k != x->frames)
        die("%s: %u of %u frames sent", x->name, k, x->frames);
}

/* The same transmission from the single steps of this file, SPEC.md §7.1 */
static void compose(const struct txn *x, const uint8_t *side, struct segments *s)
{
    static struct chain c;
    static uint8_t info[TERN_CONV_MAX_INFO], head_info[TERN_HEAD_BITS];
    static uint8_t inter[MAX_FRAMES][TERN_CODED_BITS_NARROW], air[TERN_CODED_BITS_NARROW];
    static int8_t alt[TERN_PREAMBLE_SYMBOLS];
    const int voice = x->h.kind == TERN_KIND_VOICE;
    const unsigned unit = txn_unit(x);
    const unsigned format = tern_data_payload(x->h.profile) ? x->h.profile : TERN_DATA_FORMAT_DATA;
    const enum tern_width w = voice ? tern_profile_width(x->h.profile) : TERN_NARROW;
    /* a voice transmission in a wide profile has the switch frame and a wide
     * END frame of four levels, with or without voice frames (SPEC.md §2.2,
     * §5.5) */
    const int wide = voice && tern_width_wide(w);
    const enum tern_frame_type t = voice ? tern_profile_frame_type(x->h.profile)
                                         : tern_data_frame_type(format);
    const size_t nbits = voice ? tern_profile_voice_bits(x->h.profile) : tern_data_bits(format);
    const unsigned spread = voice ? tern_profile_spread(x->h.profile) : tern_data_spread(format);
    s->n = 0;
    for (unsigned i = 0; i < TERN_PREAMBLE_SYMBOLS; i++)
        alt[i] = (i & 1) ? -3 : 3;
    seg_add(s, alt, TERN_PREAMBLE_SYMBOLS, "");
    tern_head_pack(&x->h, head_info);
    chain_frame(TERN_NARROW, TERN_FT_HEAD, head_info, TERN_HEAD_BITS, &c);
    seg_add(s, c.sym, c.nsym, "");
    seg_add(s, c.sym, c.nsym, "");
    if (wide)
        seg_add(s, alt, TERN_SWITCH_SYMBOLS, "");
    for (unsigned k = 0; k < x->frames; k++) {
        if (voice)
            tern_voice_pack(x->h.profile, side[k], x->payload + k * unit, info);
        else
            tern_data_pack(format, (uint8_t)k, x->payload + k * unit, info);
        if (spread > 1) {
            if (w != TERN_NARROW)
                die("%s: only narrow frames of four levels are spread", x->name);
            chain_code(w, info, nbits, &c);
            memcpy(inter[k], c.inter, TERN_CODED_BITS_NARROW);
        } else {
            chain_frame(w, t, info, nbits, &c);
            seg_add(s, c.sym, c.nsym, "");
        }
    }
    if (spread > 1 && x->frames > 0)
        for (unsigned f = 0; f < x->frames + TERN_SPREAD - 1; f++) {
            spread_air(inter, x->frames, f, air);
            chain_air(w, t, air, &c);
            seg_add(s, c.sym, c.nsym, "");
        }
    chain_frame(wide ? TERN_WIDE : TERN_NARROW, TERN_FT_END, head_info, TERN_HEAD_BITS, &c);
    seg_add(s, c.sym, c.nsym, "");
}

static void put_transmission(const struct txn *x)
{
    static struct segments tx, ref;
    static uint8_t head_info[TERN_HEAD_BITS];
    uint8_t side[MAX_FRAMES] = { 0 };
    const int voice = x->h.kind == TERN_KIND_VOICE;
    const unsigned unit = txn_unit(x);
    if (x->frames > MAX_FRAMES)
        die("%s: too many frames", x->name);
    run_tx(x, &tx, side);
    compose(x, side, &ref);
    if (tx.n != ref.n)
        die("%s: tern_tx_next made %u segments, the single steps %u", x->name, tx.n, ref.n);
    for (unsigned i = 0; i < tx.n; i++)
        if (tx.len[i] != ref.len[i] || memcmp(tx.sym[i], ref.sym[i], tx.len[i]) != 0)
            die("%s: segment %u of tern_tx_next differs from the single steps", x->name, i);

    if (x->note)
        fprintf(out, "\n# %s\n[%s]\n", x->note, x->name);
    else
        fprintf(out, "\n[%s]\n", x->name);
    put_head_fields(&x->h);
    tern_head_pack(&x->h, head_info);
    fputs("# information field of the HEAD frames and the END frame\n", out);
    put_bits("head", head_info, TERN_HEAD_BITS);
    fprintf(out, "# %s frames and the bytes of %s in each\n", voice ? "voice" : "DATA",
            voice ? "codec payload" : "payload");
    put_number("frames", x->frames, 0);
    put_number("unit", unit, 0);
    for (unsigned k = 0; k < x->frames; k++)
        put_bytes(key("payload", (int)k), x->payload + k * unit, unit);
    if (voice) {
        if (x->text) {
            fprintf(out, "# side channel text (%zu bytes) and its number\n", strlen(x->text));
            put_bytes("text", (const uint8_t *)x->text, strlen(x->text));
            put_number("text_number", text_number, 1);
        }
        if (x->via) {
            fputs("# sent by a repeater in a network: its via block\n", out);
            put_call("entry", x->via->entry);
            fprintf(out, "network = %s\n", x->via->network);
            put_number("hops", x->via->hops, 2);
        }
        fputs("# side channel byte of every voice frame: blocks of 18 bytes (SPEC.md §5.3)\n", out);
        put_bytes("side", side, x->frames);
    }
    fputs("# what goes on the air (SPEC.md §7.1), one segment per line of that list\n", out);
    put_number("segments", tx.n, 0);
    for (unsigned i = 0; i < tx.n; i++) {
        fprintf(out, "# %s\n", tx.what[i]);
        put_symbols(key("segment", (int)i), tx.sym[i], tx.len[i]);
    }
}

static void gen_transmission(void)
{
    static uint8_t payload[MAX_FRAMES * MAX_UNIT];
    static const char text[] = "Tern test";
    static const char message[] = "A message in DATA long.";
    struct txn x;
    file_head("whole transmissions (SPEC.md §7.1)");
    fputs("\n# Every transmission as the transmitter of lib/tern sends it (tern_tx_next): the\n"
          "# preamble, two HEAD frames, the switch frame where the payload is wide, the\n"
          "# payload frames, three more where they are spread, the END frame. Preamble,\n"
          "# HEAD, switch frame, DATA and END have four levels; the VOICE frames of P12,\n"
          "# Q12 and Q25 have eight. Speech is addressed to everyone (SPEC.md §9.3).\n", out);

    memset(&x, 0, sizeof(x));
    x.name = "voice-L12";
    x.note = "Voice in the profile L12, 38 voice frames: a head block, a text block\n"
             "# and the first two bytes of a third block in the side channel";
    x.h = example_head(TERN_KIND_VOICE, TERN_PROFILE_RANGE, 0);
    x.frames = 38;
    x.text = text;
    for (unsigned k = 0; k < x.frames; k++)
        example_payload(k, payload + k * 8, 8);
    x.payload = payload;
    put_transmission(&x);

    x.name = "voice-O12";
    x.note = "Voice in the profile O12, two voice frames: narrow, four levels";
    x.h = example_head(TERN_KIND_VOICE, TERN_PROFILE_HDN, 0);
    x.frames = 2;
    x.text = NULL;
    for (unsigned k = 0; k < x.frames; k++)
        example_payload(k, payload + k * 35, 35);
    put_transmission(&x);

    x.name = "voice-P12";
    x.note = "Voice in the profile P12, two voice frames: narrow, eight levels, narrow END of\n"
             "# four levels";
    x.h = example_head(TERN_KIND_VOICE, TERN_PROFILE_P12, 0);
    x.frames = 2;
    for (unsigned k = 0; k < x.frames; k++)
        example_payload(k, payload + k * 40, 40);
    put_transmission(&x);

    x.name = "voice-Q12";
    x.note = "Voice in the profile Q12, 20 voice frames: narrow, eight levels; a head block\n"
             "# and the first two bytes of a text block in the side channel";
    x.h = example_head(TERN_KIND_VOICE, TERN_PROFILE_Q12, 0);
    x.frames = 20;
    x.text = text;
    for (unsigned k = 0; k < x.frames; k++)
        example_payload(k, payload + k * 50, 50);
    put_transmission(&x);

    x.name = "voice-Q25";
    x.note = "Voice in the profile Q25, three voice frames: switch frame, wide frames of eight\n"
             "# levels, wide END of four levels";
    x.h = example_head(TERN_KIND_VOICE, TERN_PROFILE_Q25, 0);
    x.frames = 3;
    x.text = NULL;
    for (unsigned k = 0; k < x.frames; k++)
        example_payload(k, payload + k * 80, 80);
    put_transmission(&x);

    x.name = "voice-Q25-none";
    x.note = "Voice in the profile Q25 that ends before the first voice frame: the switch\n"
             "# frame and the wide END are sent all the same (SPEC.md §5.5)";
    x.h = example_head(TERN_KIND_VOICE, TERN_PROFILE_Q25, 0);
    x.h.number = 8;
    x.frames = 0;
    put_transmission(&x);

    x.name = "message";
    x.note = "A message in DATA long, three blocks: six frames on the air";
    x.h = example_head(TERN_KIND_MESSAGE, TERN_DATA_FORMAT_LONG, 3);
    x.frames = 3;
    memset(payload, 0, 3 * TERN_LONG_PAYLOAD);
    memcpy(payload, message, sizeof(message) - 1);
    put_transmission(&x);

    x.name = "data";
    x.note = "A transmission of the data link in DATA, two blocks";
    x.h = example_head(TERN_KIND_DATA, TERN_DATA_FORMAT_DATA, 2);
    x.frames = 2;
    for (unsigned k = 0; k < x.frames; k++)
        example_payload(k, payload + k * TERN_DATA_PAYLOAD, TERN_DATA_PAYLOAD);
    put_transmission(&x);

    x.name = "data-fast";
    x.note = "A transmission of the data link in DATA fast, two blocks";
    x.h = example_head(TERN_KIND_DATA, TERN_DATA_FORMAT_FAST, 2);
    x.frames = 2;
    for (unsigned k = 0; k < x.frames; k++)
        example_payload(k, payload + k * TERN_FAST_PAYLOAD, TERN_FAST_PAYLOAD);
    put_transmission(&x);

    x.name = "beacon";
    x.note = "A beacon without frames, the shortest transmission: preamble, two HEAD, END";
    x.h = example_head(TERN_KIND_BEACON, 0, 0);
    x.h.dst = TERN_ADDR_ALL;
    x.h.quality = TERN_QUALITY_UNKNOWN;
    x.frames = 0;
    put_transmission(&x);
}

/* ---- --random ---- */

static uint32_t rng_state;
static uint32_t rnd(uint32_t n)
{
    rng_state = rng_state * 1664525u + 1013904223u;
    return (rng_state >> 8) % n;
}

static void gen_random(unsigned count)
{
    static uint8_t payload[MAX_FRAMES * MAX_UNIT];
    static const char *const calls[] = { CALL_A, CALL_B, CALL_R, "QC3CCC/P", "QD4DDD-9" };
    static const uint8_t profiles[] = { TERN_PROFILE_RANGE, TERN_PROFILE_HDN, TERN_PROFILE_P12,
                                        TERN_PROFILE_Q12, TERN_PROFILE_Q25 };
    const unsigned nprofiles = sizeof(profiles);
    static char names[8][24], text[40];
    static struct tern_via via;
    file_head("pseudo random transmissions of lib/tern (tern_vectors --random)");
    for (unsigned i = 0; i < count; i++) {
        struct txn x;
        memset(&x, 0, sizeof(x));
        snprintf(names[i & 7], sizeof(names[0]), "random-%u", i);
        x.name = names[i & 7];
        const unsigned what = rnd(nprofiles + 4);   /* the voice profiles, 3 DATA formats, no frames */
        x.h.src = tern_call_encode(calls[rnd(5)]);
        const unsigned to = rnd(4);
        x.h.dst = to == 0 ? TERN_ADDR_ALL : to == 1 ? tern_addr_from_group(1 + rnd(65534))
                                                    : tern_call_encode(calls[rnd(5)]);
        x.h.version = TERN_SPEC_VERSION;
        x.h.flags = (uint8_t)(rnd(256) & 0xFE);
        x.h.number = (uint8_t)rnd(256);
        x.h.quality = (uint8_t)rnd(256);
        x.h.caps = (uint8_t)rnd(16);
        if (what < nprofiles) {
            x.h.kind = TERN_KIND_VOICE;
            x.h.profile = profiles[what];
            x.frames = 1 + rnd(MAX_FRAMES - 4);
            if (rnd(2)) {
                const unsigned len = 1 + rnd(sizeof(text) - 1);
                for (unsigned j = 0; j < len; j++)
                    text[j] = (char)(0x20 + rnd(0x5F));
                text[len] = '\0';
                x.text = text;
            }
            if (rnd(3) == 0) {
                /* as a repeater in a network sends it */
                memset(&via, 0, sizeof(via));
                via.entry = tern_call_encode(CALL_R);
                snprintf(via.network, sizeof(via.network), "QNET%u", (unsigned)rnd(10));
                via.hops = (uint8_t)(1 + rnd(3));
                x.via = &via;
            }
        } else if (what < nprofiles + 3) {
            x.h.kind = TERN_KIND_DATA;
            x.h.profile = (uint8_t)(what - nprofiles);
            x.frames = 1 + rnd(12);
            x.h.count = (uint8_t)x.frames;
        } else {
            x.h.kind = TERN_KIND_BEACON;
        }
        const unsigned unit = txn_unit(&x);
        for (unsigned j = 0; j < x.frames * unit; j++)
            payload[j] = (uint8_t)rnd(256);
        x.payload = payload;
        put_transmission(&x);
    }
}

/* ---- --rx ---- */

static void rx_hex(const uint8_t *b, size_t n)
{
    for (size_t i = 0; i < n; i++)
        printf("%02X", b[i]);
}

static void rx_event(void *user, const struct tern_rx_ev *ev)
{
    (void)user;
    switch (ev->type) {
    case TERN_RX_HEAD: {
        uint8_t bits[TERN_HEAD_BITS], bytes[TERN_HEAD_BYTES];
        tern_head_pack(ev->head, bits);
        tern_bits_pack(bits, TERN_HEAD_BITS, bytes);
        printf("head ");
        rx_hex(bytes, TERN_HEAD_BYTES);
        printf("\n");
        break;
    }
    case TERN_RX_VOICE:
        printf("voice profile=%u ok=%d codec=", ev->profile, ev->ok);
        rx_hex(ev->codec, ev->codec_bytes);
        printf("\n");
        break;
    case TERN_RX_TEXT:
        printf("text ");
        rx_hex((const uint8_t *)ev->text, strlen(ev->text));
        printf("\n");
        break;
    case TERN_RX_DATA:
        printf("data block=%u payload=", ev->block);
        rx_hex(ev->data, ev->data_bytes);
        printf("\n");
        break;
    case TERN_RX_VIA:
        printf("via entry=%012llX network=%s hops=%u\n", (unsigned long long)ev->via->entry,
               ev->via->network, ev->via->hops);
        break;
    case TERN_RX_END:
        printf("end\n");
        break;
    default:
        break;
    }
}

/* One segment to the receiver of lib/tern, as a demodulator without noise
 * delivers it. A segment without a sync word (preamble, switch frame) is
 * left out. The sync symbols of a frame of eight levels are +7 / -7: their
 * signs give the word as those of +3 / -3 do. */
static void rx_segment(struct tern_rx *rx, const int8_t *sym, size_t n, int *count)
{
    static struct tern_demod_frame f;
    static uint8_t bits[TERN_CODED_BITS_MAX];
    if (n != TERN_SYMBOLS_NARROW && n != TERN_SYMBOLS_WIDE)
        die("--rx: a segment of %zu symbols", n);
    unsigned word = 0;
    for (unsigned i = 0; i < TERN_SYNC_SYMBOLS; i++)
        word = (word << 1) | (sym[i] > 0);
    int type = -1, errors = 0;
    for (unsigned i = 0; i < SYNC_WORDS && type < 0; i++) {
        unsigned x = word ^ tern_sync_word(sync_order[i]);
        int e = 0;
        for (; x; x &= x - 1)
            e++;
        if (e <= 1) {
            type = (int)sync_order[i];
            errors = e;
        }
    }
    if (type < 0)
        return;
    /* the sync word names the number of levels (SPEC.md §3.2) */
    const int eight = tern_width_eight(type_width((enum tern_frame_type)type));
    memset(&f, 0, sizeof(f));
    f.type = (enum tern_frame_type)type;
    f.confirmed = ++*count;
    f.polarity = 1;
    f.level = 1.0f;
    f.noise_var = 0.01f;
    f.sync_errors = errors;
    f.nsym = n - TERN_SYNC_SYMBOLS;
    f.nsoft = (eight ? 3 : 2) * f.nsym;
    memcpy(f.symbols, sym + TERN_SYNC_SYMBOLS, f.nsym);
    if (eight) {
        tern_symbols8_to_bits(f.symbols, f.nsym, bits);
    } else {
        for (size_t i = 0; i < f.nsym; i++)
            if (f.symbols[i] > 3 || f.symbols[i] < -3)
                die("--rx: a symbol of eight levels in a %s frame, which has four",
                    type_name[type]);
        tern_symbols_to_bits(f.symbols, f.nsym, bits);
    }
    for (size_t i = 0; i < f.nsoft; i++)
        f.soft[i] = bits[i] ? 64 : -64;
    tern_rx_frame(rx, &f, rx_event, NULL);
}

static int run_rx(const char *path)
{
    static struct tern_rx rx;
    static int8_t sym[TERN_SYMBOLS_WIDE];
    static char line[4096];
    size_t have = 0;
    int in_segment = 0, count = 0;
    FILE *in = fopen(path, "r");
    if (!in)
        die("cannot read %s", path);
    tern_rx_init(&rx);
    for (;;) {
        char *got = fgets(line, sizeof(line), in);
        const int continued = got && (line[0] == ' ' || line[0] == '\t');
        if (in_segment && !continued) {
            rx_segment(&rx, sym, have, &count);
            in_segment = 0;
        }
        if (!got)
            break;
        const char *p = line;
        if (line[0] == '[') {
            tern_rx_lost(&rx, rx_event, NULL);
            tern_rx_init(&rx);
            count = 0;
            line[strcspn(line, "\r\n")] = '\0';
            printf("%s\n", line);
            continue;
        }
        if (!continued) {
            if (strncmp(line, "segment.", 8) != 0)
                continue;
            in_segment = 1;
            have = 0;
            p = strchr(line, '=');
            if (!p)
                die("--rx: no value in %s", line);
            p++;
        } else if (!in_segment) {
            continue;
        }
        for (;;) {
            char *end;
            const long v = strtol(p, &end, 10);
            if (end == p)
                break;
            if (have >= TERN_SYMBOLS_WIDE || v < -7 || v > 7 || v % 2 == 0)
                die("--rx: not a segment of symbols");
            sym[have++] = (int8_t)v;
            p = end;
        }
    }
    fclose(in);
    return 0;
}

/* ---- files ---- */

static const struct { const char *name; void (*gen)(void); } files[] = {
    { "crc.txt", gen_crc },         { "pn9.txt", gen_pn9 },   { "sync.txt", gen_sync },
    { "callsign.txt", gen_callsign }, { "head.txt", gen_head }, { "voice.txt", gen_voice },
    { "data.txt", gen_data },       { "side.txt", gen_side },
    { "transmission.txt", gen_transmission },
};

static int write_or_check(const char *dir, int check)
{
    static char path[1024], a[4096], b[4096];
    int differences = 0;
    for (unsigned i = 0; i < sizeof(files) / sizeof(files[0]); i++) {
        out = tmpfile();
        if (!out)
            die("no temporary file");
        files[i].gen();
        rewind(out);
        snprintf(path, sizeof(path), "%s/%s", dir, files[i].name);
        if (!check) {
            FILE *f = fopen(path, "w");
            if (!f)
                die("cannot write %s", path);
            size_t n;
            while ((n = fread(a, 1, sizeof(a), out)) > 0)
                fwrite(a, 1, n, f);
            if (fclose(f) != 0)
                die("cannot write %s", path);
        } else {
            FILE *f = fopen(path, "r");
            if (!f) {
                fprintf(stderr, "%s: missing\n", path);
                differences++;
            } else {
                for (unsigned line = 1;; line++) {
                    const char *x = fgets(a, sizeof(a), out), *y = fgets(b, sizeof(b), f);
                    if (!x && !y)
                        break;
                    if (!x || !y || strcmp(a, b) != 0) {
                        fprintf(stderr, "%s:%u: differs from what lib/tern generates now\n"
                                        "  file:      %s  generated: %s", path, line,
                                y ? b : "(end of file)\n", x ? a : "(end of file)\n");
                        differences++;
                        break;
                    }
                }
                fclose(f);
            }
        }
        fclose(out);
    }
    if (check && differences)
        fprintf(stderr, "%d file(s) differ. After a change of the air format (SPEC.md first):\n"
                        "  tern_vectors %s\n", differences, dir);
    return differences ? 1 : 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && argv[1][0] != '-')
        return write_or_check(argv[1], 0);
    if (argc == 3 && strcmp(argv[1], "--check") == 0)
        return write_or_check(argv[2], 1);
    if (argc == 4 && strcmp(argv[1], "--random") == 0) {
        rng_state = (uint32_t)strtoul(argv[2], NULL, 10);
        const unsigned count = (unsigned)strtoul(argv[3], NULL, 10);
        out = stdout;
        gen_random(count);
        return 0;
    }
    if (argc == 3 && strcmp(argv[1], "--rx") == 0)
        return run_rx(argv[2]);
    fprintf(stderr, "usage: tern_vectors DIR | --check DIR | --random SEED COUNT | --rx FILE\n");
    return 2;
}
