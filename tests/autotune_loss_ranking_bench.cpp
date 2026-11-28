// Auto-tune loss ranking bench (investigation step 2; reports/ATS mathematical
// methods survey.md, ranked avenue 3).
//
// A loss is useful to the auto-tune only if it ranks analysis settings the
// way their true model quality ranks them. Each test sound here is built from
// a known model, partial trajectories plus a separate noise signal, so every
// analysis of it can be scored against the truth:
//
//   partial error  energy-weighted over reference partials and frames:
//                  min(1, |cents| / 25) + min(1, |dB| / 6) for the nearest
//                  analysed partial within 100 cents, 2 when none;
//   spurious       share of analysed partial energy more than 100 cents from
//                  every sounding reference partial;
//   noise error    mean over critical bands of |10 log10 (model residual /
//                  reference noise)| for the long-term band spectrum, capped
//                  at 20 dB and divided by 20 (rendered residual, so partial
//                  energy left in the residual counts too).
//
// The true error is their sum. Each analysis is also scored with the
// auto-tune objective under each loss variant, and the bench reports, per
// variant, the Spearman correlation between objective and true error over a
// grid of settings, the regret (true error of the variant's best setting
// minus the best achievable), and the jitter (objective change under a +-1%
// lowest-frequency nudge, relative to the objective's range over the grid).
//
// Usage: autotune_loss_ranking_bench [--quick] [--csv FILE] [--ddm-peaks]
//   --quick: one sound and a 12-setting grid (the ctest sanity run).
//   --ddm-peaks: analyse with AnalysisParams::ddmCenterPeaks
//   (ATSA_DDM_CENTER), for A/B runs against the default.
//   --assign-tracker: analyse with AnalysisParams::assignmentTracker
//   (ATSA_ASSIGN_TRACKER).
//   --write-wav DIR: write each test sound (mono 32-bit float WAV, named after
//   the sound) to DIR and exit.
//   --render DIR: for each test sound, analyse at one setting (lowest 70 Hz,
//   4 cycles, hop 0.25) with the default analysis and with
//   AnalysisParams::trackTest, and write the original plus full,
//   partials-only and residual-only resyntheses of both to DIR; then exit.
//   --gain-db G: scale every test sound (partials, noise and their reference
//   values) by G dB, to check level dependence (ATSA's SMR is partly absolute).
//   --track-test: analyse with AnalysisParams::trackTest (ATSA_TRACK_TEST).
//   --floor-gate DB: analyse with AnalysisParams::peakFloorGateDb
//   (ATSA_PEAK_FLOOR).
//   --cluster-fit: analyse with AnalysisParams::clusterFit (ATSA_CLUSTER_FIT).
//   --doublet-split: analyse with AnalysisParams::doubletSplit
//   --resid-floor: analyse with AnalysisParams::residFloor
//   (ATSA_DOUBLET_SPLIT).
//   --track-lr [--alpha A]: analyse with AnalysisParams::trackLikelihoodTest
//   (ATSA_TRACK_LR) at false-track probability A (default 0.001).
//   --search [--seeds K] [--sound N] [--budget B]: compare
//   the auto-tune's coordinate descent with its Gaussian-process search
//   (AutoTuneSearch) from two starting points; reports the objective reached
//   after half and all of the budget and the true error of the settings
//   chosen. K seeds for the Gaussian-process search (default 10), N limits
//   the run to one sound (0-based).
//   The last column is the mean wall time of one run.
//   --seconds S: length of every test sound (default 1.5).
//   --excerpt SEC: score every grid setting on the first SEC seconds of each
//   sound as well as on all of it, and report how well the excerpt's
//   objective ranks the settings (Spearman against the full objective), and
//   the cost and regret of screening: all settings on the excerpt, then the
//   best quarter on the full sound.
//   --track-features FILE: write per-partial features with a true/false
//   label (energy-weighted majority within 100 cents of a reference partial)
//   for designing a track-level sinusoid test.

#include "AnalysisAutoTune.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <functional>
#include <limits>
#include <numeric>
#include <random>
#include <string>
#include <vector>

using namespace ats;

