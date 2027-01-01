/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

/* Tern channel simulator (SPEC.md Annex B, §7.3 calibration).
 *
 * Builds transmissions of one voice profile (preamble, two heads, optional
 * switch frame, voice frames, end), modulates them, passes the signal
 * through an FM channel model and counts errors at the receiver:
 *
 *   4FSK (Hz) -> complex baseband -> IF low-pass (channel width) + AWGN at
 *   the given C/N in that bandwidth -> limiter/discriminator -> audio
 *   low-pass (4.5 / 9 kHz like the BK4819) -> carrier offset, clock error ->
 *   demodulator -> frame decoder.
 *
 * Usage: tern_sim --profile P --cn dB [--tx N] [--frames F] [--offset Hz]
 *        [--ppm P] [--delay D] [--invert] [--seed S] [--header] [--info N]
 * --delay D: the receiver's sampling instants lie D samples (of 48 kHz, may
 * be a fraction) off the transmitter's; D < 0 draws a new uniform value in
 * 0..1 for every transmission, as between two radios with free clocks.
 *        [--fade Hz] [--rx N] [--txant N] [--rot Hz] [--depth N]
 * --fade Hz: Rayleigh fading with this maximum Doppler shift (speed /
 * wavelength: walking on 70 cm 2 Hz, 50 km/h on 70 cm 20 Hz, 100 km/h 40 Hz;
 * a third of that on 2 m). C/N is then the mean over the fading. Each
 * antenna pair fades on its own.
 * --rx 2: two receive branches, weighted with their amplitude and added in
 * phase before the discriminator (the phase between them is taken from
 * their product over 2 ms).
 * --txant 2 --rot Hz: two transmit antennas with half the power each, the
 * second with a phase turning at Hz against the first.
 * --depth N: the coded bits of a voice frame are spread over N frames (bit i
 * of frame f travels in frame f + i mod N; here around the end of the
 * transmission back to its start, where a radio sends three frames more).
 * Without the option: as SPEC §4 step 5 says for the profile. Frames are
 * then counted by their place in time. --depth 0: counted in the order of
 * arrival, as before 0.4.
 * --info N: voice frames of N information bits (side channel + codec +
 * checksum, without the tail) instead of the profile's size, to try frame
 * layouts that are not in the spec yet; the profile still gives the width.
 * --copies K: every transmission goes out K times with the same content,
 * each time through a channel of its own, as a text does that is sent twice
 * or a message that is repeated. A frame then counts as received when one
 * of the copies decodes ("frames_ok"). A second count ("frames_comb") is a
 * receiver that, where no copy decodes, adds the soft bits of all copies and
 * tries again: each frame weighted with the inverse of its noise variance,
 * because a copy from a fade is confident and wrong. Needs frames counted by
 * their place in time (not --depth 0).
 * --dev8 Hz: the eight-level alphabet (profile 3) with this deviation for
 * its symbol +1 instead of TERN_DEV_UNIT_NARROW8; sender and receiver.
 * --dev8tx Hz: the same for the sender alone, as a transmitter does whose
 * eight-level deviation is off against its four-level one.
 * --clip Hz: the transmitter cuts the deviation off at this value, as a
 * modulator does that is driven to full scale.
 * --obw: print the bandwidth that holds 99 % of the power of the voice
 * frames (ideal transmitter, before the channel) to stderr.
 * Prints one CSV line: profile,width,cn_dB,heads,heads_ok,frames,frames_ok,
 * info_bits,bit_errors,FER,BER,noise_var,quality,
 * tx,tx_ok,tx_comb,head_any,head_comb,msg_ok,msg_comb,frames_comb
 * The columns from tx on look at whole transmissions, as a text needs them:
 * tx_ok: every frame received; head_any: one of the head and end frames
 * (of all copies) decoded; head_comb: that, or their soft bits added decode;
 * msg_ok: tx_ok and head_any, what a receiver of today makes of it;
 * msg_comb: tx_comb and head_comb, what one that adds the copies makes.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tern/conv.h"
#include "tern/frame.h"
#include "tern/modem.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#define FS 48000.0
#define MAXS 2000000

static uint64_t rs = 0x9E3779B97F4A7C15ULL;
static double urand(void)
{
    rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17;
    return (double)(rs >> 11) / 9007199254740992.0;
}
static double grand(void)
{
    double u1 = urand(), u2 = urand();
    if (u1 < 1e-300) u1 = 1e-300;
    return sqrt(-2.0 * log(u1)) * cos(2 * M_PI * u2);
}

/* Rayleigh fading after Jakes as a sum of sinusoids: FADE_PATHS waves from
 * random directions with random phases, mean power 1. Evaluated once per
 * millisecond; the caller interpolates. */
