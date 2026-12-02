# ATS Resynth: current status

**This is the single live status document.** Older status sources
(`JUCE_REMOVAL_TASKS.md` §"Current execution status", `JUCE_REMOVAL_PARITY_AUDIT.md`,
`JUCELESS_PARITY_COMPLETION_SPEC.md` §1, `REPO_AUDIT_2026-09-18.md`) are
historical and carry a banner pointing here. Update this file in the same
commit as any change that moves a ledger row or closes a task.

**As of:** 2026-11-24, branch `remove-juce`. Evidence was produced at
`f2057a51` and ledgers promoted at `f708d883`.

## Verdict

JUCE is gone from the build and the product runs end to end on arm64, the
architecture Logic loads. The remaining gates need a person or an account
action:

1. a Logic session with the arm64 AU (T-204), and `auval` / the VST3
   validator on installed artifacts (ARCH-HOST-001);
2. GitHub Actions billing: CI jobs stopped starting after `9ace67e8` with
   "recent account payments have failed or your spending limit needs to be
   increased"; everything after that is verified locally only.

## Suites (local)

| Tree | Arch / config | Result |
|---|---|---|
| `build-arm64-ui` | arm64, wrappers + Visage UI probe + windowed | 108/108 (`-LE perf`) |
| `build-plugin` | x86_64 (Rosetta) wrappers | 101/101 |
| `build-review-ui` | x86_64 UI probe | 100/100 |
| `build-macos-arm64` | arm64 release artifacts | 98/98; `verify_macos_artifacts.sh` all gates |
| `build-asan` / `build-tsan` | arm64 core, `scripts/run_sanitizers.sh` | 93/93 each |

The `cmake` on this machine is an x86_64 binary: trees without
`CMAKE_OSX_ARCHITECTURES=arm64` build x86_64 under Rosetta.

## Ledgers

| Ledger | verified | implemented | deviated | blocked |
|---|---|---|---|---|
| Architecture (`tests/architecture/ats_juce_replacement_traceability.json`) | 30 | 2 (ARCH-HOST-001, DSP-METER-001) | 8 (DEV-SVCL) | 0 |
| UI (`tests/ui/ats_ui_parity_manifest.json`) | 19 | 31 | 0 | 3 (ADR-0004 P1 deferrals) |

## Audit tasks (`REPO_AUDIT_2026-09-18.md` §5)

| Task | Status | Where |
|---|---|---|
| T-001 fileMode + ignores | done | `47b7624f` |
| T-002 governing docs tracked | done | `43c96dc9` |
| T-003 commit the tree | done: one bulk commit (not sliced); it silently reverted one committed fix (`AnalyzeCurrent` routing), restored in `f41a0240` | `43c96dc9`, `39c82d22` |
| T-004 push | done | `origin/remove-juce` |
| T-005 CI covers branch + UI config | done (green through `9ace67e8`; now blocked by billing) | `fbdda346`, `ade20e1f` |
| T-006 AppleDouble cleanup | done | `scripts/clean_appledouble.sh` |
| T-101/102/103 red tests | done | `70538689`, `326d900b`, `438895dc` |
| T-104 CI gate | done (`-LE 'windowed\|perf'`) | `0cf0e136` |
| T-201 screenshot matrix | done | RMJ-031 |
| T-202 standalone live dispatch | done | RMJ-032 |
| T-203 arm64 windowed GUI | done except `auval` (needs install) | RMJ-031 §arm64 |
| T-204 Logic session | **open: needs a person** | — |
| T-205 differential wrapper matrix | done | `ats_vst3_differential_test` |
| T-301 release matrix | done | RMJ-100 |
| T-302 ledger promotion | done where evidence exists | `f708d883` |
| T-303 docs consolidation | done | this file |
| T-304 final packet / clean-clone build | packet written; clean clone builds; release gate not passed (open gates listed) | RMJ-110 |
| T-401 theme persistence | done (per-user preference) | `4cb22409` |
| T-402 copy/focus/keyboard parity | partial: preset names, toggle captions, §7.2 widgets, legacy `synDur` FULL / pivot Auto readouts; spec quoted-copy scan clean except §8.2 timeline readout | see open items |
| T-403 factory preset values | done | `ff52db63` |
| T-404 resize negotiation | done | `6ab26a68` |
| T-405 keyboard / output spectrum / meter | out of parity scope (ADR-0004), not started | — |

## Spectrum display review (2026-11-10)

The Visage spectrum painter was compared against the deleted JUCE
`SpectrogramPanel.cpp`. Port regressions fixed: playhead, onset markers and
Smearnov curves ignored the time zoom; frequency labels ignored the frequency
zoom; band labels were evenly spaced instead of on their bands; partials lost
their per-point alpha ramp; isometric partials and residual were not culled
(off-range data projected beside the floor) and had no depth cue; residual had
no filled ridge; envelope bins could take a negative weight at the top edge,
RDC had no edge taper; the envelope edit range ignored the viewport; footer,
hover readout and frequency-shape pivot were missing. One legacy defect fixed
on purpose: residual columns now cover the whole sound (tail columns were
silent). Details: `docs/spectrum-view-parity-decisions.md` §2026-11-10. The
spectrum screenshot matrix (RMJ-031) must be re-captured.

2026-11-11: the SESSION spectrum spans the centre and right columns, views
are one-click buttons, and a selected view no longer snaps back to Trace +
Residual (the host published that mode on every snapshot). See
`docs/spectrum-view-parity-decisions.md` §2026-11-11.

## ATSA engine fixes (2026-11-21, from the pyats review)

- `qatsh-atsa-partial-free-bands.patch`: the default combined synthesis
  dropped the residual of critical bands holding no active partial
  (`crotales.ats` played 40% of its residual energy; now 101%).
- `qatsh-atsa-trim-segment-average.patch`: `trim_partials` judged each short
  segment on a running SMR average over earlier segments.

Both are behavior-changing; see `patches/README.md`. Re-render any saved
comparison audio made with the default (oscillator) synthesis.

Evaluated and **not adopted** (resynthesis scored against the original with
pyats's multi-resolution spectral loss on the four `spectral-envelope-audio`
recordings, ATSA/plugin default analysis settings):

- pyats's *sinusoidality gate* (drop peaks whose time-reassignment offset
  exceeds a fraction of the window). At pyats's 0.02 it raised the loss by
  10-34% (1.6-20% with 40 ms windows); at 0.05-0.10 it was neutral within
  about 2% except the crotale, whose decaying partials it discards (+2.6% to
  +11%). Prototyped in ATSA and reverted.
- pyats's *rule-based analysis-settings suggestion* (lowest frequency = YIN
  pitch, highest = 1-2x spectral rolloff, class-based window/hop): -19% on
  the guitar but +12%, +21% and +135% (crotale, pitch read as 1367 Hz) on the
  others. Per-sound settings do matter (lowest frequency 100 Hz alone gave
  -12% on the vowel and -21% on the guitar), so an analysis-by-synthesis
  search warm-started from the current settings is the better route.

## Analysis auto-tune (2026-11-22)

ANALYSIS ▸ AUTO-TUNE runs an analysis-by-synthesis search
(`src/engine/AnalysisAutoTune`, adapted from pyats `autotune.py`) over the
lowest / highest frequency, window cycles and hop size. It starts from the
current settings, scores each candidate's resynthesis against the input with
a multi-resolution spectral loss plus a small per-partial penalty, keeps a
change only when it improves the score, and never raises the lowest frequency
above 0.9x the starting model's lowest strong partial (so a fundamental is not
pushed into the residual). The result is written as one undoable change and
the current model is re-analysed; CANCEL stops it. On the four
`spectral-envelope-audio` recordings (40 evaluations, 0.5-15 s): guitar -42%,
crotale -33%, vocal -14%, vowel phrase -53% loss. `tools/ats_autotune` runs it
on a WAV. Tests: `analysis_autotune_test`, `host_autotune_test`, and the
standalone dispatch matrix's AUTO-TUNE step.

Fixed alongside: in the VST3 build, ANALYZE CURRENT sent slot 0, so it analysed
morph source A instead of the current model (the host path had been fixed in
`f41a0240`; the VST3 controller and processor still used 0/1 only).

## Partial selection tools (2026-11-23)

The partial views' toolbar gains **Select...** and **Invert** (adapted from
pyats `selection.py`). Select... opens a panel over the spectrum: frequency
range (Hz), minimum SMR (dB), minimum level (dB) and duration range (s), each
optional; SELECT replaces the selection, ADD unites with it. Matching uses
whole-partial summaries carried on each `SpectralTrace` (mean frequency, mean
level, active seconds, mean SMR). Mean SMR comes from the analysis or, for
imported `.ats` files (which store none), ATSA's masking model per frame,
cached per model revision. Tests: `partial_selection_criteria_test`,
`host_partial_smr_test`, `spectrum_chrome_test`.

## Time edits and automation curves (2026-11-23)

- **Time edits** (adapted from pyats `clipboard.py`): in the planar views a
  lasso also sets a time range (shaded). Toolbar **Time...** offers copy,
  cut, delete, crop and paste at the playhead with or without a 2-frame
  crossfade (`TimeEditAction`, `src/core/AtsTimeEdit`). Paste inserts; seams
  crossfade amplitude (equal power), band energy (linear) and frequency only
  where both sides are active. Edits are undoable and clear the frame-aligned
  Smearnov overlays. Tests: `ats_time_edit_test`, `host_time_edit_test`.
