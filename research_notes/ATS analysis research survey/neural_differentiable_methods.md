# Neural and differentiable approaches to sinusoidal / spectral modeling (2019-2026) as candidates for the ATS analysis stage

Verification legend used throughout:
- **[OPENED]** = primary page (arXiv abs/HTML, publisher page, repo, or the PDF text) was fetched and read in this session.
- **[SNIPPET]** = seen only in search-result summaries or as described by another opened paper; treat as lower confidence.
- **UNVERIFIED** = not opened at all; listed only under Gaps.
- "No number reported here" means the page I opened did not contain it; I did not fill it in from memory.

ATS-fit labels: **PER-SOUND** (usable by optimisation on one sound, no dataset), **PRETRAINED** (needs a shipped trained model), **TRAIN-REQUIRED** (needs a dataset and training by us), **IDEA-ONLY** (transferable concept, no reusable artefact), **N/A**.

---

## 1. DDSP and descendants; what the Hayes et al. review says about sinusoidal models and open problems

### Takeaway
DDSP made additive/harmonic-plus-noise synthesis differentiable, but almost all of that literature constrains frequencies to harmonics of an externally supplied f0; the 2024 Frontiers review states outright that unconstrained (ATS-like, inharmonic) differentiable sinusoidal models are rare and that estimating oscillator frequencies by gradient descent is an open problem. Nothing in this lineage outputs an ATS-style editable partial matrix for arbitrary inharmonic sounds without either a classical tracker or a trained encoder.

### Cited Findings

