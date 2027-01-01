/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

#include <math.h>
#include <string.h>
#include "tern/link.h"
#include "tern/bits.h"
#include "tern/conv.h"
#include "tern/crc.h"

/* Static scratch, see frame.c: one thread at a time, small firmware stacks */
static uint8_t s_info[TERN_CONV_MAX_INFO];
static uint8_t s_chan[TERN_CODED_BITS_MAX];
static int8_t s_soft[TERN_CODED_BITS_MAX];

/* ---- side channel blocks (SPEC §5.3) ---- */

static void head_block(struct tern_tx *t)
{
    uint8_t content[15];
    tern_side_head_content(&t->head, content);
    tern_side_block(TERN_SIDE_HEAD, content, t->block);
    t->blocks_since_head = 0;
}

static int text_block(struct tern_tx *t)
{
    unsigned segments = (t->text_len + 12) / 13;
    if (segments == 0)
        return 0;
    if (t->text_segment >= segments)
        t->text_segment = 0;
    uint8_t content[15];
    memset(content, 0, sizeof(content));
    content[0] = (uint8_t)(((unsigned)t->text_number << 4) | (t->text_segment & 15u));
    content[1] = (uint8_t)t->text_len;
    unsigned off = t->text_segment * 13;
    unsigned n = t->text_len - off;
    if (n > 13)
        n = 13;
    memcpy(content + 2, t->text + off, n);
    tern_side_block(TERN_SIDE_TEXT, content, t->block);
    t->text_segment++;
    t->blocks_since_head++;
    return 1;
}

/* A via block in place of a head block (SPEC §5.3): never the first block,
 * only every third, and only after a head block */
static int via_block(struct tern_tx *t)
{
    if (!t->via_set || t->blocks % TERN_SIDE_HEAD_EVERY != 1 || !t->last_was_head)
        return 0;
    uint8_t content[15];
    tern_side_via_content(&t->via, content);
    tern_side_block(TERN_SIDE_VIA, content, t->block);
    t->blocks_since_head++;
    return 1;
}

static void next_block(struct tern_tx *t)
{
    int head = 0;
    /* at least every third block is a head block (SPEC §5.3) */
    if (t->blocks_since_head >= TERN_SIDE_HEAD_EVERY - 1 || !text_block(t)) {
        if (!via_block(t)) {
            head_block(t);
            head = 1;
        }
    }
    t->last_was_head = head;
    t->blocks++;
    t->side_pos = 0;
}

void tern_tx_set_via(struct tern_tx *t, const struct tern_via *via)
{
    t->via_set = via != NULL;
    if (via)
        t->via = *via;
}

/* ---- transmitter ---- */

void tern_tx_start(struct tern_tx *t, const struct tern_head *head)
{
    memset(t, 0, sizeof(*t));
    t->head = *head;
    t->head.version = TERN_SPEC_VERSION;
    t->w = tern_profile_width(head->profile);
    t->stage = TERN_TX_PREAMBLE;
    t->preamble_left = 2;          /* 80 ms, SPEC §2.2 */
    t->text_number = 1;
    t->data_frames = head->count;
    if (head->kind != TERN_KIND_VOICE) {
        /* packets are narrow; the head's profile names the DATA format (§5.2) */
        t->w = TERN_NARROW;
        t->data_format = head->profile;
        if (tern_data_payload(t->data_format) == 0)
            t->data_format = TERN_DATA_FORMAT_DATA;
    }
    head_block(t);
    t->last_was_head = 1;
    t->blocks = 1;
}

void tern_tx_set_text(struct tern_tx *t, const char *text)
{
    size_t len = text ? strlen(text) : 0;
    if (len > TERN_TEXT_MAX)
        len = TERN_TEXT_MAX;
    if (len == t->text_len && memcmp(t->text, text, len) == 0)
        return;
    /* a text that grows keeps its number; a different one gets a new one */
    if (len < t->text_len || memcmp(t->text, text, t->text_len) != 0) {
        t->text_number = (uint8_t)((t->text_number + 1u) & 15u);
        if (t->text_number == 0)
            t->text_number = 1;
        t->text_segment = 0;
    }
    memcpy(t->text, text, len);
    t->text[len] = '\0';
    t->text_len = (unsigned)len;
}

