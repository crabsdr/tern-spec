/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

/* Files over the data link (§9.8): records, reader, CRC-32, names. */
#include <string.h>

#include "check.h"
#include "tern/crc.h"
#include "tern/files.h"
#include "tern/service.h"

static size_t feed_all(struct tern_file_reader *rd, const uint8_t *bytes, size_t len, size_t step,
                       struct tern_file_record *out, int max)
{
    int got = 0;
    for (size_t at = 0; at < len; at += step) {
        const uint8_t *p = bytes + at;
        size_t n = len - at < step ? len - at : step;
        struct tern_file_record r;
        while (got < max && tern_file_read(rd, &p, &n, &r)) {
            out[got] = r;
            got++;
        }
    }
    return (size_t)got;
}

int main(void)
{
    /* CRC-32 check value, in one go and in parts */
    const uint8_t digits[] = "123456789";
    CHECK_EQ(tern_crc32(0, digits, 9), 0xCBF43926u);
    CHECK_EQ(tern_crc32(tern_crc32(0, digits, 4), digits + 4, 5), 0xCBF43926u);
    CHECK_EQ(tern_crc32(0, digits, 0), 0);

    /* every record there and back, read a byte at a time */
    const struct tern_file_id id = { 0xCBF43926u, 1234567u };
    uint8_t piece[TERN_FILE_PIECE_MAX];
    for (unsigned i = 0; i < sizeof(piece); i++)
        piece[i] = (uint8_t)(i * 7);
    const struct tern_file_record recs[] = {
        { .type = TERN_FILE_OFFER, .file = id, .data = (const uint8_t *)"bild.jpg", .len = 8 },
        { .type = TERN_FILE_TAKE, .file = id, .at = 4096 },
        { .type = TERN_FILE_REFUSE, .file = id, .code = TERN_FILE_NOWHERE },
        { .type = TERN_FILE_PIECE, .at = 70000, .data = piece, .len = TERN_FILE_PIECE_MAX },
        { .type = TERN_FILE_DONE, .file = id, .code = TERN_FILE_WHOLE },
        { .type = TERN_FILE_STOP, .file = id },
    };
    uint8_t stream[2048];
    size_t len = 0;
    for (unsigned i = 0; i < sizeof(recs) / sizeof(recs[0]); i++) {
        size_t n = tern_file_pack(&recs[i], stream + len, sizeof(stream) - len);
        CHECK(n > 0);
        len += n;
    }
    CHECK_EQ(len, (3 + 17) + (3 + 12) + (3 + 9) + (3 + 516) + (3 + 9) + (3 + 8));
    for (size_t step = 1; step <= 600; step += 599) {
        struct tern_file_reader rd;
        struct tern_file_record got[8];
        tern_file_reader_reset(&rd);
        CHECK_EQ(feed_all(&rd, stream, len, step, got, 8), 6);
        CHECK_EQ(got[0].type, TERN_FILE_OFFER);
        CHECK_EQ(got[0].len, 8); /* its bytes live in the reader until the next record: checked below */
        CHECK(got[0].file.crc == id.crc && got[0].file.size == id.size);
        CHECK(got[1].type == TERN_FILE_TAKE && got[1].at == 4096);
        CHECK(got[2].type == TERN_FILE_REFUSE && got[2].code == TERN_FILE_NOWHERE);
        CHECK(got[3].type == TERN_FILE_PIECE && got[3].at == 70000 && got[3].len == TERN_FILE_PIECE_MAX);
        CHECK(got[4].type == TERN_FILE_DONE && got[4].code == TERN_FILE_WHOLE);
        CHECK(got[5].type == TERN_FILE_STOP && got[5].file.size == id.size);
    }
    /* the piece bytes themselves, read in one go */
    {
        struct tern_file_reader rd;
        struct tern_file_record r;
        tern_file_reader_reset(&rd);
        const struct tern_file_record one = { .type = TERN_FILE_PIECE, .at = 5, .data = piece, .len = 300 };
        size_t n = tern_file_pack(&one, stream, sizeof(stream));
        const uint8_t *p = stream;
        CHECK(tern_file_read(&rd, &p, &n, &r) == 1 && n == 0);
        CHECK(r.len == 300 && memcmp(r.data, piece, 300) == 0);
    }

    /* the name of an offer, read on its own */
    {
        struct tern_file_reader rd;
        struct tern_file_record r;
        tern_file_reader_reset(&rd);
        size_t n = tern_file_pack(&recs[0], stream, sizeof(stream));
        const uint8_t *p = stream;
        CHECK(tern_file_read(&rd, &p, &n, &r) == 1);
        CHECK(r.len == 8 && memcmp(r.data, "bild.jpg", 8) == 0);
    }

    /* what is not valid is not packed */
    {
        const struct tern_file_record empty = { .type = TERN_FILE_OFFER, .file = id, .len = 0 };
        const struct tern_file_record big = { .type = TERN_FILE_PIECE, .data = piece, .len = TERN_FILE_PIECE_MAX + 1 };
        const struct tern_file_record odd = { .type = 9 };
        CHECK_EQ(tern_file_pack(&empty, stream, sizeof(stream)), 0);
        CHECK_EQ(tern_file_pack(&big, stream, sizeof(stream)), 0);
        CHECK_EQ(tern_file_pack(&odd, stream, sizeof(stream)), 0);
        CHECK_EQ(tern_file_pack(&recs[1], stream, 10), 0);
    }

    /* unknown types, lengths that do not fit and records longer than any are skipped */
    {
        uint8_t s[1200];
        size_t n = 0;
        s[n++] = 9; s[n++] = 0; s[n++] = 3; s[n++] = 1; s[n++] = 2; s[n++] = 3;      /* unknown type */
        s[n++] = TERN_FILE_TAKE; s[n++] = 0; s[n++] = 2; s[n++] = 0; s[n++] = 0;     /* take too short */
        s[n++] = 200; s[n++] = 0x03; s[n++] = 0xE8;                                  /* 1000 bytes */
        memset(s + n, 0xAA, 1000);
        n += 1000;
        n += tern_file_pack(&recs[5], s + n, sizeof(s) - n);
        struct tern_file_reader rd;
        struct tern_file_record got[4];
        tern_file_reader_reset(&rd);
        CHECK_EQ(feed_all(&rd, s, n, 7, got, 4), 1);
        CHECK_EQ(got[0].type, TERN_FILE_STOP);
    }

    /* a record cut off by a broken link is forgotten at `first` */
    {
        struct tern_file_reader rd;
        struct tern_file_record r;
        tern_file_reader_reset(&rd);
        size_t n = tern_file_pack(&recs[0], stream, sizeof(stream));
        const uint8_t *p = stream;
        size_t part = 10;
        CHECK(tern_file_read(&rd, &p, &part, &r) == 0);
        tern_file_reader_reset(&rd);
        p = stream;
        CHECK(tern_file_read(&rd, &p, &n, &r) == 1 && r.type == TERN_FILE_OFFER);
    }

    /* names as a receiver may keep them */
    {
        char out[32];
        tern_file_name_clean((const uint8_t *)"../../etc/passwd", 16, out, sizeof(out));
        CHECK(strcmp(out, "passwd") == 0);
        tern_file_name_clean((const uint8_t *)"C:\\x\\.hidden", 12, out, sizeof(out));
        CHECK(strcmp(out, "hidden") == 0);
        tern_file_name_clean((const uint8_t *)"a\nb\x7f" "c.txt", 9, out, sizeof(out));
        CHECK(strcmp(out, "abc.txt") == 0);
        tern_file_name_clean((const uint8_t *)"dir/", 4, out, sizeof(out));
        CHECK(strcmp(out, "file") == 0);
        tern_file_name_clean((const uint8_t *)"long-name.txt", 13, out, 5);
        CHECK(strcmp(out, "long") == 0);
    }

    /* the answer says whether a station takes files (§8.2 byte 10) */
    {
        struct tern_report a = { .quality = 1, .impl = 4, .hardware = 1, .release = 142, .services = TERN_SERVICE_FILES };
        struct tern_report b;
        uint8_t payload[17];
        tern_report_pack(&a, payload);
        CHECK_EQ(payload[10], 1);
        CHECK(tern_report_parse(payload, &b) == 1 && b.services == TERN_SERVICE_FILES && b.release == 142);
        payload[10] = 0xFE; /* reserved bits are ignored */
        CHECK(tern_report_parse(payload, &b) == 1 && b.services == 0);
    }
    return CHECK_DONE();
}
