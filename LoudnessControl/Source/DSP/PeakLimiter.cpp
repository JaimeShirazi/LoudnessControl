#include "PeakLimiter.h"

#if defined(__AVX__) && !defined(LOUDNESS_SCALAR_FIR)
 #include <immintrin.h>
#elif (defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)) && !defined(LOUDNESS_SCALAR_FIR)
 #include <emmintrin.h>
#elif defined(__aarch64__) && !defined(LOUDNESS_SCALAR_FIR)
 #include <arm_neon.h>
#endif

namespace loudness::dsp
{
namespace
{
constexpr double pi = 3.14159265358979323846;
constexpr double infinity = std::numeric_limits<double>::infinity();

double safeGain(double peak, double ceiling) noexcept
{
    return peak > ceiling ? ceiling / peak : 1.0;
}
}

void PeakLimiter::prepare(double rate, int channelCount, int tileSamples)
{
    size = tileSamples;
    channels = channelCount;
    tileSeconds = size / rate;
    reserve = fromDb(-tuning::peakReserveDb);
    fadeSamples = std::max(1, static_cast<int>(std::lround(rate * tuning::automationSeconds)));
    // Fractional-delay, Blackman-windowed sinc. Each phase has unity DC gain.
    kernels[0].weights.resize(tuning::peakTaps);
    kernels[1].weights.resize(tuning::shortPeakTaps);
    for (auto& bank : kernels)
    {
        auto& kernel = bank.weights;
        bank.norm = 1.0;
        bank.distanceNorm = 0.0;
        const int taps = static_cast<int>(kernel.size());
        for (int p = 0; p < phases; ++p)
        {
            const double fraction = static_cast<double>(p + 1) / tuning::peakPhases;
            double sum = 0.0, absSum = 0.0, distanceSum = 0.0;
            for (int j = 0; j < taps; ++j)
            {
                const double d = j - (taps / 2 - 1 + fraction);
                const double a = 2.0 * pi * d / taps;
                const double window = 0.42 + 0.5 * std::cos(a) + 0.08 * std::cos(2.0 * a);
                kernel[j][p] = window * std::sin(pi * d) / (pi * d);
                sum += kernel[j][p];
            }
            for (int j = 0; j < taps; ++j)
            {
                auto& w = kernel[j][p];
                w /= sum;
                absSum += std::abs(w);
                distanceSum += std::abs(w) * std::abs(j - (taps / 2 - 1));
            }
            bank.norm = std::max(bank.norm, absSum);
            bank.distanceNorm = std::max(bank.distanceNorm, distanceSum);
        }
    }
    for (auto& t : tiles)
    {
        t.points.resize(static_cast<std::size_t>(size));
        for (auto& parts : t.parts) parts.resize(static_cast<std::size_t>(size));
    }
    ready.resize(static_cast<std::size_t>(size));
    reset();
}

void PeakLimiter::reset() noexcept
{
    for (auto& t : tiles)
    {
        t.peak = t.speed = t.maxStep = 0.0; t.ceiling = infinity; t.bound = t.gain = 1.0;
        std::fill(t.points.begin(), t.points.end(), Point {});
        for (auto& parts : t.parts) std::fill(parts.begin(), parts.end(), Shares {});
    }
    std::fill(ready.begin(), ready.end(), Output {});
    index = 0; pos = 0; lastCeiling = 1.0;
    clipEnabled.set(0.0, 1, true);
}

PeakLimiter::Output PeakLimiter::push(const AudioPoint& input) noexcept
{
    const Output result = ready[pos];
    auto& t = at(index);
    auto& s = t.points[pos];
    const bool enabled = input.ceiling > 0.0f;
    if (enabled)
    {
        lastCeiling = input.ceiling * reserve;
        t.ceiling = std::min(t.ceiling, lastCeiling);
    }
    clipEnabled.set(enabled ? 1.0 : 0.0, fadeSamples);
    const double x = std::clamp((input.limiterSpeed - tuning::clipBlendStart)
                              / (1.0 - tuning::clipBlendStart), 0.0, 1.0);
    const double mix = clipEnabled.next() * x * x * (3.0 - 2.0*x);
    const double peak = std::max(std::abs(input.audio[0]), std::abs(input.audio[1]));
    s.preLimiterPeak = static_cast<float>(peak);
    const double gain = (1.0 - mix) + mix * safeGain(peak, lastCeiling);
    const double u = static_cast<double>(pos) / size;
    for (int ch = 0; ch < channels; ++ch)
    {
        s.audio[ch] = static_cast<float>(input.audio[ch] * gain);
        const double right = s.audio[ch] * u;
        t.parts[ch][pos] = { s.audio[ch] - right, right };
        if (pos > 0)
            t.maxStep = std::max(t.maxStep, std::abs(static_cast<double>(s.audio[ch]) - t.points[pos - 1].audio[ch]));
        t.peak = std::max(t.peak, std::abs(static_cast<double>(s.audio[ch])));
    }
    t.speed += input.limiterSpeed;
    if (++pos == size)
    {
        t.speed /= size;
        finishTile();
        ++index;
        auto& next = at(index);
        next.peak = next.speed = next.maxStep = 0.0;
        next.ceiling = infinity;
        pos = 0;
    }
    return result;
}

PeakLimiter::Filtered PeakLimiter::filter(const Shares* parts, const Phases* weights, int length) const noexcept
{
    Filtered f;
    // Accumulate independent phases in SIMD lanes, retaining the original
    // double precision and tap order. No CPU-specific flags are required.
#if !defined(LOUDNESS_SCALAR_FIR) && (defined(__AVX__) || defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2) || defined(__aarch64__))
    #if defined(__AVX__)
        using Vec = __m256d;
        constexpr int lanes = 4;
        #define LC_ZERO() _mm256_setzero_pd()
        #define LC_LOAD(p) _mm256_loadu_pd(p)
        #define LC_SPLAT(x) _mm256_set1_pd(x)
        #define LC_ADD(a,b) _mm256_add_pd(a,b)
        #define LC_MUL(a,b) _mm256_mul_pd(a,b)
        #define LC_STORE(p,v) _mm256_storeu_pd(p,v)
    #elif defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
        using Vec = __m128d;
        constexpr int lanes = 2;
        #define LC_ZERO() _mm_setzero_pd()
        #define LC_LOAD(p) _mm_loadu_pd(p)
        #define LC_SPLAT(x) _mm_set1_pd(x)
        #define LC_ADD(a,b) _mm_add_pd(a,b)
        #define LC_MUL(a,b) _mm_mul_pd(a,b)
        #define LC_STORE(p,v) _mm_storeu_pd(p,v)
    #else
        using Vec = float64x2_t;
        constexpr int lanes = 2;
        #define LC_ZERO() vdupq_n_f64(0.0)
        #define LC_LOAD(p) vld1q_f64(p)
        #define LC_SPLAT(x) vdupq_n_f64(x)
        #define LC_ADD(a,b) vaddq_f64(a,b)
        #define LC_MUL(a,b) vmulq_f64(a,b)
        #define LC_STORE(p,v) vst1q_f64(p,v)
    #endif
    constexpr int vectors = paddedPhases / lanes;
    static_assert(paddedPhases == 8, "Update the unrolled FIR when changing phase count");
    Vec left[vectors], right[vectors];
    for (int v = 0; v < vectors; ++v) left[v] = right[v] = LC_ZERO();
    for (int i = 0; i < length; ++i)
    {
        const auto l = LC_SPLAT(parts[i].left), r = LC_SPLAT(parts[i].right);
        const auto* h = weights[i].data();
        #define LC_ACCUM(v) { const auto w = LC_LOAD(h + (v) * lanes); \
            left[v] = LC_ADD(left[v], LC_MUL(w, l)); \
            right[v] = LC_ADD(right[v], LC_MUL(w, r)); }
        LC_ACCUM(0)
        LC_ACCUM(1)
        if constexpr (vectors == 4)
        {
            LC_ACCUM(2)
            LC_ACCUM(3)
        }
        #undef LC_ACCUM
    }
    for (int v = 0; v < vectors; ++v)
    {
        LC_STORE(f.left.data() + v * lanes, left[v]);
        LC_STORE(f.right.data() + v * lanes, right[v]);
    }
    #undef LC_ZERO
    #undef LC_LOAD
    #undef LC_SPLAT
    #undef LC_ADD
    #undef LC_MUL
    #undef LC_STORE
#else
    auto* left = f.left.data();
    auto* right = f.right.data();
    for (int i = 0; i < length; ++i)
    {
        const auto* h = weights[i].data();
        for (int p = 0; p < phases; ++p)
        {
            left[p] += h[p] * parts[i].left;
            right[p] += h[p] * parts[i].right;
        }
    }
#endif
    return f;
}

