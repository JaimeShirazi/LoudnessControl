# DSP compatibility

DSP versions are independent of the plugin release number. `DspVersion.h` lists the supported versions in release order. A fresh instance selects the latest entry. Loading a saved instance uses its stored `dspVersion` ID. State saved before DSP versioning maps to 1-0, the first recorded baseline. Unsupported IDs fall back to the latest version available in this build.

When adding an algorithm revision:

1. Assign a new major/minor ID in `DspVersion.h` and append it to the catalog. The high byte is the major version and the low byte is the minor version. Keep published IDs and the unversioned baseline fixed.
2. Route the new ID in `AudioEngine::process` through its own `processVersion` instantiation. Use the template version to select the changed stage or its settings, and retain the prior stage implementation for older versions. The settings menu and Legacy Mode indicator read the catalog directly.
3. Prepare any new state before playback and preserve the reported transport latency when switching between installed versions. The dispatcher switches at a block boundary and resets the prepared DSP state.
4. Compare an older version against its existing renders before shipping. Verify that a new instance selects the new version, saved older instances stay pinned and the Legacy Mode button updates to the newest version.

The immediately previous selection is kept in the processor for the live instance and serves as a comparison shortcut in Settings. The project stores the selected version.

## DSP 1-0

DSP 1-0 now runs the processing formerly shipped as 1-1. Sessions saved with the retired 1-1 ID use the existing fallback to the latest bundled DSP.

A persistent estimate sets the Tonal baseline. A bounded short-term correction follows changing spectral evidence, and local transient cuts can deepen that correction. Compressor Speed 0–100% spans the intended Stabilizer Shape timing range of 20–80%. Tonal strength stays out of the timing law.

Frequency smoothing spans 70–100% on the internal scale. It starts at 100% and subtracts up to 14 points for Speed, nine for Tonal and seven for its interaction with regular compression. These values control the width of a symmetric smoother on the half-octave grid and approximate a broader correction range. The latest settled compressor gain selects the cut or lift Speed when split controls are enabled. A short follow smooths the handoff, with the mean Speed as the neutral fallback. Spatial follows the same split timing.

The persistent spectrum takes less evidence from strong onsets and limits how quickly a competing hit can erase other bands from the profile. Fast correction attenuates supported excess and releases toward the established curve. Lifts come from the persistent profile, with a soft knee on large body boosts. Loudness trim follows a longer paired dry/wet estimate with faster attenuation on source rises. A source-relative crest check uses the buffered audio to reduce excess insertion at large peaks. The configured limiter and transport latency are independent of that check. [Transient and pad comparison](../../DSPTests/TonalStabilityValidation.md)

The CLI accepts `--dsp-version 1-0`. The `eq-4k-db` and `eq-11k-db` taps show the smoothed request, including the transient response, ahead of the existing bell fit.