namespace
{
constexpr int kSr = 44100;
constexpr double kPi = 3.14159265358979323846;

// Overall level of the test sounds (--gain-db); applied to the signal and to
// the reference amplitudes alike.
double g_gain = 1.0;

struct Partial
{
    std::function<double(double)> frq; // Hz at time t
    std::function<double(double)> amp; // linear at time t
};

struct TestSound
{
    std::string name;
    std::vector<Partial> partials;
    std::vector<double> noise;
    std::vector<double> signal;
};

TestSound build(const std::string& name, std::vector<Partial> partials, double seconds, double noiseDb,
                double noiseTilt, unsigned seed)
{
    TestSound s;
    s.name = name;
    s.partials = std::move(partials);
    const auto n = static_cast<std::size_t>(seconds * kSr);
    s.signal.assign(n, 0.0);
    s.noise.assign(n, 0.0);
    for (const auto& p : s.partials)
    {
        double phase = 0.0;
        for (std::size_t i = 0; i < n; ++i)
        {
            const double t = static_cast<double>(i) / kSr;
            s.signal[i] += g_gain * p.amp(t) * std::sin(phase);
            phase += 2.0 * kPi * p.frq(t) / kSr;
        }
    }
    // Coloured Gaussian noise: one-pole lowpass of white noise mixed with white
    // (tilt 0 = white, 1 = fully lowpassed), with a slow swell.
    std::mt19937 rng(seed);
    std::normal_distribution<double> g(0.0, 1.0);
    double lp = 0.0;
    const double level = g_gain * std::pow(10.0, noiseDb / 20.0);
    for (std::size_t i = 0; i < n; ++i)
    {
        const double w = g(rng);
        lp = 0.97 * lp + 0.03 * w;
        const double t = static_cast<double>(i) / kSr;
        const double env = 0.6 + 0.4 * std::sin(2.0 * kPi * 0.7 * t);
        s.noise[i] = level * env * ((1.0 - noiseTilt) * w + noiseTilt * 6.0 * lp);
        s.signal[i] += s.noise[i];
    }
    return s;
}

// Length of every test sound (--seconds); the benches' reference numbers are at 1.5.
double g_seconds = 1.5;

std::vector<TestSound> sounds(bool quick)
{
    std::vector<TestSound> out;
    {
        std::vector<Partial> ps;
        for (int h = 1; h <= 10; ++h)
            ps.push_back({ [h](double t) { return h * 196.0 * (1.0 + 0.007 * std::sin(2.0 * kPi * 5.0 * t)); },
                           [h](double t) { return 0.25 / h * std::min(1.0, t / 0.05) * std::exp(-0.8 * t); } });
        out.push_back(build("harmonic + breath", ps, g_seconds, -38.0, 0.6, 11u));
    }
    if (quick)
        return out;
    {
        const double ratios[] = { 1.0, 2.76, 5.40, 8.93, 13.34 };
        const double decays[] = { 1.2, 2.0, 3.5, 5.0, 7.0 };
        std::vector<Partial> ps;
        for (int k = 0; k < 5; ++k)
        {
            const double f = 300.0 * ratios[k], d = decays[k], a = 0.3 / (1.0 + k);
            ps.push_back({ [f](double) { return f; },
                           [a, d](double t) { return a * std::min(1.0, t / 0.003) * std::exp(-d * t); } });
        }
        out.push_back(build("inharmonic bell", ps, g_seconds, -50.0, 0.2, 22u));
    }
    {
        std::vector<Partial> ps;
        for (const double f0 : { 440.0, 466.16 })
            for (int h = 1; h <= 4; ++h)
                ps.push_back({ [f0, h](double) { return h * f0; },
                               [h, f0](double t) {
                                   return 0.15 / h * (1.0 + 0.3 * std::sin(2.0 * kPi * (f0 > 450 ? 1.1 : 0.8) * t));
                               } });
        out.push_back(build("semitone dyad", ps, g_seconds, -45.0, 0.4, 33u));
    }
    {
        std::vector<Partial> ps;
        for (int h = 1; h <= 5; ++h)
            ps.push_back({ [h](double t) { return h * 523.25 * (1.0 + 0.004 * std::sin(2.0 * kPi * 5.5 * t)); },
                           [h](double t) { return 0.2 / (h * h) * std::min(1.0, t / 0.08); } });
        out.push_back(build("breathy flute", ps, g_seconds, -24.0, 0.1, 44u));
    }
    {
        // Sung-vowel-like: 15 harmonics with 5.5 Hz, +-3% vibrato, so the top
        // harmonics glide at up to ~3.4 kHz/s.
        std::vector<Partial> ps;
        for (int h = 1; h <= 15; ++h)
            ps.push_back({ [h](double t) { return h * 220.0 * (1.0 + 0.03 * std::sin(2.0 * kPi * 5.5 * t)); },
                           [h](double t) { return 0.25 / h * std::min(1.0, t / 0.1); } });
        out.push_back(build("wide vibrato voice", ps, g_seconds, -45.0, 0.5, 55u));
    }
    {
        // Plucked string: harmonic h decays at 3 + 4h nepers/s (up to 51), with
        // slight stiffness inharmonicity.
        std::vector<Partial> ps;
        for (int h = 1; h <= 12; ++h)
        {
            const double f = 147.0 * h * std::sqrt(1.0 + 0.0004 * h * h), d = 3.0 + 4.0 * h;
            ps.push_back({ [f](double) { return f; },
                           [h, d](double t) { return 0.3 / h * std::min(1.0, t / 0.002) * std::exp(-d * t); } });
        }
        out.push_back(build("plucked string", ps, g_seconds, -55.0, 0.3, 66u));
    }
    return out;
}

// Long-term critical-band power spectrum (Hann 2048, hop 512).
std::vector<double> longTermBands(const std::vector<double>& x)
{
    static const double edges[] = { 0.0, 100.0, 200.0, 300.0, 400.0, 510.0, 630.0, 770.0, 920.0,
                                    1080.0, 1270.0, 1480.0, 1720.0, 2000.0, 2320.0, 2700.0, 3150.0,
                                    3700.0, 4400.0, 5300.0, 6400.0, 7700.0, 9500.0, 12000.0, 15500.0, 20000.0 };
    constexpr int bands = 25, n = 2048, hop = 512;
    std::vector<double> out(bands, 0.0), win(n), re(n), im(n);
    for (int i = 0; i < n; ++i)
        win[static_cast<std::size_t>(i)] = 0.5 - 0.5 * std::cos(2.0 * kPi * i / (n - 1));
    for (std::size_t start = 0; start + n <= x.size(); start += hop)
    {
        for (int i = 0; i < n; ++i)
        {
            re[static_cast<std::size_t>(i)] = x[start + static_cast<std::size_t>(i)] * win[static_cast<std::size_t>(i)];
            im[static_cast<std::size_t>(i)] = 0.0;
        }
        fft(re.data(), im.data(), n, 1);
        for (int b = 0; b < bands; ++b)
        {
            const int lo = std::max(1, static_cast<int>(std::ceil(edges[b] * n / kSr)));
            const int hi = std::min(n / 2, static_cast<int>(std::ceil(edges[b + 1] * n / kSr)));
            for (int k = lo; k < hi; ++k)
                out[static_cast<std::size_t>(b)] += re[static_cast<std::size_t>(k)] * re[static_cast<std::size_t>(k)]
                    + im[static_cast<std::size_t>(k)] * im[static_cast<std::size_t>(k)];
        }
    }
    return out;
}

struct Truth
{
    double partial = 0.0, spurious = 0.0, noise = 0.0;
    double total() const { return partial + spurious + noise; }
};

Truth trueError(const TestSound& s, const ATS_SOUND* m, const std::vector<double>& residualRender)
{
    Truth e;
    double wsum = 0.0, esum = 0.0, analysed = 0.0, stray = 0.0;
    for (int f = 0; f < m->frames; ++f)
    {
        const double t = m->partials > 0 ? m->time[0][f] : 0.0;
        double loud = 0.0;
        for (const auto& p : s.partials)
            loud = std::max(loud, g_gain * p.amp(t));
        for (const auto& p : s.partials)
        {
            const double a = g_gain * p.amp(t), fr = p.frq(t);
            if (!(a > loud * 1e-3)) // ignore partials 60 dB below the loudest
                continue;
            double best = 1e9;
            int bp = -1;
            for (int k = 0; k < m->partials; ++k)
                if (m->amp[k][f] > 0.0 && m->frq[k][f] > 0.0)
                {
                    const double c = std::abs(1200.0 * std::log2(m->frq[k][f] / fr));
                    if (c < best)
                    {
                        best = c;
                        bp = k;
                    }
                }
            const double w = a * a;
            double err = 2.0;
            if (bp >= 0 && best < 100.0)
                err = std::min(1.0, best / 25.0) + std::min(1.0, std::abs(20.0 * std::log10(m->amp[bp][f] / a)) / 6.0);
            wsum += w;
            esum += w * err;
        }
        for (int k = 0; k < m->partials; ++k)
        {
            if (!(m->amp[k][f] > 0.0 && m->frq[k][f] > 0.0))
                continue;
            const double w = m->amp[k][f] * m->amp[k][f];
            analysed += w;
            bool near = false;
            for (const auto& p : s.partials)
                if (g_gain * p.amp(t) > loud * 1e-3 && std::abs(1200.0 * std::log2(m->frq[k][f] / p.frq(t))) < 100.0)
                    near = true;
            if (!near)
                stray += w;
        }
    }
    e.partial = wsum > 0.0 ? esum / wsum : 2.0;
    e.spurious = analysed > 0.0 ? stray / analysed : 0.0;
    const auto ref = longTermBands(s.noise);
    const auto mod = longTermBands(residualRender);
    const double refMax = *std::max_element(ref.begin(), ref.end());
    double nsum = 0.0;
    int nb = 0;
    for (std::size_t b = 0; b < ref.size(); ++b)
    {
        if (!(ref[b] > refMax * 1e-4))
            continue;
        const double d = mod[b] > 0.0 ? std::abs(10.0 * std::log10(mod[b] / ref[b])) : 20.0;
        nsum += std::min(20.0, d) / 20.0;
        ++nb;
    }
    e.noise = nb > 0 ? nsum / nb : 0.0;
    return e;
}

struct Terms
{
    bool ok = false;
    double specLog = 0, specCmp = 0, bandIs = 0, whiteness = 0, tonality = 0, parsimony = 0;
    Truth truth;
};

std::vector<double> renderModel(const ATS_SOUND* m, double partialsGain, double residualGain, bool phase)
{
    SynthParams sp;
    sp.sampleRate = kSr;
    sp.partialsGain = partialsGain;
    sp.residualGain = residualGain;
    sp.usePartialsPhase = phase;
    const auto frames = static_cast<std::size_t>(std::ceil(std::max(0.0, m->dur) * kSr)) + 1;
    std::vector<float> out(frames, 0.0f);
    float* ch = out.data();
    AudioBufferView view { &ch, 1, static_cast<std::uint32_t>(frames) };
    const auto st = AtsEngine::render(JobGeneration {}, CancellationToken {}, m, sp, view);
    if (st.status != JobResult<RenderStats>::Status::success || !st.value.finite)
        return {};
    return std::vector<double>(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(st.value.framesWritten));
}

// Mono IEEE-float WAV.
bool writeWav(const std::string& path, const std::vector<double>& x)
{
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f)
        return false;
    const auto u32 = [&](std::uint32_t v) { std::fwrite(&v, 4, 1, f); };
    const auto u16 = [&](std::uint16_t v) { std::fwrite(&v, 2, 1, f); };
    const auto bytes = static_cast<std::uint32_t>(x.size() * 4);
    std::fwrite("RIFF", 1, 4, f);
    u32(36 + bytes);
    std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16);
    u16(3); // IEEE float
    u16(1);
    u32(kSr);
    u32(kSr * 4);
    u16(4);
    u16(32);
    std::fwrite("data", 1, 4, f);
    u32(bytes);
    for (const double v : x)
    {
        const float s = static_cast<float>(v);
        std::fwrite(&s, 4, 1, f);
    }
    return std::fclose(f) == 0;
}

