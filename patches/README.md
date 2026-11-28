# Vendor patches

`qatsh/` is intentionally ignored by the top-level repository, but this plugin builds against `qatsh/src/atsa`.
Keep any local ATSA fixes mirrored here so a fresh checkout can reproduce the same engine behavior.

## Reproducing the engine from a fresh clone

The stack targets upstream Qatsh commit
`5515648358ffaa8d863b3f2507e03a4943d79667`. On a fresh clone at that commit,
`./scripts/apply_qatsh_all_patches.sh` produces a `src/atsa` tree that is
byte-identical to the one the plugin is developed against. The scripts are
meant for a fresh clone; several report "unknown or conflicting" on an
already-patched tree because later patches rewrite earlier hunks.

```sh
git clone https://gitlab.com/dxarts/projects/ats/qatsh.git qatsh
git -C qatsh checkout --detach 5515648358ffaa8d863b3f2507e03a4943d79667
./scripts/apply_qatsh_all_patches.sh
```

## `qatsh-atsa-local-base.patch`

The historical local commit `a536955` ("fix(residual): correct five synthesis
and analysis bugs": residual band centre frequency, per-band / per-partial
noise-generator indexing and the double-applied ramp in `synthesis.c`, and a
partial-count bound on the critical-band scan in `residual-analysis.c`). Every later patch was cut on top
of it, so it is applied first.

## `qatsh-atsa-residual-only-time-axis.patch`

Applied last. Keeps a frame time axis (`time[0]`) for partial-less
(residual-only) sounds: `init_sound` allocates it, `copy_sound` copies it,
`add_partials` / `free_sound` preserve and release it, and `ats_load` always
reads the per-frame time. Supersedes the local commit `c164d6d` guard, which
avoided the `ats_load` null write on zero-partial files by skipping the time
axis entirely.

Apply the residual fixes after cloning or updating Qatsh with:

```sh
./scripts/apply_qatsh_residual_fixes.sh apply
```

Check patch state with:

```sh
./scripts/apply_qatsh_residual_fixes.sh status
./scripts/apply_qatsh_residual_fixes.sh reverse-check
```

The helper uses `git apply --ignore-space-change` because some upstream Qatsh files may have mixed line endings.
By default, CMake also requires these residual fixes and will fail configuration when the expected markers are missing.
Use `-DATS_REQUIRE_QATSH_RESIDUAL_FIXES=OFF` only when intentionally testing unpatched Qatsh behavior.

## `qatsh-atsa-progress.patch`

Adds optional analysis-progress reporting to the engine: zero-initialized
`progress_cb` / `progress_user` fields on `ANARGS` (`atsa.h`) and throttled
progress callbacks in the frame/residual loop (`tracker.c`). The plugin's
`PluginProcessor` sets `an.progress_cb` to drive its analysis progress bar, so
this patch is required for the plugin build. Apply it *before*
`qatsh-atsa-reassignment.patch` — the reassignment hunks sit adjacent to the
progress block in `tracker.c`.

```sh
./scripts/apply_qatsh_progress.sh apply
./scripts/apply_qatsh_progress.sh status
```

CMake requires it by default (marker: the `progress_cb` field in `atsa.h`).
Use `-DATS_REQUIRE_QATSH_PROGRESS=OFF` to bypass.

## `qatsh-atsa-reassignment.patch`

Adds derivative-window frequency reassignment (Auger-Flandrin) to the analysis
front-end: `peak_detection` gains a derivative-window spectrum argument and an
`ATSA_REASSIGN_FREQ` helper, and `tracker.c` builds the derivative window and a
second per-frame FFT alongside the analysis FFT. Frequencies come from the
reassigned estimate (exact for stationary sinusoids, far less biased than
parabolic); amplitude and phase are unchanged. Validated in
`tests/estimator_accuracy_test.c` (~29x lower worst-case frequency error
unpadded). Touches `src/atsa/atsa.h`, `peak-detection.c`, `tracker.c`.

```sh
./scripts/apply_qatsh_reassignment.sh apply
./scripts/apply_qatsh_reassignment.sh status
./scripts/apply_qatsh_reassignment.sh reverse-check
```

CMake also requires this patch by default (markers `ATSA_REASSIGN_FREQ` in
`peak-detection.c` and `tracker.c`). Use `-DATS_REQUIRE_QATSH_REASSIGNMENT=OFF`
to build against unpatched Qatsh.

## `qatsh-atsa-qifft.patch`

Replaces the dB-parabolic peak height with window-gain (bias-corrected QIFFT)
amplitude estimation. The dB-parabolic height carries a window- and
offset-dependent bias; the true amplitude of a stationary sinusoid is the raw
peak-bin magnitude divided by the analytic window main-lobe gain `G(delta)` at
the sub-bin offset. `tracker.c` precomputes `G` over `delta` in `[-0.5, 0.5]`
(`build_mainlobe_gain`) and installs it (`set_mainlobe_gain`) before the frame
loop, so `peak_detection` keeps its signature. The offset uses the reassigned
frequency when available. Validated in `tests/estimator_accuracy_test.c`
(~0.0003 dB vs ~0.031 dB parabolic worst-case unpadded, >100x). Apply it
*after* `qatsh-atsa-reassignment.patch`. Touches `src/atsa/atsa.h`,
`peak-detection.c`, `tracker.c`.

```sh
./scripts/apply_qatsh_qifft.sh apply
./scripts/apply_qatsh_qifft.sh status
./scripts/apply_qatsh_qifft.sh reverse-check
```

CMake requires it by default (marker `ATSA_QIFFT_AMP` in `peak-detection.c` and
`tracker.c`). Use `-DATS_REQUIRE_QATSH_QIFFT=OFF` to build against unpatched
Qatsh.

## `qatsh-atsa-ddm.patch`

