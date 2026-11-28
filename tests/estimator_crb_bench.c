/* Estimator bench: production ATSA per-frame estimators against the Cramer-Rao
 * bound (investigation step 1; reports/ATS mathematical methods survey.md,
 * ranked avenue 2).
 *
 * Each trial builds one analysis frame of
 *     x(t) = A e^{mu t} cos(phi + 2 pi f t + pi c t^2)  [+ neighbour] + noise,
 * t in seconds from the window centre, and runs it through the same calls
 * tracker()'s frame worker makes: make_window, atsa_make_dwindow, the
 * main-lobe gain table, fft, peak_detection (Auger-Flandrin reassignment for
 * frequency, window-gain amplitude) and atsa_ddm_slopes (order-2 DDM chirp
 * rate and amplitude slope). The two FFTs are taken separately here instead
 * of packed into one complex transform; the frame worker's packing is exact
 * up to rounding.
 *
 * The bound is computed numerically: the Fisher information of the model
 * above in white Gaussian noise, over the same N samples, with every
 * component's (ln A, mu, phi, f, c) as unknowns, inverted after diagonal
 * equilibration. It is the bound for any unbiased estimator that uses those N
 * samples, so the windowed estimators are expected to sit a constant factor
 * above it at moderate SNR and to flatten onto their bias floor at high SNR.
 *
 * SNR is per sample, A^2 / (2 sigma^2), for the measured component.
 *
 * Usage: estimator_crb_bench [--csv FILE] [--win N] [--trials T]
 * Exit status checks only the window coefficients and estimator sanity; the
 * window comparison itself is reported, not gated.
 */
#include "atsa.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define MAX_COMP 2
#define NPAR 5 /* ln A, mu, phi, f, c */
#define MLOBE_RES 1025

typedef struct {
    double A, mu, phi, f, c;
} Comp;

typedef struct {
    const char* name;
    double c;          /* Hz/s */
    double mu;         /* nepers/s */
    double neighbour;  /* spacing in bins of sr/N, 0 = none */
} Scenario;

typedef struct {
    int type;
    const char* name;
    int N, fft_size, M_2, first_point;
    double* window;
    double* dwindow;
    double norm;
    double* mlobe;
    int ddm_center; /* report the DDM's centre frequency/amplitude instead */
} WinCtx;

typedef struct {
    int found;
    double f, A, c, mu;
    double misfit;
} Est;

/* --- deterministic RNG ---------------------------------------------------- */
static unsigned long long g_rng = 0x9E3779B97F4A7C15ULL;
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

/* --- window context -------------------------------------------------------- */
static void win_init(WinCtx* w, int type, const char* name, int N, int ddm_center)
{
    w->ddm_center = ddm_center;
    w->type = type;
    w->name = name;
    w->N = N;
    w->fft_size = (int) ppp2((unsigned) (2 * N)); /* tracker(): ppp2(2 * win_size) */
    w->M_2 = (int) floor(((double) N - 1) / 2);
    w->first_point = w->fft_size - w->M_2;
    w->window = make_window(type, N);
    w->dwindow = atsa_make_dwindow(w->window, N);
    w->norm = window_norm(w->window, N);
    w->mlobe = (double*) malloc(MLOBE_RES * sizeof(double));
    build_mainlobe_gain(w->window, N, w->fft_size, w->mlobe, MLOBE_RES);
}

static void win_free(WinCtx* w)
{
    free(w->window);
    free(w->dwindow);
    free(w->mlobe);
}