std::FILE* g_features = nullptr;

// Per-partial features over its sounding frames (amp > 0): length, slope
// consistency (RMS over consecutive sounding frames of the frequency change
// not explained by the mean DDM chirp, in bins of the window), frequency
// wobble (RMS of second differences, bins), amplitude roughness (RMS of
// second differences of dB) and mean SMR.
void writeFeatures(const TestSound& s, const AnalysisParams& p, const ATS_SOUND* m)
{
    if (g_features == nullptr)
        return;
    const double bin = static_cast<double>(m->srate) / std::max(1, m->window_size);
    const double dt = static_cast<double>(m->frame_size) / m->srate;
    for (int k = 0; k < m->partials; ++k)
    {
        double energy = 0.0, nearEnergy = 0.0, smr = 0.0, e2 = 0.0, w2 = 0.0, a2 = 0.0;
        int len = 0, ne = 0, nw = 0;
        for (int f = 0; f < m->frames; ++f)
        {
            if (!(m->amp[k][f] > 0.0))
                continue;
            ++len;
            const double w = m->amp[k][f] * m->amp[k][f];
            energy += w;
            smr += m->smr[k][f];
            const double t = m->time[0][f];
            for (const auto& q : s.partials)
                if (std::abs(1200.0 * std::log2(m->frq[k][f] / q.frq(t))) < 100.0 && q.amp(t) > 0.0)
                {
                    nearEnergy += w;
                    break;
                }
            if (f + 1 < m->frames && m->amp[k][f + 1] > 0.0)
            {
                const double e = (m->frq[k][f + 1] - m->frq[k][f]
                                  - 0.5 * (m->frq_slope[k][f] + m->frq_slope[k][f + 1]) * dt) / bin;
                e2 += e * e;
                ++ne;
                if (f + 2 < m->frames && m->amp[k][f + 2] > 0.0)
                {
                    const double d2 = (m->frq[k][f + 2] - 2.0 * m->frq[k][f + 1] + m->frq[k][f]) / bin;
                    const double da = 20.0 * std::log10(m->amp[k][f + 2]) - 40.0 * std::log10(m->amp[k][f + 1])
                        + 20.0 * std::log10(m->amp[k][f]);
                    w2 += d2 * d2;
                    a2 += da * da;
                    ++nw;
                }
            }
        }
        if (len == 0)
            continue;
        std::fprintf(g_features, "%s,%.0f,%d,%.3f,%d,%d,%.6e,%d,%.5f,%.5f,%.4f,%.3f\n", s.name.c_str(), p.lowest_freq,
                     p.win_cycles, p.hop_size, k, nearEnergy > 0.5 * energy ? 1 : 0, energy, len,
                     ne > 0 ? std::sqrt(e2 / ne) : -1.0, nw > 0 ? std::sqrt(w2 / nw) : -1.0,
                     nw > 0 ? std::sqrt(a2 / nw) : -1.0, smr / len);
    }
}

