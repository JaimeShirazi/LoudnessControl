# Treble reconstruction, iteration 2

Start with the [highbrass energy-matched mixes](Result/BWE_TrebleIteration2/highbrass). Play Contour first to hear the effect of retaining the original upper partials, then Grain and the two historical candidates. Use the [listening guide](Result/BWE_TrebleIteration2/README.md) for passage times and file names. All four mixes have unity dry and the same whole-clip 4–14 kHz **wet** RMS. Their instantaneous level, spectral slope, and interaction with dry can differ. Use native mixes for the decision about useful strength.

## What the references support

The [reference notes](Reference/BandwidthExtension/meta.txt) identify brass and music_3 as positive timbre examples, piano and music_7/8 as harshness checks, and vintage_4 as a damaged counterexample. We compared Raw and reference directly on eleven clips. The analysis uses 40 ms Hann frames, 10 ms hops and local groups around a sustained, onset, quiet-active and high-upper-energy frame. Broadband alignment checks were consistent with zero lag on all eleven. Mono Raw was duplicated for stereo references. A complex gain fitted separately per channel and bin can account for local gain and phase changes. Predicting a **held-out centre frame** using adjacent windows with disjoint samples checks how much of that relationship persists. Coherent generation can also pass this test. Neither a fitted residual nor a sample subtraction isolates the processor's wet signal. [Passage data](Result/BWE_TrebleIteration2/reference_passages.json)

| Passage | Raw to reference observation | Design consequence |
|---|---|---|
| Highbrass, 0.55 s | Across harmonics at 3.5–9 kHz the line slope changed from −29.9 to −28.1 dB/octave. Orders 7–11 were the strongest upper lines. The 6–10 kHz band gained 5.0 dB. Predicting its centre frame from dry left an error 21 dB below the reference band. | Reinforce the existing line spacing and decay. Broad saturation can add different orders even when its output still sounds pitched. |
| Lowbrass, 3.88 s and 2.68 s | On the sustain the slope changed from −18.0 to −18.9 dB/octave and 6–10 kHz **fell** 2.5 dB. At the attack that band gained 0.4 dB and was substantially less predictable. | A sustained, harmonically rich note and its articulation warrant different amounts of new material. |
| Piano and speech | Piano rose 18.5 dB at 6–10 kHz on the 1.08 s sustain and 25.5 dB at the 2.01 s attack. The notes flag excess saturation. Female speech gained 6.5 dB at 0.13 s and 12.3 dB in the quiet passage at 0.59 s. Its upper content remained closely related to dry. Male speech at 0.87 s gained only 1.0 dB at 6–10 kHz. | Retain real breath and hammer texture. Matching the piano lift or making the same air send for every consonant would be poor guidance. |
| Vintage | Vintage_3 gained almost nothing above 6 kHz at 0.10 s. Vintage_1 gained 8.1 dB at 6–10 kHz at 5.36 s and just 0.7 dB above 10 kHz. On damaged vintage_4 at 5.23 s, 10–16 kHz rose 27.1 dB and the dry-based prediction failed even at 6–10 kHz. | A short falling extension is plausible. Large diffuse upper output can also expose recording damage. |
| Dense music | The positively described music_3 passage at 2.74 s gained 18.2 dB at 6–10 kHz with held-frame error 19 dB below that band. Music_7/8 also show large lifts despite the harshness warnings. Across active frames, the relative energy at 3.5–6 kHz tracked reference upper-band share better than 0.75–1.8 kHz on highbrass, both studied voices and vintage_3. | Donor relationships vary, and correlation does not identify the original processing. Prefer nearby upper-mid texture to excitation from the entire midrange. |

## Two independently auditionable candidates

Both take one Raw stereo or mono sample per call and return an additive wet sample. A short symmetric FIR reuses the source's own 3.9–15.5 kHz detail at its original phase. A stereo-linked send measures immediate and sustained donor power and existing upper energy. It softens generation on broadband edges. Each candidate also produces content above a real donor cutoff. Storage and loops are bounded. All changes are CLI-side. [Implementation](SourceTreble.h)

