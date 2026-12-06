# Bandwidth Extension autonomous session

This log records independently runnable CLI checkpoints. The production signal path is outside the experiment.

## Task A · Percussive bass efficacy

Completed the [uniform percussion batch](Result/BWE_PercussionAuditions) with both algorithms on all twelve recordings. Candidate-specific solos and dry mixes use 0 and +6 dB wet gain. The two kick clips also include +12 dB. Both combined mixes add native Phase 2C harmonic bass and the named percussive candidate at 0 dB each. Float samples, shape and dry-plus-solo alignment were verified.

The 35–105 Hz level of the high-passed probe was −33.5 dBFS. The resonator mix reached −31.6, −28.3 and −23.2 dBFS at 0, +6 and +12 dB. The nonlinear mix reached −30.5, −27.1 and −22.4 dBFS. The original full-band kick measured −16.1 dBFS. The wet signals themselves were about −35 dBFS in the same band. These numbers show weak excitation where the fundamental has been removed, and limited coherent addition at native level. The event was recognised, with useful output beginning in 30–35 ms. Higher audition gains also raise false pitched attacks and already-present body. The resonator already raised the full-band control by 5.2 dB at +12 dB wet. No detector or generator constants were changed. The improved efficacy is an audition-level result.

Re-run with `DSPTests/.venv/Scripts/python.exe DSPTests/compare_bandwidth.py percussion`. A single comparison uses `LoudnessControlCLI bass --mode percussion-resonator --input DSPTests/Raw/music_1.wav --output DSPTests/Result/ResonatorMix.wav --mix true --gain-db 6`. Substitute `percussion-nonlinear` for the other candidate.

Updated the common representative list in `compare_bass.py`, revised its callers and added `compare_bandwidth.py`. The accepted harmonic path is Phase 2C.

## Task B · Harmonic closeout

Completed [before/after auditions on the seven focused recordings](Result/BWE_HarmonicCloseout). `adaptive-closeout` is an independent variant. It reduces the unsupported part of the generated sub band with one complementary one-pole split. Closely spaced, supported pairs preserve the low output. It also extends the low receiving band by 20 Hz and brings the upper donor and receiving edges down to bridge the handoff.

At 3.12–3.16 s on voice_masc_1, 35–90 Hz wet RMS fell from −36.7 to −41.2 dBFS. The bump is reduced, with some sub energy left. Lowbrass sub RMS changed by 0.1 dB, and its overall wet level by 0.3 dB. The 45, 60 and 80 Hz missing-fundamental probes retained their strengths. The dense 260 Hz line gained 2.5 dB, the 300 Hz line 8 dB and the 510 Hz line was steady. The tilted 300 Hz probe also gained 8 dB and remains comparatively weak. Odd-only donors are still outside this reconstruction mechanism.

`adaptive-revised` remains the accepted Phase 2C path and continues to feed the existing combined auditions. Build only the CLI and re-run `DSPTests/.venv/Scripts/python.exe DSPTests/compare_bandwidth.py harmonic`. An individual alternative uses `LoudnessControlCLI bass --mode adaptive-closeout --input DSPTests/Raw/voice_masc_1.wav --output DSPTests/Result/VoiceCloseout.wav --mix true`. Added the optional path in `AdaptiveReconstruction.h`, CLI selection and focused render and sweep tooling.

## Task C · Treble prototypes

Built the CLI and rendered six [native-level preview comparisons](Result/BWE_TreblePreview). `TrebleReconstruction.h` implements two independent candidates. **Saturation** uses two filtered donors, linked source-relative drive and smooth even/odd residual generation at 2× rate. **Detail** blends a gentler version of those harmonics with two deterministic, filtered noise bands shaped by the source's donor energies and diffuse activity. Both expose native audio with 15 samples of compensated transport alignment. The preview detail solo was 31 dB below dry RMS on piano and 33 dB below dry on vintage_3. The saturation solo was about 20 dB below dry on highbrass. Those levels establish an audible audition range with fixed trim, subject to listening.

The preview WAVs preserve the initial hybrid. An individual final audition uses `LoudnessControlCLI bass --mode treble-detail --input DSPTests/Raw/piano.wav --output DSPTests/Result/PianoDetail.wav --mix true`.

## Task D · Treble refinement

Completed the [treble audition batch](Result/BWE_TrebleAuditions) across all twelve regular recordings plus vintage_1 and vintage_8. Both candidates have matched native and +6 dB solos and dry mixes. The detailed architecture, costs and commands are in [AdaptiveTreble.md](AdaptiveTreble.md).

The main refinement uses per-donor linear prediction error to suppress hybrid noise on stable sinusoids and existing top-end energy to reduce its send on already bright sources. On the 1700 Hz probe, off-harmonic hybrid energy above 3 kHz fell from −54.8 to −131.8 dBFS. The 12–18 kHz detail output on band-limited noise remains 17 dB above saturation alone. The nonlinear branches still generate a strong sum tone with unrelated donors. The hybrid still adds texture on clipped input. Candidate C was deferred because the hybrid produced substantial upper-band additions on the limited piano and vintage recordings at native level. Their character needs audition before extending reconstruction further.

Re-run with `DSPTests/.venv/Scripts/python.exe DSPTests/compare_bandwidth.py treble`. The Windows CLI build and float-dry alignment checks passed. Next checkpoint is Task E.

## Task E · Combined audition

Completed [four aligned listening sets](Result/BWE_CombinedAuditions). Each contains harmonic, resonator and detail alone, bass together, and all three together, as generated solos and with unity dry. Fixed audition gains are 0 dB harmonic and +6 dB each for percussion and treble. The combined CLI shares one activity analyser and delays bass and dry by 15 samples only when treble is enabled. Full output matched the sum of matching individual outputs to float precision. Block sizes 97 and 2048 rendered identically. With all three gains off, the mix matched Raw exactly.

Native harmonic and boosted percussive tracks were weakly correlated over entire clips (absolute correlation below 0.03). Local peaks remain possible. Music_13 reached 1.214 on a mix, and the float file preserved it. The three-generator route took 13.3 ms per stereo audio second in the Windows block timer. The stronger kick and treble levels are audition choices. They expose generator interactions before any energy allocation is designed.

Re-run with `DSPTests/.venv/Scripts/python.exe DSPTests/compare_bandwidth.py combined`. The CLI takes `off` or dB values for each generator, and lets the listener switch the percussion and treble algorithms. The exact invocation and filenames are in the [batch README](Result/BWE_CombinedAuditions/README.md). Phase 2C remains the accepted harmonic baseline.

## Task F · Mixer handoff

Saved the [mixer design](SpectralExtensionMixerDesign.md). It proposes edge-deficit detection on dry, a band budget at 0% and 100% SI, measured covariance between aligned signals and a bounded energy allocation at control rate. The next step is the listening checkpoint. Select useful candidate variants and report timing, noise, harshness and overlap artefacts before implementing allocation.