Terms evaluateAll(const TestSound& s, const AnalysisParams& p)
{
    Terms r;
    AnalysisRequest req;
    req.samples = s.signal.data();
    req.sampleCount = s.signal.size();
    req.sampleRate = kSr;
    req.parameters = p;
    auto a = AtsEngine::analyze(JobGeneration {}, CancellationToken {}, req);
    if (a.status != JobResult<AnalysisOutput>::Status::success || !a.value.sound)
        return r;
    const ATS_SOUND* m = a.value.sound.get();
    writeFeatures(s, p, m);
    const auto full = renderModel(m, 1.0, 1.0, false);
    const auto tonal = renderModel(m, 1.0, 0.0, true);
    const auto noise = renderModel(m, 0.0, 1.0, false);
    if (full.empty() || tonal.empty() || noise.empty())
        return r;
    const double* x = s.signal.data();
    const auto n = s.signal.size();
    r.specLog = AnalysisAutoTune::spectralLoss(x, n, full.data(), full.size(), SpectralLossVariant::LogMagnitude);
    r.specCmp = AnalysisAutoTune::spectralLoss(x, n, full.data(), full.size(), SpectralLossVariant::Compressed);
    r.bandIs = AnalysisAutoTune::bandItakuraSaito(x, n, full.data(), full.size(), kSr);
    const auto rn = std::min(n, tonal.size());
    std::vector<double> residual(rn);
    for (std::size_t i = 0; i < rn; ++i)
        residual[i] = x[i] - tonal[i];
    r.whiteness = AnalysisAutoTune::residualWhiteness(residual.data(), rn);
    r.tonality = AnalysisAutoTune::residualTonality(residual.data(), rn, kSr);
    r.parsimony = AnalysisAutoTune::kParsimonyWeight * m->partials / AnalysisAutoTune::kParsimonyReference;
    r.truth = trueError(s, m, noise);
    r.ok = std::isfinite(r.specLog) && std::isfinite(r.specCmp) && std::isfinite(r.bandIs);
    return r;
}

