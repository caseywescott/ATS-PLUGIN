/* Cluster-fit bench (ATSA_CLUSTER_FIT; step 3 of the path in docs/STATUS.md,
 * 2026-11-27): production peak estimates of components closer than a main
 * lobe, before and after atsa_cluster_fit.
 *
 * Each trial is one analysis frame (Blackman-Harris, N = 2049) of K
 * components `spacing` window bins apart, the i-th `ratio` dB below the
 * (i-1)-th, in white noise, optionally with a common exponential decay or a
 * common chirp. The frame goes through peak_detection (reassigned frequency,
 * window-gain amplitude) and then atsa_cluster_fit. Errors are RMS over the
 * trials in which every component produced its own peak (within 0.9 bins and
 * 12 dB of the truth), in window bins and dB, for the strongest and the
 * weakest component.
 *
 *   found     share of trials with a peak per component
 *   taken     of those, the share the fit accepted (it leaves the rest alone)
 *   before    reassignment and window-gain errors
 *   after     errors after the fit, over all found trials (untouched ones
 *             included), so "after" is what the analysis gets
 *   fit       errors over the taken trials only
 *
 * SNR is per sample for the strongest component, A^2 / (2 sigma^2).
 *
 * A second part covers atsa_doublet_split: pairs that show as one peak (how
 * often it splits them and how well), and how often it splits a single
 * partial (steady, decaying, chirping, with tremolo or vibrato) or a noise
 * peak. Exit status also needs steady equal pairs from 1.25 bins split at
 * least 80% of the time within 0.02 bins, and under 1% false splits.
 *
 * Usage: cluster_fit_bench [--quick] [--seed S]
 * Exit status: steady pairs 2 to 3 bins apart at 40 dB are taken at least
 * 90% of the time and end under 0.005 bins and 0.05 dB where taken; no
 * scenario ends more than 1.5 times worse than it started (plus 0.005 bins /
 * 0.05 dB); an isolated component and harmonics 4 bins apart are not made
 * worse.
 */
#include "atsa.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define SR 44100
#define MLOBE_RES 1025
#define MAXK 8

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

typedef struct {
    int N, F, M_2, first_point, highest_bin;
    double *window, *dwindow, *mlobe, norm;
    ATS_FFT a, d;
    ATSA_CLUSTER_TABLE* tab;
} Ctx;

static void ctx_init(Ctx* c, int type, int N)
{
    c->N = N;
    c->F = (int) ppp2((unsigned) (2 * N));
    c->M_2 = (int) floor(((double) N - 1) / 2);
    c->first_point = c->F - c->M_2;
    c->window = make_window(type, N);
    c->dwindow = atsa_make_dwindow(c->window, N);
    c->norm = window_norm(c->window, N);
    c->mlobe = (double*) malloc(MLOBE_RES * sizeof(double));
    build_mainlobe_gain(c->window, N, c->F, c->mlobe, MLOBE_RES);
    c->highest_bin = (int) floor(20000.0 / ((double) SR / c->F));
    c->a.size = c->d.size = c->F;
    c->a.rate = c->d.rate = SR;
    c->a.fdr = (double*) malloc((size_t) c->F * sizeof(double));
    c->a.fdi = (double*) malloc((size_t) c->F * sizeof(double));
    c->d.fdr = (double*) malloc((size_t) c->F * sizeof(double));
    c->d.fdi = (double*) malloc((size_t) c->F * sizeof(double));
    c->tab = atsa_cluster_table_new(c->window, N);
}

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
    p = peak_detection(&c->a, &c->d, 8, c->highest_bin, -100.0, c->norm, &n, NULL, NULL);
    set_mainlobe_gain(NULL, 0);
    *n_out = n;
    return p;
}

typedef struct {
    const char* name;
    int K;
    double spacing, ratio_db, snr_db, mu, chirp;
} Scenario;

typedef struct {
    double found, taken;
    double f_before[2], f_after[2], a_before[2], a_after[2]; /* strongest, weakest */
    double f_fit[2], a_fit[2];                               /* taken trials only */
} Result;

