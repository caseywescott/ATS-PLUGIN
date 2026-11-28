/* Tracker bench: the production peak matcher on reference partials with
 * seeded damage (investigation step 1; reports/ATS mathematical methods
 * survey.md, ranked avenue 1).
 *
 * Reference partials are written straight into per-frame peak lists (no
 * FFT), then damaged: frequency/amplitude jitter, missed peaks and spurious
 * peaks. SMR is evaluated per frame with evaluate_smr, as the analysis stage
 * does, and the lists go through atsa_track_frames, which is the code
 * tracker() runs. optimize_sound (minimum segment length, gap filling) is not
 * applied, so this scores the matcher alone (except that the assignment
 * matcher drops tracks too short and quiet for trim_partials to keep).
 *
 * Scores, over every real (amp > 0) output peak:
 *   link precision  successive peaks of one output track that come from the
 *                   same reference partial, over the successive pairs with at
 *                   least one reference end (spurious-to-spurious links are
 *                   junk tracks, counted separately);
 *   link recall     those correct links over the successive detected peaks of
 *                   each reference partial (the links a perfect matcher makes);
 *   fragmentation   mean number of output tracks a reference partial is
 *                   split across (1 is ideal);
 *   purity          over output tracks holding reference peaks, the
 *                   length-weighted share of peaks from the dominant partial;
 *   spurious kept   share of spurious peaks placed in an output track that
 *                   also holds reference peaks;
 *   junk links      spurious-to-spurious links per frame (pruned later by
 *                   optimize_sound, not a matcher error on real partials).
 *
 * Each case runs through the greedy matcher (tracker_mode 0, the default) and
 * the slope-aware assignment matcher (tracker_mode 1, ATSA_ASSIGN_TRACKER).
 *
 * Usage: tracker_bench [--csv FILE] [--seed S]
 */
#include "atsa.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define FRAMES 300
#define MAX_TRUTH 64
#define HOP_S (256.0 / 44100.0) /* 5.8 ms frame period */

typedef struct {
    int n;
    double frq[MAX_TRUTH][FRAMES]; /* 0 = not sounding */
    double amp[MAX_TRUTH][FRAMES];
    double slope[MAX_TRUTH][FRAMES]; /* Hz/s */
} Truth;

typedef struct {
    const char* name;
    double jitter_rel; /* frequency jitter, relative sd */
    double jitter_db;  /* amplitude jitter, dB sd */
    double miss;       /* probability a reference peak is dropped */
    double spurious;   /* mean spurious peaks per frame */
} Damage;

typedef struct {
    double precision, recall, fragmentation, purity, spurious_kept, junk_per_frame;
    int tracks;
} Score;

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
static int poisson(double lambda)
{
    const double L = exp(-lambda);
    int k = 0;
    double p = 1.0;
    do
    {
        ++k;
        p *= urand();
    } while (p > L);
    return k - 1;
}

/* --- reference scenarios -------------------------------------------------- */
static void set_point(Truth* t, int i, int f, double frq, double amp, double slope)
{
    t->frq[i][f] = frq;
    t->amp[i][f] = amp;
    t->slope[i][f] = slope;
}

/* 20 harmonics of 220 Hz with 6 Hz, 1% vibrato and 1/h amplitudes. At h = 20
 * the partial moves up to ~10 Hz per frame against 220 Hz spacing. */
static void scen_vibrato(Truth* t)
{
    memset(t, 0, sizeof *t);
    t->n = 20;
    for (int f = 0; f < FRAMES; ++f)
    {
        const double s = f * HOP_S;
        const double f0 = 220.0 * (1.0 + 0.01 * sin(2.0 * M_PI * 6.0 * s));
        const double df0 = 220.0 * 0.01 * 2.0 * M_PI * 6.0 * cos(2.0 * M_PI * 6.0 * s);
        for (int h = 1; h <= t->n; ++h)
            set_point(t, h - 1, f, h * f0, 0.3 / h, h * df0);
    }
}

/* Two glides crossing at 1 kHz (500 -> 1500 Hz and back down) between two
 * steady partials. */
static void scen_crossing(Truth* t)
{
    memset(t, 0, sizeof *t);
    t->n = 4;
    const double dur = FRAMES * HOP_S;
    for (int f = 0; f < FRAMES; ++f)
    {
        const double u = (double) f / (FRAMES - 1);
        set_point(t, 0, f, 500.0 + 1000.0 * u, 0.2, 1000.0 / dur);
        set_point(t, 1, f, 1500.0 - 1000.0 * u, 0.15, -1000.0 / dur);
        set_point(t, 2, f, 300.0, 0.1, 0.0);
        set_point(t, 3, f, 2500.0, 0.1, 0.0);
    }
}

