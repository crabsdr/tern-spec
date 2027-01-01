/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

/* Two Tern stations and the channel between them, on one computer.
 *
 * Each station is the whole stack of lib/tern: service, link layer, modem.
 * Their signals pass the FM channel model of tern_sim (IF filter, noise at
 * the given C/N, limiter-discriminator, audio low-pass, optional Rayleigh
 * fading), half duplex: a station that transmits is deaf.
 *
 * Two uses of the data link (SPEC.md §9.5):
 *
 *   tern_link --send FILE [--back FILE]
 *       Station A sends FILE to station B (and B the other file to A at the
 *       same time), as fast as the computer runs. Prints what arrived, the
 *       time on the air and the bytes per second.
 *
 *   tern_link
 *       Opens a serial port (pseudo terminal) per station and runs in real
 *       time: what a program writes into one comes out of the other.
 *
 * Options: --cn dB (default 20)  --fade Hz  --format data|fast (default fast)
 *          --preamble ms (default 240, as packets from a C62; 80 for an SDR)
 *          --seed N  --speed X (real time mode, default 1)  --verbose
 */
#define _XOPEN_SOURCE 600
#define _DEFAULT_SOURCE
#define _DARWIN_C_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#include "tern/service.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#define FS 48000.0
#define TICK 1920               /* samples of one frame, 40 ms */
#define TICK_MS 40
#define IF_TAPS 129
#define AU_TAPS 65
#define QUEUE (64 * TICK)
#define BUF (1 << 20)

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

/* ---- the channel in one direction, sample by sample (as tern_sim) ---- */
#define FADE_PATHS 16
struct chan {
    double phase, sigma, fade, t;
    double fw[FADE_PATHS], fp[FADE_PATHS];
    double hr, hi;
    float bi[IF_TAPS], bq[IF_TAPS];
    int bp;
    double pi, pq;
    float au[AU_TAPS];
    int ap;
};
static float if_taps[IF_TAPS], au_taps[AU_TAPS];

static void chan_init(struct chan *c, double cn, double fade)
{
    memset(c, 0, sizeof(*c));
    c->sigma = sqrt(FS / 12500.0 / pow(10.0, cn / 10.0) / 2.0);
    c->fade = fade;
    c->hr = 1.0;
    const double theta = 2 * M_PI * urand();
    for (int k = 0; k < FADE_PATHS; k++) {
        c->fw[k] = 2 * M_PI * fade * cos((2 * M_PI * k + theta) / FADE_PATHS);
        c->fp[k] = 2 * M_PI * urand();
    }
}

/* tx: deviation in Hz, NAN while the carrier is off */
static void chan_run(struct chan *c, const float *tx, size_t n, float *out)
{
    for (size_t i = 0; i < n; i++) {
        const int on = !isnan(tx[i]);
        if (c->fade > 0.0 && ((size_t)(c->t * FS + 0.5) % 48) == 0) {
            double a = 0, b = 0;
            for (int k = 0; k < FADE_PATHS; k++) {
                a += cos(c->fw[k] * c->t + c->fp[k]);
                b += sin(c->fw[k] * c->t + c->fp[k]);
            }
            c->hr = a / sqrt((double)FADE_PATHS);
            c->hi = b / sqrt((double)FADE_PATHS);
        }
        c->t += 1.0 / FS;
        c->phase += 2 * M_PI * (on ? (double)tx[i] : 0.0) / FS;
        if (c->phase > M_PI) c->phase -= 2 * M_PI; else if (c->phase < -M_PI) c->phase += 2 * M_PI;
        const double sr = on ? cos(c->phase) : 0.0, si = on ? sin(c->phase) : 0.0;
        c->bi[c->bp] = (float)(sr * c->hr - si * c->hi + c->sigma * grand());
        c->bq[c->bp] = (float)(sr * c->hi + si * c->hr + c->sigma * grand());
        double fi = 0, fq = 0;
        int p = c->bp;
        for (int k = 0; k < IF_TAPS; k++) {
            fi += if_taps[k] * c->bi[p];
            fq += if_taps[k] * c->bq[p];
            p = p == 0 ? IF_TAPS - 1 : p - 1;
        }
        c->bp = c->bp + 1 == IF_TAPS ? 0 : c->bp + 1;
        const double re = fi * c->pi + fq * c->pq, im = fq * c->pi - fi * c->pq;
        c->pi = fi; c->pq = fq;
        c->au[c->ap] = (float)(atan2(im, re) * FS / (2 * M_PI));
        double v = 0;
        p = c->ap;
        for (int k = 0; k < AU_TAPS; k++) {
            v += au_taps[k] * c->au[p];
            p = p == 0 ? AU_TAPS - 1 : p - 1;
        }
        c->ap = c->ap + 1 == AU_TAPS ? 0 : c->ap + 1;
        out[i] = (float)v;
    }
}

