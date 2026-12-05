# Phase 2C adaptive harmonic reconstruction

Start with the same-gain **adaptive**, **revised**, and **transient-aware** mixes in the [listening batch](Result/BWE_Phase2C_Bass). All three use unity dry and 0 dB trim on the generated signal. Each has a matching solo. The runner confirmed that all seven original adaptive solos match Phase 2B sample for sample. The largest `mix − solo − dry` error was 5.96e−8. Files are 32-bit float with the original lengths and channel counts. The largest primary mix peak was about 1.06, so use a common playback trim if needed. The runner passes Raw audio directly to the candidates.

## Listening order

1. Compare [lowbrass](Result/BWE_Phase2C_Bass/lowbrass) first for sustained body and attack. The revised transient-aware solo was 4.2 dB below dry RMS, within 0.1 dB of the original. Then compare [highbrass](Result/BWE_Phase2C_Bass/highbrass) at **0.53–0.67 s**. The manual control is included. Use the matched `*-mix-plus6.wav` variants to hear all four highbrass mixes with 6 dB more wet gain.
2. Listen to [piano](Result/BWE_Phase2C_Bass/piano) at **0.35–0.628 s**. Compare the combined suppression with the **pre** and **post** variants to hear which treatment affects buzz, note identity and attack. The 30–75 Hz wet energy fell 2.3 dB against baseline and the 85–275 Hz region stayed within 0.2 dB. Incorrect in-band products can still be audible.
3. In [vintage_3](Result/BWE_Phase2C_Bass/vintage_3), compare the opening chord before moving on to later chords and the bassoon. Opening 40–180 Hz energy stayed within 0.4 dB of baseline. The following 0.4–1.3 s section had 3.3 dB less support in that band. The bassoon’s recovered fundamental still needs listening confirmation.
4. Compare [female voice](Result/BWE_Phase2C_Bass/voice_fem_2) for breath and articulation and [male voice](Result/BWE_Phase2C_Bass/voice_masc_1) for continuity. Female voice’s opening 35–235 Hz fell by 3.3 dB in the transient-aware output. The male voice solo gained about 1.5 dB overall.
5. End with [music_13](Result/BWE_Phase2C_Bass/music_13). Use the pre/post variants, solos and estimated percussive monitor to check kick spill and wind. Overall wet level fell only 0.3 dB relative to the original. The desired outcome here is less interference and a believable envelope.

Each folder has a confidence-weighted tonal donor monitor, an **estimated percussive monitor** and `evidence.csv`. The percussive monitor contains locally weighted donor audio plus a low-pass copy of the source weighted by the low-frequency evidence. Treat both monitors as selective auditions with overlap between them.

## Diagnosis and revised signal path

Phase 2B calculated branch gain from the best eligible pair in an 85 ms trailing Hann spectrum. Startup from silence fills that window gradually. A gain rise follows the evidence, then the receiving filters shape the signal. The 7% fixed floor allows immediate weak audio and also passes unrelated tones and noise between notes. During overlap, valid harmonic evidence can open a whole donor, whose rectifier still multiplies unrelated material. Highbrass also runs into both frequency limits. Around 0.55 s, the Raw spectrum has strong components near 1043, 1559 and 2074 Hz, with about 520 Hz spacing. Phase 2B had few eligible donor pairs at that spacing and rolled off above 220 Hz.

The revised rectifier uses 256-sample provisional and 512-sample confirmation spectra, updated every 5 and 10 ms at 48 kHz. Both run on the same decimated input, at 6 kHz. Short-window pair evidence gives early gain, and the longer window can confirm narrower spacing. Interpolated peaks support several concurrent spacings with local level, low harmonic order and independent-partial agreement. Each branch uses its best local support, while a separate set of soft weights describes receiving regions. The signal itself comes from full-wave rectifying the filtered stereo donor. Gain opens with a 7 ms time constant, closes with an 18 ms time constant, and uses current donor energy to fade stale support. The provisional lane replaces the fixed generation floor.

The three low donor filters stay at 115–535, 260–920 and 570–1630 Hz. Their sum uses a 38 Hz DC high-pass per donor and a two-section 235 Hz low-pass. A separate 740–2490 Hz donor supports lower-midrange differences, with evidence tapered in between 255 and 380 Hz. Its generated output passes through a 255 Hz high-pass and a two-section 630 Hz low-pass. The strong highbrass passage at 0.53–0.67 s gained about **37 dB** of wet energy in 470–575 Hz versus the original. The receiving filters are soft and can pass adjacent products.

- **Pre suppression** applies a different gain to each half of a live donor before rectification. The split uses a low-pass and its subtractive complement. Local noise and percussive evidence determine attenuation, and peaks that participate in harmonic relationships protect the donor. Diffuse energy also reduces branch confidence. This intervention acts on the samples that would interact in the rectifier.
- **Post suppression** applies smoothed gains to the sub, bass and body outputs using destination support. It uses a 90 Hz low-pass and its subtractive complement on the low bus. These broad weights can reduce unsupported products while admitting nearby intended differences. They can also attenuate intended output around their overlap.
- **Revised with suppression off** uses the same donor, receiving and harmonic acquisition policies at unity suppression. The pre/post variants isolate the suppression decisions.

Temporal decisions are causal. The analysis clock includes the half-band filter delay, and the audio path uses streaming filters with frequency-dependent phase. All three rectifier configurations add zero samples of transport buffering. Low-register chords still need enough physical observation time to resolve nearby peaks. Neither provisional evidence nor interpolation can establish ownership of unresolved partials.

## Reusable activity evidence