/* One frame through the production estimators; returns the peak nearest f_true. */
static Est analyse(const WinCtx* w, const double* x, int sr, double f_true)
{
    Est e = { 0, 0, 0, 0, 0, 1.0 };
    const int F = w->fft_size;
    ATS_FFT a, d;
    a.size = d.size = F;
    a.rate = d.rate = sr;
    a.fdr = (double*) calloc((size_t) F, sizeof(double));
    a.fdi = (double*) calloc((size_t) F, sizeof(double));
    d.fdr = (double*) calloc((size_t) F, sizeof(double));
    d.fdi = (double*) calloc((size_t) F, sizeof(double));
    for (int k = 0; k < w->N; ++k)
    {
        const int idx = (k + w->first_point) % F;
        a.fdr[idx] = w->window[k] * x[k];
        d.fdr[idx] = w->dwindow[k] * x[k];
    }
    fft(a.fdr, a.fdi, F, 1);
    fft(d.fdr, d.fdi, F, 1);
    set_mainlobe_gain(w->mlobe, MLOBE_RES);
    int n = 0;
    ATS_PEAK* p = peak_detection(&a, &d, 2, F / 2 - 1, -200.0, w->norm, &n, NULL, NULL);
    set_mainlobe_gain(NULL, 0);
    /* Strongest peak within +-2 bins of the truth. Not the nearest: with a
     * -200 dB floor, sidelobe peaks survive and reassignment pulls their
     * frequency onto the main ridge, so the nearest peak can be a sidelobe. */
    const double bin = (double) sr / (double) w->N;
    double best = 0.0;
    int bi = -1;
    for (int i = 0; i < n; ++i)
        if (fabs(p[i].frq - f_true) < 2.0 * bin && p[i].amp > best)
        {
            best = p[i].amp;
            bi = i;
        }
    if (bi >= 0)
    {
        e.found = 1;
        e.f = p[bi].frq;
        e.A = p[bi].amp;
        ATSA_DDM_EST d;
        atsa_ddm_estimate(x, w->window, w->dwindow, w->N, sr, p[bi].frq, (double) w->M_2, &d);
        e.c = d.frq_slope;
        e.mu = d.amp_slope;
        e.misfit = d.misfit;
        /* Same acceptance rule as ddm_refine() in tracker.c. */
        const double span = (double) w->N / (double) sr;
        if (w->ddm_center && d.ok
            && (fabs(d.amp_slope) * span >= 0.25 || fabs(d.frq_slope) * span * span >= 0.5)
            && d.misfit * (double) w->N / 1024.0 <= 5.0e-3
            && fabs(d.frq - p[bi].frq) <= 0.5 * bin && d.amp > 0.5 * p[bi].amp && d.amp < 2.0 * p[bi].amp)
        {
            e.f = d.frq;
            e.A = d.amp;
        }
    }
    free(p);
    free(a.fdr);
    free(a.fdi);
    free(d.fdr);
    free(d.fdi);
    return e;
}

/* --- Cramer-Rao bound ------------------------------------------------------ */
/* Inverts the symmetric positive-definite n x n matrix m in place
 * (Gauss-Jordan, partial pivoting) after diagonal equilibration. */
static int invert_spd(double* m, int n)
{
    double s[MAX_COMP * NPAR];
    double aug[MAX_COMP * NPAR][2 * MAX_COMP * NPAR];
    for (int i = 0; i < n; ++i)
    {
        if (!(m[i * n + i] > 0.0))
            return 0;
        s[i] = 1.0 / sqrt(m[i * n + i]);
    }
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < 2 * n; ++j)
            aug[i][j] = j < n ? m[i * n + j] * s[i] * s[j] : (j - n == i ? 1.0 : 0.0);
    for (int c = 0; c < n; ++c)
    {
        int piv = c;
        for (int r = c + 1; r < n; ++r)
            if (fabs(aug[r][c]) > fabs(aug[piv][c]))
                piv = r;
        if (fabs(aug[piv][c]) < 1e-300)
            return 0;
        if (piv != c)
            for (int j = 0; j < 2 * n; ++j)
            {
                double t = aug[c][j];
                aug[c][j] = aug[piv][j];
                aug[piv][j] = t;
            }
        const double inv = 1.0 / aug[c][c];
        for (int j = 0; j < 2 * n; ++j)
            aug[c][j] *= inv;
        for (int r = 0; r < n; ++r)
            if (r != c && aug[r][c] != 0.0)
            {
                const double fct = aug[r][c];
                for (int j = 0; j < 2 * n; ++j)
                    aug[r][j] -= fct * aug[c][j];
            }
    }
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j)
            m[i * n + j] = aug[i][n + j] * s[i] * s[j];
    return 1;
}

/* CRB variances (ln A, mu, phi, f, c) of component 0. */
static int crb(const Comp* comp, int ncomp, int N, int M_2, int sr, double sigma, double out[NPAR])
{
    const int n = ncomp * NPAR;
    double F[MAX_COMP * NPAR * MAX_COMP * NPAR];
    double g[MAX_COMP * NPAR];
    memset(F, 0, sizeof F);
    for (int k = 0; k < N; ++k)
    {
        const double t = ((double) k - (double) M_2) / (double) sr;
        for (int q = 0; q < ncomp; ++q)
        {
            const Comp* c = &comp[q];
            const double env = c->A * exp(c->mu * t);
            const double ph = c->phi + 2.0 * M_PI * c->f * t + M_PI * c->c * t * t;
            const double s = env * cos(ph), qd = -env * sin(ph);
            double* gq = g + q * NPAR;
            gq[0] = s;
            gq[1] = t * s;
            gq[2] = qd;
            gq[3] = 2.0 * M_PI * t * qd;
            gq[4] = M_PI * t * t * qd;
        }
        for (int i = 0; i < n; ++i)
            for (int j = 0; j < n; ++j)
                F[i * n + j] += g[i] * g[j];
    }
    for (int i = 0; i < n * n; ++i)
        F[i] /= sigma * sigma;
    if (!invert_spd(F, n))
        return 0;
    for (int i = 0; i < NPAR; ++i)
        out[i] = F[i * n + i];
    return 1;
}

