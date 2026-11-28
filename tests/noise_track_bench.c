/* Noise-floor and false-track bench (ATSA_PEAK_FLOOR; steps 0 and 1 of the
 * implementation path in docs/STATUS.md, 2026-11-27).
 *
 * No theory gives the statistics of spectrogram local maxima of noise for
 * cosine-sum windows, so they are measured here through production code:
 * peak_detection, atsa_peak_floor and tracker().
 *
 *  A  floor calibration: white, pink and red noise. The estimated floor at
 *     every detected peak against the true mean noise power of that bin
 *     (Monte-Carlo mean over all frames): bias and spread in dB.
 *  B  noise-peak statistics: peaks per frame, per window bin, and the share
 *     of noise peaks more than g dB above their estimated floor. That share
 *     is the per-peak false-alarm rate of a floor gate at g dB.
 *  C  cost of the gate: probability that a stationary sinusoid at a given
 *     peak-to-floor ratio survives a gate of g dB.
 *  D  contamination: a harmonic tone in noise, against partial spacing in
 *     window bins. Below about 10 bins the main lobes overlap, no noise bin
 *     is visible, and the estimator must report "no floor" there, or a gate
 *     would delete the partials. Reports the share of partial peaks with no
 *     floor, the floor bias at the rest and the share a 12 dB gate keeps.
 *  E  end to end: tracker() on noise only. False tracks per second, their
 *     length, and the share of the noise energy modelled as partials, for
 *     both matchers and a sweep of ANARGS.floor_gate_db.
 *
 * "Window bin" is srate / win_size Hz. Peak-to-floor ratios are in the bin
 * domain (after the window's processing gain): for white noise of variance
 * s^2 and a sinusoid of amplitude A the ratio is A^2 (sum w)^2 / (4 s^2 sum w^2).
 *
 *  F  the track-level noise test (ATSA_TRACK_LR) on noise only: share of
 *     floor-tested segments whose p_noise is at or under 0.1, 0.01 and 0.001.
 *     Calibrated means those shares equal the thresholds.
 *  G  what it costs: share of steady sinusoids kept against their
 *     peak-to-floor ratio and duration.
 *  H  the floor under partials (ATSA_RESID_FLOOR, atsa_resid_floor): a
 *     harmonic tone in white noise against partial spacing, steady, with
 *     vibrato and decaying. Share of blocks given a floor and its error.
 *     Below 4 window bins the partials cannot be told from noise in one
 *     frame and the estimator must give no floor.
 *
 * Usage: noise_track_bench [--quick] [--seed S] [--verbose] [--only LETTERS] [--resid-floor]
 * (--only ACEFG picks sections; A covers A/B, C covers C/D)
 * Exit status checks that at most 1% of white-noise segments pass the track
 * test at alpha 0.1% for hops up to a quarter window (measured 0.03-0.5%; the
 * greedy matcher at half-window hop passes 2.4% and is reported, not gated),
 * the white-noise floor bias (within 1 dB), that the gate
 * at 12 dB removes at least 90% of noise peaks, keeps at least 95% of
 * sinusoids 20 dB above the floor and at least 98% of steady harmonic
 * partials 30 dB or more above it at any spacing, and that it cuts false
 * tracks end to end.
 */
#include "atsa.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define SR 44100
#define MLOBE_RES 1025
#define NGATE 8
static const double GATES[NGATE] = { 0.0, 3.0, 6.0, 8.0, 10.0, 12.0, 14.0, 16.0 };

static const char* g_only = NULL; /* --only LETTERS: run just those sections */
static int g_resid_floor = 0;       /* --resid-floor: tracker() runs with ANARGS.resid_floor */
static int want(char section)
{
    return g_only == NULL || strchr(g_only, section) != NULL;
}

static unsigned long long g_rng;
static double urand(void)
{
    g_rng ^= g_rng << 13;
    g_rng ^= g_rng >> 7;
    g_rng ^= g_rng << 17;
    return (double) (g_rng >> 11) / 9007199254740992.0;
}
static double grand(void)
{
    double u1 = urand(), u2 = urand();
    if (u1 < 1e-300)
        u1 = 1e-300;
    return sqrt(-2.0 * log(u1)) * cos(2.0 * M_PI * u2);
}

/* --- noise ----------------------------------------------------------------- */
enum { WHITE = 0, PINK = 1, RED = 2 };
static const char* NOISE_NAME[3] = { "white", "pink", "red" };

/* n samples of noise with RMS sigma. Pink: Kellett's three-pole filter
 * (-3 dB/octave within about 0.5 dB); red: a leaky integrator, -6 dB/octave
 * above about 140 Hz. */
static double* make_noise(int kind, int n, double sigma)
{
    double* x = (double*) malloc((size_t) n * sizeof(double));
    double b0 = 0.0, b1 = 0.0, b2 = 0.0, y = 0.0, e = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double w = grand();
        if (kind == PINK)
        {
            b0 = 0.99765 * b0 + w * 0.0990460;
            b1 = 0.96300 * b1 + w * 0.2965164;
            b2 = 0.57000 * b2 + w * 1.0526913;
            x[i] = b0 + b1 + b2 + w * 0.1848;
        }
        else if (kind == RED)
        {
            y = 0.98 * y + w;
            x[i] = y;
        }
        else
            x[i] = w;
    }
    /* discard nothing: the filters settle within a few hundred samples of the
       first frame, which is a negligible share of every statistic here */
    for (int i = 0; i < n; ++i)
        e += x[i] * x[i];
    e = sigma / sqrt(e / (double) n);
    for (int i = 0; i < n; ++i)
        x[i] *= e;
    return x;
}

