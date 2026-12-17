# Loudness Control DSP CLI

Build the `LoudnessControlCLI` target from the repository root using the existing Windows CMake preset.

```powershell
cmake --preset windows
cmake --build --preset windows-release --target LoudnessControlCLI
```

The executable is at `build/cmake/windows/DSPTests/Release/LoudnessControlCLI.exe`. Repeat the build command after editing DSP files to compile incrementally. CMake automatically regenerates when its inputs change. The target is opt-in and builds the production DSP and JUCE WAV I/O without building the plugin or opening a host or audio device. On macOS, use `macos` and `macos-release` and run `build/cmake/macos/DSPTests/Release/LoudnessControlCLI`.

## Render a recording

```powershell
$cli = ".\build\cmake\windows\DSPTests\Release\LoudnessControlCLI.exe"
& $cli --help
& $cli --input "DSPTests/Raw/voice_masc_1.wav" --output "DSPTests/Result/Example/voice_masc_1.wav" `
    --speed 100 --spectral-independence 100 --upward 0 --downward 0 `
    --silence-enabled false --limiter-enabled false --bandwidth-extension false
```

Pass each option and value as separate arguments. Quote paths containing spaces. Parameter names use the plugin IDs in kebab-case. Use plain numbers in the units shown by `--help`, booleans as `true` or `false` (or `1` or `0`), and `shared` or `-1` for an inherited directional speed. Omitted parameters use plugin defaults, including link settings. Wet Mix, Limit, BWE and Silence take 0�100 percentages. The former toggles still accept `true` and `false` as endpoints. The legacy `--dry-mix` CLI option sets the complement of `--wet-mix`.

An external key requires `--sidechain true --sidechain-input "path/to/key.wav"`. The key can be mono or stereo and must match the input sample rate and frame count. Use `--delta-monitoring true` to render the plugin's delta audition. The default block size is 512 frames. A successful render is silent and returns 0. Argument errors return 2, and file or processing errors return 1.

## Alignment and format

### Isolating spectral processing

`--spectral-independence` sets corrective EQ strength. The generator normally uses that same value for its internal target weight. The CLI-only `--bwe-target-influence 0..100` overrides the generator's target weight. The existing `--bandwidth-extension` switch controls generation. The shared analysis sees the dry programme, and the generator accounts for the EQ actually requested. Loudness matching measures the sum of both paths.

```powershell
$test = @('--speed','100','--upward','0','--downward','0','--pregain','0','--limiter-enabled','false','--silence-enabled','false')
& $cli --input DSPTests/Raw/piano.wav --output DSPTests/Result/PianoTarget/piano.wav --bandwidth-extension true --spectral-independence 0 --bwe-target-influence 100 @test
& $cli --input DSPTests/Raw/music_7.wav --output DSPTests/Result/Music7Taps/treble.wav --bandwidth-extension true --spectral-independence 100 --spectral-tap treble @test
```

The optional `--spectral-tap` writes one source-aligned float WAV in place of the normal output. `pre-eq` captures the programme after pregain. `post-eq` captures the corrective EQ branch before generation and matching. `bass`, `treble` and `generated` capture the actual parallel contributions, including their enable fades. The generator reads the original programme and its output joins the EQ branch. `match` records the linear compensation multiplier. With downstream processing disabled, multiplying the sum of `post-eq` and `generated` by `match` reproduces the output to float precision.

`air-send` reports the gain feeding the upper donor group. `eq-4k-db` and `eq-11k-db` report sustained EQ requests near 4 and 11.3 kHz before bell fitting and transient correction (highest available control point at low rates). `evidence-11k` reports the corresponding foreground evidence from zero to one. These taps and `match` contain control values. Use `output` or omit the tap for regular rendering. Taps preserve the input length and channel layout and run on the spectral stage's own sample clock.

The CLI accepts mono or stereo signed 16-, 24- or 32-bit PCM WAV and 32-bit float WAV at sample rates of 4 kHz or higher. It writes a 32-bit float WAV with the input rate, channel count and frame count. It creates output directories as needed and replaces an existing output only after the render is written. The input and external key cannot be used as the destination. Source WAV metadata is omitted.

The renderer prepares a fresh production engine, reads its total latency in samples, and feeds that many silent frames after the input and any key end. It drops the same number of leading output frames, so output frame zero corresponds to input frame zero and subtraction can use equal frame indices.

### Pitch and harmonic diagnostics

