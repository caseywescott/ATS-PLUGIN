# Real-recording bench (2026-12-01)

56 recordings from `test_audio/`, mixed to mono 44.1 kHz float with
`afconvert -f WAVE -d LEF32@44100 -c 1`, capped at 10 s. Bench: `tests/real_audio_bench.cpp`
(built in `build-core-arm64`, not run by ctest). There is no ground truth, so all measures are reference-free:
spectral loss of the full resynthesis, band Itakura-Saito, sounding partials, partial energy share,
residual tonality/whiteness, and level invariance (partial share at -20 dB minus at 0 dB).

- `real_audio_20hz.csv`: plugin defaults (lowest 20 Hz, 4 cycles, hop 0.25).
- `real_audio_70hz.csv`: lowest 70 Hz.
- `compare-70hz/`: per file, the original plus full and residual renders of `default` and `lr+rfloor`
  (likelihood track test + residual floor).

Reproduce:
    build-core-arm64/tests/real_audio_bench --level [--lowest 70] [--render DIR] --csv OUT.csv mono/*.wav 2>/dev/null

## DDM A/B (2026-12-02)

`compare-ddm/`: plugin default settings (lowest 20 Hz), full render with
`ddmCenterPeaks` off ("1 ddm off") and on ("2 ddm on", the new default), plus
the original. `real_audio_ddm_20hz.csv` has the measures. Ranked by magnitude
spectrogram difference between the pair (2048-point Hann, dB relative to the
off render): median -9.8 dB; 33 of 54 pairs above -20 dB, 15 below -30 dB
(effectively identical: vibraphone, plucked violin, bass arco low, tom; the
two kicks and the rim are bit-identical). Largest differences: krakab fill,
cabasa, cymbal ping, violin shriek, gayageum vibrato C5, shaker, cello hit,
string phrase, flute stutter, cello glissando (-3.8 to -5.7 dB).
Reproduce: `real_audio_bench --configs no-ddm,default --render-pair no-ddm default --render DIR ...`