/* --- one analysis frame through the production estimators ------------------ */
typedef struct {
    int type, N, F, M_2, first_point, lowest_bin, highest_bin;
    double *window, *dwindow, *mlobe, norm, fft_mag;
    double sum_w, sum_w2;
    ATS_FFT a, d;
    double *mags, *phase;
} Ctx;

static void ctx_init(Ctx* c, int type, int N)
{
    c->type = type;
    c->N = N;
    c->F = (int) ppp2((unsigned) (2 * N)); /* tracker(): ppp2(2 * win_size) */
    c->M_2 = (int) floor(((double) N - 1) / 2);
    c->first_point = c->F - c->M_2;
    c->window = make_window(type, N);
    c->dwindow = atsa_make_dwindow(c->window, N);
    c->norm = window_norm(c->window, N);
    c->mlobe = (double*) malloc(MLOBE_RES * sizeof(double));
    build_mainlobe_gain(c->window, N, c->F, c->mlobe, MLOBE_RES);
    c->fft_mag = (double) SR / (double) c->F;
    c->lowest_bin = (int) floor(((double) SR / (double) N * 4.0) / c->fft_mag); /* win_cycles 4 */
    c->highest_bin = (int) floor(20000.0 / c->fft_mag);
    c->sum_w = c->sum_w2 = 0.0;
    for (int k = 0; k < N; ++k)
    {
        c->sum_w += c->window[k];
        c->sum_w2 += c->window[k] * c->window[k];
    }
    c->a.size = c->d.size = c->F;
    c->a.rate = c->d.rate = SR;
    c->a.fdr = (double*) malloc((size_t) c->F * sizeof(double));
    c->a.fdi = (double*) malloc((size_t) c->F * sizeof(double));
    c->d.fdr = (double*) malloc((size_t) c->F * sizeof(double));
    c->d.fdi = (double*) malloc((size_t) c->F * sizeof(double));
    c->mags = (double*) malloc((size_t) c->F * sizeof(double));
    c->phase = (double*) malloc((size_t) c->F * sizeof(double));
}

static void ctx_free(Ctx* c)
{
    free(c->window);
    free(c->dwindow);
    free(c->mlobe);
    free(c->a.fdr);
    free(c->a.fdi);
    free(c->d.fdr);
    free(c->d.fdi);
    free(c->mags);
    free(c->phase);
}

/* Peaks of the N samples at x with their floor; c->mags holds the frame's
 * norm-scaled magnitudes on return. Caller frees the peaks. */
static ATS_PEAK* frame_peaks(Ctx* c, const double* x, int* n_out)
{
    int n = 0;
    ATS_PEAK* p;
    memset(c->a.fdr, 0, (size_t) c->F * sizeof(double));
    memset(c->a.fdi, 0, (size_t) c->F * sizeof(double));
    memset(c->d.fdr, 0, (size_t) c->F * sizeof(double));
    memset(c->d.fdi, 0, (size_t) c->F * sizeof(double));
    for (int k = 0; k < c->N; ++k)
    {
        const int idx = (k + c->first_point) % c->F;
        c->a.fdr[idx] = c->window[k] * x[k];
        c->d.fdr[idx] = c->dwindow[k] * x[k];
    }
    fft(c->a.fdr, c->a.fdi, c->F, 1);
    fft(c->d.fdr, c->d.fdi, c->F, 1);
    set_mainlobe_gain(c->mlobe, MLOBE_RES);
    p = peak_detection(&c->a, &c->d, c->lowest_bin, c->highest_bin, -300.0, c->norm, &n, c->mags, c->phase);
    set_mainlobe_gain(NULL, 0);
    if (p != NULL)
        atsa_peak_floor(&c->a, &c->d, c->mags, c->highest_bin, c->N, p, n, NULL);
    *n_out = n;
    return p;
}

/* --- A and B: floor calibration and noise-peak statistics ------------------- */
typedef struct {
    double bias_db, sd_db, peaks_per_frame, peaks_per_winbin;
    double unknown;       /* share of noise peaks with no floor (nfloor == 0) */
    double exceed[NGATE]; /* share of noise peaks a gate of GATES[g] dB keeps:
                             more than that above the floor, or no floor */
} NoiseStats;