- **Automation curves** (pyats `timewarp.py`, `pitchmap.py`,
  `spectralwarp.py`): time warp (output -> analysis position, same length),
  pitch (+/-24 st) and spectral warp (gamma 0.5-2 about the frequency-shape
  pivot or the estimated fundamental), all over output time
  (`src/core/AtsAutomationCurves`). Applied to the render copy after the
  static frequency shape; phases and slopes are dropped while active.
  `SetSoundCurveAction`; state v20 carries them. Tests:
  `ats_automation_curves_test`, `host_sound_curves_test` (440 -> 879 Hz at
  +12 st), `legacy_state_codec_test`.
- **SESSION timeline node editor** (spec §8.2): tabs MORPH / PITCH / TIME /
  WARP, RESET, click to add and drag a point, double-click to remove, the
  `"{t}s  {value}"` drag readout, axis labels; clicking the time strip seeks.
  MORPH edits send typed `SetMorphTimelineAction` points. `CurveEditorModel`
  holds the logic; test `curve_editor_model_test`.
- Follow-up (same day): shift-click a MORPH point to cycle the easing of the
  segment it starts (linear / ease in / ease out / ease in-out, drawn with
  `applyMorphCurve`'s formulas); BOUNCE saves the morph render of the current
  audition layer as WAV (`NativeFileDialogKind::bounceWav` ->
  `BounceMorphTimelineAction`); state v21 saves the typed morph points (time,
  amount, kind, easing), which used to be reduced to evenly spaced amounts on
  reload. Tests: `curve_editor_model_test`, `legacy_state_codec_test`,
  `host_sound_curves_test`, `preset_file_workflow_test`.

## Standalone audio device and MIDI input (2026-11-23)

The legacy JUCE standalone holder had both; the native app now does too.
An AUDIO header button (standalone only, via `VisageEditor::setAudioMenu`)
lists output devices ("System default" follows the macOS default through the
default-output unit; a named device is pinned through AUHAL) and MIDI inputs
(all sources, none, or one). Choices persist in `NSUserDefaults`
(`AudioOutputDeviceUID`, `MidiInputMode`, `MidiInputSourceID`); a saved device
that is gone falls back to the system default for that launch. Switching
devices stops the preview and re-prepares the host at the new rate.
`StandaloneMidiInput` decodes CoreMIDI UMP note on/off and CC 120/123 into an
SPSC queue drained by the render callback into `HostAdapter::process()`, the
same path as the VST3 event input (notes transpose the next render around
middle C). Test: `standalone_audio_midi_test` (menu rows and id decoding,
MIDI decoding, queue order/overflow, all-notes-off on selection change). Not
verified by hand: the popup itself and a real MIDI keyboard.

## Research-corpus features (2026-11-24)

A review of `/Volumes/Extreme SSD/Research` (the user's spectral/timbre paper
corpus) against the plugin produced the additions below. Every default
reproduces the previous render bit for bit; the state chunk is **v22** and the
registry grows from 81 to **93 parameters** (`release_matrix_test`,
`parameter_registry_test`, `host_lifecycle_test` and both artifact tests carry
the new contract). Suites after the change: `build-core-arm64` 116/116,
`build-arm64-ui` 121/121 (`-LE 'windowed|perf'`).

Analysis (ANALYSIS page, two new toggles; `AnalysisParams`, `AtsEngine::analyze`):

- **Reverse-time tracking** (Serra 1997): the tracker sees the reversed signal
  so its guides are locked before they reach the attack; the model is flipped
  back (`AtsResidualFixes::reverseFrames`), phases dropped.
- **Clamp residual to source** (Serra 1997): per frame and Bark band the
  residual energy is capped at the source's own band energy, measured with the
  same N / block / binning as ATSA's `residual-analysis.c`
  (`AtsResidualFixes::clampResidualToSource`).
- **Auto-tune residual terms** (`AnalysisAutoTune`): the score adds Serra's
  residual whiteness (lag-1..63 autocorrelation of input − phase-locked
  partials render; noise 0.018, tone 0.69) and Jehan/Johnston per-band
  tonality (SFM_dB / −60; noise 0.04, tone 0.90), weights 0.15 each. On the
  four `spectral-envelope-audio` recordings they changed no decision at a
  budget of 12; they only bite in close calls. `tools/ats_autotune
  --no-residual-terms` reproduces the old score exactly.

Render (SYNTHESIS page, CHARACTER and ANIMATION groups; `SynthParams`,
`AtsEngine::render`, applied on a copy after the automation curves):

- **Keep character when transposing** + **transpose tilt** (Serra & Bonada
  DAFx-98; O'Leary & Griffith DAFx-24): the global frequency factor (knob and
  MIDI) is realised in the model domain, amplitudes are re-read from each
  frame's True Envelope so formants stay put, a tilt of N dB/oct per octave
  of transposition is applied about 1 kHz, and partials crossing 0.95 Nyquist
  fade out (`AtsTransposeCharacter`). Covers the "formant-preserving pitch"
  gap in the feature matrix.
- **Vibrato depth / rate scale** (Herrera & Bonada DAFx-98): carrier = moving
  median plus one-period mean, modulation scaled 0..2 and resampled in rate;
  the amplitude ripple of a partial moving through formants is removed with
  the vibrato rather than kept as tremolo. `analyseVibrato` reports rate,
  depth and extent with Kaminskyj's 20-cent threshold (`AtsVibrato`; test:
  5.5 Hz ±40 cents read as 5.50 Hz / 40.0 cents).
