#include "AnalysisAutoTune.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <random>

namespace ats
{
namespace
{
constexpr double kEps = 1.0e-7;
constexpr double kPi = 3.14159265358979323846;

std::vector<double> rmsNormalised(const double* x, std::size_t n)
{
    double sum = 0.0;
    for (std::size_t i = 0; i < n; ++i)
        sum += x[i] * x[i];
    const auto scale = 1.0 / (std::sqrt(n > 0 ? sum / static_cast<double>(n) : 0.0) + kEps);
    std::vector<double> out(x, x + n);
    for (auto& v : out)
        v *= scale;
    return out;
}

enum class Window
{
    Hann,
    FlatTop,
};

// |FFT| of windowed frames; frames x (n/2 + 1).  Hop defaults to n/4.
std::vector<std::vector<double>> stftMagnitudes(const std::vector<double>& signal, int n,
                                                Window kind = Window::Hann, int hopSize = 0)
{
    std::vector<double> x = signal;
    if (x.size() < static_cast<std::size_t>(n))
        x.resize(static_cast<std::size_t>(n), 0.0);
    std::vector<double> window(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i)
    {
        const double a = 2.0 * kPi * i / (n - 1);
        // Flat-top: symmetric five-term window (as MATLAB flattopwin); peak
        // height varies by about 0.01 dB with the bin offset (Heinzel et al.
        // 2002), so leakage does not modulate the loss.
        window[static_cast<std::size_t>(i)] = kind == Window::Hann
            ? 0.5 - 0.5 * std::cos(a)
            : 0.21557895 - 0.41663158 * std::cos(a) + 0.277263158 * std::cos(2.0 * a)
                - 0.083578947 * std::cos(3.0 * a) + 0.006947368 * std::cos(4.0 * a);
    }
    std::vector<std::vector<double>> frames;
    std::vector<double> re(static_cast<std::size_t>(n)), im(static_cast<std::size_t>(n));
    const auto hop = static_cast<std::size_t>(hopSize > 0 ? hopSize : n / 4);
    for (std::size_t start = 0; start + static_cast<std::size_t>(n) <= x.size(); start += hop)
    {
        for (int i = 0; i < n; ++i)
        {
            re[static_cast<std::size_t>(i)] = x[start + static_cast<std::size_t>(i)]
                * window[static_cast<std::size_t>(i)];
            im[static_cast<std::size_t>(i)] = 0.0;
        }
        fft(re.data(), im.data(), n, 1);
        std::vector<double> mags(static_cast<std::size_t>(n / 2 + 1));
        for (std::size_t k = 0; k < mags.size(); ++k)
            mags[k] = std::hypot(re[k], im[k]);
        frames.push_back(std::move(mags));
    }
    return frames;
}

// Zwicker & Fastl critical-band edges (ATSA_CRITICAL_BAND_EDGES); band b spans
// [edges[b], edges[b+1]).
constexpr double kBandEdges[] = {
    0.0, 100.0, 200.0, 300.0, 400.0, 510.0, 630.0, 770.0, 920.0,
    1080.0, 1270.0, 1480.0, 1720.0, 2000.0, 2320.0, 2700.0, 3150.0,
    3700.0, 4400.0, 5300.0, 6400.0, 7700.0, 9500.0, 12000.0, 15500.0, 20000.0
};

struct Evaluation
{
    /** Combined score; infinity when the settings produce no model. */
    double loss = std::numeric_limits<double>::infinity();
    double spectralLoss = std::numeric_limits<double>::infinity();
    double whiteness = 0.0;
    double tonality = 0.0;
    double bandDivergence = 0.0;
    int partials = 0;
    /** Mean frequency of the lowest partial within kStrongPartialDb of the
        loudest partial's peak amplitude; 0 when the model has none. */
    double lowestStrongPartialHz = 0.0;
};

double lowestStrongPartial(const ATS_SOUND* sound)
{
    double loudest = 0.0;
    std::vector<double> peaks(static_cast<std::size_t>(std::max(0, sound->partials)), 0.0);
    for (int p = 0; p < sound->partials; ++p)
        for (int f = 0; f < sound->frames; ++f)
            peaks[static_cast<std::size_t>(p)] = std::max(peaks[static_cast<std::size_t>(p)],
                                                          sound->amp[p][f]);
    for (const auto peak : peaks)
        loudest = std::max(loudest, peak);
    if (!(loudest > 0.0))
        return 0.0;
    const auto floor = loudest * std::pow(10.0, -AnalysisAutoTune::kStrongPartialDb / 20.0);
    double lowest = 0.0;
    for (int p = 0; p < sound->partials; ++p)
    {
        if (peaks[static_cast<std::size_t>(p)] < floor)
            continue;
        double weighted = 0.0, weight = 0.0;
        for (int f = 0; f < sound->frames; ++f)
            if (sound->amp[p][f] > 0.0 && sound->frq[p][f] > 0.0)
            {
                weighted += sound->frq[p][f] * sound->amp[p][f];
                weight += sound->amp[p][f];
            }
        if (weight > 0.0 && (lowest == 0.0 || weighted / weight < lowest))
            lowest = weighted / weight;
    }
    return lowest;
}

Evaluation evaluate(const AutoTuneRequest& request, AnalysisParams parameters,
                    const CancellationToken& cancellation)
{
    Evaluation result;
    AnalysisRequest analysis;
    analysis.samples = request.samples;
    analysis.sampleCount = request.sampleCount;
    analysis.sampleRate = request.sampleRate;
    analysis.parameters = parameters;
    auto analysed = AtsEngine::analyze(JobGeneration {}, cancellation, analysis);
    if (analysed.status != JobResult<AnalysisOutput>::Status::success || !analysed.value.sound)
        return result;
    const auto* sound = analysed.value.sound.get();
    result.partials = sound->partials;
    result.lowestStrongPartialHz = lowestStrongPartial(sound);

    const auto frames = static_cast<std::size_t>(
        std::ceil(std::max(0.0, sound->dur) * request.sampleRate)) + 1;
    std::vector<float> rendered(frames, 0.0f);
    const auto render = [&](double residualGain, bool usePhase) -> std::size_t {
        SynthParams synth;
        synth.sampleRate = request.sampleRate;
        synth.partialsGain = 1.0;
        synth.residualGain = residualGain;
        synth.usePartialsPhase = usePhase;
        std::fill(rendered.begin(), rendered.end(), 0.0f);
        float* channel = rendered.data();
        AudioBufferView view { &channel, 1, static_cast<std::uint32_t>(frames) };
        const auto stats = AtsEngine::render(JobGeneration {}, cancellation, sound, synth, view);
        if (stats.status != JobResult<RenderStats>::Status::success || !stats.value.finite)
            return 0;
        return stats.value.framesWritten;
    };
    const auto written = render(1.0, false);
    if (written == 0)
        return result;

    // Score against the analysed span: the model starts at `start` seconds.
    const auto first = std::min(request.sampleCount, static_cast<std::size_t>(
        std::max(0.0, parameters.start) * request.sampleRate));
    std::vector<double> candidate(rendered.begin(),
                                  rendered.begin() + static_cast<std::ptrdiff_t>(written));
    result.spectralLoss = AnalysisAutoTune::spectralLoss(request.samples + first,
                                                         request.sampleCount - first,
                                                         candidate.data(), candidate.size(),
                                                         request.lossVariant);
    result.loss = result.spectralLoss
        + AnalysisAutoTune::kParsimonyWeight * sound->partials
              / AnalysisAutoTune::kParsimonyReference;
    if (request.bandDivergenceWeight > 0.0)
    {
        result.bandDivergence = AnalysisAutoTune::bandItakuraSaito(
            request.samples + first, request.sampleCount - first, candidate.data(), candidate.size(),
            request.sampleRate);
        result.loss += request.bandDivergenceWeight * result.bandDivergence;
    }

    // Residual terms: r = input - phase-locked partials-only resynthesis over
    // the same span (ATSA computes its own residual the same way).
    if (request.whitenessWeight > 0.0 || request.tonalityWeight > 0.0)
    {
        const auto partialsOnly = render(0.0, true);
        if (partialsOnly == 0)
        {
            // Unscored residual terms would undercut fully scored candidates;
            // treat the settings as unusable, as when the first render fails.
            result.loss = std::numeric_limits<double>::infinity();
            return result;
        }
        const auto n = std::min(request.sampleCount - first, partialsOnly);
        std::vector<double> residual(n);
        for (std::size_t i = 0; i < n; ++i)
            residual[i] = request.samples[first + i] - static_cast<double>(rendered[i]);
        if (request.whitenessWeight > 0.0)
            result.whiteness = AnalysisAutoTune::residualWhiteness(residual.data(), n);
        if (request.tonalityWeight > 0.0)
            result.tonality = AnalysisAutoTune::residualTonality(residual.data(), n,
                                                                 request.sampleRate);
        result.loss += request.whitenessWeight * result.whiteness
            + request.tonalityWeight * result.tonality;
    }
    return result;
}

// ---- Gaussian-process search (AutoTuneSearch::GaussianProcess) -------------

using GpPoint = std::array<double, 4>;

// Matern 5/2 with one length scale per coordinate.
double gpKernel(const GpPoint& a, const GpPoint& b, const GpPoint& scale)
{
    double r2 = 0.0;
    for (std::size_t d = 0; d < 4; ++d)
    {
        const double u = (a[d] - b[d]) / scale[d];
        r2 += u * u;
    }
    const double r = std::sqrt(5.0 * r2);
    return (1.0 + r + r * r / 3.0) * std::exp(-r);
}

// In-place Cholesky of the symmetric n x n matrix (lower triangle); false
// when it is not positive definite.
bool gpCholesky(std::vector<double>& a, std::size_t n)
{
    for (std::size_t j = 0; j < n; ++j)
    {
        double d = a[j * n + j];
        for (std::size_t k = 0; k < j; ++k)
            d -= a[j * n + k] * a[j * n + k];
        if (!(d > 1.0e-12))
            return false;
        d = std::sqrt(d);
        a[j * n + j] = d;
        for (std::size_t i = j + 1; i < n; ++i)
        {
            double v = a[i * n + j];
            for (std::size_t k = 0; k < j; ++k)
                v -= a[i * n + k] * a[j * n + k];
            a[i * n + j] = v / d;
        }
    }
    return true;
}

void gpForward(const std::vector<double>& l, std::size_t n, std::vector<double>& b)
{
    for (std::size_t i = 0; i < n; ++i)
    {
        double v = b[i];
        for (std::size_t k = 0; k < i; ++k)
            v -= l[i * n + k] * b[k];
        b[i] = v / l[i * n + i];
    }
}

void gpBackward(const std::vector<double>& l, std::size_t n, std::vector<double>& b)
{
    for (std::size_t i = n; i-- > 0;)
    {
        double v = b[i];
        for (std::size_t k = i + 1; k < n; ++k)
            v -= l[k * n + i] * b[k];
        b[i] = v / l[i * n + i];
    }
}

struct GpModel
{
    GpPoint scale { 0.5, 0.5, 0.5, 0.5 };
    double nugget = 1.0e-4;
    double variance = 1.0;   // profiled signal variance
    std::vector<double> chol; // of K + nugget I
    std::vector<double> alpha; // (K + nugget I)^-1 y
    bool ok = false;
};

// Profiled log marginal likelihood of zero-mean data y under unit-variance
// kernel K + nugget I, plus the log-normal prior on the length scales
// (median 0.5 of the lattice range, sd 1 in the log).
double gpFit(const std::vector<GpPoint>& x, const std::vector<double>& y, GpModel& m)
{
    const auto n = x.size();
    m.chol.assign(n * n, 0.0);
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t j = 0; j <= i; ++j)
            m.chol[i * n + j] = gpKernel(x[i], x[j], m.scale) + (i == j ? m.nugget : 0.0);
    m.ok = gpCholesky(m.chol, n);
    if (!m.ok)
        return -std::numeric_limits<double>::infinity();
    m.alpha = y;
    gpForward(m.chol, n, m.alpha);
    double quad = 0.0, logDet = 0.0;
    for (std::size_t i = 0; i < n; ++i)
    {
        quad += m.alpha[i] * m.alpha[i];
        logDet += std::log(m.chol[i * n + i]);
    }
    gpBackward(m.chol, n, m.alpha);
    m.variance = std::max(quad / static_cast<double>(n), 1.0e-12);
    double prior = 0.0;
    for (std::size_t d = 0; d < 4; ++d)
    {
        const double u = std::log(m.scale[d]) - std::log(0.5);
        prior -= 0.5 * u * u;
    }
    return -0.5 * static_cast<double>(n) * std::log(m.variance) - logDet + prior;
}

double normalPdf(double z) { return std::exp(-0.5 * z * z) / std::sqrt(2.0 * kPi); }
double normalCdf(double z) { return 0.5 * std::erfc(-z / std::sqrt(2.0)); }

// Radical inverse of i in the given base (Halton sequence).
double radicalInverse(unsigned i, unsigned base)
{
    double f = 1.0, r = 0.0;
    while (i > 0)
    {
        f /= base;
        r += f * (i % base);
        i /= base;
    }
    return r;
}

AutoTuneStep toStep(const AnalysisParams& parameters, const Evaluation& evaluation)
{
    AutoTuneStep step;
    step.parameters = parameters;
    step.loss = evaluation.loss;
    step.partials = evaluation.partials;
    step.spectralLoss = evaluation.spectralLoss;
    step.whiteness = evaluation.whiteness;
    step.tonality = evaluation.tonality;
    step.bandDivergence = evaluation.bandDivergence;
    return step;
}
} // namespace

