# Source-derived bass comparisons, Phase 2B

**Audition the adaptive rectifier first.** It preserved strong reinforcement on the isolated trombone and reduced the false difference tone in the unrelated-tone probe by 20.5 dB relative to the manual rectifier. Its largest liabilities are residual intermodulation and slow gain acquisition. The selective difference generator is more discriminating on sparse sources but failed the overlapping-series check. The octave generator answers a different musical question by adding lower copies of resolved frequencies. Production selection remains open pending listening.

## Listening batch

[Open the batch](Result/BWE_Phase2B_Bass). Start with the [raw trombone](Raw/lowbrass.wav). Compare the [manual mix](Result/BWE_Phase2B_Bass/lowbrass/manual-mix.wav), [adaptive mix](Result/BWE_Phase2B_Bass/lowbrass/adaptive-mix.wav), [difference mix](Result/BWE_Phase2B_Bass/lowbrass/difference-mix.wav) and [octave mix](Result/BWE_Phase2B_Bass/lowbrass/octave-mix.wav) at the same playback level. Switch to each matching solo to locate a wobble, missing attack or unwanted note. The four solos are 7.4, 4.3, 5.4 and 6.6 dB below dry RMS respectively on this clip.

Next try [highbrass](Result/BWE_Phase2B_Bass/highbrass) for the effect of limiting the donor and receiving registers. The optional `*-mix-plus6.wav` files raise just the generated part another 6 dB. Follow with [male voice](Result/BWE_Phase2B_Bass/voice_masc_1) and [female voice](Result/BWE_Phase2B_Bass/voice_fem_2) for vowel continuity and consonants. Finish with [piano](Result/BWE_Phase2B_Bass/piano) for competing pitches, [vintage](Result/BWE_Phase2B_Bass/vintage_3) for noise and [music_13](Result/BWE_Phase2B_Bass/music_13) for the kick changing the perceived bass line.

All seven excerpts use the full Raw file. Each mix adds its identically scaled solo to unity dry. Manual, adaptive and octave use 0 dB wet trim. Difference uses +6 dB on every recording. These are audition gains. The raw-only CLI path bypasses the plugin engine, and all files retain float headroom. The largest sample was 1.472. Use a common playback trim if needed. File lengths, channels, rates and float format were checked. Across the 28 primary mixes the largest sample error in `mix − solo − raw` was 5.96e−8. [Per-recording levels](Result/BWE_Phase2B_Bass/listening.json)

## What happened in Phase 2

The first exposed track on lowbrass occupied 550 of 657 evidence frames, used 52 IDs, and changed ID 70 times between adjacent occupied frames. There were 21 near-octave jumps (ratio 1.89–2.12). At 101, 237 and 245 ms it reported 173, 958 and 87 Hz. Short raw spectra in the opening note retain roughly 87 Hz spacing, with strong upper harmonics. Highbrass had 20 switches and zero near-octave jumps across 615 frames, though it initially reported a questionable 31 Hz. These are selection counts, not labelled note-error rates.

The greedy salience pass can spend the strongest peaks on an octave explanation, then fit remaining peaks as other tracks. The output gives an active low candidate priority over a releasing track. Crossing a qualification threshold can therefore swap the monitor to another series or even a lone overtone in one hop. The **pilot** receives these frequency and ID changes directly and restarts phase on ID changes.

The **partial monitor** adds two more sources of movement. Its set of harmonic orders changed on 81 adjacent same-ID frames on lowbrass and 89 on highbrass. It also crossfades oscillators whose phases have been projected forward from the analysis centre. Comparing successive predictions for the same ID and order at the next publication time gave median/90th-percentile discrepancies of 8.5°/31.5° on lowbrass and 11°/112° on highbrass (left channel, consecutive non-release frames). Partial turnover and phase disagreement can colour the monitor, especially on highbrass. The recorded pitch jumps on lowbrass already occur upstream. The listening description alone cannot assign a fraction of the bubbling to each mechanism. [Lowbrass trace](Result/BWE_Phase2_Pitch/lowbrass/evidence.ndjson) · [Highbrass trace](Result/BWE_Phase2_Pitch/highbrass/evidence.ndjson)

## Four independently audible paths