/* Pairs 3% apart, inside the matcher's +-5% search window, with independent
 * slow amplitude modulation. */
static void scen_close(Truth* t)
{
    memset(t, 0, sizeof *t);
    t->n = 6;
    const double base[3] = { 600.0, 1700.0, 4100.0 };
    for (int f = 0; f < FRAMES; ++f)
    {
        const double s = f * HOP_S;
        for (int p = 0; p < 3; ++p)
        {
            set_point(t, 2 * p, f, base[p], 0.2 * (1.0 + 0.5 * sin(2.0 * M_PI * 1.3 * s + p)), 0.0);
            set_point(t, 2 * p + 1, f, base[p] * 1.03, 0.2 * (1.0 + 0.5 * sin(2.0 * M_PI * 1.7 * s + 2 * p)), 0.0);
        }
    }
}

/* Partials with random frequency (log-uniform 150 Hz - 8 kHz), random birth
 * and death, slow drift. `min_ratio` > 1 keeps every pair at least that ratio
 * apart (drift stays under 3%), so with 1.15 no two partials ever share the
 * matcher's +-5% search window; 1.0 allows arbitrary crowding. */
static void scen_births_n(Truth* t, int n, double min_ratio, double drift_range)
{
    memset(t, 0, sizeof *t);
    t->n = n;
    double f0s[MAX_TRUTH];
    for (int i = 0; i < t->n; ++i)
    {
        double f0;
        int ok;
        do
        {
            f0 = 150.0 * pow(8000.0 / 150.0, urand());
            ok = 1;
            for (int j = 0; j < i; ++j)
                if (fmax(f0, f0s[j]) / fmin(f0, f0s[j]) < min_ratio)
                    ok = 0;
        } while (!ok);
        f0s[i] = f0;
        const int on = (int) (urand() * FRAMES * 0.7);
        const int len = 20 + (int) (urand() * (FRAMES - on - 20));
        const double drift = (urand() - 0.5) * drift_range; /* relative per frame */
        const double amp = 0.02 + 0.2 * urand();
        for (int f = on; f < on + len && f < FRAMES; ++f)
        {
            const double frq = f0 * pow(1.0 + drift, f - on);
            set_point(t, i, f, frq, amp, frq * log(1.0 + drift) / HOP_S);
        }
    }
}
static void scen_births(Truth* t) { scen_births_n(t, 20, 1.15, 0.0002); }
static void scen_dense(Truth* t) { scen_births_n(t, 40, 1.0, 0.002); }

/* --- run one case ----------------------------------------------------------- */
typedef struct {
    double frq;
    int id; /* reference partial, -1 = spurious */
} Tag;

static int tag_of(const Tag* tags, int n, double frq)
{
    for (int i = 0; i < n; ++i)
        if (tags[i].frq == frq)
            return tags[i].id;
    return -2; /* not found: should not happen */
}