double AnalysisAutoTune::residualWhiteness(const double* residual, std::size_t count)
{
    // Serra (1997) tests the residual's stochasticity with the mean of its
    // normalised autocorrelation over the first L lags.  The lag sum here is
    // of |r_xx(l)|: with signed terms a sinusoid whose period is shorter than
    // ~L samples cancels itself (e.g. a 1 kHz tone at 44.1 kHz would read as
    // white).  Mean removal and the r_xx(0) normalisation make the value
    // independent of the residual's level.
    constexpr auto lags = kWhitenessLags;
    if (residual == nullptr || count < 2 * lags)
        return 0.0;
    double sum = 0.0;
    std::size_t blocks = 0;
    for (std::size_t start = 0; start < count; start += kWhitenessBlock)
    {
        const auto length = std::min(kWhitenessBlock, count - start);
        if (length < 2 * lags)
            break;
        const double* x = residual + start;
        double mean = 0.0;
        for (std::size_t i = 0; i < length; ++i)
            mean += x[i];
        mean /= static_cast<double>(length);
        double r0 = 0.0;
        for (std::size_t i = 0; i < length; ++i)
            r0 += (x[i] - mean) * (x[i] - mean);
        r0 /= static_cast<double>(length);
        if (!(r0 > 1.0e-30)) // digital silence: no evidence either way
            continue;
        double c = 0.0;
        for (std::size_t lag = 1; lag < lags; ++lag)
        {
            double r = 0.0;
            for (std::size_t i = 0; i + lag < length; ++i)
                r += (x[i] - mean) * (x[i + lag] - mean);
            c += std::abs(r / static_cast<double>(length - lag));
        }
        sum += c / (static_cast<double>(lags - 1) * r0);
        ++blocks;
    }
    return blocks > 0 ? sum / static_cast<double>(blocks) : 0.0;
}