static NoiseStats noise_stats(Ctx* c, int kind, int frames)
{
    NoiseStats s;
    const int nb = c->highest_bin;
    double* x = make_noise(kind, frames * c->N, 0.1);
    double* truth = (double*) calloc((size_t) nb, sizeof(double));
    int cap = frames * 2048, np = 0;
    int* pk_bin = (int*) malloc((size_t) cap * sizeof(int));
    double* pk_floor = (double*) malloc((size_t) cap * sizeof(double));
    double* pk_amp = (double*) malloc((size_t) cap * sizeof(double));
    double sum = 0.0, sum2 = 0.0;
    int cnt = 0, ex[NGATE] = { 0 };
    memset(&s, 0, sizeof(s));
    for (int f = 0; f < frames; ++f)
    {
        int n = 0;
        ATS_PEAK* p = frame_peaks(c, x + (size_t) f * c->N, &n);
        for (int k = 0; k < nb; ++k)
            truth[k] += c->mags[k] * c->mags[k];
        for (int i = 0; i < n && np < cap; ++i)
        {
            int b = (int) floor(p[i].frq / c->fft_mag + 0.5);
            if (b < 0)
                b = 0;
            if (b > nb - 1)
                b = nb - 1;
            pk_bin[np] = b;
            pk_floor[np] = p[i].nfloor;
            pk_amp[np] = p[i].amp;
            ++np;
        }
        free(p);
    }
    int unknown = 0;
    for (int i = 0; i < np; ++i)
    {
        const double t = truth[pk_bin[i]] / (double) frames;
        if (!(pk_floor[i] > 0.0))
        {
            ++unknown;
            for (int g = 0; g < NGATE; ++g)
                ++ex[g];
            continue;
        }
        if (!(t > 0.0))
            continue;
        {
            const double db = 10.0 * log10(pk_floor[i] * pk_floor[i] / t);
            const double over = 20.0 * log10(pk_amp[i] / pk_floor[i]);
            sum += db;
            sum2 += db * db;
            ++cnt;
            for (int g = 0; g < NGATE; ++g)
                if (over > GATES[g])
                    ++ex[g];
        }
    }
    if (cnt > 0)
    {
        s.bias_db = sum / cnt;
        s.sd_db = sqrt(fmax(0.0, sum2 / cnt - s.bias_db * s.bias_db));
    }
    if (np > 0)
    {
        s.unknown = (double) unknown / (double) np;
        for (int g = 0; g < NGATE; ++g)
            s.exceed[g] = (double) ex[g] / (double) np;
    }
    s.peaks_per_frame = (double) np / (double) frames;
    s.peaks_per_winbin = s.peaks_per_frame
                         / ((double) (c->highest_bin - c->lowest_bin) * (double) c->N / (double) c->F);
    free(x);
    free(truth);
    free(pk_bin);
    free(pk_floor);
    free(pk_amp);
    return s;
}

/* --- C: detection of a sinusoid under the gate ------------------------------ */
/* ratio_db: sinusoid power over the true white-noise floor, bin domain. */
static void detect_under_gate(Ctx* c, double ratio_db, int trials, double* p_out)
{
    const double sigma = 0.01;
    const double floor_pow = c->norm * c->norm * sigma * sigma * c->sum_w2;
    const double A = sqrt(floor_pow * pow(10.0, ratio_db / 10.0));
    const double wbin = (double) SR / (double) c->N;
    double* x = (double*) malloc((size_t) c->N * sizeof(double));
    int hit[NGATE] = { 0 };
    for (int t = 0; t < trials; ++t)
    {
        const double f = 1000.0 + 9000.0 * urand(), ph = 2.0 * M_PI * urand();
        int n = 0, bi = -1;
        double best = 0.0;
        ATS_PEAK* p;
        for (int k = 0; k < c->N; ++k)
            x[k] = A * cos(ph + 2.0 * M_PI * f * (double) (k - c->M_2) / SR) + sigma * grand();
        p = frame_peaks(c, x, &n);
        for (int i = 0; i < n; ++i)
            if (fabs(p[i].frq - f) < wbin && p[i].amp > best)
            {
                best = p[i].amp;
                bi = i;
            }
        if (bi >= 0 && p[bi].nfloor > 0.0)
        {
            const double over = 20.0 * log10(p[bi].amp / p[bi].nfloor);
            for (int g = 0; g < NGATE; ++g)
                if (over >= GATES[g])
                    ++hit[g];
        }
        free(p);
    }
    for (int g = 0; g < NGATE; ++g)
        p_out[g] = (double) hit[g] / (double) trials;
    free(x);
}

/* --- D: the floor and the gate on a harmonic tone -------------------------- */
typedef struct {
    double unknown;  /* share of resolvable partial peaks with no floor */
    double bias_db;  /* floor bias at the others */
    double kept12;   /* share of resolvable partial peaks a 12 dB gate keeps */
    double kept_all; /* the same over every harmonic, resolvable or not */
    int peaks;
} HarmStats;

/* Equal-amplitude harmonics ratio_db above the white-noise floor (bin
 * domain), spacing_winbins apart, with 6 Hz vibrato of relative depth vib.
 * A harmonic is resolvable while its glide across the window is under half
 * the partial spacing, h < 1 / (2 vib 2 pi 6 T) with T the window length;
 * above that neighbouring harmonics sweep through each other inside one
 * frame and no per-frame analysis separates them. */