```powershell
$neutral = @('--bandwidth-extension','false','--spectral-independence','0','--upward','0','--downward','0','--silence-enabled','false','--limiter-enabled','false')
& $cli --input DSPTests/Raw/lowbrass.wav --output DSPTests/Result/PitchExample/pilot.wav --spectral-tap pitch-pilot --pitch-trace DSPTests/Result/PitchExample/evidence.ndjson @neutral
& $cli --input DSPTests/Raw/lowbrass.wav --output DSPTests/Result/PitchExample/partials.wav --spectral-tap pitch-partials @neutral
```

`pitch-pilot` follows the selected pitch at its original frequency using a sine and an envelope derived from the attributed partials. It is centred for audition. `pitch-partials` resynthesises the observed partials with their channel amplitudes and propagated phases. It is an audition of attribution, rather than a separated stem. Both taps use native-level evidence by default. Apply the same fixed trim across listening examples with `--pitch-gain-db` and use `--pitch-track 2` to hear the next-lowest track where available. The WAVs preserve acquisition delay and float headroom.

`--pitch-trace` writes newline-delimited JSON with the decision sample, phase reference sample, track IDs, states, confidence, octave risk, partial attribution and representative competing hypotheses. Use it alone to write the regular audio output plus the trace. [Tracker interface and Phase 2 checkpoint](PitchExtraction.md)

## Local analysis

From `DSPTests`, set up the persistent Python 3.12 environment once. The lock file pins the direct and transitive dependencies.

```powershell
uv venv --python 3.12
uv pip sync --python ".venv/Scripts/python.exe" requirements.lock
$python = ".venv/Scripts/python.exe"
& $python analyse.py --help
```

With Python 3.12 already installed, the equivalent setup is `py -3.12 -m venv .venv` followed by `& ".venv/Scripts/python.exe" -m pip install -r requirements.lock`. Use `.venv/bin/python` on macOS or Linux.

```powershell
& $python analyse.py delta --batch FullSpectralIndependenceFullSpeed_1
& $python analyse.py delta --reference
& $python analyse.py delta --reference --verify --detail
& $python analyse.py raw --include "voice_*.wav"
& $python analyse.py reference --category BandwidthExtension
& $python analyse.py result --batch FullSpectralIndependenceFullSpeed_1
& $python analyse.py compare --batch FullSpectralIndependenceFullSpeed_1 --category SpectralIndependence
& $python analyse.py reference --category SpectralIndependence --include voice_masc_1.wav --time 5.80 5.95 --save-detail
```

Repeat `--include`, `--exclude`, `--hold-out` or `--domain` to add selectors. Include and exclude match case-insensitive filename globs. Use separate runs to group recordings by different globs. Held-out files have their own aggregate. Times are in seconds on the source timeline. `--detail` includes full per-recording summaries in JSON. `--save-detail` saves transformation CSV and SVG diagnostics under `Analysis/`. Copy or rename those outputs to keep multiple views of the same recording.

### Delta convention

Generated difference WAVs are 32-bit float **processed minus raw**. At 0 dB Pregain, this also reconstructs the production Delta audition once its fade settles. With Pregain applied, the audition subtracts a reference that includes the same input trim and wet/dry blend. The plugin's fade and export quantisation can affect comparisons. `delta` generates missing files and verifies existing ones. Use `--verify` for read-only checking or `--regenerate` to explicitly replace existing deltas.

Pairing uses the original filename and requires identical sample rates, channel counts and frame counts. Several waveform anchors check for suspected shifts within ±100 ms. Periodic or heavily processed material can be ambiguous. After checking externally, use `--allow-uncertain` for inconclusive anchors. Suspected shifts and format mismatches still block subtraction. The existing `FullSpectralIndependenceFullSpeed_1/voice_masc_1` exports are one frame shorter than Raw even though the shared samples verify at −89.48 dBFS RMS. The curated `SpectralIndependence/voice_masc_1_delta.wav` is inconsistent with both polarities against the corresponding files, with a best residual of −35.49 dBFS RMS. Both sets are preserved.

### Reading the report

- **Spectral** reports band shares, centroid, spread, roll-off and flatness. Transformations include reliable band ratios, relative tonal movement and a static complex fit. Energy in weak input bins or outside the static fit can arise from generation, phase, timing differences or changing linear processing.
- **Dynamics** reports gated integrated LUFS when the excerpt is at least 400 ms and has usable energy. Local changes use 20 ms K-weighted energy in dB. Those measurements are distinct from formal short-term LUFS.
- **Spatial** reports stereo balance, correlation and side-to-mid energy, including frequency bands. Mono reports omit this domain.
- **Conditional** groups frames by source spectral flux, level rise and flatness. These are proxies for transients and sustained tonal content. Relative tonal movement removes the concurrent broadband K-weighted difference. Transient-relative samples show movement near detected onsets, with time resolution limited by the analysis window and hop.