double AnalysisAutoTune::residualTonality(const double* residual, std::size_t count, int sampleRate)
{
    // Johnston (1988) maps the spectral flatness measure to a tonality
    // coefficient, alpha = min(SFM_dB / -60, 1); Jehan & Schoner (2001) apply
    // it per critical band.  A Hann main lobe spans 4 bins, so a band of
    // fewer bins is "flat" even when it holds a pure tone: bands narrower
    // than kTonalityMinBandBins are widened symmetrically about their centre
    // (690 Hz for 2048 bins at 44.1 kHz), the Bark spacing is kept.
    constexpr int n = kTonalityFftSize;
    constexpr int bins = n / 2 + 1;
    if (residual == nullptr || count == 0 || sampleRate <= 0)
        return 0.0;
    const double binHz = static_cast<double>(sampleRate) / n;
    struct Band { int lo, hi; };
    std::vector<Band> bands;
    for (std::size_t b = 0; b + 1 < sizeof(kBandEdges) / sizeof(kBandEdges[0]); ++b)
    {
        if (kBandEdges[b] >= 0.5 * sampleRate)
            break;
        int lo = std::max(1, static_cast<int>(std::lround(kBandEdges[b] / binHz)));
        int hi = std::min(bins, static_cast<int>(std::lround(kBandEdges[b + 1] / binHz)));
        if (hi - lo < kTonalityMinBandBins)
        {
            const int centre = (lo + hi) / 2;
            lo = std::max(1, centre - kTonalityMinBandBins / 2);
            hi = std::min(bins, lo + kTonalityMinBandBins);
            lo = std::max(1, hi - kTonalityMinBandBins);
        }
        if (hi - lo >= 2)
            bands.push_back({ lo, hi });
    }
    if (bands.empty())
        return 0.0;

    std::vector<double> x(residual, residual + count);
    if (x.size() < static_cast<std::size_t>(n))
        x.resize(static_cast<std::size_t>(n), 0.0);
    std::vector<double> window(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i)
        window[static_cast<std::size_t>(i)] = 0.5 - 0.5 * std::cos(2.0 * kPi * i / (n - 1));
    std::vector<double> re(static_cast<std::size_t>(n)), im(static_cast<std::size_t>(n));
    std::vector<double> power(static_cast<std::size_t>(bins));
    std::vector<double> arithmetic(bands.size()), geometric(bands.size());
    const auto floorRatio = std::pow(10.0, kTonalityFloorDb / 10.0);
    double sum = 0.0;
    std::size_t counted = 0;
    for (std::size_t start = 0; start + static_cast<std::size_t>(n) <= x.size();
         start += static_cast<std::size_t>(kTonalityHop))
    {
        double peak = 0.0;
        for (int i = 0; i < n; ++i)
        {
            re[static_cast<std::size_t>(i)] = x[start + static_cast<std::size_t>(i)]
                * window[static_cast<std::size_t>(i)];
            im[static_cast<std::size_t>(i)] = 0.0;
        }
        fft(re.data(), im.data(), n, 1);
        for (int k = 0; k < bins; ++k)
        {
            const auto idx = static_cast<std::size_t>(k);
            power[idx] = re[idx] * re[idx] + im[idx] * im[idx];
            peak = std::max(peak, power[idx]);
        }
        if (!(peak > 0.0))
            continue; // silent frame
        // Relative floor (-120 dB) keeps log() finite without depending on level.
        const auto powerFloor = peak * 1.0e-12;
        double loudest = 0.0;
        for (std::size_t b = 0; b < bands.size(); ++b)
        {
            double am = 0.0, logSum = 0.0;
            for (int k = bands[b].lo; k < bands[b].hi; ++k)
            {
                const auto p = power[static_cast<std::size_t>(k)] + powerFloor;
                am += p;
                logSum += std::log(p);
            }
            const auto width = static_cast<double>(bands[b].hi - bands[b].lo);
            arithmetic[b] = am / width;
            geometric[b] = std::exp(logSum / width);
            loudest = std::max(loudest, arithmetic[b]);
        }
        for (std::size_t b = 0; b < bands.size(); ++b)
        {
            if (arithmetic[b] < loudest * floorRatio)
                continue; // negligible energy: no tonality evidence
            const auto sfmDb = 10.0 * std::log10(geometric[b] / arithmetic[b]);
            sum += std::min(1.0, std::max(0.0, sfmDb / kTonalitySfmDb));
            ++counted;
        }
    }
    return counted > 0 ? sum / static_cast<double>(counted) : 0.0;
}

