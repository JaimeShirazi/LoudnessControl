#include "PeakLimiter.h"
#include "PerformanceTrace.h"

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
    pending.resize(size);
    positions.resize(size);
    for (int group = 0; group < groups; ++group)
    {
        const int first = group * size / groups, end = (group + 1) * size / groups;
        for (int i = first; i < end; ++i)
            positions[i] = { static_cast<double>(i)/size, static_cast<double>(i-first)/(end-first),
                             group, i+1 == end };
    }
    const auto amount = [&](double seconds) { return -std::expm1(-tileSeconds / (groups * seconds)); };
    shortResponse = { amount(tuning::crestRelease2), amount(tuning::bodyAttack2), amount(tuning::bodyRelease2) };
    longResponse = { amount(tuning::crestRelease7), amount(tuning::bodyAttack7), amount(tuning::bodyRelease7) };
    // Fractional-delay, Blackman-windowed sinc. Each phase has unity DC gain.
    kernels[0].weights.resize(tuning::peakTaps);
    kernels[1].weights.resize(tuning::shortPeakTaps);
    for (auto& bank : kernels)
    {
        auto& kernel = bank.weights;
        bank.norm = 1.0;
        bank.stepNorm = 0.0;
        const int taps = static_cast<int>(kernel.size());
        for (int p = 0; p < phases; ++p)
        {
            const double fraction = static_cast<double>(p + 1) / tuning::peakPhases;
            double sum = 0.0, absSum = 0.0;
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
            }
            bank.norm = std::max(bank.norm, absSum);
            // Subtract a convex mix of the two centre samples. The remainder
            // has zero DC. Summation by parts bounds its output by the largest
            // adjacent step times the L1 norm of its cumulative coefficients.
            const int centre = taps / 2 - 1;
            double prefix = 0.0, norm = 0.0;
            for (int j = 0; j < taps - 1; ++j)
            {
                prefix += kernel[j][p];
                const double reference = j < centre ? 0.0 : j == centre ? std::clamp(prefix, 0.0, 1.0) : 1.0;
                norm += std::abs(prefix - reference);
            }
            bank.stepNorm = std::max(bank.stepNorm, norm);
        }
    }
    for (auto& t : tiles)
    {
        t.points.resize(static_cast<std::size_t>(size));
        for (auto& parts : t.parts) parts.resize(static_cast<std::size_t>(size));
    }
    for (auto& scan : scans)
        scan.slices.resize(static_cast<std::size_t>((size + tuning::limiterSliceSamples - 1) / tuning::limiterSliceSamples));
    ready.resize(static_cast<std::size_t>(size));
    reset();
}

void PeakLimiter::reset() noexcept
{
    for (auto& t : tiles)
    {
        t.peak = t.speed = t.independence = t.maxStep = 0.0; t.ceiling = infinity;
        t.channelPeak = {}; t.bound = t.gain = t.applied = { 1.0, 1.0 }; t.linkedGain = 1.0;
        std::fill(t.points.begin(), t.points.end(), Output {});
        for (auto& parts : t.parts) std::fill(parts.begin(), parts.end(), Shares {});
    }
    std::fill(ready.begin(), ready.end(), Output {});
    for (auto& scan : scans)
    {
        scan.crossingPeak = scan.insidePeak = {};
        scan.skippedCross = scan.skippedInside = 0.0;
    }
    bulk = false;
    bulkEnd = index = 0; pos = 0;
    std::fill(pending.begin(), pending.end(), AudioPoint {});
    depthAnchors = {};
    demand = previousDemand = {};
    crest = body = {};
    envelopeEnabled.set(0.0, 1, true);
}