/* ---- a station ---- */
struct station {
    const char *name;
    uint64_t call, peer;
    struct tern_svc svc;
    struct tern_tx tx;
    struct tern_mod mod;
    struct tern_demod demod;
    struct tern_rx rx;
    struct chan chan;               /* the channel towards this station */
    /* the transmission on the air */
    int sending;                    /* 1 frames still to make, 2 only the queue runs out */
    unsigned frame_index;
    float queue[QUEUE];
    size_t qn;
    /* bytes to send and bytes received */
    uint8_t *out;
    size_t out_len, out_pos, chunk;
    uint8_t *in;
    size_t in_len;
    int idle_ticks;
    int fd;                         /* pseudo terminal, -1 in file mode */
    /* counters */
    unsigned tx_count[16], frames_sent, delivered, failed, air_ticks;
    uint32_t now;
};

static int verbose;
static unsigned format = TERN_DATA_FORMAT_FAST;
static unsigned preamble_frames = 6;

static void on_svc(void *user, const struct tern_svc_ev *ev)
{
    struct station *s = user;
    if (ev->type == TERN_SVC_EV_DATA) {
        if (verbose)
            fprintf(stderr, "%8u ms %s: %u bytes arrived, sequence %u%s%s\n", s->now, s->name, ev->len,
                    ev->seq, ev->first ? ", link opened" : "", ev->gap ? ", GAP before it" : "");
        if (s->fd >= 0) {
            size_t done = 0;
            while (done < ev->len) {
                ssize_t w = write(s->fd, ev->data + done, ev->len - done);
                if (w > 0) done += (size_t)w;
                else if (errno != EAGAIN && errno != EINTR) break;
            }
        }
        if (s->in_len + ev->len <= BUF) {
            memcpy(s->in + s->in_len, ev->data, ev->len);
            s->in_len += ev->len;
        }
    } else if (ev->type == TERN_SVC_EV_OUT && ev->state >= TERN_SVC_SENT) {
        if (ev->state == TERN_SVC_DELIVERED) {
            s->delivered++;
            s->out_pos += s->chunk;
        } else {
            /* not delivered: file mode tries the same bytes again, a serial
             * port would lose them and say so */
            s->failed++;
            if (s->fd >= 0)
                s->out_pos += s->chunk;
            if (verbose)
                fprintf(stderr, "%8u ms %s: segment NOT delivered after %u attempts\n", s->now, s->name,
                        ev->attempt);
        }
        s->chunk = 0;
    }
}

static void on_rx(void *user, const struct tern_rx_ev *ev)
{
    struct station *s = user;
    tern_svc_rx(&s->svc, ev, s->now, on_svc, s);
}

static void on_frame(void *user, const struct tern_demod_frame *f)
{
    struct station *s = user;
    tern_rx_frame(&s->rx, f, on_rx, s);
}