double AnalysisAutoTune::spectralLoss(const double* reference, std::size_t referenceCount,
                                      const double* candidate, std::size_t candidateCount,
                                      SpectralLossVariant variant)
{
    if (reference == nullptr || candidate == nullptr || referenceCount == 0 || candidateCount == 0)
        return std::numeric_limits<double>::infinity();
    const auto n = std::min(referenceCount, candidateCount);
    const auto a = rmsNormalised(reference, n);
    const auto b = rmsNormalised(candidate, n);
    double total = 0.0;
    const bool compressed = variant == SpectralLossVariant::Compressed;
    for (const int size : { 512, 1024, 2048 })
    {
        const auto window = compressed ? Window::FlatTop : Window::Hann;
        const auto sa = stftMagnitudes(a, size, window);
        const auto sb = stftMagnitudes(b, size, window);
        const auto count = std::min(sa.size(), sb.size());
        double diff2 = 0.0, ref2 = 0.0, shape = 0.0;
        std::size_t cells = 0;
        for (std::size_t f = 0; f < count; ++f)
            for (std::size_t k = 0; k < sa[f].size(); ++k)
            {
                const auto d = sa[f][k] - sb[f][k];
                diff2 += d * d;
                ref2 += sa[f][k] * sa[f][k];
                if (compressed)
                {
                    const auto c = std::log1p(kCompressionGamma * sa[f][k])
                        - std::log1p(kCompressionGamma * sb[f][k]);
                    shape += c * c;
                }
                else
                {
                    shape += std::abs(std::log(sa[f][k] + kEps) - std::log(sb[f][k] + kEps));
                }
                ++cells;
            }
        total += std::sqrt(diff2) / (std::sqrt(ref2) + kEps)
            + (cells > 0 ? shape / static_cast<double>(cells) : 0.0);
    }
    return total;
}