void PeakLimiter::constrain(const Kernel& bank, Tile& previous, Tile& current, Tile& next) noexcept
{
    const auto& kernel = bank.weights;
    const double sharedCeiling = std::min(previous.ceiling, current.ceiling);
    const int taps = static_cast<int>(kernel.size());
    const double peak = std::max(previous.peak, current.peak);
    double step = std::max(previous.maxStep, current.maxStep);
    for (int ch = 0; ch < channels; ++ch)
        step = std::max(step, std::abs(static_cast<double>(current.points.front().audio[ch])
                                    - previous.points.back().audio[ch]));
    // A gain envelope has adjacent gain changes <= 1/size, even across
    // a tile boundary. For a unity-DC FIR, |FIR(y)| <= peak + distanceNorm
    // * max adjacent |y[n]-y[n-1]|. This is a second conservative skip
    // test, particularly useful for smooth signals that fail the L1 test.
    // Small margin keeps floating-point rounding away from the threshold.
    const auto needsFilter = [&](double amplitude, double maxStep, double ceiling)
    {
        constexpr double margin = 1.0 + 1.0e-12;
        return std::min(amplitude * bank.norm,
                        amplitude + bank.distanceNorm * (maxStep + amplitude / size)) * margin > ceiling;
    };
    const bool checkCrossing = needsFilter(peak, step, sharedCeiling);
    const bool checkInterior = needsFilter(current.peak, current.maxStep, current.ceiling);
    if (!checkCrossing && !checkInterior) return;
    double crossingPeak = 0.0, interiorPeak = current.peak;
    for (int ch = 0; ch < channels; ++ch)
    {
        // The FIR can touch at most two tiles and three gain anchors. Splitting
        // the dot product by anchor accounts for peaks CREATED by changing gain.
        const auto* oldParts = previous.parts[ch].data();
        const auto* newParts = current.parts[ch].data();
        for (int end = 0; checkCrossing && end < taps - 1; ++end)
        {
            const int old = taps - 1 - end;
            const auto a = filter(oldParts + size - old, kernel.data(), old);
            const auto b = filter(newParts, kernel.data() + old, end + 1);
            for (int p = 0; p < phases; ++p)
            {
                const double left = a.left[p], mid = a.right[p] + b.left[p], right = b.right[p];
                // Maximum absolute sum for three independent gains in [0,1].
                const double bound = 0.5 * (std::abs(left) + std::abs(mid) + std::abs(right)
                                           + std::abs(left + mid + right));
                crossingPeak = std::max(crossingPeak, bound);
            }
        }
        if (!checkInterior) continue;
        for (int start = 0; start <= size - taps; ++start)
        {
            const auto f = filter(newParts + start, kernel.data(), taps);
            for (int p = 0; p < phases; ++p)
            {
                const double left = f.left[p], right = f.right[p];
                interiorPeak = std::max({ interiorPeak, std::abs(left), std::abs(right), std::abs(left + right) });
            }
        }
    }
    const double across = safeGain(crossingPeak, sharedCeiling);
    const double both = std::min(across, safeGain(interiorPeak, current.ceiling));
    previous.bound = std::min(previous.bound, across);
    current.bound  = std::min(current.bound, both);
    next.bound     = std::min(next.bound, both);
}

