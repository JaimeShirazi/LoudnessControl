#pragma once

#include "DspSupport.h"
#include "DspTuning.h"
#include "ImagingMeter.h"

namespace loudness::dsp
{
// Coarse, complementary bands keep the render in the original sample phase
// at unity. Only the correction is added back to the original programme.
class SpatialBalance
{
public:
    void prepare(double rate, bool stereo) noexcept
    {
        enabled = stereo;
        interval = std::max(1, static_cast<int>(std::lround(rate * 0.008)));
        step = interval / rate;
        automation = std::max(1, static_cast<int>(std::lround(rate * tuning::automationSeconds)));
        lowFollow = follow(1.0/rate, 1.0/(twoPi*170.0));
        highFollow = follow(1.0/rate, 1.0/(twoPi*2300.0));
        recentDecay = std::exp(-step/1.1);
        observeSlow = follow(step, 0.48);
        observeFast = follow(step, 0.22);
        steerSlow = follow(step, 0.26);
        steerFast = follow(step, 0.12);
        lastSpeed = -1.0;
        imaging.prepare(rate, stereo);
        reset();
    }

    void reset() noexcept
    {
        clear();
        imaging.setQueue(nullptr, 0);
        amount.set(0.0, 1, true);
    }

    void setImagingQueue(ImagingQueue* queue, std::uint32_t stream) noexcept { imaging.setQueue(queue, stream); }

    void setParameters(double strength, double speed, bool initialise, bool directionalTiming) noexcept
    {
        amount.set(enabled ? std::clamp(strength, 0.0, 1.0) : 0.0, automation, initialise);
        setTiming(speed, directionalTiming);
    }

    void setTiming(double speed, bool directionalTiming) noexcept
    {
        const auto timing = std::clamp(speed, 0.0, 1.0);
        if (timing != lastSpeed || directionalTiming != lastDirectionalTiming)
        {
            lastSpeed = timing;
            lastDirectionalTiming = directionalTiming;
            observe = directionalTiming ? lerp(observeSlow, observeFast, timing) : follow(step, lerp(0.48, 0.22, timing));
            steer = directionalTiming ? lerp(steerSlow, steerFast, timing) : follow(step, lerp(0.26, 0.12, timing));
        }
    }

    Stereo process(Stereo input) noexcept
    {
        const double strength = amount.next();
        if (strength == 0.0)
        {
            if (running) clear();
            imaging.push(input, input);
            return input;
        }
        running = true;
        std::array<std::array<double, 2>, 3> split;
        for (int ch = 0; ch < 2; ++ch)
        {
            const double x = input[ch];
            low[ch] += lowFollow * (x - low[ch]);
            belowHigh[ch] += highFollow * (x - belowHigh[ch]);
            split[0][ch] = low[ch];
            split[1][ch] = belowHigh[ch] - low[ch];
            split[2][ch] = x - belowHigh[ch];
        }

        std::array<double, 2> delta {};
        for (int i = 0; i < 3; ++i)
        {
            auto& b = bands[i];
            const auto [l, r] = split[i];
            b.block.left += l*l;
            b.block.right += r*r;
            b.block.cross += l*r;
            delta[0] += b.gain[0].next()*l + b.gain[1].next()*r;
            delta[1] += b.gain[2].next()*l + b.gain[3].next()*r;
        }

        if (++position == interval) update();
        const Stereo output { finiteFloat(input[0] + strength*delta[0]),
                              finiteFloat(input[1] + strength*delta[1]) };
        imaging.push(input, output);
        return output;
    }

private:
    double observeSlow = 0.0, observeFast = 0.0, steerSlow = 0.0, steerFast = 0.0;
    bool lastDirectionalTiming = false;
    static constexpr double twoPi = 6.283185307179586;
    static constexpr double floor = 1.0e-11;
    // Side-power share of each band. Give the bass a centre anchor and leave
    // progressively more room for the hall and lateral sources higher up.
    static constexpr std::array<double, 3> minimumSide { 0.0, 0.095, 0.13 };
    static constexpr std::array<double, 3> maximumSide { 0.075, 0.36, 0.43 };
    static constexpr std::array<double, 3> centreWeight { 0.35, 1.0, 0.85 };
    using Matrix = std::array<double, 4>;

    struct Power
    {
        double left = 0.0, right = 0.0, cross = 0.0, travel = 0.0;
        double sum() const noexcept { return left + right; }
        double tilt() const noexcept { return left - right; }
    };
    struct Band
    {
        Power block, average;
        Matrix applied {};
        std::array<Ramp, 4> gain;
    };

    static double lerp(double a, double b, double mix) noexcept { return a + (b-a)*mix; }
    static double follow(double seconds, double timeConstant) noexcept { return -std::expm1(-seconds/timeConstant); }
    static double smooth(double x) noexcept
    {
        x = std::clamp(x, 0.0, 1.0);
        return x*x*(3.0-2.0*x);
    }
    static double imbalance(double left, double right) noexcept
    {
        return 10.0*std::log10(std::max(floor, left) / std::max(floor, right));
    }