- **Contour** gives greater weight to the original detail. Seven overlapping, approximately third-octave complex filters span 1.55–6.2 kHz. Squaring the complex output of each lane and taking its real part produces primarily its second harmonic. A soft local amplitude denominator preserves articulation. The upper lanes have progressively less excitation. The old saturator passed several partials through the same asymmetric curve and produced both higher orders and intermodulation. On the 1900/2670 Hz pair its 4570 Hz sum exceeded the intended 5340 Hz component by 6.1 dB. In Contour the sum sits 9.7 dB **below** that component. Closely spaced partials still interact and octave emphasis can still sound brassy. The even-order branch can change interchannel polarity relationships.
- **Grain** filters a 1.55–6.2 kHz waveform and reads short overlapping segments at twice the source rate. A bounded waveform comparison picks one fractional offset for both channels. A raised-cosine crossfade preserves the texture within each segment. Strong repetition reduces the octave contribution, leaving more of the original overtone balance. This addresses an early highbrass audition render that added 11.4 dB at 6–10 kHz around 0.55 s. The delivered version adds 7.5 dB there. A denser matching grid also reduced off-harmonic energy on the 44.1 kHz upper-donor test by about 34 dB. Grain avoids the old nonlinear sum product, but one overlap position cannot preserve the phases of every simultaneous note. On the two-tone test its 5340 Hz line was weak at −59 dBFS. Listen for flutter, octave coloration and altered note prominence.
- The prior Detail mode drove synthetic noise with source envelopes. On piano around 0.48 s its mix added 28.3 dB at 6–10 kHz, compared with 4.3 dB for Contour and 6.4 dB for Grain. A source-following envelope can still yield an unrelated fine waveform, a plausible mechanism for the reported artificial character. Both new candidates obtain all excitation from the source waveform.

## Evidence and limits

On 1.5 s excerpts deliberately low-passed at 3.1 kHz, highbrass retained −132.7 dBFS in the 6.2–10 kHz analysis bins. Contour and Grain produced wet signals at −53.8 and −52.2 dBFS there, versus −50.7 dBFS in the original. On held-out male speech the wet signals were **24–25 dB below** the original upper band. Either path can create genuine extension. Missing consonant detail remains difficult to recover. Similar band energy does not establish harmonic accuracy.

Music_8 at 1.58 s is a stress point. The native mixes added 10.6 dB (Contour) and 13.5 dB (Grain) at 6–10 kHz despite whole-clip 4–14 kHz lifts of about 4 dB. On held-out vintage_8 the whole-clip lifts were 8.2 and 7.2 dB. Check for exaggerated percussion and lifted noise. Voice_masc_3 and vintage_8 were reserved from candidate development. The earlier candidates and their original batch remain available for comparison. [Measurements](Result/BWE_TrebleIteration2/metrics.json)

| At 48 kHz | Nominal transport | Incremental stereo block time above dry |
|---|---:|---:|
| Contour | 16 samples / 0.33 ms | 4.62 ms per audio second |
| Grain | 120 samples / 2.50 ms | 3.03 ms per audio second |

The renderer compensates transport. Grain's offset search permits local time variation and the causal filters retain their group delay. Timing is the median of three Windows CLI runs on repeated music_8, excluding WAV I/O. Peak callback time and six-instance Apple Silicon performance remain unmeasured. Silent probes were exactly silent. Identical stereo channels and 73/1024-sample block renders agreed sample for sample. All 132 audition WAVs retained Raw channel count, frame count and sample rate, with 32-bit float output. Maximum observed sample magnitude was 1.635.

```powershell
cmake --build --preset windows-release --target LoudnessControlCLI
.\DSPTests\.venv\Scripts\python.exe DSPTests/inspect_treble_references.py
.\DSPTests\.venv\Scripts\python.exe DSPTests/compare_bandwidth.py treble-2
$cli = ".\build\cmake\windows\DSPTests\Release\LoudnessControlCLI.exe"
& $cli bass --mode treble-contour --input DSPTests/Raw/highbrass.wav --output DSPTests/Result/ContourExample.wav --mix true
& $cli bass --mode treble-grain --input DSPTests/Raw/piano.wav --output DSPTests/Result/GrainExample.wav --gain-db 6
```

The batch reads the archived saturation and detail solos for energy matching. The normal files always use the documented fixed gains. No reference audio is used at runtime.