void PeakLimiter::observe(const AudioPoint& input, int node, bool groupEnd) noexcept
{
    if (input.ceiling > 0.0f)
    {
        const double ceiling = input.ceiling * reserve;
        for (int ch = 0; ch < channels; ++ch)
            demand[ch] = std::max(demand[ch], 1.0 - safeGain(std::abs(input.audio[ch]), ceiling));
    }
    if (!groupEnd) return;

    // The two surrounding anchors see every crest in their common interval.
    // Isolated excursions charge the fast envelope. Repeated ones build a
    // slower floor and avoid recovering on every bass cycle or drum hit.
    const double speed = input.limiterSpeed;
    const auto blend = [speed](double a, double b) { return a + speed*(b-a); };
    const double fall = blend(shortResponse.crest, longResponse.crest);
    const double attack = blend(shortResponse.attack, longResponse.attack);
    const double release = blend(shortResponse.release, longResponse.release);
    const double left = std::max(previousDemand[0], demand[0]);
    const double right = std::max(previousDemand[1], demand[1]);
    const Depth required { left, right, std::max(left, right) };
    for (int lane = 0; lane < 3; ++lane)
    {
        crest[lane] = std::max(required[lane], crest[lane]*(1.0-fall));
        body[lane] += (crest[lane] > body[lane] ? attack : release)*(crest[lane]-body[lane]);
        // Leave part of a long-response event to the broader preview ramp.
        depthAnchors[node][lane] = (1.0-tuning::broadPreviewShare7*speed)*std::max(crest[lane], body[lane]);
    }
    previousDemand = demand;
    demand = {};
}