`TonalActivity::prepare(sampleRate, channels)` starts a new clock. Feed one dry stereo frame per sample to `push(x)`. On true, `frame()` publishes the host input sample at which the latest values became available. At 48 kHz this is every 240 samples. The sample is a decision timestamp. The spectra describe trailing histories with the half-band delay. `quickSpectrum()` and `sustainedSpectrum()` expose bounded interpolated frequency/power peaks, bin width and their individual publication timestamps.

`Frame` publishes independent 0–1 weights for transient, percussive, tonal and noise activity, plus low attack and low-frequency opportunity. It also exposes nine bands with local power, sustained power and the four activity weights plus contamination. The band edges are 0, 115, 215, 340, 520, 800, 1200, 1750, 2400 and 4000 Hz, with upper coverage limited by the analysis rate. The 4 ms and 55 ms followers of a low-passed signal contribute low-register opportunity. A soft power rise and positive spectral flux contribute onset evidence. A frequency-neighbourhood maximum of the previous frame suppresses novelty from small pitch movement. Main-lobe concentration above neighbouring bins and its persistence across window lengths supply tonal evidence. Diffuse energy and rapid change contribute separately to noise and percussion weights. Pitched onsets can score high for both transient and tonal evidence.

This design adapts SuperFlux’s maximum-neighbourhood idea and the fuzzy evidence model for tones, transients and noise. The latter study’s output was virtual bass from upper harmonics. Its separation idea is useful here for actual lower-frequency reconstruction. [Böck and Widmer, DAFx 2013](https://www.dafx.de/paper-archive/details/0oee-99Z88WL7pSo749gcA) · [Moliner et al., DAFx 2020](https://research.spa.aalto.fi/publications/papers/dafx20-vbs/)

The scores are heuristics. A kick with a sustained resonance can score partly tonal, and the low envelope also reacts to abrupt pitched bass. Broadband breath above the decimated passband is only observable through its lower components. Stereo power guides one set of linked controls and the rectification filters run independently per channel. An even rectifier can make equal-and-opposite donors produce the same generated polarity. Correlation and fold-down need listening before integration.

## Focused checks and remaining limits

| Native-gain 48 kHz probe | Original adaptive | Revised, suppression off | Transient-aware |
|---|---:|---:|---:|
| Missing 100 Hz, onset to a quarter of steady wet RMS | 75 ms | 40 ms | 45 ms |
| Missing 100 Hz, steady line peak | −21.6 dBFS | −21.4 dBFS | −21.4 dBFS |
| Short 38 ms decay, wet RMS in first 60 ms | −50.6 dBFS | −45.1 dBFS | −47.5 dBFS |
| Unrelated 232/319 Hz, steady false 87 Hz | −43.2 dBFS | Silent | Silent |
| Overlap, peaks at 94 / 133 / unrelated 117 Hz | −33.0 / −36.8 / −41.3 dBFS | −31.8 / −35.8 / −40.0 dBFS | −35.8 / −39.6 / −42.2 dBFS |
| Missing 510 Hz, steady line peak | −77.4 dBFS | −30.0 dBFS | −30.0 dBFS |
| White noise, steady wet RMS | −50.4 dBFS | −51.0 dBFS | −54.6 dBFS |

On the kick probe, the transient-aware path preserved the 100 Hz line at −21.6 dBFS. Its first-120-ms wet deviation from the kick-free render was −9.9 dB relative to the baseline signal, close to the original adaptive at −9.6 dB. A dedicated transient-driven cut to the first donor’s low edge was tried and dropped after it extended the perturbation without improving the initial deviation. The overlapping-series test also shows that suppression can reduce the desired fundamentals as much as the nearby 117 Hz product. Its contribution to polyphonic coherence needs listening. On vibrato, the spread between the 90th and 10th percentiles of wet 5 ms RMS fell from 1.9 to 1.3 dB. Silence produced zero throughout. Onset estimates use 5 ms blocks. The original short-note floor can yield an early threshold time despite weak generated level. [Probe and timing data](Result/BWE_Phase2C_Bass/probes.json)

At 48 kHz the two packed stereo FFTs total about 435,000 complex butterflies per second. Peak lists cap at 32 per window. Harmonic matching and witness scans are bounded by that count, with coincident analysis hops producing burst work. Storage is fixed and allocated with the processor. In the Windows Release renderer, block processing over 28 s of stereo music was approximately 3.3 ms/audio-second for original adaptive and 5.4 ms/audio-second for each revised path. Subtracting the dry loop gives about 2.8 and 4.9 ms/audio-second respectively. Combined suppression added about 0.05 ms/audio-second over revised off on this run. These averages exclude file I/O. Callback peaks and six-instance Apple Silicon performance still need profiling on device.

## CLI

```powershell
cmake --build --preset windows-release --target LoudnessControlCLI
$cli = ".\build\cmake\windows\DSPTests\Release\LoudnessControlCLI.exe"
$raw = "DSPTests/Raw/piano.wav"
& $cli bass --mode adaptive --input $raw --output DSPTests/Result/piano-original.wav --mix true
& $cli bass --mode adaptive-revised --suppression off --input $raw --output DSPTests/Result/piano-revised.wav --mix true
& $cli bass --mode adaptive-revised --suppression both --input $raw --output DSPTests/Result/piano-aware.wav --mix true --evidence DSPTests/Result/piano-evidence.csv
& $cli bass --mode adaptive-revised --input $raw --output DSPTests/Result/piano-tonal.wav --monitor tonal
& $cli bass --mode adaptive-revised --input $raw --output DSPTests/Result/piano-percussive.wav --monitor percussive
.\DSPTests\.venv\Scripts\python.exe DSPTests/compare_adaptive_bass.py
```

Omit `--mix true` to hear the generated solo. Use `--suppression pre` or `post` to isolate either intervention. Use `--timing true` in a separate run to measure processing. The batch script accepts `--only batch`, `--only probes`, `--output PATH` and `--cli PATH`.