static Score run_case(const Truth* t, const Damage* d, unsigned long long seed, int mode)
{
    g_rng = seed;
    ATS_PEAK* frame_peaks[FRAMES];
    int frame_n[FRAMES];
    Tag* tags[FRAMES];
    int ntags[FRAMES];
    int truth_detected[MAX_TRUTH][FRAMES];
    memset(truth_detected, 0, sizeof truth_detected);
    int spurious_total = 0;

    for (int f = 0; f < FRAMES; ++f)
    {
        frame_peaks[f] = NULL;
        frame_n[f] = 0;
        tags[f] = (Tag*) malloc(sizeof(Tag) * (MAX_TRUTH + 64));
        ntags[f] = 0;
        for (int i = 0; i < t->n; ++i)
        {
            if (!(t->frq[i][f] > 0.0) || urand() < d->miss)
                continue;
            ATS_PEAK p;
            memset(&p, 0, sizeof p);
            p.frq = t->frq[i][f] * (1.0 + d->jitter_rel * grand());
            p.amp = t->amp[i][f] * pow(10.0, d->jitter_db * grand() / 20.0);
            p.pha = 2.0 * M_PI * urand();
            p.frq_slope = t->slope[i][f];
            p.track = -1;
            frame_peaks[f] = push_peak(&p, frame_peaks[f], &frame_n[f]);
            tags[f][ntags[f]].frq = p.frq;
            tags[f][ntags[f]++].id = i;
            truth_detected[i][f] = 1;
        }
        const int ns = d->spurious > 0.0 ? poisson(d->spurious) : 0;
        for (int k = 0; k < ns && ntags[f] < MAX_TRUTH + 64; ++k)
        {
            ATS_PEAK p;
            memset(&p, 0, sizeof p);
            p.frq = 100.0 * pow(100.0, urand());
            p.amp = 0.3 * pow(10.0, -(20.0 + 20.0 * urand()) / 20.0);
            p.pha = 2.0 * M_PI * urand();
            p.track = -1;
            frame_peaks[f] = push_peak(&p, frame_peaks[f], &frame_n[f]);
            tags[f][ntags[f]].frq = p.frq;
            tags[f][ntags[f]++].id = -1;
            ++spurious_total;
        }
        if (frame_peaks[f] != NULL)
            evaluate_smr(frame_peaks[f], frame_n[f]);
    }

    ANARGS a;
    memset(&a, 0, sizeof a);
    a.frames = FRAMES;
    a.track_len = ATSA_TRKLEN;
    a.last_peak_cont = ATSA_LPKCONT;
    a.freq_dev = ATSA_FREQDEV;
    a.SMR_cont = ATSA_SMRCONT;
    a.srate = 44100;
    a.hop_smp = 256; /* HOP_S */
    a.tracker_mode = mode;
    /* production trimming thresholds: the assignment matcher drops tracks
       trim_partials would remove (the greedy matcher ignores these fields) */
    a.min_seg_len = ATSA_MSEGLEN;
    a.min_seg_SMR = ATSA_MSEGSMR;
    ATS_FRAME* ana = (ATS_FRAME*) calloc(FRAMES, sizeof(ATS_FRAME));
    const int ntracks = atsa_track_frames(&a, frame_peaks, frame_n, ana);

    /* Per output track: last real peak's reference id, and counts per id. */
    int* last_id = (int*) malloc(sizeof(int) * (size_t) ntracks);
    int* has_last = (int*) calloc((size_t) ntracks, sizeof(int));
    int* count = (int*) calloc((size_t) ntracks * (MAX_TRUTH + 1), sizeof(int)); /* id+1, 0 = spurious */
    long out_links = 0, correct = 0, junk = 0;
    /* fragmentation: which output tracks each reference partial lands in */
    unsigned char* seen = (unsigned char*) calloc((size_t) MAX_TRUTH * (size_t) ntracks, 1);
    int bad_tags = 0;

    for (int f = 0; f < FRAMES; ++f)
        for (int k = 0; k < ana[f].n_peaks; ++k)
        {
            const ATS_PEAK* p = &ana[f].peaks[k];
            if (!(p->amp > 0.0) || p->track < 0 || p->track >= ntracks)
                continue;
            const int id = tag_of(tags[f], ntags[f], p->frq);
            if (id == -2)
            {
                ++bad_tags;
                continue;
            }
            const int tr = p->track;
            if (has_last[tr])
            {
                if (id < 0 && last_id[tr] < 0)
                    ++junk;
                else
                {
                    ++out_links;
                    if (id >= 0 && last_id[tr] == id)
                        ++correct;
                }
            }
            has_last[tr] = 1;
            last_id[tr] = id;
            count[(size_t) tr * (MAX_TRUTH + 1) + (size_t) (id + 1)]++;
            if (id >= 0)
                seen[(size_t) id * (size_t) ntracks + (size_t) tr] = 1;
        }

    long true_links = 0;
    double frag_sum = 0.0;
    int frag_n = 0;
    for (int i = 0; i < t->n; ++i)
    {
        int det = 0;
        for (int f = 0; f < FRAMES; ++f)
            det += truth_detected[i][f];
        if (det > 0)
            true_links += det - 1;
        int parts = 0;
        for (int tr = 0; tr < ntracks; ++tr)
            parts += seen[(size_t) i * (size_t) ntracks + (size_t) tr];
        if (parts > 0)
        {
            frag_sum += parts;
            ++frag_n;
        }
    }

    long pure = 0, total = 0, spurious_kept = 0;
    for (int tr = 0; tr < ntracks; ++tr)
    {
        const int* c = count + (size_t) tr * (MAX_TRUTH + 1);
        int best = 0, sum = 0, ref = 0;
        for (int j = 0; j <= MAX_TRUTH; ++j)
        {
            sum += c[j];
            if (j > 0)
            {
                ref += c[j];
                if (c[j] > best)
                    best = c[j];
            }
        }
        if (sum < 2 || ref == 0) /* junk-only tracks are scored as junk links */
            continue;
        pure += best;
        total += sum;
        spurious_kept += c[0];
    }

    Score s;
    s.precision = out_links > 0 ? (double) correct / (double) out_links : 1.0;
    s.recall = true_links > 0 ? (double) correct / (double) true_links : 1.0;
    s.fragmentation = frag_n > 0 ? frag_sum / frag_n : 0.0;
    s.purity = total > 0 ? (double) pure / (double) total : 1.0;
    s.spurious_kept = spurious_total > 0 ? (double) spurious_kept / (double) spurious_total : 0.0;
    s.junk_per_frame = (double) junk / FRAMES;
    s.tracks = ntracks;
    if (bad_tags)
        fprintf(stderr, "warning: %d output peaks had no reference tag\n", bad_tags);

    for (int f = 0; f < FRAMES; ++f)
    {
        free(ana[f].peaks);
        free(tags[f]);
    }
    free(ana);
    free(last_id);
    free(has_last);
    free(count);
    free(seen);
    return s;
}

