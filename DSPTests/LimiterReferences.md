# Limiter response and listening comparisons

Speed **0%** follows the short recovery heard in the supplied IRC 2 **2.0** examples. Speed **100%** gives repeated peaks and sustained overload a longer recovery, following the **7.0** examples. The production limiter uses a single broadband gain per stereo-linked signal, with the existing Stereo Independence control available.

## What the exports show

All 37 reference sets contain three outputs and three deltas at 48 kHz. `ambience` pairs with `ambience_1`; highbrass and lowbrass have no limiting references. Subtracting each delta from its output recovered the Raw timing and a static export gain. The seven mono sources appear in stereo at approximately −3.01 to −3.03 dB per channel. Stereo trims range from approximately −0.02 to 0 dB. The largest remaining subtraction residual was −41 dB relative to source RMS. The comparisons use scaled Raw as the input and the processed export as the gain reference.

On music_1 at −5 dB, gain reduction exceeded 1 dB in about 1.6% of active 0.5 ms windows at speed 2 and 8.6% at speed 7. At the same threshold, five isolated events across the development material had median residual attenuation of about 0.02 dB one millisecond after the last crossing at speed 2, versus 0.82 dB at speed 7. After eight longer peak clusters, the corresponding median attenuation 16 ms later was 0.04 and 1.01 dB. This supports separate treatment of brief crests and accumulated overload. The reference also tolerates some intersample peaks. For example, music_1 at −5 dB and speed 7 measured −3.81 dBFS after 4× interpolation.

## Production change

The old limiter combined a release of up to 240 ms with a blend toward direct sample clipping in the top fifth of the Speed range. The new detector divides each existing peak-analysis tile into eight groups (0.33 ms per group at 48 kHz). Adjacent gain anchors see the intervening group's maximum required reduction. Linear interpolation between those anchors lets the limiter approach a crest smoothly. A short envelope catches individual excursions. A slower envelope accumulates when overload persists, so gain can remain down between successive peaks. Independent left, right and linked peak histories support the existing stereo control.

| Tuning time | 0% Speed | 100% Speed |
|---|---:|---:|
| Crest recovery | 0.45 ms | 3.5 ms |
| Sustained-envelope attack | 8 ms | 5 ms |
| Sustained-envelope release | 24 ms | 55 ms |
| Residual true-peak guard release | 2 ms | 32 ms |

These are envelope time constants. Actual release depends on event history and intersample peaks. At 100% Speed, the short detector leaves a quarter of the requested reduction to the broader preview ramp. The existing dual-kernel, eight-phase guard checks the shaped waveform and keeps its 0.5 dB reserve. One existing preview tile supplies the short detector's lookahead, keeping limiter transport latency at 768 samples at 48 kHz. All detector storage is allocated in prepare. [Limiter tuning](../Source/DSP/DspTuning.h)

## Validation

Values below are median per-recording gain-envelope RMS errors in dB. Each gain estimate projects the processed audio onto the aligned dry channels over 1 ms. The score covers 8 ms before through 120 ms after dry threshold crossings, excluding windows with peaks below −65 dBFS. This keeps long untouched passages from dominating the comparison. Recordings without crossings are omitted for that setting.

| Threshold and reference Speed | Development, before → revised | Held out, before → revised |
|---|---:|---:|
| −5 dB, 2.0 | 2.68 → 0.51 | 1.79 → 0.18 |
| −5 dB, 7.0 | 0.78 → 0.48 | 0.57 → 0.32 |
| −8 dB, 2.0 | 2.94 → 0.59 | 2.50 → 0.27 |

The held-out set comprised music_10, vintage_8, copyright_music_2 and voice_fem_2. Individual exceptions remain. On copyright_music_2 at −5 dB, speed 7, the error increased from 0.16 to 0.32 dB. All 30 revised renders stayed at least 0.45 dB under the nominal ceiling on the independent 4× check. Probes at 44.1, 48 and 96 kHz checked sample alignment, 8× reconstructed peaks and identical output for 37- and 1024-sample callbacks. The quiet channel remained sample-identical at full stereo independence. The linked antiphase test nulled exactly, as did the disabled path against dry. Delta matched output minus dry within 3 × 10⁻⁸ after the monitoring fade.

Median Windows render times on repeated stereo excerpts, in milliseconds per second of audio, include process startup and WAV I/O. The prior CLI used for timing reproduced the saved baseline music_13 samples exactly at both endpoints.

| Recording at −5 dB | 0% before → revised | 100% before → revised |
|---|---:|---:|
| music_1 | 12.9 → 13.3 | 13.3 → 12.8 |
| music_13 | 39.9 → 38.7 | 41.9 → 39.2 |

## Listening order

1. Compare the opening peaks on [music_1 at 0%](Result/LimiterReference/music_1_5clip2speed.wav) and [100%](Result/LimiterReference/music_1_5clip7speed.wav) with the [2.0 reference](Reference/Limiting/music_1_5clip2speed.wav) and [7.0 reference](Reference/Limiting/music_1_5clip7speed.wav). Listen to how quickly the sound behind the hit returns.
2. Try the [piano at −8 dB](Result/LimiterReference/piano_8clip2speed.wav) around 1.02 s for the isolated attack, then [music_13 at −8 dB](Result/LimiterReference/music_13_8clip2speed.wav) for bass modulation during dense, repeated peaks.
3. Compare [copyright_music_2 at 100%](Result/LimiterReference/copyright_music_2_5clip7speed.wav) with its [reference](Reference/Limiting/copyright_music_2_5clip7speed.wav) as a check on excessive gain reduction.

The [revised batch](Result/LimiterReference) and [previous production batch](Result/LimiterReferenceBefore) use the reference filenames and matching input trim. Each contains 30 float WAVs and a `metrics.json`. To rerender the revised set from the repository root:

```powershell
cmake --build --preset windows-release --target LoudnessControlCLI
DSPTests/.venv/Scripts/python.exe DSPTests/compare_limiting.py
```
