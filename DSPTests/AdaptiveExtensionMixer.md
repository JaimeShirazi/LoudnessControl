# Adaptive extension mixer

The standalone `mixer` command combines the Phase 2C rectifier with both suppression stages, the percussive resonator and ProfileTreble's Lift. It uses the production SI engine on the actual sum. The [listening batch](Result/BWE_AdaptiveMixer/README.md) contains all 39 Raw recordings and the [earlier design](SpectralExtensionMixerDesign.md) describes the rationale for allocating by receiving-band power.

| SI / Speed | What to expect before SI |
|---|---|
| 0 / 0 | Ease steep edges while preserving the source envelope. Already occupied bands have a small allowance. |
| 0 / 100 | Follow the same source more quickly and allow stronger edge reinforcement. |
| 100 / 0 | Allow the generators to supply a larger share of the gap to the internal reference. |
| 100 / 100 | The same BWE audio as 0 / 100. Production SI then processes that audio at full Speed. |

**Signal path.** Both bass generators share the rectifier's dry analysis. A short FIFO aligns dry, bass and event evidence to Lift's linear-phase FIR. Seven broad meters observe the aligned source at 62, 185, 480, 1250, 3200, 6500 and 11500 Hz. The three middle bands anchor source level and slope. The outer four measure the receiving regions. The source-relative budget extrapolates the measured outward slope with bounded rolloff. The extra reference budget enters with weight `SI × (1 − Speed)`, or 0.25 at the midpoint. The prototype integrates the production music and speech density curves through its own meters at setup and estimates their blend from midrange modulation. This approximates the reference for allocation. The downstream SI engine computes its own full-resolution reference and correction.

**Allocation.** Every 4 ms the mixer measures dry, harmonic, resonator and Lift energies and the signed cross-products within the respective receiving regions. Channel powers are summed independently. Bass sends share a budget weighted by supported harmonic spacing and the resonator's event evidence. Harmonic support can continue through a kick. A diffuse, persistent upper spectrum reduces Lift's allowance. Each candidate has two regional gains, split at 105 Hz for bass or 8.5 kHz for Lift. A second calculation predicts the power of the complete proposed sum including overlapping crossover regions. It trims excessive reinforcement and limits cancellation. Lift also exposes its instantaneous native gain so the mixer can bound actual top-end lift on steeply filtered material. All allocation measurements use dry and native candidates upstream of SI.

### Principal tuning constants

Edit `MixerTuning` in [AdaptiveExtensionMixer.h](AdaptiveExtensionMixer.h). Slow and fast values interpolate with normalised Speed. Speed controls the measurement and applied wet gains. The accepted generators retain their own attack and release.

| Fields | Defaults | Audible effect |
|---|---|---|
| `sourceSlow/Fast`, `targetShare` | 0.14 / 0.48, 0.70 | Fractions of missing receiving-band power that BWE may supply. |
| `gentleRolloff`, `bassRolloff`, `trebleRolloff` | 2, 7, 10 dB/oct | Outward slope range used to estimate a reasonable continuation of the source. |
| `fullSlowDb/FastDb`, `edgeSlowDb/FastDb`¹ | 0.25 / 1.15, 4 / 12 dB | Local allowance at occupied bands and source-relative clear edges. Broad meter budgets can differ from changes in a narrower band. |
| `missingBassFloor`, `targetTopDb` | 0.012, 26 dB | Allow a small contribution where dry bass is nearly absent. Bound the automatic target-directed Lift passband change. |
| `ceilingDb` | +16 / +20 / +32 dB | Maximum absolute automatic gain on native harmonic, percussive and Lift signals. |
| `harmonicPriority`, `percussionPriority`, `eventHarmonicShare` | 0.85 / 1.0 / 0.65 | Relative sends and harmonic priority retained during percussion. |
| `lightNoiseSend` | 0.15 | Fraction of the treble power allowance retained at maximum estimated hiss. |
| `controlSeconds`, `envelopeSlow/Fast`, `gainOpenSlow/Fast`, `gainCloseSlow/Fast` | 4 ms, 95 / 32 ms, 43 / 12 ms, 18 / 5 ms | Decision interval, energy averaging, applied gain rise and fall. Low frequencies also observe a cycle-dependent minimum. |

¹ Field names are `fullSlowDb`, `fullFastDb`, `edgeSlowDb` and `edgeFastDb`.

### Reproduce

From the repository root in PowerShell, with the existing Windows CLI environment:

```powershell
cmake --build --preset windows-release --target LoudnessControlCLI
$cli = ".\build\cmake\windows\DSPTests\Release\LoudnessControlCLI.exe"
& $cli mixer --input DSPTests/Raw/piano.wav --output DSPTests/Result/piano-mid.wav --si 50 --speed 50
& $cli mixer --input DSPTests/Raw/piano.wav --output DSPTests/Result/piano-mid-si-only.wav --si 50 --speed 50 --bwe false
& $cli mixer --input DSPTests/Raw/piano.wav --output DSPTests/Result/piano-lift24.wav --tap lift --lift-db 24
DSPTests/.venv/Scripts/python.exe DSPTests/compare_extension_mixer.py --jobs 2
```

The three independent options are `--harmonic-db`, `--percussion-db` and `--lift-db`. Each accepts `auto` (default), `off` or an absolute fixed gain from −60 to +48 dB. Fixed gain bypasses automatic limits for that component. Remaining automatic sends account for its contribution. Taps are `final`, `pre-si`, `generated`, `harmonic`, `percussion` and `lift`. Add `--source piano` to reproduce a single recording. Render options are fixed for each invocation.

### Checks and limitations

- All 825 WAVs passed source length, rate, channel count, float32 and finiteness checks. Applied stems sum to the generated tap, and dry plus generated reproduces the pre-SI signal within 0.000003 full scale. At 0% SI the disabled output matched dry bit for bit on piano. Fixed unity taps also matched all three standalone candidates exactly there.
- On piano and music_13, separately running production SI on the pre-SI WAV reproduced every enabled-SI final sample exactly. The two fast corners produced identical pre-SI audio even at a different CLI block size. Lift contributes 32 samples of transport latency at 48 kHz (0.67 ms). The offline renderer also compensates production engine latency and preserves the source timeline. Decision windows and wet gain ramps remain audible as response time.
- On music_13, source-relative slow BWE added 0.18 dB at 35–100 Hz and 0.26 dB at 8–16 kHz. On lowbrass those changes were 3.05 and 2.78 dB. At 100/0 on vintage_3, subsequent SI contributed another 1.29 dB at 8–16 kHz, compared with 8.22 dB from SI alone. The same improvement is not universal. On piano, BWE added 23.81 dB in that band, then SI added 6.67 dB. Its applied Lift stem was 31.9 dB above native Lift by RMS. Piano is the first check for excessive target influence.
- On voice_masc_1 the 35–90 Hz harmonic output still reaches −41.7 dBFS in the 20 ms centred on 3.13 s at 0/0. Dry there measures −60.8 dBFS and the percussive stem is silent. The current mixer reduces the historical bump but leaves an audible-risk case. On vintage_8 the source-relative setting can produce large relative bass gains from a very weak floor. Lift can bring up hiss when the spectrum resembles useful upper detail, and it needs some existing treble to work with.
- On this Windows desktop, median whole-process render time across three runs of 4.67 s stereo music_13 was 2.1% of clip duration with BWE and 0.7% bypassed at 0% SI. At 100% SI those figures were 3.5% and 2.0%. They include file I/O and startup. The processing loop has fixed storage, bounded per-sample metering and control-rate decisions. Callback peaks and six-instance Apple Silicon performance remain unmeasured.