struct Variant
{
    const char* name;
    std::function<double(const Terms&)> score;
};

std::vector<Variant> variants()
{
    const auto base = [](const Terms& t) {
        return t.parsimony + 0.15 * t.whiteness + 0.15 * t.tonality; // AutoTuneRequest defaults
    };
    return {
        { "legacy (current)", [base](const Terms& t) { return t.specLog + base(t); } },
        { "compressed", [base](const Terms& t) { return t.specCmp + base(t); } },
        { "legacy + IS 0.25", [base](const Terms& t) { return t.specLog + base(t) + 0.25 * t.bandIs; } },
        { "compressed + IS 0.25", [base](const Terms& t) { return t.specCmp + base(t) + 0.25 * t.bandIs; } },
        { "compressed + IS 1.0", [base](const Terms& t) { return t.specCmp + base(t) + 1.0 * t.bandIs; } },
        { "term: spectral log", [](const Terms& t) { return t.specLog; } },
        { "term: spectral compressed", [](const Terms& t) { return t.specCmp; } },
        { "term: band IS", [](const Terms& t) { return t.bandIs; } },
        { "term: whiteness", [](const Terms& t) { return t.whiteness; } },
        { "term: tonality", [](const Terms& t) { return t.tonality; } },
    };
}

std::vector<double> ranks(const std::vector<double>& v)
{
    std::vector<std::size_t> idx(v.size());
    std::iota(idx.begin(), idx.end(), 0);
    std::sort(idx.begin(), idx.end(), [&](std::size_t a, std::size_t b) { return v[a] < v[b]; });
    std::vector<double> r(v.size());
    for (std::size_t i = 0; i < idx.size();)
    {
        std::size_t j = i;
        while (j + 1 < idx.size() && v[idx[j + 1]] == v[idx[i]])
            ++j;
        for (std::size_t k = i; k <= j; ++k)
            r[idx[k]] = 0.5 * static_cast<double>(i + j);
        i = j + 1;
    }
    return r;
}

double spearman(const std::vector<double>& a, const std::vector<double>& b)
{
    const auto ra = ranks(a), rb = ranks(b);
    const double n = static_cast<double>(a.size());
    const double ma = std::accumulate(ra.begin(), ra.end(), 0.0) / n;
    const double mb = std::accumulate(rb.begin(), rb.end(), 0.0) / n;
    double sab = 0, saa = 0, sbb = 0;
    for (std::size_t i = 0; i < ra.size(); ++i)
    {
        sab += (ra[i] - ma) * (rb[i] - mb);
        saa += (ra[i] - ma) * (ra[i] - ma);
        sbb += (rb[i] - mb) * (rb[i] - mb);
    }
    return saa > 0 && sbb > 0 ? sab / std::sqrt(saa * sbb) : 0.0;
}
} // namespace

