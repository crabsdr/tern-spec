/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

/* 4FSK modem for the FM path, SPEC.md §2–§3. The modulator produces the
 * instantaneous frequency deviation in Hz at 48 kHz; the demodulator takes
 * discriminator samples in the same unit (any linear scale works, the level
 * is estimated from the sync word). Float arithmetic, no heap. */
#ifndef TERN_MODEM_H
#define TERN_MODEM_H
#include <stddef.h>
#include <stdint.h>
#include "tern/tern.h"
#ifdef __cplusplus
extern "C" {
#endif

#define TERN_RRC_TAPS_MAX (TERN_RRC_SPAN * TERN_SPS_NARROW + 1)  /* 81 */

/* ---- modulator ---- */
struct tern_mod {
    enum tern_width w;
    int sps, ntaps;
    float taps[TERN_RRC_TAPS_MAX];
    float dev;                          /* Hz per symbol unit */
    int8_t hist[TERN_RRC_SPAN + 1];     /* last symbols, hist[0] newest */
    /* TERN_NARROW8 and TERN_WIDE8 only: both alphabets of the width pass one
     * shaping filter, so the history holds deviations in Hz */
    float dev8;                         /* Hz per unit of the eight-level alphabet */
    float hz[TERN_RRC_SPAN + 1];
};
/** TERN_NARROW8, TERN_WIDE8: a modulator of that width that takes symbols
 *  of both alphabets, four levels through tern_mod_symbols() and
 *  tern_mod_preamble(), eight through tern_mod_symbols8(), without a break
 *  in the shaping filter. */
void tern_mod_init(struct tern_mod *m, enum tern_width w);
/** n symbols -> n * sps samples (Hz). */
size_t tern_mod_symbols(struct tern_mod *m, const int8_t *sym, size_t n, float *out);
/** n symbols of the eight-level alphabet (-7 ... +7) -> n * sps samples
 *  (Hz). Only for a modulator of an eight-level format; else 0. */
size_t tern_mod_symbols8(struct tern_mod *m, const int8_t *sym, size_t n, float *out);
/** Another deviation for the eight-level alphabet than
 *  TERN_DEV_UNIT_NARROW8 or TERN_DEV_UNIT_WIDE8: Hz for the symbol +1 in
 *  the modulator's width. For trials. */
void tern_mod_dev8(struct tern_mod *m, float hz);
/** Flush the shaping filter with zero symbols: span * sps samples. */
size_t tern_mod_flush(struct tern_mod *m, float *out);
/** Alternating +3/-3 preamble or switch pattern, n symbols. */
size_t tern_mod_preamble(struct tern_mod *m, size_t n, float *out);

/* ---- demodulator ---- */
#define TERN_DEMOD_HIST 4096           /* samples kept, power of two */
#define TERN_DEMOD_SOFT_SCALE 40.0f
#define TERN_DEMOD_SYNC_MIN 0.50f      /* normalised correlation to lock */
#define TERN_DEMOD_SYNC_TRACK 0.45f    /* to keep lock on the next frame */
#define TERN_DEMOD_LOST_MAX 3          /* SPEC §5.5 */
#define TERN_DEMOD_PRE_SYMBOLS 32      /* preamble correlation length */
#define TERN_DEMOD_PRE_MIN     0.70f   /* normalised preamble correlation to arm */
/* ... and its 32 samples must have like magnitudes, as the alternating outer
 * symbols of a preamble do (squared coefficient of variation, as for the
 * late entry below). The correlation alone armed the hunt about 1.5 times a
 * second in discriminator noise, and an armed hunt then locks on a chance
 * sync word: 340 false locks a minute, measured off air on 2026-11-10. */
#define TERN_DEMOD_PRE_SPREAD  0.15f
#define TERN_DEMOD_ARM_MS      150     /* hunting stays armed this long after the preamble */
#define TERN_DEMOD_ACQ_ERRS   1        /* sync bit errors allowed to lock when armed */
#define TERN_DEMOD_ACQ_LEVEL  0.5f     /* sync amplitude needed, relative to the preamble level */
#define TERN_DEMOD_LATE_NC    0.75f    /* late entry (no preamble seen): sync correlation needed, 0 errors */
/* Late entry: the 16 sync symbols are all outer symbols, so their magnitudes
 * around the mean must be alike. Squared coefficient of variation allowed:
 * 0.15 passes a signal down to about 0 dB C/N (0.09 there) and rejects
 * discriminator noise, whose magnitudes are spread widely (about 0.4). A
 * sync word alone matches noise several times a second. */
#define TERN_DEMOD_LATE_SPREAD 0.15f
#define TERN_DEMOD_TRACK_ERRS 2        /* ... to keep tracking */
#define TERN_DEMOD_NOISE_MAX 1.8f      /* noise_var above this: the frame is noise, not delivered */
/* The same for a frame of eight levels, whose noise_var counts in units of
 * that alphabet: a sample far outside the alphabet counts up to four times
 * as much there, the limit is 2.2 times that of four levels. Like that
 * one it catches what is far from any alphabet, not band-limited noise
 * (tools/design/noise_max8.py). */
#define TERN_DEMOD_NOISE_MAX8 4.0f
#define TERN_DEMOD_SOFT_SCALE8 8.0f    /* soft bit per unit of squared distance, eight levels */
#define TERN_DEMOD_FIT_PASSES 2        /* eight levels: DC and level fitted through the decisions */
/* Sampling instant between the samples (SPEC §3.2): searched per frame on a
 * grid of 1/TIME_GRID sample over +-TIME_STEPS grid points around the sync
 * position, then followed with TIME_GAIN per frame. */
#define TERN_DEMOD_TIME_GRID  8
#define TERN_DEMOD_TIME_STEPS 8
#define TERN_DEMOD_TIME_GAIN  0.5f

/* ---- M17 beside Tern, SPEC §6.1 ----
 * An M17 frame has 8 sync symbols and 184 payload symbols in the 192 symbols
 * of a narrow frame. Sync words as sign patterns, first symbol in bit 7,
 * bit 1 = symbol +3 (LSF 0x55F7, STREAM 0xFF5D, EOT 0x555D on the air). */
#define TERN_M17_SYNC_SYMBOLS    8
#define TERN_M17_PAYLOAD_SYMBOLS (TERN_SYMBOLS_NARROW - TERN_M17_SYNC_SYMBOLS)   /* 184 */
#define TERN_M17_BITS            (2 * TERN_M17_PAYLOAD_SYMBOLS)                  /* 368 */
#define TERN_M17_SYNC_LSF        0xF2
#define TERN_M17_SYNC_STREAM     0x0D
#define TERN_M17_SYNC_EOT        0xFD
#define TERN_DEMOD_M17_TRACK_ERRS 1    /* sync symbol errors allowed to keep tracking */
#define TERN_DEMOD_M17_SPREAD  0.15f   /* as TERN_DEMOD_LATE_SPREAD, for the 8 symbols of an M17 word */

struct tern_demod_frame {
    enum tern_frame_type type;
    int confirmed;                     /* 0: first frame after a fresh lock (may be a false lock) */
    uint32_t pos;                      /* sample index of the first payload symbol */
    int polarity;                      /* +1 normal, -1 inverted */
    float level;                       /* samples per symbol unit (of the four-level alphabet, also
                                        * for a frame of eight levels) */
    float dc;                          /* carrier offset in input units */
    float noise_var;                   /* mean squared distance to the nearest symbol, in symbol units
                                        * of the frame's alphabet */
    int sync_errors;                   /* bit errors in the sync word (hard); 16 = sync missed, type guessed */
    size_t nsym;                       /* 176 or 368; M17: 184, its end marker 0 */
    size_t nsoft;                      /* soft bits: 2 * nsym, 3 * nsym for a frame of eight levels */
    int8_t symbols[TERN_PAYLOAD_SYMBOLS_WIDE];   /* -3 ... +3, eight levels: -7 ... +7 */
    int8_t soft[TERN_CODED_BITS_MAX];  /* positive = 1 */
};

typedef void (*tern_demod_cb)(void *user, const struct tern_demod_frame *f);

struct tern_demod {
    enum tern_width w;
    int sps, ntaps, frame_samples, payload_syms;
    float taps[TERN_RRC_TAPS_MAX];
    float raw[2 * TERN_RRC_TAPS_MAX];  /* the last ntaps inputs, twice: no wrap inside the filter */
    int raw_pos;
    int hunt_step;                     /* hunt on every hunt_step-th sample */
    float dev8;                        /* Hz per unit of the eight-level alphabet */
    float x[TERN_DEMOD_HIST];          /* matched filter output */
    uint32_t written;
    /* lock state */
    int locked;
    uint32_t sync_pos;                 /* sample of the last sync symbol centre */
    int polarity;
    float level, dc;
    float frac;                        /* sampling instant, samples after sync_pos (a fraction) */
    int lost;
    int confirmed;                     /* syncs tracked since the lock */
    int pending_type;
    int pending_errors;
    int last_type;                     /* type of the last delivered frame, for coasting */
    /* candidate while hunting */
    float best_c;
    uint32_t best_pos;
    int best_type, best_pol, best_age;
    uint32_t best_first;               /* sample of the first candidate of this peak */
    uint32_t armed_until;              /* preamble seen: hunt with relaxed rules until here */
    float pre_level;                   /* samples per symbol unit measured on the preamble */
    uint32_t preambles;                /* counter */
    /* M17 beside Tern */
    int m17_on, m17_pol;               /* hunt M17 too; its polarity (+1 or -1) */
    int m17;                           /* locked on an M17 transmission */
    float m_level, m_dc;               /* M17 candidate while hunting */
    uint32_t m_pos, m_first;
    int m_type;
    /* counters */
    uint32_t frames, missed, locks;
    struct tern_demod_frame frame;     /* the frame being delivered (off the stack) */
};
/** w: TERN_NARROW or TERN_WIDE. Each delivers the frames of the eight-level
 *  format of its width as well: it knows them by their sync word. */
void tern_demod_init(struct tern_demod *d, enum tern_width w);
/** Another deviation for the eight-level alphabet, as tern_mod_dev8(), in
 *  the demodulator's width. Call after the init. */
void tern_demod_dev8(struct tern_demod *d, float hz);
/** Push discriminator samples; frames are delivered through cb. */
void tern_demod_process(struct tern_demod *d, const float *in, size_t n,
                        tern_demod_cb cb, void *user);
/** Hunt M17 transmissions as well (narrow only, SPEC §6.1) and deliver their
 *  frames with the types TERN_FT_M17_*: `soft` then holds the 368 bits of the
 *  frame as M17 sent them, still interleaved and randomised. The LSF and
 *  STREAM words are each other's inverse, so a word alone does not tell the
 *  polarity: say whether the discriminator inverts (-1) or not (+1). The
 *  demodulator corrects itself on the first transmission it hears from its
 *  preamble on, since the word behind a preamble is always the LSF word;
 *  d->m17_pol then holds what it found. Where a Tern sync word fits, the
 *  frame is a Tern frame. Call after the init. */
void tern_demod_m17(struct tern_demod *d, int on, int polarity);
/** Hunt for sync words on every `step`-th sample only (1, the default, or
 *  2). The hunt is most of the work of an idle receiver: every sample is a
 *  candidate for the end of a sync word of every frame type. With 2 the
 *  narrow width hunts on the grid the wide width always has (five positions
 *  a symbol) and the tracking takes the timing from there, as it does for
 *  the wide width; the matched filter and a locked receiver are unchanged.
 *  For the wide width the step stays 1. Call after the init.
 *  tools/results/hunt_step.md has the cost in sensitivity. */
void tern_demod_hunt_step(struct tern_demod *d, int step);
/** Drop the lock and hunt again (the link layer calls this when the first
 *  frame after a lock fails its CRC, SPEC §3.2). */
void tern_demod_unlock(struct tern_demod *d);
/** Design the RRC taps for a width (shared by mod and demod, tools). */
int tern_rrc_taps(enum tern_width w, float *taps);

#ifdef __cplusplus
}
#endif
#endif