static HarmStats harmonic_floor(Ctx* c, double spacing_winbins, double ratio_db, double vib, int trials)
{
    HarmStats r;
    const double sigma = 0.001;
    const double floor_pow = c->norm * c->norm * sigma * sigma * c->sum_w2;
    const double A = sqrt(floor_pow) * pow(10.0, ratio_db / 20.0);
    const double wbin = (double) SR / (double) c->N, f0 = spacing_winbins * wbin;
    const int H = (int) floor(18000.0 / f0);
    double* x = (double*) malloc((size_t) c->N * sizeof(double));
    double* ph = (double*) malloc((size_t) H * sizeof(double));
    const double hmax = vib > 0.0 ? 1.0 / (2.0 * vib * 2.0 * M_PI * 6.0 * (double) c->N / SR) : 1.0e9;
    double sum = 0.0;
    int cnt = 0, known = 0, kept = 0, cnt_all = 0, kept_all = 0;
    memset(&r, 0, sizeof(r));
    for (int t = 0; t < trials; ++t)
    {
        int n = 0;
        ATS_PEAK* p;
        const double det = 1.0 + 0.02 * (urand() - 0.5); /* off-bin fundamentals */
        const double vph = 2.0 * M_PI * urand();
        for (int h = 0; h < H; ++h)
            ph[h] = 2.0 * M_PI * urand();
        for (int k = 0; k < c->N; ++k)
        {
            double v = sigma * grand();
            const double tt = (double) (k - c->M_2) / SR;
            const double warp = tt - vib / (2.0 * M_PI * 6.0) * cos(2.0 * M_PI * 6.0 * tt + vph);
            for (int h = 0; h < H; ++h)
                v += A * cos(ph[h] + 2.0 * M_PI * f0 * det * (double) (h + 1) * warp);
            x[k] = v;
        }
        p = frame_peaks(c, x, &n);
        for (int i = 0; i < n; ++i)
            if (p[i].amp > 0.5 * A && p[i].frq > 1.5 * f0 && p[i].frq < 16000.0)
            {
                const int res = p[i].frq / (f0 * det) < hmax;
                const int keep = !(p[i].nfloor > 0.0) || 20.0 * log10(p[i].amp / p[i].nfloor) >= 12.0;
                ++cnt_all;
                kept_all += keep;
                if (!res)
                    continue;
                ++cnt;
                kept += keep;
                if (p[i].nfloor > 0.0)
                {
                    ++known;
                    sum += 10.0 * log10(p[i].nfloor * p[i].nfloor / floor_pow);
                }
            }
        free(p);
    }
    free(x);
    free(ph);
    r.peaks = cnt;
    if (cnt > 0)
    {
        r.unknown = (double) (cnt - known) / (double) cnt;
        r.kept12 = (double) kept / (double) cnt;
    }
    if (known > 0)
        r.bias_db = sum / known;
    if (cnt_all > 0)
        r.kept_all = (double) kept_all / (double) cnt_all;
    return r;
}

/* --- H: the residual floor under harmonics (ATSA_RESID_FLOOR) --------------- */
typedef struct {
    double known;   /* share of blocks (between 1.5 f0 and 16 kHz) with a floor */
    double bias_db; /* mean error of those */
    double sd_db;
    double ms;      /* time per frame in the estimator */
} ResidStats;

/* Harmonics as in harmonic_floor, each decaying at decay nepers per second,
 * every amp_step-th one 20 dB weaker when amp_step > 0. */
static ResidStats resid_floor_stats(Ctx* c, const ATSA_CLUSTER_TABLE* tab, double spacing_winbins, double ratio_db,
                                    double vib, double decay, int slopes, int trials)
{
    ResidStats r;
    const double sigma = 0.001;
    const double floor_pow = c->norm * c->norm * sigma * sigma * c->sum_w2;
    const double A = sqrt(floor_pow) * pow(10.0, ratio_db / 20.0);
    const double wbin = (double) SR / (double) c->N, f0 = spacing_winbins * wbin;
    const int H = (int) floor(18000.0 / f0);
    const int nb = atsa_floor_blocks(c->highest_bin, c->F, c->N);
    double* x = (double*) malloc((size_t) c->N * sizeof(double));
    double* ph = (double*) malloc((size_t) H * sizeof(double));
    double* lnf = (double*) malloc((size_t) (nb > 0 ? nb : 1) * sizeof(double));
    int* unres = (int*) malloc((size_t) (nb > 0 ? nb : 1) * sizeof(int));
    const double hmax = vib > 0.0 ? 1.0 / (2.0 * vib * 2.0 * M_PI * 6.0 * (double) c->N / SR) : 1.0e9;
    double sum = 0.0, sum2 = 0.0;
    clock_t spent = 0;
    int cnt = 0, known = 0;
    memset(&r, 0, sizeof(r));
    for (int t = 0; t < trials; ++t)
    {
        int n = 0;
        ATS_PEAK* p;
        const double det = 1.0 + 0.02 * (urand() - 0.5);
        const double vph = 2.0 * M_PI * urand();
        clock_t t0;
        for (int h = 0; h < H; ++h)
            ph[h] = 2.0 * M_PI * urand();
        for (int k = 0; k < c->N; ++k)
        {
            double v = sigma * grand();
            const double tt = (double) (k - c->M_2) / SR;
            const double warp = tt - vib / (2.0 * M_PI * 6.0) * cos(2.0 * M_PI * 6.0 * tt + vph);
            const double env = exp(-decay * tt);
            for (int h = 0; h < H; ++h)
                v += A * env * cos(ph[h] + 2.0 * M_PI * f0 * det * (double) (h + 1) * warp);
            x[k] = v;
        }
        p = frame_peaks(c, x, &n);
        for (int i = 0; i < n; ++i)
        {
            ATSA_DDM_EST e;
            atsa_ddm_estimate(x, c->window, c->dwindow, c->N, SR, p[i].frq, (double) c->M_2, &e);
            p[i].frq_slope = e.frq_slope;
            p[i].amp_slope = e.amp_slope;
        }
        t0 = clock();
        atsa_resid_floor(&c->a, &c->d, c->mags, c->norm, tab, c->highest_bin, c->N, p, n, slopes, lnf, unres);
        spent += clock() - t0;
        for (int b = 0; b < nb; ++b)
        {
            /* block centres: half-overlapping blocks of 64 window bins from bin 2 */
            const double centre = (2.0 + (double) b * 32.0 * (double) c->F / (double) c->N
                                   + 32.0 * (double) c->F / (double) c->N) * c->fft_mag;
            if (centre < 1.5 * f0 + 32.0 * wbin || centre > 16000.0 - 32.0 * wbin)
                continue;
            if (centre + 32.0 * wbin > hmax * f0)
                continue; /* past the resolvable harmonics */
            ++cnt;
            if (lnf[b] > -1.0e299)
            {
                const double e = 10.0 * (lnf[b] - log(floor_pow)) / log(10.0);
                ++known;
                sum += e;
                sum2 += e * e;
            }
        }
        free(p);
    }
    free(x);
    free(ph);
    free(lnf);
    free(unres);
    if (cnt > 0)
        r.known = (double) known / (double) cnt;
    if (known > 0)
    {
        r.bias_db = sum / known;
        r.sd_db = sqrt(fmax(0.0, sum2 / known - r.bias_db * r.bias_db));
    }
    r.ms = 1000.0 * (double) spent / (double) CLOCKS_PER_SEC / (double) trials;
    return r;
}