void tern_tx_end(struct tern_tx *t)
{
    t->end_requested = 1;
}

int tern_tx_wants_codec(const struct tern_tx *t)
{
    return t->stage == TERN_TX_PAYLOAD && t->head.kind == TERN_KIND_VOICE;
}

unsigned tern_tx_data_bytes(const struct tern_tx *t)
{
    return tern_data_payload(t->data_format);
}

void tern_tx_set_frames(struct tern_tx *t, unsigned frames)
{
    t->data_frames = frames;
}

void tern_tx_set_preamble(struct tern_tx *t, unsigned frames)
{
    if (t->stage == TERN_TX_PREAMBLE && frames >= 2)
        t->preamble_left = frames;
}

int tern_tx_wants_data(const struct tern_tx *t)
{
    return t->stage == TERN_TX_PAYLOAD && t->head.kind != TERN_KIND_VOICE;
}

void tern_tx_set_block(struct tern_tx *t, uint8_t block)
{
    t->block_number = block;
    t->block_set = 1;
}

static size_t frame_out(enum tern_width w, enum tern_frame_type type,
                        const uint8_t *info, size_t ninfo, int8_t *symbols)
{
    uint8_t *chan = s_chan;
    tern_frame_encode(w, info, ninfo, chan);
    tern_frame_symbols(w, type, chan, symbols);
    return tern_width_wide(w) ? TERN_SYMBOLS_WIDE : TERN_SYMBOLS_NARROW;
}

static size_t preamble_out(enum tern_width w, int8_t *symbols)
{
    size_t n = tern_width_wide(w) ? TERN_SYMBOLS_WIDE : TERN_SYMBOLS_NARROW;
    for (size_t i = 0; i < n; i++)
        symbols[i] = (i & 1) ? -3 : 3;
    return n;
}

/* One VOICE frame on the air. info: the information bits of a new voice
 * frame, NULL for a flush frame of a spread profile. A spread profile sends
 * bit i of voice frame k in frame k + (i mod TERN_SPREAD), SPEC §4 step 5:
 * this frame carries a quarter of the new one and of each of the three
 * before it. */
static size_t spread_out(struct tern_tx *t, enum tern_frame_type type, const uint8_t *info,
                         size_t ninfo, int8_t *symbols)
{
    uint8_t *chan = s_chan;
    const size_t n = tern_coded_bits(t->w);
    if (info)
        tern_frame_code(t->w, info, ninfo, chan);
    else
        memset(chan, 0, n);
    for (size_t i = 0; i < n; i++) {
        const unsigned back = (unsigned)(i % TERN_SPREAD);
        const uint8_t own = chan[i];
        if (back > 0)
            chan[i] = t->spread[back - 1][i];
        /* keep this frame's bit for the frames to come */
        for (unsigned j = TERN_SPREAD - 1; j-- > 1;)
            t->spread[j][i] = t->spread[j - 1][i];
        t->spread[0][i] = own;
    }
    tern_frame_whiten(t->w, chan);
    tern_frame_symbols(t->w, type, chan, symbols);
    return tern_width_wide(t->w) ? TERN_SYMBOLS_WIDE : TERN_SYMBOLS_NARROW;
}

static size_t voice_out(struct tern_tx *t, const uint8_t *info, int8_t *symbols)
{
    const unsigned profile = t->head.profile;
    const enum tern_frame_type type = tern_profile_frame_type(profile);
    if (tern_profile_spread(profile) > 1)
        return spread_out(t, type, info, tern_profile_voice_bits(profile), symbols);
    tern_frame_encode(t->w, info, tern_profile_voice_bits(profile), s_chan);
    tern_frame_symbols(t->w, type, s_chan, symbols);
    return tern_width_wide(t->w) ? TERN_SYMBOLS_WIDE : TERN_SYMBOLS_NARROW;
}