#define FADE_PATHS 16
struct fader { double w[FADE_PATHS], ph[FADE_PATHS]; };
static void fader_init(struct fader *f, double doppler)
{
    const double theta = 2 * M_PI * urand();
    for (int k = 0; k < FADE_PATHS; k++) {
        const double alpha = (2 * M_PI * k + theta) / FADE_PATHS;
        f->w[k] = 2 * M_PI * doppler * cos(alpha);
        f->ph[k] = 2 * M_PI * urand();
    }
}
static void fader_at(const struct fader *f, double t, double *re, double *im)
{
    double a = 0, b = 0;
    for (int k = 0; k < FADE_PATHS; k++) {
        a += cos(f->w[k] * t + f->ph[k]);
        b += sin(f->w[k] * t + f->ph[k]);
    }
    *re = a / sqrt((double)FADE_PATHS);
    *im = b / sqrt((double)FADE_PATHS);
}

/* windowed-sinc low-pass, cutoff fc Hz, ntaps odd */
static void lowpass(float *taps, int ntaps, double fc)
{
    double sum = 0;
    for (int i = 0; i < ntaps; i++) {
        double t = i - (ntaps - 1) / 2.0;
        double h = (fabs(t) < 1e-9) ? 2 * fc / FS : sin(2 * M_PI * fc * t / FS) / (M_PI * t);
        double w = 0.42 - 0.5 * cos(2 * M_PI * i / (ntaps - 1)) + 0.08 * cos(4 * M_PI * i / (ntaps - 1));
        taps[i] = (float)(h * w);
        sum += taps[i];
    }
    for (int i = 0; i < ntaps; i++) taps[i] = (float)(taps[i] / sum);
}

struct stats {
    struct tern_demod *dn, *dw;
    enum tern_width w; size_t ninfo;
    int heads, heads_ok, frames, frames_ok;
    long bits, bit_errors;
    double nv_sum, q_sum; int nv_n;
    /* reference payloads of the current transmission */
    uint8_t head_info[TERN_HEAD_BITS];
    uint8_t voice_info[64][TERN_CONV_MAX_INFO];
    int voice_count, voice_seen;
    int open;     /* a head of the current transmission decoded */
    int junk;     /* frames delivered outside a transmission */
    int which; /* 0 narrow demod, 1 wide demod */
    /* frames by their place in time, for --depth: soft bits as received */
    int depth;
    enum tern_frame_type voice_type;
    double pos_base, voice_start, step, frame_samples;
    int8_t rsoft[64][TERN_CODED_BITS_MAX];
    uint8_t rgot[64];
    /* --copies: frames right in one of the copies, and the soft bits of all copies added */
    uint8_t any_ok[64];
    float acc[64][TERN_CODED_BITS_MAX], accw[64][TERN_CODED_BITS_MAX];
    float rnv[64];             /* noise variance of the frame at each place */
    /* the head and end frames of a transmission (all copies) as received, narrow only */
    int8_t hsoft[48][TERN_CODED_BITS_NARROW];
    float hnv[48];
    int hcount;
    int frames_comb, tx, tx_ok, tx_comb, head_any, head_comb, msg_ok, msg_comb;
};

static int debug_frames;

/* Bandwidth around the carrier that holds 99 % of the power of the FM
 * signal with the deviation hz[0..n-1] (48 kHz): averaged periodograms of
 * 2048 samples under a Hann window. */