Adds per-partial within-frame AM/FM slope estimation (order-2 Distribution
Derivative Method, Betser 2009) and a curvature-aware cubic-frequency synthesis
path. For each detected peak, `tracker.c` solves a 2x2 complex system from the
windowed segment's time-domain inner products `{h, tau*h, tau^2*h, h', tau*h'}`
(textbook `-j` convention, independent of qatsh's `+j` FFT) to recover the
chirp rate `Im(b2)*sr^2/pi` (Hz/s) and amplitude log-slope `Re(b1)*sr`. These
land in new in-memory `ATS_SOUND` arrays `frq_slope`/`amp_slope` and a
`has_slopes` flag. The **on-disk `.ats` format is unchanged** — slopes are an
in-memory-only refinement, so loaded sounds get `has_slopes = 0` and reproduce
exact legacy LIN3 behavior (bit-identical roundtrip).

Synthesis uses the slope only for sub-hop curvature: `do_synthesis` builds a
cubic through LIN3's same three control points but replaces the kinked center
slope with the DDM chirp. Because inter-frame interpolation was already exact
for linear motion, the cubic adds value only at vibrato turning points and
reduces *exactly* to LIN3 when motion is linear. Raw DDM estimates are unstable
on weak/near-stationary partials (measured up to ~5x the inter-frame chord), so
the center tangent is bounded to `3*min(|secantL|,|secantR|)` (Fritsch-Carlson
1980 monotone-cubic limit): steady partials clamp toward LIN3, vibrato flanks
keep their curvature. Apply it *after* `qatsh-atsa-qifft.patch`. Touches
`src/atsa/atsa.h`, `peak-detection.c`, `tracker.c`, `utilities.c`,
`synthesis.c`.

```sh
./scripts/apply_qatsh_ddm.sh apply
./scripts/apply_qatsh_ddm.sh status
./scripts/apply_qatsh_ddm.sh reverse-check
```

CMake requires it by default (marker `ATSA_DDM_SLOPES` in `tracker.c` and
`synthesis.c`). Use `-DATS_REQUIRE_QATSH_DDM=OFF` to build against unpatched
Qatsh.

## `qatsh-atsa-multires.patch`

Adds an optional multi-resolution analysis front-end (PRD 6.4). A single
analysis window forces one time/frequency compromise: long enough to resolve
closely-spaced bass partials smears high-frequency attacks, and vice versa.
When `ANARGS.multi_res` is set, `tracker.c` runs a second, longer window
(`mr_win_mult x win_size`, default 2x) centered on the same frame midpoint and
detects peaks only in the low band `[lowest_bin, crossover_bin]` (crossover
default 500 Hz); the default window keeps the high band `(crossover_bin,
highest_bin]`. The two bands are disjoint by FFT bin, so the merge is a plain
`push_peak` concatenation with no extra de-duplication. The long pass carries
its own window, derivative window, norm, main-lobe gain table and DDM slope fit,
so QIFFT amplitudes and within-frame slopes stay correct across the crossover.

`multi_res == 0` is the default and leaves every downstream value untouched
(bit-identical to single-resolution; covered by `ats_roundtrip`). Validated in
`tests/multires_resolution_test.c`: a long window resolves two tones 45 Hz apart
that a short window merges, and end-to-end the front-end recovers both low tones
cleanly (200 / 245 Hz at full coverage) where single-resolution settles on a
blended-centroid track, while the high partial — riding the unchanged default
window — is preserved. Apply it *after* `qatsh-atsa-ddm.patch`. Touches
`src/atsa/atsa.h`, `tracker.c`.

```sh
./scripts/apply_qatsh_multires.sh apply
./scripts/apply_qatsh_multires.sh status
./scripts/apply_qatsh_multires.sh reverse-check
```

CMake requires it by default (marker `ATSA_MULTIRES` in `tracker.c` and
`atsa.h`). Use `-DATS_REQUIRE_QATSH_MULTIRES=OFF` to build against unpatched
Qatsh.

## `qatsh-atsa-ifft.patch`

Adds an opt-in overlap-add inverse-FFT additive synthesis path (Rodet-Depalle,
PRD 7.x) alongside the existing oscillator bank. `do_synthesis_ifft` deposits
each partial as a Hann main lobe — `0.5 Dir(x) - 0.25 Dir(x-1) - 0.25 Dir(x+1)`,
where `Dir` is the normalized Dirichlet (periodic-sinc) kernel — at its
fractional bin into a single spectrum, inverse-FFTs to one windowed grain, and
overlap-adds with COLA normalization. Cost is flat in partial count beyond the
deposit, so dense spectra synthesize in roughly constant time per frame instead
of scaling with the number of oscillators. The path handles the straight-through
(no time-warp) deterministic case on a uniform hop grid; the residual reuses the
existing band-noise generator.

It is gated by the new `SPARAMS.use_ifft` flag, which defaults to `0`. With
`use_ifft == 0` the oscillator bank runs unchanged and bit-identical (covered by
`ats_roundtrip`); only `use_ifft == 1` dispatches to the IFFT path. Validated in
`tests/ifft_synth_test.c`: against a direct time-domain oscillator reference on
stationary sinusoids, the IFFT path reconstructs amplitude *and* phase in the
overlap-add-steady interior to `nrmse = 0.0007`. Apply it *after*
`qatsh-atsa-multires.patch`. Touches `src/atsa/atsa.h`, `synthesis.c`.

```sh
./scripts/apply_qatsh_ifft.sh apply
./scripts/apply_qatsh_ifft.sh status
./scripts/apply_qatsh_ifft.sh reverse-check
```

CMake requires it by default (marker `ATSA_IFFT_SYNTH` in `synthesis.c` and
`atsa.h`). Use `-DATS_REQUIRE_QATSH_IFFT=OFF` to build against unpatched Qatsh.

## `qatsh-atsa-rfft-pack.patch`

Analysis speedup, exact (no behavioral change). Each frame ran two real-input
FFTs — one on the windowed signal, one on the derivative-windowed signal (the
latter feeds frequency reassignment). Since both transform the *same* real
samples, they are packed into one complex FFT `Z = FFT(main + j*deriv)` and
recovered by Hermitian symmetry (`FFT(main)[k] = (Z[k]+conj(Z[N-k]))/2`,
`FFT(deriv)[k] = (Z[k]-conj(Z[N-k]))/(2j)`), halving the per-frame FFT count.
The same packing is applied to the multi-resolution long-window pass. The
recombination is mathematically exact and independent of the FFT sign
convention; it differs from two separate FFTs only in floating-point rounding,
so `tests/estimator_accuracy_test.c` is bit-for-bit unchanged and all 16 CTest
targets stay green. Measured ~1.42x faster `tracker()` on a native arm64 build
(7.8 s, 20-partial tone: ~1198 ms -> ~843 ms). Touches `src/atsa/tracker.c`
only (adds the `rfft_unpack` helper plus packed-buffer scratch). Apply it
*after* `qatsh-atsa-multires.patch`.

```sh
./scripts/apply_qatsh_rfft_pack.sh apply
./scripts/apply_qatsh_rfft_pack.sh status
./scripts/apply_qatsh_rfft_pack.sh reverse-check
```

CMake requires it by default (marker `ATSA_RFFT_PACK` in `tracker.c`). Use
`-DATS_REQUIRE_QATSH_RFFT_PACK=OFF` to build against unpatched Qatsh.

## `qatsh-atsa-vdsp-fft.patch`

Analysis speedup, exact (no behavioral change). On Apple platforms `fft()` is
routed through Accelerate's NEON-vectorized double-precision FFT
(`vDSP_fft_zipD`) instead of the scalar radix-2 transform, which dominates
analysis time. The scalar code is preserved as `fft_scalar()` and used as a
fallback for non-power-of-two sizes and on non-Apple builds (guarded by
`#ifdef __APPLE__`), so the patch is portable. `fft()` already stores real and
imaginary parts in separate arrays, which maps directly onto vDSP's
`DSPDoubleSplitComplex` with no interleaving. The direction mapping was verified
to machine epsilon: qatsh `fft(is=1)` equals vDSP's Inverse direction (both use
the `+j` convention, consistent with `to_polar`'s `atan2(-y,x)`), `fft(is=-1)`
equals vDSP's Forward direction; both vDSP directions are unnormalized like the
scalar transform (the complex `zipD` routine applies no factor-of-2). vDSP
setups are memoized per `log2(n)` behind a mutex so lazy creation stays safe
once the frame loop is parallelized. `estimator_accuracy_test` is unchanged and
all 16 CTest stay green. Measured ~1.65x faster `tracker()` on native arm64 on
top of the real-FFT packing patch (~849 ms -> ~513 ms; ~2.34x vs the original
two-FFT scalar baseline). Touches `src/atsa/other-utils.c` only; the build links
`-framework Accelerate` on Apple.

```sh
./scripts/apply_qatsh_vdsp_fft.sh apply
./scripts/apply_qatsh_vdsp_fft.sh status
./scripts/apply_qatsh_vdsp_fft.sh reverse-check
```

CMake requires it by default (marker `ATSA_VDSP_FFT` in `other-utils.c`). Use
`-DATS_REQUIRE_QATSH_VDSP_FFT=OFF` to build against unpatched Qatsh.

## `qatsh-atsa-parallel.patch`

Analysis speedup, behavior-preserving. The per-frame analysis work (windowing,
packed FFT, peak detection, DDM slopes, the multi-resolution long-window pass and
SMR evaluation) is independent across frames, so it is split into two phases.
Phase A runs every frame's peak extraction in parallel across the available cores
(one POSIX thread per core, each with its own FFT scratch), writing each frame's
peaks into its own slot. Phase B then walks the frames in order and does the
serial, order-dependent peak tracking exactly as before. Because each Phase A
frame writes only its own slot and reads only read-only context, the per-frame
peaks are identical to the serial pass, so Phase B — and thus the whole analysis
— is deterministic and bit-for-bit unchanged. The window-midpoint sample numbers
(`win_samps`), which the old loop accumulated from a running file pointer, are
precomputed from their closed form so the stage needs no shared running state.
The only shared mutable state in the frame path was the installed main-lobe gain
table (file-static in `peak-detection.c`); it is made `_Thread_local` so each
worker installs the default or long-window table around its own `peak_detection`
calls. POSIX threads are used where available; Windows builds (`_WIN32`) fall
back to the serial path. `estimator_accuracy_test` is bit-identical and all 16
CTest stay green (including the `golden_offline` full-analysis determinism
oracle). Measured ~1.9x faster `tracker()` on a 10-core native arm64 build on top
of the vDSP patch (~513 ms -> ~270 ms warm; the speedup is Amdahl-limited by the
still-serial residual/synthesis stages). Touches `src/atsa/tracker.c` and
`src/atsa/peak-detection.c`.

```sh
./scripts/apply_qatsh_parallel.sh apply
./scripts/apply_qatsh_parallel.sh status
./scripts/apply_qatsh_parallel.sh reverse-check
```

CMake requires it by default (marker `ATSA_PARALLEL` in `tracker.c` and
`peak-detection.c`). Use `-DATS_REQUIRE_QATSH_PARALLEL=OFF` to build against
unpatched Qatsh.

## `qatsh-atsa-residual-parallel.patch`

Analysis speedup, behavior-preserving. After the frame-tracking stage the two
serial residual stages dominate `tracker()` wall time: `compute_residual`
(partial resynthesis subtracted from the original — millions of `cos()` calls)
and `residual_analysis` (one windowed FFT per frame plus critical-band energy).
The residual FFT size is `2*window_size` (e.g. 4410), which is **not** a power of
two, so it does not benefit from the vDSP FFT patch and runs the scalar
mixed-radix transform — making `residual_analysis` the single largest serial
cost. Rather than change the FFT size (which would alter the stored band
energies), both stages are parallelized across frames. Each frame is fully
independent: `compute_residual` writes a disjoint output slice
`[(frm-1)*frame_size, frm*frame_size)` and reads only read-only partial/input
data; `residual_analysis` windows a disjoint span (closed-form position
`frame_n*hop - M_2`), runs its own per-worker FFT scratch and writes only its own
column of `band_arr`. Output is therefore bit-for-bit identical to the serial
pass. POSIX threads where available; Windows builds (`_WIN32`) fall back to the
serial path. `golden_offline` (the bit-exact full-analysis oracle) and all 16
CTest stay green. Measured ~2.5x faster `tracker()` on a 10-core native arm64
build on top of the frame-loop parallel patch (~270 ms -> ~110 ms; ~11x vs the
original two-FFT scalar baseline). Touches `src/atsa/residual.c` and
`src/atsa/residual-analysis.c`.

```sh
./scripts/apply_qatsh_residual_parallel.sh apply
./scripts/apply_qatsh_residual_parallel.sh status
./scripts/apply_qatsh_residual_parallel.sh reverse-check
```

CMake requires it by default (marker `ATSA_PARALLEL` in `residual.c` and
`residual-analysis.c`). Use `-DATS_REQUIRE_QATSH_RESIDUAL_PARALLEL=OFF` to build
against unpatched Qatsh.

## `qatsh-atsa-mainlobe-parallel.patch`

Analysis speedup, behavior-preserving. With the frame and residual stages
parallelized, `build_mainlobe_gain` becomes the single largest *serial* stage of
`tracker()` (~33% of warm runtime). It tabulates the window main-lobe gain
`G(delta)` at `res` (1025) evenly spaced offsets, each a full DTFT sum over the
analysis window — `res * win_size` `cos`/`sin` evaluations (~4.5M for a 2205-tap
window, and ~4x that for the long multi-resolution window). Each table entry is
independent, so the `res` loop is split across cores. The per-index arithmetic is
factored out unchanged (`mainlobe_gain_range`) and called from one thread per
contiguous index range, so the table is bit-for-bit identical to the serial
build. POSIX threads where available; Windows builds (`_WIN32`) fall back to the
serial path. `golden_offline` (the bit-exact full-analysis oracle), the
window-gain amplitude check in `estimator_accuracy_test`, and all 16 CTest stay
green. Measured ~38 ms -> ~5 ms for the default-window table on a 10-core native
arm64 build (a larger absolute win with multi-resolution analysis, where the long
window's table dominates). Touches `src/atsa/peak-detection.c` only.

```sh
./scripts/apply_qatsh_mainlobe_parallel.sh apply
./scripts/apply_qatsh_mainlobe_parallel.sh status
./scripts/apply_qatsh_mainlobe_parallel.sh reverse-check
```

CMake requires it by default (marker `mainlobe_worker` in `peak-detection.c`).
Use `-DATS_REQUIRE_QATSH_MAINLOBE_PARALLEL=OFF` to build against unpatched Qatsh.

## `qatsh-atsa-ifft-srand.patch`

Fixes **C-002**: seeds the synthesis PRNG before the IFFT dispatch so the opt-in
`use_ifft` path gets deterministic residual noise. Extends the IFFT patch — apply
*after* `qatsh-atsa-ifft.patch`. Touches `src/atsa/synthesis.c` only.

```sh
./scripts/apply_qatsh_ifft_srand.sh apply
./scripts/apply_qatsh_ifft_srand.sh status
./scripts/apply_qatsh_ifft_srand.sh reverse-check
```

CMake requires it by default (`srand` precedes `sparams->use_ifft` in `synthesis.c`).
Use `-DATS_REQUIRE_QATSH_IFFT_SRAND=OFF` to bypass.

## `qatsh-atsa-ddm-slopes-maint.patch`

Fixes **C-003**: includes `frq_slope`/`amp_slope` in `remove_partials` swaps and
`add_partial` copy/zero-fill when `has_slopes` is set. Apply *after*
`qatsh-atsa-ddm.patch`. Touches `src/atsa/utilities.c` only.

```sh
./scripts/apply_qatsh_ddm_slopes_maint.sh apply
./scripts/apply_qatsh_ddm_slopes_maint.sh status
```

CMake requires it by default (marker: slope swaps in `remove_partials`).
Use `-DATS_REQUIRE_QATSH_DDM_SLOPES_MAINT=OFF` to bypass.

## `qatsh-atsa-trackstore.patch`

**A-001**: inverts the track-store loop from O(P²·T) to O(P·T) by walking frames
then peaks. Bit-identical output. Apply after the parallel patch stack.
T touches `src/atsa/tracker.c` only.

```sh
./scripts/apply_qatsh_trackstore.sh apply
./scripts/apply_qatsh_trackstore.sh status
```

CMake requires it by default (marker `ATSA_TRACKSTORE` in `tracker.c`).
Use `-DATS_REQUIRE_QATSH_TRACKSTORE=OFF` to bypass.

## `qatsh-atsa-smr-precompute.patch`

**A-003**: hoists `frq2bark`/`amp2db_spl` out of the O(n²) SMR pair loop in
`evaluate_smr`. Bit-identical. Touches `src/atsa/critical-bands.c` only.

```sh
./scripts/apply_qatsh_smr_precompute.sh apply
./scripts/apply_qatsh_smr_precompute.sh status
```

CMake requires it by default (marker `ATSA_SMR_PRECOMPUTE`).
Use `-DATS_REQUIRE_QATSH_SMR_PRECOMPUTE=OFF` to bypass.

## `qatsh-atsa-tracking-ds.patch`

**A-002**: binary-search candidate peaks on the sorted frequency axis and use
peak-index identity for assignment (partial **C-005** fix). Bit-identical tie
order preserved. Touches `src/atsa/peak-tracking.c` only.

```sh
./scripts/apply_qatsh_tracking_ds.sh apply
./scripts/apply_qatsh_tracking_ds.sh status
```

CMake requires it by default (marker `ATSA_TRACKING_DS`).
Use `-DATS_REQUIRE_QATSH_TRACKING_DS=OFF` to bypass.

## `qatsh-atsa-residual-pow2.patch`

**C-004 / Q-001**: rounds residual FFT size up to the next power of two so the
transform is valid and vDSP-eligible at 44.1 kHz. **Behavior-changing** —
regenerate golden expectations after applying. Touches
`src/atsa/residual-analysis.c` only.

```sh
./scripts/apply_qatsh_residual_pow2.sh apply
./scripts/apply_qatsh_residual_pow2.sh status
```

CMake requires it by default (marker `ATSA_RESIDUAL_POW2`).
Use `-DATS_REQUIRE_QATSH_RESIDUAL_POW2=OFF` to bypass.

## `qatsh-atsa-scratch.patch`

**A-004**: reuses per-worker polar FFT scratch in `FrameScratch`, extends
`peak_detection` with optional magnitude/phase buffers, and grows peak lists
geometrically in `push_peak`. Touches `other-utils.c`, `tracker.c`,
`peak-detection.c`, and `atsa.h`.

```sh
./scripts/apply_qatsh_scratch.sh apply
./scripts/apply_qatsh_scratch.sh status
```

CMake requires it by default (markers `ATSA_SCRATCH_PEAKS`, `polar_mags`).
Use `-DATS_REQUIRE_QATSH_SCRATCH=OFF` to bypass.

## `qatsh-atsa-synth-state.patch`

**C-001 root fix (Phase 2.7)**: thread-local deterministic LCG replaces libc
`rand`/`srand`, mutex-guarded `atsa_prefill_partial_residual` removes concurrent
`sound->res` writes, and `pthread_once` initializes the sine table safely.
Restores parallel classic `do_synthesis` passes in the plugin. **Behavior-changing**
(residual noise sequence); regenerate goldens after applying. Touches
`synthesis.c`, `residual-analysis.c`, and `atsa.h`.

```sh
./scripts/apply_qatsh_synth_state.sh apply
./scripts/apply_qatsh_synth_state.sh status
```

CMake requires it by default (markers `ATSA_SYNTH_STATE`, `atsa_prefill_partial_residual`).
Use `-DATS_REQUIRE_QATSH_SYNTH_STATE=OFF` to bypass.

## `qatsh-atsa-partial-free-bands.patch`

**Behavior-changing** (found while reviewing pyats, 2026-11-21). Combined
partials + residual oscillator synthesis (`do_synthesis`, `use_ifft == 0`, the
plugin default) carried the residual only on partials, via `band_energy_to_res`:
a critical band with no active partial in a frame had its energy dropped, so
noise above the highest partial or between partials was silent. Measured with
the partials muted to isolate the combined path's noise: `crotales.ats` 40% →
101% of the residual-only render, `recovered-124-partials.ats` 73% → 91% (the
rest is the linear-amplitude crossfade where a band switches between
partial-carried and band noise from one frame to the next).

The patch splits each frame's residual in `atsa_frame_residual_split`: bands
holding an active partial give their energy to those partials,
amplitude-weighted as before; bands with none are synthesized as band noise
exactly as in the residual-only path. Membership uses each partial's own
frequency in that frame (the old walk assumed partials stay sorted by
frequency in every frame), and the split goes to local buffers, so the
oscillator path no longer prefills or mutates `ats_sound->res` (the
pointer-cached prefill could serve stale data after an in-place edit or a
reused address). The IFFT path already synthesized every band and is
unchanged. Touches `src/atsa/synthesis.c` only.

```sh
./scripts/apply_qatsh_partial_free_bands.sh apply
./scripts/apply_qatsh_partial_free_bands.sh status
```

CMake requires it by default (marker `ATSA_PARTIAL_FREE_BANDS`). Covered by
`tests/atsa_residual_split_test.c`.

## `qatsh-atsa-trim-segment-average.patch`

**Behavior-changing.** `trim_partials` initialized its SMR accumulators once
per call, so each short segment was judged on a running average over every
earlier short segment of every partial: whether a fragment survived depended
on which partials were processed before it. The accumulators now reset per
segment (pyats documents and fixes the same bug). On the four
`spectral-envelope-audio` recordings with ATSA default parameters it keeps 26
more short segments on the vowel phrase (+0.6% active partial-frames) and one
on the crotale; partial counts are unchanged. Touches `src/atsa/utilities.c`
only.

```sh
./scripts/apply_qatsh_trim_segment_average.sh apply
./scripts/apply_qatsh_trim_segment_average.sh status
```

CMake requires it by default (marker `ATSA_TRIM_SEGMENT_AVERAGE`). Covered by
`tests/atsa_residual_split_test.c`.

## `qatsh-atsa-nuttall-window.patch`

Adds window type `NUTTALL` (4): Nuttall's (1981) four-term window with a
continuous first derivative, coefficients 0.355768, 0.487396, 0.144232,
0.012604. Its endpoints are exactly zero, which the derivative-window
estimators (reassignment, DDM) assume when they drop the boundary term of
their integration by parts; Blackman-Harris stops at 6e-5. `ATSA_WTYPE_MAX`
replaces the hard-coded `<= 3` window-type range check in `tracker()`. The
default window is unchanged (`ATSA_WTYPE` is still Blackman-Harris), so
analysis is bit-identical unless `win_type = 4` is requested. The plugin's
`analysisWinType` choice list still has four entries. Touches `atsa.h`,
`other-utils.c` and `tracker.c`.

Measured by `tests/estimator_crb_bench.c` (see `docs/STATUS.md`): the
noise-free chirp-rate floor drops 2.5-17x and the stationary frequency floor
3-8.5x (larger factors at N = 2049 than at 1025); at 30 dB per-sample SNR the windows agree within 2%, and with a
neighbour 4 bins away Nuttall is 12-33% worse above 50 dB.

```sh
./scripts/apply_qatsh_nuttall_window.sh apply
./scripts/apply_qatsh_nuttall_window.sh status
```

CMake requires it by default (marker `ATSA_NUTTALL_WINDOW`).

## `qatsh-atsa-stage-api.patch`

**Behaviour-preserving refactor** (analysis output verified byte-identical
with and without multi-resolution). Exposes the analysis stages that
`tracker()` runs so test benches can drive the production code directly:
`atsa_make_dwindow` (the central-difference derivative window, previously
duplicated for the default and long windows), `atsa_ddm_slopes` (the order-2
DDM, previously `static ddm_slopes`) and `atsa_track_frames` (Phase B of
`tracker()`, the serial peak matcher, moved verbatim; frame times are now set
by the caller). Touches `atsa.h` and `tracker.c`. Apply after
`qatsh-atsa-nuttall-window.patch`.

```sh
./scripts/apply_qatsh_stage_api.sh apply
./scripts/apply_qatsh_stage_api.sh status
```

CMake requires it by default (marker `ATSA_STAGE_API`). Used by
`tests/estimator_crb_bench.c` and `tests/tracker_bench.c`.

## `qatsh-atsa-ddm-center.patch`

**Opt-in** (`ANARGS.ddm_center = 1`, plugin `AnalysisParams::ddmCenterPeaks`;
default output is byte-identical). Generalises the DDM to
`atsa_ddm_estimate`, which also returns the frequency (Im b1) and amplitude
(|2 P0 / G|) at the window centre and the residual of the unused third DDM
equation (`misfit`). With `ddm_center` set, `ddm_refine` in the frame worker
replaces a peak's reassigned frequency and window-gain amplitude with these
when the peak is modulated (at least 0.25 Np of amplitude change or 0.5 bins
of glide across the window, by its own slopes), the misfit scaled by
win_size/1024 is at most 5e-3 (no second component within about 3 bins), the
frequency moves at most half a bin and the amplitude at most 2x. Slopes are
computed as before. Touches `atsa.h` and `tracker.c`; apply after
`qatsh-atsa-stage-api.patch`.

Why opt-in: per frame it removes biases of up to 3.4 Hz (6 cents) and 3.8 dB
on chirps and decays (`tests/estimator_crb_bench.c`), but on the six sounds
of `tests/autotune_loss_ranking_bench.cpp` the end-to-end effect is small and
mixed: partial error improves on most settings for the harmonic tone, bell,
wide-vibrato voice and plucked string, and worsens slightly on the semitone
dyad (+0.01, 37/48 settings), and the breathy flute gains 0.6% spurious
energy. See `docs/STATUS.md` (2026-11-27).

```sh
./scripts/apply_qatsh_ddm_center.sh apply
./scripts/apply_qatsh_ddm_center.sh status
```

CMake requires it by default (marker `ATSA_DDM_MISFIT`).

## `qatsh-atsa-assign-tracker.patch`

**Opt-in** (`ANARGS.tracker_mode = 1`, plugin
`AnalysisParams::assignmentTracker`; default output byte-identical). Adds
`atsa_track_frames_assign` (`peak-tracking.c`), dispatched from
`atsa_track_frames`: per frame, gated track-peak pairs are split into
clusters and each cluster is solved exactly (Hungarian). The cost is the
squared mismatch of the linear-chirp prediction from both peaks' DDM slopes
(in units of the greedy search half-width, freq_dev/2), plus 0.25 x squared
slope-corrected amplitude change over 12 dB, plus 0.3 per skipped frame; a
pair is made only if it costs less than leaving both ends free (1.0). Tracks
sleep through up to track_len missed frames. Tracks whose whole span is at
most min_seg_len frames with mean SMR below min_seg_SMR are dropped (what
trim_partials would zero anyway), which keeps the dense store from growing
with every spurious peak. Output keeps the greedy matcher's zero-amplitude
birth, death and gap entries. After Neri & Depalle (DAFx 2018); the
CRB-calibrated cost and the whole-file min-cost flow are not implemented.
Touches `atsa.h`, `tracker.c` and `peak-tracking.c`; apply after
`qatsh-atsa-ddm-center.patch`. Checked with AddressSanitizer and UBSan.

Why opt-in: on `tests/tracker_bench.c` it beats the greedy matcher in every
damaged scenario (crossing glides keep identity; spurious absorption 13-42%
-> 0-5.5%), but end to end (`autotune_loss_ranking_bench --assign-tracker`)
it turns noise into many short clean tracks that survive trimming: the
breathy flute (5 partials) goes from 408 to 930 partials and its noise error
worsens on 44 of 48 settings. On tonal sounds partial counts move toward the
truth (vibrato voice 31 -> 15 for 15 harmonics). A track-level sinusoid test
is the missing piece. See `docs/STATUS.md` (2026-11-27).

```sh
./scripts/apply_qatsh_assign_tracker.sh apply
./scripts/apply_qatsh_assign_tracker.sh status
```

CMake requires it by default (marker `ATSA_ASSIGN_TRACKER`).

## `qatsh-atsa-track-test.patch`

**Opt-in** (`ANARGS.track_test = 1`, plugin `AnalysisParams::trackTest`,
ANALYSIS toggle "Track sinusoid test"; default output byte-identical). Adds
`atsa_track_test`, run by `tracker()` after `optimize_sound` and before the
residual is computed: a partial whose mean power is more than 25 dB below the
strongest partial's and whose frequency does not follow its own DDM slopes
(RMS frame-to-frame mismatch above 0.1 bins, or no two consecutive sounding
frames) has its amplitude and SMR zeroed, so its energy is modelled by the
residual. The first version used mean SMR < 52 dB as the weakness condition;
ATSA's SMR is partly absolute, and at -20 dB input that version removed real
partials (plucked string partial error +0.13), so it was replaced by the
relative-power condition. Results from `autotune_loss_ranking_bench
--track-test --gain-db {10,0,-20}`: breathy flute better on 48/48 settings at
0 and +10 dB (median -0.082 / -0.094), neutral at -20 dB; sounds with faint
noise unchanged at 0 and -20 dB but their noise error rises at +10 dB
(median +0.002 to +0.019). Touches `atsa.h` and `tracker.c`; apply after
`qatsh-atsa-assign-tracker.patch`. Checked with AddressSanitizer and UBSan.

```sh
./scripts/apply_qatsh_track_test.sh apply
./scripts/apply_qatsh_track_test.sh status
```

CMake requires it by default (marker `ATSA_TRACK_TEST`).

## `qatsh-atsa-peak-floor.patch`

**Opt-in** (`ANARGS.peak_floor = 1` estimates only; `ANARGS.floor_gate_db > 0`
also gates; plugin `AnalysisParams::peakFloorGateDb`, not saved in state, no
UI; default output byte-identical). Adds `ATS_PEAK.nfloor`, the local noise
floor at each peak as an amplitude (0 = unknown), from `atsa_peak_floor`:
the 25% quantile of bin power over half-overlapping blocks of 64 window bins,
divided by the same quantile of an exponential variable (the distribution of
a noise bin's power), interpolated in the log domain to the peak's frequency.

Where main lobes overlap no noise bin is visible and the quantile reads the
partials (48 dB high for equal harmonics 4 window bins apart, 50 dB above the
noise). The magnitudes do not show it, so the block is tested on phase: a
local maximum is coherent when the reassigned frequencies one window bin
either side agree with its own within 0.2 window bins (3.5% of noise maxima,
99% of resolved partials 30 dB up), and a block whose coherent maxima cover
half of it has no floor. `tracker()` then extends that across frames
(`floor_persist_gate`): a block flagged in two frames within 0.1 s has no
floor in the frames between, because the per-frame test misses about half
the frames once partials are under 4 window bins apart or gliding. Without
that step a 10 dB gate deleted real partials on short windows (wide-vibrato
voice 0.195 -> 0.889 at lowest 120 Hz, 2 cycles). The gate drops peaks less
than `floor_gate_db` above their floor before tracking and re-evaluates SMR
for the frame; peaks with no floor are kept.

Also fixes an upstream over-read in `atsa_track_frames` that the gate made
reachable: a frame's `n_peaks` was the running track count, which exceeds the
array length when a peak-less frame comes before the track list exists.

The floor is interpolated between block centres linearly in log power
against log frequency and continued below the first centre (slope held
between 0 and -2.5), which is exact for power-law noise; linear-in-frequency
interpolation left 27% of red-noise energy in partials under a 12 dB gate
(now 1.0%; white 0.03%, pink 0.35%).

Limits, all measured in `tests/noise_track_bench.c`: partials closer than
about 3.5 window bins are not recognised, so the floor can be read from them;
harmonics gliding more than half their spacing inside one window are treated
as noise. Touches `atsa.h`, `peak-detection.c` and `tracker.c`; apply after
`qatsh-atsa-track-test.patch`. Checked with AddressSanitizer and UBSan.

```sh
./scripts/apply_qatsh_peak_floor.sh apply
./scripts/apply_qatsh_peak_floor.sh status
```

CMake requires it by default (marker `ATSA_PEAK_FLOOR`).

## `qatsh-atsa-track-lr.patch`

**Opt-in** (`ANARGS.track_test = 2`, `ANARGS.track_alpha`; plugin
`AnalysisParams::trackLikelihoodTest` / `trackTestAlpha`, not saved in state,
no UI; default output byte-identical). Adds `atsa_track_test_lr`, a
track-level noise test with a stated error rate, and implies the floor
estimate of `qatsh-atsa-peak-floor.patch`. `tracker()` keeps the per-peak
floor in a side array (it is not part of `ATS_SOUND`) and runs the test
between `fill_sound_gaps` and `trim_partials`.

For every sounding segment, each frame with a floor adds
z = -ln S0((amp / nfloor)^2), where S0 is the measured probability that a
noise peak stands that far above its estimated floor (tables in `tracker.c`:
one for peaks in general, one for the peak nearest a given frequency, used
for the greedy matcher), conditioned on the lowest-magnitude threshold. The
sum over L frames is Gamma(L, 1) under the noise hypothesis; sum and L are
divided by a frame-overlap factor. The segment is removed when the tail
probability exceeds `track_alpha` (default 0.001). Segments with a floor on
fewer than half their frames use the `atsa_track_test` rule. An optional
`ANARGS.track_stat_cb` receives one `ATSA_TRACK_STAT` per segment.

Measured (`tests/noise_track_bench.c` F and G, `autotune_loss_ranking_bench
--track-lr`): noise segments kept at alpha 0.1%: 0.01-0.18% (white, hops to a
quarter window), up to 0.4% on coloured noise, 0.3-2% at half-window hop; a
sinusoid 8 dB above the floor is kept from 250 ms; breathy flute better on
48/48 settings (best 0.139 -> 0.085) and better than `atsa_track_test` on
44/48. Not included: a doublet fit for segments labelled unresolved.
Touches `atsa.h` and `tracker.c`; apply after
`qatsh-atsa-peak-floor.patch`. Checked with AddressSanitizer and UBSan.

```sh
./scripts/apply_qatsh_track_lr.sh apply
./scripts/apply_qatsh_track_lr.sh status
```

CMake requires it by default (marker `ATSA_TRACK_LR`).

## `qatsh-atsa-cluster-fit.patch`

**Opt-in** (`ANARGS.cluster_fit = 1`, plugin `AnalysisParams::clusterFit`,
not saved in state, no UI; default output byte-identical). Adds
`atsa_cluster_fit` and its kernel tables (`atsa_cluster_table_new`): peaks
closer than 3.5 window bins and within 40 dB of each other (2 to 6 of them)
are re-estimated by a joint linear least-squares fit of the spectrum around
them, each component modelled as c e^{jwt}(1 + gamma t); the frequency is
moved by Im gamma and the fit repeated to convergence. Frequency, amplitude,
phase and amplitude slope of the group are replaced only if it converges
with a relative residual under 3e-4, no frequency moves more than 0.75 bins,
no amplitude changes by more than 8 dB and the components stay 1.5 bins
apart. `tracker()` runs it after the DDM, per window in multi-resolution
analysis, for Blackman-Harris and Nuttall windows only (the fitted band is
cut 2 bins past the group, which needs negligible side lobes).

Measured (`tests/cluster_fit_bench.c`): a steady pair 2.5 bins apart goes
from 0.21 bins and 0.50 dB of error to 0.0005 bins and 0.003 dB; the weaker
of a pair 12 dB apart at 2 bins from 0.48 bins and 3.2 dB to 0.002 bins and
0.012 dB; fast chirps are refused. End to end the semitone dyad improves on
42 of 48 settings and no other bench sound changes by more than 0.003. It
does not split a merged peak. Touches `atsa.h`, `peak-detection.c` and
`tracker.c`; apply after `qatsh-atsa-track-lr.patch`. Checked with
AddressSanitizer and UBSan.

```sh
./scripts/apply_qatsh_cluster_fit.sh apply
./scripts/apply_qatsh_cluster_fit.sh status
```

CMake requires it by default (marker `ATSA_CLUSTER_FIT`).

## `qatsh-atsa-doublet-split.patch`

**Opt-in** (`ANARGS.doublet_split = 1`, plugin `AnalysisParams::doubletSplit`,
not saved in state, no UI). Adds `atsa_doublet_split` and a third kernel
table (transform of tau^2 * window): a lone peak is replaced by two steady
components when a one-component fit with linear modulation leaves a residual
above 3e-4, a two-component Gauss-Newton fit converges below 3e-4, and that
residual is under a tenth of both the linear and the quadratic one-component
residuals; the pair must be 0.7 to 2.5 bins apart and within 20 dB. Measured
in `tests/cluster_fit_bench.c` and `docs/STATUS.md`. Touches `atsa.h`,
`peak-detection.c` and `tracker.c`; apply after
`qatsh-atsa-cluster-fit.patch`.

Checked with AddressSanitizer and UBSan.

```sh
./scripts/apply_qatsh_doublet_split.sh apply
./scripts/apply_qatsh_doublet_split.sh status
```

CMake requires it by default (marker `ATSA_DOUBLET_SPLIT`).

## `qatsh-atsa-resid-floor.patch`

**Opt-in** (`ANARGS.resid_floor = 1`, plugin `AnalysisParams::residFloor`,
not saved in state, no UI; read only when `peak_floor`, `floor_gate_db` or
`track_test = 2` is in use, Blackman-Harris and Nuttall windows). Adds
`atsa_resid_floor`, `atsa_cluster_table_resid` and
`atsa_floor_block_centre`: per frame, the coherent peaks get one complex
amplitude each by a joint least-squares fit at their estimated frequencies
(with a modulation kernel of order 8 where the DDM slopes are significant),
the fit is subtracted, each bin's residual power is divided by the share of
noise the fit leaves there, and the block floor is the 25% quantile of the
usable bins. A block where the remaining detected peaks explain all but 5%
of that residual holds partials closer than the coherence test can see and
gets no floor; `tracker()` then treats it like a dense block, for the plain
floor as well. `tracker()` gives the median over 0.1 s to the peaks that
have no floor of their own. Measured in `tests/noise_track_bench.c`
section H and `docs/STATUS.md` (2026-11-28). Touches `atsa.h`,
`peak-detection.c` and `tracker.c`; apply after
`qatsh-atsa-doublet-split.patch`.

Checked with AddressSanitizer and UBSan.

```sh
./scripts/apply_qatsh_resid_floor.sh apply
./scripts/apply_qatsh_resid_floor.sh status
```

CMake requires it by default (marker `ATSA_RESID_FLOOR`).

## `qatsh-atsa-residual-level.patch`

**Always on; changes the level of every residual render** (the model and
`.ats` files are unchanged). `ATSA_NOISE_VARIANCE` goes from 0.04 to 1/18.
`residual_analysis` stores the one-sided energy of each band over a window
of M samples, M P / 2 for a band of power P; synthesis plays a band as a
sinusoid of amplitude `sqrt(E / (M * ATSA_NOISE_VARIANCE))` times `randi`
(mean square 2/9), power `E / (9 M ATSA_NOISE_VARIANCE)`. With 0.04 that is
P / 0.72: every residual band was 1.43 dB too loud. Measured before and
after in `docs/STATUS.md` (2026-11-28). The constant is read by
`synthesis.c`, `synthesis.atsh.c` and, in the plugin, the band-noise
renderer, the morph renderer, the morph residual preview and the noisiness
descriptor, so all of them move together by -1.43 dB. Touches `atsa.h`;
apply after `qatsh-atsa-resid-floor.patch`.

```sh
./scripts/apply_qatsh_residual_level.sh apply
./scripts/apply_qatsh_residual_level.sh status
```

CMake requires it by default (marker `ATSA_RESIDUAL_LEVEL`).
