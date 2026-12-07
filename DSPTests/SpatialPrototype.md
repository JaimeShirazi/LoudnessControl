# Spatial Balance prototype

The Spatial dial now controls a three-band stereo processor. The existing parameter ID stays `stereoIndependence` for saved projects and automation. Older nonzero settings now engage Spatial Balance. The leveller, limiter and Tonal/BWE processing use linked stereo settings across the dial range.

Spatial processes the programme after Pregain and ahead of Tonal, BWE, compression and limiting. The sidechain key stays on its existing path. At 0%, Spatial passes the programme through exactly. Mono input remains mono.

## Neutral starting point

The working target is equal sustained left/right power, a centred bass foundation and progressively more room for stereo width at higher frequencies. The prototype uses electrical stereo cues. Loudspeaker placement, room reflections and headphone listening can change how those cues are heard. [Research on amplitude-panned stereo localisation](https://aes.org/publications/elibrary/elibrary-page/?id=10180)

Two complementary one-pole splits near 170 Hz and 2.3 kHz give three overlapping bands. Per-band channel power and signed cross-power estimate the persistent image offset and the side share. A weighted broadband estimate favours the midrange when evaluating centre. Each band applies opposite channel trims outside a 0.55 dB deadband and adjusts mid/side width toward this range:

| Band | Side power as a share of total |
|---|---:|
| Bass | 0–7.5% |
| Body | 9.5–36% |
| Upper | 13–43% |

These are provisional listening targets. The gains depend on support in both channels and the consistency of the measured offset. Alternating panned events contribute less to the centre correction than a persistent imbalance. Mono-like channels need evidence of existing side content before widening. Strongly negative correlation reduces the correction. A covariance-based trim aims to preserve power inside each band. The broad crossover overlap can still cause small overall level or tonal changes.

Gain decisions run every 8 ms. Compressor Speed interpolates the evidence averaging from roughly 480 to 220 ms and matrix settling from 260 to 120 ms. Gain ramps and state use fixed storage with zero added transport latency. [Tuning and implementation](../Source/DSP/SpatialBalance.h)

## Listening

The batch contains five recordings at 0%, 50% and 100% Spatial, with compression, Tonal, BWE and limiting disabled. The 0% files match Raw sample for sample. These are float audition files with source levels intact.

1. [Piano at 0%](Result/SpatialPrototype/piano-spatial0.wav), [50%](Result/SpatialPrototype/piano-spatial50.wav) and [100%](Result/SpatialPrototype/piano-spatial100.wav). Listen for the low notes settling toward the centre while the keyboard still has physical width.
2. [Music_7 at 0%](Result/SpatialPrototype/music_7-spatial0.wav) and [100%](Result/SpatialPrototype/music_7-spatial100.wav). Check whether the strings and room remain spacious. Full Spatial reduces this material's side share from 54% to 40%.
3. [Music_13 at 0%](Result/SpatialPrototype/music_13-spatial0.wav) and [100%](Result/SpatialPrototype/music_13-spatial100.wav). Check whether the already centred kick and bass remain steady. The measured low-band side share stayed near 1%.
4. [Ambience at 0%](Result/SpatialPrototype/ambience_1-spatial0.wav) and [100%](Result/SpatialPrototype/ambience_1-spatial100.wav). This is the strongest narrowing case. The [mono vintage control](Result/SpatialPrototype/vintage_3-spatial100.wav) exercises the exact mono bypass.

The sustained 650 Hz offset probe moved from 6.02 dB to 0.55 dB left-heavy at equal measured RMS. Alternating pans retained most of their side power, with overall side share moving from 18.8% to 17.9%. Mono, dual mono, equal antiphase stereo and silence matched input exactly. The controlled renders matched across 79- and 1024-sample blocks. A music_13 render with Spatial, Tonal, BWE and a −5 dB limiter reached −5.49 dBFS on a 4× peak estimate. Spatial changed whole-recording RMS by at most 0.44 dB across the audition set. Host listening is the remaining test of the width ranges and response times.

To reproduce a single audition from the repository root:

```powershell
$cli = ".\build\cmake\windows\DSPTests\Release\LoudnessControlCLI.exe"
& $cli --input DSPTests/Raw/piano.wav --output DSPTests/Result/SpatialPrototype/piano-spatial100.wav --stereo-independence 100 --speed 50 --spectral-independence 0 --bandwidth-extension false --upward 0 --downward 0 --limiter-enabled false --silence-enabled false --pregain 0
```