size_t tern_tx_next(struct tern_tx *t, const uint8_t *codec, int8_t *symbols,
                    enum tern_width *w)
{
    uint8_t *info = s_info;
    switch (t->stage) {
    case TERN_TX_PREAMBLE:
        *w = TERN_NARROW;
        if (--t->preamble_left == 0)
            t->stage = TERN_TX_HEAD1;
        return preamble_out(TERN_NARROW, symbols);
    case TERN_TX_HEAD1:
    case TERN_TX_HEAD2:
        *w = TERN_NARROW;
        tern_head_pack(&t->head, info);
        if (t->stage == TERN_TX_HEAD1) {
            t->stage = TERN_TX_HEAD2;
        } else if (t->head.kind != TERN_KIND_VOICE && t->data_frames == 0) {
            t->stage = TERN_TX_END;
        } else {
            t->stage = tern_width_wide(t->w) ? TERN_TX_SWITCH : TERN_TX_PAYLOAD;
        }
        return frame_out(TERN_NARROW, TERN_FT_HEAD, info, TERN_HEAD_BITS, symbols);
    case TERN_TX_SWITCH:
        *w = TERN_WIDE;
        t->stage = TERN_TX_PAYLOAD;
        return preamble_out(TERN_WIDE, symbols);
    case TERN_TX_PAYLOAD: {
        *w = t->w;
        if (t->head.kind == TERN_KIND_VOICE) {
            if (t->end_requested && codec == NULL) {
                /* nothing more to say: flush a spread profile, then END */
                if (t->frames > 0 && tern_profile_spread(t->head.profile) > 1) {
                    t->stage = TERN_TX_FLUSH;
                    t->flush_left = tern_profile_spread(t->head.profile) - 1;
                } else {
                    t->stage = TERN_TX_END;
                }
                return tern_tx_next(t, NULL, symbols, w);
            }
            if (t->end_requested) {
                /* this frame still goes out */
                if (tern_profile_spread(t->head.profile) > 1) {
                    t->stage = TERN_TX_FLUSH;
                    t->flush_left = tern_profile_spread(t->head.profile) - 1;
                } else {
                    t->stage = TERN_TX_END;
                }
            }
            /* side channel byte, codec bytes, checksum */
            if (t->side_pos >= TERN_SIDE_BLOCK)
                next_block(t);
            tern_voice_pack(t->head.profile, t->block[t->side_pos++], codec, info);
            t->frames++;
            return voice_out(t, info, symbols);
        }
        /* data frames: codec holds the payload bytes of one frame per call */
        static const uint8_t zeros[TERN_DATA_PAYLOAD_MAX];
        tern_data_pack(t->data_format, t->block_set ? t->block_number : (uint8_t)t->frames,
                       codec ? codec : zeros, info);
        t->block_set = 0;
        t->frames++;
        if (tern_data_spread(t->data_format) > 1) {
            /* DATA long travels like a Long range voice frame, and the last frames need three more */
            if (t->frames >= t->data_frames) {
                t->stage = TERN_TX_FLUSH;
                t->flush_left = tern_data_spread(t->data_format) - 1;
            }
            return spread_out(t, tern_data_frame_type(t->data_format), info,
                              tern_data_bits(t->data_format), symbols);
        }
        if (t->frames >= t->data_frames)
            t->stage = TERN_TX_END;
        return frame_out(TERN_NARROW, tern_data_frame_type(t->data_format), info,
                         tern_data_bits(t->data_format), symbols);
    }
    case TERN_TX_FLUSH:
        /* SPEC §4 step 5: the rest of the last spread frames, no new one */
        *w = t->w;
        if (--t->flush_left == 0)
            t->stage = TERN_TX_END;
        if (t->head.kind != TERN_KIND_VOICE)
            return spread_out(t, tern_data_frame_type(t->data_format), NULL,
                              tern_data_bits(t->data_format), symbols);
        return voice_out(t, NULL, symbols);
    case TERN_TX_END:
        /* the END frame of an eight-level transmission has four levels:
         * every receiver reads it */
        *w = t->head.kind == TERN_KIND_VOICE && tern_width_wide(t->w) ? TERN_WIDE : TERN_NARROW;
        t->stage = TERN_TX_DONE;
        tern_head_pack(&t->head, info);
        return frame_out(*w, TERN_FT_END, info, TERN_HEAD_BITS, symbols);
    default:
        return 0;
    }
}