/* --- E: tracker() on noise only --------------------------------------------- */
typedef struct {
    double tracks_per_s, mean_len, long_per_s, energy_share;
    int partials;
} TrackStats;

/* Collected by the ATSA_TRACK_LR callback. */
typedef struct {
    int tested, kept;       /* partials decided by the floor test, and those kept */
    int below[3];           /* p_noise <= 1e-1, 1e-2, 1e-3 among the tested */
    double hop;             /* ANARGS.hop_size for the run */
    double alpha;
} LrStats;

static void lr_collect(void* user, const ATSA_TRACK_STAT* st, int n)
{
    LrStats* l = (LrStats*) user;
    for (int i = 0; i < n; ++i)
    {
        if (st[i].frames == 0 || !st[i].by_floor)
            continue;
        ++l->tested;
        if (st[i].cls != ATSA_TRK_NOISE)
            ++l->kept;
        if (st[i].p_noise <= 1e-1)
            ++l->below[0];
        if (st[i].p_noise <= 1e-2)
            ++l->below[1];
        if (st[i].p_noise <= 1e-3)
            ++l->below[2];
    }
}

static ATS_SOUND* run_tracker(const double* x, int n, int tracker_mode, double gate_db, int track_test, LrStats* lr)
{
    ANARGS a;
    ATS_SOUND* s;
    double** res = NULL;
    int res_len = 0;
    double* copy;
    memset(&a, 0, sizeof(a));
    a.start = ATSA_START;
    a.duration = ATSA_DUR;
    a.lowest_freq = (double) SR / 512.0; /* win_size 2049 with 4 cycles */
    a.highest_freq = ATSA_HFREQ;
    a.freq_dev = ATSA_FREQDEV;
    a.win_cycles = ATSA_WCYCLES;
    a.win_type = ATSA_WTYPE;
    a.win_size = ATSA_WSIZE;
    a.hop_size = (lr != NULL && lr->hop > 0.0) ? lr->hop : ATSA_HSIZE;
    a.lowest_mag = ATSA_LMAG;
    a.track_len = ATSA_TRKLEN;
    a.min_seg_len = ATSA_MSEGLEN;
    a.min_gap_len = ATSA_MGAPLEN;
    a.SMR_thres = ATSA_SMRTHRES;
    a.min_seg_SMR = ATSA_MSEGSMR;
    a.last_peak_cont = ATSA_LPKCONT;
    a.SMR_cont = ATSA_SMRCONT;
    a.type = 1; /* amplitude and frequency only: no residual pass */
    a.tracker_mode = tracker_mode;
    a.track_test = track_test;
    a.floor_gate_db = gate_db;
    a.resid_floor = g_resid_floor;
    if (lr != NULL)
    {
        a.track_alpha = lr->alpha;
        a.track_stat_cb = lr_collect;
        a.track_stat_user = lr;
    }
    copy = (double*) malloc((size_t) n * sizeof(double));
    memcpy(copy, x, (size_t) n * sizeof(double));
    s = tracker(&a, copy, SR, n, &res, &res_len);
    free(copy);
    return s;
}

static TrackStats track_noise(const double* x, int n, double sigma, int tracker_mode, double gate_db, int track_test)
{
    TrackStats r;
    ATS_SOUND* s;
    long segs = 0, seg_frames = 0, longs = 0;
    double e = 0.0;
    memset(&r, 0, sizeof(r));
    s = run_tracker(x, n, tracker_mode, gate_db, track_test, NULL);
    if (s == NULL)
        return r;
    for (int p = 0; p < s->partials; ++p)
    {
        int run = 0;
        for (int f = 0; f <= s->frames; ++f)
        {
            const int on = f < s->frames && s->amp[p][f] > 0.0;
            if (on)
            {
                ++run;
                e += 0.5 * s->amp[p][f] * s->amp[p][f];
            }
            else if (run > 0)
            {
                ++segs;
                seg_frames += run;
                if (run >= 10)
                    ++longs;
                run = 0;
            }
        }
    }
    {
        const double dur = (double) n / SR;
        r.tracks_per_s = (double) segs / dur;
        r.long_per_s = (double) longs / dur;
        r.mean_len = segs > 0 ? (double) seg_frames / (double) segs : 0.0;
        r.energy_share = s->frames > 0 ? e / (double) s->frames / (sigma * sigma) : 0.0;
        r.partials = s->partials;
    }
    free_sound(s);
    free(s);
    return r;
}

