// Real-recording bench for the opt-in analysis options (no ground truth).
//
// The synthetic ranking bench (autotune_loss_ranking_bench) scores analyses
// against known partials. Recordings have no truth, so this bench reports
// reference-free measures per file and analysis configuration:
//
//   spec     AnalysisAutoTune::spectralLoss (LogMagnitude) of the full
//            resynthesis against the input: overall fidelity, lower is better;
//   bandIS   bandItakuraSaito of the full resynthesis on the critical bands;
//   parts    partials that sound in at least one frame;
//   pShare   energy of the phase-locked partials-only render / input energy;
//   tonal    residualTonality of input - partials render (sinusoidal energy
//            left in the residual; a remover that drops real partials raises it);
//   white    residualWhiteness of the same residual;
//   dLevel   pShare at -20 dB input minus pShare at 0 dB (level invariance:
//            a level-independent analysis gives 0) -- only with --level;
//   sec      analysis wall time.
//
// Input: mono 32-bit float WAV files at 44.1 kHz (convert with
//   afconvert -f WAVE -d LEF32@44100 -c 1 in.wav out.wav).
// Usage: real_audio_bench [--csv FILE] [--max-seconds S] [--level]
//                         [--lowest HZ] [--render DIR] FILE...
//   --lowest HZ overrides the analysis lowest frequency (default ATSA_LFREQ).
//   --render-pair A B picks the two configurations --render writes (default:
//   default lr+rfloor); --configs A,B,... runs only the named configurations.
//   --render DIR writes, per file, the original and the full and residual
//   resyntheses of the "default" and "lr+rfloor" configurations.

#include "AnalysisAutoTune.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace ats;

namespace
{
constexpr int kSr = 44100;

bool readWavF32(const std::string& path, std::vector<double>& out)
{
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f)
        return false;
    char id[4];
    std::uint32_t sz = 0;
    if (std::fread(id, 1, 4, f) != 4 || std::memcmp(id, "RIFF", 4) || std::fread(&sz, 4, 1, f) != 1
        || std::fread(id, 1, 4, f) != 4 || std::memcmp(id, "WAVE", 4))
    {
        std::fclose(f);
        return false;
    }
    std::uint16_t fmt = 0, ch = 0, bits = 0;
    std::uint32_t sr = 0;
    while (std::fread(id, 1, 4, f) == 4 && std::fread(&sz, 4, 1, f) == 1)
    {
        if (!std::memcmp(id, "fmt ", 4))
        {
            std::vector<unsigned char> b(sz);
            if (std::fread(b.data(), 1, sz, f) != sz)
                break;
            std::memcpy(&fmt, &b[0], 2);
            std::memcpy(&ch, &b[2], 2);
            std::memcpy(&sr, &b[4], 4);
            std::memcpy(&bits, &b[14], 2);
            if (fmt == 0xFFFE && sz >= 26)
                std::memcpy(&fmt, &b[24], 2);
        }
        else if (!std::memcmp(id, "data", 4))
        {
            if (fmt != 3 || ch != 1 || bits != 32 || sr != kSr)
            {
                std::fprintf(stderr, "%s: need mono float32 44.1 kHz (fmt %u ch %u bits %u sr %u)\n", path.c_str(), fmt,
                             ch, bits, sr);
                std::fclose(f);
                return false;
            }
            std::vector<float> v(sz / 4);
            const auto got = std::fread(v.data(), 4, v.size(), f);
            out.assign(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(got));
            std::fclose(f);
            return true;
        }
        else
            std::fseek(f, static_cast<long>(sz + (sz & 1)), SEEK_CUR);
    }
    std::fclose(f);
    return false;
}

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
    u16(3);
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

std::vector<double> renderModel(const ATS_SOUND* m, double partialsGain, double residualGain, bool phase)
{
    SynthParams sp;
    sp.sampleRate = kSr;
    sp.partialsGain = partialsGain;
    sp.residualGain = residualGain;
    sp.usePartialsPhase = phase;
    const auto frames = static_cast<std::size_t>(std::ceil(std::max(0.0, m->dur) * kSr)) + 1;
    std::vector<float> out(frames, 0.0f);
    float* chp = out.data();
    AudioBufferView view { &chp, 1, static_cast<std::uint32_t>(frames) };
    const auto st = AtsEngine::render(JobGeneration {}, CancellationToken {}, m, sp, view);
    if (st.status != JobResult<RenderStats>::Status::success || !st.value.finite)
        return {};
    return std::vector<double>(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(st.value.framesWritten));
}

