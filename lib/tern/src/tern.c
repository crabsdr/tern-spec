/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

#include "tern/tern.h"

/* SPEC §6 */
static const struct { uint16_t codec; uint8_t width, spread, type, crc; } profiles[TERN_PROFILE_COUNT] = {
    [TERN_PROFILE_RANGE] = { 64, TERN_NARROW, TERN_SPREAD, TERN_FT_VOICE, 0 },
    [TERN_PROFILE_HDN]   = { 280, TERN_NARROW, 1, TERN_FT_VOICE_HDN, 1 },
    [TERN_PROFILE_Q12]  = { 400, TERN_NARROW8, 1, TERN_FT_VOICE_Q12, 1 },
    [TERN_PROFILE_Q25]   = { 640, TERN_WIDE8, 1, TERN_FT_VOICE_Q25, 1 },
    [TERN_PROFILE_P12]   = { 320, TERN_NARROW8, 1, TERN_FT_VOICE_P12, 1 },
};

unsigned tern_profile_codec_bits(unsigned profile)
{
    return profile < TERN_PROFILE_COUNT ? profiles[profile].codec : 0;
}

enum tern_width tern_profile_width(unsigned profile)
{
    return profile < TERN_PROFILE_COUNT ? (enum tern_width)profiles[profile].width
                                        : TERN_NARROW;
}

unsigned tern_profile_voice_bits(unsigned profile)
{
    unsigned c = tern_profile_codec_bits(profile);
    return c ? TERN_SIDE_BITS + c + (profiles[profile].crc ? TERN_VOICE_CRC_BITS : 0) : 0;
}

int tern_profile_checksum(unsigned profile)
{
    return tern_profile_codec_bits(profile) ? profiles[profile].crc : 0;
}

unsigned tern_profile_spread(unsigned profile)
{
    return tern_profile_codec_bits(profile) ? profiles[profile].spread : 1;
}

enum tern_frame_type tern_profile_frame_type(unsigned profile)
{
    return tern_profile_codec_bits(profile) ? (enum tern_frame_type)profiles[profile].type
                                            : TERN_FT_COUNT;
}

int tern_frame_type_profile(enum tern_frame_type t)
{
    for (unsigned p = 0; p < TERN_PROFILE_COUNT; p++)
        if (profiles[p].codec && profiles[p].type == (uint8_t)t)
            return (int)p;
    return -1;
}

unsigned tern_coded_bits(enum tern_width w)
{
    return w == TERN_WIDE ? TERN_CODED_BITS_WIDE : w == TERN_WIDE8 ? TERN_CODED_BITS_WIDE8
         : w == TERN_NARROW8 ? TERN_CODED_BITS_NARROW8 : TERN_CODED_BITS_NARROW;
}

uint16_t tern_sync_word(enum tern_frame_type t)
{
    switch (t) {
    case TERN_FT_HEAD: return TERN_SYNC_HEAD;
    case TERN_FT_VOICE: return TERN_SYNC_VOICE;
    case TERN_FT_DATA: return TERN_SYNC_DATA;
    case TERN_FT_END: return TERN_SYNC_END;
    case TERN_FT_VOICE_HDN: return TERN_SYNC_VOICE_HDN;
    case TERN_FT_DATA_FAST: return TERN_SYNC_DATA_FAST;
    case TERN_FT_DATA_LONG: return TERN_SYNC_DATA_LONG;
    case TERN_FT_VOICE_Q12: return TERN_SYNC_VOICE_Q12;
    case TERN_FT_VOICE_Q25: return TERN_SYNC_VOICE_Q25;
    case TERN_FT_VOICE_P12: return TERN_SYNC_VOICE_P12;
    default: return 0;
    }
}