/* ---- receiver ---- */

void tern_rx_init(struct tern_rx *r)
{
    memset(r, 0, sizeof(*r));
    r->w = TERN_NARROW;
}

uint8_t tern_quality_byte(float noise_var, enum tern_width w)
{
    if (tern_width_eight(w)) {
        /* the variance counts in units of the eight-level alphabet and is
         * turned into those of the four-level one; the width stays */
        const float u = TERN_DEV_UNIT_NARROW8 / TERN_DEV_INNER_NARROW;
        noise_var *= u * u;
        w = tern_width_wide(w) ? TERN_WIDE : TERN_NARROW;
    }
    if (noise_var <= 0.0f)
        return (uint8_t)(((unsigned)w << 6) | 62);
    float cn = 10.0f * log10f(0.8f / noise_var);
    int v = (int)lrintf(cn);
    if (v < 0) v = 0;
    if (v > 62) v = 62;
    return (uint8_t)(((unsigned)w << 6) | (unsigned)v);
}

int tern_quality_cn(uint8_t q)
{
    unsigned v = q & 0x3F;
    return v == 63 ? -1 : (int)v;
}

static void emit(struct tern_rx *r, tern_rx_cb cb, void *user, struct tern_rx_ev *ev)
{
    ev->head = &r->head;
    ev->head_valid = r->head_valid;
    ev->profile = r->profile;
    ev->w = r->w;
    ev->via = r->via_valid ? &r->via : NULL;
    ev->quality_byte = r->nv_n ? tern_quality_byte(r->nv_sum / (float)r->nv_n,
                                                   tern_width_wide(r->w) ? TERN_WIDE : TERN_NARROW)
                               : TERN_QUALITY_UNKNOWN;
    if (cb)
        cb(user, ev);
}

static void close_tx(struct tern_rx *r, tern_rx_cb cb, void *user)
{
    if (!r->open)
        return;
    struct tern_rx_ev ev = { .type = TERN_RX_END };
    emit(r, cb, user, &ev);
    /* the demodulator letting go is not the end of a transmission it could
     * not follow (SPEC §7.2) */
    const int unknown = r->unknown, run = r->run, run_type = r->run_type, run_at = r->run_at;
    tern_rx_init(r);
    r->unknown = unknown;
    r->run = run;
    r->run_type = run_type;
    r->run_at = run_at;
}

/* A side channel block arrived whole and good (SPEC §5.3) */
static void side_block(struct tern_rx *r, tern_rx_cb cb, void *user)
{
    if (r->block[0] == TERN_SIDE_HEAD) {
        struct tern_head h;
        if (tern_side_head_parse(r->block + 1, &h)) {
            h.profile = (uint8_t)r->profile;
            if (!r->head_valid) {
                r->head = h;
                r->head_valid = 1;
                struct tern_rx_ev ev = { .type = TERN_RX_HEAD };
                emit(r, cb, user, &ev);
            }
        } else if (h.version != TERN_SPEC_VERSION) {
            /* late entry into a transmission of another version: ignored
             * from here on (SPEC §5.2) */
            r->foreign = 1;
        }
    } else if (r->block[0] == TERN_SIDE_TEXT) {
        uint8_t number = (uint8_t)(r->block[1] >> 4), seg = (uint8_t)(r->block[1] & 15), len = r->block[2];
        if (len > TERN_TEXT_MAX)
            return;
        if (number != r->text_number || len < r->text_len) {
            memset(r->text, 0, sizeof(r->text));
            r->text_have = 0;
            r->text_number = number;
        }
        r->text_len = len;
        unsigned off = seg * 13u;
        if (off >= len)
            return;
        unsigned n = len - off;
        if (n > 13)
            n = 13;
        memcpy(r->text + off, r->block + 3, n);
        r->text_have |= (uint16_t)(1u << (unsigned)seg);
        unsigned segments = (len + 12) / 13;
        if (r->text_have == ((1u << segments) - 1)) {
            r->text[len] = '\0';
            struct tern_rx_ev ev = { .type = TERN_RX_TEXT, .text = r->text };
            emit(r, cb, user, &ev);
        }
    } else if (r->block[0] == TERN_SIDE_VIA) {
        struct tern_via v;
        if (!tern_side_via_parse(r->block + 1, &v))
            return;
        const int changed = !r->via_valid || v.entry != r->via.entry || v.hops != r->via.hops
                            || strcmp(v.network, r->via.network) != 0;
        r->via = v;
        r->via_valid = 1;
        if (changed) {
            struct tern_rx_ev ev = { .type = TERN_RX_VIA };
            emit(r, cb, user, &ev);
        }
    }
}

