# Adaptive treble auditions

The next comparison is documented in [Treble reconstruction, iteration 2](TrebleIteration2.md), with two source-derived alternatives and energy-matched auditions against the candidates below.

The [listening batch](Result/BWE_TrebleAuditions) covers all twelve regular recordings plus vintage_1 and vintage_8. Each source folder contains `saturation-solo.wav`, `detail-solo.wav`, and matching `*-mix.wav` files. The mix adds unity dry. `-plus6` raises only the generated contribution by a fixed 6 dB. Start on highbrass for abrasion, piano for note emphasis, voice for intelligibility, then music_7 and music_8 for harshness. Finish on vintage_3 and vintage_1 for restored bandwidth versus noise.

## Candidates and interface

**Saturation** filters overlapping 0.75–3.2 and 2.25–6.3 kHz donors, derives linked drive from their sustained level, and shapes each at 2× rate. The odd transfer subtracts its local linear tangent at the oversampled point. A smooth even term adds second-order character. Two high-pass sections and a low-pass confine each generated lane. A distinct send follows existing high-band activity. A smaller even contribution in the upper lane and output filtering contain high-order energy while retaining substantial lower harmonics. Smooth asymmetric parallel generation was motivated by Plasma's public description of frequency-selective saturation. [iZotope Plasma](https://izotope.com/community/blog/izotope-plasma-saturation-plugin) · [Parker et al. on waveshaping aliasing](https://www.dafx.de/paper-archive/details/vem_XXF5qBbfiWOH2RVVAA)

**Detail** combines the same harmonic path at reduced strength with two shaped stochastic bands, roughly 4.9–8.7 and 8.4–14.7 kHz at 48 kHz. A fixed-seed generator drives both channels with channel-local donor envelopes. A per-lane predictor uses the relationship between donor curvature and its centre sample to restrict texture on stable sinusoids. The shared activity frame and existing upper-band RMS shape the send. This protects exposed tonal lines while allowing complex or noisy material to supply air. The coarse envelopes and common carrier can subtly centre the generated texture in stereo. [Grumiaux and Lagrange on harmonic-plus-noise reconstruction](https://link.springer.com/article/10.1186/s13636-023-00315-5)

`TrebleReconstruction(rate, channels, mode)` allocates fixed filter state. Feed it one stereo sample per call, with a pointer to the shared `TonalActivity::Frame` when published and a null pointer otherwise. Create a fresh instance to reset the state and stochastic seed. The polyphase FIR pair contributes exactly **15 samples** of transport delay, or **0.31 ms at 48 kHz**. The diagnostic renderer compensates the solo and delays dry equivalently for the mix. Donor and receiving filters retain their natural phase. At lower rates the filter edges scale down. Baseline and boosted files preserve source timing, channel count and float headroom.

## Measurements and limits

- The 1700 Hz test produced a 3400 Hz line at −41.4 dBFS in saturation. At 44.1, 48 and 96 kHz the clean 5480 Hz probe had total saturation energy off the harmonic grid above 3 kHz below −113 dBFS. That is a spot check for aliasing, alongside silence, level changes, overlapping series and a transient.
- The 1900/2670 Hz pair produced a **4570 Hz sum product at −37.8 dBFS**. The hybrid reduced that line by about 2.4 dB along with the tonal send. Polyphonic intermodulation remains the main risk for both candidates.
- On the band-limited noise probe, the hybrid generated −70.9 dBFS in 12–18 kHz versus −88.2 for saturation. The refinement removed most extra noise on isolated tones, but clipped inputs can still excite the residual. On the clipped test, the hybrid's off-harmonic energy above 3 kHz was −46.4 dBFS. Avoid interpreting that stochastic energy as aliasing.
- At unity wet the detail mix added approximately 6.6 dB in 6–12 kHz and 10.3 dB in 12–17 kHz on vintage_3. The same 6–12 kHz band rose about 20 dB on piano from a low starting level. Audition those clips for diffuse hiss or an impression of disconnected air. Music_7 and music_8 also receive more upper-band texture from detail, despite relatively small full-band RMS changes.
- Incremental Windows CLI block time above dry was about **5.6 ms per stereo audio second** for saturation and **6.6 ms** for detail, including shared analysis. Desktop averages exclude WAV I/O and do not establish peak callback or Apple Silicon performance.

The validation uses the Raw audio and controlled probes. Curated references inform the listening priorities, especially harshness on music_7 and music_8 and detached speech texture. A transposer or more aggressive reconstruction path remains a separate fallback for severe deficits if the hybrid is inadequate by ear.

```powershell
cmake --build --preset windows-release --target LoudnessControlCLI
$cli = ".\build\cmake\windows\DSPTests\Release\LoudnessControlCLI.exe"
& $cli bass --mode treble-saturation --input DSPTests/Raw/highbrass.wav --output DSPTests/Result/BrassSaturation.wav --mix true
& $cli bass --mode treble-detail --input DSPTests/Raw/vintage_3.wav --output DSPTests/Result/VintageDetail.wav --mix true --gain-db 6
.\DSPTests\.venv\Scripts\python.exe DSPTests/compare_bandwidth.py treble
```

Omit `--mix true` for the generated solo. Use `--timing true` for the offline block-processing measurement. [Probe results and audition levels](Result/BWE_TrebleAuditions/metrics.json)
