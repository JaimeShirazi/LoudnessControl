# Generic treble prototype

**Lift** raises surviving upper detail. **Extend** uses exactly the same lift and can also generate harmonics when the top has fallen away. Both run on incoming samples in the standalone CLI. Start with [the quick listening guide](Result/BWE_TrebleProfilePrototype/README.md). The original plugin and the earlier experiments remain available for comparison.

## Signal path

Lift uses a short symmetric FIR to take a phase-aligned copy of roughly 5–15 kHz. It adds up to 3.46 dB in the passband at native gain. A stereo-linked control compares that upper energy with the upper mids over two timescales. It reduces the send on a fast rise or an already bright source and restores it over about 30 ms. This keeps the 1–3.5 kHz region where brass and strings disagreed close to unity.

Extend checks for a sustained upper-band deficit. Four narrow complex donor filters centred at 1.88, 2.35, 2.94 and 3.675 kHz supply a polarity-preserving third harmonic, typically around 5.6–11 kHz. Each lane checks for a stable phase advance. Several partials inside a vowel can defeat that check, so recurring pulses in the upper-mid envelope can also admit a smaller contribution. The pulse detector tests a bounded range of lags and checks for a trough between repetitions. It controls amplitude only. The generated waveform always comes from the donor.

Both modes use fixed storage, stereo-linked gains and the same dry alignment. At 48 kHz the FIR delay is **32 samples (0.67 ms)**. The CLI compensates it in both wet solos and mixes. The gain controls take additional time to recognise a stable donor. At low sample rates the code omits donor bands whose third harmonic would approach Nyquist. Below 12 kHz it bypasses the effect. [Implementation](ProfileTreble.h)

## Measurements for listening

The severe-cutoff examples roll off the input at 3.1 kHz. The right column measures only what Extend adds beyond Lift. Whole-clip 6–10 kHz RMS is in dBFS. The original level gives a scale for the result, without prescribing how loud the reconstruction should be.

| Source | Original | Filtered input | Harmonic contribution |
|---|---:|---:|---:|
| High brass | −53.8 | −152.4 | −55.5 |
| Low brass | −75.0 | −157.7 | −77.5 |
| Strings (music_7) | −61.4 | −156.1 | −73.6 |
| Male voice | −50.1 | −156.8 | −74.8 |

The conservative donor check leaves strings and voice weaker than brass. It cannot reconstruct the original noise waveform of a missing consonant. Closely spaced partials can still produce new combination tones or an audible pitched edge. Conversely, a steep natural rolloff can resemble lost bandwidth. Compare the untreated lowbrass and vintage recordings for that failure mode.

On the fourteen original recordings, the largest absolute whole-clip change at 1–3.5 kHz was under 0.01 dB at native wet gain. On the original piano at 3.31 s, Extend raised 6–10 kHz by 1.43 dB. The original male voice gained 0.55 dB at 0.70 s and 0.21 dB at 3.35 s. The brass–strings overlap gained 2.57 dB across that band overall, almost entirely from Lift. Those figures measure exposure to processing. Listen for hammer sharpness, brass buzz and raised surface noise.

Silence stayed silent. Block sizes of 79 and 2048 gave sample-identical output on the stereo polarity check at 44.1, 48 and 96 kHz. A 2350 Hz donor produced a 7050 Hz line at about −34 dBFS at all three rates. The two-tone check still produced 6470 and 7240 Hz intermodulation lines around −61 and −59 dBFS. All 174 listening files passed checks for source length, rate, channel count, finite samples and float32 format. The highest sample magnitude was 1.017.

Median incremental processing time over the dry CLI path was **1.91 ms per stereo audio second for Lift** and **4.32 ms for Extend** on this Windows renderer. These averages exclude WAV I/O. Apple Silicon performance and perceptual acceptance remain unverified. [Full metrics](Result/BWE_TrebleProfilePrototype/metrics.json)

```powershell
cmake --build --preset windows-release --target LoudnessControlCLI
.\DSPTests\.venv\Scripts\python.exe DSPTests/compare_bandwidth.py treble-profile
$cli = ".\build\cmake\windows\DSPTests\Release\LoudnessControlCLI.exe"
& $cli bass --mode treble-lift --input DSPTests/Raw/highbrass.wav --output DSPTests/Result/LiftExample.wav --mix true
& $cli bass --mode treble-extend --input DSPTests/Raw/highbrass.wav --output DSPTests/Result/ExtendExample.wav --mix true
```
