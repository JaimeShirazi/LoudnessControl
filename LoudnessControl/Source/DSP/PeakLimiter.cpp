#include "PeakLimiter.h"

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
    kernelNorm = 1.0;
    kernels[0].resize(tuning::peakTaps);
    kernels[1].resize(tuning::shortPeakTaps);
    for (auto& kernel : kernels)
    {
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
            for (auto& row : kernel) { row[p] /= sum; absSum += std::abs(row[p]); }
            kernelNorm = std::max(kernelNorm, absSum);
        }
    }
    for (auto& t : tiles) t.points.resize(static_cast<std::size_t>(size));
    ready.resize(static_cast<std::size_t>(size));
    reset();
}

void PeakLimiter::reset() noexcept
{
    for (auto& t : tiles)
    {
        t.peak = t.speed = 0.0; t.ceiling = infinity; t.bound = t.gain = 1.0;
        std::fill(t.points.begin(), t.points.end(), Point {});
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
        s.parts[ch] = { s.audio[ch] - right, right };
        t.peak = std::max(t.peak, std::abs(static_cast<double>(s.audio[ch])));
    }
    t.speed += input.limiterSpeed;
    if (++pos == size)
    {
        t.speed /= size;
        finishTile();
        ++index;
        auto& next = at(index);
        next.peak = next.speed = 0.0;
        next.ceiling = infinity;
        pos = 0;
    }
    return result;
}

PeakLimiter::Filtered PeakLimiter::filter(const Tile& tile, int ch, int posInTile,
                                          const Phases* weights, int length) const noexcept
{
    Filtered f;
    for (int i = 0; i < length; ++i)
    {
        const auto& part = tile.points[posInTile + i].parts[ch];
        const auto& h = weights[i];
        for (int p = 0; p < phases; ++p)
        {
            f.left[p]  += h[p] * part.left;
            f.right[p] += h[p] * part.right;
        }
    }
    return f;
}

void PeakLimiter::constrain(const std::vector<Phases>& kernel, Tile& previous, Tile& current, Tile& next) noexcept
{
    const double sharedCeiling = std::min(previous.ceiling, current.ceiling);
    const int taps = static_cast<int>(kernel.size());
    double crossingPeak = 0.0, interiorPeak = current.peak;
    for (int ch = 0; ch < channels; ++ch)
    {
        // The FIR can touch at most two tiles and three gain anchors. Splitting
        // the dot product by anchor accounts for peaks CREATED by changing gain.
        for (int end = 0; end < taps - 1; ++end)
        {
            const int old = taps - 1 - end;
            const auto a = filter(previous, ch, size - old, kernel.data(), old);
            const auto b = filter(current, ch, 0, kernel.data() + old, end + 1);
            for (int p = 0; p < phases; ++p)
            {
                const double left = a.left[p], mid = a.right[p] + b.left[p], right = b.right[p];
                // Maximum absolute sum for three independent gains in [0,1].
                const double bound = 0.5 * (std::abs(left) + std::abs(mid) + std::abs(right)
                                           + std::abs(left + mid + right));
                crossingPeak = std::max(crossingPeak, bound);
            }
        }
        if (current.peak * kernelNorm <= current.ceiling) continue;
        for (int start = 0; start <= size - taps; ++start)
        {
            const auto f = filter(current, ch, start, kernel.data(), taps);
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
    // The FIR L1 bound also covers every admissible gain envelope, including
    // when a neighbouring tile changes gain. Quiet material skips both banks.
    if (std::max(previous.peak, current.peak) * kernelNorm > std::min(previous.ceiling, current.ceiling))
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
                                               : static_cast<float>(s.parts[ch].left * left + s.parts[ch].right * right);
    }
}
}