struct Config
{
    const char* name;
    void (*apply)(AnalysisParams&);
};

const Config kConfigs[] = {
    { "default", [](AnalysisParams&) {} },
    { "no-ddm", [](AnalysisParams& p) { p.ddmCenterPeaks = false; } },
    { "tracktest", [](AnalysisParams& p) { p.trackTest = true; } },
    { "lr", [](AnalysisParams& p) { p.trackLikelihoodTest = true; } },
    { "lr+rfloor", [](AnalysisParams& p) { p.trackLikelihoodTest = true; p.residFloor = true; } },
    { "gate8", [](AnalysisParams& p) { p.peakFloorGateDb = 8.0; } },
    { "assign+lr+rf", [](AnalysisParams& p) { p.assignmentTracker = true; p.trackLikelihoodTest = true; p.residFloor = true; } },
    { "ddm", [](AnalysisParams& p) { p.ddmCenterPeaks = true; } },
    { "clusterfit", [](AnalysisParams& p) { p.clusterFit = true; } },
    { "doublet", [](AnalysisParams& p) { p.doubletSplit = true; } },
    { "cf+lr+rf", [](AnalysisParams& p) { p.clusterFit = true; p.trackLikelihoodTest = true; p.residFloor = true; } },
};

double energy(const double* x, std::size_t n)
{
    double e = 0.0;
    for (std::size_t i = 0; i < n; ++i)
        e += x[i] * x[i];
    return e;
}

struct Result
{
    bool ok = false;
    double spec = 0, bandIs = 0, pShare = 0, tonal = 0, white = 0, seconds = 0;
    int parts = 0;
};

Result evaluate(const std::vector<double>& x, const AnalysisParams& p, AtsSoundPtr* keep = nullptr)
{
    Result r;
    AnalysisRequest req;
    req.samples = x.data();
    req.sampleCount = x.size();
    req.sampleRate = kSr;
    req.parameters = p;
    const auto t0 = std::chrono::steady_clock::now();
    auto a = AtsEngine::analyze(JobGeneration {}, CancellationToken {}, req);
    r.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    if (a.status != JobResult<AnalysisOutput>::Status::success || !a.value.sound)
        return r;
    const ATS_SOUND* m = a.value.sound.get();
    for (int k = 0; k < m->partials; ++k)
        for (int f = 0; f < m->frames; ++f)
            if (m->amp[k][f] > 0.0)
            {
                ++r.parts;
                break;
            }
    const auto full = renderModel(m, 1.0, 1.0, false);
    const auto tonal = renderModel(m, 1.0, 0.0, true);
    if (full.empty() || tonal.empty())
        return r;
    r.spec = AnalysisAutoTune::spectralLoss(x.data(), x.size(), full.data(), full.size(), SpectralLossVariant::LogMagnitude);
    r.bandIs = AnalysisAutoTune::bandItakuraSaito(x.data(), x.size(), full.data(), full.size(), kSr);
    const auto n = std::min(x.size(), tonal.size());
    const double ein = energy(x.data(), n);
    r.pShare = ein > 0 ? energy(tonal.data(), n) / ein : 0.0;
    std::vector<double> res(n);
    for (std::size_t i = 0; i < n; ++i)
        res[i] = x[i] - tonal[i];
    r.tonal = AnalysisAutoTune::residualTonality(res.data(), n, kSr);
    r.white = AnalysisAutoTune::residualWhiteness(res.data(), n);
    r.ok = std::isfinite(r.spec) && std::isfinite(r.bandIs);
    if (keep)
        *keep = std::move(a.value.sound);
    return r;
}
} // namespace