Aggregates give each recording one vote and keep missing or ambiguous pairs visible. Rank correlations require at least five recordings with both measurements. Frame-level associations use at least 20 valid frames and adjacent frames can be correlated. Meta notes provide listening intent. Treat fitted responses and comparisons with curated examples as diagnostics, without interpreting them as the processor's internal EQ or a perceptual quality score.

Exit status is 0 when the requested analysis has usable coverage or all delta checks pass, 1 for failed analysis or delta checks, and 2 for invalid CLI syntax.

## Run a Windows test batch

Set up the Python environment above and make CMake and the existing Visual Studio toolchain available. From the repository root, run the following. The script resolves the build and data paths from its own location, so you can also call it by absolute path.

```powershell
$spectral = @{ speed=100; 'spectral-independence'=100; upward=0; downward=0
               'silence-enabled'=$false; 'limiter-enabled'=$false; 'bandwidth-extension'=$false }
.\DSPTests\Test.ps1 -Name SpectralTest_1 -Reference SpectralIndependence -Parameters $spectral

# Select recordings, exclude a match and report held-out recordings separately.
.\DSPTests\Test.ps1 -Name Voices_1 -Reference SpectralIndependence -Parameters $spectral `
    -Include 'voice_*.wav' -Exclude 'voice_crowd*' -HoldOut 'voice_fem_*.wav'

# Compare Bandwidth Extension on brass.
$extension = $spectral.Clone()
$extension['bandwidth-extension'] = $true
.\DSPTests\Test.ps1 -Name Extension_1 -Reference BandwidthExtension -Parameters $extension -Include '*brass.wav'

# Analyse a batch with production defaults and no reference category.
.\DSPTests\Test.ps1 -Name Defaults_1
```

`-Parameters` forwards supplied values to the CLI, with booleans written as `true` or `false`. Omitted controls use production defaults. The script manages input, output and normal render mode. Selectors match filenames using PowerShell wildcards. Held-out selections affect analysis grouping and still render if selected.

The runner configures CMake if the Windows build cache is absent, then incrementally builds the explicit CLI target. Each batch saves `manifest.json` with the CLI SHA-256, supplied parameters, selectors, render outcomes and stage exit codes. `analysis.json`, `result-deltas.json` and `reference-deltas.json` contain the Python summaries. Native diagnostics are retained in the manifest or stage logs. Use `-Overwrite` to archive the previous batch in a sibling `<name>.previous-…` directory and start a fresh batch with the requested name.

Reference delta problems are reported as warnings and existing reference deltas are verified without replacement. A build failure stops the run before it creates or archives a batch. Recording or Result analysis failures return a nonzero exit code, with successful renders retained. Use the targeted `analyse.py` commands for frame-level CSV and SVG output.

## Source-derived bass auditions

The CLI's standalone `bass` command renders manual rectification, adaptive rectification, selective differences and band-limited octave-down audio directly from Raw recordings. See [Phase 2B commands, listening order and controlled results](BassPrototypes.md).

Phase 2C adds `--mode adaptive-revised` with selectable pre/post suppression, tonal and estimated percussive monitors, and optional evidence CSV. See [Phase 2C commands, listening order and controlled results](AdaptiveBass.md).

The percussive comparison adds `--mode percussion-resonator` and `--mode percussion-nonlinear`, plus the estimated donor and combined bass auditions. The regular twelve-recording collection includes `voice_masc_2`, `voice_masc_3`, `music_1`, `music_7` and `music_8`. [Percussive CLI and listening files](PercussiveBass.md)

The autonomous session adds `adaptive-closeout`, `treble-saturation`, `treble-detail` and `combined` diagnostic modes. The uniform batch runner is `compare_bandwidth.py`. [Current candidates, CLI commands and listening batches](BWE_AutonomousSession.md)

The [generic treble prototype](ProfileTreble.md) compares `treble-lift` and `treble-extend` on the original recordings, deliberately restricted bandwidth and a brass–strings mixture. Build the CLI and run `compare_bandwidth.py treble-profile` to reproduce the audio.

The standalone `mixer` command combines the accepted harmonic bass, percussive resonator and Lift before production SI. See the [mixer settings and CLI](AdaptiveExtensionMixer.md) and the [four-corner listening batch](Result/BWE_AdaptiveMixer/README.md).

## Limiter auditions

See [limiter response, before/after renders and IRC 2 comparisons](LimiterReferences.md) for the Speed mapping, matched input levels and listening examples.
