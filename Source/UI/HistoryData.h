#pragma once

#include "../DSP/HistoryQueue.h"
#include "../DSP/DspTuning.h"
#include <algorithm>
#include <cmath>
#include <deque>

namespace loudness::ui::history
{
// Display geometry and presentation timing. Signal measurements arrive from the DSP.
using Sample = dsp::HistorySample;

inline Sample interpolate(const Sample& a, const Sample& b, double t) noexcept
{
    const auto mix = [t](float x, float y)
    {
        return static_cast<float>(x + (static_cast<double>(y) - x) * t);
    };
    return { a.time + (b.time - a.time) * t,
             mix(a.beforeCompression, b.beforeCompression), mix(a.afterCompression, b.afterCompression),
             mix(a.output, b.output), b.limiterReductionDb, mix(a.silenceMix, b.silenceMix),
             mix(a.pregainMix, b.pregainMix), a.programmePresent || b.programmePresent, false,
             mix(a.afterRegularCompression, b.afterRegularCompression), b.deltaMonitoring,
             mix(a.beforeTonal, b.beforeTonal), mix(a.afterTonal, b.afterTonal) };
}

// Split a linearly interpolated segment exactly where correction changes sign.
// Each emitted segment is entirely upward, downward, or uncorrected.
// This prevents self-intersecting fill polygons and overlapping base fills.
template <typename Callback>
void splitAtCorrectionCrossing(const Sample& a, const Sample& b, Callback&& callback)
{
    const double da = static_cast<double>(a.afterCompression) - a.beforeCompression;
    const double db = static_cast<double>(b.afterCompression) - b.beforeCompression;
    if ((da < 0.0 && db > 0.0) || (da > 0.0 && db < 0.0))
    {
        auto crossing = interpolate(a, b, da / (da - db));
        crossing.afterCompression = crossing.beforeCompression;
        callback(a, crossing);
        callback(crossing, b);
    }
    else
        callback(a, b);
}

struct EdgeOffsets
{
    float downward, upward, silenceCut, silenceLift;
    float tonal, bandwidth;
    float cutTotal() const noexcept { return downward + silenceCut; }
    float tonalCutEdge() const noexcept { return cutTotal() + std::max(0.0f, -tonal); }
    float tonalLiftEdge() const noexcept { return std::max(0.0f, tonal); }
    float bandwidthCutEdge() const noexcept { return tonalCutEdge() + std::max(0.0f, -bandwidth); }
    float bandwidthLiftEdge() const noexcept { return tonalLiftEdge() + std::max(0.0f, bandwidth); }
    float upwardEdge() const noexcept { return bandwidthLiftEdge() + upward; }
    float liftTotal() const noexcept { return upwardEdge() + silenceLift; }
};

inline EdgeOffsets edgeOffsets(const Sample& point, float limiter) noexcept
{
    const float normal = point.afterRegularCompression - point.beforeCompression;
    const float quiet = point.afterCompression - point.afterRegularCompression;
    return { limiter + std::max(0.0f, -normal), std::max(0.0f, normal),
             std::max(0.0f, -quiet), std::max(0.0f, quiet),
             point.afterTonal-point.beforeTonal, point.beforeCompression-point.afterTonal };
}

// Draw straight lines through the exact zero of each signed contribution.
// A cut and a lift can coexist during a transition through the silence knee.
template <typename Callback>
void gainSegments(const Sample& a, const Sample& b, Callback&& visit)
{
    const auto crossing = [](float x, float y)
    {
        return (x < 0.0f && y > 0.0f) || (x > 0.0f && y < 0.0f)
            ? static_cast<double>(x)/(static_cast<double>(x)-y) : 1.0;
    };
    std::array t { crossing(a.afterRegularCompression-a.beforeCompression, b.afterRegularCompression-b.beforeCompression),
                   crossing(a.afterCompression-a.afterRegularCompression, b.afterCompression-b.afterRegularCompression),
                   crossing(a.afterCompression-a.beforeCompression, b.afterCompression-b.beforeCompression),
                   crossing(a.afterTonal-a.beforeTonal, b.afterTonal-b.beforeTonal),
                   crossing(a.beforeCompression-a.afterTonal, b.beforeCompression-b.afterTonal) };
    std::sort(t.begin(), t.end());
    Sample left = a;
    for (double at : t)
        if (at < 1.0)
        {
            auto right = interpolate(a, b, at);
            if (right.time > left.time) visit(left, right);
            left = right;
        }
    visit(left, b);
}

struct LaneLayout
{
    float height, gap;
    static LaneLayout fit(float available, float requested) noexcept
    {
        const float gap = std::min(10.0f, available*0.035f);
        return { std::min(requested, (available-2.0f*gap)/3.0f), gap };
    }
};

struct GainScale
{
    float maximum = 6.0f;
    void follow(float peak, double dt) noexcept
    {
        const float goal = std::max(6.0f, peak*1.12f);
        maximum = goal >= maximum || maximum-goal < 0.02f ? goal
            : static_cast<float>(goal + (maximum-goal)*std::exp(-dt/0.9));
    }
    int tickStep(float height) const noexcept
    {
        for (int step : { 1, 2, 3, 6, 12, 24, 48, 96 })
            if (step * height / maximum >= 27.0f) return step;
        return 192;
    }
};

// Shared centre-pinned zoom for the Delta displays. Only the target range
// changes in steps. The data and grid both use the animated range.
class SteppedDeltaRange
{
public:
    SteppedDeltaRange(float smallest, float next, float interval) noexcept
        : minimum(smallest), firstExpansion(next), step(interval),
          displayed(smallest), source(smallest), target(smallest) {}