/* One more byte of the side channel, or a gap. The bytes of 18 consecutive
 * voice frames make a block; a receiver that joined late does not know
 * where blocks begin and tries every position until a checksum fits. */
static void side_byte(struct tern_rx *r, int good, uint8_t byte, tern_rx_cb cb, void *user)
{
    if (!good) {
        r->side_have = 0;
        return;
    }
    memmove(r->block, r->block + 1, TERN_SIDE_BLOCK - 1);
    r->block[TERN_SIDE_BLOCK - 1] = byte;
    if (r->side_have < TERN_SIDE_BLOCK)
        r->side_have++;
    if (r->side_have == TERN_SIDE_BLOCK && tern_side_block_ok(r->block)) {
        side_block(r, cb, user);
        r->side_have = 0;
    }
}

/* A voice frame decoded: checksum, side channel, event */
static void voice_done(struct tern_rx *r, unsigned profile, const uint8_t *info, int quality,
                       int have, tern_rx_cb cb, void *user)
{
    uint8_t side = 0;
    const int good = have && tern_voice_unpack(profile, info, &side, r->codec);
    r->frames++;
    if (!good)
        r->bad++;
    r->good_run = good ? r->good_run + 1 : 0;
    side_byte(r, good, side, cb, user);
    struct tern_rx_ev ev = { .type = TERN_RX_VOICE, .quality = quality };
    /* the payload is handed over also when its checksum failed: what to do
     * with it is the codec's matter (SPEC §6), `ok` says which it is */
    ev.codec = have ? r->codec : NULL;
    ev.codec_bytes = have ? tern_profile_codec_bits(profile) / 8 : 0;
    ev.ok = good;
    ev.good_run = r->good_run;
    emit(r, cb, user, &ev);
}

/* A VOICE frame from the air. Profiles that are spread (SPEC §4 step 5)
 * decode the voice frame that began TERN_SPREAD - 1 frames ago. */
static void voice_frame(struct tern_rx *r, const struct tern_demod_frame *f, unsigned profile,
                        tern_rx_cb cb, void *user)
{
    uint8_t *info = s_info;
    const size_t n = tern_coded_bits(r->w);
    const size_t nbits = tern_profile_voice_bits(profile);
    if (profile != r->profile || !r->profile_known) {
        /* first frame of this profile: nothing gathered yet */
        r->profile = profile;
        r->profile_known = 1;
        r->spread_frames = 0;
    }
    if (tern_profile_spread(profile) <= 1) {
        int q = tern_frame_decode(r->w, f->soft, nbits, info);
        voice_done(r, profile, info, q, 1, cb, user);
        return;
    }
    /* spread[0] is the newest frame, spread[3] the one three frames ago */
    for (unsigned j = TERN_SPREAD - 1; j > 0; j--)
        memcpy(r->spread[j], r->spread[j - 1], n);
    memcpy(r->spread[0], f->soft, n);
    r->spread_frames++;
    if (r->spread_frames < TERN_SPREAD)
        return;                  /* the first voice frame is not complete yet */
    int8_t *soft = s_soft;
    for (size_t i = 0; i < n; i++)
        soft[i] = r->spread[TERN_SPREAD - 1 - (i % TERN_SPREAD)][i];
    int q = tern_frame_decode(r->w, soft, nbits, info);
    voice_done(r, profile, info, q, 1, cb, user);
}

/* 1 when two heads are those of one transmission: every field but the
 * quality, which the END frame may give anew (SPEC §5.5) */
