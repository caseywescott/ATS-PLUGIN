#pragma once

#include <cstring>

#include "AtsAutomationCurves.h"

extern "C" {
#include "atsa.h"
}

namespace ats
{

enum class FrequencyShapeMode
{
    Linear = 0,
    Stretch,
    Compress,
    Harmonic
};

struct FrequencyShapeSettings
{
    FrequencyShapeMode mode = FrequencyShapeMode::Linear;
    double amount = 1.0;
    double pivotHz = 0.0;
    double resolvedPivotHz = 0.0;
};

/** Mirrors Qatsh / ATSA ANARGS defaults (see tools/ats_offline.c). */
struct AnalysisParams
{
    double start = ATSA_START;
    double duration = ATSA_DUR;
    double lowest_freq = ATSA_LFREQ;
    double highest_freq = ATSA_HFREQ;
    double freq_dev = ATSA_FREQDEV;
    int win_cycles = ATSA_WCYCLES;
    int win_type = ATSA_WTYPE;
    int win_size = ATSA_WSIZE;
    double hop_size = ATSA_HSIZE;
    double lowest_mag = ATSA_LMAG;
    int track_len = ATSA_TRKLEN;
    int min_seg_len = ATSA_MSEGLEN;
    int min_gap_len = ATSA_MGAPLEN;
    double SMR_thres = ATSA_SMRTHRES;
    double min_seg_SMR = ATSA_MSEGSMR;
    double last_peak_cont = ATSA_LPKCONT;
    double SMR_cont = ATSA_SMRCONT;
    int type = ATSA_TYPE;
    /** Opt-in multi-resolution low-band analysis (ANARGS.multi_res). Default off is bit-identical. */
    bool multiRes = false;
    double mrWinMult = ATSA_MRWINMULT;
    double mrCrossover = ATSA_MRCROSS;
    /** Serra 1997: analyse the sound backwards so the tracker has locked onto
        the partials before it reaches the attack; the model is flipped back
        afterwards (AtsResidualFixes::reverseFrames). Plugin-side; not an ANARGS field. */
    bool reverseTracking = false;
    /** ANARGS.ddm_center: take modulated peaks' frequency and amplitude from
        the DDM window-centre estimate instead of reassignment and the
        window-gain table (ATSA_DDM_CENTER). On by default in the plugin
        from 2026-12-01 (real-recording bench, docs/STATUS.md); ATSA's own
        default stays off. Not saved in plugin state. */
    bool ddmCenterPeaks = true;
    /** ANARGS.tracker_mode = 1: slope-aware optimal-assignment peak matcher
        instead of the greedy one (ATSA_ASSIGN_TRACKER). Opt-in; not saved in
        plugin state. See docs/STATUS.md 2026-11-27. */
    bool assignmentTracker = false;
    /** ANARGS.track_test: remove partials that fail the track-level
        sinusoid test, so their energy goes to the residual
        (ATSA_TRACK_TEST). Opt-in; parameter analysisTrackTest, saved from
        state v23. */
    bool trackTest = false;
    /** ANARGS.track_test = 2: the track test with a stated error rate
        (ATSA_TRACK_LR) in place of the fixed-threshold one; takes
        precedence over trackTest. trackTestAlpha is the share of noise
        tracks kept (0 = ATSA default, 0.001). Opt-in; not saved in plugin
        state. See docs/STATUS.md 2026-11-27. */
    bool trackLikelihoodTest = false;
    double trackTestAlpha = 0.0;
    /** ANARGS.cluster_fit: joint re-estimate of peaks closer than a main
        lobe to each other (ATSA_CLUSTER_FIT; Blackman-Harris and Nuttall
        windows). Opt-in; not saved in plugin state. See docs/STATUS.md
        2026-11-27. */
    bool clusterFit = false;
    /** ANARGS.doublet_split: split a lone peak into two components when one
        modulated partial cannot explain it and two steady ones can
        (ATSA_DOUBLET_SPLIT). Opt-in; not saved in plugin state. */
    bool doubletSplit = false;
    /** ANARGS.resid_floor: noise floor under resolved partials, read from
        the spectrum after the coherent peaks are subtracted
        (ATSA_RESID_FLOOR). Only has an effect together with peakFloorGateDb
        or trackLikelihoodTest. Opt-in; not saved in plugin state. See
        docs/STATUS.md 2026-11-28. */
    bool residFloor = false;
    /** ANARGS.floor_gate_db: drop, before tracking, every peak less than
        this many dB above the frame's local noise floor (ATSA_PEAK_FLOOR;
        peaks where no floor is visible are kept). 0 = off. Opt-in; not
        saved in plugin state. See docs/STATUS.md 2026-11-27. */
    double peakFloorGateDb = 0.0;
    /** Serra 1997: after analysis, cap each residual band's energy at the
        source's own band energy for that frame (AtsResidualFixes::clampResidualToSource). */
    bool clampResidual = false;

    void toAnargs(ANARGS& out) const;
    static AnalysisParams fromAnargs(const ANARGS& a);
};

/** Mirrors Qatsh ATSSynthesis / SPARAMS (defaults match ATSSynthesis constructor). */
struct SynthParams
{
    double startTime = 0.0;
    double duration = 0.0;
    bool useAllPartials = true;
    bool usePartialsPhase = false;
    double partialsGain = 1.0;
    double residualGain = 1.0;
    double frequencyFactor = 1.0;
    double timeFactor = 1.0;
    double sampleRate = 44100.0;
    /** Opt-in overlap-add IFFT synthesis (SPARAMS.use_ifft). Default off preserves oscillator path. */
    bool useIfftSynth = false;
    FrequencyShapeSettings frequencyShape;
    /** Render-time automation (time warp, pitch, spectral warp). */
    SoundCurves curves;

    // Research-derived render options (docs/STATUS.md, 2026-11-24). All
    // defaults reproduce the legacy render bit for bit.
    /** Sinusoidal carriers per Bark band for the residual (Hanna DAFx-00/01).
        1 = ATSA's own single-carrier band noise; 2..32 use the plugin renderer. */
    int residualDensity = 1;
    /** Shimmer (rms dB) and jitter (rms cents) of low-rate Gaussian micro-modulation
        (Jensen's Timbre Model; Torvmark). 0 = off. */
    double animationShimmerDb = 0.0;
    double animationJitterCents = 0.0;
    double animationRateHz = 4.0;
    /** Vibrato depth (0 removes, 1 keeps, 2 doubles) and rate scale (Herrera & Bonada DAFx-98). */
    double vibratoDepth = 1.0;
    double vibratoRateScale = 1.0;
    /** Character-preserving transposition (Serra & Bonada DAFx-98; O'Leary & Griffith
        DAFx-24): formant-preserving amplitude re-read plus a tilt change per octave. */
    bool transposeCharacter = false;
    double transposeTiltDbPerOct = -3.0;

    void toSparams(SPARAMS& out, double soundDurationSec) const;
    static SynthParams fromSparams(const SPARAMS& s, double soundDurationSec, bool useAll, bool usePhase);
};

} // namespace ats