- **Animation shimmer / jitter / rate** (Jensen's Timbre Model; Torvmark):
  low-pass Gaussian AM (dB rms) and FM (cents rms) with a shared + independent
  split (correlation 0.3) and emphasis on the three lowest partials
  (`AtsMicroModulation`).
- **Residual density** (Hanna DAFx-00/01): 1 = ATSA's single carrier per Bark
  band (unchanged); 2..32 render the whole residual in the plugin with N
  jittered carriers per band at 1/√N amplitude each (`AtsResidualSynth`;
  RMS within 6% of the ATSA reference at N = 1, 4, 16; out-of-band leakage
  −26 → −61 dB). Note Hanna's fluctuation effect is bounded by the band's
  BT product; the audible change is mainly smoothness and leakage.

Model tools (partial-view toolbar **Tools...**, each one undoable
`SpectrumEditCommand`; VST3 forwards them through the existing spectrum-edit
message):

- Smooth harmonic envelope (Klapuri 2003, `AtsSpectralSmoothness`): two-sided
  triangular mean of the octave neighbours in (log2 h, dB); a +20 dB outlier
  returns to within 3 dB of the 1/h line, unboosted partials move < 0.5 dB.
- Rough voice / growl sub-harmonics (Loscos & Bonada DAFx-04,
  `AtsSubharmonics`): octave-down copies with 3% period and 3 dB amplitude
  jitter up to 8 kHz, or the f0·(m + k/4) series.
- Clamp residual to source, high-pass residual below 300 Hz (Serra), remove /
  double vibrato, reverse time.

Smearnov and morph:

- **Transientness weight** (Molla & Torrésani, `AtsTransientness`): a sixth
  detection stream from the source audio, the ratio of the sparsity-based
  size estimates of a DCT-II (local cosine) and Daubechies-4 expansion per
  frame (clicks 0.996, steady sine 0.0002, white noise 0.65). With the weight
  on, each onset's blur/sharpen/exaggerate amount is also scaled by its index
  so tonal onsets are treated gently. Weight 0 is bit-identical.
- **Harmonic locked** correspondence (Hatch 2004 §4.4; choice 4 of
  `morphCorrespondenceStrategy`, `AtsMorphHarmonicCorrespondence`): partials
  labelled by harmonic number, matched within a semitone after pitch
  normalisation, unmatched ones paired with silence; static 100 Hz grid when
  no f0 is reliable.
- **Morph onset-aligned time warp** (Hatch 2004 §4.2, `AtsOnsetAlignedWarp`):
  onsets of A and B (Smearnov detector) are moved to α·(tB − tA) + tA with a
  5 ms unwarped attack hold and a 4:1 slope clamp, applied as same-length
  time maps on the prepared morph sources; α is the fixed morph amount.
- **Select... ▸ Min activity** (O'Sullivan & Fernström ICAD 2003): fraction of
  active frames with positive amplitude curvature, carried on `SpectralTrace`.

Descriptors: `AtsDescriptors` (centroid Hz/Bark, spread, skewness, kurtosis,
tilt, Serra/Bonada f0 and harmonic distortion, inharmonicity, Menon's
harmonic-rank centroid, tristimulus, odd/even, noisiness, per-band centroids,
attack centroid) and `tools/ats_describe <file.ats>` (CSV per frame plus a
summary footer). Not yet surfaced in the UI.

Tests added: `ats_transientness_test`, `ats_residual_fixes_test`,
`ats_residual_synth_test`, `ats_micro_modulation_test`, `ats_vibrato_test`,
`ats_descriptors_test`, `ats_transpose_character_test`,
`ats_spectral_smoothness_test`, `ats_subharmonics_test`,
`morph_harmonic_correspondence_test`, `ats_onset_aligned_warp_test`; extended:
`partial_selection_criteria_test`, `analysis_autotune_test`,
`legacy_state_codec_test` (v22), `spectrum_chrome_test` (Tools... button).

Review fixes (same day, after `fc56e877`): the residual clamp and the
transientness index read the source from the analysis start sample (ATSA frame
times are relative to it) and are skipped once a time edit or Reverse time has
re-timed the model (`ImportedSource::modelAlignedToAudio`; an undo does not
restore the flag, so the features stay off for that model until re-analysis);
the harmonic-locked f0 is a harmonic sieve instead of a per-frame median, which
read ~2 kHz on the host's one-entry-per-partial input; v22 doubles and the
residual density are validated on encode/decode; an auto-tune candidate whose
partials-only render fails now scores infinity. Tests: `ats_engine_test`
(offset clamp; fails before the fix), `morph_harmonic_correspondence_test`,
`legacy_state_codec_test`.

Not verified by hand: the Tools... popup, the new SYNTHESIS rows (the left
column is now taller than the panel at small window sizes; overflow rows hide),
and the audible result of each render option. Housekeeping done in the research
folder: the two dead `repos/` symlinks now point at the SSD checkouts and
`Feature_Matrix.md` was refreshed from the vault copy.

## Spectrum view menu (2026-11-24)

The narrow-well view chip ("Trace + Residual") opened one flat list of views
followed by the sources, with nothing marking the active view or source (the
in-window Visage popup does not draw `select()`). It is a nested menu again:
Current / A / B, each opening the seven views, with a bullet on the active
source and view and unloaded sources greyed out. A source row opens on click,
or after Visage's 400 ms hover pause, so a diagonal sweep across the other
source rows keeps the submenu. The wide-well source chip marks its active
source the same way. New windowed test `spectrum_view_menu_test` (1100 px
editor) picks every view of every source through the nested menu, plus the
diagonal path.


## Curve timeline docked under the spectrum (2026-11-25)

The SESSION curve editor (MORPH / PITCH / TIME / WARP, RESET, BOUNCE,
DETECT / APPLY) moved from the centre column into the spectrum panel, under
the spectrogram at its full width (`AtsSessionPage::centreRects`; lane
104 px, the panel grows by that much). Its plot takes the spectrum plot's x
extent and visible time range (`CurveEditorModel::setView`), so points,
playhead and seek line up with the partials and follow the spectrum's zoom
and scroll; the wheel over the lane works the shared time axis only
(time-zoom with command, time-pan otherwise). To make the room, the output
group (output trim, partials / residual gain) became a fourth right-column
tab, OUTPUT. Tests: `curve_editor_model_test` (zoomed mapping, off-view
points not hittable), `page_column_layout_test` (lane inside the spectrum
panel, same x and width as the well, well ≥ 200 px, every right tab fits).
Not verified by hand: wheel zoom/pan over the lane.

## Measurement benches and loss variants (2026-11-27)

Steps 1 and 2 of the investigation path from
`reports/ATS mathematical methods survey.md`. Defaults are unchanged and the
analysis output is byte-identical (checked with and without multi-resolution
by dumping every model array from builds before and after).

Two ATSA patches (26 in the stack now): `qatsh-atsa-nuttall-window.patch` adds
window type 4, Nuttall's continuous-first-derivative window (opt-in; the
plugin's `analysisWinType` list still has four entries, since a fifth would
shift saved automation), and `qatsh-atsa-stage-api.patch` exposes
`atsa_make_dwindow`, `atsa_ddm_slopes` and `atsa_track_frames` (the peak
matcher, moved out of `tracker()` verbatim) so the benches drive production
code.

**Estimator bench** (`tests/estimator_crb_bench.c`): reassignment, window-gain
amplitude and DDM slopes against the exact Cramer-Rao bound (numerical Fisher
information over the same N samples), -10 to 90 dB per-sample SNR, 8 signals,
N = 1025 and 2049.
- Isolated stationary tone: about 2x the bound at 30-50 dB for both windows,
  the usual efficiency loss of a windowed estimator.
- **Model bias, independent of the window, at any SNR**: 2 kHz/s chirp with a
  -40 Np/s decay at N = 2049, frequency 3.4 Hz (6 cents) off; 8 kHz/s chirp,
  1.4 Hz (2.5 cents) and 3.8 dB low; 2 kHz/s chirp, 0.48 dB low. Reassignment
  returns the frequency at the frame's energy centroid, not its centre (a
  decay moves the centroid 1.7 ms earlier: 3.4 Hz / 2000 Hz/s), and the
  window-gain table assumes a stationary main lobe. The DDM already computes
  what corrects both (its centre frequency Im b1, and b0), but only the slopes
  are kept. Addressed, opt-in, by `qatsh-atsa-ddm-center.patch` (below).
- Nuttall vs Blackman-Harris: noise-free floors drop in 7 of 8 signals
  (chirp rate 2.5-17x, stationary frequency 3-8.5x); with a neighbour 4 bins
  away Nuttall is 12-33% worse above 50 dB. At 30 dB the windows agree within
  2% except that case. Gains appear only above about 50 dB, so the default
  stays Blackman-Harris.

**Tracker bench** (`tests/tracker_bench.c`): the matcher on reference
partials with seeded jitter, 10% misses and 5 spurious peaks/frame, scored by
link precision/recall, fragmentation, purity and spurious absorption.
Clean, jittered and gappy separated partials are tracked perfectly. Failures:
crossing glides swap identity even undamaged (each split across 1.5 tracks,
75% purity), and with `SMR_cont` 0 (the default) matching uses frequency only,
so peaks 20-40 dB down steal tracks: 13-42% of spurious peaks are absorbed
into real tracks and crossing glides break into 13 fragments. That is the
baseline for slope- and amplitude-aware matching. (Also checked: a frame's
`n_peaks` is set to the running track count, which is upstream and looked like
an out-of-bounds read; it never differs from the array length, because dead
tracks persist as zero-amplitude peaks.)

**Residual audit**: band energies are sums of bin powers per frame
(`residual_get_band_energy`); no dB-domain averaging, nothing to fix.

**Loss variants** (`AutoTuneRequest::lossVariant`, `bandDivergenceWeight`;
defaults keep the old score). `Compressed` = flat-top window, log(1 + x),
squared l2 (Schwaer & Mueller 2023, without prime sizes);
`bandItakuraSaito` = bin-count-weighted Itakura-Saito divergence on the 25
critical bands. `tests/autotune_loss_ranking_bench.cpp` (51 s; ctest runs
`--quick`) scores 48 settings on 4 sounds with known partials and noise and
reports the Spearman correlation of each objective with true model error:
- current objective 0.533 mean (0.85 / 0.98 / 0.65 / -0.35); `Compressed`
  0.358, and on the semitone dyad it picks a setting that merges the notes
  (regret 1.94). With Hann instead of flat-top it ranks the dyad well (0.71),
  so the flat-top's wide main lobe is the cause; log(1 + x) alone is a wash
  (0.518 mean).
- adding Itakura-Saito at 0.25: 0.545; also dropping whiteness and tonality:
  0.551. Never worse on a sound, but the chosen setting is the same, so
  regret is unchanged; too small to change the default on 4 sounds.
- whiteness and tonality alone are anti-correlated with true error (-0.04,
  -0.10).
- breathy flute (noise at -24 dB): every objective is anti-correlated with
  partial accuracy (-0.75), so the loss is blind to partial errors on noisy
  sounds. The error scales of the truth metric (25 cents, 6 dB) are a
  judgement call.

**DDM window-centre peak estimates** (`qatsh-atsa-ddm-center.patch`, opt-in:
`ANARGS.ddm_center`, `AnalysisParams::ddmCenterPeaks`, not saved in state;
default analysis byte-identical). `atsa_ddm_estimate` also returns the
frequency and amplitude at the window centre and the residual of the unused
third DDM equation. Three gates came out of the benches:
- within about 3 bins of another component the DDM estimate is worse than
  the reassigned one (amplitude 0.65 vs 0.10 dB at 3 bins, 4.9 vs 1.5 dB at
  2 bins). Single components and 4+ bin neighbours keep the misfit (scaled by
  N/1024) below 2.3e-3 at 20 dB and up; 2-3 bin neighbours are above 7e-3.
  Gate: 5e-3;
- on near-stationary peaks the DDM amplitude is about 30% noisier with no
  bias to remove, so the replacement needs 0.25 Np of amplitude change or
  0.5 bins of glide across the window;
- frequency within half a bin and amplitude within 2x of the peak's values.

Per frame, at 30 dB with N = 2049: chirp 2k + decay 3.41 -> 0.024 Hz and
0.19 -> 0.012 dB; chirp 8k 1.43 -> 0.059 Hz and 3.79 -> 0.025 dB; decay -40
0.29 -> 0.011 dB (frequency 0.015 -> 0.018 Hz); stationary tones and
neighbours unchanged. End to end (ranking bench, 6 sounds x 48 settings,
`--ddm-peaks` vs default): partial error better on most settings for the
harmonic tone (29 better / 5 worse), bell (21/0), wide-vibrato voice (33/9)
and plucked string (33/1), worse on the semitone dyad (0/37, +0.01) and the
breathy flute gains 0.6% spurious energy on every setting. All end-to-end
changes are under 0.01 on a 0-3 scale: the truth metric weights partials by
energy, and the fast-moving partials are the weak upper harmonics. Kept
opt-in for that reason; a listening test on real recordings would decide it.