int main(int argc, char** argv)
{
    const char* csv_path = NULL;
    unsigned long long seed = 20261127ULL;
    for (int i = 1; i < argc; ++i)
    {
        if (!strcmp(argv[i], "--csv") && i + 1 < argc)
            csv_path = argv[++i];
        else if (!strcmp(argv[i], "--seed") && i + 1 < argc)
            seed = strtoull(argv[++i], NULL, 10);
    }

    static Truth truth;
    typedef void (*ScenFn)(Truth*);
    const struct {
        const char* name;
        ScenFn fn;
    } scen[] = {
        { "harmonic vibrato", scen_vibrato },
        { "crossing glides", scen_crossing },
        { "close pairs 3%", scen_close },
        { "births and deaths", scen_births },
        { "dense inharmonic", scen_dense },
    };
    const Damage dmg[] = {
        { "clean", 0.0, 0.0, 0.0, 0.0 },
        { "jitter", 0.002, 1.0, 0.0, 0.0 },
        { "miss 10%", 0.0, 0.0, 0.10, 0.0 },
        { "spurious 5/frame", 0.0, 0.0, 0.0, 5.0 },
        { "combined", 0.002, 1.0, 0.10, 5.0 },
    };
    const int nscen = (int) (sizeof scen / sizeof scen[0]);
    const int ndmg = (int) (sizeof dmg / sizeof dmg[0]);

    FILE* csv = csv_path ? fopen(csv_path, "w") : NULL;
    if (csv)
        fprintf(csv, "matcher,scenario,damage,precision,recall,fragmentation,purity,spurious_kept,junk_per_frame,tracks\n");

    printf("ATSA peak matcher (freq_dev %.2f, track_len %d, SMR_cont %.2f), %d frames of %.1f ms\n", ATSA_FREQDEV,
           ATSA_TRKLEN, ATSA_SMRCONT, FRAMES, HOP_S * 1000.0);
    printf("%-6s %-18s %-17s %9s %7s %6s %7s %9s %6s %7s\n", "match", "scenario", "damage", "precision", "recall",
           "frag", "purity", "spur kept", "junk/f", "tracks");
    int failures = 0;
    const char* mname[2] = { "greedy", "assign" };
    for (int s = 0; s < nscen; ++s)
        for (int d = 0; d < ndmg; ++d)
            for (int mode = 0; mode < 2; ++mode)
            {
                g_rng = seed + 7919ULL * (unsigned long long) s; /* reference drawn per scenario */
                scen[s].fn(&truth);
                /* same damage draws for both matchers */
                const Score r = run_case(&truth, &dmg[d], seed * 31ULL + (unsigned long long) (s * 101 + d), mode);
                printf("%-6s %-18s %-17s %9.4f %7.4f %6.2f %7.4f %9.4f %6.2f %7d\n", mname[mode], scen[s].name,
                       dmg[d].name, r.precision, r.recall, r.fragmentation, r.purity, r.spurious_kept,
                       r.junk_per_frame, r.tracks);
                if (csv)
                    fprintf(csv, "%s,%s,%s,%.6f,%.6f,%.4f,%.6f,%.6f,%.4f,%d\n", mname[mode], scen[s].name,
                            dmg[d].name, r.precision, r.recall, r.fragmentation, r.purity, r.spurious_kept,
                            r.junk_per_frame, r.tracks);
                /* Sanity only: on undamaged separated partials any matcher
                 * must link everything. */
                if (d == 0 && s == 3 && !(r.precision > 0.999 && r.recall > 0.999))
                {
                    fprintf(stderr, "FAIL: %s clean births/deaths precision %.4f recall %.4f\n", mname[mode],
                            r.precision, r.recall);
                    ++failures;
                }
            }
    if (csv)
        fclose(csv);
    if (failures)
        return 1;
    printf("ok: tracker bench\n");
    return 0;
}
