#pragma once

#include "../Source/DSP/DspSupport.h"
#include <complex>

namespace bass_test
{
using loudness::dsp::Stereo;
using Complex = std::complex<double>;
using Phasors = std::array<Complex, 2>;
constexpr double tau = 6.2831853071795864769;
enum class Mode { dry, manual, adaptive, difference, octave };

// CLI-only. One instance processes one experiment, from unprocessed programme audio.
class Processor
{
    static constexpr int size = 512, hop = 32, maxPeaks = 24, maxVoices = 32;
    using Coeff = loudness::dsp::BiquadCoefficients;
    struct Filter
    {
        Coeff coeff {};
        std::array<std::array<double, 2>, 2> state {};
        void set(double hz, double rate, bool high)
        {
            const double k = std::tan(0.5*tau*std::min(hz/rate, 0.44));
            const double s = 1.0/(1.0+std::sqrt(2.0)*k+k*k);
            const double b = high ? s : k*k*s;
            coeff = {b, high ? -2*b : 2*b, b, 2*(k*k-1)*s, (1-std::sqrt(2.0)*k+k*k)*s};
        }
        double run(int ch, double x) { return loudness::dsp::filterSample(x, coeff, state[ch]); }
    };
    struct Donor
    {
        Filter hp, lp, dcBlock;
        double low = 0, high = 0, gain = 0, target = 0;
        void set(double lo, double hi, double rate)
        {
            low = lo; high = hi;
            hp.set(lo, rate, true); lp.set(hi, rate, false);
            dcBlock.set(32, rate, true);
        }
    };
    struct Peak
    {
        double hz = 0, level = 0;
        Phasors z {};
        Complex octaveRotation {1,0};
        int previous = -1;
    };
    struct Voice { double hz = 0; Phasors z {}; };
    struct Voices { std::array<Voice,maxVoices> list {}; int count = 0; };
    Mode mode;
    int channels, stages = 0, stride = 1, write = 0, tick = 0;
    double rate, analysisRate, slew;
    std::array<Donor,3> donor {};
    Filter postLP, postLP2;
    std::array<std::array<loudness::dsp::HalfBandDecimator, 12>, 2> decim {};
    std::array<int, size> reverse {};
    std::array<double,size> hann {};
    std::array<Complex,size> ring {}, fft {};
    std::array<Complex,size/2> twiddle {};
    std::array<Peak,maxPeaks> peaks {}, previous {};
    int peakCount = 0, previousCount = 0;
    Voices old {};
    std::array<std::array<double,2>,hop> output {};
    std::array<double,2> interp {}, step {};

    static double unit(double x) { return std::clamp(x, 0.0, 1.0); }
    static Complex direction(Complex z) { return z/std::max(1.e-20, std::abs(z)); }

    void findPeaks()
    {
        for (int i=0; i<size; ++i) fft[reverse[i]] = ring[(write+i)%size]*hann[i];
        for (int width=2; width<=size; width*=2)
            for (int start=0; start<size; start+=width)
                for (int j=0; j<width/2; ++j)
                {
                    const Complex a = fft[start+j], b = fft[start+j+width/2]*twiddle[j*size/width];
                    fft[start+j] = a+b; fft[start+j+width/2] = a-b;
                }
        const double bin = analysisRate/size;
        const int end = std::min(size/2-1, static_cast<int>(1800/bin)+1);
        std::array<Phasors,size/2+1> bins {};
        std::array<double,size/2+1> level {};
        for (int k=0; k<=end; ++k)
        {
            const auto mirror = std::conj(fft[(size-k)%size]);
            bins[k] = {(fft[k]+mirror)*0.5,(fft[k]-mirror)*Complex(0,-0.5)};
            level[k] = std::sqrt(std::norm(bins[k][0])+std::norm(bins[k][1]));
        }
        previous = peaks; previousCount = peakCount; peakCount = 0;
        std::array<bool,maxPeaks> used {};
        const double floor = std::max(1.e-10, 0.015 * *std::max_element(level.begin(),level.end()));
        for (int k=2; k<end; ++k)
        {
            if (level[k]<floor || level[k]<=level[k-1] || level[k]<level[k+1]) continue;
            const double l = std::log(std::max(1.e-20,level[k-1])/level[k]);
            const double r = std::log(std::max(1.e-20,level[k+1])/level[k]);
            const double offset = 0.5*(l-r)/(l+r);
            Peak p;
            p.hz = (k+offset)*bin;
            const double gain = (k%2 ? -4.0 : 4.0)/size * std::exp(-0.25*(l-r)*offset);
            for (int c=0; c<channels; ++c) p.z[c] = bins[k][c]*gain;
            p.level = level[k]*std::abs(gain);
            double distance = 0.75*bin+0.018*p.hz;
            for (int j=0; j<previousCount; ++j)
            {
                const double d = std::abs(p.hz-previous[j].hz);
                if (!used[j] && d<distance) { distance=d; p.previous=j; }
            }
            if (p.previous>=0)
            {
                const auto& last = previous[p.previous];
                used[p.previous] = true;
                const Complex cross = p.z[0]*std::conj(last.z[0])+p.z[1]*std::conj(last.z[1]);
                const double expected = tau*0.5*(last.hz+p.hz)*hop/analysisRate;
                const double advance = expected+std::remainder(std::arg(cross)-expected,tau);
                const double measured = advance*analysisRate/(tau*hop);
                if (std::abs(measured-p.hz)<0.65*bin) p.hz = 0.8*measured+0.2*p.hz;
                // Apply half the unwrapped phase increment. The common rotation
                // preserves the inter-channel phase of each donor.
                p.octaveRotation = last.octaveRotation*std::polar(1.0,-0.5*advance);
            }
            else
            {
                const auto z = std::norm(p.z[0])>=std::norm(p.z[1]) ? p.z[0] : p.z[1];
                p.octaveRotation = std::polar(1.0,-0.5*std::arg(z));
            }
            peaks[peakCount++] = p;
            if (peakCount==maxPeaks) break; // Reserve resolution for the low donors.
        }
    }