double AnalysisAutoTune::bandItakuraSaito(const double* reference, std::size_t referenceCount,
                                          const double* candidate, std::size_t candidateCount,
                                          int sampleRate)
{
    if (reference == nullptr || candidate == nullptr || referenceCount == 0 || candidateCount == 0
        || sampleRate <= 0)
        return std::numeric_limits<double>::infinity();
    const auto n = std::min(referenceCount, candidateCount);
    const auto sa = stftMagnitudes(rmsNormalised(reference, n), kBandDivergenceFftSize, Window::Hann,
                                   kBandDivergenceHop);
    const auto sb = stftMagnitudes(rmsNormalised(candidate, n), kBandDivergenceFftSize, Window::Hann,
                                   kBandDivergenceHop);
    const auto frames = std::min(sa.size(), sb.size());
    if (frames == 0)
        return 0.0;
    const int bins = kBandDivergenceFftSize / 2 + 1;
    const double binHz = static_cast<double>(sampleRate) / kBandDivergenceFftSize;
    constexpr int kBands = static_cast<int>(sizeof(kBandEdges) / sizeof(kBandEdges[0])) - 1;
    int lo[kBands], hi[kBands];
    for (int b = 0; b < kBands; ++b)
    {
        lo[b] = std::max(1, static_cast<int>(std::ceil(kBandEdges[b] / binHz)));
        hi[b] = std::min(bins, static_cast<int>(std::ceil(kBandEdges[b + 1] / binHz)));
    }
    const auto bandPowers = [&](const std::vector<double>& mags, double* out) {
        for (int b = 0; b < kBands; ++b)
        {
            double p = 0.0;
            for (int k = lo[b]; k < hi[b]; ++k)
                p += mags[static_cast<std::size_t>(k)] * mags[static_cast<std::size_t>(k)];
            out[b] = p;
        }
    };
    std::vector<double> pa(frames * kBands), pb(frames * kBands);
    double mean = 0.0;
    int counted = 0;
    for (std::size_t f = 0; f < frames; ++f)
    {
        bandPowers(sa[f], &pa[f * kBands]);
        bandPowers(sb[f], &pb[f * kBands]);
        for (int b = 0; b < kBands; ++b)
            if (hi[b] > lo[b])
            {
                mean += pa[f * kBands + static_cast<std::size_t>(b)];
                ++counted;
            }
    }
    mean = counted > 0 ? mean / counted : 0.0;
    const double floor = std::max(kBandDivergenceFloor * mean, 1.0e-300);
    double sum = 0.0, weight = 0.0;
    for (std::size_t f = 0; f < frames; ++f)
        for (int b = 0; b < kBands; ++b)
        {
            const int nu = hi[b] - lo[b];
            if (nu <= 0)
                continue;
            const double r = std::max(pa[f * kBands + static_cast<std::size_t>(b)], floor)
                / std::max(pb[f * kBands + static_cast<std::size_t>(b)], floor);
            sum += nu * (r - std::log(r) - 1.0);
            weight += nu;
        }
    return weight > 0.0 ? sum / weight : 0.0;
}