**Slope-aware assignment matcher** (`qatsh-atsa-assign-tracker.patch`,
opt-in: `ANARGS.tracker_mode = 1`, `AnalysisParams::assignmentTracker`, not
saved; default byte-identical; ASan/UBSan clean). Per-frame optimal
assignment over gated clusters (Hungarian), cost = linear-chirp prediction
mismatch from both peaks' DDM slopes + slope-corrected amplitude change + gap
penalty, tracks sleep through track_len missed frames, tracks that
trim_partials would zero are dropped inside the matcher. Not done: the
CRB-calibrated cost (ATSA has no per-peak SNR) and whole-file min-cost flow.
- `tracker_bench`: as good as or better than greedy in every scenario.
  Crossing glides keep identity (purity 0.75 -> 1.00 clean; 13.5 -> 1.0
  fragments with spurious peaks); spurious peaks absorbed into real tracks
  13-42% -> 0-5.5%; dense inharmonic clean purity 0.92 -> 1.00.
- End to end (ranking bench `--assign-tracker`, 6 sounds x 48 settings):
  median partial counts move toward the truth on tonal sounds (vibrato voice
  31 -> 15 for 15 harmonics, harmonic tone 53 -> 30 for 10, bell 8 -> 6 for
  5) but away from it on the semitone dyad (46 -> 72 for 8) and the breathy
  flute (408 -> 930 for 5), where noise peaks now form short, clean tracks
  that survive trimming, and the flute's noise error worsens on 44 of 48
  settings. Greedy hides the same junk in a few long gappy tracks. The
  missing piece is a track-level sinusoid test, not better matching.

**Track-level sinusoid test** (`qatsh-atsa-track-test.patch`, opt-in:
`ANARGS.track_test`, `AnalysisParams::trackTest`, ANALYSIS toggle "Track
sinusoid test" = parameter `analysisTrackTest` (#94), saved from state v23;
default byte-identical; ASan/UBSan clean). After `optimize_sound`, a partial
whose mean power is more than 25 dB below the strongest partial's and whose
frequency does not follow its own DDM slopes (RMS frame-to-frame mismatch
above 0.1 bins, or no two consecutive frames) is zeroed, so its energy goes to
the residual.
- First version used mean SMR < 52 dB. A level check (`--gain-db`) showed
  ATSA's SMR is partly absolute: at -20 dB input it removed real partials
  (plucked string worse on 46/48 settings, partial error +0.13). Replaced by
  the relative-power condition, chosen on per-partial features at +10, 0 and
  -20 dB: at most 0.07% of real energy removed at any level.
- End to end vs off (6 sounds x 48 settings): breathy flute better on 48/48
  at 0 dB (median -0.082, best 0.139 -> 0.094) and +10 dB (median -0.094);
  neutral at -20 dB, where the -60 dB peak floor already drops most noise
  peaks. Sounds with faint noise: unchanged at -20 and 0 dB (harmonic + breath
  +0.003), but at +10 dB their noise error rises by a median 0.002-0.019
  (removed weak partials raise a residual already above the true noise).
- Listening (non-blind, one listener) preferred the first version on the
  flute; the revised version is re-rendered in
  `reports/bench-sounds/compare/` (first version kept in
  `compare (first rule)/`). Write-up with sources:
  https://claude.ai/artifact/DmctLwGRMhgZddwz9ofy9Z
- Rejected partials stay in the model as all-zero rows.

## Per-peak noise floor and floor gate (2026-11-27)

Steps 0 and 1 of the path toward a likelihood-based track test: a noise floor
on every peak, and measured statistics of noise peaks and noise tracks in
place of a theory that does not exist for cosine-sum windows. Defaults are
unchanged and the default analysis is byte-identical (hash of every model
array, 6 sounds x 2 window sizes x greedy/assignment x multi-resolution x
track test, builds before and after).

`qatsh-atsa-peak-floor.patch` (30 in the manifest now; opt-in:
`ANARGS.peak_floor`, `ANARGS.floor_gate_db`, `AnalysisParams::peakFloorGateDb`,
not saved in state, no UI). `ATS_PEAK.nfloor` is the local floor as an
amplitude, 0 where no floor is visible; the method and its limits are in
`patches/README.md`. `nfloor` stops at the peak: `ATS_SOUND` does not carry
it yet, which the track-level test (step 2) needs.

**`tests/noise_track_bench.c`** (ctest runs `--quick`, 50 s; full run 2 min),
all through `peak_detection`, `atsa_peak_floor` and `tracker()`:
- Floor calibration: bias within 0.1 dB and sd 1.3-1.5 dB on white, pink and
  red noise, for Blackman-Harris and Nuttall. (Interpolating the floor
  linearly in frequency left red noise 0.4 dB low with a heavy tail; it is
  now linear in log power against log frequency and continued below the
  first block, which is exact for power-law noise.)
- Noise peaks: 0.25 per window bin (one every 4 bins, the spacing of
  harmonics under the 4-cycle rule) for both windows and all three colours.
  Share more than g dB above the floor, white: 58% at 0, 6% at 6, 1.2% at 8,
  0.17% at 10, 0.07% at 12 (the last is the 0.06% of peaks with no floor).
- Cost: a sinusoid survives a 12 dB gate with probability 0.44 at 12 dB
  above the floor, 0.84 at 14, 0.99 at 16; an 8 dB gate 0.97 at 12 dB.
- Harmonic tone in noise: steady partials at any spacing from 4 window bins
  up keep 100% of their peaks under a 12 dB gate (the floor is reported
  unknown up to 12 bins when the partials are 30 dB or more above the noise,
  and is 1-3 dB high from 16 up). With 6 Hz vibrato the partials that glide
  less than half their spacing per window keep 98% or more; the ones that
  glide further are mostly dropped (as few as 12% of all peaks kept at 3%
  depth and 6 bins).
- `tracker()` on noise only, win 2049: with no gate the greedy matcher turns
  84% of white-noise energy into partials (2,388 segments/s, 923/s of them
  58 ms or longer); the assignment matcher 72%. Gate 8 dB: 2.4%; 10 dB:
  0.4%; 12 dB: 0.03% and 1.5 segments/s, none long. Pink at 12 dB: 0.35%;
  red: 1.0% (27% before the log-frequency interpolation). The fixed-threshold
  track test alone removes nothing from white noise under the greedy
  matcher.

**End to end** (`autotune_loss_ranking_bench --floor-gate G`, 6 sounds x 48
settings, true error on a 0-3 scale):
- Breathy flute: better on 48/48 at 8 and 10 dB (median -0.086 / -0.082,
  best 0.139 -> 0.080 / 0.082), 47/48 at 12 dB. That matches the track test
  alone (median -0.082, best 0.094) from the other end of the pipeline.
- Other sounds at 8 dB: no change in the best setting; worst single setting
  +0.011 (harmonic + breath). At 12 dB the worst is +0.034 (plucked string).
- With the assignment matcher (gate 12): flute better on 48/48, median
  -0.136, best 0.129 -> 0.087, so the gate removes that matcher's
  noisy-sound failure as the track test does.
- Gate and track test together are no better than either: flute worse on
  34/48 by a median 0.004.
- Level, 12 dB gate: at -20 dB the flute is worse on 36/48 by a median
  0.005 (the -60 dB peak floor has already dropped most noise peaks) and one
  plucked-string setting loses 0.19 (lowest 40 Hz, 6 cycles); the rest are
  unchanged. At +10 dB the flute is better on 48/48 (median -0.083) and
  sounds with faint noise lose a median 0.002-0.007, the same pattern as the
  track test.
- Level, 8 dB gate: at -20 dB unchanged apart from one plucked-string
  setting (+0.05) and the flute within +-0.014; at +10 dB the flute is better
  on 48/48 (median -0.088, best 0.137 -> 0.078) and the faint-noise sounds
  lose the same 0.002-0.007.

Not done: `nfloor` in the file format; the CRB-calibrated link cost, which
this unblocks; listening.

## Track-level noise test with a stated error rate (2026-11-27)

Step 2. `qatsh-atsa-track-lr.patch` (31 in the manifest; opt-in:
`ANARGS.track_test = 2`, `ANARGS.track_alpha`,
`AnalysisParams::trackLikelihoodTest` / `trackTestAlpha`, not saved in state,
no UI; default analysis byte-identical, same hash check as above). It
replaces the two fixed thresholds of the track test (25 dB below the
strongest partial, 0.1 bins of slope mismatch) where a noise floor is known.

For each sounding segment, every frame with a floor contributes
z = -ln S0((amp / floor)^2), S0 being the measured probability that a peak
of noise stands that high (8 million peaks; one curve for all five windows).
Under the noise hypothesis the sum over L frames is Gamma(L, 1), corrected
for frame overlap, and the segment is removed when that tail probability
exceeds alpha (default 0.001). So alpha is the share of noise segments kept,
and a weak partial is kept once it has lasted long enough. Segments with a
floor on fewer than half their frames (dense harmonics) fall back to the old
rule. Kept segments are labelled sinusoid or unresolved (above the noise but
not following their own slopes); the label changes nothing yet and is the
hook for a doublet fit.

Three things the bench forced:
- The unit is the segment, not the partial: the greedy matcher reuses a
  partial for unrelated segments, and per partial 6-26% of white-noise
  tracks passed at a nominal 0.1%.