    void differences(Voices& voices)
    {
        std::array<double,3> evidence {}, branchLevel {};
        const double bin = analysisRate/size;
        for (int i=0; i<peakCount; ++i)
            for (int b=0; b<3; ++b)
                if (peaks[i].hz>=donor[b].low && peaks[i].hz<=donor[b].high)
                    branchLevel[b] = std::max(branchLevel[b],peaks[i].level);
        for (int i=0; i<peakCount; ++i)
            for (int j=i+1; j<peakCount; ++j)
            {
                const auto& lo=peaks[i]; const auto& hi=peaks[j];
                const double hz=hi.hz-lo.hz;
                if (hz>430) break;
                if (hz<34) continue;
                const int order=static_cast<int>(std::round(lo.hz/hz));
                if (order<1 || order>8) continue;
                const double tol=std::min(0.16*hz,0.17*bin+0.014*lo.hz);
                const double fit=unit(1-std::abs(lo.hz-order*hz)/tol);
                if (fit<=0) continue;
                const double pairLevel=std::min(lo.level,hi.level);
                double witness=0;
                int destination=-1;
                for (int k=0; k<peakCount; ++k)
                {
                    if (k==i || k==j) continue;
                    const auto& p=peaks[k];
                    const int h=static_cast<int>(std::round(p.hz/hz));
                    if (h<1 || h>10 || h==order || h==order+1) continue;
                    const double agreement=unit(1-std::abs(p.hz-h*hz)/std::min(0.18*hz,0.24*bin+0.02*p.hz));
                    witness=std::max(witness,agreement*unit(p.level/(0.32*pairLevel)));
                    if (h==1 && agreement>0.65) destination=k;
                }
                for (int b=0; b<3; ++b)
                    if (lo.hz>=donor[b].low && hi.hz<=donor[b].high)
                        evidence[b]=std::max(evidence[b],fit*(0.25+0.75*witness)*unit(3*pairLevel/branchLevel[b]));
                if (mode!=Mode::difference || (order!=1 && witness<=0)) continue;
                const double weight = fit*(order==1 ? 0.65+0.35*witness : witness)
                                    * unit((430-hz)/200.0) / std::sqrt(static_cast<double>(order));
                Voice v;
                v.hz=hz;
                for (int c=0; c<channels; ++c)
                {
                    const double a=std::abs(lo.z[c]), b=std::abs(hi.z[c]);
                    const auto product=direction(hi.z[c]*std::conj(lo.z[c]));
                    // An observed destination is a phase reference. Blend complex
                    // vectors so weak or conflicting evidence cannot flip polarity abruptly.
                    const Complex dest = order==1 ? lo.z[c] : destination>=0 ? peaks[destination].z[c] : Complex{};
                    const double anchor=unit(std::abs(dest)/(0.35*std::min(a,b)+1.e-20));
                    v.z[c]=weight*(2*a*b/(a+b+1.e-20))*((1-anchor)*product+anchor*direction(dest));
                }
                // Bound additive level when many pairs explain the same spacing.
                // Pool compatible products as complex observations of one component.
                int slot=0;
                while (slot<voices.count && std::abs(hz-voices.list[slot].hz)>0.13*bin+0.014*hz) ++slot;
                if (slot==voices.count)
                {
                    if (slot<maxVoices) voices.list[voices.count++]=v;
                }
                else
                    for (int c=0; c<channels; ++c)
                    {
                        auto& z=voices.list[slot].z[c];
                        const double cap=std::max(std::abs(z),std::abs(v.z[c]));
                        z+=v.z[c];
                        z*=std::min(1.0,cap/(std::abs(z)+1.e-20));
                    }
            }
        for (int b=0; b<3; ++b) donor[b].target=0.07+0.93*evidence[b];
    }