| Path | Generation and expected character | Principal limitation |
|---|---|---|
| **Manual control** | High-pass and low-pass the donor (155–920 Hz by default), apply full-wave rectification per channel, remove DC with a 32 Hz high-pass, then cascade two 220 Hz low-pass sections. Adjacent surviving harmonics generate their spacing with immediate waveform-derived articulation. | Overlapping instruments in the donor also generate their differences. A single sinusoid produces DC and even harmonics. The rectifier cannot divide its frequency by two. |
| **A · Adaptive rectifier** | Three overlapping donors at 115–535, 260–920 and 570–1630 Hz. Weight each rectified branch from continuous evidence that a pair fits adjacent low harmonic orders, with more weight when another peak agrees. Remove bias before moving gain, smooth gains over 12 ms, retain a 7% floor, and sum into the receiving filter. Audio follows each donor waveform directly. | The evidence controls a whole branch. A genuine pair can admit unrelated products in the same region. The floor preserves some unsupported output. Evidence can arrive late on attacks. |
| **B · Selective differences** | Form per-channel complex products of measured upper and conjugated lower peaks. Accept differences from 34–430 Hz fitting consecutive orders up to 8/9. A missing destination requires a third harmonic witness. Weight by tuning, donor amplitude and order. Anchor phase toward an observed destination when available. Pool nearby spacings with a level cap and crossfade consecutive observations. Several distinct spacings can sound together. | Chance alignments, shared partials and merged peaks can defeat ownership. Pair products can cancel. A strong pair at orders 1/2 can reinforce an overtone of the actual bass. Peak continuity and frame blending supply limited persistence. There is no separate pair-track decoder. |
| **C · Polyphonic octave** | Shift each resolved donor peak at 54–650 Hz to half its measured frequency. Taper below 82 Hz and above 330 Hz at the input. Accumulate half of the **unwrapped** donor phase advance and preserve the donor's inter-channel phase difference. Crossfade partial amplitude and phase at frame centres. This gives at most 27–325 Hz of intended octave output. | A single donor can legitimately introduce a new note. Upper voices, kick resonances and odd harmonics can all yield unwanted octave material. Lost or merged peaks can restart phase, beat or smear an attack. Bass reinforcement at an already occupied destination may add or cancel with dry. |

A, B and C use a bounded, stereo-power peak analysis of a half-band-decimated dry signal. At 48 kHz it uses one packed 512-point Hann transform at 6 kHz, an 85.3 ms window, a 5.33 ms hop and up to 24 peaks. B and C synthesize short overlapping sinusoidal segments at the reduced rate and interpolate back to the input rate. They consume measured complex partials directly and never select a musical note. Candidate work and sample storage are bounded. The prototypes and their runner live entirely in DSPTests.