    void clear() noexcept
    {
        bands = {};
        low = belowHigh = {};
        position = quiet = 0;
        recent = 0.0;
        running = false;
    }

    void update() noexcept
    {
        position = 0;
        double energy = 0.0, learned = 0.0;
        for (auto& b : bands)
        {
            energy += b.block.sum() / interval;
            learned += b.average.sum();
        }
        recent = std::max(energy, recent*recentDecay);
        const bool active = energy > std::max(floor, recent*0.001);
        quiet = active ? 0 : std::min(quiet+1, 100);
        // One unusually loud block should not take control of the stereo image.
        const double weight = active ? std::min(1.0, (6.0*learned + recent*0.12)/energy) : 0.0;
        double left = 0.0, right = 0.0, total = 0.0;
        for (int i = 0; i < 3; ++i)
        {
            auto& b = bands[i];
            auto& a = b.average;
            const double scale = weight / interval;
            a.left += observe*(b.block.left*scale-a.left);
            a.right += observe*(b.block.right*scale-a.right);
            a.cross += observe*(b.block.cross*scale-a.cross);
            a.travel += observe*(std::abs(b.block.tilt())*scale-a.travel);
            b.block = {};
            if (quiet >= 40) a = {};
            left += centreWeight[i]*a.left;
            right += centreWeight[i]*a.right;
            total += a.sum();
        }
        const double centre = imbalance(left, right);
        for (int i = 0; i < 3; ++i)
        {
            auto& b = bands[i];
            const Matrix correction = active ? fit(b.average, i, centre, total) : Matrix {};
            for (int j = 0; j < 4; ++j)
            {
                b.applied[j] += steer*(correction[j]-b.applied[j]);
                b.gain[j].set(b.applied[j], interval);
            }
        }
    }

    static Matrix fit(const Power& p, int band, double centre, double total) noexcept
    {
        const double power = p.sum();
        if (power <= floor) return {};
        const double support = smooth((power / std::max(floor, total) - 0.003)/0.035);
        const double coherence = std::clamp(p.cross/std::sqrt(std::max(floor*floor, p.left*p.right)), -1.0, 1.0);
        const double phaseTrust = smooth((coherence + 0.78)/0.60);
        const double twoSided = smooth((std::min(p.left, p.right)/power - 0.002)/0.035);
        // Alternating panned sources give a large absolute tilt but a small
        // signed one. Let those moves through and correct persistent offsets.
        const double persistence = smooth((std::abs(p.tilt())/std::max(floor, p.travel) - 0.30)/0.55);
        const double local = imbalance(p.left, p.right);
        const double bias = local*centre > 0.0 ? lerp(local, centre, 0.24) : local;
        const double excess = std::copysign(std::max(0.0, std::abs(bias) - 0.55), bias);
        // Applying opposite dB gains moves the channel ratio by twice the trim.
        const double pan = std::clamp(excess*0.5, -3.0, 3.0) * persistence*twoSided*phaseTrust*support;
        const double gl = fromDb(-pan), gr = fromDb(pan);
        const double ml = gl*gl*p.left, mr = gr*gr*p.right, corr = gl*gr*p.cross;
        const double mid = std::max(floor, ml + mr + 2.0*corr);
        const double side = std::max(floor, ml + mr - 2.0*corr);
        const double share = side/(mid+side);
        double width = 1.0;
        if (share > maximumSide[band])
        {
            const double target = maximumSide[band] / (1.0-maximumSide[band]);
            const double maxNarrow = band == 0 ? 0.50 : 0.70;
            const double usable = band == 0 ? lerp(0.38, 1.0, twoSided) : twoSided;
            width = lerp(1.0, std::max(maxNarrow, std::sqrt(target*mid/side)), usable*phaseTrust*support);
        }
        else if (share < minimumSide[band])
        {
            const double target = minimumSide[band] / (1.0-minimumSide[band]);
            const double realSide = smooth((share - 0.008)/0.035) * smooth((0.995-coherence)/0.09);
            width = lerp(1.0, std::min(1.23, std::sqrt(target*mid/side)), realSide*twoSided*support);
        }
        if (pan == 0.0 && width == 1.0) return {};

        // Covariance predicts the power after the combined pan and M/S matrix.
        // Keep each band's power stable and bound the level correction.
        const double sum = 0.5*(1.0+width), cross = 0.5*(1.0-width);
        const double prediction = 0.5*(mid + width*width*side);
        const double match = std::clamp(std::sqrt(power/prediction), 0.84, 1.19);
        return { match*sum*gl - 1.0, match*cross*gr,
                 match*cross*gl, match*sum*gr - 1.0 };
    }

    std::array<Band, 3> bands {};
    ImagingMeter imaging;
    std::array<double, 2> low {}, belowHigh {};
    Ramp amount;
    double step = 0.008, recent = 0.0, recentDecay = 0.0;
    double lowFollow = 0.0, highFollow = 0.0, lastSpeed = -1.0, observe = 0.0, steer = 0.0;
    int interval = 1, automation = 1, position = 0, quiet = 0;
    bool enabled = false, running = false;
};
}