/* --- signal --------------------------------------------------------------- */
static void synth(double* x, const Comp* comp, int ncomp, int N, int M_2, int sr, double sigma)
{
    for (int k = 0; k < N; ++k)
    {
        const double t = ((double) k - (double) M_2) / (double) sr;
        double v = 0.0;
        for (int q = 0; q < ncomp; ++q)
        {
            const Comp* c = &comp[q];
            v += c->A * exp(c->mu * t) * cos(c->phi + 2.0 * M_PI * c->f * t + M_PI * c->c * t * t);
        }
        x[k] = v + (sigma > 0.0 ? sigma * grand() : 0.0);
    }
}

static int setup_trial(const Scenario* sc, int N, int sr, Comp comp[MAX_COMP])
{
    const double bin = (double) sr / (double) N;
    comp[0].A = 1.0;
    comp[0].mu = sc->mu;
    comp[0].c = sc->c;
    comp[0].phi = 2.0 * M_PI * urand();
    comp[0].f = 1000.0 + urand() * bin;
    if (sc->neighbour > 0.0)
    {
        comp[1].A = 1.0;
        comp[1].mu = 0.0;
        comp[1].c = 0.0;
        comp[1].phi = 2.0 * M_PI * urand();
        comp[1].f = comp[0].f + sc->neighbour * bin;
        return 2;
    }
    return 1;
}

/* --- window property checks ---------------------------------------------- */
/* Peak sidelobe level (dB re main lobe) of a window, from a heavily padded FFT. */
static double peak_sidelobe_db(const double* w, int N)
{
    const int F = 1 << 18;
    double* re = (double*) calloc((size_t) F, sizeof(double));
    double* im = (double*) calloc((size_t) F, sizeof(double));
    for (int k = 0; k < N; ++k)
        re[k] = w[k];
    fft(re, im, F, 1);
    const double peak = hypot(re[0], im[0]);
    /* walk down the main lobe to its first minimum, then take the max beyond */
    int k = 1;
    double prev = peak;
    while (k < F / 2)
    {
        const double m = hypot(re[k], im[k]);
        if (m > prev)
            break;
        prev = m;
        ++k;
    }
    double side = 0.0;
    for (; k < F / 2; ++k)
    {
        const double m = hypot(re[k], im[k]);
        if (m > side)
            side = m;
    }
    free(re);
    free(im);
    return 20.0 * log10(side / peak);
}

