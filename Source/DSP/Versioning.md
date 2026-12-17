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

Select this version in the CLI with `--dsp-version 1-0`.