static void station_init(struct station *s, const char *name, const char *call, const char *peer,
                         double cn, double fade, uint32_t seed)
{
    memset(s, 0, sizeof(*s));
    s->name = name;
    s->call = tern_call_encode(call);
    s->peer = tern_call_encode(peer);
    struct tern_svc_cfg cfg = { 0 };
    cfg.call = s->call;
    cfg.answer = 1;
    cfg.impl = TERN_IMPL_TOOLS;     /* §12.3; hardware and release: not told */
    cfg.data_ports = 1;
    tern_svc_init(&s->svc, &cfg, seed);
    tern_demod_init(&s->demod, TERN_NARROW);
    tern_rx_init(&s->rx);
    chan_init(&s->chan, cn, fade);
    s->in = malloc(BUF);
    s->out = malloc(BUF);
    s->fd = -1;
}

/* Put the next frame of the running transmission into the queue */
static void make_frame(struct station *s)
{
    int8_t sym[TERN_SYMBOLS_WIDE];
    enum tern_width w;
    const uint8_t *payload = NULL;
    if (tern_tx_wants_data(&s->tx)) {
        uint8_t block = 0;
        payload = tern_svc_tx_frame(&s->svc, s->frame_index++, &block);
        tern_tx_set_block(&s->tx, block);
    }
    const size_t n = tern_tx_next(&s->tx, payload, sym, &w);
    if (n == 0) {
        s->qn += tern_mod_flush(&s->mod, s->queue + s->qn);
        s->sending = 2;
        return;
    }
    s->qn += tern_mod_symbols(&s->mod, sym, n, s->queue + s->qn);
    s->frames_sent++;
}

/* One frame time of this station's transmitter: TICK samples, NAN = carrier off */
static void station_tx(struct station *s, float *out)
{
    while (s->sending == 1 && s->qn < TICK)
        make_frame(s);
    const size_t n = s->qn < TICK ? s->qn : TICK;
    memcpy(out, s->queue, n * sizeof(float));
    for (size_t i = n; i < TICK; i++)
        out[i] = NAN;
    memmove(s->queue, s->queue + n, (s->qn - n) * sizeof(float));
    s->qn -= n;
    if (n > 0)
        s->air_ticks++;
    if (s->sending == 2 && s->qn == 0) {
        s->sending = 0;
        tern_svc_tx_done(&s->svc, s->now, on_svc, s);
    }
}

/* Hand the next bytes to the data link when it is free */
static void station_feed(struct station *s, int fresh_bytes)
{
    s->idle_ticks = fresh_bytes ? 0 : s->idle_ticks + 1;
    if (tern_svc_state(&s->svc) != TERN_SVC_FREE || s->chunk || s->out_pos >= s->out_len)
        return;
    size_t n = s->out_len - s->out_pos;
    const size_t max = tern_svc_data_max(format);
    /* a serial port: wait for a full segment or a pause of two frames (T_fill) */
    if (s->fd >= 0 && n < max && s->idle_ticks < 2)
        return;
    if (n > max)
        n = max;
    if (tern_svc_data(&s->svc, s->peer, 0, s->out + s->out_pos, n, 1, format, s->now) >= 0)
        s->chunk = n;
}

static int open_port(struct station *s)
{
    s->fd = posix_openpt(O_RDWR | O_NOCTTY);
    if (s->fd < 0 || grantpt(s->fd) < 0 || unlockpt(s->fd) < 0)
        return -1;
    const char *slave = ptsname(s->fd);
    /* keep the other end open and raw, so that the port exists before a
     * program opens it and nothing is echoed or translated */
    const int sfd = open(slave, O_RDWR | O_NOCTTY);
    if (sfd < 0)
        return -1;
    struct termios tio;
    if (tcgetattr(sfd, &tio) == 0) {
        cfmakeraw(&tio);
        tcsetattr(sfd, TCSANOW, &tio);
    }
    fcntl(s->fd, F_SETFL, fcntl(s->fd, F_GETFL) | O_NONBLOCK);
    printf("station %s: %s\n", s->name, slave);
    return 0;
}

static int read_file(const char *path, struct station *s)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        perror(path);
        return -1;
    }
    s->out_len = fread(s->out, 1, BUF, f);
    fclose(f);
    return 0;
}