    void reset() noexcept
    {
        displayed = source = target = minimum;
        elapsed = glide;
        above = below = 0.0;
        wasAbove = false;
    }

    float extent() const noexcept { return displayed; }

    bool follow(float peak, double dt) noexcept
    {
        const bool exceeded = peak > target;
        above = exceeded && wasAbove ? above+dt : 0.0;
        wasAbove = exceeded;
        const float previous = target <= firstExpansion ? minimum : target-step;
        below = target > minimum && peak < previous ? below+dt : 0.0;
        if (elapsed >= glide)
        {
            if (above >= 0.12)
                retarget(target == minimum ? firstExpansion : target+step);
            else if (below >= 1.0)
                retarget(previous);
        }
        const auto old = displayed;
        elapsed = std::min(glide, elapsed+dt);
        const float t = static_cast<float>(elapsed/glide);
        displayed = elapsed >= glide ? target : source + t*t*(3.0f-2.0f*t)*(target-source);
        return old != displayed;
    }

private:
    void retarget(float next) noexcept
    {
        source = displayed;
        target = next;
        elapsed = above = below = 0.0;
        wasAbove = false;
    }

    static constexpr double glide = 0.18;
    const float minimum, firstExpansion, step;
    float displayed, source, target;
    double elapsed = glide, above = 0.0, below = 0.0;
    bool wasAbove = false;
};

inline constexpr double windowSeconds = 7.5;
inline constexpr double maximumGap = 0.25;

// The right edge follows audio time with a small display-only reservoir.
// It keeps scrolling at wall-clock speed when frames stop arriving.
struct PresentationClock
{
    static constexpr double delay = 0.075;
    double time = 0.0, lastWall = 0.0, lastNewest = 0.0, reservoir = delay;
    bool started = false;