**DDSP (Engel, Hantrakul, Gu, Roberts; 2020; ICLR 2020 per the user's brief, arXiv page lists no venue)** [OPENED abs]
- Introduces a library of differentiable DSP components (harmonic oscillator bank, filtered noise, reverb) trained end to end; claims high-fidelity synthesis "without large autoregressive models or adversarial losses", independent control of pitch and loudness, extrapolation to unseen pitches, dereverberation and timbre transfer. Code: github.com/magenta/ddsp. — [arXiv 2001.04643](https://arxiv.org/abs/2001.04643)
- The review characterises it as a differentiable harmonic oscillator bank inside spectral modelling synthesis with CREPE supplying pitch, i.e. frequencies are not learned by gradient. — [Hayes et al. review, Frontiers](https://www.frontiersin.org/journals/signal-processing/articles/10.3389/frsip.2023.1284100/full)
- Engel et al. themselves noted that the frequency gradient "yields oscillatory gradients" (as quoted by the review). — [Hayes et al. review](https://www.frontiersin.org/journals/signal-processing/articles/10.3389/frsip.2023.1284100/full)
- ATS fit: **TRAIN-REQUIRED / IDEA-ONLY**. Harmonic-only, needs f0 from outside, trained per instrument on a dataset. The useful transferable part is the differentiable synth + multi-scale spectral loss pattern, which the ATS fork already has in non-gradient form.

**Self-supervised Pitch Detection by Inverse Audio Synthesis (Engel, Hantrakul, Swavely, Roberts, Hawthorne; 2020; ICML 2020 Workshop on Self-supervision in Audio and Speech)** [OPENED Google Research page; PDF at OpenReview not opened]
- Generates synthetic audio with differentiable synthesizers and trains feature extractors to infer the parameters; builds a hierarchy from sinusoidal to harmonic representations to disentangle pitch from timbre. — [Google Research](https://research.google/pubs/self-supervised-pitch-detection-by-inverse-audio-synthesis/); PDF link given there: [OpenReview](https://openreview.net/forum?id=RlVTYWhsky7)
- Per the review: it introduced "a differentiable unconstrained additive synthesiser" for monophonic pitch estimation in analysis-by-synthesis; it needed a "self-supervised pre-training stage" on synthetic harmonic-plus-noise data with a parameter regression loss, which "circumvents the non-convexity issue"; and it added a sinusoidal consistency loss, a permutation-invariant parameter loss between sets of sinusoids. — [Hayes et al. review](https://www.frontiersin.org/journals/signal-processing/articles/10.3389/frsip.2023.1284100/full)
- A search-result summary describes the consistency loss as inspired by the two-way mismatch algorithm. [SNIPPET] — [mlanthology entry](https://mlanthology.org/icmlw/2020/engel2020icmlw-selfsupervised)
- Schwär & Müller re-ran this paper's sinusoidal encoder + sinusoidal synthesizer (100 time-varying sinusoids, NSynth) with reconstruction loss only; with the original MSS configuration it did not converge (see section 2). — [Schwär & Müller PDF](https://www.audiolabs-erlangen.de/content/05_fau/professor/00_mueller/03_publications/2023_SchwaerM_MultiScaleSpecLoss_IEEE-SPL.pdf)
- ATS fit: **TRAIN-REQUIRED**. It is the closest published thing to "a neural ATS front end" (frame-wise unconstrained sinusoids), but it is an amortised encoder trained on NSynth-like harmonic single notes; results are on harmonic/monophonic material.

**A review of differentiable digital signal processing for music and speech synthesis (Hayes, Shier, Fazekas, McPherson, Saitis; Frontiers in Signal Processing vol. 3, published 11 Jan 2024; DOI 10.3389/frsip.2023.1284100; arXiv 2308.15422)** [OPENED, Frontiers full text, sections 1-4 and 6; reference list]
- Additive synthesis is "a finite sum of sinusoidal components"; the harmonic case constrains ω_k = kω_0. — [review](https://www.frontiersin.org/journals/signal-processing/articles/10.3389/frsip.2023.1284100/full)
- "vastly fewer examples of differentiable unconstrained models exist in the literature than of their constrained counterparts." — [review](https://www.frontiersin.org/journals/signal-processing/articles/10.3389/frsip.2023.1284100/full)
- "the non-convexity of the sinusoidal oscillators with respect to their frequency parameters leads to a challenging optimisation problem." — [review](https://www.frontiersin.org/journals/signal-processing/articles/10.3389/frsip.2023.1284100/full)
- Turian & Henry found "gradients for most loss functions were uninformative with respect to the ground truth frequency", even for a single sinusoid. — [review](https://www.frontiersin.org/journals/signal-processing/articles/10.3389/frsip.2023.1284100/full)
- Remedies catalogued: (i) pretraining with parameter regression (Engel 2020b); (ii) complex surrogate (Hayes 2023), which "does not directly accommodate time-varying frequency parameters", reused by Carson et al. 2023 for a differentiable LFO; (iii) harmonic constraints / fixed tuning ratios (Engel 2020a; Caspe 2022); (iv) inharmonic extensions via explicit piano inharmonicity (Renault 2022) and resonant IIR filterbanks for percussive sounds (Diaz 2023). — [review](https://www.frontiersin.org/journals/signal-processing/articles/10.3389/frsip.2023.1284100/full)
- Wavetable vs additive: Shan et al. 2022 "outperformed the DDSP additive model in terms of reconstruction error when using 20 wavetables." — [review](https://www.frontiersin.org/journals/signal-processing/articles/10.3389/frsip.2023.1284100/full)
- Losses (Sec. 4): time-domain loss "penalises imperceptible shifts in oscillator phase"; MRSTFT is "a weighted sum of the different spectral loss formulations at different resolutions"; "A consensus on the best spectral loss configuration has not emerged"; configurations range from four to twelve resolutions; a masked spectral loss evaluates only "frequency bins containing harmonics of the known fundamental frequency" (Wang & Yamagishi 2020); an explicit f0 regression loss was needed for singing because MRSTFT alone was insufficient (Wu et al. 2022). — [review](https://www.frontiersin.org/journals/signal-processing/articles/10.3389/frsip.2023.1284100/full)
- Parameter loss is problematic because "small changes in parameter space may yield large changes in the output" (Esling 2020) but works as self-supervision with differentiable synths; Han et al. 2023 reweight parameter contributions to approximate perceptual losses including joint time-frequency scattering (Muradeli 2022). — [review](https://www.frontiersin.org/journals/signal-processing/articles/10.3389/frsip.2023.1284100/full)
- Open questions (Sec. 6.3.4): "The difficulty estimating oscillator frequencies by gradient descent"; FM modulator tuning ("FM synthesis continues to be an open challenge"); effect of permutation symmetry of parameters on optimisation is unstudied; "Estimating global parameters like ADSR segment times appears to be challenging"; delay estimation needs specialised losses. Evaluation: "there does not exist a unified framework for evaluating DDSP-based audio synthesisers." — [review](https://www.frontiersin.org/journals/signal-processing/articles/10.3389/frsip.2023.1284100/full)
- The review text I read does not discuss optimal-transport losses (it predates Torres et al.), so that line of work is post-review.

**Modulation Discovery with DDSP (Mitcheltree, Tan, Reiss; WASPAA 2025, best paper candidate; arXiv 2510.06204)** [OPENED abs]
- Neural sound matching that recovers interpretable modulation curves (envelopes, LFOs) via modulation extraction + constrained control-signal parameterisations + DDSP; reports a trade-off between interpretability and sound-matching accuracy; code, audio and VST plugins at christhetree.github.io/mod_discovery. No quantitative metrics on the page. — [arXiv 2510.06204](https://arxiv.org/abs/2510.06204)
- ATS fit: **IDEA-ONLY**. Relevant to representing ATS partial amplitude/frequency trajectories with low-dimensional constrained curves (splines) rather than frame-wise values, which is also how gradient fitting is usually regularised.

### Inferences
- The DDSP lineage answers question (b)/(c) more than (a): its durable contributions for ATS are loss design and the practice of constraining the parameter space (harmonic templates, inharmonicity coefficient, low-order envelopes), not a ready analysis engine.
- Because the review singles out unconstrained sinusoidal models as under-explored and the surrogate as not handling time-varying frequency, a classical tracker (ATS) providing initial partials is not a legacy choice but still the working state of the art for inharmonic sounds; differentiable refinement would be a novel-ish contribution rather than a port of an existing method.
- Permutation symmetry (unstudied per the review) is avoided automatically if ATS tracks define partial identity before refinement.

### Gaps
- Full text of Engel et al. 2020b (OpenReview PDF) not opened; details of encoder size, CPU cost and exact losses are UNVERIFIED.
- DDSP ICLR 2020 venue is as given in the brief; the arXiv abstract page lists no venue.
- magenta/ddsp licence (Apache-2.0 from memory) UNVERIFIED in this session.
- Carson et al. 2023 (differentiable LFO using the surrogate), Caspe et al. 2022 (DDX7), Shan et al. 2022 (differentiable wavetable), Han et al. 2023, Muradeli et al. 2022 (JTFS loss) are cited via the review only; primary pages not opened.
- Review sections 5 and 7 (applications detail, conclusions) were not returned by the fetch.

---

## 2. Non-convexity of frequency estimation by gradient descent, and better losses

### Takeaway
The failure mode is well characterised: with standard (Hann, log-compressed, power-of-two) multi-scale spectral losses, the loss versus oscillator frequency is periodic at Fs/N from spectral leakage and its gradient sign is near chance at fine pitch offsets; convexity exists only while main lobes overlap. Published remedies (flat-top window + log(1+x) + prime window sizes; 1-D Wasserstein across frequency; complex damped-sinusoid surrogate) all work on synthetic stationary or harmonic signals and each has a documented limitation; none is validated on dense, time-varying, inharmonic real sounds. For ATS this implies gradient refinement should be local (initialised from tracked peaks, inside the main lobe) and that the loss configuration matters more than the optimiser.

### Cited Findings

**I'm Sorry for Your Loss: Spectrally-Based Audio Distances Are Bad at Pitch (Turian, Henry; 2020; ICBINB workshop @ NeurIPS 2020; arXiv 2012.04572)** [OPENED ar5iv]
- Synthetic benchmark on pure sines, pitch 30-4000 Hz log-sampled, level 0 to -25 dB, 1000 trials; metric is gradient-sign / dissimilarity ranking accuracy at analytic (ε→0), fine (±30 cents) and coarse (±600 cents) resolution. — [ar5iv 2012.04572](https://ar5iv.labs.arxiv.org/html/2012.04572)
- Pitch accuracy (analytic / fine / coarse): spectrogram 0.617/0.574/0.695; log spectrogram 0.548/0.541/0.679; Mel 0.511/0.479/0.580; MFCC 0.532/0.603/0.648; MSS 0.771/0.905/0.978; log MSS 0.532/0.665/0.879; spectral centroid 0.515/1.000/1.000; NSynth WaveNet –/0.588/0.862; VGGish –/0.536/0.652; OpenL3 –/0.594/0.989; wav2vec 2.0 –/0.727/0.831. — [ar5iv 2012.04572](https://ar5iv.labs.arxiv.org/html/2012.04572)
- Linear-magnitude MSS is the best of the spectral losses; log compression hurts; neural embeddings are only reliable at coarse distances; multi-scale analysis and Hann windowing smooth the search space but fine-grained local minima remain. — [ar5iv 2012.04572](https://ar5iv.labs.arxiv.org/html/2012.04572)
- Data/training: none (benchmark). Code: not checked. ATS fit: **IDEA-ONLY** — diagnostic; suggests benchmarking the fork's own multi-resolution loss with the same gradient-sign test before using it for gradient refinement.

**Sinusoidal Frequency Estimation by Gradient Descent (Hayes, Saitis, Fazekas; ICASSP 2023; DOI 10.1109/ICASSP49357.2023.10095188; arXiv 2210.14476)** [OPENED abs + ar5iv full text]
- Surrogate: s_n(z) = Re(z^n) = |z|^n cos(n∠z), an exponentially decaying sinusoid; frequency is the argument of complex z, |z| is a per-sample decay; Wirtinger derivative ∂s_n/∂z̄ = (n/2) z̄^(n−1); a linear gain per component is learned jointly; amplitudes can alternatively be recovered afterwards by ordinary least squares. The optimiser can move z inside the unit circle and come back out at the right angle, which is what escapes the local minima. — [ar5iv 2210.14476](https://ar5iv.labs.arxiv.org/html/2210.14476)
- Experiments are purely synthetic: stationary real sinusoids in white noise, N = 4096, phase 0; single-sinusoid test over 100 frequencies × 20 SNRs (0-40 dB), Adam for 50k steps at lr 1e-4; multi-sinusoid K ∈ {2, 8, 32}, 100k steps. — [ar5iv 2210.14476](https://ar5iv.labs.arxiv.org/html/2210.14476)
- Results (figures only, no tables): with time-domain MSE the single-sinusoid error is comparable to the Cramér-Rao bound; with DFT-magnitude MSE the mean error floors around −83 dB; surrogate beats a plain differentiable sinusoid baseline for all K but degrades slightly as K grows; components are resolved one at a time in plateaus. — [ar5iv 2210.14476](https://ar5iv.labs.arxiv.org/html/2210.14476)
- Stated limitations: convergence and bias not studied; with more components there is a local minimum where several surrogate components fit one target component, costing the quieter partials; permutation symmetry not studied; neural-controller use is future work. — [ar5iv 2210.14476](https://ar5iv.labs.arxiv.org/html/2210.14476)
- The review adds that the surrogate "does not directly accommodate time-varying frequency parameters." — [Hayes et al. review](https://www.frontiersin.org/journals/signal-processing/articles/10.3389/frsip.2023.1284100/full)
- Training/data: none; per-signal. CPU cost: not reported; 50k-100k Adam steps on 4096 samples is slow relative to a classical estimator. Code: no repository URL in the text I read. — [ar5iv 2210.14476](https://ar5iv.labs.arxiv.org/html/2210.14476)
- Follow-on use: DiffVox (DAFx25) applies a damped-sinusoid surrogate to learn delay time with frequency-sampling [SNIPPET]. — [DAFx25 paper 9](https://www.dafx.de/paper-archive/2025/DAFx25_paper_9.pdf)
- ATS fit: **PER-SOUND in principle, weak in practice**. It solves global search from a random start for stationary sinusoids — a problem ATS peak picking already solves cheaply. It fits ATS best for exponentially decaying partials (it is natively a damped-sinusoid model) in short frames; it is not a drop-in for time-varying tracks.

**Multi-Scale Spectral Loss Revisited (Schwär, Müller; IEEE Signal Processing Letters 30:1712-1716, 2023; DOI 10.1109/LSP.2023.3333205; open access)** [OPENED, full PDF text extracted]
- General MSS = sum over window sizes and compression functions of a distance between compressed spectrograms; configurations coded by window (rectangular WR, Hann WH, flat-top WF), size set S, compression C, distance D (D1 = ℓ1, D2 = squared ℓ2). "Original" DDSP MSS = (WH, S4, C4, D1). — [Schwär & Müller PDF](https://www.audiolabs-erlangen.de/content/05_fau/professor/00_mueller/03_publications/2023_SchwaerM_MultiScaleSpecLoss_IEEE-SPL.pdf)
- Mechanism: rectangular and (less so) Hann windows give "strong periodic fluctuations of L_x(z) with a period of Fs/N" from spectral leakage relative to DFT bins; flat-top's low sidelobes give "a smoother loss landscape with a unique local minimum at z = f_tgt". Design goal: "a wide mainlobe and numerically negligible sidelobes". — [Schwär & Müller PDF](https://www.audiolabs-erlangen.de/content/05_fau/professor/00_mueller/03_publications/2023_SchwaerM_MultiScaleSpecLoss_IEEE-SPL.pdf)
- Window size: the locally convex region is as wide as the main-lobe overlap, so it is wider for small windows; large windows discriminate close sinusoids. — [Schwär & Müller PDF](https://www.audiolabs-erlangen.de/content/05_fau/professor/00_mueller/03_publications/2023_SchwaerM_MultiScaleSpecLoss_IEEE-SPL.pdf)
- Compression: log(x + ε) amplifies the periodic behaviour via large negative values at window zeros; they propose log(1 + γx) (their C2, γ = 1) so the compressed value is ≥ 0. ℓ1 "slightly amplifies the periodic fluctuations" relative to squared ℓ2. — [Schwär & Müller PDF](https://www.audiolabs-erlangen.de/content/05_fau/professor/00_mueller/03_publications/2023_SchwaerM_MultiScaleSpecLoss_IEEE-SPL.pdf)
- "Modified Hann MSS" uses prime window sizes instead of powers of two so the frequency does not coincide with DFT bins of several sizes at once. "Smooth MSS" = (flat-top, prime-size set S5, log(1+x), squared ℓ2) gives high gradient-sign ranking accuracy down to 0.3-cent steps, but performance drops at 300-cent steps "due to vanishing gradients when the mainlobes do not overlap". The authors say these are illustrations, not a claimed "best" configuration. — [Schwär & Müller PDF](https://www.audiolabs-erlangen.de/content/05_fau/professor/00_mueller/03_publications/2023_SchwaerM_MultiScaleSpecLoss_IEEE-SPL.pdf)
- DDSP autoencoder test (Engel 2020b encoder, 100 sinusoids, NSynth, reconstruction loss only): only smooth MSS converged consistently; on 1000 synthetic harmonic test tones (F0 30-800 Hz, 10 harmonics) frequency error was 27±35 cents for smooth MSS vs 838±647 (original) and 1467±932 (modified Hann); CREPE-based raw pitch accuracy on MDB-melody-synth resynthesis 0.81±0.09 vs 0.01±0.03 and 0.27±0.15. Authors call these "preliminary experiments". — [Schwär & Müller PDF](https://www.audiolabs-erlangen.de/content/05_fau/professor/00_mueller/03_publications/2023_SchwaerM_MultiScaleSpecLoss_IEEE-SPL.pdf)
- Independent 2026 data point (non-gradient optimiser, plate-reverb IRs, CMA-ES): uncompressed L1 on STFT magnitudes reached geometric-mean NMSE 4.9e-14 with 100% convergence; log-magnitude only 1.3e-1 / 0%; challenge MSS baseline (log + multi-resolution) 1.3e-1 / 2%; bounded log(1+x) 8.9e-4 / 40%; MSS+spectral convergence 2.7e-4 / 68%. The authors attribute the gap mainly to log-magnitude compression; window size mattered less (saturating at 4096). — [Park, Yi, Kim, Kim, arXiv 2608.28818](https://arxiv.org/html/2608.28818)
- Training/data: none for the loss. Cost: plain STFTs. Code: no repository found in this session. ATS fit: **PER-SOUND, directly applicable (c)**. Cheapest, most concrete change for the fork's analysis-by-synthesis scorer: flat-top (or other very-low-sidelobe) window, non-power-of-two sizes, log(1+γx) or linear magnitudes, squared ℓ2 — at least for the frequency-sensitive part of the objective.

**Unsupervised Harmonic Parameter Estimation Using DDSP and Spectral Optimal Transport (Torres, Peeters, Richard; ICASSP 2024; arXiv 2312.14507)** [OPENED abs + HTML v3]
- SOT loss: per-frame 2-Wasserstein distance along the frequency axis between normalised spectra (each frame sums to 1), computed with the 1-D quantile-function closed form; representation is squared-magnitude STFT with a flat-top window, hop 256; a per-frame cutoff discards reconstruction energy above the point where cumulative energy matches the reference (reduces octave errors); a log-frequency variant exists; total objective L_SOT + 0.05·L_lin-MSS (the "vertical" term). — [arXiv 2312.14507 HTML](https://arxiv.org/html/2312.14507v3)
- Data: 4,000 synthetic 16 kHz signals of 4,096 samples, fixed f0 40-1950 Hz, 1-8 harmonics; a lightweight encoder predicts f0 and harmonic amplitudes (trained, amortised). — [arXiv 2312.14507 HTML](https://arxiv.org/html/2312.14507v3)
- Results (mean (std), 5 runs): MSS-Lin LSD 46.4 dB, RPA 20.2%, RCA 26.9%; MSS-LogLin 80.5 / 1.4 / 4.0; SOT-2048 23.5 (3.5) / 75.0 (43.2) / 99.2 (1.6); SOT-512 40.5 / 42.9 / 62.3; SOT-512-LogF 25.9 / 55.4 / 86.8; SOT without cutoff 70.6 / 23.7 / 46.0. Note the very large RPA variance and that RCA ≫ RPA (octave errors persist). — [arXiv 2312.14507 HTML](https://arxiv.org/html/2312.14507v3)
- Stated limitations: high sensitivity to initialisation and to small spectral variations (side lobes, noise); requires matching harmonic count; horizontal (SOT) and vertical (MSS) terms may conflict; stability with many harmonics, transients or inharmonicity is open; "struggled on NSynth in preliminary experiments"; may not suffice for real signals. — [arXiv 2312.14507 HTML](https://arxiv.org/html/2312.14507v3)
- Code: github.com/bernardo-torres/1d-spectral-optimal-transport (paper) and a pip-installable `sot-loss` package at github.com/bernardo-torres/spectral-optimal-transport [SNIPPET for the second]. Licence not checked. — [arXiv 2312.14507 HTML](https://arxiv.org/html/2312.14507v3); [GitHub](https://github.com/bernardo-torres/spectral-optimal-transport)
- Related uses: DiffSound uses a Sinkhorn-approximated OT loss then switches to multi-scale spectral loss once progress plateaus, noting OT is less effective when spectrograms are already well aligned [SNIPPET]; DiffMoog suggests Wasserstein distance might mitigate frequency-gradient issues [SNIPPET]. — [arXiv 2409.13486](https://arxiv.org/html/2409.13486v1); [arXiv 2401.12570](https://arxiv.org/html/2401.12570v1)
- ATS fit: **PER-SOUND loss, coarse stage only**. The 1-D quantile form is trivial in C++ (cumulative sums + sorted merge per frame), no training. But normalisation discards level, noise mass corrupts the transport plan, and the published evidence is synthetic harmonic tones. Sensible only as a coarse "pull" for mis-tuned partial groups, followed by a conventional spectral loss — the same schedule DiffSound uses.

**Mesostructures: Beyond Spectrogram Loss in Differentiable Time-Frequency Analysis (Vahidi, Han, Wang, Lagrange, Fazekas, Lostanlen; JAES 71(9):577-585, Sept 2023; DOI 10.17743/jaes.2022.0103; arXiv 2301.10183)** [SNIPPET — search summary of arXiv abstract; paper not opened]
- Argues short-time spectral distances are sensitive to time misalignment; uses joint time-frequency scattering (JTFS) as a time-invariant multiscale differentiable similarity for synthesis parameters governing mesostructure (arpeggios, relative time lags and frequency intervals between events). — [arXiv 2301.10183](https://arxiv.org/abs/2301.10183)
- 2026 comparison of four differentiable losses in out-of-domain sound matching (Salimi, Penner, Eng, Hindle, Zaïane; arXiv 2608.27698, preprint): SIMSE_Spec best for filter-cutoff recovery, DTW_Envelope best for amplitude modulation, JTFS best for smooth pitch trajectories; parameter-based evaluation agreed with listening tests on the top-ranked loss in 5 of 7 scenarios. No numeric scores in the abstract. — [arXiv 2608.27698](https://arxiv.org/abs/2608.27698)
- ATS fit: **IDEA-ONLY / low**. JTFS targets modulation-scale structure and deliberate time-shift invariance; ATS refinement starts from aligned classical estimates where misalignment is not the problem. JTFS is also far heavier than STFT losses (cost not quantified in sources opened).

**Unsupervised Instantaneous Phase and Frequency Tracking by Inverse Voice Synthesis (Yu, Fazekas; arXiv 2610.03058, 2 Oct 2026, "submitted to ICASSP 2027")** [OPENED abs]
- Source-filter model with an alias-free additive source; differentiating instantaneous phase gives instantaneous frequency and hence F0 "without an external tracker"; waveform error supervises only the deterministic harmonic path, a spectral loss covers the full signal. On M4Singer and LM-SSD, SRER 8.1 dB while neural baselines remain negative; highest overall F0 accuracy on LM-SSD among tested methods; glottal closure instants within 0.53 points of REAPER's identification rate; GOLF with external F0 still has lower spectral distortion. No code link on the page. — [arXiv 2610.03058](https://arxiv.org/abs/2610.03058)
- ATS fit: **TRAIN-REQUIRED (probably), IDEA-ONLY**. The idea of supervising the deterministic (sinusoidal) path with a waveform/phase-aware loss and the residual with a spectral loss maps directly onto ATS's sinusoids-plus-band-noise split; whether it is per-signal or dataset-trained is not stated on the abstract page. Voice only, harmonic only.

**Other 2025-2026 evidence that gradient descent on physical/sinusoidal parameters is still fragile**
- Park et al. (DAFx challenge Task A, 2026): "direct gradient descent on the simulator tended to diverge and was hard to stabilize"; they used CMA-ES + ternary search (median ~32-33 s, mean ~77 s per IR on a Quadro RTX 6000). — [arXiv 2608.28818](https://arxiv.org/html/2608.28818)
- Diaz & Sandler (DAFx 2025): gradient-based parameter fitting in their modal framework "is more sensitive to initialisation than other methods" while being more interpretable/compact. — [arXiv 2505.05940](https://arxiv.org/abs/2505.05940)
- Shier et al. 2023 call oscillator-frequency estimation by gradient descent "one major technical roadblock" and fall back on a peak-picking tracker. — [arXiv 2309.06649 HTML](https://arxiv.org/html/2309.06649)

### Inferences
- The three remedies attack different regimes: OT gives long-range frequency gradients (coarse), flat-top/log1p MSS gives a clean basin within main-lobe overlap (fine), the surrogate gives global search for stationary/damped components. ATS already supplies initial frequencies within a bin, i.e. inside the main lobe, so the fine-stage loss design (Schwär & Müller) is the relevant one; OT and surrogate address a problem ATS mostly does not have.
- A linear-phase-aware or time-domain least-squares term is what reached the CRLB in Hayes et al.; magnitude-only losses floored. For final refinement of ATS frequencies/phases, per-frame (weighted) nonlinear least squares on the complex spectrum or waveform — i.e. classical Gauss-Newton / variable projection with amplitudes solved linearly — is the principled version of "gradient refinement" and does not need autodiff. This is an inference from the amplitude-by-least-squares step in Hayes et al., not a published DDSP result.
- Log-compressed spectral losses appear harmful for frequency-parameter search across three independent sources (Turian & Henry; Schwär & Müller; Park et al.), irrespective of gradient vs evolutionary optimiser. If the fork's analysis-by-synthesis score uses log magnitudes with Hann windows at power-of-two sizes, its score surface over frequency-affecting parameters is likely rougher than necessary.
- No source demonstrates gradient refinement of hundreds of time-varying inharmonic partials on real recordings; the multi-component local minimum reported by Hayes et al. (several components collapsing on one loud partial) is the specific risk for dense ATS partial sets, mitigated by keeping tracker-assigned identities and bounding frequency moves.

### Gaps
- No 2024-2026 paper was found that extends the complex surrogate to time-varying unconstrained additive synthesis, or titled anything like "differentiable additive synthesis with frequency estimation"; three differently-worded extended searches returned only the 2022-2023 works above. Absence in search is not proof of absence.
- No 2025-2026 follow-up to spectral optimal transport specifically for sinusoidal/partial estimation was found.
- Mesostructures/JTFS paper and the Muradeli et al. 2022 JTFS-loss paper were not opened; JTFS compute cost and Kymatio licence UNVERIFIED.
- Code/licence for Hayes et al. surrogate and Schwär & Müller configurations not located.
- Whether Yu & Fazekas 2026 is per-utterance optimisation or dataset-trained is not stated on the abstract page.
- Müller's 2025 talk "Loss Functions Matter: Three Case Studies in Informed Loss Design" surfaced in search but was not opened.

---

## 3. Per-signal differentiable sinusoidal/additive analysis, atoms/splats, INRs, neural line-spectral estimation

### Takeaway
I found no published, reusable system that performs per-sound gradient-descent refinement of an explicit time-varying inharmonic partial set for music audio; the closest per-signal works are modal/damped-sinusoid fits with frequencies held fixed and only decay/gain optimised. "Audio Gaussian splatting" in 2025-2026 means spatial sound fields or codec bottlenecks, not editable sinusoidal atoms. Implicit neural representations fit one signal but give weights, not partials, and are documented as hard to edit.

### Cited Findings

**Differentiable Modelling of Percussive Audio with Transient and Spectral Synthesis (Shier, Caspe, Robertson, Sandler, Saitis, McPherson; Forum Acusticum 2023; arXiv 2309.06649)** [OPENED abs + HTML]
- Sinusoids are not learned: a Serra-SMS-style peak-picking tracker on a CQT (20 Hz minimum, 24 bins/octave, 10 octaves, hop 256) yields up to 64 time-varying non-harmonic sinusoids, linearly interpolated to sample rate with initial phase. Learned parts: noise encoder (gains for 128 linear noise bands per frame), transient encoder, and a FiLM-modulated TCN that generates transients from the sines+noise signal; trained with multi-resolution spectral loss. — [arXiv 2309.06649 HTML](https://arxiv.org/html/2309.06649)
- Data: ~25k one-shot drum samples from the authors' commercial packs (48 kHz, 2 s), not public. — [arXiv 2309.06649 HTML](https://arxiv.org/html/2309.06649)
- Results (spectral-flux onset error, all samples): sinusoids only 153.7; sines+noise 152.6; TCN(S)+S+N 123.4; LSD lowest for sines+noise (1.20); snare onset error 54.4 vs 84.0; cymbals/hi-hats better without the TCN; TCN adds comb-filter-like artefacts in decays. — [arXiv 2309.06649 HTML](https://arxiv.org/html/2309.06649)
- Code: none linked (audio examples at jordieshier.com/projects/differentiable_transient_synthesis/). Paper licence CC BY 4.0. — [arXiv 2309.06649](https://arxiv.org/abs/2309.06649)
- ATS fit: **TRAIN-REQUIRED; architecture is confirmation**. This is essentially "classical sinusoidal tracker + learned noise bands + learned transient generator" — the same division of labour as ATS with a neural transient add-on. It shows where neural parts earned their keep (transients/onsets for membranophones) and where they did not (cymbals). Requires a dataset; not per-sound.

**Band-Count Dense Modal Estimation with Fixed-Frequency Differentiable Resonator Refinement (Lu, Reiss; arXiv 2608.00667, 1 Aug 2026; 1st DAFx Parameter Estimation Challenge, Task B)** [OPENED HTML]
- Task: frequencies, decays, gains and count of modes in dense plate-reverb IRs. Method: ExtraTrees regressors predict mode counts in four bands from 372 hand-crafted descriptors (the only supervised part); modal frequencies placed on a dense linear grid per band (cap 15,000 modes); **frequencies are fixed**; Adam (80 steps, lr 0.02, grad clip 1) updates only per-mode decay and gain correction factors bounded to [1/8, 8] through tanh; loss = mean absolute log-magnitude error + small phase-consistency term + regularisation. — [arXiv 2608.00667](https://arxiv.org/html/2608.00667)
- Results (local challenge-style relative error): official peak picking 1.9699 / 1.9686 on two validation sets; dense init 0.7364 / 0.7398; + refinement 0.6859 / 0.6935; final 0.6651 / 0.6750 (about 66% reduction vs default). The peak-picking baseline finds ~69 modes vs ~5,240-6,072 reference modes. Frequency error ≈ 0.31; decay and gain errors largest (≈ 0.69-0.85). Authors caution the matcher is a local approximation and validation sets were used to choose a bound. — [arXiv 2608.00667](https://arxiv.org/html/2608.00667)
- Cost: MacBook Pro M1 Pro, **CPU only**, mean refinement 6.51 s per response; 105.64 s end-to-end for 16 responses. Code: only the challenge repo (github.com/LOGUNIVPM/1st-DAFx-Challenge) is linked. — [arXiv 2608.00667](https://arxiv.org/html/2608.00667)
- ATS fit: **PER-SOUND, closest template for (a)**. It is a concrete, CPU-timed example of the conservative recipe: classical/dense initialisation, freeze frequencies, gradient-refine amplitude-like parameters with bounded multiplicative corrections. It also evidences that gradient refinement contributed a modest increment (0.736 → 0.686) relative to the initialisation change (1.97 → 0.74).

**Fast Differentiable Modal Simulation of Non-linear Strings, Membranes, and Plates (Diaz, Sandler; DAFx 2025; arXiv 2505.05940)** [OPENED abs]
- JAX, GPU-accelerated differentiable modal framework (modes as damped oscillators, incl. von Kármán plate); inverse modelling recovers physical parameters "including tension, stiffness, and geometry" from synthetic and experimental data; more sensitive to initialisation than other methods; code "released as open source" (URL/licence not on the abstract page; paper CC BY-NC-ND). — [arXiv 2505.05940](https://arxiv.org/abs/2505.05940)
- ATS fit: **N/A as a component**; it estimates physical parameters, not free partials. Relevant only as the idea of tying partial frequencies to a few physical parameters (stiffness/inharmonicity) for strings/bars.

**Rigid-Body Sound Synthesis with Differentiable Modal Resonators (Diaz, Hayes, Saitis, Fazekas, Sandler; ICASSP 2023, DOI 10.1109/ICASSP49357.2023.10095139 [SNIPPET for venue/DOI]; arXiv 2210.15306)** [OPENED abs]
- Trains a network to generate modal resonators for a 2-D shape and material using "a bank of differentiable IIR filters", with an audio-domain objective; evaluated on synthetic objects. No numbers or code on the abstract page. — [arXiv 2210.15306](https://arxiv.org/abs/2210.15306)
- ATS fit: **TRAIN-REQUIRED / N/A** (shape-conditioned, synthetic).

**DiffSound (Jin, Xu, Gao, Wu, Wang, Li; SIGGRAPH 2024 Conference Papers; DOI 10.1145/3641519.3657493; arXiv 2409.13486)** [OPENED abs]
- Differentiable physics-based modal sound pipeline (implicit shape, high-order FEM, differentiable synth) for inverse problems: physical parameter estimation, geometric shape reasoning, impact position. Project page hellojxt.github.io/DiffSound. Uses OT loss then MSS (see section 2). — [arXiv 2409.13486](https://arxiv.org/abs/2409.13486)
- ATS fit: **N/A** (requires object geometry/physics), loss schedule is the transferable idea.

**Audio "Gaussian splatting" (2025-2026)** [SNIPPET for all]
- GS-Codec (arXiv 2610.04651): speech codec whose bottleneck fits each encoder segment as a weighted sum of 1-D Gaussian primitives via an inner gradient loop — Gaussians live in a learned latent space, not time-frequency. — [arXiv 2610.04651](https://arxiv.org/abs/2610.04651v1)
- AudioGS (arXiv 2604.08967): spectrogram-based Gaussians with spherical-harmonic directivity for sound-field reconstruction. — [arXiv 2604.08967](https://arxiv.org/abs/2604.08967)
- "Extending Gaussian Splatting to Audio" (IEEE VRW 2025): audio points for novel-view acoustic synthesis. — [IEEE CSDL](https://www.computer.org/csdl/proceedings-article/vrw/2025/148400b412/26aU8r7tQ08)
- ATS fit: **N/A**. None is an editable sparse atomic decomposition of a mono sound.

**Implicit neural representations (SIREN and successors)** [SNIPPET for all]
- SIREN (Sitzmann et al. 2020, arXiv 2006.09661) fits raw audio waveforms with periodic activations; audio requires a much larger first-layer scaling (e.g. ω0 = 3000). — [arXiv 2006.09661](https://arxiv.org/pdf/2006.09661); [arXiv 2604.15047](https://arxiv.org/pdf/2604.15047)
- "Towards Croppable Implicit Neural Representations" (NeurIPS 2024) states that the black-box nature of INRs makes them difficult to modify post-training. — [NeurIPS 2024 paper](https://proceedings.neurips.cc/paper_files/paper/2024/file/37eb3a53e5931a811c1a9498edce298a-Paper-Conference.pdf)
- Siamese SIREN (arXiv 2306.12957) targets audio compression; original SIREN degrades after weight quantisation and positional encodings add high-band noise. — [arXiv 2306.12957](https://arxiv.org/pdf/2306.12957)
- ATS fit: **N/A**. Per-signal and training-free, but the representation is network weights: no partial identities, no independent time/frequency scaling, no morphing correspondence.

**DeepFreq — Data-driven Estimation of Sinusoid Frequencies (Izacard, Mohan, Fernandez-Granda; NeurIPS 2019; arXiv 1906.00823)** [SNIPPET]
- Encoder-decoder network producing a frequency representation plus a counting module for the number of sinusoids; reported to outperform the earlier PSnet by 4-7% across noise levels; code at github.com/sreyas-mohan/DeepFreq. — [NeurIPS proceedings](https://proceedings.neurips.cc/paper/2019/file/d0010a6f34908640a4a6da2389772a78-Paper.pdf); [arXiv 1906.00823](https://arxiv.org/pdf/1906.00823)
- A 2025 paper on model-order estimation for damped complex exponentials via a structure-aware matrix pencil cites DeepFreq (arXiv 2502.17047); not confirmed whether neural. — [arXiv 2502.17047](https://arxiv.org/pdf/2502.17047)
- ATS fit: **PRETRAINED-in-theory, poor in practice**. Trained on short synthetic snapshots with few, stationary, equal-footing sinusoids; no audio-specific pretrained model was found. Classical high-resolution methods (ESPRIT/matrix pencil) remain the named alternative for damped exponentials in the 2026 modal paper. — [arXiv 2608.00667](https://arxiv.org/html/2608.00667)

**Classical partial tracking remains the reference in recent DAFx output** [SNIPPET]
- The most recent partial-tracking paper surfaced from the DAFx archive is the 2018 linear-programming tracker ("Fast Partial Tracking of Audio with Real-Time Capability through Linear Programming"); extended searches for neural/learned partial tracking 2022-2025 returned only classical work. — [DAFx archive](https://dafx.de/paper-archive/details/7Nw5ACuZtSx_zWWdEXcagQ)

### Inferences
- The published per-signal recipe that works is "classical init → freeze or tightly bound frequencies → gradient-refine amplitudes/decays with bounded multiplicative corrections → magnitude loss plus small phase term" (Lu & Reiss). For ATS this translates to refining per-partial amplitude trajectories and the 25-band noise gains jointly (which removes sinusoid/noise double counting), with frequency updates restricted to a fraction of a bin.
- Given linearity in amplitudes, the amplitude part of such refinement is a (weighted) linear least-squares problem per frame block; autodiff is only needed for frequency, envelope-shape or psychoacoustically weighted objectives.
- Sub-10-second CPU refinement for thousands of modes on an M1 (Lu & Reiss) indicates per-sound refinement of a few hundred ATS partials over seconds of audio is computationally plausible in an offline plugin analysis pass; this is an extrapolation across different models, not a measured ATS figure.
- The absence of neural partial trackers suggests the association problem is still better served by classical cost-based linking (HMM/LP), with neural components at most supplying priors (f0, onsets).

### Gaps
- "Differentiable matching pursuit" and "audio Gaussian splatting as sparse Gabor atoms" (per-signal, editable): two extended searches found nothing matching for 2023-2026. I cannot confirm such work does not exist.
- Unrolled/sparse-coding networks for line spectral estimation after DeepFreq (2020-2026): no specific successor verified; the DeepFreq facts above are from search snippets, and the DeepFreq repository licence was not checked.
- Lu & Reiss, Park et al. are challenge preprints (Aug 2026) without confirmed peer review.
- Official results and task definition of the 1st DAFx Parameter Estimation Challenge were not opened.
- SIREN-related claims are snippet-level; no paper demonstrating pitch/time editing of an audio INR was found or opened.

---

## 4. Pretrained components usable as analysis aids (f0, multi-pitch, onsets, separation)

### Takeaway
Small pretrained f0 estimators are the most immediately usable neural components for ATS: PESTO (LGPL-3.0, about 12× real time on a laptop CPU, ONNX export) and PENN/FCNF0++ (MIT) for monophonic f0 + periodicity, Basic Pitch (Apache-2.0, ~17k parameters) for polyphonic note/multipitch priors. They help harmonic-partial labelling, f0-adaptive window sizing and tracking priors; they do nothing for inharmonic sounds. A 2025 ISMIR paper argues classical SWIPE is more accurate than usually reported and beats self-supervised neural estimators, so a neural f0 is optional rather than necessary.

### Cited Findings

**CREPE (Kim, Salamon, Li, Bello; ICASSP 2018)** [OPENED repo]
- MIT licence (badge); capacities tiny/small/medium/large/full; trained on 16 kHz audio (other rates resampled); default hop 10 ms; 360 pitch bins of 20 cents; GPU recommended for speed. — [github.com/marl/crepe](https://github.com/marl/crepe)
- CPU cost data point from the PESTO repo: ~12 minutes for a 2 m 51 s file on an Intel i7-1185G7, vs ~13 s for PESTO. — [github.com/SonyCSLParis/pesto](https://github.com/SonyCSLParis/pesto)
- ATS fit: **PRETRAINED**, but dominated by smaller models on CPU; TensorFlow/Keras dependency.

**PESTO (Riou, Lattner, Hadjeres, Peeters; ISMIR 2023, Best Paper [SNIPPET]; arXiv 2309.02265)** [OPENED repo]
- Self-supervised transposition-equivariant objective on CQT frames; fewer than 30k parameters [SNIPPET, arXiv abstract]. — [arXiv 2309.02265](https://arxiv.org/html/2309.02265v1)
- Repo: LGPL-3.0; 2 m 51 s file at 10 ms hop in ~13 s on Intel i7-1185G7 (≈12× real time); ONNX models "more than twice as fast as TorchScript", ~0.7 ms per inference (hardware unspecified); streaming mode; outperforms self-supervised baselines on MIR-1K and MDB-stem-synth and is close to supervised CREPE (numbers only in images). — [github.com/SonyCSLParis/pesto](https://github.com/SonyCSLParis/pesto)
- ATS fit: **PRETRAINED, good**. ONNX → C++ via ONNX Runtime is feasible; LGPL-3.0 requires dynamic linking/relinkability consideration for a closed plugin (licence applies to code; weight terms should be checked). Monophonic only.

**PENN / FCNF0++ (Morrison, Hsieh, Pruyne, Pardo; "Cross-domain Neural Pitch and Periodicity Estimation"; arXiv 2301.12258)** [OPENED repo]
- MIT licence; default checkpoint FCNF0++ pretrained on MDB-stem-synth and PTDB (music + speech); 10 ms hop; fmin 31 Hz, fmax 1984 Hz defaults; CPU default with optional GPU. Accuracy and RTF not stated on the repo page. — [github.com/interactiveaudiolab/penn](https://github.com/interactiveaudiolab/penn)
- ATS fit: **PRETRAINED, good licence**. Also outputs periodicity, which can serve as a per-frame voiced/harmonicity confidence for sinusoid-vs-noise decisions.

**FCPE (arXiv 2509.15140, 2025)** [OPENED repo; paper via SNIPPET]
- Lynx-Net with depth-wise separable convolutions; reported RTF 0.0062 on an RTX 4090, ~5× faster than RMVPE (RTF 0.0329) and ~77× faster than CREPE (RTF 0.4775) [SNIPPET, GPU figures]. — [arXiv 2509.15140](https://arxiv.org/abs/2509.15140)
- Repo: MIT licence; CPU usage shown in the example (`device = 'cpu'`); no CPU speed figures. — [github.com/CNChTu/FCPE](https://github.com/CNChTu/FCPE)
- ATS fit: **PRETRAINED**, voice-oriented (SVC community); CPU cost not documented.

**RMVPE (Wei, Cao, Dan, Chen; INTERSPEECH 2023; arXiv 2306.15412)** [OPENED abs]
- Vocal pitch directly from polyphonic mixtures without separation; outperforms prior methods on RPA/RCA and is robust across SNRs (no numbers on the abstract page). Code: github.com/Dream-High/RMVPE. — [arXiv 2306.15412](https://arxiv.org/abs/2306.15412)
- ATS fit: **PRETRAINED, niche** (vocals over accompaniment). Licence not checked.

**Basic Pitch (Bittner, Bosch, Rubinstein, Meseguer-Brocal, Ewert; ICASSP 2022; arXiv 2203.09893)** [OPENED ar5iv]
- ~16,782 parameters, fully convolutional; input harmonic CQT (3 bins/semitone, ~11 ms hop, 7 harmonics + 1 sub-harmonic); outputs onset, note and multipitch posteriorgrams. — [ar5iv 2203.09893](https://ar5iv.labs.arxiv.org/html/2203.09893)
- On a ~7.75-minute file: ~951 MB peak memory and 24 s (vs 3.3 GB and 96 s for the MI-AMT baseline). Multipitch on Bach10: 72.5% frame accuracy vs 55.7% for Deep Salience (Deep Salience better on Su). Piano note F-measure without offsets ~70.9% vs 95.2% for Onsets and Frames. — [ar5iv 2203.09893](https://ar5iv.labs.arxiv.org/html/2203.09893)
- Apache-2.0; ships TensorFlow, CoreML, TFLite and ONNX models; works best on one instrument at a time [SNIPPET]. — [github.com/spotify/basic-pitch](https://github.com/spotify/basic-pitch)
- ATS fit: **PRETRAINED, best licence/size for polyphonic priors**. Its onset posteriorgram is also a cheap learned onset detector for transient-aware windowing. Semitone-third resolution: a prior for grouping partials into notes, not a frequency estimator.

**SLASH (Terashima, Shirahata, Kawamura; arXiv 2507.17208, July 2025, preprint)** [OPENED HTML]
- Self-supervised speech pitch with a DSP (subharmonic summation) absolute-pitch prior, differentiable spectrogram generation from F0, and band-aperiodicity + V/UV prediction. MIR-1K: RPA(50c) 0.969, log-F0 RMSE 0.018, V/UV error 0.033; beats DIO, Harvest and PESTO; competitive with CREPE (RPA 0.978); robust at 0 dB SNR. No code. — [arXiv 2507.17208](https://arxiv.org/html/2507.17208v1)
- ATS fit: **TRAIN-REQUIRED** (no released model); notable because it estimates band aperiodicity — conceptually the same quantity as ATS's per-band sinusoid/noise split.

**Lightweight self-supervised F0 + voicing for monophonic music (Bitra, Beigi; ICPRAM 2026; arXiv 2601.11768)** [OPENED abs]
- Transposition-equivariant learning on CQT with EM-style reweighting for voicing; aimed at fast single-instrument training from limited audio; RPA 95.84, RCA 96.24 (trained on MedleyDB, evaluated on MDB-stem-synth). No code link. — [arXiv 2601.11768](https://arxiv.org/abs/2601.11768)

**Improving Neural Pitch Estimation with SWIPE Kernels (Marttila, Reiss; ISMIR 2025; arXiv 2507.11233)** [OPENED abs]
- Using SWIPE kernels as a front end lets the network be an order of magnitude smaller without degradation; the authors also argue "the SWIPE algorithm alone is more accurate than commonly reported, outperforming state-of-the-art self-supervised neural pitch estimators." No numbers/code on the abstract page. — [arXiv 2507.11233](https://arxiv.org/abs/2507.11233)
- ATS fit: **IDEA-ONLY, important caveat**: a well-implemented classical SWIPE may be sufficient for ATS's f0 needs with zero model shipping.

### Inferences
- Useful roles for an f0/multipitch prior inside ATS: (1) choose analysis window length (ATS wants several periods of the lowest frequency); (2) label partials as harmonic members k·f0 vs inharmonic/noise for SMR-based selection and for harmonic-aware morph correspondence; (3) bias tracking through vibrato/crossings; (4) periodicity/aperiodicity as a soft sinusoid-vs-noise prior per frame/band.
- For an offline analysis of seconds-to-minutes on CPU, PESTO-class models are negligible cost relative to the STFT pipeline; CREPE-full is not.
- Shipping a model has licence and dependency implications that differ per candidate: MIT (PENN, FCPE, CREPE), Apache-2.0 (Basic Pitch), LGPL-3.0 (PESTO). Weight licences can differ from code licences and were not individually confirmed.

### Gaps
- SPICE (Gfeller et al. 2020): not opened; licence/weights availability UNVERIFIED.
- Neural onset detectors and neural HPSS / harmonic-noise decomposition networks: no dedicated source opened. (Simionato & Fasciani use classical HPSS to produce training targets — see section 5.)
- CPU real-time factors for PENN, FCPE and RMVPE not found; FCPE's figures are GPU-only and snippet-level.
- Parameter counts/file sizes for CREPE capacities not on the repo page read.
- PESTO accuracy numbers are only in images; the 2025 "PESTO: Real-Time Pitch Estimation…" journal extension surfaced in search but was not opened.

---

## 5. Neural vocoders/synths with explicit sinusoidal structure; polyphonic and inharmonic DDSP

### Takeaway
The vocoder family (NSF, SawSing, differentiable WORLD, PeriodNet, HiFTNet) uses sinusoids only as an f0-driven excitation that a network then filters; the output is not a partial list and is not editable at the partial level. The instrument-specific physics-informed models (DDSP-Piano; Simionato & Fasciani's sines/transients/noise piano) do expose explicit partials, but through a parametric inharmonicity law learned per instrument from a dataset. No work found outputs free partial tracks for arbitrary inharmonic sounds.

### Cited Findings

**Neural Source-Filter (Wang, Takaki, Yamagishi; IEEE/ACM TASLP; arXiv 1904.12088)** [OPENED abs]
- Source module produces a sine-based excitation; a non-autoregressive dilated-convolution filter module shapes it; trained by minimising spectral-amplitude distances via STFTs; at least 100× faster than WaveNet with the best model matching or exceeding its quality. — [arXiv 1904.12088](https://arxiv.org/abs/1904.12088)
- Review notes: source-signal choice "interacts with the speaker's gender"; sine-based sources may produce artefacts in creaky/breathy voice. — [Hayes et al. review](https://www.frontiersin.org/journals/signal-processing/articles/10.3389/frsip.2023.1284100/full)
- hn-NSF: sinusoidal source from F0 for voiced parts, Gaussian noise for unvoiced [SNIPPET, via HiFTNet paper]. — [arXiv 2309.09493](https://arxiv.org/html/2309.09493v1)
- ATS fit: **N/A** (trained speech vocoder; filter is a black-box CNN).

**SawSing (Wu, Hsiao, Yang, Friedman, Jackson, Bruzenak, Liu, Yang; ISMIR 2022; arXiv 2208.04756)** [OPENED abs]
- Harmonic part = sawtooth source through a linear time-variant FIR filter whose coefficients a network predicts from mel-spectrograms; enforces phase continuity; in a resource-limited setting ("only 3 training recordings and a 3-hour training time") it converges faster and outperforms GAN and diffusion vocoders. — [arXiv 2208.04756](https://arxiv.org/abs/2208.04756)
- Per the review, this line needed an explicit f0 regression loss because MRSTFT alone was insufficient for singing. — [Hayes et al. review](https://www.frontiersin.org/journals/signal-processing/articles/10.3389/frsip.2023.1284100/full)
- ATS fit: **N/A / IDEA-ONLY**. Notable only for demonstrating that strong DSP priors make training feasible from three recordings — still training, still harmonic voice.

**Differentiable WORLD Synthesizer-based Neural Vocoder (Nercessian; 154th AES Convention 2023; arXiv 2208.07282)** [OPENED abs]
- Differentiable WORLD synthesizer whose baseline has no trainable parameters; optional lightweight postnets; because pitch/timbre features can be estimated robustly from monophonic audio, parameter-loss terms stabilise training. A search summary notes an alias-free sum-of-sinusoids alternative to pulse-train excitation [SNIPPET]. No code link. — [arXiv 2208.07282](https://arxiv.org/abs/2208.07282)
- ATS fit: **IDEA-ONLY** (harmonic + spectral envelope + aperiodicity; less general than ATS).

**PeriodNet (Hono et al. 2021)** [SNIPPET]
- Uses explicit periodic (sine) and aperiodic (Gaussian noise) input signals. — [search summary citing Harmonic-Net paper](https://www.researchgate.net/publication/370663012_Harmonic-Net_Fundamental_Frequency_and_Speech_Rate_Controllable_Fast_Neural_Vocoder)
- ATS fit: **N/A**.

**HiFTNet (arXiv 2309.09493) and QHARMA-GAN (arXiv 2507.01611)** [SNIPPET]
- HiFTNet: iSTFTNet plus a harmonic-plus-noise source filter in the time-frequency domain. — [arXiv 2309.09493](https://arxiv.org/html/2309.09493v1)
- QHARMA-GAN: "Quasi-Harmonic Neural Vocoder based on Autoregressive Moving Average Model" (title only; not opened). — [arXiv 2507.01611](https://arxiv.org/pdf/2507.01611)

**DDSP-Piano (Renault, Mignot, Roebel; DAFx 2022 "Differentiable Piano Model for MIDI-to-Audio Performance Synthesis"; journal version JAES 71(9):552-565, 2023)** [SNIPPET]
- Polyphonic differentiable piano synthesizer built on DDSP additive, filtered-noise and reverb modules, conditioned on MIDI; the later v2 estimates inharmonicity and detuning by a signal-based extraction from isolated notes rather than by gradient. Code: github.com/lrenault/ddsp-piano. — [DAFx paper](https://dafx2020.mdw.ac.at/proceedings/papers/DAFx20in22_paper_48.pdf); [AES forum listing](https://secure.aes.org/forum/pubs/journal/?elib=22231); [GitHub](https://github.com/lrenault/ddsp-piano)
- The JAES journal version is dated 2023, not 2022 as in the brief. — [AES forum listing](https://secure.aes.org/forum/pubs/journal/?elib=22231)
- ATS fit: **TRAIN-REQUIRED, instrument-specific**. Notable signal: even this group moved inharmonicity estimation back to a classical signal-based extraction.

**Sine, Transient, Noise Neural Modeling of Piano Notes (Simionato, Fasciani; arXiv 2409.06513, v2 16 Jan 2025, preprint)** [OPENED HTML]
- Three sub-models: (1) differentiable quasi-harmonic sinusoidal model — learnable inharmonicity factor B (initialised from peak-estimated partial ratios, then learned with a cent-based loss on the first six partials), network-predicted partial amplitudes, physics-based damping parameters, detuning for beating/double decay, phantom partials computed from transverse ones; (2) CNN transient generator producing 1,300 DCT-domain samples; (3) noise model predicting filter magnitudes on white noise; plus a trichord coupling network. — [arXiv 2409.06513](https://arxiv.org/html/2409.06513v2)
- Data: BiVib, 168 note recordings (24 notes × 7 velocities, ~10 s, 24 kHz), C3-B4 only; targets for the three parts come from HPSS separation. — [arXiv 2409.06513](https://arxiv.org/html/2409.06513v2)
- Size/cost: quasi-harmonic 7,601 parameters (~18,272 FLOPs/sample); transient 5,589; noise 484 (~728 FLOPs/sample); 127.6k parameters at polyphony 16 vs 281.5k for Renault et al. — [arXiv 2409.06513](https://arxiv.org/html/2409.06513v2)
- Results/limits: partial placement accurate especially for the first 12 partials; energy/decay of the highest partials less accurate; MUSHRA (20 participants) shows the model is distinguishable from the real piano; attack carries most perceptual error; "Adding phase information caused gradient explosion, so it was not included"; each key modelled separately; results depend on HPSS quality. Code and models: github.com/RiccardoVib/STN_Neural (licence not stated). — [arXiv 2409.06513](https://arxiv.org/html/2409.06513v2)
- ATS fit: **TRAIN-REQUIRED; IDEA-ONLY for per-sound**. The transferable idea is a low-dimensional physical parameterisation of partials (f_k = k f0 √(1 + B k²), per-partial exponential damping, two-mode detuning) fitted to one note — i.e. constrain ATS partials of string-like sounds with a handful of parameters, which makes gradient or classical fitting well-posed.

### Inferences
- "Explicit sinusoidal structure" in neural vocoders means sinusoidal excitation, not sinusoidal output parameters. They are not candidates for the ATS analysis stage and cannot be morphed/hybridised partial-wise.
- Where explicit partials are exposed (piano models), the degrees of freedom are reduced to f0, B, decay laws and learned amplitude functions; generality to arbitrary inharmonic sounds (bells, gongs, textures) is given up. ATS's free partial matrix remains more general than any neural model found.
- The gradient-explosion-with-phase remark (Simionato & Fasciani) and the waveform-loss-on-harmonic-path design (Yu & Fazekas 2026) point in opposite directions; phase-aware losses appear to work only when the deterministic component is isolated and well initialised.

### Gaps
- DDSP-SVC: not searched/opened; UNVERIFIED.
- PeriodNet, hn-NSF, HiFTNet, QHARMA-GAN, DDSP-Piano are snippet-level only.
- GOLF (Yu & Fazekas, differentiable glottal-flow source-filter singing model) is mentioned as a baseline in arXiv 2610.03058 but was not opened.
- No neural model outputting free (non-parametric) partial tracks for inharmonic sounds was found.
- CPU inference cost for the vocoders was not collected (not relevant to the analysis stage).

---

## 6. Neural morphing / timbre interpolation vs explicit-partial morphing

### Takeaway
Diffusion-based morphing (MorphFader 2024, SoundMorpher 2024/ICLR 2025, Smorph ISMIR 2026) is training-free on top of large pretrained text-to-audio latent diffusion models and targets open-world sounds; none of the pages opened report a comparison against sinusoidal-model morphing, and none offers partial-level control, exact time-stretch/transposition, or lightweight CPU operation. Explicit-partial morphing keeps a clear niche: deterministic, editable, cheap, phase-coherent hybridisation of pitched/quasi-stationary sounds.

### Cited Findings
- **MorphFader (Kamath, Gupta, Nanayakkara; arXiv 2408.07260, Aug 2024; listed as ICASSP 2025 in a reference list [SNIPPET])**: intercepts and interpolates cross-attention components of a pretrained text-to-audio latent diffusion model to morph between sounds generated from two text prompts; no extra training; motivated by the observation that earlier conditionally trained morphing networks had to be trained on a small targeted range of sounds, limiting use on environmental sounds; evaluated with objective metrics and listening tests. [SNIPPET] — [arXiv 2408.07260](https://arxiv.org/html/2408.07260v1)
- **SoundMorpher (Niu, Zhang, Martin; arXiv 2410.02144, Oct 2024; ICLR 2025 per a search listing [SNIPPET])** [OPENED abs]: open-world morphing aiming at perceptually uniform trajectories; models the relation between morph factor and perceptual stimulus on log-Mel spectrograms, keeps the perceptual step constant, and uses binary search for the morph factor; proposes three objective metrics; code/demos at xinleiniu.github.io/SoundMorpher-demo. Built on pretrained AudioLDM2 [SNIPPET]. Compute requirements, baselines and limitations are not on the abstract page. — [arXiv 2410.02144](https://arxiv.org/abs/2410.02144)
- **Smorph: Playable Sound Morphing with Diffusion Models (Chu, Flores García, Imort, Nieto, Pardo, Rudess, Seetharaman, Salamon; ISMIR 2026; arXiv 2610.06478)** [OPENED abs]: "training-free guidance framework" keeping temporal structure fixed while changing timbral identity (e.g. brass → strings at fixed pitch); prompt-to-prompt, audio-to-prompt and audio-to-audio modes; smoother trajectories and better temporal/source preservation than (unnamed) baselines, but "more conservative" target transformations in some settings; musicians found trajectories expressive and playable in a small case study. No classical/sinusoidal baseline mentioned in the abstract. — [arXiv 2610.06478](https://arxiv.org/abs/2610.06478)
- Evaluation lineage: diffusion-morphing papers reuse the smoothness/linearity criteria of Caetano & Osaka (2012), "A Formal Evaluation Framework for Sound Morphing", and Caetano & Rodet (2013), "Musical Instrument Sound Morphing Guided by Perceptually Motivated Features" (the latter is sinusoidal/source-filter-model morphing). [SNIPPET] — [ResearchGate: evaluation framework](https://www.researchgate.net/publication/259234844_A_Formal_Evaluation_Framework_for_Sound_Morphing); [ResearchGate: perceptually motivated features](https://www.researchgate.net/publication/259234200_Musical_Instrument_Sound_Morphing_Guided_by_Perceptually_Motivated_Features)
- Other 2025-2026 titles surfaced but not opened: "Guitar Tone Morphing by Diffusion-based Model" (arXiv 2510.07908); "Sobolev Norms in Neural Embeddings Measure Audio Morphing Regularity" (arXiv 2610.08295). [SNIPPET] — [arXiv 2510.07908](https://arxiv.org/pdf/2510.07908); [arXiv 2610.08295](https://arxiv.org/pdf/2610.08295)
- DDSP timbre transfer is listed among DDSP's applications ("timbre transformation between different sources"); it requires a model trained on the target instrument and f0/loudness conditioning. — [arXiv 2001.04643](https://arxiv.org/abs/2001.04643)

### Inferences
- The two families solve different problems. Diffusion morphing: semantic, open-world, including noisy/environmental sounds where sinusoidal correspondence is ill-defined; non-deterministic, heavy (large latent diffusion model, GPU in practice), no guarantee of preserving the user's source material sample-accurately. Partial morphing: exact, parameter-level, real-time capable, composable with time-stretch/transposition, but limited to sounds with meaningful partial correspondence.
- SoundMorpher's central idea — perceptual uniformity of the morph trajectory by re-mapping the morph factor so each step has equal perceptual distance — is model-agnostic and could be applied to ATS morphing cheaply (measure log-Mel or SMR-weighted distance along the ATS morph path and warp the control curve). This is an inference; no paper applies it to sinusoidal models.
- Caetano-style perceptual-feature-guided morphing remains the relevant prior art for improving ATS morphs (interpolating spectral envelope/feature trajectories rather than raw partial values).

### Gaps
- No head-to-head evaluation of diffusion morphing versus sinusoidal/ATS-style morphing was found.
- Caetano's survey(s) on sound morphing were not opened; only the 2012/2013 titles are confirmed via search listings. UNVERIFIED beyond title.
- Compute requirements (model size, GPU/CPU time per morph) for MorphFader, SoundMorpher and Smorph not obtained.
- MorphFader's ICASSP 2025 and SoundMorpher's ICLR 2025 venues are from search snippets, not the arXiv pages.

---

## 7. 2024-2026 state of the art: what actually exists

### Takeaway
Explicit searches for 2025-2026 work found activity in (i) differentiable modal/physical parameter estimation (DAFx 2025 modal framework; the 1st DAFx Parameter Estimation Challenge with Aug 2026 preprints), (ii) loss-function analysis for sound matching, (iii) self-supervised/unsupervised f0 and instantaneous-phase tracking, and (iv) diffusion morphing — but no 2024-2026 paper on differentiable or neural partial tracking, or on gradient-based estimation of free time-varying inharmonic partials. The classical ATS-type front end has not been superseded; the practical openings are per-sound refinement with better-configured losses and small pretrained priors.

### Cited Findings
- DAFx 2025: "Fast Differentiable Modal Simulation of Non-linear Strings, Membranes, and Plates" (Diaz, Sandler) — JAX/GPU, physical-parameter inverse modelling, initialisation-sensitive. — [arXiv 2505.05940](https://arxiv.org/abs/2505.05940)
- DAFx 2025: DiffVox (differentiable vocal-effects parameter estimation) uses a damped-sinusoid surrogate with frequency-sampling for delay-time learning [SNIPPET] — evidence the Hayes surrogate is being reused for delays rather than for additive synthesis. — [DAFx25 paper 9](https://www.dafx.de/paper-archive/2025/DAFx25_paper_9.pdf)
- 1st DAFx Parameter Estimation Challenge (2026), Task B: dense modal estimation with fixed frequencies and gradient-refined decay/gain, CPU 6.51 s per response on M1 Pro (Lu, Reiss). — [arXiv 2608.00667](https://arxiv.org/html/2608.00667)
- Same challenge, Task A: plate-reverb physical parameters by CMA-ES + ternary search because gradient descent on the simulator diverged; uncompressed L1 STFT loss far better than log-compressed variants (Park, Yi, Kim, Kim). — [arXiv 2608.28818](https://arxiv.org/html/2608.28818)
- WASPAA 2025: Modulation Discovery with DDSP (Mitcheltree, Tan, Reiss) — interpretable modulation-curve extraction with constrained parameterisations; code and VST plugins released. — [arXiv 2510.06204](https://arxiv.org/abs/2510.06204)
- arXiv Aug 2026: loss-function evaluation for out-of-domain sound matching (Salimi et al.) — no single loss wins; JTFS best for smooth pitch trajectories, DTW-envelope for AM, SIMSE spectral for filter cutoffs; parameter-based ranking agrees with listening tests in 5 of 7 scenarios. — [arXiv 2608.27698](https://arxiv.org/abs/2608.27698)
- arXiv Oct 2026: unsupervised instantaneous phase/frequency tracking by inverse voice synthesis (Yu, Fazekas) — SRER 8.1 dB, F0 without external tracker. — [arXiv 2610.03058](https://arxiv.org/abs/2610.03058)
- ISMIR 2025: SWIPE kernels as front end; classical SWIPE alone outperforms state-of-the-art self-supervised neural pitch estimators per the authors. — [arXiv 2507.11233](https://arxiv.org/abs/2507.11233)
- 2025-2026 pitch estimators: FCPE (arXiv 2509.15140), SLASH (arXiv 2507.17208), Bitra & Beigi (ICPRAM 2026, arXiv 2601.11768). — [arXiv 2509.15140](https://arxiv.org/abs/2509.15140); [arXiv 2507.17208](https://arxiv.org/html/2507.17208v1); [arXiv 2601.11768](https://arxiv.org/abs/2601.11768)
- ISMIR 2026: Smorph (diffusion morphing). — [arXiv 2610.06478](https://arxiv.org/abs/2610.06478)
- Partial tracking: the latest DAFx-archive tracking paper surfaced is from 2018 (linear programming); searches for neural partial tracking 2022-2025 returned only classical literature. [SNIPPET] — [DAFx archive](https://dafx.de/paper-archive/details/7Nw5ACuZtSx_zWWdEXcagQ)
- Other 2026 titles surfaced but not opened: "Differentiable Articulatory Copy-Synthesis of Biphonic Singing" (arXiv 2606.04943); "Four Decades of Digital Waveguides" (arXiv 2604.12878); "Beyond Piano: Cross-Instrument MIDI Velocity Estimation via Differentiable SoundFont Proxies" (arXiv 2608.08985). [SNIPPET] — [arXiv 2606.04943](https://arxiv.org/pdf/2606.04943); [arXiv 2604.12878](https://arxiv.org/pdf/2604.12878); [arXiv 2608.08985](https://arxiv.org/pdf/2608.08985)

### Inferences — frank assessment against the three ATS questions

(a) Refine classical estimates per sound by gradient descent on a resynthesis loss?
- Feasible and supported by precedent only in the conservative form: keep ATS tracks as initialisation and identity; refine amplitudes (and noise-band gains) jointly; allow frequency moves only within the main lobe; prefer bounded multiplicative corrections; low-order/spline trajectories as regulariser. Evidence: Lu & Reiss (fixed-frequency refinement, CPU seconds), Schwär & Müller (convexity only within main-lobe overlap), Hayes et al. (collapse of multiple components onto one partial when unconstrained).
- Expected gain is incremental, not transformative: in the one quantified case the initialisation mattered roughly an order of magnitude more than the gradient refinement (1.97 → 0.74 → 0.69/0.67).
- Global, from-scratch gradient estimation of partials (replacing peak picking/tracking) is not supported by any source for real inharmonic sounds.

(b) Replace components?
- Pitch tracking: yes, optionally — PESTO / PENN / Basic Pitch are small and permissively or weakly-copyleft licensed; but classical SWIPE is a credible no-model alternative (ISMIR 2025).
- Peak/noise classification: no off-the-shelf pretrained model found; periodicity (PENN) or band aperiodicity (SLASH idea) are proxies. Jointly fitting sinusoid amplitudes and band-noise gains by resynthesis loss is the non-neural route.
- Tracking: no neural replacement found.
- Envelope/transients: neural transient generators exist (Shier et al.; Simionato & Fasciani) but require training data and showed artefacts; not per-sound.

(c) Better losses?
- Yes, this is the most actionable area: low-sidelobe (flat-top) windows, non-power-of-two/prime sizes, log(1+γx) or linear magnitude instead of log(x+ε), squared ℓ2; optionally a 1-D Wasserstein term across frequency for coarse alignment followed by MSS; a waveform/complex-domain term restricted to the deterministic sinusoidal path. All are training-free and cheap in C++.

### Gaps
- DAFx 2024/2025, ISMIR 2024/2025 and ICASSP 2024-2026 proceedings were queried through general web search, not exhaustively browsed; a paper with non-obvious title could have been missed.
- No ICASSP 2025/2026 paper specific to differentiable sinusoidal modelling or partial tracking was found; ICASSP 2026 proceedings were not directly inspected.
- The Aug-Oct 2026 arXiv items (2608.00667, 2608.27698, 2608.28818, 2610.03058, 2610.06478) are very recent preprints; peer-review status is as stated on their arXiv pages only.
- JAES and TASLP were not searched directly.
- Works named in the brief but not verified in this session (UNVERIFIED): SPICE, DDSP-SVC, HN-NSF primary paper, PeriodNet primary paper, Caetano's morphing surveys, joint time-frequency scattering loss papers (Muradeli 2022; Vahidi 2023 full text), DeepFreq primary text and successors, any "audio Gaussian splatting"/differentiable matching pursuit for editable mono audio.
