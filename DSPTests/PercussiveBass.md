# Percussive bass reconstruction and harmonic closeout

Audition the tuned resonator first, with the nonlinear path as a comparator. The [listening batch](Result/BWE_PercussiveBass/README.md) covers the eleven regular recordings and targeted `music_1`. Both candidates use causal, waveform-derived excitation. The audition leaves the decision about when a recording needs additional bass to the future mixer.

## Harmonic closeout

**Voice_masc_1 at 3.13 s.** In a local check with identical offline 35–90 Hz filtering and 20 ms windows, the Phase 2C solo rose from about −49 to −38 dBFS between 3.09 and 3.13 s, while the Raw fell from about −51 to −55 dBFS. Filter and window choices affect the absolute values. The result agrees with the reported opposing trends. The dominant raw harmonic grid moves from roughly 117 Hz to 127 Hz while additional energy appears around 217 and 398 Hz. The solo retains voicing around 122 Hz and briefly develops stronger sub-band energy. Phase 2C's sub receiving target was steady around 0.54–0.60 through the rise. The second donor's gain increased, but a diagnostic replay with fixed unity gains reproduced the bump in **each** of the three low donors. From 3.09 to 3.13 s their generated sub-band levels rose by about 9, 14 and 14 dB. The fixed-gain sum was about 8 dB louder than the strongest individual branch at 3.13 s, showing constructive addition.

The most likely cause is low-frequency modulation and intermodulation from the changing waveform inside the rectifiers, amplified by coherent addition. The measurements establish why gain smoothing or changing transient detection alone would miss the underlying signal. They do not uniquely attribute the modulation to a particular pair or establish how much is transient rectifier bias. A tighter blanket sub cutoff would also affect legitimate low fundamentals. The accepted harmonic path is retained while a selective remedy remains open. The original Phase 2C solos, mix and CSV remain available for comparison. [Voice_masc_1 diagnostics](Result/BWE_Phase2C_Bass/voice_masc_1)

**Register coverage.** The 14-point 45–680 Hz sweep varied harmonic density, spectral tilt and fundamental strength. With adjacent dense harmonics, the revised fundamental line was about −15 to −28 dBFS from 45 to 220 Hz and −26 to −30 dBFS from 350 to 610 Hz. The handoff dips at 260–300 Hz, reaching −38 dBFS at 300 Hz and −51 dBFS there with weak, steeply tilted partials. The low path is already rolling off while the upper donor can exclude the second harmonic and depend on weaker higher ones. The upper spacing limit also leaves 680 Hz outside coverage. The odd-only missing-fundamental probe is silent at the fundamental throughout, an expected limit of full-wave rectification and adjacent-partial evidence. There is no strong overlap peak at the handoff. This establishes useful coverage with a real midrange dip, without implying comparable support for all instruments. No donor, receiving-band or global gain changes were needed for this phase. [Sweep data](Result/BWE_PercussiveBass/register.json)

## Event evidence and candidates

`PercussiveReconstruction::push(input, activity, published)` consumes each stereo dry sample and the existing `TonalActivity` object on the same input clock. The caller updates the analyser first and passes its publication flag. The generator publishes a `Stereo` output and exposes the latest candidate onset, linked gain, body/shoulder rise and power, estimated frequency and confidence through `evidence()`. A fresh instance starts a fresh timeline. Combined audition shares the exact analysis instance used by the Phase 2C harmonic path.