static int same_head(const struct tern_head *a, const struct tern_head *b)
{
    return a->src == b->src && a->dst == b->dst && a->version == b->version && a->kind == b->kind
           && a->profile == b->profile && a->flags == b->flags && a->number == b->number
           && a->count == b->count && a->caps == b->caps;
}

void tern_rx_frame(struct tern_rx *r, const struct tern_demod_frame *f, tern_rx_cb cb,
                   void *user)
{
    uint8_t *info = s_info;
    if ((int)f->type >= TERN_FT_COUNT)
        return;                     /* an M17 frame (SPEC §6.1): not ours to decode */
    r->w = f->nsym == TERN_PAYLOAD_SYMBOLS_WIDE
               ? (f->nsoft == TERN_CODED_BITS_WIDE8 ? TERN_WIDE8 : TERN_WIDE)
               : f->nsoft == TERN_CODED_BITS_NARROW8 ? TERN_NARROW8 : TERN_NARROW;
    /* summed in units of the four-level alphabet, whatever the frame */
    const float u8 = TERN_DEV_UNIT_NARROW8 / TERN_DEV_INNER_NARROW;
    r->nv_sum += tern_width_eight(r->w) ? f->noise_var * u8 * u8 : f->noise_var;
    r->nv_n++;
    switch (f->type) {
    case TERN_FT_HEAD:
    case TERN_FT_END: {
        struct tern_head h;
        int q = tern_frame_decode(r->w, f->soft, TERN_HEAD_BITS, info);
        const int whole = tern_head_unpack(info, &h);
        if (whole && h.version == TERN_SPEC_VERSION) {
            if (f->type == TERN_FT_HEAD && r->open && r->head_valid
                && (h.src != r->head.src || h.number != r->head.number))
                close_tx(r, cb, user);   /* a new transmission without END */
            r->open = 1;
            r->head = h;
            r->head_valid = 1;
            r->profile = h.profile;
            r->profile_known = h.kind == TERN_KIND_VOICE;
            /* speech in a profile that is not known here: the frames that
             * follow cannot be read, and nothing that looks like a VOICE
             * frame inside them is one (SPEC §7.2). An END frame is the end
             * of whatever was going on. */
            r->unknown = f->type == TERN_FT_HEAD && h.kind == TERN_KIND_VOICE
                         && tern_profile_codec_bits(h.profile) == 0;
            r->run = 0;
            r->foreign = 0;
            if (f->type == TERN_FT_HEAD && h.kind != TERN_KIND_VOICE)
                r->spread_frames = 0;    /* spread DATA frames start anew behind a head */
            struct tern_rx_ev ev = { .type = TERN_RX_HEAD, .quality = q, .ok = 1 };
            emit(r, cb, user, &ev);
        } else {
            r->open = 1;
            if (whole && f->type == TERN_FT_HEAD) {
                /* a head of another version of the specification: the
                 * transmission is ignored, the channel counts as busy
                 * (SPEC §5.2, §7.2) */
                r->foreign = 1;
                r->head_valid = 0;
            } else if (!whole) {
                r->bad++;
            }
        }
        if (f->type == TERN_FT_END)
            close_tx(r, cb, user);
        break;
    }
    case TERN_FT_VOICE:
    case TERN_FT_VOICE_HDN:
    case TERN_FT_VOICE_Q12:
    case TERN_FT_VOICE_Q25:
    case TERN_FT_VOICE_P12: {
        const int p = tern_frame_type_profile(f->type);
        if (p < 0 || tern_profile_width((unsigned)p) != r->w)
            break;               /* a word of the other width: a false lock */
        if (r->foreign) {
            r->open = 1;
            break;               /* behind a head of another version (SPEC §5.2) */
        }
        if (r->unknown) {
            /* Behind a head with an unknown profile the demodulator hunts
             * inside a signal that is not noise, and pieces of payload look
             * like a sync word, now and then twice in a row. Frames of one
             * profile that follow one another, each behind a sync word that
             * was found, are a new transmission. */
            const int next = r->run > 0 && (int)f->type == r->run_type && f->sync_errors < TERN_SYNC_SYMBOLS
                             && f->confirmed == r->run_at + 1;
            r->run = next ? r->run + 1 : 1;
            r->run_type = (int)f->type;
            r->run_at = f->confirmed;
            if (r->run < TERN_RX_FOLLOWED)
                break;
            r->unknown = 0;
        }
        r->open = 1;
        voice_frame(r, f, (unsigned)p, cb, user);
        break;
    }
    case TERN_FT_DATA_LONG: {
        /* spread over four frames as Long range speech is (§4 step 5): this
         * frame completes the DATA long frame that began three frames ago */
        const size_t n = TERN_CODED_BITS_NARROW;
        uint8_t block;
        r->open = 1;
        if (r->w != TERN_NARROW || r->foreign)
            break;
        if (r->profile_known) {
            /* speech before it in the same buffer: start anew */
            r->profile_known = 0;
            r->spread_frames = 0;
        }
        for (unsigned j = TERN_SPREAD - 1; j > 0; j--)
            memcpy(r->spread[j], r->spread[j - 1], n);
        memcpy(r->spread[0], f->soft, n);
        if (++r->spread_frames < TERN_SPREAD)
            break;
        int8_t *soft = s_soft;
        for (size_t i = 0; i < n; i++)
            soft[i] = r->spread[TERN_SPREAD - 1 - (i % TERN_SPREAD)][i];
        int q = tern_frame_decode(TERN_NARROW, soft, TERN_LONG_BITS, info);
        if (tern_data_unpack(TERN_DATA_FORMAT_LONG, info, &block, r->data)) {
            struct tern_rx_ev ev = { .type = TERN_RX_DATA, .quality = q, .ok = 1,
                                     .block = block, .data = r->data,
                                     .data_bytes = TERN_LONG_PAYLOAD };
            emit(r, cb, user, &ev);
        } else {
            r->bad++;
        }
        break;
    }
    case TERN_FT_DATA:
    case TERN_FT_DATA_FAST: {
        /* the demodulator did not find the sync word of this frame and
         * hands it over as a frame of the type before it (sync_errors 16) */
        const int guessed = f->sync_errors >= TERN_SYNC_SYMBOLS;
        if (guessed && !r->open)
            break;               /* behind the end of a transmission: opens nothing */
        r->open = 1;
        if (r->foreign)
            break;
        const unsigned format = f->type == TERN_FT_DATA_FAST ? TERN_DATA_FORMAT_FAST
                                                             : TERN_DATA_FORMAT_DATA;
        uint8_t block;
        int q = tern_frame_decode(TERN_NARROW, f->soft, tern_data_bits(format), info);
        if (r->w == TERN_NARROW && tern_data_unpack(format, info, &block, r->data)) {
            if (guessed && format == TERN_DATA_FORMAT_DATA) {
                /* SPEC §3.2: an END frame is coded as a DATA frame is and has
                 * its CRC-16 over the same 18 bytes, so without its sync word
                 * it arrives here with a good checksum. It is the END frame
                 * when it holds the head of this transmission; without a head
                 * to compare with the frame is not taken. */
                struct tern_head h;
                if (!r->head_valid)
                    break;
                if (tern_head_unpack(info, &h) && same_head(&h, &r->head)) {
                    r->head = h;         /* with the latest quality (§5.5) */
                    r->unknown = 0;
                    r->run = 0;
                    struct tern_rx_ev end = { .type = TERN_RX_HEAD, .quality = q, .ok = 1 };
                    emit(r, cb, user, &end);
                    close_tx(r, cb, user);
                    break;
                }
            }
            struct tern_rx_ev ev = { .type = TERN_RX_DATA, .quality = q, .ok = 1,
                                     .block = block, .data = r->data,
                                     .data_bytes = tern_data_payload(format) };
            emit(r, cb, user, &ev);
        } else {
            r->bad++;
        }
        break;
    }
    default:
        break;
    }
}

void tern_rx_lost(struct tern_rx *r, tern_rx_cb cb, void *user)
{
    close_tx(r, cb, user);
}

void tern_rx_carrier_gone(struct tern_rx *r)
{
    r->unknown = 0;
    r->run = 0;
    r->foreign = 0;
}
