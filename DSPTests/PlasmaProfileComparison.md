# What the Plasma instrument profiles have in common

The strongest common feature is a lift to surviving upper detail. The most consequential disagreement is whether to excite the already audible 1–3.5 kHz region. For a general-purpose BWE default, start with modest reinforcement of existing overtones and treat generation into a genuinely missing upper band as a separate decision.

## Measured output change

Values are whole-clip output-to-Raw band energy ratios in dB, computed with 40 ms Hann windows and 10 ms hops, summing both channels' power. The last column is the share of actual difference energy below 1 kHz. The distinction matters on dark sources, where a large treble lift can be a tiny part of the audible change.

| Source and Overdrive | 1–2 kHz | 2–3.5 kHz | 3.5–6 kHz | 6–10 kHz | 10–16 kHz | Difference below 1 kHz |
|---|---:|---:|---:|---:|---:|---:|
| High brass, 0 | 0.0 | +0.1 | +1.5 | +3.5 | +2.8 | 86% |
| High brass, 2 | 0.0 | +0.1 | +2.3 | +5.2 | +4.7 | 88% |
| Low brass, 2 | +0.1 | +2.1 | +5.4 | +6.4 | +5.3 | 98% |
| Strings, 0 | +4.3 | +5.0 | +5.1 | +4.6 | +3.2 | 24% |
| Acoustic piano, 2 | +0.7 | +7.6 | +8.3 | +6.6 | +4.1 | 87% |
| Balanced vocals, 2 | +2.6 | +4.3 | +4.5 | +2.4 | +0.6 | 35% |

All six supplied deltas were checked against output minus Raw in float. All aligned at zero lag. The music_7 exports end two samples before Raw and match exactly over the common length. The largest delta discrepancy was −84.8 dBFS RMS on highbrass at drive 2. The other five agreed to −194 dBFS RMS or better. Only the highbrass pair isolates the drive setting. The other rows each change both programme and profile.

## What can be separated

- **Drive versus amount.** Adding 1.522 times the zero-drive highbrass difference to unity dry matches the drive-2 difference RMS. It accounts for about 96% of the energy of the *increment from 0 to 2*. Fitting the scale on one half and testing the other gives a similar result. About 89% of that increment's energy lies below 1 kHz. Above 10 kHz, scaling alone explains little of the increment. Drive has a distinct effect there, but the whole-brass comparison strongly favours testing strength before adding a more aggressive nonlinearity. Zero Overdrive still includes Plasma's processing. [Wet-level-matched zero drive](Result/PlasmaProfileComparison/highbrass-zero-drive-matched-wet.wav) · [Actual drive 2](Reference/BandwidthExtension/highbrass.wav)
- **Strings versus brass.** About 73% of the strings difference lies in 1–3.5 kHz at zero drive. In this region a local complex filter, fitted from neighbouring frames 41–110 ms away, predicts the excluded centre frame's difference with error about 19 dB below the difference energy. Existing string texture can carry a substantial presence lift. The reported objectionable drive-2 strings render was not supplied, so its distortion mechanism remains unresolved. Low brass also takes more relative treble lift than high brass, while nearly all of its difference energy is in the body.
- **Hammer versus decay.** The strongest piano difference above 3.5 kHz is around 3.31 s. The 3.5–6 kHz lift reaches 10.9 dB there. Held-frame prediction error in that band is only 0.5 dB below difference energy across attack frames, versus 6.0 dB below on sustains. Rapidly changing gain or phase can also cause this mismatch. The output peaks at 0.529 full scale, so the written WAV has ample headroom. The origin of the clipping-like sound is still open. Compare the complementary splits at unity dry around 3.31 s and at the specific attacks that bothered you. [Dry plus lower change](Result/PlasmaProfileComparison/piano-dry-plus-lower-change.wav) · [Dry plus upper change](Result/PlasmaProfileComparison/piano-dry-plus-upper-change.wav) · [Full piano reference](Reference/BandwidthExtension/piano.wav)
- **Voicing versus consonants.** In active voice frames within 22 dB of the loudest frame, strong periodicity gave a median +5.5 dB at 6–10 kHz. Weak periodicity gave +1.1 dB. The groups used normalised dry-waveform autocorrelation across lags corresponding to 75–350 Hz, above 0.8 or below 0.3. Compare the strongly periodic passage around 0.70 s with the aperiodic one around 3.35 s. This is evidence for different treatment of these sounds without needing a voice classifier.

## What happens when sounds overlap

An offline overlap comparison paired two-second excerpts of highbrass (from 0.25 s) and music_7 (from 5.4 s), equalised in dry RMS for this calculation only. It compared the individual reference changes where both dry spectra occupied the same time-frequency cell within 6 dB and both were within 65 dB of their own peak power. Weighting by the weaker source's power, the **mean absolute disagreement was 5.0 dB at 2–3.5 kHz and 1.3 dB at 6–10 kHz**. Two brass excerpts had only 0.1 dB disagreement at 1–2 kHz. This measures conflicting requests from the isolated references. A Plasma render of a mixed bus would be a different experiment.

A common treble treatment is plausible. In shared high-mid bands, choosing the wrong source to favour can make a string line more present at the cost of making a horn abrasive. An instrument classifier would still have to resolve that conflict when both are playing. For this feature, leaving an ambiguous band alone is a useful outcome.

## Smallest worthwhile next comparison

1. Audition one **dry-phase, source-following control** with a broad, modest lift to surviving upper partials. Let bright passages and noisy consonants receive less. Keep 1–3.5 kHz close to unity by default. Preserve the current upper-band envelope through fast hammer attacks. The profile measurements illustrate behaviour rather than target gains for all material.
2. Compare that control against the same processing plus **one mild, band-limited harmonic contribution** on deliberately bandwidth-limited brass, voice and strings. Feed it stable upper-mid material only when there is a credible donor and the top has fallen away. Limit excitation during sharp attacks or crowded donor passages. No source separation is required. Smooth level changes can support existing detail, while reconstruction above a hard cutoff requires genuine new frequencies.
3. Accept the extra branch only if, at comparable wet treble energy, it audibly improves the deficient recordings and passes the original piano attacks, strings, brass, sibilants and one mixed passage without adding a recurring artefact. Use the unprocessed signal as a valid preference. A benefit smaller than an obvious new defect is a failed comparison.

Listening files use the original sample rate, length and channel count with 32-bit float headroom. The piano splits use a complementary offline zero-phase split at 2.5 kHz and recombine with one dry copy to within float rounding. These auditions use reference differences and do not implement a new saturator.