C borrows the idea of moving salient spectral components while preserving phase continuity. Its sparse oscillator synthesis avoids a full inverse transform and discards unresolved texture. A constant-Q shifter offers variable frequency resolution, while a full polyphonic shifter would process a broader signal and bring additional buffering. The guitar octave-doubling work motivated the comparison. Downward division requires continuity across the two possible half-phase branches, tested here with direct frequency halving. No external pitch-shifting library was added. [Laroche and Dolson](https://www.ee.columbia.edu/~dpwe/papers/LaroD99-pvoc.pdf) · [Schörkhuber et al.](https://aes.org/publications/elibrary/elibrary-page/?id=16871) · [Thuillier](https://aaltodoc.aalto.fi/bitstreams/ff9e52cf-fd79-45eb-b695-93038244ec0e/download) · [Signalsmith Stretch](https://github.com/Signalsmith-Audio/signalsmith-stretch)

## Controlled results

Native gain, 48 kHz. Values below are coherent sinusoidal peak amplitudes in dBFS. On modulated or unresolved material a line measurement can miss nearby sidebands. [Probe output](Result/BWE_Phase2B_Bass/probes.json)

| Probe | Manual | A | B | C |
|---|---:|---:|---:|---:|
| Missing 100 Hz, donors 200/300/400 Hz. Output at 100 Hz | −23.5 | −21.6 | −23.7 | −20.9 |
| Unrelated 232/319 Hz. Unwanted output at 87 Hz | −22.7 | −43.2 | Silent in steady interval | −138 |
| Overlapping missing 94/133 Hz series. Output at 94 / 133 / unintended 117 Hz | −26.6 / −30.5 / −34.7 | −32.9 / −36.7 / −41.0 | −43.2 / −41.6 / −41.0 | −21.2 / −48.9 / −46.4 |
| Vibrato with a 96→132 Hz transition. Strongest local bass line before / after, Hz | 94 / 131 | 94 / 131 | 94 / 131 | 47 / 66 |

C produced the expected 116 and 159.5 Hz on the unrelated tones, and a strong 150 Hz on the missing-100 probe. Both are consequences of shifting individual partials. B's 512-sample window improved its intended overlap lines from −65.9/−73.3 dBFS with 256 samples, yet the unintended 117 Hz line remained comparable. That is a specific failure of this candidate. With a weak 100 Hz fundamental and varying second-harmonic amplitude, all four retained a 100 Hz line. The kick perturbation in the first 120 ms was largest relative to steady output for C, and smallest for B. In the 200–450 ms interval after the kick, the residual against the same kick-free note was at least 86 dB below the baseline for all four.

In the first sustained lowbrass passage (0.12–0.62 s), the strongest sub-460 Hz line in the manual and A solos was near 88 Hz. B placed 176 Hz slightly above 88 Hz. C placed 218 Hz above 86 Hz, consistent with shifting a strong 436 Hz partial. The solo/mix pairs let the listener decide whether these different emphases supply body, apparent doubling or distracting motion. A is the leading reconstruction candidate for listening. C merits separate consideration if the extra octave itself is desirable. B's selective evidence might eventually inform A, subject to the overlapping-note failure and the cost of longer observation.

## Timing and cost

| At 48 kHz stereo | Manual | A | B | C |
|---|---:|---:|---:|---:|
| Transport delay | 0 | 0 | 49.0 ms | 49.0 ms |
| Causal response on missing-fundamental onset, approximate | first 5 ms | 75 ms | 69 ms | 34 ms |
| Incremental desktop block-processing ms per second of audio | 0.68 | 3.06 | 2.74 | 2.03 |

The onset estimate uses the first 5 ms RMS block above one quarter of steady RMS and includes causal transport. A can pass a little energy before its gain settles. For B/C the CLI flushes and trims the exact 2,353-sample delay at 48 kHz, including the analysis centre, hop interpolation and FIR/upsampling delay. The dry mix is delayed by the same amount before trimming. A centred window can spread an attack earlier on the compensated file, particularly for C. Rectifier filters retain their ordinary frequency-dependent phase delay.

Block times are median of three runs over 28 s of stereo music on the local Windows Release CLI, subtracting the 0.17 ms/s dry-loop baseline. File I/O and process startup are excluded from these figures. The JSON also records end-to-end wall time. The 49 ms lookahead would be consequential in a live plugin. Mobile callback peaks, thermals and six-instance Apple Silicon performance remain unmeasured.

## Reproduction from the repository root

```powershell
cmake --build --preset windows-release --target LoudnessControlCLI
$cli = ".\build\cmake\windows\DSPTests\Release\LoudnessControlCLI.exe"
& $cli bass --help
& $cli bass --mode manual --input DSPTests/Raw/lowbrass.wav --output DSPTests/Result/ManualSolo.wav --donor-low 155 --donor-high 920 --receive-high 220
& $cli bass --mode adaptive --input DSPTests/Raw/lowbrass.wav --output DSPTests/Result/AdaptiveMix.wav --gain-db 0 --mix true
& $cli bass --mode difference --input DSPTests/Raw/lowbrass.wav --output DSPTests/Result/DifferenceMix.wav --gain-db 6 --mix true
& $cli bass --mode octave --input DSPTests/Raw/lowbrass.wav --output DSPTests/Result/OctaveMix.wav --gain-db 0 --mix true
.\DSPTests\.venv\Scripts\python.exe DSPTests/compare_bass.py
```

Omit `--mix true` for a solo. Use `--timing true` on any mode for block-processing time. The batch runner accepts `--only batch`, `--only probes`, `--output PATH` and `--cli PATH`. The subjective checkpoint is whether the bass follows the note and its articulation in the dry mix, particularly through overlap and kick interference.