- The test runs between gap filling and `trim_partials`, which keeps a short
  segment only when its SMR is high and so hands on the loudest noise.
- The greedy matcher continues a track with the nearest peak in frequency,
  and a tall noise peak is the nearest one over a wider range (no other
  maximum fits inside its main lobe). Its null curve is measured separately
  and sits 0.2-0.4 higher.

`noise_track_bench` sections F and G:
- Share of noise segments passing at alpha 0.1%, white noise: assignment
  matcher 0.06% / 0.13% / 0.28% at hop 0.125 / 0.25 / 0.5; greedy 0.01% /
  0.18% / 1.2%. Pink and red: up to 0.4% at hops to 0.25, 0.8-2.0% at 0.5.
  The greedy matcher at half-window hop is not calibrated and I have no
  explanation beyond the selection effect above.
- White-noise energy left in partials (win 2049, hop 0.25): greedy 84% ->
  1.0%, assignment 72% -> 0.06%.
- Steady sinusoid kept (hop 0.25, greedy, 16 trials a cell): 8 dB above the
  floor, 16/16 from 250 ms; 6 dB, about 80% from 500 ms; 14 dB, 16/16 from
  60 ms. The 8 dB peak gate keeps half the peaks of an 8 dB sinusoid at any
  length.

End to end (`--track-lr`, 6 sounds x 48 settings):
- Breathy flute: better on 48/48 (median -0.092, best 0.139 -> 0.085), and
  better than the fixed-threshold test on 44/48 (median -0.009).
- Alpha from 0.01 to 0.00001 changes no sound's median and the flute's best
  by 0.001: the segments it decides are far from the threshold.
- Other sounds: best setting unchanged except +0.001 on two; harmonic +
  breath worse on 45/48 by 0.0026 (as with the old test). Worst single
  setting: plucked string +0.095 at lowest 70 Hz, 2 cycles, where partials
  are under 4 bins apart and the floor is read from them.
- Level: neutral at -20 dB; at +10 dB the flute is better on 48/48 (median
  -0.103) and the faint-noise sounds lose a median 0.003-0.018 (plucked
  string worst +0.12 at the same 2-cycle setting).
- Assignment matcher with the test: flute better on 48/48, median -0.156.

Not done: the doublet branch (a two-component fit for "unresolved"
segments), which needs the cluster-local joint fit of step 3; UI and state
for the new mode; listening.

## Joint fit of close peaks (2026-11-27)

Step 3. `qatsh-atsa-cluster-fit.patch` (32 in the manifest; opt-in:
`ANARGS.cluster_fit`, `AnalysisParams::clusterFit`, not saved in state, no
UI; Blackman-Harris and Nuttall windows; default analysis byte-identical).

Every per-peak estimator assumes its peak is alone under the main lobe.
Peaks under 3.5 window bins apart (and within 40 dB) are now fitted together
over the bins they share: each component is c e^{jwt}(1 + gamma t), whose
transform is c W - j c gamma S with W and S tabulated from the window, so
the fit is linear; Im gamma is the frequency error, the frequency is moved
by it and the fit repeated until it stops. Amplitude, phase and amplitude
slope come out at the window centre. There is no chirp term: a group is
taken only if the iteration converges and the relative residual is under
3e-4, and is otherwise left exactly as it was.

`tests/cluster_fit_bench.c` (Blackman-Harris 2049, 40 dB per-sample SNR
unless said; errors RMS in window bins and dB, before -> where fitted):
- Steady pair, equal levels: 3 bins 0.040 -> 0.0005 and 0.10 -> 0.003 dB;
  2.5 bins 0.21 -> 0.0005 and 0.50 -> 0.003 dB; 2 bins 0.26 -> 0.0007 and
  0.93 -> 0.003 dB (taken 96%). Three components 2.5 bins apart: the same.
- Weaker of a pair 12 dB apart: 2.5 bins 0.22 -> 0.002 bins and 1.1 -> 0.011
  dB; 2 bins 0.48 -> 0.002 and 3.2 -> 0.012 dB.
- Decaying at -20 Np/s: 2.5 bins 0.21 -> 0.010 bins, 0.53 -> 0.09 dB.
- 500 Hz/s chirp: taken 18-32% at 2.5-3 bins and all the time at 2 bins,
  where it still helps (0.19 -> 0.065 bins); 2 kHz/s: never taken.
- At 20 dB SNR the gain is smaller but present (2.5 bins: 0.20 -> 0.004).
- An isolated component and harmonics 4 bins apart are not touched.
- The pair must show as two peaks. At 2 bins and equal levels that is 62% of
  frames, at 12 dB apart 28%: in the rest there is one merged peak and
  nothing to fit.

Two things the bench caught: a 1e-3 residual limit let a 500 Hz/s chirp
through with a worse answer for the weaker component; and peak lists are not
in frequency order (reassignment moves side-lobe maxima onto the nearest
ridge), which silently dropped 20-30% of groups at 60 dB SNR until weak peaks
were passed over when forming a group.

End to end (`--cluster-fit`, 6 sounds x 48 settings): semitone dyad better on
42/48 with the greedy matcher (median -0.032, partial error -0.034, best
single setting -0.24) and 40/48 with the assignment matcher (median -0.028);
no other sound moves by more than 0.003 except one plucked-string setting
that improves by 0.07. The dyad's best setting is unchanged (0.346): there
the window is long enough that the pair is 4 bins apart anyway.

Not done: splitting a merged peak into two (the doublet resolver), which is
what the remaining dyad error and the "unresolved" label of the track test
need; a chirp term; covariance out of the fit for a calibrated link cost;
`frq_slope` of fitted peaks is still the DDM's.

## Doublet split (2026-11-27)

`qatsh-atsa-doublet-split.patch` (33 in the manifest; opt-in:
`ANARGS.doublet_split`, `AnalysisParams::doubletSplit`, not saved, no UI;
Blackman-Harris and Nuttall). A lone peak is split in two when one modulated
component (linear, then quadratic modulation) cannot explain the band and
two steady components fit it at least ten times better, with a residual
under 3e-4; details in `patches/README.md` and `atsa.h`.

`tests/cluster_fit_bench.c`, second part (share of merged pairs split;
Blackman-Harris 2049, 300 trials a cell):

| apart | SNR | 2.0 | 1.75 | 1.5 | 1.25 | 1.0 | 0.75 bins |
|---|---|---|---|---|---|---|---|
| 0 dB | 60 | 1.00 | 1.00 | 1.00 | 1.00 | 1.00 | 1.00 |
| 0 dB | 40 | 1.00 | 1.00 | 1.00 | 1.00 | 1.00 | 0.98 |
| 0 dB | 20 | 1.00 | 1.00 | 0.98 | 0.90 | 0.73 | 0.34 |
| 6 dB | 40 | 0.22 | 0.64 | 1.00 | 1.00 | 1.00 | 0.97 |
| 6 dB | 20 | 0.18 | 0.69 | 1.00 | 1.00 | 0.94 | 0.57 |
| 12 dB | 40 | 0.64 | 1.00 | 0.93 | 0.92 | 0.93 | 0.91 |
| 12 dB | 20 | 0.65 | 0.97 | 0.92 | 0.93 | 0.85 | 0.40 |

Where split, errors at 40 dB are about 0.001 bins and 0.01 dB (0.004 bins and
0.05 dB for the weaker of a pair 12 dB apart at 1 bin). False splits of a
single partial (steady, decaying, 500 Hz/s and 2 kHz/s chirps, tremolo,
vibrato, vibrato of 0.3-1.5 bins with an attack) and of noise peaks, at
N = 2049 and 4097 and 60/40/20 dB: 0 in every cell but one (0.3%).

Unequal pairs 1.75-2 bins apart are split least (22% at 6 dB). Widening the
fitted band from 2.5 to 3.5 bins and the distance guard to 2.6 made every
row worse (6 dB at 2 bins: 0%) and was reverted. Untested guess: in those
frames the weaker component leaves a small maximum of its own, so the peak
is not "lone" and the case belongs to the cluster fit.

End to end (`--cluster-fit --doublet-split` against `--cluster-fit`):
semitone dyad better on 39/48, none worse, median -0.28, best single setting
-0.89; no other sound changes on any setting. The first version, without the
quadratic one-component check, split vibrato partials on 50-100 ms windows
(harmonic + breath worse on 19/48, up to +0.32; dyad median -0.39). The
bench's vibrato case was narrowed to deviations of 0.3-1.5 bins, where it
fails without the check and passes with it.

Verified on the final code: `ctest` 123/123, default analysis byte-identical
(hash check as above), AddressSanitizer and UBSan clean on the bench and on
full analyses with every new option on, patch stack reproduces the tree.

Not done: a chirp term; tracker use of the split (a pair now appears and
disappears less, but nothing tells the matcher two tracks are one doublet);
UI and state.

## Calibrated link cost: tried, not kept (2026-11-27)

Step 4a. The assignment matcher's hand-set cost was replaced, as a third
`tracker_mode`, by one built from estimator statistics: the frequency and
log-amplitude mismatch of a link, each divided by a variance
K (1/r_p + 1/r_q) / 2 + Q, r the peak-to-floor power ratio from
`ATS_PEAK.nfloor`, with a chi-square gate and log-variance terms. The code
is not in the tree (a copy of the matcher with it is not kept either; the
description here is enough to rebuild it in an hour).