    void addFrame(const Voices& bank, bool incoming)
    {
        for (int i=0; i<bank.count; ++i)
        {
            const auto& voice=bank.list[i];
            const double omega=tau*voice.hz/analysisRate;
            const Complex rotation=std::polar(1.0,omega);
            const Complex start=incoming ? std::polar(1.0,-hop*omega) : Complex(1,0);
            for (int c=0; c<channels; ++c)
            {
                Complex z=voice.z[c]*start;
                for (int j=0; j<hop; ++j)
                {
                    const double blend=static_cast<double>(j)/hop;
                    output[j][c]+=(incoming ? blend : 1-blend)*z.real();
                    z*=rotation;
                }
            }
        }
    }

    void analyse()
    {
        findPeaks();
        Voices next;
        if (mode==Mode::octave)
        {
            for (int i=0; i<peakCount; ++i)
            {
                const auto& p=peaks[i];
                const double gain=unit((p.hz-54)/28)*unit((650-p.hz)/320);
                if (gain==0) continue;
                auto& v=next.list[next.count++];
                v.hz=0.5*p.hz;
                for (int c=0; c<channels; ++c) v.z[c]=gain*p.z[c]*p.octaveRotation;
            }
        }
        else differences(next);
        if (mode==Mode::adaptive) return;
        output={};
        addFrame(old,false); addFrame(next,true);
        old=next;
    }

public:
    Processor(Mode m,double sampleRate,int ch,double low,double high,double receive)
      : mode(m), channels(ch), rate(sampleRate), analysisRate(rate), slew(-std::expm1(-1/(0.012*rate)))
    {
        while (analysisRate>7600 && stages<12) { analysisRate*=0.5; stride*=2; ++stages; }
        if (m==Mode::manual) donor[0].set(low,high,rate);
        else
        {
            donor[0].set(115,535,rate); donor[1].set(260,920,rate); donor[2].set(570,1630,rate);
        }
        postLP.set(receive,rate,false); postLP2.set(receive,rate,false);
        for (int i=0; i<size; ++i)
        {
            reverse[i]=reverse[i/2]/2+(i%2)*size/2;
            hann[i]=0.5-0.5*std::cos(tau*i/size);
            if (i<size/2) twiddle[i]=std::polar(1.0,-tau*i/size);
        }
    }

    int latency() const
    {
        return mode==Mode::difference || mode==Mode::octave
            ? (size/2+hop)*stride+loudness::dsp::HalfBandDecimator::delaySamples*(stride-1) : 0;
    }

    Stereo push(Stereo x)
    {
        if (mode==Mode::dry) return x;
        if (mode!=Mode::manual)
        {
            double l=x[0], r=x[1];
            bool ready=true;
            for (int s=0; s<stages && ready; ++s)
            {
                ready=decim[0][s].push(l);
                if (channels==2) decim[1][s].push(r);
            }
            if (ready)
            {
                ring[write]={l,r}; write=(write+1)%size;
                if (tick==0) analyse();
                if (mode!=Mode::adaptive)
                    for (int c=0; c<channels; ++c) step[c]=(output[tick][c]-interp[c])/stride;
                tick=(tick+1)%hop;
            }
            if (mode!=Mode::adaptive)
            {
                Stereo y {};
                for (int c=0; c<channels; ++c)
                {
                    y[c]=loudness::dsp::finiteFloat(interp[c]);
                    interp[c]+=step[c];
                }
                return y;
            }
        }
        Stereo y {};
        std::array<double,2> sum {};
        for (int b=0; b<(mode==Mode::manual ? 1 : 3); ++b)
        {
            auto& d=donor[b];
            d.gain+=slew*(d.target-d.gain);
            const double gain=mode==Mode::manual ? 1.0 : 0.7*d.gain;
            for (int c=0; c<channels; ++c)
            {
                const double rectified=std::abs(d.lp.run(c,d.hp.run(c,x[c])));
                // Remove rectifier bias before moving a branch's gain.
                sum[c]+=gain*d.dcBlock.run(c,rectified);
            }
        }
        for (int c=0; c<channels; ++c)
            y[c]=loudness::dsp::finiteFloat(postLP2.run(c,postLP.run(c,sum[c])));
        return y;
    }
};
}