std::vector<AnalysisParams> AnalysisAutoTune::neighbours(const AnalysisParams& from, int sampleRate,
                                                         double lowestFrequencyCap)
{
    // Ranges follow the plugin's analysis parameter descriptors.
    const auto nyquist = std::min(24000.0, 0.5 * sampleRate);
    std::vector<AnalysisParams> out;
    const auto push = [&](AnalysisParams p) {
        if (!(p.lowest_freq >= 1.0 && p.lowest_freq <= 2000.0 && p.highest_freq >= 20.0
              && p.highest_freq <= nyquist && p.lowest_freq < p.highest_freq
              && p.win_cycles >= 1 && p.win_cycles <= 8 && p.hop_size > 0.0 && p.hop_size <= 1.0))
            return;
        if (lowestFrequencyCap > 0.0 && p.lowest_freq > from.lowest_freq
            && p.lowest_freq > lowestFrequencyCap)
            return;
        const auto same = [&](const AnalysisParams& q) {
            return std::abs(q.lowest_freq - p.lowest_freq) < 1.0e-9
                && std::abs(q.highest_freq - p.highest_freq) < 1.0e-9
                && q.win_cycles == p.win_cycles && std::abs(q.hop_size - p.hop_size) < 1.0e-12;
        };
        if (same(from) || std::any_of(out.begin(), out.end(), same))
            return;
        out.push_back(p);
    };
    for (const auto m : { 0.5, 0.7, 1.5, 2.0 })
    {
        auto p = from;
        p.lowest_freq = from.lowest_freq * m;
        push(p);
    }
    for (const auto m : { 0.5, 0.75, 1.5 })
    {
        auto p = from;
        p.highest_freq = std::min(from.highest_freq * m, nyquist);
        push(p);
    }
    for (const auto d : { -2, -1, 1, 2 })
    {
        auto p = from;
        p.win_cycles = from.win_cycles + d;
        push(p);
    }
    for (const auto hop : { 0.125, 0.25, 0.5 })
    {
        auto p = from;
        p.hop_size = hop;
        push(p);
    }
    return out;
}