int main(int argc, char** argv)
{
    bool quick = false, ddmPeaks = false, assignTracker = false, trackTest = false;
    double floorGateDb = 0.0, trackAlpha = 0.0;
    bool trackLr = false, clusterFit = false, doubletSplit = false, residFloor = false;
    bool search = false;
    int seeds = 10, onlySound = -1, searchBudget = 40;
    double excerptSeconds = 0.0;
    const char* csvPath = nullptr;
    for (int i = 1; i < argc; ++i)
    {
        if (!std::strcmp(argv[i], "--quick"))
            quick = true;
        else if (!std::strcmp(argv[i], "--csv") && i + 1 < argc)
            csvPath = argv[++i];
        else if (!std::strcmp(argv[i], "--ddm-peaks"))
            ddmPeaks = true;
        else if (!std::strcmp(argv[i], "--assign-tracker"))
            assignTracker = true;
        else if (!std::strcmp(argv[i], "--track-test"))
            trackTest = true;
        else if (!std::strcmp(argv[i], "--floor-gate") && i + 1 < argc)
            floorGateDb = std::atof(argv[++i]);
        else if (!std::strcmp(argv[i], "--track-lr"))
            trackLr = true;
        else if (!std::strcmp(argv[i], "--cluster-fit"))
            clusterFit = true;
        else if (!std::strcmp(argv[i], "--doublet-split"))
            doubletSplit = true;
        else if (!std::strcmp(argv[i], "--resid-floor"))
            residFloor = true;
        else if (!std::strcmp(argv[i], "--search"))
            search = true;
        else if (!std::strcmp(argv[i], "--seeds") && i + 1 < argc)
            seeds = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--sound") && i + 1 < argc)
            onlySound = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--budget") && i + 1 < argc)
            searchBudget = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--seconds") && i + 1 < argc)
            g_seconds = std::atof(argv[++i]);
        else if (!std::strcmp(argv[i], "--excerpt") && i + 1 < argc)
            excerptSeconds = std::atof(argv[++i]);

        else if (!std::strcmp(argv[i], "--alpha") && i + 1 < argc)
            trackAlpha = std::atof(argv[++i]);
        else if (!std::strcmp(argv[i], "--gain-db") && i + 1 < argc)
            g_gain = std::pow(10.0, std::atof(argv[++i]) / 20.0);
        else if (!std::strcmp(argv[i], "--render") && i + 1 < argc)
        {
            const std::string dir = argv[++i];
            for (const auto& s : sounds(false))
            {
                std::string name = s.name;
                for (auto& c : name)
                    if (c == ' ' || c == '+')
                        c = '_';
                bool ok = writeWav(dir + "/" + name + " 0 original.wav", s.signal);
                for (const bool test : { false, true })
                {
                    AnalysisParams p;
                    p.lowest_freq = 70.0;
                    p.win_cycles = 4;
                    p.hop_size = 0.25;
                    p.trackTest = test;
                    AnalysisRequest req;
                    req.samples = s.signal.data();
                    req.sampleCount = s.signal.size();
                    req.sampleRate = kSr;
                    req.parameters = p;
                    auto a = AtsEngine::analyze(JobGeneration {}, CancellationToken {}, req);
                    if (a.status != JobResult<AnalysisOutput>::Status::success || !a.value.sound)
                    {
                        std::fprintf(stderr, "FAIL: %s did not analyse\n", s.name.c_str());
                        return 1;
                    }
                    const ATS_SOUND* m = a.value.sound.get();
                    int sounding = 0;
                    for (int k = 0; k < m->partials; ++k)
                        for (int f = 0; f < m->frames; ++f)
                            if (m->amp[k][f] > 0.0)
                            {
                                ++sounding;
                                break;
                            }
                    const std::string tag = test ? " 2 track test" : " 1 default";
                    ok = ok && writeWav(dir + "/" + name + tag + " full.wav", renderModel(m, 1.0, 1.0, false))
                        && writeWav(dir + "/" + name + tag + " partials.wav", renderModel(m, 1.0, 0.0, true))
                        && writeWav(dir + "/" + name + tag + " residual.wav", renderModel(m, 0.0, 1.0, false));
                    const auto t = trueError(s, m, renderModel(m, 0.0, 1.0, false));
                    std::printf("%-20s %-11s partials %4d  true error %.3f (partial %.3f, spurious %.3f, noise %.3f)\n",
                                s.name.c_str(), test ? "track test" : "default", sounding, t.total(), t.partial,
                                t.spurious, t.noise);
                }
                if (!ok)
                {
                    std::fprintf(stderr, "FAIL: could not write renders for %s\n", s.name.c_str());
                    return 1;
                }
            }
            return 0;
        }
        else if (!std::strcmp(argv[i], "--write-wav") && i + 1 < argc)
        {
            const std::string dir = argv[++i];
            for (const auto& s : sounds(false))
            {
                std::string name = s.name;
                for (auto& c : name)
                    if (c == ' ' || c == '+')
                        c = '_';
                const auto path = dir + "/" + name + ".wav";
                if (!writeWav(path, s.signal))
                {
                    std::fprintf(stderr, "FAIL: could not write %s\n", path.c_str());
                    return 1;
                }
                std::printf("wrote %s\n", path.c_str());
            }
            return 0;
        }
        else if (!std::strcmp(argv[i], "--track-features") && i + 1 < argc)
        {
            g_features = std::fopen(argv[++i], "w");
            if (g_features)
                std::fprintf(g_features, "sound,lowest,cycles,hop,partial,label,energy,length,slope_err_bins,"
                                         "wobble_bins,amp_rough_db,mean_smr\n");
        }
    }

    if (search)
    {
        const auto all = sounds(quick);
        std::printf("auto-tune search: budget %d, %d seeds for the Gaussian-process search\n", searchBudget, seeds);
        std::printf("%-20s %-10s %-9s %10s %10s %10s %10s %8s  %s\n", "sound", "start", "search", "loss@half",
                    "loss@full", "true err", "worst", "seconds", "(mean over seeds; worst = worst seed's final loss)");
        for (std::size_t si = 0; si < all.size(); ++si)
        {
            if (onlySound >= 0 && static_cast<int>(si) != onlySound)
                continue;
            const auto& s = all[si];
            for (int start = 0; start < 2; ++start)
            {
                AnalysisParams p;
                p.ddmCenterPeaks = ddmPeaks;
                p.assignmentTracker = assignTracker;
                p.trackTest = trackTest;
                p.peakFloorGateDb = floorGateDb;
                p.trackLikelihoodTest = trackLr;
                p.clusterFit = clusterFit;
                p.doubletSplit = doubletSplit;
                p.residFloor = residFloor;
                p.trackTestAlpha = trackAlpha;
                if (start == 1)
                {
                    p.lowest_freq = 200.0;
                    p.win_cycles = 2;
                    p.hop_size = 0.125;
                }
                for (int method = 0; method < 2; ++method)
                {
                    const int runs = method == 0 ? 1 : seeds;
                    double half = 0.0, full = 0.0, truth = 0.0, worst = 0.0, seconds = 0.0;
                    int ok = 0;
                    for (int seed = 1; seed <= runs; ++seed)
                    {
                        AutoTuneRequest r;
                        r.samples = s.signal.data();
                        r.sampleCount = s.signal.size();
                        r.sampleRate = kSr;
                        r.start = p;
                        r.budget = searchBudget;
                        r.search = method == 0 ? AutoTuneSearch::CoordinateDescent : AutoTuneSearch::GaussianProcess;
                        r.seed = static_cast<unsigned>(seed);
                        const auto t0 = std::chrono::steady_clock::now();
                        const auto out = AnalysisAutoTune::run(JobGeneration {}, CancellationToken {}, r);
                        seconds += std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
                        if (out.status != JobResult<AutoTuneResult>::Status::success)
                            continue;
                        double atHalf = out.value.initialLoss;
                        for (const auto& step : out.value.history)
                            if (step.evaluation <= searchBudget / 2)
                                atHalf = step.loss;
                        const auto t = evaluateAll(s, out.value.parameters);
                        half += atHalf;
                        full += out.value.loss;
                        truth += t.truth.total();
                        worst = std::max(worst, out.value.loss);
                        ++ok;
                        if (runs == 1 || seed == 1)
                            std::fprintf(stderr, "  %s start %d %s: lowest %.1f highest %.0f cycles %d hop %.3f (%d evaluations)\n",
                                         s.name.c_str(), start, method == 0 ? "descent" : "gp", out.value.parameters.lowest_freq,
                                         out.value.parameters.highest_freq, out.value.parameters.win_cycles,
                                         out.value.parameters.hop_size, out.value.evaluations);
                    }
                    if (ok == 0)
                    {
                        std::fprintf(stderr, "FAIL: %s: auto-tune did not run\n", s.name.c_str());
                        return 1;
                    }
                    std::printf("%-20s %-10s %-9s %10.4f %10.4f %10.4f %10.4f %8.2f\n", s.name.c_str(),
                                start == 0 ? "default" : "200/2/.125", method == 0 ? "descent" : "gp", half / ok, full / ok,
                                truth / ok, worst, seconds / ok);
                    std::fflush(stdout);
                }
            }
        }
        std::printf("ok: auto-tune search bench\n");
        return 0;
    }

    std::vector<AnalysisParams> grid;
    const std::vector<double> lows = quick ? std::vector<double> { 60.0, 150.0 } : std::vector<double> { 40.0, 70.0, 120.0, 200.0 };
    const std::vector<int> cycles = quick ? std::vector<int> { 2, 4 } : std::vector<int> { 2, 3, 4, 6 };
    const std::vector<double> hops = quick ? std::vector<double> { 0.25, 0.5, 0.125 } : std::vector<double> { 0.125, 0.25, 0.5 };
    for (const double lo : lows)
        for (const int c : cycles)
            for (const double h : hops)
            {
                AnalysisParams p;
                p.lowest_freq = lo;
                p.win_cycles = c;
                p.hop_size = h;
                p.ddmCenterPeaks = ddmPeaks;
                p.assignmentTracker = assignTracker;
                p.trackTest = trackTest;
                p.peakFloorGateDb = floorGateDb;
                p.trackLikelihoodTest = trackLr;
                p.clusterFit = clusterFit;
                p.doubletSplit = doubletSplit;
                p.residFloor = residFloor;
                p.trackTestAlpha = trackAlpha;
                grid.push_back(p);
            }

    if (excerptSeconds > 0.0)
    {
        const auto legacy = variants().front().score;
        std::printf("excerpt screening: first %.2f s against the full sound, %zu settings, legacy objective\n",
                    excerptSeconds, grid.size());
        std::printf("%-20s %8s %9s %12s %12s %12s\n", "sound", "spearman", "best kept", "obj regret", "true regret",
                    "full regret");
        double fullSeconds = 0.0;
        for (const auto& s : sounds(quick))
        {
            fullSeconds = static_cast<double>(s.signal.size()) / kSr;
            TestSound cut = s;
            const auto n = std::min(s.signal.size(), static_cast<std::size_t>(excerptSeconds * kSr));
            cut.signal.resize(n);
            cut.noise.resize(std::min(cut.noise.size(), n));
            std::vector<double> full, part, truth;
            for (const auto& p : grid)
            {
                const auto a = evaluateAll(s, p), b = evaluateAll(cut, p);
                if (!a.ok || !b.ok)
                {
                    std::fprintf(stderr, "FAIL: %s: a setting gave no scorable model\n", s.name.c_str());
                    return 1;
                }
                full.push_back(legacy(a));
                part.push_back(legacy(b));
                truth.push_back(a.truth.total());
            }
            // Screening: the best quarter by the excerpt, then the full objective on those.
            std::vector<std::size_t> order(grid.size());
            std::iota(order.begin(), order.end(), 0);
            std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return part[a] < part[b]; });
            const auto keep = std::max<std::size_t>(1, grid.size() / 4);
            const auto bestFull = static_cast<std::size_t>(std::min_element(full.begin(), full.end()) - full.begin());
            const auto bestTrue = *std::min_element(truth.begin(), truth.end());
            std::size_t pick = order[0];
            bool kept = false;
            for (std::size_t i = 0; i < keep; ++i)
            {
                if (full[order[i]] < full[pick])
                    pick = order[i];
                kept = kept || order[i] == bestFull;
            }
            std::printf("%-20s %8.3f %9s %12.4f %12.4f %12.4f\n", s.name.c_str(), spearman(part, full),
                        kept ? "yes" : "no", full[pick] - full[bestFull], truth[pick] - bestTrue,
                        truth[bestFull] - bestTrue);
            std::fflush(stdout);
        }
        std::printf("cost of screening relative to scoring every setting on the full sound: %.2f\n",
                    (fullSeconds > 0.0 ? excerptSeconds / fullSeconds : 1.0) + 0.25);
        std::printf("ok: excerpt screening bench\n");
        return 0;
    }

    const auto vs = variants();
    std::FILE* csv = csvPath ? std::fopen(csvPath, "w") : nullptr;
    if (csv)
        std::fprintf(csv, "sound,lowest,cycles,hop,true_total,true_partial,true_spurious,true_noise,"
                          "spec_log,spec_cmp,band_is,whiteness,tonality,parsimony\n");

    std::vector<double> rhoSum(vs.size(), 0.0), regretSum(vs.size(), 0.0), jitterSum(vs.size(), 0.0);
    int nSounds = 0, failures = 0;
    for (const auto& s : sounds(quick))
    {
        std::vector<Terms> t;
        for (const auto& p : grid)
        {
            t.push_back(evaluateAll(s, p));
            if (!t.back().ok)
            {
                std::fprintf(stderr, "FAIL: %s: setting lowest %.0f cycles %d hop %.3f gave no scorable model\n",
                             s.name.c_str(), p.lowest_freq, p.win_cycles, p.hop_size);
                ++failures;
            }
            if (csv)
            {
                const auto& r = t.back();
                std::fprintf(csv, "%s,%.1f,%d,%.3f,%.5f,%.5f,%.5f,%.5f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f\n",
                             s.name.c_str(), p.lowest_freq, p.win_cycles, p.hop_size, r.truth.total(),
                             r.truth.partial, r.truth.spurious, r.truth.noise, r.specLog, r.specCmp, r.bandIs,
                             r.whiteness, r.tonality, r.parsimony);
            }
        }
        if (failures)
            break;
        std::vector<double> truth;
        for (const auto& r : t)
            truth.push_back(r.truth.total());
        const auto bestTrue = std::min_element(truth.begin(), truth.end()) - truth.begin();
        std::printf("\n== %s: true error %.3f (best: lowest %.0f, cycles %d, hop %.3f) .. %.3f ==\n", s.name.c_str(),
                    truth[static_cast<std::size_t>(bestTrue)], grid[static_cast<std::size_t>(bestTrue)].lowest_freq,
                    grid[static_cast<std::size_t>(bestTrue)].win_cycles, grid[static_cast<std::size_t>(bestTrue)].hop_size,
                    *std::max_element(truth.begin(), truth.end()));

        // Jitter: +-1% lowest-frequency nudge at the true-best setting.
        auto pp = grid[static_cast<std::size_t>(bestTrue)], pm = pp;
        pp.lowest_freq *= 1.01;
        pm.lowest_freq *= 0.99;
        const auto tp = evaluateAll(s, pp), tm = evaluateAll(s, pm);

        std::printf("%-26s %8s %8s %8s  %s\n", "objective", "spearman", "regret", "jitter", "picks");
        for (std::size_t v = 0; v < vs.size(); ++v)
        {
            std::vector<double> score;
            for (const auto& r : t)
                score.push_back(vs[v].score(r));
            const double rho = spearman(score, truth);
            const auto pick = std::min_element(score.begin(), score.end()) - score.begin();
            const double regret = truth[static_cast<std::size_t>(pick)] - truth[static_cast<std::size_t>(bestTrue)];
            const double range = *std::max_element(score.begin(), score.end()) - *std::min_element(score.begin(), score.end());
            const double jitter = range > 0.0 && tp.ok && tm.ok ? std::abs(vs[v].score(tp) - vs[v].score(tm)) / range : 0.0;
            rhoSum[v] += rho;
            regretSum[v] += regret;
            jitterSum[v] += jitter;
            const auto& g = grid[static_cast<std::size_t>(pick)];
            std::printf("%-26s %8.3f %8.3f %8.3f  lowest %.0f cycles %d hop %.3f\n", vs[v].name, rho, regret, jitter,
                        g.lowest_freq, g.win_cycles, g.hop_size);
        }
        ++nSounds;
    }
    if (csv)
        std::fclose(csv);
    if (g_features)
        std::fclose(g_features);
    if (failures)
        return 1;

    std::printf("\n== mean over %d sounds, %zu settings each ==\n", nSounds, grid.size());
    std::printf("%-26s %8s %8s %8s\n", "objective", "spearman", "regret", "jitter");
    for (std::size_t v = 0; v < vs.size(); ++v)
        std::printf("%-26s %8.3f %8.3f %8.3f\n", vs[v].name, rhoSum[v] / nSounds, regretSum[v] / nSounds,
                    jitterSum[v] / nSounds);
    std::printf("ok: auto-tune loss ranking bench\n");
    return 0;
}