int main(int argc, char **argv)
{
    double cn = 20.0, fade = 0.0, speed = 1.0;
    unsigned seed = 1;
    const char *send = NULL, *back = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--cn") && i + 1 < argc) cn = atof(argv[++i]);
        else if (!strcmp(argv[i], "--fade") && i + 1 < argc) fade = atof(argv[++i]);
        else if (!strcmp(argv[i], "--seed") && i + 1 < argc) seed = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--speed") && i + 1 < argc) speed = atof(argv[++i]);
        else if (!strcmp(argv[i], "--send") && i + 1 < argc) send = argv[++i];
        else if (!strcmp(argv[i], "--back") && i + 1 < argc) back = argv[++i];
        else if (!strcmp(argv[i], "--preamble") && i + 1 < argc) preamble_frames = (unsigned)atoi(argv[++i]) / TICK_MS;
        else if (!strcmp(argv[i], "--format") && i + 1 < argc)
            format = !strcmp(argv[++i], "data") ? TERN_DATA_FORMAT_DATA : TERN_DATA_FORMAT_FAST;
        else if (!strcmp(argv[i], "--verbose")) verbose = 1;
        else { fprintf(stderr, "unknown option %s (see the head of tools/tern_link.c)\n", argv[i]); return 2; }
    }
    if (preamble_frames < 2) preamble_frames = 2;
    rs ^= (uint64_t)seed * 0x100000001B3ULL;
    lowpass(if_taps, IF_TAPS, 12500.0 / 2.0);
    lowpass(au_taps, AU_TAPS, 4500.0);

    static struct station st[2];
    station_init(&st[0], "A", "DO1AAA", "DO1BBB", cn, fade, 1000u + seed);
    station_init(&st[1], "B", "DO1BBB", "DO1AAA", cn, fade, 2000u + seed);
    const int files = send != NULL;
    if (files) {
        if (read_file(send, &st[0]) < 0 || (back && read_file(back, &st[1]) < 0))
            return 1;
    } else if (open_port(&st[0]) < 0 || open_port(&st[1]) < 0) {
        perror("pseudo terminal");
        return 1;
    } else {
        printf("C/N %.1f dB, fading %.0f Hz, %s frames, preamble %u ms. Ctrl-C ends.\n", cn, fade,
               format == TERN_DATA_FORMAT_FAST ? "fast" : "robust", preamble_frames * TICK_MS);
        fflush(stdout);
    }

    static float air[2][TICK], heard[TICK];
    struct timespec next;
    clock_gettime(CLOCK_MONOTONIC, &next);
    uint32_t now = 1000, last_progress = 1000;
    for (;;) {
        /* bytes from the serial ports */
        int fresh[2] = { 0, 0 };
        for (int a = 0; a < 2 && !files; a++) {
            struct station *s = &st[a];
            if (s->out_pos > 0 && s->chunk == 0) {      /* drop what is delivered */
                memmove(s->out, s->out + s->out_pos, s->out_len - s->out_pos);
                s->out_len -= s->out_pos;
                s->out_pos = 0;
            }
            /* a full buffer is not read: the program on the port waits (flow control) */
            if (s->out_len < 8192) {
                ssize_t r = read(s->fd, s->out + s->out_len, 8192 - s->out_len);
                if (r > 0) {
                    s->out_len += (size_t)r;
                    fresh[a] = 1;
                }
            }
        }
        for (int a = 0; a < 2; a++) {
            st[a].now = now;
            station_feed(&st[a], fresh[a]);
            station_tx(&st[a], air[a]);
        }
        /* each hears the other through its channel, unless it transmits itself */
        for (int a = 0; a < 2; a++) {
            struct station *s = &st[a];
            const int self = !isnan(air[a][0]) || !isnan(air[a][TICK - 1]);
            chan_run(&s->chan, air[1 - a], TICK, heard);
            if (self) {
                /* deaf: the receiver hears its own transmitter, not the other station */
                if (s->demod.locked) {
                    tern_demod_unlock(&s->demod);
                    tern_rx_lost(&s->rx, on_rx, s);
                }
                continue;
            }
            const int was = s->demod.locked;
            tern_demod_process(&s->demod, heard, TICK, on_frame, s);
            if (was && !s->demod.locked)
                tern_rx_lost(&s->rx, on_rx, s);
        }
        now += TICK_MS;
        for (int a = 0; a < 2; a++) {
            struct station *s = &st[a];
            s->now = now;
            if (s->sending)
                continue;
            const int carrier = !isnan(air[1 - a][TICK - 1]);
            struct tern_svc_tx tx;
            if (tern_svc_poll(&s->svc, now, carrier || s->demod.locked, &tx, on_svc, s)) {
                tern_tx_start(&s->tx, &tx.head);
                tern_tx_set_frames(&s->tx, tx.frames);
                tern_tx_set_preamble(&s->tx, preamble_frames);
                tern_mod_init(&s->mod, TERN_NARROW);
                s->frame_index = 0;
                s->sending = 1;
                s->tx_count[tx.head.kind & 15]++;
                if (verbose)
                    fprintf(stderr, "%8u ms %s sends kind %u, number %u, %u frames%s\n", now, s->name,
                            tx.head.kind, tx.head.number, tx.frames,
                            tx.head.kind == TERN_KIND_DATA && tx.head.profile == TERN_DATA_FORMAT_FAST
                                ? " (fast)" : "");
            }
        }
        if (files) {
            const int done = st[0].out_pos >= st[0].out_len && st[1].out_pos >= st[1].out_len
                             && !tern_svc_pending(&st[0].svc) && !tern_svc_pending(&st[1].svc);
            if (done)
                break;
            if (st[0].delivered + st[1].delivered > 0 && st[0].chunk + st[1].chunk == 0)
                last_progress = now;
            if (st[0].failed + st[1].failed >= 8 || now - last_progress > 600000u) {
                fprintf(stderr, "giving up: the link does not hold\n");
                break;
            }
        } else {
            /* sleep until the next frame time is due */
            next.tv_nsec += (long)(TICK_MS * 1e6 / speed);
            while (next.tv_nsec >= 1000000000L) { next.tv_nsec -= 1000000000L; next.tv_sec++; }
            struct timespec t;
            clock_gettime(CLOCK_MONOTONIC, &t);
            long ns = (long)(next.tv_sec - t.tv_sec) * 1000000000L + (next.tv_nsec - t.tv_nsec);
            if (ns > 0) {
                t.tv_sec = ns / 1000000000L;
                t.tv_nsec = ns % 1000000000L;
                nanosleep(&t, NULL);
            } else if (ns < -1000000000L) {
                next = t;       /* far behind (the computer slept): start anew */
            }
        }
    }

    const double seconds = (now - 1000) / 1000.0;
    int bad = 0;
    for (int a = 0; a < 2; a++) {
        const struct station *s = &st[a], *o = &st[1 - a];
        if (s->out_len == 0)
            continue;
        const int same = o->in_len == s->out_len && memcmp(o->in, s->out, s->out_len) == 0;
        bad |= !same;
        printf("%s -> %s: %zu of %zu bytes, %s; %u segments delivered, %u given up; "
               "%u data transmissions, %u repeat requests from the other side\n",
               s->name, o->name, o->in_len, s->out_len, same ? "identical" : "DIFFERENT",
               s->delivered, s->failed, s->tx_count[TERN_KIND_DATA], o->tx_count[TERN_KIND_REPEAT]);
    }
    const size_t total = st[0].in_len + st[1].in_len;
    printf("C/N %.1f dB, fading %.0f Hz, %s frames, preamble %u ms: %.1f s, %.0f bytes/s, "
           "transmitters on %.0f %% of the time\n",
           cn, fade, format == TERN_DATA_FORMAT_FAST ? "fast" : "robust", preamble_frames * TICK_MS,
           seconds, (double)total / seconds,
           100.0 * (st[0].air_ticks + st[1].air_ticks) * TICK_MS / 1000.0 / seconds);
    return bad;
}
