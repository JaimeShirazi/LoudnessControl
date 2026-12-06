# Plasma Brass – High on highbrass

The five-second Raw recording and current Plasma reference are 48 kHz, dual mono, with 240,000 frames and zero measured sample lag. Settings supplied by the user were Flux Saturate 5/10, attack 30 ms, release 250 ms, Overdrive 2.0 and an action region of 100 Hz–19.9 kHz. Raw, output and supplied delta file SHA-256 prefixes are `0386e825258b2461`, `3295bc4044600cde` and `71578d154e59b842`. The previous iteration's highbrass passage measurements belong to an older reference.

## What changes

Raw plus the supplied delta matches the output to −84.8 dBFS RMS, about 50 dB below the delta. Measurements below use the exact output-minus-Raw difference in floating point, with 40 ms Hann frames and 10 ms hops. The whole-clip RMS rises 0.57 dB.

| Frequency range | Output change vs Raw | Share of total difference energy |
|---|---:|---:|
| Below 400 Hz | +3.13 dB | 21.45% |
| 400 Hz–1 kHz | +1.78 dB | 66.32% |
| 1–2 kHz | ≈0.00 dB | 0.01% |
| 2–3.5 kHz | +0.15 dB | 2.33% |
| 3.5–6 kHz | +2.32 dB | 8.37% |
| 6–10 kHz | +5.18 dB | 1.46% |
| 10–16 kHz | +4.71 dB | 0.05% |

The largest absolute contribution is to the horn's body. A substantial relative lift in the faint upper bands takes little energy. Two complementary auditions add either the upper or the lower part of the **actual reference difference** to unity dry. They use a smooth offline zero-phase split at 2.5 kHz with no level normalisation. The two contributions recombine to the reference within float rounding. [Raw](Raw/highbrass.wav) · [Dry plus upper change](Result/PlasmaBrassProfile/dry-plus-upper.wav) · [Dry plus lower change](Result/PlasmaBrassProfile/dry-plus-lower.wav) · [Full Plasma](Reference/BandwidthExtension/highbrass.wav)

At **0.55 s**, the fundamental near 528 Hz gains 4.1 dB. Harmonics 2–5, including the two strongest, move by less than 0.1 dB. Consecutive harmonics 7–12 gain 0.8, 1.9, 2.8, 3.8, 4.7 and 5.2 dB. Across 3.5–9 kHz the harmonic-line slope still falls steeply, from −29.9 dB/octave in Raw to −26.0 in Plasma. This renders the existing overtone contour brighter while preserving much of the level contrast between the core and the edge.

On the **sustained note near 350 Hz**, harmonic 8 gains 1.1 dB at 2.95 s and 3.8 dB at 4.14 s as its dry level falls by about 15 dB. Harmonic 10 goes from +3.3 to +7.2 dB. At 2.95 s, 99.4% of the 3.5–9 kHz difference energy falls near the original harmonic grid, compared with 99.5% for Raw. This supports a smoothly changing upper contour. A tone generated right on an existing partial also lands on that grid, so the measurement cannot identify its origin.

On the **short articulation around 0.20 s**, the absolute 3.5–6 kHz contribution falls from −40.5 dBFS at 0.20 s to −75.9 dBFS at 0.24 s. A lingering spectral gain can follow a fast source decay. The recorded 30/250 ms settings describe adaptation and do not establish the duration of a generated audio envelope. The render cannot independently identify the detector constants or the overdrive transfer curve.

## Why the earlier candidates can sound different at similar brightness

Fit one complex gain per frequency bin from neighbouring Raw and difference frames 41–110 ms away, then predict the difference in the excluded centre frame. This tests whether nearby source magnitudes **and phases** account for the change. Only frames above −45 dBFS broadband enter the score. Errors are summed in power over 6–10 kHz and expressed relative to each candidate's own difference energy. The fit is an offline diagnostic with access to both recordings.

| Highbrass render at native gain | 6–10 kHz mix lift | Prediction error relative to difference |
|---|---:|---:|
| Plasma Brass – High | +5.2 dB | −17.1 dB |
| First Saturation | +6.4 dB | −3.0 dB |
| First Detail | +5.1 dB | −1.2 dB |
| Contour | +8.9 dB | −4.6 dB |
| Grain | +8.9 dB | +4.1 dB |

Most of Plasma's upper difference is locally predictable from the horn itself. The same test on a single fixed response trained on the opening phrase leaves more error at 3.5–6 kHz on the final note (−3.7 dB). Adaptation matters there. These comparisons cannot uniquely separate EQ, correlated distortion and phase shifts, or establish intermodulation behaviour on chords. The public manual describes level-dependent spectral boosts feeding a saturation stage. It does not give the Brass – High target curve. [Plasma manual, overview and main controls](https://docs.native-instruments.com/pdf-guides/plasma/Plasma_Manual.pdf)

## Design decision to take forward

Use source-following upper-band reinforcement as the first listening control. Let a broad, smoothly varying gain lift surviving upper partials a little more when they weaken and back off when the horn blares. Keep dry articulation intact. The almost untouched 1–2 kHz region is a finding for this performance. Hard-coding a notch there would overfit. Evaluate any actual harmonic generation as a separate, mild addition for recordings whose upper partials have disappeared. Keep the reference's substantial body contribution separately auditionable when choosing the treble behaviour.

For piano, strings and voice, retain the Raw, processed and delta at the same input trim and document each setting. Compare attacks, sustains and decays across the profiles before choosing shared rules. One optional high-value control is a second pass of the **same highbrass and settings with Overdrive at minimum**. That isolates the incremental effect of raising Overdrive to 2.0 at this input level. A short low-passed brass excerpt will later distinguish restoration of missing content from brightening existing material. This approach needs neither instrument recognition nor four separate saturators.