static Result run(Ctx* c, const Scenario* sc, int trials)
{
    Result r;
    const double wbin = (double) SR / c->N;
    double* x = (double*) malloc((size_t) c->N * sizeof(double));
    double sfb[2] = { 0, 0 }, sfa[2] = { 0, 0 }, sab[2] = { 0, 0 }, saa[2] = { 0, 0 };
    double sff[2] = { 0, 0 }, saf[2] = { 0, 0 };
    int found = 0, taken = 0;
    memset(&r, 0, sizeof(r));
    for (int t = 0; t < trials; ++t)
    {
        double f[MAXK], A[MAXK], ph[MAXK];
        int idx[MAXK], n = 0, ok = 1, changed;
        ATS_PEAK *p, before[MAXK];
        const double sigma = pow(10.0, -sc->snr_db / 20.0) / sqrt(2.0);
        f[0] = 2000.0 + 4000.0 * urand();
        for (int i = 0; i < sc->K; ++i)
        {
            if (i > 0)
                f[i] = f[i - 1] + sc->spacing * wbin;
            A[i] = pow(10.0, -sc->ratio_db * i / 20.0);
            ph[i] = 2.0 * M_PI * urand();
        }
        for (int k = 0; k < c->N; ++k)
        {
            const double tt = (double) (k - c->M_2) / SR;
            double v = sigma * grand();
            for (int i = 0; i < sc->K; ++i)
                v += A[i] * exp(sc->mu * tt) * cos(ph[i] + 2.0 * M_PI * (f[i] * tt + 0.5 * sc->chirp * tt * tt));
            x[k] = v;
        }
        p = frame_peaks(c, x, &n);
        for (int i = 0; i < sc->K && ok; ++i)
        {
            double best = 0.0;
            idx[i] = -1;
            for (int j = 0; j < n; ++j)
                if (fabs(p[j].frq - f[i]) < 0.9 * wbin && p[j].amp > best && p[j].amp > 0.25 * A[i])
                {
                    best = p[j].amp;
                    idx[i] = j;
                }
            if (idx[i] < 0 || (i > 0 && idx[i] == idx[i - 1]))
                ok = 0;
        }
        if (ok)
        {
            const int ends[2] = { 0, sc->K - 1 };
            ++found;
            for (int i = 0; i < sc->K; ++i)
                before[i] = p[idx[i]];
            changed = atsa_cluster_fit(&c->a, c->norm, c->tab, c->N, c->highest_bin, p, n);
            (void) changed;
            const int was_taken = (p[idx[0]].frq != before[0].frq || p[idx[0]].amp != before[0].amp);
            taken += was_taken;
            for (int e = 0; e < 2; ++e)
            {
                const int i = ends[e];
                double d;
                d = (before[i].frq - f[i]) / wbin;
                sfb[e] += d * d;
                d = (p[idx[i]].frq - f[i]) / wbin;
                sfa[e] += d * d;
                d = 20.0 * log10(before[i].amp / A[i]);
                sab[e] += d * d;
                d = 20.0 * log10(p[idx[i]].amp / A[i]);
                saa[e] += d * d;
                if (was_taken)
                {
                    saf[e] += d * d;
                    d = (p[idx[i]].frq - f[i]) / wbin;
                    sff[e] += d * d;
                }
            }
        }
        free(p);
    }
    r.found = (double) found / trials;
    r.taken = found ? (double) taken / found : 0.0;
    for (int e = 0; e < 2; ++e)
        if (found)
        {
            r.f_before[e] = sqrt(sfb[e] / found);
            r.f_after[e] = sqrt(sfa[e] / found);
            r.a_before[e] = sqrt(sab[e] / found);
            r.a_after[e] = sqrt(saa[e] / found);
            if (taken)
            {
                r.f_fit[e] = sqrt(sff[e] / taken);
                r.a_fit[e] = sqrt(saf[e] / taken);
            }
        }
    free(x);
    return r;
}

/* --- doublet split (ATSA_DOUBLET_SPLIT) ------------------------------------- */
typedef struct {
    double merged;   /* share of trials in which the pair shows as one peak */
    double split;    /* of those, the share atsa_doublet_split resolves */
    double f_err[2]; /* RMS frequency error of the two components, bins */
    double a_err[2]; /* RMS amplitude error, dB */
} SplitResult;