/* --- main ------------------------------------------------------------------ */
int main(int argc, char** argv)
{
    const char* csv_path = NULL;
    int N = 1025, trials = 200;
    for (int i = 1; i < argc; ++i)
    {
        if (!strcmp(argv[i], "--csv") && i + 1 < argc)
            csv_path = argv[++i];
        else if (!strcmp(argv[i], "--win") && i + 1 < argc)
            N = atoi(argv[++i]) | 1;
        else if (!strcmp(argv[i], "--trials") && i + 1 < argc)
            trials = atoi(argv[++i]);
    }
    const int sr = 44100;
    int failures = 0;

    /* 0, 1: production estimators with each window; 2: Blackman-Harris with
     * the DDM's centre frequency and amplitude (ATSA_DDM_CENTER). */
    enum { NWIN = 3 };
    WinCtx wins[NWIN];
    win_init(&wins[0], BLACKMAN_H, "blackman-harris", N, 0);
    win_init(&wins[1], NUTTALL, "nuttall", N, 0);
    win_init(&wins[2], BLACKMAN_H, "bh + ddm centre", N, 1);

    /* Window coefficient checks (Nuttall 1981; Harris 1978). */
    for (int w = 0; w < 2; ++w)
    {
        const double psl = peak_sidelobe_db(wins[w].window, N);
        const double edge = wins[w].window[0];
        printf("window %-16s endpoint %.3e  peak sidelobe %.2f dB  fft %d\n", wins[w].name, edge, psl,
               wins[w].fft_size);
        const double psl_max = wins[w].type == NUTTALL ? -93.0 : -91.5;
        if (psl > psl_max)
        {
            fprintf(stderr, "FAIL: %s peak sidelobe %.2f dB above %.1f dB\n", wins[w].name, psl, psl_max);
            ++failures;
        }
    }
    if (fabs(wins[1].window[0]) > 1e-12 || fabs(wins[1].window[N - 1]) > 1e-12)
    {
        fprintf(stderr, "FAIL: Nuttall endpoints not zero (%.3e)\n", wins[1].window[0]);
        ++failures;
    }

    const Scenario scen[] = {
        { "stationary", 0.0, 0.0, 0.0 },
        { "chirp 2k", 2000.0, 0.0, 0.0 },
        { "chirp 8k", 8000.0, 0.0, 0.0 },
        { "decay -40", 0.0, -40.0, 0.0 },
        { "chirp 2k + decay -40", 2000.0, -40.0, 0.0 },
        { "neighbour 8 bins", 0.0, 0.0, 8.0 },
        { "neighbour 6 bins", 0.0, 0.0, 6.0 },
        { "neighbour 4 bins", 0.0, 0.0, 4.0 },
        { "neighbour 3 bins", 0.0, 0.0, 3.0 },
        { "neighbour 2 bins", 0.0, 0.0, 2.0 },
    };
    const int nscen = (int) (sizeof scen / sizeof scen[0]);
    const double snrs[] = { -10, 0, 10, 20, 30, 40, 50, 60, 70, 80, 90 };
    const int nsnr = (int) (sizeof snrs / sizeof snrs[0]);

    FILE* csv = csv_path ? fopen(csv_path, "w") : NULL;
    if (csv)
        fprintf(csv, "window,scenario,snr_db,found,rmse_f_hz,crb_f_hz,rmse_c_hz_s,crb_c_hz_s,"
                     "rmse_mu,crb_mu,rmse_a_db,crb_a_db\n");

    double sanity_ratio[NWIN] = { 0, 0, 0 };
    double floor_f[NWIN][16], floor_c[NWIN][16], floor_mu[NWIN][16], floor_a[NWIN][16];

    for (int s = 0; s < nscen; ++s)
    {
        printf("\n== %s (N=%d, %d trials) ==\n", scen[s].name, N, trials);
        printf("%-16s %5s %6s | %10s %6s | %10s %6s | %9s %6s | %8s %6s\n", "window", "SNR", "found", "rmse f Hz",
               "/crb", "rmse c", "/crb", "rmse mu", "/crb", "rmse dB", "/crb");
        for (int w = 0; w < NWIN; ++w)
        {
            const WinCtx* W = &wins[w];
            double* x = (double*) malloc((size_t) N * sizeof(double));

            /* Noise-free bias floor: worst absolute error over offsets/phases. */
            {
                double bf = 0, bc = 0, bm = 0, ba = 0;
                g_rng = 0x1234567ULL + (unsigned long long) s;
                for (int tr = 0; tr < 64; ++tr)
                {
                    Comp comp[MAX_COMP];
                    const int nc = setup_trial(&scen[s], N, sr, comp);
                    synth(x, comp, nc, N, W->M_2, sr, 0.0);
                    const Est e = analyse(W, x, sr, comp[0].f);
                    if (!e.found)
                        continue;
                    bf = fmax(bf, fabs(e.f - comp[0].f));
                    bc = fmax(bc, fabs(e.c - comp[0].c));
                    bm = fmax(bm, fabs(e.mu - comp[0].mu));
                    ba = fmax(ba, fabs(20.0 * log10(e.A / comp[0].A)));
                }
                floor_f[w][s] = bf;
                floor_c[w][s] = bc;
                floor_mu[w][s] = bm;
                floor_a[w][s] = ba;
                printf("%-16s %5s %6s | %10.3e %6s | %10.3e %6s | %9.3e %6s | %8.2e %6s\n", W->name, "inf",
                       "max", bf, "", bc, "", bm, "", ba, "");
            }

            for (int si = 0; si < nsnr; ++si)
            {
                const double snr = pow(10.0, snrs[si] / 10.0);
                const double sigma = 1.0 / sqrt(2.0 * snr);
                double se_f = 0, se_c = 0, se_m = 0, se_a = 0;
                double cv_f = 0, cv_c = 0, cv_m = 0, cv_a = 0;
                int found = 0, counted = 0;
                g_rng = 0xABCDEF01ULL + (unsigned long long) (s * 131 + si); /* same draws for both windows */
                for (int tr = 0; tr < trials; ++tr)
                {
                    Comp comp[MAX_COMP];
                    const int nc = setup_trial(&scen[s], N, sr, comp);
                    synth(x, comp, nc, N, W->M_2, sr, sigma);
                    double v[NPAR];
                    if (!crb(comp, nc, N, W->M_2, sr, sigma, v))
                        continue;
                    ++counted;
                    cv_a += v[0];
                    cv_m += v[1];
                    cv_f += v[3];
                    cv_c += v[4];
                    const Est e = analyse(W, x, sr, comp[0].f);
                    if (!e.found || !(e.A > 0.0))
                        continue;
                    if (getenv("ATS_BENCH_MISFIT") && w == 0)
                        fprintf(stderr, "MISFIT,%s,%.0f,%.6e\n", scen[s].name, snrs[si], e.misfit);
                    ++found;
                    se_f += (e.f - comp[0].f) * (e.f - comp[0].f);
                    se_c += (e.c - comp[0].c) * (e.c - comp[0].c);
                    se_m += (e.mu - comp[0].mu) * (e.mu - comp[0].mu);
                    const double lnr = log(e.A / comp[0].A);
                    se_a += lnr * lnr;
                }
                if (found == 0 || counted == 0)
                {
                    printf("%-16s %5.0f %6d | (no peaks)\n", W->name, snrs[si], found);
                    continue;
                }
                const double dbk = 20.0 / log(10.0);
                const double rf = sqrt(se_f / found), cf = sqrt(cv_f / counted);
                const double rc = sqrt(se_c / found), cc = sqrt(cv_c / counted);
                const double rm = sqrt(se_m / found), cm = sqrt(cv_m / counted);
                const double ra = dbk * sqrt(se_a / found), ca = dbk * sqrt(cv_a / counted);
                printf("%-16s %5.0f %5.0f%% | %10.3e %6.2f | %10.3e %6.2f | %9.3e %6.2f | %8.2e %6.2f\n", W->name,
                       snrs[si], 100.0 * found / trials, rf, rf / cf, rc, rc / cc, rm, rm / cm, ra, ra / ca);
                if (csv)
                    fprintf(csv, "%s,%s,%.0f,%.4f,%.6e,%.6e,%.6e,%.6e,%.6e,%.6e,%.6e,%.6e\n", W->name, scen[s].name,
                            snrs[si], (double) found / trials, rf, cf, rc, cc, rm, cm, ra, ca);
                if (s == 0 && snrs[si] == 30.0)
                {
                    sanity_ratio[w] = rf / cf;
                    if (found < trials)
                    {
                        fprintf(stderr, "FAIL: %s missed the isolated tone at 30 dB (%d/%d)\n", W->name, found,
                                trials);
                        ++failures;
                    }
                }
            }
            free(x);
        }
    }

#define RATIO(a, b) ((b) > 0.0 ? (a) / (b) : 0.0)
    for (int w = 1; w < NWIN; ++w)
    {
        printf("\n== summary: noise-free worst error, %s / blackman-harris ==\n", wins[w].name);
        printf("%-22s %9s %9s %9s %9s\n", "scenario", "freq", "chirp", "amp slope", "amp dB");
        for (int s = 0; s < nscen; ++s)
            printf("%-22s %9.3f %9.3f %9.3f %9.3f\n", scen[s].name, RATIO(floor_f[w][s], floor_f[0][s]),
                   RATIO(floor_c[w][s], floor_c[0][s]), RATIO(floor_mu[w][s], floor_mu[0][s]),
                   RATIO(floor_a[w][s], floor_a[0][s]));
    }
#undef RATIO
    printf("isolated tone at 30 dB, frequency RMSE / CRB: blackman-harris %.2f, nuttall %.2f, ddm centre %.2f\n",
           sanity_ratio[0], sanity_ratio[1], sanity_ratio[2]);

    /* Sanity: a windowed estimator on an isolated stationary tone should be
     * within a small factor of the bound at moderate SNR. A large ratio means
     * the bench or the estimator path is broken, not that a window is worse. */
    for (int w = 0; w < NWIN; ++w)
        if (!(sanity_ratio[w] > 0.9 && sanity_ratio[w] < 4.0))
        {
            fprintf(stderr, "FAIL: %s frequency RMSE/CRB %.2f outside [0.9, 4] at 30 dB\n", wins[w].name,
                    sanity_ratio[w]);
            ++failures;
        }

    if (csv)
        fclose(csv);
    for (int w = 0; w < NWIN; ++w)
        win_free(&wins[w]);
    if (failures)
        return 1;
    printf("ok: estimator CRB bench\n");
    return 0;
}