What was measured and is worth keeping:
- The 1/r law holds from 20 to 50 dB and K does not depend on window size,
  but depends steeply on hop ratio, because the errors of overlapping frames
  largely cancel:

  | hop / window | 0.125 | 0.25 | 0.5 |
  |---|---|---|---|
  | K_f (bins^2) | 0.0046 | 0.38 | 5.1 |
  | K_a (nepers^2) | 0.0021 | 0.098 | 1.8 |

  So at a quarter-window hop a 20 dB peak links to 0.06 bins and 0.03 Np, a
  50 dB one to 0.002 bins.
- End to end (6 sounds x 48 settings, against the hand-set assignment cost):
  with Q = 0.05 bins / 0.05 Np the dyad is worse on 46/48 (median +0.10,
  best 0.346 -> 0.455) and only the flute gains (47/48, fewer noise links,
  which the track test already removes). Loosening Q to 0.15 / 0.25 and
  0.3 / 0.5 walks every sound back toward the hand-set result (dyad worse
  on 45 and 40 of 48 by 0.03 and 0.007) without passing it; with the track
  test, cluster fit and doublet split on, the two costs differ by under
  0.001 at the median on every sound but the dyad.

Reading: at the levels of real partials the measurement noise is one or two
orders below what partials actually do between frames (beating, vibrato
curvature, bias next to neighbours), so the cost is set by Q, and Q is a
hand-set tolerance again. The review of the survey said as much in advance.
A calibrated cost needs a model of Q per partial (for instance from the
track's own innovation history), not better constants.

Whole-file min-cost flow was not built. It needs a link cost that beats the
hand-set one first; and the one failure flow is known to fix, identity at
crossings, the assignment matcher already fixes on `tracker_bench`.

## Noise floor under resolved partials (2026-11-28)

`qatsh-atsa-resid-floor.patch` (34 in the manifest; opt-in:
`ANARGS.resid_floor`, `AnalysisParams::residFloor`, not saved, no UI;
Blackman-Harris and Nuttall; only read when the gate or the likelihood test
is on). The floor of 2026-11-27 gives no value where main lobes cover half a
block, which for a harmonic sound is every block with partials under 16
window bins apart; peaks there were kept by the gate and judged by the old
fixed rule in the track test. Here the coherent peaks are fitted jointly and
subtracted from the frame's spectrum, and the floor is read from what is
left, corrected for the noise the fit removes. Details in `atsa.h` and
`patches/README.md`.

`tests/noise_track_bench.c` section H (harmonics in white noise,
Blackman-Harris 2049, per frame; share of blocks given a floor, error in dB):

| partials above noise | spacing (bins) | steady | 1% vibrato | 8 Np/s decay |
|---|---|---|---|---|
| 50 dB | 3.5 and under | none | none | none |
| 50 dB | 4 | 1.00, -1.8 | 0.92, +11.3 | 1.00, -5.2 |
| 50 dB | 5 to 8 | 1.00, -1.1 to -0.6 | 1.00, +7.9 to +9.0 | 1.00, -3.4 to -1.4 |
| 50 dB | 12 to 24 | 1.00, -0.3 to -0.1 | 0.88-0.94, +1.5 to +3.1 | 1.00, -0.9 to -0.5 |
| 30 dB | 3.5 and under | none (4% at 2.5) | none | none |
| 30 dB | 4 | 0.83, -2.6 | 0.25, -3.5 | 0.81, -7.6 |
| 30 dB | 5 to 8 | 1.00, -0.8 to -0.3 | 1.00, -3.2 to -0.7 | 1.00, -3.0 to -1.3 |
| 30 dB | 12 to 24 | 1.00, -0.5 to -0.2 | 0.87-0.93, -0.4 to +1.1 | 1.00, -0.9 to -0.4 |
| 15 dB | 5 to 24 | 0.56-0.90, -0.3 to +0.2 | 0.71-0.90, -0.2 to +1.0 | 0.67-0.88, -0.2 to +0.5 |
| noise only | | 1.00, -0.4 | | |

Per-frame sd is 1.4-2.6 dB; the tracker takes the median over 0.1 s.

What the numbers say:

- From 5 bins up the floor under steady and decaying partials is within
  about 3 dB, on the low side (a low floor keeps noise; it does not remove
  partials).
- Under vibrato the floor is the larger of the noise and what the model
  leaves of a gliding partial, about 40 dB below it: right at 30 dB, 8-11 dB
  high at 50 dB.
- Under 4 bins there is no floor. Partials that close fail the coherence
  test, so they are told from noise by how much of the block the detected
  peaks explain together (noise keeps 9-19% of its energy, partials 3-3.5
  bins apart and 15 dB up at most 1.2%), and the block is marked as having
  no floor of either kind. Before this the plain floor could be read off
  such partials.
- Known wrong case: partials 2.5 bins apart and only 15 dB above the noise
  merge into fewer peaks, pass both checks and get a floor 18 dB high.
- Cost: 0.5-1.0 ms per frame at this window size.

Noise-only calibration of the track test is unchanged with the option on
(section F, all 18 rows within 0.002 of the values without it).

End to end (`autotune_loss_ranking_bench`, 6 sounds x 48 settings, each
option with `--resid-floor` against the same option without):

| | partial error better / worse | spurious better / worse | noise error better / worse |
|---|---|---|---|
| likelihood test, greedy | 16 / 3 | 19 / 17 | 35 / 35 |
| likelihood test, assignment | 36 / 5 | 21 / 2 | 41 / 34 |
| 8 dB gate | 11 / 20 | 47 / 1 | 33 / 65 |

- The plucked-string regression of the likelihood test is gone: its worst
  setting against the default analysis went from +0.095 to +0.004 (greedy;
  with the assignment matcher the largest change on that sound is -0.027).
  Harmonic + breath worst case +0.018 to +0.012.
- Medians do not move on any sound (all 0.0000), and best-setting errors are
  unchanged except the flute with the 8 dB gate, 0.080 to 0.088.
- The gate removes more noise (spurious better on 47 of 288, worse on 1) and
  the total does not improve, because the noise error rises. Signed band
  errors show why: where there are no partials at all, the rendered residual
  is 1.0-1.5 dB above the reference noise in every band (flute, bands 14-25:
  +0.9 to +1.5 dB with the gate; harmonic + breath: +1.1 to +1.6 dB with the
  default analysis). Noise tracked as partials had been hiding that, with
  bands 3-5 dB low. So the residual path itself is about 1.3 dB hot, and that
  is the "noise removers hurt faint-noise sounds" item of 2026-11-27. Not
  fixed here: it would change the default render.

Verified: default analysis and every earlier option byte-identical (ranking
CSVs for the default, the likelihood test, the 8 dB gate and
assignment + likelihood equal to the 2026-11-27 runs), patch stack
reproduces the tree, AddressSanitizer and UBSan clean on sections E, F and H
with the option on and on full analyses with every opt-in option on.

## Track-test evidence in the auto-tune score: tried, not kept (2026-11-28)

The open item was that on the breathy flute the auto-tune objective ranks
settings against their true error (Spearman -0.35 with the default analysis,
regret 0.155). Two terms built from the likelihood test's per-segment
verdicts were added to the score and measured on the 6 x 48 grid; neither is
kept, and their code (a report-only mode of the test, an evidence struct on
the analysis output, a weight on the request) was removed.

What the flute's error is made of, default analysis, mean over the 16
settings at each hop:

| hop | true noise error | spectral loss | noise captured |
|---|---|---|---|
| 0.5 | 0.059 | 3.458 | 0.546 |
| 0.25 | 0.116 | 3.315 | 0.615 |
| 0.125 | 0.155 | 3.187 | 0.652 |

With a shorter hop the partials that track noise follow it more closely, the
resynthesis matches the spectrogram better and the spectral loss falls, while
the residual loses that energy and the noise model gets worse. The loss is
measuring fidelity correctly; what it cannot see is which part of the model
carries the noise.

1. Noise share: energy of the segments the test reads as noise over all
   partial energy. Flat across settings (flute 0.047-0.055, every other sound
   0.003 at most), so it cannot rank them: correlations and regrets unchanged
   to three decimals at weights 0.5 to 4, for the default analysis, the 8 dB
   gate and the likelihood test.
2. Noise captured: energy of those segments over that energy plus the
   residual's, both in the time domain. It moves the right way on the flute
   (table) but over a range of 0.25 against 0.9 for the spectral loss, and it
   is not zero on clean sounds (harmonic + breath up to 0.13).

| objective, default analysis | flute Spearman / regret | mean Spearman / regret over 6 sounds |
|---|---|---|
| current | -0.35 / 0.155 | 0.66 / 0.031 |
| + 1 x captured | -0.33 / 0.155 | 0.67 / 0.043 |
| + 2 x captured | -0.26 / 0.198 | 0.68 / 0.050 |
| + 4 x captured | -0.17 / 0.296 | 0.69 / 0.067 |

   At +10 dB input no weight helps (mean regret 0.177 unchanged at 0.5,
   0.213-0.250 at 1 to 4). With the 8 dB gate, weights 0.5-2 lower the flute's regret from
   0.094 to 0.051 and the mean from 0.038 to 0.031, at the cost of harmonic +
   breath (Spearman 0.68 to 0.39).

Also checked: choosing settings with the objective of a cleaned analysis
(assignment matcher + likelihood test) and applying them to the default
analysis. Flute regret falls from 0.155 to 0.021 but plucked string rises
from 0.019 to 0.106 and wide vibrato voice from 0.006 to 0.071; mean 0.037
against 0.031.

What does work was already measured on 2026-11-27: analysing with the
assignment matcher and the likelihood test, the same objective has Spearman
+0.34 and regret 0.030 on the flute and the best mean correlation of any
configuration (0.77). The fix for this item is in the analysis, not in the
score.

## Auto-tune search: Gaussian-process mode and excerpt screening (2026-11-28)

One opt-in addition to `AnalysisAutoTune` (`AutoTuneRequest::search` and
`seed`; the default keeps the original coordinate descent and the host does
not set them), and one that was measured and removed (excerpt screening).
`AutoTuneStep::evaluation` records which evaluation produced each accepted
step.

**Gaussian-process search** (`AutoTuneSearch::GaussianProcess`). A lattice
around the start (lowest frequency x 2^(k/2) for k = -4..12 up to the
fundamental guard, highest frequency x 0.25..2.25, 1-8 cycles, three hops;
up to 2856 settings). Eight evaluations at the start and at seeded Halton
points, then expected improvement under a Matern 5/2 model with one length
scale per setting on log2 axes (64 random draws per step, log-normal prior,
nugget from three values) until 60% of the budget is spent, then the
original coordinate descent from the best point for the rest. Without the
closing descent it only drew level with descent at the full budget (mean
2.587 against 2.592 over the 11 cases where descent is not stuck), because
the lattice is coarser than descent's steps; with it:

`autotune_loss_ranking_bench --search`, budget 40, 10 seeds, objective
reached after 20 / 40 evaluations (lower is better; worst seed in brackets),
and true error of the settings chosen:

| sound, default start (20 Hz, 4 cycles, hop 0.25) | descent | Gaussian process | true error descent / GP |
|---|---|---|---|
| harmonic + breath | 2.511 / 2.403 | 2.432 / 2.386 (2.428) | 0.150 / 0.180 |
| inharmonic bell | 2.404 / 2.327 | 2.342 / 2.330 (2.338) | 0.151 / 0.130 |
| semitone dyad | 3.024 / 3.024 | 3.020 / 3.013 (3.024) | 0.444 / 0.445 |
| breathy flute | 3.714 / 2.954 | 3.049 / 2.998 (3.052) | 0.257 / 0.201 |
| wide vibrato voice | 2.567 / 2.333 | 2.321 / 2.313 (2.325) | 0.227 / 0.306 |
| plucked string | 2.748 / 2.748 | 2.668 / 2.657 (2.678) | 0.407 / 0.427 |
| mean | 2.828 / 2.631 | 2.639 / 2.616 | 0.273 / 0.281 |

| sound, poor start (200 Hz, 2 cycles, hop 0.125) | descent | Gaussian process | true error descent / GP |
|---|---|---|---|
| harmonic + breath | 2.428 / 2.399 | 2.418 / 2.380 (2.399) | 0.179 / 0.267 |
| inharmonic bell | 2.324 / 2.324 | 2.323 / 2.323 (2.324) | 0.116 / 0.123 |
| semitone dyad | 3.982 / 3.982 | 3.307 / 3.021 (3.075) | 2.285 / 0.440 |
| breathy flute | 3.071 / 3.039 | 3.038 / 2.993 (3.004) | 0.173 / 0.224 |
| wide vibrato voice | 2.308 / 2.308 | 2.311 / 2.301 (2.338) | 0.259 / 0.277 |
| plucked string | 2.657 / 2.657 | 2.733 / 2.723 (2.743) | 0.415 / 0.483 |
| mean | 2.795 / 2.785 | 2.688 / 2.624 | 0.571 / 0.302 |

- At 20 evaluations the model-guided search is ahead on 9 of 12 cases and
  from the default start has about what descent has at 40 (2.639 against
  2.631).
- At 40 it is ahead on 8, level on 1, behind on 3 (bell by 0.003, flute from
  the default start by 0.044, plucked string from the poor start by 0.066).
- Descent stops at its start on the dyad from the poor start (no neighbour
  improves; true error 2.29). The other search does not: 3.02, true error
  0.44. That case is all of the difference in the poor-start means.
- A lower objective did not give a lower true error: the chosen settings
  are slightly worse on average (0.281 against 0.273 from the default start;
  0.275 against 0.229 from the poor one without the stuck case). The
  search is no longer what limits the auto-tune; the objective's ranking is
  (regret table of 2026-11-27 and the section above).

**Excerpt screening: tried, not kept.** The idea: run the search on a short
excerpt and score only the best few settings on the whole sound.

- Ranking check (`--excerpt 0.5`, the 48-setting grid, first 0.5 s of each
  1.5 s sound): the excerpt's objective ranks the settings almost as the
  whole sound's does (Spearman 0.88 for the dyad, 0.95-0.995 for the others),
  the whole sound's best setting is in the excerpt's best quarter for all six
  sounds, and screening picks the same setting at 0.58 of the cost. At
  0.25 s the longest windows of the grid no longer fit and give no model.
- In the search it failed. Implemented as: search on the loudest window of
  the given length, then score the start and the best three accepted
  settings on the whole sound. On 6 s versions of the sounds with a 2 s
  excerpt (budget 40, 3 seeds; `--seconds 6`):

| | objective reached (mean of 12) | true error | seconds per run |
|---|---|---|---|
| descent | 2.776 | 0.372 | 34.2 |
| descent, screened | 2.997 | 0.545 | 21.5 |
| Gaussian process | 2.673 | 0.223 | 25.7 |
| Gaussian process, screened | 2.855 | 0.319 | 11.1 |

  Of the 24 cases the screened result is worse by more than 0.01 in 16 and
  better in 1. Three are far off: wide vibrato voice with descent 4.675
  against 2.306, the dyad with the Gaussian-process search 3.46 and 3.74
  against 2.90, the flute's worst seed 4.47. On the 1.5 s sounds with a
  0.5 s excerpt: worse in 7 of 24, same vibrato failure (4.81 against 2.33).
- Why the two measurements disagree: the grid stops at 40 Hz and 6 cycles
  (windows up to 150 ms), while the search starts at 20 Hz and 4 cycles
  (200 ms) and goes lower, where the excerpt holds only a few windows; and
  the differences between the best settings (0.01-0.05) are smaller than the
  difference between excerpt and whole sound. The loudest window of a
  decaying sound is also its attack.
- The code was removed; the `--excerpt` and `--seconds` bench modes stay.
  Not tried: an excerpt of several seconds on recordings of 30 s or more,
  with many more finalists.

Tests: `analysis_autotune_test` covers the Gaussian-process search (budget,
never worse than the start, fundamental guard, same seed same result, step
indices, cancellation); `autotune_search_bench` and `autotune_excerpt_bench`
run the two bench modes on the quick grid.

Verified on the final tree (2026-11-28): `build-core-arm64` `ctest` 126/126;
the ranking CSVs of the default analysis, the likelihood test and the 8 dB
gate are byte-identical to the 2026-11-27 runs (model and objective terms);
a temporary AddressSanitizer + UBSan build ran `analysis_autotune_test`, the
search bench and the ranking bench with every opt-in option on without a
report. `build-arm64-ui` and the installed AU were not rebuilt.

## Residual level corrected (2026-11-28)

`qatsh-atsa-residual-level.patch` (35 in the manifest; always on).
**Every residual render is 1.43 dB quieter than before**; analyses, `.ats`
files and saved states are unchanged.

Cause. `residual_analysis` stores, per band, the one-sided sum of |X|^2 / N
over a window of M samples: M P / 2 for a band of power P. Synthesis plays a
band as a sinusoid of amplitude sqrt(E / (M x ATSA_NOISE_VARIANCE)) times
`randi`, a linearly interpolated uniform in [-1, 1] with mean square 2/9, so
the band's power is E / (9 M x ATSA_NOISE_VARIANCE). With the constant at
0.04 that is P / 0.72 (+1.43 dB); it equals P at 1/18. The constant is now
1/18. It is read by ATSA's two synthesis files and by the plugin's
band-noise renderer, morph renderer, morph residual preview and noisiness
descriptor, which all move together.

Measured (signed error of the rendered residual against the reference noise,
bands with no partials): harmonic + breath, default analysis, bands 15-25:
+1.1 to +1.6 dB before, -0.3 to +0.2 dB after. Breathy flute with the 8 dB
gate, bands 15-25: +1.0 to +1.5 dB before, -0.4 to +0.1 dB after.

Ranking bench, 6 sounds x 48 settings, same binaries otherwise (partial and
spurious errors identical in all 2304 rows checked; only the noise error
moves). Best total true error per sound, before -> after:

| analysis | harmonic + breath | bell | dyad | flute | vibrato voice | plucked string |
|---|---|---|---|---|---|---|
| default | 0.099 -> 0.066 | 0.113 -> 0.067 | 0.346 -> 0.282 | 0.139 -> 0.188 | 0.195 -> 0.157 | 0.409 -> 0.340 |
| likelihood test | 0.100 -> 0.062 | 0.114 -> 0.067 | 0.346 -> 0.282 | 0.085 -> 0.046 | 0.195 -> 0.157 | 0.409 -> 0.340 |
| 8 dB gate | 0.099 -> 0.066 | 0.113 -> 0.067 | 0.346 -> 0.282 | 0.080 -> 0.046 | 0.195 -> 0.157 | 0.409 -> 0.340 |
| assignment + likelihood | 0.101 -> 0.062 | 0.114 -> 0.065 | 0.346 -> 0.282 | 0.084 -> 0.043 | 0.195 -> 0.156 | 0.441 -> 0.371 |

- The flute with the default analysis gets worse (0.139 -> 0.188) because
  its residual really is short of noise: the partials that track noise took
  it, and the 1.43 dB excess had been covering part of the gap. With any of
  the noise removers on it improves like the rest.
- "Noise removers hurt faint-noise sounds" (2026-11-27) was this error. The
  likelihood test against the default on harmonic + breath: better / worse
  on 2 / 45 settings (median +0.0026) before, 22 / 24 (+0.0001) after. At
  +10 dB input: 15 / 33 (+0.018) before, 44 / 4 (-0.041) after. Still worse
  at +10 dB on the dyad (3 / 45, +0.006).
- The flute's gain from the noise removers nearly doubles (median change
  with the likelihood test -0.092 before, -0.164 after).
