/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

/* Files over the data link, SPEC.md §9.8. */
#include "tern/files.h"

#include <string.h>

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static uint32_t get32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static void put_id(uint8_t *p, const struct tern_file_id *id)
{
    put32(p, id->crc);
    put32(p + 4, id->size);
}

size_t tern_file_pack(const struct tern_file_record *r, uint8_t *out, size_t room)
{
    size_t body;

    switch (r->type) {
    case TERN_FILE_OFFER:
        if (r->len == 0 || r->len > TERN_FILE_NAME_MAX)
            return 0;
        body = 8 + 1 + r->len;
        break;
    case TERN_FILE_TAKE:
        body = 8 + 4;
        break;
    case TERN_FILE_REFUSE:
    case TERN_FILE_DONE:
        body = 8 + 1;
        break;
    case TERN_FILE_PIECE:
        if (r->len == 0 || r->len > TERN_FILE_PIECE_MAX)
            return 0;
        body = 4 + r->len;
        break;
    case TERN_FILE_STOP:
        body = 8;
        break;
    default:
        return 0;
    }
    if (room < TERN_FILE_HEAD + body)
        return 0;
    out[0] = r->type;
    out[1] = (uint8_t)(body >> 8);
    out[2] = (uint8_t)body;
    uint8_t *p = out + TERN_FILE_HEAD;
    switch (r->type) {
    case TERN_FILE_OFFER:
        put_id(p, &r->file);
        p[8] = (uint8_t)r->len;
        memcpy(p + 9, r->data, r->len);
        break;
    case TERN_FILE_TAKE:
        put_id(p, &r->file);
        put32(p + 8, r->at);
        break;
    case TERN_FILE_REFUSE:
    case TERN_FILE_DONE:
        put_id(p, &r->file);
        p[8] = r->code;
        break;
    case TERN_FILE_PIECE:
        put32(p, r->at);
        memcpy(p + 4, r->data, r->len);
        break;
    default: /* STOP */
        put_id(p, &r->file);
        break;
    }
    return TERN_FILE_HEAD + body;
}

void tern_file_reader_reset(struct tern_file_reader *rd)
{
    rd->have = 0;
    rd->skip = 0;
}

/* The body of a whole record in rd->buf -> *r; 0 when its length does not fit its type. */
static int decode(struct tern_file_reader *rd, size_t body, struct tern_file_record *r)
{
    const uint8_t *p = rd->buf + TERN_FILE_HEAD;

    memset(r, 0, sizeof(*r));
    r->type = rd->buf[0];
    if (r->type != TERN_FILE_PIECE && r->type >= TERN_FILE_OFFER && r->type <= TERN_FILE_STOP) {
        if (body < 8)
            return 0;
        r->file.crc = get32(p);
        r->file.size = get32(p + 4);
    }
    switch (r->type) {
    case TERN_FILE_OFFER:
        if (body < 10 || p[8] == 0 || p[8] > TERN_FILE_NAME_MAX || body != 9u + p[8])
            return 0;
        r->data = p + 9;
        r->len = p[8];
        return 1;
    case TERN_FILE_TAKE:
        if (body != 12)
            return 0;
        r->at = get32(p + 8);
        return 1;
    case TERN_FILE_REFUSE:
    case TERN_FILE_DONE:
        if (body != 9)
            return 0;
        r->code = p[8];
        return 1;
    case TERN_FILE_PIECE:
        if (body < 5 || body > 4 + TERN_FILE_PIECE_MAX)
            return 0;
        r->at = get32(p);
        r->data = p + 4;
        r->len = (uint16_t)(body - 4);
        return 1;
    case TERN_FILE_STOP:
        return body == 8;
    default:
        return 0;
    }
}

int tern_file_read(struct tern_file_reader *rd, const uint8_t **data, size_t *len,
                   struct tern_file_record *r)
{
    while (*len > 0) {
        if (rd->skip > 0) {
            size_t n = *len < rd->skip ? *len : rd->skip;
            rd->skip -= (uint32_t)n;
            *data += n;
            *len -= n;
            continue;
        }
        if (rd->have < TERN_FILE_HEAD) {
            rd->buf[rd->have++] = **data;
            (*data)++;
            (*len)--;
            if (rd->have < TERN_FILE_HEAD)
                continue;
            size_t body = ((size_t)rd->buf[1] << 8) | rd->buf[2];
            if (TERN_FILE_HEAD + body > sizeof(rd->buf)) {
                /* longer than any record we know: skip it whole */
                rd->skip = (uint32_t)body;
                rd->have = 0;
                continue;
            }
            if (body > 0)
                continue;
        } else {
            rd->buf[rd->have++] = **data;
            (*data)++;
            (*len)--;
        }
        size_t body = ((size_t)rd->buf[1] << 8) | rd->buf[2];
        if (rd->have < TERN_FILE_HEAD + body)
            continue;
        rd->have = 0;
        if (decode(rd, body, r))
            return 1;
        /* unknown type or a length that does not fit: skipped */
    }
    return 0;
}

void tern_file_name_clean(const uint8_t *name, size_t len, char *out, size_t room)
{
    size_t from = 0, n = 0;

    if (room == 0)
        return;
    for (size_t i = 0; i < len; i++)
        if (name[i] == '/' || name[i] == '\\')
            from = i + 1;
    for (size_t i = from; i < len && n + 1 < room; i++) {
        uint8_t c = name[i];
        if (c < 0x20 || c == 0x7F)
            continue;
        if (n == 0 && c == '.')
            continue;
        out[n++] = (char)c;
    }
    if (n == 0) {
        static const char fallback[] = "file";
        n = sizeof(fallback) - 1 < room - 1 ? sizeof(fallback) - 1 : room - 1;
        memcpy(out, fallback, n);
    }
    out[n] = '\0';
}