    void advance(double wall, double newest, bool received) noexcept
    {
        const double dt = std::max(0.0, wall - lastWall);
        const double batch = newest - lastNewest;
        if (started && batch > 0.0 && batch <= maximumGap)
        {
            // Size the reserve for the observed audio delivery cadence. Grow on
            // a large batch; decay slowly so alternating host blocks stay smooth.
            const double wanted = std::clamp(batch * 1.25 + 1.0 / 60.0, delay, 0.22);
            reservoir = wanted >= reservoir ? wanted : wanted + (reservoir - wanted) * std::exp(-batch / 2.0);
        }
        const double backlog = newest - time;
        if (!started)
            time = newest - reservoir;
        else if (!received)
            time += dt;
        else if (batch > maximumGap || backlog > 2.0 * maximumGap)
            time = std::max(time, newest - reservoir);
        else
        {
            // A bounded phase correction tracks clock drift and variable batches.
            const double rate = std::clamp(1.0 + 4.0 * (backlog - reservoir), 0.8, 1.4);
            time = std::min(newest, time + rate * std::min(dt, 0.05));
        }
        started = true;
        lastWall = wall;
        lastNewest = newest;
    }
};

struct LevelRange
{
    explicit LevelRange(float target) : low(target), high(target) {}
    float low, high;
    bool hasProgramme = false;
    void include(const Sample& s) noexcept
    {
        if (!s.programmePresent) return;
        for (float v : { s.beforeTonal, s.afterTonal, s.beforeCompression, s.afterCompression, s.output })
            if (v > static_cast<float>(dsp::tuning::estimatorFloorLufs) + 0.01f)
            {
                hasProgramme = true;
                low = std::min(low, v);
                high = std::max(high, v);
            }
        const float tonal = s.afterTonal-s.beforeTonal;
        if ((s.afterCompression-s.beforeCompression)*tonal < 0.0f)
        {
            const float edge = s.output-tonal;
            low = std::min(low, std::max(static_cast<float>(dsp::tuning::estimatorFloorLufs), edge));
            high = std::max(high, edge);
        }
    }
};

struct Scale
{
    float low = -26.0f, high = -2.0f;
    bool seeded = false;
    bool advance(const LevelRange& r, double dt) noexcept
    {
        return advance(r.low, r.high, r.hasProgramme, dt);
    }

    bool advance(float lowest, float highest, bool hasProgramme, double dt) noexcept
    {
        const float range = highest - lowest;
        const float pad = std::max(2.0f, 0.09f * range);
        const float span = std::max(12.0f, range + 2.0f * pad);
        const float centre = 0.5f * (lowest + highest);
        const auto follow = [dt](float current, float goal, bool expanding)
        {
            if (std::abs(current - goal) < 0.025f) return goal;
            const double alpha = -std::expm1(-dt / (expanding ? 0.085 : 0.85));
            return static_cast<float>(current + alpha * (goal - current));
        };
        const float bottom = centre - span * 0.5f, top = centre + span * 0.5f;
        if (hasProgramme && !seeded)
        {
            // Fit the first real picture immediately; later changes glide.
            seeded = true;
            low = bottom;
            high = top;
            return true;
        }
        const float l = follow(low, bottom, bottom < low), h = follow(high, top, top > high);
        const bool changed = l != low || h != high;
        low = l;
        high = h;
        return changed;
    }

    int tickStep(float height, int previous) const noexcept
    {
        return tickStep(high - low, height, previous);
    }

    static int tickStep(float span, float pixels, int previous) noexcept
    {
        const float perLu = pixels / span;
        if (previous > 0 && previous * perLu >= 32.0f && previous * perLu <= 72.0f) return previous;
        for (int step : { 1, 2, 3, 6, 12, 24, 48, 96, 192 })
            if (step * perLu >= 40.0f) return step;
        return 384;
    }
};

// Both render passes use exactly the visible portion of each contiguous segment.
// Limiter reduction belongs to (a.time, b.time].
template <typename Samples, typename Callback>
void visibleSegments(const Samples& samples, double right, double duration, Callback&& visit)
{
    const double left = right - duration;
    for (std::size_t i = 1; i < samples.size(); ++i)
    {
        const auto& a = samples[i - 1];
        const auto& b = samples[i];
        if (a.time >= right) break;
        if (b.time <= left || b.followsDrop || b.time - a.time > maximumGap) continue;
        const auto clip = [&](double t) { return interpolate(a, b, (t - a.time) / (b.time - a.time)); };
        visit(a.time < left ? clip(left) : a, b.time > right ? clip(right) : b, b.limiterReductionDb);
    }
}


enum class Display { graph, waiting };
inline constexpr int refreshRate = static_cast<int>(dsp::tuning::historyHz);

// Message-thread state, independent of the wall-clock timer and drawing surface.
class Timeline
{
public:
    double duration() const noexcept { return window; }