- Auto-tune objective, mean over the six sounds (Spearman / regret): default
  analysis 0.66 / 0.031 -> 0.64 / 0.046; assignment + likelihood
  0.77 / 0.032 -> 0.74 / 0.043. The cleaned analysis is still the one the
  objective ranks best.

All error numbers in the sections above this one were taken at the old
level; their partial and spurious terms stand, their noise terms and totals
are superseded by this table.

Tests: `ats_residual_synth_test` and `ats_descriptors_test` restated the
constant as 0.04 and now use `ATSA_NOISE_VARIANCE`; the first also asserts
that a band stored as M r^2 / 2 plays back at RMS r. Not looked at: the
noisiness descriptor compares the residual on the ENG_RMS^2 scale (nine
times the band power) with partial amplitudes squared (twice the partial
power), so it overstates the noise by 4.5 whatever the constant is.

Verified: `build-core-arm64` `ctest` 126/126, the 35-patch stack reproduces
the tree, manifest check passes. `build-arm64-ui` and the installed AU were
not rebuilt.

## Real-recording bench; DDM peaks on by default (2026-12-01)

`tests/real_audio_bench.cpp` (not run by ctest) analyses recordings with 10
configurations at 0 and -20 dB input and reports reference-free measures:
spectral loss of the full resynthesis (`spectralLoss`, LogMagnitude), band
Itakura-Saito, sounding partials, partial energy share, residual tonality and
whiteness, and the change in partial share between the two levels. Run on the
56 files of `test_audio/` (mono 44.1 kHz, first 10 s), at the plugin default
lowest frequency (20 Hz) and at 70 Hz. Results, renders and the command are in
`reports/real-audio/` (renders untracked, 396 MB). No ground truth: the
spectral loss is the measure the synthetic bench found blind to partial
errors on noisy sounds.

