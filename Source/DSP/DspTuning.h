#pragma once

namespace loudness::dsp::tuning
{
// Independent clocks: the leveller can use a shorter hop than the limiter.
inline constexpr double tileSeconds = 0.0015;
inline constexpr double controlHopSeconds = 0.0015;
inline constexpr int pastHops = 6, previewHops = 2;
inline constexpr double onsetConfirmSeconds = 0.022;
inline constexpr double onsetStableLu = 1.5;
inline constexpr double onsetCrestDb = 9.0;          // cold positive-gain headroom above target
inline constexpr double maxForecastLu = 6.0;        // extrapolate only confirmed rises
inline constexpr double edgeToleranceLu = 8.0;     // preserve abrupt edits in the short estimate
// Period-synchronous power stabilises steady bass without lengthening lookahead.
inline constexpr double minCycleHz = 18.0, maxCycleHz = 220.0;
inline constexpr double cyclePeriodTolerance = 0.05;
inline constexpr double cycleAgreementLu = 1.5;
inline constexpr double cycleMatchRms = 0.15;      // tolerated waveform change across a period
inline constexpr double staleSeconds = 0.100;      // reseed on the next active phrase
inline constexpr double slowEdgeShare = 0.35;      // prompt share of large residual errors at slow speeds
inline constexpr double slowMemorySeconds = 0.250; // longest detector time constant
inline constexpr double fastCutSeconds = 0.00045;
inline constexpr double slowCutSeconds = 0.220;
inline constexpr double fastLiftSeconds = 0.00075;
inline constexpr double slowLiftSeconds = 0.800;
inline constexpr double quietFloorLufs = -100.0; // full negative Silence Compress, attenuation only
inline constexpr bool enableBandwidthExtension = true; // independent of spectral EQ and its level match
inline constexpr double estimatorFloorLufs = -120.0;
inline constexpr double automationSeconds = 0.012;
inline constexpr double bypassFadeSeconds = 0.005;
inline constexpr double historyHz = 60.0;
inline constexpr int meterHops = 16;

inline constexpr int auditoryBands = 12;
inline constexpr double spectrumSeconds = 0.022, spectrumUpdateSeconds = 0.006;
inline constexpr double spectralAttackSeconds = 0.022, spectralReleaseSeconds = 0.030;
inline constexpr double spectralReferenceSeconds = 1.5;
inline constexpr double spectralWeight = 0.60, binauralWeight = 0.50;
inline constexpr double spectralDeadbandDb = 0.12, spectralLimitDb = 2.0;

namespace balanceV10
{
inline constexpr double slowTiming = 0.20, fastTiming = 0.80;
// Together these reach 70% at full Speed, Tonal and compression masking.
inline constexpr double speedSmoothing = 0.14, amountSmoothing = 0.09, compressionSmoothing = 0.07;
inline constexpr double compressionContextSeconds = 0.028, fullMaskDb = 6.0;
inline constexpr double baselineSeconds = 0.125;
inline constexpr double maximumFastCutDb = 4.0;
inline constexpr double bodyLiftKneeDb = 4.0, bodyLiftAboveKnee = 0.48;
inline constexpr double levelMatchSeconds = 0.190;
inline constexpr double crestAllowanceDb = 1.6, crestMemorySeconds = 0.036, crestRecoverySeconds = 0.012;
}

// Finite interpolation grid and reconstruction-filter variation. The reserve
// includes the 8x phase-grid allowance in BS.1770-5 Annex 2 and extra headroom
// for differences seen between independent interpolation filters in burst tests.
inline constexpr int limiterSliceSamples = 16;    // distribute reconstruction within a tile
static_assert(limiterSliceSamples > 0);
inline constexpr int peakPhases = 8;
inline constexpr int peakTaps = 128;
inline constexpr int shortPeakTaps = 32;           // also cover shorter meter reconstructions
inline constexpr double peakReserveDb = 0.50;
inline constexpr int limiterPreviewTiles = 3;
// Speed endpoints correspond to the short (2) and sustained (7) reference responses.
inline constexpr int limiterGroups = 8;           // control intervals per true-peak tile
inline constexpr double crestRelease2 = 0.00045, crestRelease7 = 0.0035;
inline constexpr double bodyAttack2 = 0.008, bodyAttack7 = 0.005;
inline constexpr double bodyRelease2 = 0.024, bodyRelease7 = 0.055;
inline constexpr double broadPreviewShare7 = 0.25;
inline constexpr double guardRelease2 = 0.002, guardRelease7 = 0.032;
inline constexpr double emergencyReleaseSeconds = 0.020; // unannounced output-time ceiling edits

static_assert(peakTaps >= shortPeakTaps && shortPeakTaps >= 2 && peakTaps % 2 == 0 && shortPeakTaps % 2 == 0);
static_assert(peakPhases >= 2 && pastHops >= previewHops && previewHops >= 1 && meterHops >= 1 && limiterPreviewTiles >= 0);
static_assert(auditoryBands >= 2 && spectrumSeconds > 0.0 && spectrumUpdateSeconds > 0.0);
static_assert(spectralAttackSeconds > 0.0 && spectralReleaseSeconds > 0.0 && spectralReferenceSeconds > 0.0);
static_assert(onsetStableLu > 0.0 && spectralLimitDb >= 0.0 && spectralDeadbandDb >= 0.0);
static_assert(limiterPreviewTiles >= 1 && peakTaps >= limiterGroups && peakReserveDb >= 0.0);
}