static SplitResult run_split(Ctx* c, double spacing, double ratio_db, double snr_db, int trials)
{
    SplitResult r;
    const double wbin = (double) SR / c->N;
    double* x = (double*) malloc((size_t) c->N * sizeof(double));
    double sf[2] = { 0, 0 }, sa[2] = { 0, 0 };
    int merged = 0, split = 0;
    memset(&r, 0, sizeof(r));
    for (int t = 0; t < trials; ++t)
    {
        const double f0 = 2000.0 + 4000.0 * urand(), f1 = f0 + spacing * wbin;
        const double A[2] = { 1.0, pow(10.0, -ratio_db / 20.0) };
        const double ph0 = 2.0 * M_PI * urand(), ph1 = 2.0 * M_PI * urand();
        const double sigma = pow(10.0, -snr_db / 20.0) / sqrt(2.0);
        int n = 0, near = 0, n0;
        ATS_PEAK* p;
        for (int k = 0; k < c->N; ++k)
        {
            const double tt = (double) (k - c->M_2) / SR;
            x[k] = sigma * grand() + A[0] * cos(ph0 + 2.0 * M_PI * f0 * tt) + A[1] * cos(ph1 + 2.0 * M_PI * f1 * tt);
        }
        p = frame_peaks(c, x, &n);
        for (int j = 0; j < n; ++j)
            if (p[j].frq > f0 - 2.0 * wbin && p[j].frq < f1 + 2.0 * wbin && p[j].amp > 0.1 * A[1])
                ++near;
        if (near == 1)
        {
            ++merged;
            n0 = n;
            if (atsa_doublet_split(&c->a, c->norm, c->tab, c->N, c->highest_bin, &p, &n) > 0 && n == n0 + 1)
            {
                /* the two components nearest the truth */
                const double ft[2] = { f0, f1 };
                int ok = 1;
                double ef[2], ea[2];
                for (int e = 0; e < 2 && ok; ++e)
                {
                    int bi = -1;
                    double bd = 0.5 * wbin;
                    for (int j = 0; j < n; ++j)
                        if (fabs(p[j].frq - ft[e]) < bd && p[j].amp > 0.1 * A[1])
                        {
                            bd = fabs(p[j].frq - ft[e]);
                            bi = j;
                        }
                    if (bi < 0)
                        ok = 0;
                    else
                    {
                        ef[e] = (p[bi].frq - ft[e]) / wbin;
                        ea[e] = 20.0 * log10(p[bi].amp / A[e]);
                    }
                }
                if (ok)
                {
                    ++split;
                    for (int e = 0; e < 2; ++e)
                    {
                        sf[e] += ef[e] * ef[e];
                        sa[e] += ea[e] * ea[e];
                    }
                }
            }
        }
        free(p);
    }
    r.merged = (double) merged / trials;
    r.split = merged ? (double) split / merged : 0.0;
    for (int e = 0; e < 2; ++e)
        if (split)
        {
            r.f_err[e] = sqrt(sf[e] / split);
            r.a_err[e] = sqrt(sa[e] / split);
        }
    free(x);
    return r;
}

/* Share of single partials (or, kind 6, of noise peaks) that get split.
 * kind: 0 steady, 1 decay -20 Np/s, 2 chirp 500 Hz/s, 3 chirp 2 kHz/s,
 * 4 tremolo 5 Hz 30%, 5 vibrato 6 Hz +-1%, 6 noise only, 7 vibrato 5 Hz of
 * 0.3 to 1.5 window bins with a 50 ms linear attack somewhere in the frame. */
static double false_split(Ctx* c, int kind, double snr_db, int trials)
{
    double* x = (double*) malloc((size_t) c->N * sizeof(double));
    long tried = 0, split = 0;
    for (int t = 0; t < trials; ++t)
    {
        const double f0 = 2000.0 + 4000.0 * urand(), ph = 2.0 * M_PI * urand(), mph = 2.0 * M_PI * urand();
        const double sigma = kind == 6 ? 0.1 : pow(10.0, -snr_db / 20.0) / sqrt(2.0);
        int n = 0, n0;
        ATS_PEAK* p;
        for (int k = 0; k < c->N; ++k)
        {
            const double tt = (double) (k - c->M_2) / SR;
            double a = 1.0, phase = 2.0 * M_PI * f0 * tt;
            if (kind == 1)
                a = exp(-20.0 * tt);
            if (kind == 2)
                phase += M_PI * 500.0 * tt * tt;
            if (kind == 3)
                phase += M_PI * 2000.0 * tt * tt;
            if (kind == 4)
                a = 1.0 + 0.3 * sin(2.0 * M_PI * 5.0 * tt + mph);
            if (kind == 5)
                phase -= 0.01 * f0 / 6.0 * cos(2.0 * M_PI * 6.0 * tt + mph);
            if (kind == 7)
            {
                const double t0 = ((double) c->N / SR) * (mph / (2.0 * M_PI) - 0.5); /* attack start */
                /* deviation of 0.3 to 1.5 window bins: the range in which the
                   carrier and one side band pass for a steady pair */
                const double dev = (0.3 + 1.2 * (0.5 + 0.5 * sin(7.0 * mph))) * (double) SR / c->N;
                phase -= dev / 5.0 * cos(2.0 * M_PI * 5.0 * tt + ph);
                a = tt < t0 ? 0.0 : (tt < t0 + 0.05 ? (tt - t0) / 0.05 : 1.0);
            }
            x[k] = sigma * grand() + (kind == 6 ? 0.0 : a * cos(ph + phase));
        }
        p = frame_peaks(c, x, &n);
        n0 = n;
        if (p != NULL)
        {
            const int s = atsa_doublet_split(&c->a, c->norm, c->tab, c->N, c->highest_bin, &p, &n);
            tried += kind == 6 ? n0 : 1;
            split += s;
        }
        free(p);
    }
    free(x);
    return tried ? (double) split / (double) tried : 0.0;
}