    void setDuration(double seconds)
    {
        if (seconds == window) return;
        const bool shortened = seconds < window;
        window = seconds;
        if (shortened)
        {
            if (!samples.empty()) trim(samples.back().time);
            // Some deque implementations retain all previously allocated blocks.
            // Rebuilding releases their spare blocks as well as discarded samples.
            std::deque<Sample>(samples.begin(), samples.end()).swap(samples);
        }
    }

    struct Update { bool repaint = false; std::uint32_t drained = 0; double interval = 0.0; };
    Update advance(double wall, float newTarget, dsp::HistoryQueue& queue, bool visible = true)
    {
        Update result;
        result.interval = lastTick > 0.0 ? std::max(0.0, wall-lastTick) : 0.0;
        lastTick = wall;
        const auto oldDisplay = display;
        const bool guideChanged = target != newTarget;
        target = newTarget;
        bool received = false;
        dsp::HistoryQueue::Frame frame {};
        while (result.drained < dsp::HistoryQueue::capacity && queue.tryPop(frame))
        {
            ++result.drained;
            if (frame.stream != queue.currentStream()) continue;
            auto s = frame.sample;
            if (!std::isfinite(s.time) || !std::isfinite(s.beforeCompression) || !std::isfinite(s.afterCompression)
                || !std::isfinite(s.afterRegularCompression) || !std::isfinite(s.output) || !std::isfinite(s.limiterReductionDb)
                || !std::isfinite(s.silenceMix) || !std::isfinite(s.pregainMix)) continue;
            if (frame.stream != stream)
            {
                if (!s.programmePresent) continue;
                samples.clear();
                clock = {};
                stream = frame.stream;
                timeOffset = 0.0;
                received = false;
            }
            s.time += timeOffset;
            if (samples.empty() ? !s.programmePresent : s.time <= samples.back().time) continue;
            if (!received && !samples.empty() && clock.time > samples.back().time)
            {
                // Retain the empty span when audio callbacks resume on a clock that stopped.
                const auto shift = std::max(0.0, clock.time + clock.reservoir - s.time);
                timeOffset += shift;
                s.time += shift;
                s.followsDrop = true;
            }
            samples.push_back(s);
            trim(s.time);
            received = true;
        }
        const auto previousTime = clock.time;
        if (!samples.empty())
        {
            clock.advance(wall, samples.back().time, received);
            if (samples.back().time <= clock.time - window)
            {
                samples.clear();
                clock = {};
                timeOffset = 0.0;
            }
        }
        display = samples.empty() ? Display::waiting : Display::graph;
        result.repaint = guideChanged || display != oldDisplay;
        if (display != Display::graph) return result;

        if (!visible || (!received && clock.time == previousTime && !guideChanged)) return result;
        LevelRange range(target);
        float cutPeak = 0.0f, liftPeak = 0.0f;
        visibleSegments(samples, clock.time, window, [&](const auto& a, const auto& b, float reduction)
        {
            const auto include = [&](const auto& point)
            {
                range.include(point);
                const auto edges = edgeOffsets(point, reduction);
                cutPeak = std::max(cutPeak, edges.bandwidthCutEdge());
                liftPeak = std::max(liftPeak, edges.liftTotal());
            };
            include(a);
            include(b);
        });
        // Restart the smoother from its frozen bounds without accumulating idle time.
        const double dt = oldDisplay == Display::graph ? std::min(result.interval, 0.10) : 0.0;
        scale.advance(range, dt);
        cutScale.follow(cutPeak, dt);
        liftScale.follow(liftPeak, dt);
        result.repaint = true;
        return result;
    }

    float target = -14.0f;
    Display display = Display::waiting;
    std::deque<Sample> samples;
    PresentationClock clock;
    Scale scale;
    GainScale cutScale, liftScale;

private:
    void trim(double newest)
    {
        const auto oldest = newest - window - 2.0*maximumGap;
        while (samples.size() > 1 && samples[1].time <= oldest) samples.pop_front();
    }

    double window = windowSeconds;
    double lastTick = 0.0, timeOffset = 0.0;
    std::uint32_t stream = 0;
};
}
