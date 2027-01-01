/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

/* Files over the data link, SPEC.md §9.8: the records of port 1, read from
 * and written to the byte stream of a link. What a station does with a file
 * (where it keeps it, who decides to take it) is left to the caller. */
#ifndef TERN_FILES_H
#define TERN_FILES_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define TERN_FILE_PORT       1       /* §9.5 port of files */
#define TERN_FILE_PIECE_MAX  512     /* bytes of a file in one piece */
#define TERN_FILE_NAME_MAX   100     /* bytes of a name, UTF-8 */
#define TERN_FILE_T_OFFER_MS 60000u  /* an offer is answered within this (§9.8) */
#define TERN_FILE_HEAD       3       /* type, length of the rest (uint16) */
/* the longest record: a piece */
#define TERN_FILE_RECORD_MAX (TERN_FILE_HEAD + 4 + TERN_FILE_PIECE_MAX)

enum tern_file_type {
    TERN_FILE_OFFER = 1,
    TERN_FILE_TAKE = 2,
    TERN_FILE_REFUSE = 3,
    TERN_FILE_PIECE = 4,
    TERN_FILE_DONE = 5,
    TERN_FILE_STOP = 6,
};

enum tern_file_reason {     /* refuse */
    TERN_FILE_DECLINED = 1, /* turned down by the operator */
    TERN_FILE_NOWHERE = 2,  /* nowhere to keep it */
    TERN_FILE_TOO_LARGE = 3,
    TERN_FILE_BUSY = 4,     /* busy with another file */
};

enum tern_file_result {     /* done */
    TERN_FILE_WHOLE = 0,    /* whole and the checksum right */
    TERN_FILE_WRONG = 1,    /* checksum wrong, dropped */
};

/* A file named by its content (§9.8): CRC-32 and length. */
struct tern_file_id {
    uint32_t crc;
    uint32_t size;
};

struct tern_file_record {
    uint8_t type;               /* enum tern_file_type */
    struct tern_file_id file;   /* all but PIECE */
    uint32_t at;                /* TAKE: bytes the receiver has; PIECE: where it begins */
    uint8_t code;               /* REFUSE: reason; DONE: result */
    const uint8_t *data;        /* OFFER: the name; PIECE: the bytes */
    uint16_t len;               /* of data */
};

/** Record -> bytes for the link. Returns their number, 0 when the record is
 *  not valid (name or piece too long or empty) or `room` too small. */
size_t tern_file_pack(const struct tern_file_record *r, uint8_t *out, size_t room);

/* Reads records from the byte stream of a link, as the bytes come. */
struct tern_file_reader {
    uint8_t buf[TERN_FILE_RECORD_MAX];
    size_t have;                /* bytes of the record in buf */
    uint32_t skip;              /* bytes still to skip of a record not kept */
};

/** Forgets a record begun: at a segment that sets `first` (§9.8 going on). */
void tern_file_reader_reset(struct tern_file_reader *rd);

/** Takes bytes from *data (advancing it and *len) until a record is whole:
 *  returns 1 and fills *r (its data points into the reader, valid until the
 *  next call). Returns 0 when the bytes are used up first. Records of an
 *  unknown type or a wrong length are skipped (§12.1 rule 1). */
int tern_file_read(struct tern_file_reader *rd, const uint8_t **data, size_t *len,
                   struct tern_file_record *r);

/** A name as the receiver may keep it (§9.8 rules): the part after the last
 *  '/' or '\\', without control characters and leading dots; "file" when
 *  nothing is left. Always ends `out` with 0. */
void tern_file_name_clean(const uint8_t *name, size_t len, char *out, size_t room);

#ifdef __cplusplus
}
#endif
#endif
