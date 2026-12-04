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

Pass each option and value as separate arguments. Quote paths containing spaces. Parameter names use the plugin IDs in kebab-case. Use plain numbers in the units shown by `--help`, booleans as `true` or `false` (or `1` or `0`), and `shared` or `-1` for an inherited directional speed. Omitted parameters use plugin defaults, including link settings. For example, set `--limiter-speed-linked false` to use an independent `--limiter-speed` value.

An external key requires `--sidechain true --sidechain-input "path/to/key.wav"`. The key can be mono or stereo and must match the input sample rate and frame count. Use `--delta-monitoring true` to render the plugin's delta audition. The default block size is 512 frames. A successful render is silent and returns 0. Argument errors return 2, and file or processing errors return 1.

## Alignment and format

The CLI accepts mono or stereo signed 16-, 24- or 32-bit PCM WAV and 32-bit float WAV at sample rates of 4 kHz or higher. It writes a 32-bit float WAV with the input rate, channel count and frame count. It creates output directories as needed and replaces an existing output only after the render is written. The input and external key cannot be used as the destination. Source WAV metadata is omitted.

The renderer prepares a fresh production engine, reads its total latency in samples, and feeds that many silent frames after the input and any key end. It drops the same number of leading output frames, so output frame zero corresponds to input frame zero and subtraction can use equal frame indices.