static double obw99(const float *hz, size_t n)
{
#define N 2048
    static double psd[N], cs[N], sn[N], wre[N], wim[N];
    for (int k = 0; k < N; k++) { cs[k] = cos(2 * M_PI * k / N); sn[k] = sin(2 * M_PI * k / N); psd[k] = 0; }
    double phase = 0.0;
    size_t i = 0;
    int segs = 0;
    while (i + N <= n) {
        for (int k = 0; k < N; k++) {
            phase += 2 * M_PI * (double)hz[i + (size_t)k] / FS;
            const double win = 0.5 - 0.5 * cos(2 * M_PI * k / (N - 1));
            wre[k] = win * cos(phase); wim[k] = win * sin(phase);
        }
        for (int f = 0; f < N; f++) {
            double re = 0, im = 0;
            for (int k = 0; k < N; k++) {
                const int idx = (int)(((long)f * k) % N);
                re += wre[k] * cs[idx] + wim[k] * sn[idx];
                im += wim[k] * cs[idx] - wre[k] * sn[idx];
            }
            psd[f] += re * re + im * im;
        }
        i += N / 2;
        segs++;
    }
    if (segs == 0) return 0.0;
    double total = 0;
    for (int f = 0; f < N; f++) total += psd[f];
    /* grow the band symmetrically around the carrier until it holds 99 % */
    double in = psd[0];
    int h = 0;
    while (in < 0.99 * total && h < N / 2 - 1) {
        h++;
        in += psd[h] + psd[N - h];
    }
    return (2 * h + 1) * FS / N;
#undef N
}
static void on_frame(void *user, const struct tern_demod_frame *f)
{
    struct stats *s = user;
    uint8_t out[TERN_CONV_MAX_INFO];
    if (debug_frames)
        fprintf(stderr, "    frame type %d pos %u conf %d level %.0f dc %.0f nv %.3f syncerr %d pol %d\n",
                f->type, f->pos, f->confirmed, (double)f->level, (double)f->dc, (double)f->noise_var,
                f->sync_errors, f->polarity);
    if (f->type == TERN_FT_HEAD && s->which == 0) {
        struct tern_head h;
        tern_frame_decode(TERN_NARROW, f->soft, TERN_HEAD_BITS, out);
        s->open = 1;   /* a head frame (good or bad) opens the transmission */
        if (memcmp(out, s->head_info, TERN_HEAD_BITS) == 0) s->heads_ok++;
        else if (!tern_head_unpack(out, &h)) s->junk++;
        if (s->hcount < 48) { s->hnv[s->hcount] = f->noise_var; memcpy(s->hsoft[s->hcount++], f->soft, TERN_CODED_BITS_NARROW); }
    } else if (f->type == TERN_FT_END && s->which == 0 && !tern_width_wide(s->w)) {
        /* the end frame repeats the head */
        if (s->hcount < 48) { s->hnv[s->hcount] = f->noise_var; memcpy(s->hsoft[s->hcount++], f->soft, TERN_CODED_BITS_NARROW); }
    } else if (!f->confirmed && s->which == 0 && tern_frame_type_profile(f->type) < 0) {
        /* a fresh lock on a non-head frame with a bad CRC: noise */
        uint8_t blk, pl[TERN_DATA_PAYLOAD];
        if (f->type == TERN_FT_DATA) {
            tern_frame_decode(TERN_NARROW, f->soft, TERN_DATA_BITS, out);
            if (!tern_data_unpack(TERN_DATA_FORMAT_DATA, out, &blk, pl)) tern_demod_unlock(s->dn);
        }
    } else if (f->type == s->voice_type && s->which == (tern_width_wide(s->w)) && s->depth > 0) {
        /* keep the soft bits at the frame's place; decoded after the transmission */
        const double rel = (((double)f->pos - s->pos_base) * s->step + 64.0 - s->voice_start) / s->frame_samples;
        const int k = (int)floor(rel);
        if (debug_frames) fprintf(stderr, "      voice at %.3f frames\n", rel);
        if (k >= 0 && k < s->voice_count && !s->rgot[k]) {
            memcpy(s->rsoft[k], f->soft, f->nsoft);
            s->rgot[k] = 1;
            s->rnv[k] = f->noise_var;
            s->nv_sum += f->noise_var; s->nv_n++;
        }
    } else if (f->type == s->voice_type && s->which == (tern_width_wide(s->w))) {
        if (!s->open && f->confirmed < 1) { s->junk++; return; }
        s->open = 1;
        if (s->voice_seen >= s->voice_count) return;
        int q = tern_frame_decode(s->w, f->soft, s->ninfo, out);
        /* match against the expected frame, or the one after it if a frame
         * was lost (keeps the count aligned) */
        int errs = 0, errs2 = (int)s->ninfo;
        for (size_t i = 0; i < s->ninfo; i++) errs += out[i] != s->voice_info[s->voice_seen][i];
        if (s->voice_seen + 1 < s->voice_count) {
            errs2 = 0;
            for (size_t i = 0; i < s->ninfo; i++) errs2 += out[i] != s->voice_info[s->voice_seen + 1][i];
        }
        if (errs2 < errs && errs > (int)s->ninfo / 4) { s->voice_seen++; errs = errs2; }
        s->voice_seen++;
        if (debug_frames) fprintf(stderr, "      voice errs %d q %d\n", errs, q);
        s->bit_errors += errs;
        if (errs == 0) s->frames_ok++;
        s->nv_sum += f->noise_var; s->q_sum += q; s->nv_n++;
    }
}