JobResult<AutoTuneResult> AnalysisAutoTune::run(JobGeneration generation,
                                                const CancellationToken& cancellation,
                                                const AutoTuneRequest& request,
                                                AtsEngine::Progress progress)
{
    JobResult<AutoTuneResult> result;
    result.generation = generation;
    if (request.samples == nullptr || request.sampleCount == 0 || request.sampleRate <= 0)
    {
        result.error = { "invalid_request", "auto-tune requires non-empty samples and a positive sample rate" };
        return result;
    }
    const auto budget = std::max(1, request.budget);
    const auto report = [&](int done) {
        if (progress) progress(std::min(1.0, static_cast<double>(done) / budget));
    };

    auto& tuned = result.value;
    tuned.parameters = request.start;
    const auto initial = evaluate(request, request.start, cancellation);
    tuned.evaluations = 1;
    report(1);
    if (cancellation.isCancelled())
    {
        result.status = JobResult<AutoTuneResult>::Status::cancelled;
        result.error = { "cancelled", "auto-tune cancelled" };
        return result;
    }
    if (!std::isfinite(initial.loss))
    {
        result.error = { "analysis_failed", "the current analysis settings do not produce a model" };
        return result;
    }
    const auto accept = [&](const AnalysisParams& parameters, const Evaluation& evaluation) {
        tuned.parameters = parameters;
        tuned.loss = evaluation.loss;
        tuned.spectralLoss = evaluation.spectralLoss;
        tuned.whiteness = evaluation.whiteness;
        tuned.tonality = evaluation.tonality;
        tuned.bandDivergence = evaluation.bandDivergence;
        tuned.history.push_back(toStep(parameters, evaluation));
        tuned.history.back().evaluation = tuned.evaluations;
    };
    tuned.initialLoss = initial.loss;
    // Guard the starting model's fundamental (see the class comment).
    tuned.lowestFrequencyCap = initial.lowestStrongPartialHz > 0.0
        ? std::max(request.start.lowest_freq, kFundamentalGuard * initial.lowestStrongPartialHz)
        : 0.0;
    accept(request.start, initial);

    if (request.search == AutoTuneSearch::GaussianProcess)
    {
        // The lattice, as indices per setting; coordinates are log2 values
        // scaled to [0, 1] over each setting's lattice range.
        const auto nyquist = std::min(24000.0, 0.5 * request.sampleRate);
        std::vector<double> lows, highs, cycles, hops { 0.125, 0.25, 0.5 };
        const auto pushUnique = [](std::vector<double>& v, double value) {
            for (const auto q : v)
                if (std::abs(q - value) < 1.0e-9 * std::max(1.0, std::abs(value)))
                    return;
            v.push_back(value);
        };
        for (int k = -4; k <= 12; ++k)
        {
            const double f = request.start.lowest_freq * std::pow(2.0, 0.5 * k);
            if (f < 1.0 || f > 2000.0)
                continue;
            if (tuned.lowestFrequencyCap > 0.0 && f > request.start.lowest_freq && f > tuned.lowestFrequencyCap)
                continue;
            pushUnique(lows, f);
        }
        for (const auto m : { 0.25, 0.375, 0.5, 0.75, 1.0, 1.5, 2.25 })
        {
            const double f = std::min(request.start.highest_freq * m, nyquist);
            if (f >= 20.0)
                pushUnique(highs, f);
        }
        for (int c = 1; c <= 8; ++c)
            cycles.push_back(c);
        pushUnique(lows, request.start.lowest_freq);
        pushUnique(highs, request.start.highest_freq);
        pushUnique(cycles, request.start.win_cycles);
        pushUnique(hops, request.start.hop_size);
        const std::array<const std::vector<double>*, 4> axes { &lows, &highs, &cycles, &hops };
        std::array<double, 4> axisLo {}, axisSpan {};
        for (std::size_t d = 0; d < 4; ++d)
        {
            double lo = std::numeric_limits<double>::infinity(), hi = -lo;
            for (const auto v : *axes[d])
            {
                lo = std::min(lo, std::log2(v));
                hi = std::max(hi, std::log2(v));
            }
            axisLo[d] = lo;
            axisSpan[d] = hi > lo ? hi - lo : 1.0;
        }
        struct Candidate
        {
            AnalysisParams parameters;
            GpPoint x;
            bool done = false;
        };
        std::vector<Candidate> candidates;
        std::size_t startIndex = 0;
        for (const auto lo : lows)
            for (const auto hi : highs)
                for (const auto cy : cycles)
                    for (const auto hop : hops)
                    {
                        if (!(lo < hi))
                            continue;
                        Candidate c;
                        c.parameters = request.start;
                        c.parameters.lowest_freq = lo;
                        c.parameters.highest_freq = hi;
                        c.parameters.win_cycles = static_cast<int>(cy);
                        c.parameters.hop_size = hop;
                        const std::array<double, 4> raw { lo, hi, cy, hop };
                        for (std::size_t d = 0; d < 4; ++d)
                            c.x[d] = (std::log2(raw[d]) - axisLo[d]) / axisSpan[d];
                        if (lo == request.start.lowest_freq && hi == request.start.highest_freq
                            && static_cast<int>(cy) == request.start.win_cycles && hop == request.start.hop_size)
                            startIndex = candidates.size();
                        candidates.push_back(c);
                    }
        std::vector<GpPoint> xs;
        std::vector<double> losses;
        const auto record = [&](std::size_t index, const Evaluation& evaluation) {
            candidates[index].done = true;
            xs.push_back(candidates[index].x);
            losses.push_back(evaluation.loss);
        };
        record(startIndex, initial);
        // Returns false when the search must stop (cancelled).
        const auto tryCandidate = [&](std::size_t index) -> bool {
            const auto trial = evaluate(request, candidates[index].parameters, cancellation);
            ++tuned.evaluations;
            report(tuned.evaluations);
            if (cancellation.isCancelled())
                return false;
            record(index, trial);
            if (trial.loss < tuned.loss - kMinImprovement)
                accept(candidates[index].parameters, trial);
            return true;
        };
        const auto cancelled = [&]() {
            result.status = JobResult<AutoTuneResult>::Status::cancelled;
            result.error = { "cancelled", "auto-tune cancelled" };
            return result;
        };

        // Initial design: Halton points with a seeded shift, snapped to the lattice.
        std::mt19937 rng(request.seed);
        std::uniform_real_distribution<double> unit(0.0, 1.0);
        const std::array<double, 4> shift { unit(rng), unit(rng), unit(rng), unit(rng) };
        const std::array<unsigned, 4> bases { 2, 3, 5, 7 };
        for (unsigned i = 1; tuned.evaluations < std::min(budget, kGpInitialPoints) && i < 4096; ++i)
        {
            GpPoint u;
            for (std::size_t d = 0; d < 4; ++d)
            {
                u[d] = radicalInverse(i, bases[d]) + shift[d];
                u[d] -= std::floor(u[d]);
            }
            std::size_t nearest = candidates.size();
            double nearestDistance = std::numeric_limits<double>::infinity();
            for (std::size_t c = 0; c < candidates.size(); ++c)
            {
                if (candidates[c].done)
                    continue;
                double distance = 0.0;
                for (std::size_t d = 0; d < 4; ++d)
                    distance += (candidates[c].x[d] - u[d]) * (candidates[c].x[d] - u[d]);
                if (distance < nearestDistance)
                {
                    nearestDistance = distance;
                    nearest = c;
                }
            }
            if (nearest == candidates.size())
                break;
            if (!tryCandidate(nearest))
                return cancelled();
        }

        // The model-guided phase ends kGpPolishShare of the budget early; the
        // rest goes to the coordinate descent below, from the best found,
        // which steps off the lattice.
        const int guided = std::max(std::min(budget, kGpInitialPoints),
                                    budget - static_cast<int>(kGpPolishShare * budget));
        GpModel model;
        while (tuned.evaluations < guided)
        {
            // Scores for the model: failed settings count as the worst seen
            // plus the spread, outliers are pulled in to 3 spreads above the
            // median, then zero mean and unit variance.
            std::vector<double> y = losses;
            double worst = -std::numeric_limits<double>::infinity();
            for (const auto v : y)
                if (std::isfinite(v))
                    worst = std::max(worst, v);
            std::vector<double> finite;
            for (const auto v : y)
                if (std::isfinite(v))
                    finite.push_back(v);
            std::sort(finite.begin(), finite.end());
            const double median = finite[finite.size() / 2];
            const double spread = std::max(finite[(3 * finite.size()) / 4] - finite[finite.size() / 4], 1.0e-9);
            for (auto& v : y)
            {
                if (!std::isfinite(v))
                    v = worst + spread;
                v = std::min(v, median + 3.0 * spread);
            }
            double mean = 0.0, var = 0.0;
            for (const auto v : y)
                mean += v;
            mean /= static_cast<double>(y.size());
            for (const auto v : y)
                var += (v - mean) * (v - mean);
            const double sd = std::sqrt(std::max(var / static_cast<double>(y.size()), 1.0e-18));
            double best = std::numeric_limits<double>::infinity();
            for (auto& v : y)
            {
                v = (v - mean) / sd;
                best = std::min(best, v);
            }

            // Length scales and nugget: best of the previous fit and 64
            // random draws, by penalised marginal likelihood.
            GpModel bestModel = model;
            double bestScore = gpFit(xs, y, bestModel);
            for (int draw = 0; draw < 64; ++draw)
            {
                GpModel trial;
                for (std::size_t d = 0; d < 4; ++d)
                    trial.scale[d] = std::exp(std::log(0.05) + unit(rng) * (std::log(3.0) - std::log(0.05)));
                trial.nugget = draw % 3 == 0 ? 1.0e-6 : (draw % 3 == 1 ? 1.0e-4 : 1.0e-2);
                const double score = gpFit(xs, y, trial);
                if (score > bestScore)
                {
                    bestScore = score;
                    bestModel = trial;
                }
            }
            model = bestModel;

            // Expected improvement over the candidates not yet evaluated;
            // with no usable model, or none expected, the least explored one.
            const auto n = xs.size();
            std::size_t pick = candidates.size();
            double pickValue = -1.0, pickVariance = -1.0;
            std::size_t widest = candidates.size();
            std::vector<double> k(n);
            for (std::size_t c = 0; c < candidates.size(); ++c)
            {
                if (candidates[c].done)
                    continue;
                double mu = 0.0, variance = 1.0;
                if (model.ok)
                {
                    for (std::size_t i = 0; i < n; ++i)
                    {
                        k[i] = gpKernel(candidates[c].x, xs[i], model.scale);
                        mu += k[i] * model.alpha[i];
                    }
                    gpForward(model.chol, n, k);
                    double reduction = 0.0;
                    for (std::size_t i = 0; i < n; ++i)
                        reduction += k[i] * k[i];
                    variance = model.variance * std::max(1.0 + model.nugget - reduction, 1.0e-12);
                }
                const double sigma = std::sqrt(variance);
                const double z = (best - mu) / sigma;
                const double ei = (best - mu) * normalCdf(z) + sigma * normalPdf(z);
                if (ei > pickValue)
                {
                    pickValue = ei;
                    pick = c;
                }
                if (variance > pickVariance)
                {
                    pickVariance = variance;
                    widest = c;
                }
            }
            if (pick == candidates.size())
                break; // lattice exhausted
            if (!(pickValue > 1.0e-10))
                pick = widest;
            if (!tryCandidate(pick))
                return cancelled();
        }
    }

    // Coordinate descent: sweep every neighbour of the current best, accept
    // each improvement immediately, repeat while a sweep improves.
    bool improved = true;
    while (improved && tuned.evaluations < budget)
    {
        improved = false;
        for (const auto& candidate : neighbours(tuned.parameters, request.sampleRate,
                                                tuned.lowestFrequencyCap))
        {
            if (tuned.evaluations >= budget)
                break;
            const auto trial = evaluate(request, candidate, cancellation);
            ++tuned.evaluations;
            report(tuned.evaluations);
            if (cancellation.isCancelled())
            {
                result.status = JobResult<AutoTuneResult>::Status::cancelled;
                result.error = { "cancelled", "auto-tune cancelled" };
                return result;
            }
            if (trial.loss < tuned.loss - kMinImprovement)
            {
                accept(candidate, trial);
                improved = true;
                break; // re-derive neighbours around the new best
            }
        }
    }
    report(budget);
    result.status = JobResult<AutoTuneResult>::Status::success;
    return result;
}

} // namespace ats