void PeakLimiter::finishTile() noexcept
{
    auto& next = at(index + 1);
    next.bound = 1.0;
    auto& previous = at(index - 1);
    auto& current = at(index);
    // Skip disabled tiles; each bank separately checks conservative bounds
    // before evaluating any reconstructed phases.
    if (std::min(previous.ceiling, current.ceiling) != infinity)
        for (const auto& kernel : kernels) constrain(kernel, previous, current, next);
    // Future FIR support is now complete for index-1. The extra preview is
    // exclusively for smoother limiting; it never changes reported latency.
    const auto final = index - 1 - tuning::limiterPreviewTiles;
    if (final < 0) return;
    auto& t = at(final);
    const double slow = std::clamp(1.0 - t.speed, 0.0, 1.0);
    double allowed = t.bound;
    const double span = 1.0 + tuning::limiterPreviewTiles * slow;
    for (int ahead = 1; ahead < span; ++ahead)
    {
        const double influence = 1.0 - ahead / span;
        allowed = std::min(allowed, 1.0 - influence * (1.0 - at(final + ahead).bound));
    }
    double tau = tileSeconds * std::expm1(slow * std::log1p(tuning::slowLimiterReleaseSeconds / tileSeconds));
    if (t.ceiling == infinity) tau = std::min(tau, tuning::automationSeconds / 3.0);
    const double last = final == 0 ? 1.0 : at(final - 1).gain;
    const double recovery = tau > 0.0 ? -std::expm1(-tileSeconds / tau) : 1.0;
    t.gain = allowed <= last ? allowed : std::min(allowed, last + recovery * (allowed - last));
    if (allowed == 1.0 && 1.0 - t.gain < 1.0e-12) t.gain = 1.0;
    if (final > 0) render(final - 1);
}

void PeakLimiter::render(std::int64_t n) noexcept
{
    const auto& t = at(n);
    const double left = t.gain, right = at(n + 1).gain;
    for (int i = 0; i < size; ++i)
    {
        const auto& s = t.points[i];
        ready[i].preLimiterPeak = s.preLimiterPeak;
        for (int ch = 0; ch < channels; ++ch)
            ready[i].audio[ch] = left == right ? static_cast<float>(s.audio[ch] * left)
                                               : static_cast<float>(t.parts[ch][i].left * left + t.parts[ch][i].right * right);
    }
}
}
