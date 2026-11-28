#pragma once

namespace loudness::dsp::tuning
{
// The leveller hop is two nominal tiles (144 samples at 48 kHz). The
// limiter uses at least peakTaps samples per tile so the FIR spans at most two.
inline constexpr double tileSeconds = 0.0015;
inline constexpr int localRadius = 3;               // seven hops of K-weighted power
inline constexpr double edgeToleranceLu = 8.0;     // preserve abrupt edits in the short estimate
// Period-synchronous power stabilises steady bass without lengthening lookahead.
inline constexpr double minCycleHz = 18.0, maxCycleHz = 220.0;
inline constexpr double cyclePeriodTolerance = 0.05;
inline constexpr double cycleAgreementLu = 1.5;
inline constexpr double cycleMatchRms = 0.15;      // tolerated waveform change across a period
inline constexpr double staleSeconds = 0.100;      // reseed on the next active phrase
inline constexpr double slowMemorySeconds = 0.400; // longest detector time constant
inline constexpr double fastCutSeconds = 0.001;
inline constexpr double slowCutSeconds = 0.220;
inline constexpr double fastLiftSeconds = 0.002;
inline constexpr double slowLiftSeconds = 0.800;
inline constexpr double estimatorFloorLufs = -120.0;
inline constexpr double automationSeconds = 0.012;
inline constexpr double bypassFadeSeconds = 0.005;
inline constexpr double historyHz = 60.0;
inline constexpr int meterHops = 8;

// Finite interpolation grid and reconstruction-filter variation. The reserve
// includes the 8x phase-grid allowance in BS.1770-5 Annex 2 and extra headroom
// for differences seen between independent interpolation filters in burst tests.
inline constexpr int peakPhases = 8;
inline constexpr int peakTaps = 128;
inline constexpr int shortPeakTaps = 32;           // also cover shorter meter reconstructions
inline constexpr double peakReserveDb = 0.50;
inline constexpr int limiterPreviewTiles = 3;
inline constexpr double slowLimiterReleaseSeconds = 0.240;
inline constexpr double emergencyReleaseSeconds = 0.020; // unannounced output-time ceiling edits
inline constexpr double clipBlendStart = 0.80;     // top fifth moves towards sample clipping

static_assert(peakTaps >= shortPeakTaps && shortPeakTaps >= 2 && peakTaps % 2 == 0 && shortPeakTaps % 2 == 0);
static_assert(peakPhases >= 2 && localRadius >= 1 && meterHops >= 1 && limiterPreviewTiles >= 0);
static_assert(clipBlendStart >= 0.0 && clipBlendStart < 1.0 && peakReserveDb >= 0.0);
}