int main(int argc, char **argv)
{
    int profile = TERN_PROFILE_HDN, ntx = 20, nframes = 10, invert = 0, header = 0, verbose = 0;
    int hunt = 1;       /* --hunt 2: the narrow receiver hunts on every second sample */
    int info_override = 0;   /* experiment: information bits of a voice frame, instead of the profile's */
    double cn = 10.0, offset = 0.0, ppm = 0.0, delay = 0.0, fade = 0.0, rot = 0.0;
    double dev8 = 0.0, dev8tx = 0.0, clip = 0.0;
    int obw = 0;
    int nrx = 1, ntxant = 1, depth = -1, copies = 1;
    unsigned seed = 1;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--profile")) profile = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--cn")) cn = atof(argv[++i]);
        else if (!strcmp(argv[i], "--tx")) ntx = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--frames")) nframes = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--offset")) offset = atof(argv[++i]);
        else if (!strcmp(argv[i], "--ppm")) ppm = atof(argv[++i]);
        else if (!strcmp(argv[i], "--delay")) delay = atof(argv[++i]);
        else if (!strcmp(argv[i], "--fade")) fade = atof(argv[++i]);
        else if (!strcmp(argv[i], "--rx")) nrx = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--txant")) ntxant = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--rot")) rot = atof(argv[++i]);
        else if (!strcmp(argv[i], "--depth")) depth = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--invert")) invert = 1;
        else if (!strcmp(argv[i], "--hunt")) hunt = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--seed")) seed = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--header")) header = 1;
        else if (!strcmp(argv[i], "--verbose")) verbose = 1;
        else if (!strcmp(argv[i], "--debug")) debug_frames = 1;
        else if (!strcmp(argv[i], "--info")) info_override = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--copies")) copies = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--dev8")) dev8 = atof(argv[++i]);
        else if (!strcmp(argv[i], "--dev8tx")) dev8tx = atof(argv[++i]);
        else if (!strcmp(argv[i], "--clip")) clip = atof(argv[++i]);
        else if (!strcmp(argv[i], "--obw")) obw = 1;
        else { fprintf(stderr, "unknown option %s\n", argv[i]); return 2; }
    }
    if (nframes > 64) nframes = 64;
    if (tern_profile_codec_bits((unsigned)profile) == 0) {
        fprintf(stderr, "profile %d does not exist (0 Range, 1 Voice, 2 HD narrow, 3 Q12, 4 HD, 5 Q25, 6 P12)\n", profile);
        return 2;
    }
    /* without --depth: as the profile is specified (SPEC §4 step 5) */
    if (depth < 0) depth = (int)tern_profile_spread((unsigned)profile);
    if (nrx < 1 || nrx > 2 || ntxant < 1 || ntxant > 2 || depth > nframes) {
        fprintf(stderr, "--rx and --txant take 1 or 2, --depth 0 to the number of frames\n");
        return 2;
    }
    if (copies < 1 || copies > 8 || (copies > 1 && depth == 0)) {
        fprintf(stderr, "--copies takes 1 to 8 and not --depth 0\n");
        return 2;
    }
    rs ^= (uint64_t)seed * 0x100000001B3ULL;
    enum tern_width w = tern_profile_width((unsigned)profile);
    size_t ninfo = tern_profile_voice_bits((unsigned)profile);
    if (info_override > 0) ninfo = (size_t)info_override;
    double bw = tern_width_wide(w) ? 25000.0 : 12500.0;
    double audio_fc = tern_width_wide(w) ? 9000.0 : 4500.0;

    static float tx[MAXS], disc[MAXS], out[MAXS];
    static float iq_i[2][MAXS], iq_q[2][MAXS];
    float iftaps[129], autaps[65];
    lowpass(iftaps, 129, bw / 2.0);
    lowpass(autaps, 65, audio_fc);

    static struct stats st;
    st.w = w; st.ninfo = ninfo; st.depth = depth;
    st.voice_type = tern_profile_frame_type((unsigned)profile);
    st.frame_samples = FS * 0.04;
    const size_t ncoded = tern_coded_bits(w);
    /* head and END frames of an eight-level transmission have four levels */
    const enum tern_width wend = tern_width_wide(w) ? TERN_WIDE : TERN_NARROW;
    static uint8_t vchan[64][TERN_CODED_BITS_MAX];
    struct tern_demod dn, dw;
    tern_demod_init(&dn, TERN_NARROW);
    tern_demod_hunt_step(&dn, hunt);
    if (dev8 > 0.0 && w == TERN_NARROW8) tern_demod_dev8(&dn, (float)dev8);
    tern_demod_init(&dw, TERN_WIDE);
    st.dn = &dn; st.dw = &dw;
    struct tern_mod mn, mw;

    for (int t = 0; t < ntx; t++) {
      memset(st.any_ok, 0, sizeof(st.any_ok));
      memset(st.acc, 0, sizeof(st.acc));
      memset(st.accw, 0, sizeof(st.accw));
      st.hcount = 0;
      for (int copy = 0; copy < copies; copy++) {
        tern_mod_init(&mn, w == TERN_NARROW8 ? TERN_NARROW8 : TERN_NARROW);
        tern_mod_init(&mw, w == TERN_WIDE8 ? TERN_WIDE8 : TERN_WIDE);
        if (dev8 > 0.0) tern_mod_dev8(w == TERN_WIDE8 ? &mw : &mn, (float)dev8);
        if (dev8tx > 0.0) tern_mod_dev8(w == TERN_WIDE8 ? &mw : &mn, (float)dev8tx);
        size_t n = 0;
        /* gap of silence (carrier off): 50 ms, marked as NaN for the channel */
        size_t gap = (size_t)(FS * 0.05);
        for (size_t i = 0; i < gap; i++) tx[n++] = NAN;
        n += tern_mod_preamble(&mn, TERN_PREAMBLE_SYMBOLS, tx + n);
        struct tern_head h = { 0 };
        h.src = tern_call_encode("DO1XX"); h.dst = TERN_ADDR_ALL; h.version = TERN_SPEC_VERSION;
        h.kind = TERN_KIND_VOICE; h.profile = (uint8_t)profile; h.number = (uint8_t)t;
        h.quality = TERN_QUALITY_UNKNOWN;
        if (copy == 0) tern_head_pack(&h, st.head_info);
        uint8_t chan[TERN_CODED_BITS_MAX]; int8_t sym[TERN_SYMBOLS_WIDE];
        for (int k = 0; k < 2; k++) {
            tern_frame_encode(TERN_NARROW, st.head_info, TERN_HEAD_BITS, chan);
            tern_frame_symbols(TERN_NARROW, TERN_FT_HEAD, chan, sym);
            n += tern_mod_symbols(&mn, sym, TERN_SYMBOLS_NARROW, tx + n);
        }
        st.heads += 2;
        struct tern_mod *mp = &mn;
        size_t switch_at = 0;
        if (tern_width_wide(w)) {
            n += tern_mod_flush(&mn, tx + n);
            switch_at = n;      /* the receiver widens its filter here (after the heads) */
            n += tern_mod_preamble(&mw, TERN_SWITCH_SYMBOLS, tx + n);
            mp = &mw;
        }
        st.voice_count = nframes; st.voice_seen = 0; st.open = 0;
        st.voice_start = (double)n;
        memset(st.rgot, 0, sizeof(st.rgot));
        for (int k = 0; k < nframes && copy == 0; k++) {
            for (size_t i = 0; i < ninfo; i++) st.voice_info[k][i] = urand() < 0.5;
            tern_frame_encode(w, st.voice_info[k], ninfo, vchan[k]);
        }
        for (int k = 0; k < nframes; k++) {
            if (depth > 1) {
                /* bit i of frame f travels in frame f + i mod depth */
                for (size_t i = 0; i < ncoded; i++)
                    chan[i] = vchan[(k - (int)(i % (size_t)depth) + nframes) % nframes][i];
            } else {
                memcpy(chan, vchan[k], ncoded);
            }
            tern_frame_symbols(w, st.voice_type, chan, sym);
            if (tern_width_eight(w))
                n += tern_mod_symbols8(mp, sym, tern_width_wide(w) ? TERN_SYMBOLS_WIDE : TERN_SYMBOLS_NARROW, tx + n);
            else
                n += tern_mod_symbols(mp, sym, tern_width_wide(w) ? TERN_SYMBOLS_WIDE : TERN_SYMBOLS_NARROW, tx + n);
        }
        if (obw && t == 0 && copy == 0)
            fprintf(stderr, "occupied bandwidth (99 %%) of the voice frames: %.0f Hz\n",
                    obw99(tx + (size_t)st.voice_start, n - (size_t)st.voice_start));
        tern_frame_encode(wend, st.head_info, TERN_HEAD_BITS, chan);
        tern_frame_symbols(wend, TERN_FT_END, chan, sym);
        n += tern_mod_symbols(mp, sym, tern_width_wide(w) ? TERN_SYMBOLS_WIDE : TERN_SYMBOLS_NARROW, tx + n);
        n += tern_mod_flush(mp, tx + n);
        if (clip > 0.0)
            for (size_t i = 0; i < n; i++)
                if (!isnan(tx[i])) tx[i] = tx[i] > (float)clip ? (float)clip : tx[i] < -(float)clip ? -(float)clip : tx[i];
        for (size_t i = 0; i < gap; i++) tx[n++] = NAN;
        if (copy == 0) st.frames += nframes;

        /* channel: complex baseband with carrier offset, fading per antenna
         * pair, noise per receive branch */
        double phase = 0.0;
        double cn_lin = pow(10.0, cn / 10.0);
        double sigma = sqrt(FS / bw / cn_lin / 2.0);   /* per component, mean carrier amplitude 1 */
        struct fader fd[2][2];
        for (int b = 0; b < 2; b++)
            for (int a = 0; a < 2; a++)
                fader_init(&fd[b][a], fade);
        const double ant = 1.0 / sqrt((double)ntxant);
        double h0r[2] = { 1, 1 }, h0i[2] = { 0, 0 }, h1r[2] = { 1, 1 }, h1i[2] = { 0, 0 };
        for (size_t i = 0; i < n; i++) {
            double f = isnan(tx[i]) ? 0.0 : tx[i] + offset;
            phase += 2 * M_PI * f / FS;
            if (phase > M_PI) phase -= 2 * M_PI; else if (phase < -M_PI) phase += 2 * M_PI;
            double a = isnan(tx[i]) ? 0.0 : 1.0;
            const double sr = a * cos(phase), si = a * sin(phase);
            if (fade > 0.0 || ntxant > 1) {
                if (i % 48 == 0) {
                    /* channel now and one millisecond on, interpolated between */
                    for (int b = 0; b < nrx; b++) {
                        for (int e = 0; e < 2; e++) {
                            const double ts = ((double)i + 48.0 * e) / FS;
                            double hr = 1.0, hi = 0.0;
                            if (fade > 0.0) fader_at(&fd[b][0], ts, &hr, &hi);
                            if (ntxant > 1) {
                                double gr = 1.0, gi = 0.0;
                                if (fade > 0.0) fader_at(&fd[b][1], ts, &gr, &gi);
                                const double cr = cos(2 * M_PI * rot * ts), ci = sin(2 * M_PI * rot * ts);
                                hr = (hr + gr * cr - gi * ci) * ant;
                                hi = (hi + gr * ci + gi * cr) * ant;
                            }
                            if (e == 0) { h0r[b] = hr; h0i[b] = hi; } else { h1r[b] = hr; h1i[b] = hi; }
                        }
                    }
                }
                const double u = (double)(i % 48) / 48.0;
                for (int b = 0; b < nrx; b++) {
                    const double hr = h0r[b] + u * (h1r[b] - h0r[b]), hi = h0i[b] + u * (h1i[b] - h0i[b]);
                    iq_i[b][i] = (float)(sr * hr - si * hi + sigma * grand());
                    iq_q[b][i] = (float)(sr * hi + si * hr + sigma * grand());
                }
            } else {
                for (int b = 0; b < nrx; b++) {
                    iq_i[b][i] = (float)(sr + sigma * grand());
                    iq_q[b][i] = (float)(si + sigma * grand());
                }
            }
        }
        /* IF filter per branch */
        static float bi[2][MAXS], bq[2][MAXS];
        static float fi[MAXS], fq[MAXS];
        for (int b = 0; b < nrx; b++) {
            for (size_t i = 0; i < n; i++) {
                double ai = 0, aq = 0;
                for (int k = 0; k < 129; k++) {
                    if (i >= (size_t)k) { ai += iftaps[k] * iq_i[b][i - (size_t)k]; aq += iftaps[k] * iq_q[b][i - (size_t)k]; }
                }
                bi[b][i] = (float)ai; bq[b][i] = (float)aq;
            }
        }
        if (nrx == 1) {
            memcpy(fi, bi[0], n * sizeof(float));
            memcpy(fq, bq[0], n * sizeof(float));
        } else {
            /* Two branches: power of each and their product over the last
             * 2 ms give the weights and the phase between them */
            enum { W = 96 };
            double p0 = 0, p1 = 0, xr = 0, xi = 0;
            for (size_t i = 0; i < n; i++) {
                const double ar = bi[0][i], ai = bq[0][i], br = bi[1][i], bim = bq[1][i];
                p0 += ar * ar + ai * ai; p1 += br * br + bim * bim;
                xr += ar * br + ai * bim; xi += ai * br - ar * bim;       /* a * conj(b) */
                if (i >= W) {
                    const double cr = bi[0][i - W], ci = bq[0][i - W], dr = bi[1][i - W], di = bq[1][i - W];
                    p0 -= cr * cr + ci * ci; p1 -= dr * dr + di * di;
                    xr -= cr * dr + ci * di; xi -= ci * dr - cr * di;
                }
                const double xm = sqrt(xr * xr + xi * xi);
                const double w0 = sqrt(p0 > 0 ? p0 : 0), w1 = sqrt(p1 > 0 ? p1 : 0);
                const double ur = xm > 1e-12 ? xr / xm : 1.0, ui = xm > 1e-12 ? xi / xm : 0.0;
                /* b turned into the phase of a */
                fi[i] = (float)(w0 * ar + w1 * (br * ur - bim * ui));
                fq[i] = (float)(w0 * ai + w1 * (br * ui + bim * ur));
            }
        }
        /* limiter-discriminator */
        disc[0] = 0;
        for (size_t i = 1; i < n; i++) {
            double re = fi[i] * fi[i - 1] + fq[i] * fq[i - 1];
            double im = fq[i] * fi[i - 1] - fi[i] * fq[i - 1];
            disc[i] = (float)(atan2(im, re) * FS / (2 * M_PI));
        }
        /* audio low-pass, clock error by linear interpolation, polarity */
        size_t no = 0;
        double step = 1.0 + ppm * 1e-6, pos = 64.0 + (delay < 0.0 ? urand() : delay);
        while (pos + 1 < (double)n) {
            size_t i0 = (size_t)pos; double fr = pos - (double)i0;
            double a0 = 0, a1 = 0;
            for (int k = 0; k < 65; k++) { a0 += autaps[k] * disc[i0 - (size_t)k]; a1 += autaps[k] * disc[i0 + 1 - (size_t)k]; }
            double v = (1 - fr) * a0 + fr * a1;
            out[no++] = (float)(invert ? -v : v);
            pos += step;
        }
        st.step = step;
        st.pos_base = (double)dn.written;
        st.which = 0; tern_demod_process(&dn, out, no, on_frame, &st);
        if (tern_width_wide(w)) {
            /* like the receiver: the wide demodulator sees the signal from the
             * switch frame on; it is reset for every transmission */
            size_t from = (size_t)((double)switch_at / step);
            if (from > no) from = no;
            tern_demod_init(&dw, TERN_WIDE);
            if (dev8 > 0.0 && w == TERN_WIDE8) tern_demod_dev8(&dw, (float)dev8);
            st.pos_base = -(double)from;
            st.which = 1; tern_demod_process(&dw, out + from, no - from, on_frame, &st);
        }
        if (depth > 0) {
            /* gather every frame's bits from the frames they travelled in */
            for (int k = 0; k < nframes; k++) {
                int8_t soft[TERN_CODED_BITS_MAX];
                uint8_t dec[TERN_CONV_MAX_INFO];
                for (size_t i = 0; i < ncoded; i++) {
                    const int from_frame = depth > 1 ? (k + (int)(i % (size_t)depth)) % nframes : k;
                    soft[i] = st.rgot[from_frame] ? st.rsoft[from_frame][i] : 0;
                }
                const int q = tern_frame_decode(w, soft, ninfo, dec);
                int errs = 0;
                for (size_t i = 0; i < ninfo; i++) errs += dec[i] != st.voice_info[k][i];
                if (copy == 0) { st.bit_errors += errs; st.q_sum += q; }
                if (errs == 0) st.any_ok[k] = 1;
                for (size_t i = 0; i < ncoded; i++) {
                    /* every bit with the weight of the frame it travelled in */
                    const int from_frame = depth > 1 ? (k + (int)(i % (size_t)depth)) % nframes : k;
                    if (st.rgot[from_frame]) {
                        const float wgt = 1.0f / (st.rnv[from_frame] > 0.02f ? st.rnv[from_frame] : 0.02f);
                        st.acc[k][i] += wgt * (float)soft[i];
                        st.accw[k][i] += wgt;
                    }
                }
            }
            st.voice_seen = nframes;
        }
        if (verbose)
            fprintf(stderr, "tx %d: heads_ok %d voice_seen %d frames_ok %d junk %d | narrow locks %u frames %u missed %u locked %d\n",
                    t, st.heads_ok, st.voice_seen, st.frames_ok, st.junk, dn.locks, dn.frames, dn.missed, dn.locked);
        if (copy == 0) {
            st.bits += (long)ninfo * nframes;
            st.bit_errors += (long)ninfo * (nframes - st.voice_seen); /* missing frames count fully */
        }
      }
      if (depth > 0) {
        /* the transmission as a whole, as a text needs it */
        int all = 1, all_comb = 1, any = 0, comb = 0;
        float hsum[TERN_CODED_BITS_NARROW] = { 0 }, hw = 0;
        int8_t soft[TERN_CODED_BITS_MAX];
        uint8_t dec[TERN_CONV_MAX_INFO];
        for (int k = 0; k < nframes; k++) {
            int errs = 0;
            /* the weighted mean of the copies, in the scale of one copy */
            for (size_t i = 0; i < ncoded; i++) {
                const float v = st.accw[k][i] > 0 ? st.acc[k][i] / st.accw[k][i] * (float)copies : 0;
                soft[i] = (int8_t)(v > 127 ? 127 : v < -127 ? -127 : v);
            }
            tern_frame_decode(w, soft, ninfo, dec);
            for (size_t i = 0; i < ninfo; i++) errs += dec[i] != st.voice_info[k][i];
            st.frames_ok += st.any_ok[k];
            /* a copy that decodes is taken (its checksum tells); the sum is the second try */
            st.frames_comb += st.any_ok[k] || errs == 0;
            all &= st.any_ok[k];
            all_comb &= st.any_ok[k] || errs == 0;
        }
        for (int j = 0; j < st.hcount; j++) {
            const float wgt = 1.0f / (st.hnv[j] > 0.02f ? st.hnv[j] : 0.02f);
            tern_frame_decode(TERN_NARROW, st.hsoft[j], TERN_HEAD_BITS, dec);
            any |= memcmp(dec, st.head_info, TERN_HEAD_BITS) == 0;
            for (size_t i = 0; i < TERN_CODED_BITS_NARROW; i++) hsum[i] += wgt * (float)st.hsoft[j][i];
            hw += wgt;
        }
        comb = any;
        if (st.hcount > 1 && !any) {
            for (size_t i = 0; i < TERN_CODED_BITS_NARROW; i++) {
                const float v = hsum[i] / hw * (float)(st.hcount > 3 ? 3 : st.hcount);
                soft[i] = (int8_t)(v > 127 ? 127 : v < -127 ? -127 : v);
            }
            tern_frame_decode(TERN_NARROW, soft, TERN_HEAD_BITS, dec);
            comb = memcmp(dec, st.head_info, TERN_HEAD_BITS) == 0;
        }
        st.tx++;
        st.tx_ok += all; st.tx_comb += all_comb;
        st.head_any += any; st.head_comb += comb;
        st.msg_ok += all && any; st.msg_comb += all_comb && comb;
      }
    }
    if (header)
        printf("profile,width,cn_dB,heads,heads_ok,frames,frames_ok,info_bits,bit_errors,FER,BER,noise_var,quality,"
               "tx,tx_ok,tx_comb,head_any,head_comb,msg_ok,msg_comb,frames_comb\n");
    printf("%d,%d,%.1f,%d,%d,%d,%d,%ld,%ld,%.4f,%.5f,%.4f,%.0f,%d,%d,%d,%d,%d,%d,%d,%d\n", profile, (int)w, cn,
           st.heads, st.heads_ok, st.frames, st.frames_ok, st.bits, st.bit_errors,
           1.0 - (double)st.frames_ok / st.frames, (double)st.bit_errors / (double)st.bits,
           st.nv_n ? st.nv_sum / st.nv_n : 0.0, st.nv_n ? st.q_sum / st.nv_n : 0.0,
           st.tx, st.tx_ok, st.tx_comb, st.head_any, st.head_comb, st.msg_ok, st.msg_comb, st.frames_comb);
    return 0;
}