int main(int argc, char** argv)
{
    int quick = 0, fail = 0;
    unsigned long long seed = 20261127ULL;
    for (int i = 1; i < argc; ++i)
    {
        if (!strcmp(argv[i], "--quick"))
            quick = 1;
        else if (!strcmp(argv[i], "--seed") && i + 1 < argc)
            seed = strtoull(argv[++i], NULL, 10);
    }
    g_rng = seed ? seed : 1ULL;
    const int trials = quick ? 60 : 300;
    Ctx c;
    ctx_init(&c, BLACKMAN_H, 2049);
    if (c.tab == NULL)
    {
        printf("FAIL: no kernel table\n");
        return 1;
    }

    const double spacings[] = { 4.0, 3.0, 2.5, 2.0, 1.75 };
    const struct { const char* name; double mu, chirp; } mods[] = {
        { "steady", 0.0, 0.0 }, { "decay -20 Np/s", -20.0, 0.0 }, { "chirp 500 Hz/s", 0.0, 500.0 },
        { "chirp 2 kHz/s", 0.0, 2000.0 } };
    const double snrs[] = { 60.0, 40.0, 20.0 };
    printf("%-15s %2s %5s %6s %4s | %5s %5s | %-41s | %-41s\n", "modulation", "K", "space", "ratio", "snr", "found",
           "taken", "frequency error, bins", "amplitude error, dB");
    printf("%-15s %2s %5s %6s %4s | %5s %5s | %6s %6s %6s %6s %6s %6s | %6s %6s %6s %6s %6s %6s\n", "", "", "bins", "dB",
           "dB", "", "", "top", "after", "fit", "weak", "after", "fit", "top", "after", "fit", "weak", "after", "fit");
    for (size_t m = 0; m < 4; ++m)
        for (size_t s = 0; s < 3; ++s)
            for (int ratio = 0; ratio <= 12; ratio += 12)
                for (int K = 2; K <= 3; ++K)
                    for (size_t sp = 0; sp < 5; ++sp)
                    {
                        Scenario sc;
                        Result r;
                        if (K == 3 && (ratio != 0 || snrs[s] != 40.0))
                            continue;
                        if (quick && (snrs[s] != 40.0 || K == 3))
                            continue;
                        sc.name = mods[m].name;
                        sc.K = K;
                        sc.spacing = spacings[sp];
                        sc.ratio_db = ratio;
                        sc.snr_db = snrs[s];
                        sc.mu = mods[m].mu;
                        sc.chirp = mods[m].chirp;
                        r = run(&c, &sc, trials);
                        printf("%-15s %2d %5.2f %6d %4.0f | %5.2f %5.2f | %6.4f %6.4f %6.4f %6.4f %6.4f %6.4f | %6.3f %6.3f %6.3f %6.3f %6.3f %6.3f\n",
                               sc.name, K, sc.spacing, ratio, sc.snr_db, r.found, r.taken, r.f_before[0], r.f_after[0],
                               r.f_fit[0], r.f_before[1], r.f_after[1], r.f_fit[1], r.a_before[0], r.a_after[0],
                               r.a_fit[0], r.a_before[1], r.a_after[1], r.a_fit[1]);
                        if (r.found < 0.05)
                            continue;
                        for (int e = 0; e < 2; ++e)
                            if (r.f_after[e] > 1.5 * r.f_before[e] + 0.005 || r.a_after[e] > 1.5 * r.a_before[e] + 0.05)
                            {
                                printf("FAIL: worse after the fit\n");
                                fail = 1;
                            }
                        if (m == 0 && K == 2 && ratio == 0 && snrs[s] == 40.0 && sc.spacing >= 2.0 && sc.spacing <= 3.0
                            && (r.taken < 0.9 || r.f_fit[0] > 0.005 || r.a_fit[0] > 0.05))
                        {
                            printf("FAIL: steady pair not resolved\n");
                            fail = 1;
                        }
                    }
    {
        /* controls: an isolated component, and harmonics 4 bins apart */
        Scenario one = { "isolated", 1, 0.0, 0.0, 40.0, 0.0, 0.0 };
        Scenario harm = { "harmonics", 8, 4.0, 3.0, 40.0, 0.0, 0.0 };
        Result r = run(&c, &one, trials);
        printf("%-15s %2d %5s %6s %4.0f | %5.2f %5.2f | %6.4f %6.4f %6s %6s | %6.3f %6.3f\n", "isolated", 1, "-", "-", 40.0,
               r.found, r.taken, r.f_before[0], r.f_after[0], "", "", r.a_before[0], r.a_after[0]);
        if (r.f_after[0] > r.f_before[0] + 1e-9 || r.a_after[0] > r.a_before[0] + 1e-9)
        {
            printf("FAIL: isolated component changed for the worse\n");
            fail = 1;
        }
        r = run(&c, &harm, trials);
        printf("%-15s %2d %5.2f %6d %4.0f | %5.2f %5.2f | %6.4f %6.4f %6.4f %6.4f | %6.3f %6.3f %6.3f %6.3f\n", "harmonics",
               8, 4.0, 3, 40.0, r.found, r.taken, r.f_before[0], r.f_after[0], r.f_before[1], r.f_after[1], r.a_before[0],
               r.a_after[0], r.a_before[1], r.a_after[1]);
        for (int e = 0; e < 2; ++e)
            if (r.f_after[e] > 1.5 * r.f_before[e] + 0.002 || r.a_after[e] > 1.5 * r.a_before[e] + 0.02)
            {
                printf("FAIL: harmonics 4 bins apart made worse\n");
                fail = 1;
            }
    }
    {
        const double sp[] = { 2.0, 1.75, 1.5, 1.25, 1.0, 0.75 };
        const double ratios[] = { 0.0, 6.0, 12.0 };
        const double snrs2[] = { 60.0, 40.0, 20.0 };
        const char* kinds[] = { "steady", "decay -20 Np/s", "chirp 500 Hz/s", "chirp 2 kHz/s", "tremolo 5 Hz 30%",
                                "vibrato 6 Hz 1%", "noise peaks", "vibrato + attack" };
        Ctx c2;
        ctx_init(&c2, BLACKMAN_H, 4097); /* long window: half a vibrato cycle fits */
        printf("\nDoublet split: pairs that show as one peak\n");
        printf("%5s %6s %4s | %6s %6s | %8s %8s | %8s %8s\n", "space", "ratio", "snr", "merged", "split", "f lo", "f hi",
               "amp lo", "amp hi");
        for (size_t s = 0; s < 3; ++s)
            for (size_t r = 0; r < 3; ++r)
                for (size_t i = 0; i < 6; ++i)
                {
                    SplitResult q;
                    if (quick && (snrs2[s] != 40.0 || ratios[r] == 6.0))
                        continue;
                    q = run_split(&c, sp[i], ratios[r], snrs2[s], trials);
                    printf("%5.2f %6.0f %4.0f | %6.2f %6.2f | %8.4f %8.4f | %8.3f %8.3f\n", sp[i], ratios[r], snrs2[s],
                           q.merged, q.split, q.f_err[0], q.f_err[1], q.a_err[0], q.a_err[1]);
                    if (snrs2[s] == 40.0 && ratios[r] == 0.0 && sp[i] >= 1.25 && q.merged > 0.1
                        && (q.split < 0.8 || q.f_err[0] > 0.02 || q.f_err[1] > 0.02))
                    {
                        printf("FAIL: steady equal doublet not split\n");
                        fail = 1;
                    }
                }
        printf("\nFalse splits: share of single partials (of peaks, for noise) split in two\n");
        for (int wi = 0; wi < 2; ++wi)
            for (int k = 0; k < 8; ++k)
            {
                Ctx* cc = wi ? &c2 : &c;
                const double a = false_split(cc, k, 60.0, trials), b = false_split(cc, k, 40.0, trials),
                             d = false_split(cc, k, 20.0, trials);
                printf("N %4d %-18s  60 dB %.4f   40 dB %.4f   20 dB %.4f\n", cc->N, kinds[k], a, b, d);
                if (a > 0.01 || b > 0.01 || d > 0.01)
                {
                    printf("FAIL: more than 1%% false splits\n");
                    fail = 1;
                }
            }
    }
    printf(fail ? "\ncluster_fit_bench: FAILED\n" : "\ncluster_fit_bench: ok\n");
    return fail;
}
