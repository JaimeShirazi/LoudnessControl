#include "HarmonicTracker.h"
#include <numeric>

namespace loudness::dsp
{
namespace
{
constexpr double pi = 3.14159265358979323846;
constexpr double tau = 2.0*pi;
constexpr double minimumHz = 27.0;
constexpr double tiny = 1.0e-24;
double unit(double x) noexcept { return std::clamp(x, 0.0, 1.0); }
}

void HarmonicTracker::prepare(double rate, int channelCount) noexcept
{
    channels = channelCount;
    analysisRate = rate;
    stages = 0;
    stride = 1;
    while (analysisRate > 8000.0 && stages < maxStages)
    {
        analysisRate *= 0.5;
        stride *= 2;
        ++stages;
    }
    size = analysisRate >= 5100.0 ? 512 : 256;
    hop = std::max(1, static_cast<int>(std::lround(0.008*analysisRate)));
    for (int i = 0; i < size; ++i)
    {
        bitReverse[i] = i == 0 ? 0 : (bitReverse[i/2]/2 + (i%2)*size/2);
        window[i] = 0.5 - 0.5*std::cos(tau*(i+0.5)/size);
        rotation[i] = std::polar(4.0/size, tau*i*(size-1)*0.5/size);
        if (i < size/2) twiddle[i] = std::polar(1.0, -tau*i/size);
    }
    fastFollow = -std::expm1(-1.0/(0.006*analysisRate));
    slowFollow = -std::expm1(-1.0/(0.060*analysisRate));
    attackDecay = std::exp(-1.0/(0.012*analysisRate));
    reset();
}

void HarmonicTracker::reset() noexcept
{
    decimator = {};
    history = {};
    result = {};
    clock = 0;
    nextId = 0;
    write = filled = countdown = 0;
    previousValid = false;
    fastPower = slowPower = attack = 0.0;
}

bool HarmonicTracker::push(const Stereo& frame, double attackHint) noexcept
{
    const auto now = clock++;
    if (channels == 0) return false;
    double left = frame[0], right = channels == 2 ? frame[1] : 0.0;
    for (int i = 0; i < stages; ++i)
    {
        const bool ready = decimator[0][i].push(left);
        if (channels == 2) decimator[1][i].push(right);
        if (!ready) return false;
    }
    ring[write] = {left, right};
    write = (write+1)&(size-1);
    const double energy = left*left + right*right;
    fastPower += fastFollow*(energy-fastPower);
    slowPower += slowFollow*(energy-slowPower);
    attack = std::max(attack*attackDecay, unit(attackHint));
    if (filled < size && ++filled < size) return false;
    if (countdown > 0 && --countdown != 0) return false;
    countdown = hop;
    result.sample = now;
    result.phaseSample = now - (size-1)*0.5*stride - HalfBandDecimator::delaySamples*(stride-1);
    analyse(attack);
    return true;
}

void HarmonicTracker::spectrum() noexcept
{
    for (int i = 0; i < size; ++i)
        fft[bitReverse[i]] = ring[(write+i)&(size-1)]*window[i];
    for (int width = 2; width <= size; width *= 2)
    {
        const int half = width/2, step = size/width;
        for (int start = 0; start < size; start += width)
            for (int j = 0; j < half; ++j)
            {
                const auto a = fft[start+j], b = fft[start+j+half]*twiddle[j*step];
                fft[start+j] = a+b;
                fft[start+j+half] = a-b;
            }
    }
    for (int i = 0; i < size/2; ++i)
    {
        if (channels == 1) bins[0][i] = fft[i];
        else
        {
            const auto mirror = std::conj(fft[(size-i)&(size-1)]);
            bins[0][i] = (fft[i]+mirror)*0.5;
            bins[1][i] = (fft[i]-mirror)*Complex(0.0, -0.5);
        }
        power[i] = std::norm(bins[0][i])+std::norm(bins[1][i]);
    }
}

int HarmonicTracker::findPeaks(std::array<Peak, peakLimit>& peaks, double& strongest, double& broadband) noexcept
{
    const double binHz = analysisRate/size;
    // Stay inside the half-band cascade's usable passband.
    const int end = static_cast<int>((stages ? 0.37 : 0.44)*size);
    int count = 0;
    double sum = 0.0;
    for (int k = 2; k < end; ++k) sum += power[k];
    broadband = std::sqrt(sum/1.5)*4.0/size; // Hann main-lobe equivalent energy
    for (int k = 2; k < end; ++k)
    {
        const double p = power[k];
        if (p < std::max(tiny, sum*0.00015) || p <= power[k-1] || p < power[k+1]) continue;
        double floor = p;
        // A fixed offset can land directly on another harmonic. Find a
        // valley on either shoulder outside the central three bins.
        for (int d = 2; d <= 4; ++d)
            floor = std::min({floor,power[std::max(0,k-d)],power[std::min(end,k+d)]});
        const double quality = unit((p/(floor+tiny)-3.0)/13.0);
        if (quality < 0.15) continue;
        const double l = std::log(std::max(tiny,power[k-1])/p);
        const double r = std::log(std::max(tiny,power[k+1])/p);
        const double subBin = 0.5*(l-r)/(l+r);
        double hz = (k+subBin)*binHz;
        if (hz < minimumHz) continue;
        if (previousValid)
        {
            const auto cross = bins[0][k]*std::conj(previous[0][k]) + bins[1][k]*std::conj(previous[1][k]);
            const double expected = tau*hz*hop/analysisRate;
            const double residual = std::remainder(std::arg(cross)-expected,tau);
            const double refined = residual*analysisRate/(tau*hop);
            if (std::abs(refined) < 0.38*binHz && std::abs(cross) > 0.30*p)
                hz += 0.72*refined;
        }
        Peak peak;
        peak.hz = hz;
        peak.quality = quality;
        const auto scale = rotation[k]*(1.0+0.66*subBin*subBin);
        for (int ch = 0; ch < channels; ++ch) peak.amplitude[ch] = bins[ch][k]*scale;
        peak.level = std::sqrt(p)*std::abs(scale);
        strongest = std::max(strongest,peak.level);
        if (count < peakLimit) peaks[count++] = peak;
        else
        {
            // Preserve a small low-frequency reserve in dense spectra.
            auto weak = std::min_element(peaks.begin()+8, peaks.end(), [](const Peak& a, const Peak& b)
            {
                return a.level*a.quality < b.level*b.quality;
            });
            if (peak.level*quality > weak->level*weak->quality) *weak = peak;
        }
    }
    std::sort(peaks.begin(),peaks.begin()+count,[](const Peak& a, const Peak& b) { return a.hz < b.hz; });
    return count;
}

HarmonicTracker::Fit HarmonicTracker::fit(double hz, const std::array<Peak, peakLimit>& peaks, int count,
                                        std::uint64_t owned, double strongest, double broadband) const noexcept
{
    Fit value;
    value.h.hz = hz;
    value.peaks.fill(-1);
    const double binHz = analysisRate/size;
    double score = 0.0, weight = 0.0, refined = 0.0, top = 0.0;
    int divisor = 0, lowOrders = 0;
    bool shared = false;
    auto search = peaks.begin();
    for (int order = 1; order <= orders; ++order)
    {
        const double aim = hz*order;
        const double tolerance = std::min(0.11*hz, std::max(0.38*binHz,0.013*aim));
        search = std::lower_bound(search,peaks.begin()+count,aim-tolerance,
                                  [](const Peak& peak, double f) { return peak.hz < f; });
        if (search == peaks.begin()+count) break;
        int index = -1;
        double best = 0.0;
        for (auto p = search; p != peaks.begin()+count && p->hz <= aim+tolerance; ++p)
        {
            const auto i = static_cast<int>(p-peaks.begin());
            if (owned & (std::uint64_t{1} << i)) { shared = true; continue; }
            const double affinity = 1.0-0.55*std::abs(p->hz-aim)/tolerance;
            const double merit = p->level*(0.40+0.60*p->quality)*affinity;
            if (merit > best) { best = merit; index = i; }
        }
        if (index < 0 || peaks[index].level < 0.016*strongest) continue;
        value.peaks[order-1] = index;
        const auto& p = peaks[index];
        top = std::max(top,p.level);
    }
    if (value.peaks[2] >= 0 && value.peaks[3] >= 0)
    {
        // Upper partials can resolve two fundamentals inside the same Hann
        // lobe. Keep a displaced first partial out of the attribution.
        const double a = peaks[value.peaks[2]].hz/3.0, b = peaks[value.peaks[3]].hz/4.0;
        if (std::abs(a-b) < 0.22*binHz)
            for (int i = 0; i < 2; ++i)
                if (value.peaks[i] >= 0 && std::abs(peaks[value.peaks[i]].hz-0.5*(a+b)*(i+1)) > 0.23*binHz)
                    value.peaks[i] = -1;
        top = 0.0;
        for (const auto index : value.peaks)
            if (index >= 0) top = std::max(top,peaks[index].level);
    }
    for (int i = 0; i < orders; ++i)
    {
        const int index = value.peaks[i], order = i+1;
        if (index < 0) continue;
        const auto& p = peaks[index];
        if (p.level < 0.09*top) { value.peaks[i] = -1; continue; }
        const double w = p.level*(0.40+0.60*p.quality)/(1.0+0.21*i);
        score += w;
        weight += w*order;
        refined += w*p.hz;
        value.energy += 0.5*p.level*p.level;
        divisor = std::gcd(divisor,order);
        lowOrders += order <= 5 && p.level >= 0.18*top;
        ++value.h.partials;
    }
    value.h.score = score;
    if (weight > 0.0) value.h.hz = refined/weight;
    const int f0 = value.peaks[0];
    const bool observed = f0 >= 0 && peaks[f0].level >= 0.12*top;
    if (value.h.partials == 0) value.h.verdict = shared ? Verdict::owned : Verdict::weak;
    else if (divisor != 1) value.h.verdict = Verdict::nonPrimitive;
    else if (!observed && lowOrders < 2) value.h.verdict = Verdict::sparse;
    else if (score < 0.043*strongest || top < 0.045*broadband
             || (value.h.partials == 1 && (top < 0.085*strongest || top < 0.12*broadband
                                          || peaks[f0].quality < 0.52)))
        value.h.verdict = Verdict::weak;
    else
    {
        value.h.verdict = Verdict::supported;
        value.confidence = (observed ? 0.66 : 0.58) + 0.29*unit((value.h.partials-1)/3.0);
        if (value.h.partials == 1) value.confidence *= 0.70+0.30*peaks[f0].quality;
        value.octave = observed ? (value.h.partials == 1 ? 0.25 : 0.15) : 0.38;
        if (shared) value.octave = std::max(value.octave,0.55);
        // Reward multiple consistent partials without letting a high-order
        // fit to a single loud peak outrank its observed-frequency candidate.
        value.h.score *= (observed ? 1.0 : 0.88)*(1.0+0.08*(lowOrders-1));
    }
    return value;
}

void HarmonicTracker::remember(const Hypothesis& hypothesis) noexcept
{
    // Reserve half of the trace for competing/rejected interpretations.
    const int begin = hypothesis.verdict == Verdict::supported ? 0 : alternatives/2;
    auto first = result.considered.begin()+begin;
    auto last = first+alternatives/2;
    for (auto p = first; p != last; ++p)
        if (std::abs(p->hz-hypothesis.hz) < 0.024*hypothesis.hz)
        {
            if (p->score < hypothesis.score) *p = hypothesis;
            return;
        }
    auto weak = std::min_element(first,last,[](const auto& a, const auto& b) { return a.score < b.score; });
    if (hypothesis.score > weak->score) *weak = hypothesis;
}

void HarmonicTracker::analyse(double attackHint) noexcept
{
    result.considered = {};
    std::array<Track, tracked> fresh {};
    int found = 0;
    if (fastPower > std::max(3.0e-11,0.017*slowPower))
    {
        spectrum();
        std::array<Peak, peakLimit> peaks {};
        double strongest = 0.0, broadband = 0.0;
        const int count = findPeaks(peaks,strongest,broadband);
        std::uint64_t owned = 0;
        for (; found < tracked && strongest > 0.32*broadband; ++found)
        {
            Fit best;
            std::array<Fit, 24> separated {};
            const double binHz = analysisRate/size;
            for (int p = 0; p < count; ++p)
            {
                if (owned & (std::uint64_t{1} << p)) continue;
                for (int h = 1; h <= 5; ++h)
                {
                    const double hz = peaks[p].hz/h;
                    if (hz < minimumHz) break;
                    const auto candidate = fit(hz,peaks,count,owned,strongest,broadband);
                    if (found == 0) remember(candidate.h);
                    if (candidate.h.verdict != Verdict::supported) continue;
                    if (candidate.h.score > best.h.score) best = candidate;
                    const int bin = static_cast<int>(candidate.h.hz/binHz);
                    if (bin < static_cast<int>(separated.size()) && candidate.peaks[2] >= 0 && candidate.peaks[3] >= 0
                        && candidate.h.score > separated[bin].h.score)
                        separated[bin] = candidate;
                }
            }
            if (best.h.score <= 0.0) break;
            if (best.peaks[2] < 0 || best.peaks[3] < 0)
            {
                const Fit* alternative = nullptr;
                for (const auto& resolved : separated)
                    if (resolved.h.score > 0.0 && std::abs(resolved.h.hz-best.h.hz) < 0.86*binHz
                        && resolved.h.score > 0.19*best.h.score
                        && (!alternative || resolved.h.score > alternative->h.score))
                        alternative = &resolved;
                if (alternative) best = *alternative;
            }
            auto& track = fresh[found];
            track.hz = best.h.hz;
            track.confidence = best.confidence;
            track.octaveEvidence = best.octave;
            track.power = best.energy;
            for (int i = 0; i < orders; ++i)
            {
                const int index = best.peaks[i];
                if (index < 0) continue;
                const auto& p = peaks[index];
                owned |= std::uint64_t{1} << index;
                auto& partial = track.partials[track.count++];
                partial = {p.hz, p.quality*(1.0-0.50*best.octave), p.amplitude, i+1};
            }
            if (best.peaks[0] < 0 && best.h.partials >= 2)
            {
                // A merged low peak can sit between the true fundamentals.
                // Leave it out of the resynthesis and keep it from birthing
                // a separate single-peak track next to the resolved series.
                for (int i = 0; i < count; ++i)
                    if (std::abs(peaks[i].hz-track.hz) < 0.88*analysisRate/size)
                        owned |= std::uint64_t{1} << i;
            }
            remember(best.h);
        }
        previous = bins;
        previousValid = true;
    }
    else previousValid = false;
    follow(fresh,found,attackHint > 0.5 || fastPower > 5.5*slowPower);
}

void HarmonicTracker::follow(const std::array<Track, tracked>& fresh, int count, bool attackNow) noexcept
{
    std::array<bool, tracked> matched {}, taken {};
    for (int i = 0; i < count; ++i)
    {
        int best = -1;
        double cost = 0.065;
        for (int j = 0; j < tracked; ++j)
        {
            const auto& entry = history[j];
            if (matched[j] || entry.hits == 0) continue;
            const double error = std::abs(fresh[i].hz/entry.track.hz-1.0);
            if (error < cost) { cost = error; best = j; }
        }
        if (best < 0) continue;
        auto& entry = history[best];
        auto updated = fresh[i];
        updated.id = entry.track.id;
        updated.hz = 0.76*updated.hz+0.24*entry.track.hz;
        entry.track = updated;
        entry.misses = 0;
        entry.hits = std::min(12,entry.hits+1);
        matched[best] = taken[i] = true;
    }
    for (int j = 0; j < tracked; ++j)
    {
        auto& entry = history[j];
        if (matched[j] || entry.hits == 0) continue;
        if (entry.hits < 3 || ++entry.misses > (attackNow ? 5 : 3)) entry = {};
        else
        {
            entry.track.confidence *= 0.68;
            for (int p = 0; p < entry.track.count; ++p)
                for (auto& amplitude : entry.track.partials[p].amplitude)
                    amplitude *= 0.72*std::polar(1.0, tau*entry.track.partials[p].hz*hop/analysisRate);
        }
    }
    if (!attackNow)
        for (int i = 0; i < count; ++i)
        {
            if (taken[i]) continue;
            auto empty = std::find_if(history.begin(),history.end(),[](const History& x) { return x.hits == 0; });
            if (empty == history.end()) break;
            *empty = {fresh[i],1,0};
            empty->track.id = ++nextId;
        }

    std::array<Track, tracked> eligible {};
    int size = 0;
    for (const auto& entry : history)
    {
        const int required = entry.track.count > 1 ? 3 : 5;
        if (entry.hits < required) continue;
        auto track = entry.track;
        track.state = entry.misses ? State::releasing : entry.hits == required ? State::acquiring : State::continuing;
        eligible[size++] = track;
    }
    std::sort(eligible.begin(),eligible.begin()+size,[](const Track& a, const Track& b)
    {
        if ((a.state == State::releasing) != (b.state == State::releasing))
            return a.state != State::releasing;
        return a.hz < b.hz;
    });
    result.count = std::min(size,tracks);
    result.selected = {};
    std::copy_n(eligible.begin(),result.count,result.selected.begin());
}
}