int main(int argc, char** argv)
{
    std::string csvPath, renderDir, renderA = "default", renderB = "lr+rfloor", only;
    double maxSeconds = 10.0;
    bool level = false;
    double lowest = 0.0;
    std::vector<std::string> files;
    for (int i = 1; i < argc; ++i)
    {
        if (!std::strcmp(argv[i], "--csv") && i + 1 < argc)
            csvPath = argv[++i];
        else if (!std::strcmp(argv[i], "--max-seconds") && i + 1 < argc)
            maxSeconds = std::atof(argv[++i]);
        else if (!std::strcmp(argv[i], "--lowest") && i + 1 < argc)
            lowest = std::atof(argv[++i]);
        else if (!std::strcmp(argv[i], "--level"))
            level = true;
        else if (!std::strcmp(argv[i], "--render") && i + 1 < argc)
            renderDir = argv[++i];
        else if (!std::strcmp(argv[i], "--render-pair") && i + 2 < argc)
        {
            renderA = argv[++i];
            renderB = argv[++i];
        }
        else if (!std::strcmp(argv[i], "--configs") && i + 1 < argc)
            only = "," + std::string(argv[++i]) + ",";
        else
            files.emplace_back(argv[i]);
    }
    std::FILE* csv = csvPath.empty() ? nullptr : std::fopen(csvPath.c_str(), "w");
    if (csv)
        std::fprintf(csv, "file,config,ok,spec,bandIS,parts,pShare,tonal,white,dLevel,partsLow,sec\n");
    int failures = 0;
    for (const auto& path : files)
    {
        std::vector<double> x;
        if (!readWavF32(path, x))
        {
            ++failures;
            continue;
        }
        if (x.size() > static_cast<std::size_t>(maxSeconds * kSr))
            x.resize(static_cast<std::size_t>(maxSeconds * kSr));
        std::string base = path.substr(path.find_last_of('/') + 1);
        base = base.substr(0, base.size() - 4);
        std::vector<double> low;
        if (level)
        {
            low = x;
            for (auto& v : low)
                v *= 0.1;
        }
        if (!renderDir.empty())
            writeWav(renderDir + "/" + base + " 0 original.wav", x);
        std::printf("%s (%.2f s)\n", base.c_str(), static_cast<double>(x.size()) / kSr);
        for (const auto& c : kConfigs)
        {
            if (!only.empty() && only.find("," + std::string(c.name) + ",") == std::string::npos)
                continue;
            AnalysisParams p;
            if (lowest > 0.0)
                p.lowest_freq = lowest;
            c.apply(p);
            AtsSoundPtr model;
            const bool render = !renderDir.empty() && (renderA == c.name || renderB == c.name);
            const auto r = evaluate(x, p, render ? &model : nullptr);
            Result rl;
            if (level)
                rl = evaluate(low, p);
            const double dLevel = level && rl.ok ? rl.pShare - r.pShare : std::nan("");
            std::printf("  %-13s %s spec %.4f IS %.4f parts %5d pShare %.3f tonal %.3f white %.3f dLevel %+.3f (%d) %.2fs\n",
                        c.name, r.ok ? "  " : "!!", r.spec, r.bandIs, r.parts, r.pShare, r.tonal, r.white, dLevel,
                        rl.parts, r.seconds);
            std::fflush(stdout);
            if (!r.ok)
                ++failures;
            if (csv)
                std::fprintf(csv, "%s,%s,%d,%.6f,%.6f,%d,%.6f,%.6f,%.6f,%.6f,%d,%.3f\n", base.c_str(), c.name, r.ok ? 1 : 0,
                             r.spec, r.bandIs, r.parts, r.pShare, r.tonal, r.white, dLevel, rl.parts, r.seconds);
            if (render && model)
            {
                const std::string tag = (renderA == c.name ? " 1 " : " 2 ") + std::string(c.name);
                writeWav(renderDir + "/" + base + tag + " full.wav", renderModel(model.get(), 1.0, 1.0, false));
                writeWav(renderDir + "/" + base + tag + " residual.wav", renderModel(model.get(), 0.0, 1.0, false));
            }
        }
    }
    if (csv)
        std::fclose(csv);
    return failures == 0 ? 0 : 1;
}