PeakLimiter::Output PeakLimiter::push(const AudioPoint& incoming) noexcept
{
    if (pos == 0) bulk = index < bulkEnd;
    const Output result = ready[pos];
    auto& t = at(index);
    auto& s = t.points[pos];
    const auto& location = positions[pos];
    const int node = static_cast<int>(index % 2)*groups + location.group;
    observe(incoming, node, location.last);
    const auto& leftDepth = depthAnchors[(node + groups) % (2*groups)];
    const auto& rightDepth = depthAnchors[(node + groups + 1) % (2*groups)];
    const auto& input = pending[pos];
    const bool enabled = input.ceiling > 0.0f;
    if (enabled) t.ceiling = std::min(t.ceiling, input.ceiling * reserve);
    envelopeEnabled.set(enabled ? 1.0 : 0.0, fadeSamples);
    const double mix = envelopeEnabled.next();
    s.before = input.audio;
    s.history = input.history;
    s.independence = input.stereoIndependence;
    for (int ch = 0; ch < channels; ++ch)
    {
        const double left = leftDepth[2] + s.independence*(leftDepth[ch]-leftDepth[2]);
        const double rightDepthCh = rightDepth[2] + s.independence*(rightDepth[ch]-rightDepth[2]);
        const double depth = left + location.groupFraction*(rightDepthCh-left);
        s.audio[ch] = static_cast<float>(input.audio[ch] * (1.0 - mix*depth));
        const double right = s.audio[ch] * location.tileFraction;
        t.parts[ch][pos] = { s.audio[ch] - right, right };
        if (pos > 0)
            t.maxStep = std::max(t.maxStep, std::abs(static_cast<double>(s.audio[ch]) - t.points[pos - 1].audio[ch]));
        t.channelPeak[ch] = std::max(t.channelPeak[ch], std::abs(static_cast<double>(s.audio[ch])));
        t.peak = std::max(t.peak, t.channelPeak[ch]);
    }
    t.speed += input.limiterSpeed;
    pending[pos] = incoming;
    t.independence += s.independence;
    ++pos;
    if (pos == size || (!bulk && pos % tuning::limiterSliceSamples == 0))
        scanSlice(bulk ? 0 : ((pos - 1) / tuning::limiterSliceSamples) * tuning::limiterSliceSamples, pos);
    if (pos == size)
    {
        t.speed /= size;
        t.independence /= size;
        finishTile();
        ++index;
        auto& next = at(index);
        next.peak = next.speed = next.independence = next.maxStep = 0.0;
        next.channelPeak = {};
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

void PeakLimiter::scanSlice(int first, int last) noexcept
{
   #if LOUDNESS_PROFILE
    profile::Stage stage { &profile::Callback::limiterUs };
   #endif
    const auto& previous = at(index - 1);
    const auto& current = at(index);
    const double sharedCeiling = std::min(previous.ceiling, current.ceiling);
    const double peak = std::max(previous.peak, current.peak);
    double step = std::max(previous.maxStep, current.maxStep);
    for (int ch = 0; ch < channels; ++ch)
        step = std::max(step, std::abs(static_cast<double>(current.points.front().audio[ch])
                                      - previous.points.back().audio[ch]));
    for (std::size_t k = 0; k < kernels.size(); ++k)
    {
        auto& scan = scans[k];
        const auto& bank = kernels[k];
        const int boundary = static_cast<int>(bank.weights.size()) - 1;
        // Every possible gain is in [0,1] and its adjacent change <= 1/size.
        // These bounds also hold for the split-anchor maximisation in measure().
        const auto upper = [&](double amplitude, double delta)
        {
            return (1.0 + 1.0e-12) * std::min(amplitude * bank.norm,
                amplitude + bank.stepNorm * (delta + amplitude / size));
        };
        const double cross = first < boundary ? upper(peak, step) : 0.0;
        const double inside = last > boundary ? upper(current.peak, current.maxStep) : 0.0;
        const bool checkCross = cross > sharedCeiling, checkInside = inside > current.ceiling;
        auto& proof = scan.slices[static_cast<std::size_t>(first / tuning::limiterSliceSamples)];
        proof = { checkCross ? 0.0 : cross, checkInside ? 0.0 : inside };
        scan.skippedCross = std::max(scan.skippedCross, proof.skippedCross);
        scan.skippedInside = std::max(scan.skippedInside, proof.skippedInside);
        if (checkCross || checkInside)
            measure(bank, scan, previous, current, first, last, checkCross, checkInside);
    }
}

void PeakLimiter::measure(const Kernel& bank, Scan& scan, const Tile& previous, const Tile& current,
                          int first, int last, bool crossing, bool inside) noexcept
{
    const auto& kernel = bank.weights;
    const int taps = static_cast<int>(kernel.size());
   #if LOUDNESS_PROFILE
    if (profile::active)
    {
        const int cross = crossing ? std::max(0, std::min(last, taps - 1) - first) : 0;
        const int inner = inside ? std::max(0, last - std::max(first, taps - 1)) : 0;
        auto& windows = &bank == &kernels[0] ? profile::active->longWindows : profile::active->shortWindows;
        windows += static_cast<unsigned>(cross + inner);
    }
   #endif
    for (int ch = 0; ch < channels; ++ch)
    {
        auto& crossingPeak = scan.crossingPeak[ch];
        auto& insidePeak = scan.insidePeak[ch];
        // The FIR can touch at most two tiles and three gain anchors. Splitting
        // the dot product by anchor accounts for peaks CREATED by changing gain.
        const auto* oldParts = previous.parts[ch].data();
        const auto* newParts = current.parts[ch].data();
        for (int end = first; crossing && end < std::min(last, taps - 1); ++end)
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
        if (!inside) continue;
        for (int start = std::max(0, first - taps + 1); start <= last - taps; ++start)
        {
            const auto f = filter(newParts + start, kernel.data(), taps);
            for (int p = 0; p < phases; ++p)
            {
                const double left = f.left[p], right = f.right[p];
                insidePeak = std::max({ insidePeak, std::abs(left), std::abs(right), std::abs(left + right) });
            }
        }
    }
}

void PeakLimiter::applyBounds(Tile& previous, Tile& current, Tile& next) noexcept
{
    const double sharedCeiling = std::min(previous.ceiling, current.ceiling);
    for (std::size_t k = 0; k < scans.size(); ++k)
    {
        auto& scan = scans[k];
        if (scan.skippedCross > sharedCeiling || scan.skippedInside > current.ceiling)
        {
            // A stricter ceiling arrived after a slice was checked (including
            // enable automation). Never use an earlier, now insufficient proof.
            for (std::size_t j = 0; j < scan.slices.size(); ++j)
            {
                const auto& proof = scan.slices[j];
                const bool crossing = proof.skippedCross > sharedCeiling;
                const bool inside = proof.skippedInside > current.ceiling;
                if (crossing || inside)
                {
                    const int first = static_cast<int>(j) * tuning::limiterSliceSamples;
                    measure(kernels[k], scan, previous, current, first,
                            std::min(size, first + tuning::limiterSliceSamples), crossing, inside);
                }
            }
        }
        for (int ch = 0; ch < channels; ++ch)
        {
            const double across = safeGain(scan.crossingPeak[ch], sharedCeiling);
            const double both = std::min(across, safeGain(std::max(scan.insidePeak[ch], current.channelPeak[ch]), current.ceiling));
            previous.bound[ch] = std::min(previous.bound[ch], across);
            current.bound[ch] = std::min(current.bound[ch], both);
            next.bound[ch] = std::min(next.bound[ch], both);
        }
        scan.crossingPeak = scan.insidePeak = {};
        scan.skippedCross = scan.skippedInside = 0.0;
    }
}

void PeakLimiter::finishTile() noexcept
{
   #if LOUDNESS_PROFILE
    profile::Stage stage { &profile::Callback::limiterUs };
    if (profile::active) ++profile::active->tiles;
   #endif
    auto& next = at(index + 1);
    next.bound.fill(1.0);
    applyBounds(at(index - 1), at(index), next);
    // One preview tile was already used to establish the short gain anchors.
    constexpr int remainingPreview = tuning::limiterPreviewTiles - 1;
    const auto final = index - 1 - remainingPreview;
    if (final < 0) return;
    auto& t = at(final);
    Pair allowed = t.bound;
    const double span = 1.0 + remainingPreview * t.speed;
    for (int ahead = 1; ahead < span; ++ahead)
    {
        const double influence = 1.0 - ahead / span;
        for (int ch = 0; ch < channels; ++ch)
            allowed[ch] = std::min(allowed[ch], 1.0 - influence * (1.0 - at(final + ahead).bound[ch]));
    }
    double tau = tuning::guardRelease2 + t.speed*(tuning::guardRelease7-tuning::guardRelease2);
    if (t.ceiling == infinity) tau = std::min(tau, tuning::automationSeconds / 3.0);
    const double recovery = tau > 0.0 ? -std::expm1(-tileSeconds / tau) : 1.0;
    const auto released = [recovery](double bound, double last)
    {
        const double g = bound <= last ? bound : std::min(bound, last + recovery * (bound - last));
        return bound == 1.0 && 1.0-g < 1.0e-12 ? 1.0 : g;
    };
    const auto& previous = at(final - 1);
    t.linkedGain = released(std::min(allowed[0], allowed[1]), final == 0 ? 1.0 : previous.linkedGain);
    for (int ch = 0; ch < channels; ++ch)
    {
        t.gain[ch] = released(allowed[ch], final == 0 ? 1.0 : previous.gain[ch]);
        // Blend safe anchors before interpolation. Both obey this channel's
        // reconstruction bounds even when independence changes between tiles.
        t.applied[ch] = (1.0-t.independence)*t.linkedGain + t.independence*t.gain[ch];
    }
    if (final > 0) render(final - 1);
}

void PeakLimiter::render(std::int64_t n) noexcept
{
    const auto& t = at(n);
    const auto& next = at(n + 1);
    if (t.applied[0] == 1.0 && next.applied[0] == 1.0
        && (channels == 1 || (t.applied[1] == 1.0 && next.applied[1] == 1.0)))
    {
        std::copy(t.points.begin(), t.points.end(), ready.begin());
        return;
    }
    for (int i = 0; i < size; ++i)
    {
        const auto& s = t.points[i];
        ready[i].before = s.before;
        ready[i].history = s.history;
        ready[i].independence = s.independence;
        for (int ch = 0; ch < channels; ++ch)
        {
            const double left = t.applied[ch], right = next.applied[ch];
            ready[i].audio[ch] = left == right ? static_cast<float>(s.audio[ch] * left)
                                               : static_cast<float>(t.parts[ch][i].left * left + t.parts[ch][i].right * right);
        }
    }
}
}