int main(int argc, char** argv)
{
    int quick = 0, verbose = 0, fail = 0;
    unsigned long long seed = 20261127ULL;
    for (int i = 1; i < argc; ++i)
    {
        if (!strcmp(argv[i], "--quick"))
            quick = 1;
        else if (!strcmp(argv[i], "--verbose"))
            verbose = 1;
        else if (!strcmp(argv[i], "--only") && i + 1 < argc)
            g_only = argv[++i];
        else if (!strcmp(argv[i], "--resid-floor"))
            g_resid_floor = 1;
        else if (!strcmp(argv[i], "--seed") && i + 1 < argc)
            seed = strtoull(argv[++i], NULL, 10);
    }
    g_rng = seed ? seed : 1ULL;

    const int frames = quick ? 150 : 600;
    const int trials = quick ? 200 : 1000;
    const struct { int type; const char* name; int N; } wins[] = {
        { BLACKMAN_H, "blackman-harris", 2049 },
        { BLACKMAN_H, "blackman-harris", 1025 },
        { NUTTALL, "nuttall", 2049 },
    };
    const int nwins = quick ? 1 : 3;

    if (want('A'))
    {
    printf("A/B  floor calibration and noise-peak statistics (%d frames)\n", frames);
    printf("%-16s %5s %-6s %8s %7s %9s %9s %8s |", "window", "N", "noise", "bias dB", "sd dB", "pk/frame", "pk/winbin",
           "no floor");
    for (int g = 0; g < NGATE; ++g)
        printf(" >%2.0fdB", GATES[g]);
    printf("\n");
    for (int w = 0; w < nwins; ++w)
    {
        Ctx c;
        ctx_init(&c, wins[w].type, wins[w].N);
        for (int kind = 0; kind < 3; ++kind)
        {
            const NoiseStats s = noise_stats(&c, kind, frames);
            printf("%-16s %5d %-6s %8.2f %7.2f %9.1f %9.3f %8.4f |", wins[w].name, wins[w].N, NOISE_NAME[kind],
                   s.bias_db, s.sd_db, s.peaks_per_frame, s.peaks_per_winbin, s.unknown);
            for (int g = 0; g < NGATE; ++g)
                printf(" %6.4f", s.exceed[g]);
            printf("\n");
            if (w == 0 && kind == WHITE)
            {
                if (fabs(s.bias_db) > 1.0)
                {
                    printf("FAIL: white-noise floor bias %.2f dB exceeds 1 dB\n", s.bias_db);
                    fail = 1;
                }
                if (s.exceed[5] > 0.10)
                {
                    printf("FAIL: %.1f%% of noise peaks pass a 12 dB gate\n", 100.0 * s.exceed[5]);
                    fail = 1;
                }
            }
        }
        ctx_free(&c);
    }
    }

    if (want('C'))
    {
        Ctx c;
        const double ratios[] = { 8.0, 10.0, 12.0, 14.0, 16.0, 18.0, 20.0, 25.0, 30.0 };
        ctx_init(&c, BLACKMAN_H, 2049);
        printf("\nC  sinusoid kept by the gate (blackman-harris 2049, %d trials); rows: true peak-to-floor ratio\n", trials);
        printf("%9s |", "ratio dB");
        for (int g = 0; g < NGATE; ++g)
            printf(" g=%2.0fdB", GATES[g]);
        printf("\n");
        for (size_t r = 0; r < sizeof(ratios) / sizeof(ratios[0]); ++r)
        {
            double p[NGATE];
            detect_under_gate(&c, ratios[r], trials, p);
            printf("%9.0f |", ratios[r]);
            for (int g = 0; g < NGATE; ++g)
                printf(" %6.3f", p[g]);
            printf("\n");
            if (ratios[r] == 20.0 && p[5] < 0.95)
            {
                printf("FAIL: a 12 dB gate keeps only %.1f%% of sinusoids 20 dB above the floor\n", 100.0 * p[5]);
                fail = 1;
            }
        }

        printf("\nD  harmonic tone in white noise (blackman-harris 2049): floor at the resolvable partials, and\n");
        printf("   the share of partial peaks a 12 dB gate keeps (peaks with no floor are kept)\n");
        printf("%9s %8s %8s %7s %10s %9s %8s %9s\n", "ratio dB", "spacing", "vibrato", "peaks", "no floor", "bias dB",
               "kept", "kept all");
        {
            const double sp[] = { 4.0, 6.0, 8.0, 10.0, 12.0, 16.0, 24.0, 48.0 };
            const double ratios2[] = { 50.0, 30.0, 20.0 };
            const double vibs[] = { 0.0, 0.01, 0.03 };
            for (size_t v = 0; v < 3; ++v)
                for (size_t r = 0; r < 3; ++r)
                    for (size_t i = 0; i < sizeof(sp) / sizeof(sp[0]); ++i)
                    {
                        HarmStats h;
                        if (v > 0 && sp[i] > 16.0)
                            continue;
                        h = harmonic_floor(&c, sp[i], ratios2[r], vibs[v], quick ? 6 : 30);
                        printf("%9.0f %8.0f %8.2f %7d %10.3f %9.2f %8.3f %9.3f\n", ratios2[r], sp[i], vibs[v], h.peaks,
                               h.unknown, h.bias_db, h.kept12, h.kept_all);
                        if (ratios2[r] >= 30.0 && h.peaks > 0 && h.kept12 < 0.98)
                        {
                            printf("FAIL: 12 dB gate keeps %.1f%% of resolvable partials %.0f dB up (spacing %.0f, vibrato %.2f)\n",
                                   100.0 * h.kept12, ratios2[r], sp[i], vibs[v]);
                            fail = 1;
                        }
                    }
        }
        ctx_free(&c);
    }

    if (want('H'))
    {
        Ctx c;
        ATSA_CLUSTER_TABLE* tab;
        const double sp[] = { 2.5, 3.0, 3.5, 4.0, 5.0, 6.0, 8.0, 12.0, 16.0, 24.0 };
        const double ratios2[] = { 50.0, 30.0, 15.0, -100.0 };
        ctx_init(&c, BLACKMAN_H, 2049);
        tab = atsa_cluster_table_new(c.window, c.N);
        atsa_cluster_table_resid(tab, c.window, c.N);
        printf("\nH  residual floor (ATSA_RESID_FLOOR) under a harmonic tone in white noise (blackman-harris 2049):\n");
        printf("   per case: share of blocks with a floor, mean and sd of its error (dB); last column: time per frame\n");
        for (int mode = 1; mode <= 1; ++mode)
        {
            printf("%5s %5s | %-16s | %-16s | %-16s | %-16s\n", "ratio", "space", "steady", "1% vibrato", "3% vibrato",
                   "8 Np/s decay");
            for (size_t r = 0; r < 4; ++r)
                for (size_t i = 0; i < sizeof(sp) / sizeof(sp[0]); ++i)
                {
                    const int tr = quick ? 4 : 12;
                    const double vibs[4] = { 0.0, 0.01, 0.03, 0.0 }, dec[4] = { 0.0, 0.0, 0.0, 8.0 };
                    if (r == 3 && i > 0)
                        continue;
                    double ms = 0.0;
                    printf("%5.0f %5.1f", ratios2[r], sp[i]);
                    for (int q = 0; q < 4; ++q)
                    {
                        const ResidStats a = resid_floor_stats(&c, tab, sp[i], ratios2[r], vibs[q], dec[q], mode, tr);
                        printf(" | %4.2f %+6.1f %4.1f", a.known, a.bias_db, a.sd_db);
                        if (q == 0 && ratios2[r] >= 30.0)
                        {
                            if (sp[i] >= 5.0 && (a.known < 0.9 || fabs(a.bias_db) > 2.0))
                            {
                                printf(" FAIL(steady, resolved: %.2f known, %+.1f dB)", a.known, a.bias_db);
                                fail = 1;
                            }
                            /* 2.5 bins is the documented limit: merged peaks can pass both checks */
                            if (sp[i] >= 3.0 && sp[i] <= 3.5 && a.known > 0.1)
                            {
                                printf(" FAIL(too close for a floor, %.2f given one)", a.known);
                                fail = 1;
                            }
                        }
                        if (q == 0)
                            ms = a.ms;
                    }
                    printf(" | %5.2f ms\n", ms);
                }
        }
        atsa_cluster_table_free(tab);
        ctx_free(&c);
    }

    if (want('E'))
    {
        const double dur = quick ? 3.0 : 10.0;
        const int n = (int) (dur * SR);
        const double gates[] = { 0.0, 6.0, 8.0, 10.0, 12.0, 14.0 };
        const int ngates = (int) (sizeof(gates) / sizeof(gates[0]));
        const double sigmas[] = { 0.1, 0.01 };
        double base[2] = { 0.0, 0.0 }, gated[2] = { 0.0, 0.0 };
        if (!verbose)
        {
#if defined(_WIN32)
            if (freopen("NUL", "w", stderr) == NULL) { }
#else
            if (freopen("/dev/null", "w", stderr) == NULL) { }
#endif
        }
        printf("\nE  tracker() on %.0f s of noise (win 2049, hop 512, defaults otherwise)\n", dur);
        printf("    tracks/s = sounding segments started per second; long = 10 frames (58 ms) or more\n");
        printf("%-6s %6s %-7s %5s %6s %9s %8s %8s %9s %8s\n", "noise", "rms dB", "matcher", "test", "gate", "tracks/s",
               "long/s", "mean len", "energy %", "partials");
        for (int kind = 0; kind < 3; ++kind)
            for (int lv = 0; lv < (quick ? 1 : 2); ++lv)
            {
                double* x;
                if (kind != WHITE && lv > 0)
                    continue;
                x = make_noise(kind, n, sigmas[lv]);
                for (int mode = 0; mode < 2; ++mode)
                    for (int tt = 0; tt < 3; ++tt)
                        for (int g = 0; g < ngates; ++g)
                        {
                            TrackStats r;
                            if (tt == 1 && !(gates[g] == 0.0 || gates[g] == 12.0))
                                continue;
                            if (tt == 2 && gates[g] != 0.0)
                                continue;
                            r = track_noise(x, n, sigmas[lv], mode, gates[g], tt);
                            printf("%-6s %6.0f %-7s %5s %6.0f %9.1f %8.2f %8.1f %9.2f %8d\n", NOISE_NAME[kind],
                                   20.0 * log10(sigmas[lv]), mode ? "assign" : "greedy", tt == 2 ? "lr" : tt ? "on" : "off", gates[g],
                                   r.tracks_per_s, r.long_per_s, r.mean_len, 100.0 * r.energy_share, r.partials);
                            if (kind == WHITE && lv == 0 && tt == 0)
                            {
                                if (gates[g] == 0.0)
                                    base[mode] = r.energy_share;
                                if (gates[g] == 12.0)
                                    gated[mode] = r.energy_share;
                            }
                        }
                free(x);
            }
        for (int mode = 0; mode < 2; ++mode)
            if (!(gated[mode] < 0.25 * base[mode]))
            {
                printf("FAIL: 12 dB gate leaves %.2f%% of white-noise energy in partials (%s; %.2f%% ungated)\n",
                       100.0 * gated[mode], mode ? "assign" : "greedy", 100.0 * base[mode]);
                fail = 1;
            }
    }

    if (want('F'))
    {
        /* F1: is alpha the share of noise tracks kept? */
        const double dur = quick ? 4.0 : 8.0;
        const int n = (int) (dur * SR);
        const double hops[] = { 0.125, 0.25, 0.5 };
        printf("\nF  track-level noise test (ATSA_TRACK_LR, track_test 2) on %.0f s of noise at -20 dB\n", dur);
        printf("   share of floor-tested noise segments with p_noise at or under 0.1, 0.01, 0.001 (ideal: the same)\n");
        printf("%-6s %-7s %6s %8s %9s %9s %9s\n", "noise", "matcher", "hop", "tested", "p<=0.1", "p<=0.01", "p<=0.001");
        for (int kind = 0; kind < 3; ++kind)
        {
            double* x = make_noise(kind, n, 0.1);
            for (int mode = 0; mode < 2; ++mode)
                for (int h = 0; h < 3; ++h)
                {
                    LrStats lr;
                    ATS_SOUND* s;
                    if (quick && (kind == RED || h != 1))
                        continue;
                    memset(&lr, 0, sizeof(lr));
                    lr.hop = hops[h];
                    lr.alpha = 1.0e-3;
                    s = run_tracker(x, n, mode, 0.0, 2, &lr);
                    if (s != NULL)
                    {
                        free_sound(s);
                        free(s);
                    }
                    printf("%-6s %-7s %6.3f %8d %9.4f %9.4f %9.4f\n", NOISE_NAME[kind], mode ? "assign" : "greedy",
                           hops[h], lr.tested, lr.tested ? (double) lr.below[0] / lr.tested : 0.0,
                           lr.tested ? (double) lr.below[1] / lr.tested : 0.0,
                           lr.tested ? (double) lr.below[2] / lr.tested : 0.0);
                    if (kind == WHITE && hops[h] <= 0.25 && lr.tested > 0 && (double) lr.below[2] / lr.tested > 1.0e-2)
                    {
                        printf("FAIL: %.2f%% of white-noise tracks pass at alpha 0.1%% (%s, hop %.3f)\n",
                               100.0 * lr.below[2] / lr.tested, mode ? "assign" : "greedy", hops[h]);
                        fail = 1;
                    }
                }
            free(x);
        }
    }

    if (want('G'))
    {
        /* G: how weak and how short a sinusoid survives. */
        const double ratios[] = { 3.0, 6.0, 8.0, 10.0, 14.0 };
        const double durs[] = { 0.03, 0.06, 0.12, 0.25, 0.5, 1.0 };
        const int trials = quick ? 4 : 16;
        const double sigma = 0.01, total = 1.2;
        const int n = (int) (total * SR);
        Ctx c;
        ctx_init(&c, BLACKMAN_H, 2049);
        {
            const double floor_pow = c.norm * c.norm * sigma * sigma * c.sum_w2;
            double* x = (double*) malloc((size_t) n * sizeof(double));
            printf("\nG  share of steady sinusoids kept (alpha 0.001, win 2049, hop 512, greedy; %d trials);\n", trials);
            printf("   rows: peak-to-floor ratio, columns: duration\n%9s |", "ratio dB");
            for (size_t d = 0; d < sizeof(durs) / sizeof(durs[0]); ++d)
                printf(" %5.0fms", 1000.0 * durs[d]);
            printf("\n");
            for (size_t r = 0; r < sizeof(ratios) / sizeof(ratios[0]); ++r)
            {
                const double A = sqrt(floor_pow) * pow(10.0, ratios[r] / 20.0);
                printf("%9.0f |", ratios[r]);
                for (size_t d = 0; d < sizeof(durs) / sizeof(durs[0]); ++d)
                {
                    int kept = 0;
                    for (int t = 0; t < trials; ++t)
                    {
                        const double f = 1500.0 + 6000.0 * urand(), ph = 2.0 * M_PI * urand();
                        const int i0 = (int) ((0.5 * (total - durs[d])) * SR), i1 = i0 + (int) (durs[d] * SR);
                        LrStats lr;
                        ATS_SOUND* s;
                        for (int i = 0; i < n; ++i)
                            x[i] = sigma * grand() + ((i >= i0 && i < i1) ? A * cos(ph + 2.0 * M_PI * f * i / SR) : 0.0);
                        memset(&lr, 0, sizeof(lr));
                        lr.alpha = 1.0e-3;
                        s = run_tracker(x, n, 0, 0.0, 2, &lr);
                        if (s != NULL)
                        {
                            /* kept: some partial sounds within a window bin of f
                               at the centre of the burst */
                            const int fc = (int) (0.5 * total * SR / s->frame_size);
                            int hit = 0;
                            for (int p = 0; p < s->partials && !hit; ++p)
                                for (int ff = fc - 1; ff <= fc + 1 && !hit; ++ff)
                                    if (ff >= 0 && ff < s->frames && s->amp[p][ff] > 0.0
                                        && fabs(s->frq[p][ff] - f) < (double) SR / 2049.0)
                                        hit = 1;
                            kept += hit;
                            free_sound(s);
                            free(s);
                        }
                    }
                    printf(" %7.2f", (double) kept / trials);
                }
                printf("\n");
            }
            free(x);
        }
        ctx_free(&c);
    }

    printf(fail ? "\nnoise_track_bench: FAILED\n" : "\nnoise_track_bench: ok\n");
    return fail;
}