Better / worse files by spectral loss against the default (70 Hz; 20 Hz in
brackets), median partial count against the default:
- `ddmCenterPeaks`: 39 / 14 (35 / 13), partials unchanged. The most
  consistent result of all. **Now on by default** (`AnalysisParams` default
  true; ATSA's `ANARGS` default stays off; the benches set it explicitly, so
  their baselines are unchanged).
- `clusterFit`, `doubletSplit`: no change on most files (5 / 15, 10 / 11).
- likelihood test + `residFloor`: 13 / 40, partials x0.60; 8 dB gate:
  19 / 34, x0.54; assignment + likelihood + `residFloor`: 26 / 30.
- Sustained tonal sounds: the removers cut 10-70% of partials with the
  partial energy share unchanged (upright bass arco E 278 -> 87, loss
  better). The assignment matcher gives the largest gains on melodic sounds
  (ney -1.04, cello glissando -0.64, violin loops) but fragments them (piano
  46 -> 926 partials).
- Cymbals, hats, shakers, drum fills: the removers raise the loss, often by
  more than 0.5, but the full render's level stays within about 1 dB: the
  energy moves to the residual (cymbal solo residual -5.3 -> -2.2 dB re
  input). A change of texture the loss cannot judge; listening decides.
- Level invariance: median |change in partial share| from 0 to -20 dB is
  0.042 by default, 0.020-0.034 with any remover.
- At 20 Hz the two clips shorter than the 200 ms window (0.11 s snare, 0.13 s
  hat) fail to analyse in every configuration.

Listening (2026-12-01, one listener, non-blind, `compare-70hz/`): the
likelihood test + `residFloor` renders were often not better than the default
across the samples. That agrees with the spectral loss (13 better / 40 worse)
rather than with the synthetic bench. Some files were better, mostly the
noisy and percussive ones as expected, but pitched sounds were not reliably
better and sometimes had stronger artifacts. The likely mechanism, not yet
checked: the test removes segments, not whole partials, so a real partial
can lose part of a note and switch on and off, with that energy reappearing
as residual noise. The removers stay opt-in and the
"Track sinusoid test" toggle is not repointed. Both render sets predate the
DDM default (DDM off in both).

DDM A/B (2026-12-02, `reports/real-audio/compare-ddm/`, plugin default
settings, one listener, non-blind, pairs ranked by spectrogram difference
before listening): "on" preferred on violin shriek, violin solo loop and
cello falling glissando (the glide and vibrato material DDM targets; the
spectral loss had the glissando slightly worse, +0.08); equal on the cabasa;
no audible difference elsewhere, including the two files where the loss said
DDM was worse (gayageum vibrato C5 +0.27, flute stutter +0.51). No audible
regression, so the default stays on.

Verified with DDM on by default: `build-core-arm64` `ctest` 126/126,
`build-arm64-ui` 143/143 (rebuilt, so it also carries the residual level
fix). The installed AU was not reinstalled.

## Open items

- Logic session (T-204) and plugin validation (ARCH-HOST-001).
- `DSP-METER-001`: `tests/ui/spectrum_real_dispatch_test.cpp` does not exist.
- `ddmCenterPeaks`: on by default since 2026-12-01 (real-recording bench),
  confirmed by the 2026-12-02 A/B (better on glides, otherwise inaudible).
  Not exposed in the UI or saved in state.
- `trackTest` (2026-11-27): needs real recordings at several levels before
  it can be the default; open cost is noise error on clean sounds at +10 dB.
  First listen (synthetic sounds, `reports/bench-sounds/compare/`, rendered
  by `autotune_loss_ranking_bench --render`): the track-test resynthesis was
  preferred to the default. Real recordings not yet compared.
  Exposed as the ANALYSIS page toggle "Track sinusoid test" (parameter
  `analysisTrackTest`, appended as #94 so existing host IDs are unchanged;
  off by default; saved from state v23). `build-arm64-ui` 137/137, including
  the page-fit layout test. The installed AU was not reinstalled.
  Compacting the zeroed rows out of the model is not done.
- `doubletSplit` (2026-11-27): the largest single gain on the dyad and no
  change elsewhere on the benches; needs real two-note recordings and
  listening, since its one known failure (vibrato on long windows) was found
  end to end, not by the bench.
- `clusterFit` (2026-11-27): no regression on the benches and a clear gain
  on the dyad; a candidate for on-by-default after listening. Costs two
  kernel tables per analysis (about 3 million sine/cosine evaluations).
- `peakFloorGateDb` and `trackLikelihoodTest` (2026-11-27): on the benches
  the likelihood test at the default alpha and the gate at 8 dB are close,
  and both beat the fixed-threshold `trackTest`. All three need real
  recordings and listening before one becomes a default; then the UI toggle
  "Track sinusoid test" should select the likelihood test. Neither new
  option is exposed or saved.
- Residual level (2026-11-28): fixed, see "Residual level corrected". The
  residual is 1.43 dB quieter in every render; listen to a few saved
  sessions, and rebuild and reinstall the plugin (`build-arm64-ui` and the
  installed AU still have the old level).
- Noisiness descriptor (2026-11-28): overstates the residual by a factor of
  4.5 against the partials (scale mismatch, see the same section).
- `residFloor` (2026-11-28): removes the one regression of the likelihood
  test; otherwise neutral on the bench sounds. Should be on whenever the
  likelihood test is, after listening. Open: no floor under 4 bins, the
  2.5-bin / 15 dB case, and vibrato partials 50 dB above the noise.
- Auto-tune (2026-11-28): the Gaussian-process search is not wired to the
  UI. It needs half the evaluations and cannot stall, but it also finds
  settings the objective likes and the truth does not (short hops, lowered
  highest frequency), so the objective comes first: on noisy sounds only the
  cleaned analysis (assignment matcher + likelihood test) ranks correctly.
- `assignmentTracker` (2026-11-27): with `trackTest` its noisy-sound failure
  is gone, but the dyad and plucked-string regressions remain. Then the
  CRB-calibrated cost (needs a per-peak noise floor) and min-cost flow.
- State corpus from a legacy JUCE binary (the current corpus is produced by
  the byte-compatible codec).
- `assets/` and `slider/` (UI design assets, ~80 MB, untracked and
  unreferenced): decide whether they belong in the repository.
- T-402 remaining: tooltip text and keyboard navigation audit against
  `ats-mearcstapa-ui-spec.md`.
- SESSION timeline (spec §8.2): done, including segment easing, BOUNCE and
  saved morph point times (see 2026-11-23).