The detector tracks energy in a low body band (32–116 Hz), the lower percussion shoulder (105–370 Hz) and a higher attack region (420–1900 Hz) using preallocated filter states. A kick-like event requires a fast rise relative to the recent bed and substantial low-body or shoulder energy. Shared low opportunity and local spectral novelty supplement the envelopes. A measured low period and either falling energy or pitch support stronger gain. With weak direct body, a decaying shoulder needs either a repeated partial spacing with an independent witness or a correlated donor period confirmed on a roughly 2 kHz history. Strong shorter-period matches discount the latter evidence. The source drives the envelope. A short excitation window and rearm criteria limit ringing and repeated triggers. This pressure against diffuse and sustained sources follows the separation of onset and body in the research. [Moliner et al.](https://research.spa.aalto.fi/publications/papers/dafx20-vbs/) · [Shier et al.](https://arxiv.org/abs/2309.06649)

- **Nonlinear.** Gated, band-passed body and DC-blocked rectified shoulder feed a two-section low-pass at 112 Hz. When measurable body is weak, the rectified shoulder provides most of the excitation. Articulation comes from the live waveform. Polyphonic content can still generate unrelated differences within the shoulder.
- **Resonator.** The same excitation drives a normalized state-variable band-pass. The centre follows credible low crossings or donor spacing, approximately 40–110 Hz, with bounded Q of about 1–1.85 and state retained through retuning. Useful existing body dominates where measurable and the shoulders drive reconstruction elsewhere. This concentrates output near the estimated body, while the comparator is wider and in some cases stronger. Mixed-source periods can shift the resonance and phase can affect addition with dry.

The percussive path uses its own event evidence and leaves sustained harmonic gain alone. Shared detectors do allow both candidates to respond to a kick mixed over bass. The combined clip exposes that duplication and any phase interaction at unity wet gain on both branches.

## Controlled checks

| 48 kHz probe | Resonator | Nonlinear |
|---|---:|---:|
| High-passed kick, 35–105 Hz in dry plus wet | −31.6 dBFS | −30.5 dBFS |
| Clipped kick, 35–105 Hz wet alone | −28.4 dBFS | −28.5 dBFS |
| Kick over sustained bass, 35–105 Hz wet alone in the kick window | −23.8 dBFS | −22.5 dBFS |
| Same window with sustained bass only | −98.5 dBFS | −102.8 dBFS |
| Abrupt sustained pitched onset, 35–105 Hz wet alone in onset window | −34.9 dBFS | −35.5 dBFS |

The high-passed input had −33.5 dBFS in the body band, versus −16.1 dBFS in the full-band source. Both paths provide partial recovery, and the simpler candidate recovered more in this test. The resonator gave stronger addition on the clipped kick and the kick-plus-bass mix. It is the lead audition for shape and pitch containment, with the nonlinear path worth checking when low-band evidence is weak. Neither path emitted output for silence, steady white noise or the sharp noise burst. The 80 ms-spaced kicks gave three separate accepted onsets at 255, 345 and 430 ms for input events at 250, 330 and 410 ms. The clipped and abruptly pitched probes each caused one extra onset marker. Real voiced phrases can also produce an estimated kick with no percussion present. [Probe and timing data](Result/BWE_PercussiveBass/probes.json)

The resonator reached one quarter of its local wet RMS peak about **30 ms** after the high-passed kick and **35 ms** after the clipped kick, in 5 ms blocks. Mixed with sustained bass, response in that probe was about **15 ms**. This includes evidence acquisition and the filter response. Transport buffering is **0 samples**. The Windows Release CLI measured about **2.5 ms per stereo audio second** for either percussive path above the dry loop, and about **1.5 ms per stereo audio second** to add the resonator to the existing harmonic path with analysis shared. These medians exclude file I/O. Peak callback cost and six-instance Apple Silicon feasibility need on-device measurements.

## Listening files

| File | What it contains and what to listen for |
|---|---|
| `resonator-solo.wav` | Native-level generated body. Listen for appropriate event placement, tail length and stray tonal notes. |
| `resonator-mix.wav` | Unity dry plus native-level resonator. Judge physical punch and whether the original rhythm and bass line still read clearly. |
| `nonlinear-solo.wav`, `nonlinear-mix.wav` | Matching native-level files for the wider rectified path on `music_1`, `music_13`, piano and male voice. Compare articulation and unwanted low differences. |
| `estimated-donor.wav` | Source audio filtered and weighted by the event gate. It shows what excites the generator and includes spill when selection is imperfect. |
| `combined-mix.wav` | Unity dry, the native resonator and native Phase 2C harmonic output. Check stacking and sustained bass on the same four comparison recordings. |
| `*-mix-plus6.wav` | Extra 6 dB on the percussive contribution alone. Available for both modes on `music_1` and `music_13`. |
| `evidence.csv` | Decision sample, shared band and global scores, candidate onset sample, period/spacing, powers, confidence and applied gate. An onset ID can precede confirmed output. A nonzero frequency may persist after confidence falls to zero. |

Start with [music_1](Result/BWE_PercussiveBass/music_1), especially around 1.78 and 4.04 s. Then use [music_13](Result/BWE_PercussiveBass/music_13) at 0.16, 3.07 and 4.36 s for kick over sustained bass. Check [voice_masc_1](Result/BWE_PercussiveBass/voice_masc_1) and [piano](Result/BWE_PercussiveBass/piano) for false triggers before testing the other recordings for spill. The harmonic bump is easiest to locate in the earlier Phase 2C voice solo. All files retain source timing, rate, channel count and 32-bit float headroom. Primary mixes nulled against dry plus their matching solo within 5.3e−8. The strongest primary mix peaked at approximately 1.02.

## CLI

```powershell
cmake --build --preset windows-release --target LoudnessControlCLI
$cli = ".\build\cmake\windows\DSPTests\Release\LoudnessControlCLI.exe"
$raw = "DSPTests/Raw/music_1.wav"
& $cli bass --mode percussion-resonator --input $raw --output DSPTests/Result/ResonatorSolo.wav --evidence DSPTests/Result/KickEvidence.csv
& $cli bass --mode percussion-nonlinear --input $raw --output DSPTests/Result/NonlinearMix.wav --mix true
& $cli bass --mode percussion-resonator --input $raw --output DSPTests/Result/Donor.wav --monitor donor
& $cli bass --mode percussion-resonator --input $raw --output DSPTests/Result/CombinedMix.wav --mix true --with-harmonic true
.\DSPTests\.venv\Scripts\python.exe DSPTests/compare_percussive_bass.py
```

Use `--mix true` for dry plus wet and `--gain-db 6` to boost percussion alone. Use `--timing true` in a separate render from `--evidence`. The runner also accepts `--only probes`, `--only register`, `--only batch`, `--output PATH` and `--cli PATH`. The original Phase 2 scripts accept `--regular --output PATH` to use the eleven-recording list in a new batch. All batches read Raw directly, and missing Reference entries are expected.
