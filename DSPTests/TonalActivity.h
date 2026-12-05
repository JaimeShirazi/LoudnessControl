#pragma once

#include "../Source/DSP/DspSupport.h"
#include <complex>
#include <cstdint>

namespace bass_test
{
// Stereo-linked evidence on the input sample clock. Call push() for each input
// sample and consume frame() on true. All scores are independent uncalibrated
// 0..1 weights. Power is mean square across available channels.
class TonalActivity
{
public:
    static constexpr std::array<double,10> edges {0, 115, 215, 340, 520, 800, 1200, 1750, 2400, 4000};
    static constexpr int bandCount = static_cast<int>(edges.size())-1;
    struct Band
    {
        double power = 0, sustainedPower = 0;
        double transient = 0, tonal = 0, noise = 0, percussive = 0, contamination = 0;
    };
    struct Frame
    {
        std::int64_t sample = -1;
        double transient = 0, percussive = 0, tonal = 0, noise = 0, lowOpportunity = 0;
        double lowAttack = 0;
        std::array<Band,bandCount> bands {};
    };
    struct Peak { double hz = 0, power = 0; };
    struct Spectrum
    {
        std::array<Peak,32> peaks {};
        int count = 0;
        double binHz = 0;
        std::int64_t sample = -1;
    };

    void prepare(double sampleRate, int channelCount)
    {
        *this = {};
        channels = channelCount;
        rate = sampleRate;
        while (rate>7600 && stages<12) { rate*=0.5; ++stages; }
        hop = std::max(1, static_cast<int>(std::lround(rate*0.005)));
        fast.prepare(rate);
        detailed.prepare(rate);
        lowFollow = follow(1/(6.283185307179586*100),sampleRate);
        lowQuick = follow(0.004,sampleRate);
        lowSlow = follow(0.055,sampleRate);
    }

    bool push(loudness::dsp::Stereo x)
    {
        ++clock;
        double lowPower = 0.0;
        for (int c=0; c<channels; ++c)
        {
            low[c] += lowFollow*(x[c]-low[c]);
            lowPower += low[c]*low[c]/channels;
        }
        lowFast += lowQuick*(lowPower-lowFast);
        lowBed += lowSlow*(lowPower-lowBed);
        double l=x[0], r=channels==2 ? x[1] : 0.0;
        for (int s=0; s<stages; ++s)
        {
            const bool ready=decimate[0][s].push(l);
            if (channels==2) decimate[1][s].push(r);
            if (!ready) return false;
        }
        ring[write]={l,r};
        write=(write+1)&511;
        if (++tick<hop) return false;
        tick=0;
        fast.measure(ring,write,rate,channels,clock);
        if ((frameNumber++&1)==0) detailed.measure(ring,write,rate,channels,clock);
        measureActivity();
        return true;
    }

    const Frame& frame() const { return evidence; }
    const Spectrum& quickSpectrum() const { return fast.spectrum; }
    const Spectrum& sustainedSpectrum() const { return detailed.spectrum; }
    double interval() const { return hop/rate; }
    static int bandFor(double hz)
    {
        return std::clamp(static_cast<int>(std::upper_bound(edges.begin(),edges.end(),hz)-edges.begin())-1,0,bandCount-1);
    }

private:
    using Complex = std::complex<double>;
    static constexpr double tau = 6.2831853071795864769;
    static double unit(double x) { return std::clamp(x,0.0,1.0); }
    static double follow(double seconds,double sampleRate) { return -std::expm1(-1/(seconds*sampleRate)); }
    template <int Size>
    struct Transform
    {
        std::array<Complex,Size> fft {};
        std::array<Complex,Size/2> twiddle {};
        std::array<int,Size> reverse {};
        std::array<double,Size> window {};
        std::array<double,Size/2+1> power {};
        Spectrum spectrum;
        int end = 0;

        void prepare(double sampleRate)
        {
            spectrum.binHz=sampleRate/Size;
            end=static_cast<int>(0.46*Size);
            for (int i=0; i<Size; ++i)
            {
                reverse[i]=reverse[i/2]/2+(i%2)*Size/2;
                window[i]=0.5-0.5*std::cos(tau*i/Size);
                if (i<Size/2) twiddle[i]=std::polar(1.0,-tau*i/Size);
            }
        }

        void measure(const std::array<Complex,512>& ring,int write,double rate,int channels,std::int64_t clock)
        {
            for (int i=0; i<Size; ++i) fft[reverse[i]]=ring[(write+512-Size+i)&511]*window[i];
            for (int width=2; width<=Size; width*=2)
                for (int first=0; first<Size; first+=width)
                    for (int j=0; j<width/2; ++j)
                    {
                        const auto a=fft[first+j], b=fft[first+j+width/2]*twiddle[j*Size/width];
                        fft[first+j]=a+b;
                        fft[first+j+width/2]=a-b;
                    }
            double strongest=0;
            for (int k=1; k<=end; ++k)
            {
                // Sum the two packed real FFT powers without unpacking phases.
                power[k]=(std::norm(fft[k])+std::norm(fft[Size-k]))/(channels*Size*Size*0.375);
                strongest=std::max(strongest,power[k]);
            }
            spectrum.count=0;
            spectrum.sample=clock;
            for (int k=2; k<end; ++k)
            {
                const double p=power[k], bin=spectrum.binHz;
                if (p<std::max(2.e-13,0.0007*strongest) || p<=power[k-1] || p<power[k+1]) continue;
                const double left=std::log(std::max(1.e-24,power[k-1])/p);
                const double right=std::log(std::max(1.e-24,power[k+1])/p);
                const double offset=0.5*(left-right)/(left+right);
                const double hz=(k+offset)*bin;
                if (hz<45 || hz>std::min(2550.0,0.44*rate)) continue;
                const double level=p*std::exp(-0.25*(left-right)*offset);
                if (spectrum.count<static_cast<int>(spectrum.peaks.size()))
                    spectrum.peaks[spectrum.count++]={hz,level};
            }
        }
    };

    void measureActivity()
    {
        std::array<double,bandCount> sum {}, novel {}, resolved {}, earlyResolved {};
        for (int k=1; k<=fast.end; ++k)
        {
            const int b=bandFor(k*fast.spectrum.binHz);
            const double p=fast.power[k];
            const int reach=std::min(3,1+k/45);
            double reference=0;
            for (int j=std::max(1,k-reach); j<=std::min(fast.end,k+reach); ++j)
                reference=std::max(reference,previous[j]);
            novel[b]+=std::max(0.0,p-1.4*reference);
            sum[b]+=p;
        }
        previous=fast.power;
        resolvedPower(detailed,resolved);
        resolvedPower(fast,earlyResolved);
        evidence.sample=clock;
        evidence.lowAttack=unit((lowFast/(lowBed+1.e-10)-1.6)/2.4);
        double weight=0, noise=0, tonal=0, transient=0, percussive=0;
        for (int b=0; b<bandCount; ++b)
        {
            auto& out=evidence.bands[b];
            const double p=sum[b], relevance=unit(p/(p+1.e-9));
            out.power=p;
            const double rise=unit((p/(out.sustainedPower+1.e-10)-1.7)/3.0);
            out.sustainedPower+=0.09*(p-out.sustainedPower);
            const double stationary=unit(std::max(resolved[b],0.65*earlyResolved[b])/(p+1.e-10));
            const double flux=unit(1.8*novel[b]/(p+1.e-10));
            const double attack=std::max(flux,0.58*rise)*relevance;
            out.transient=std::max(attack,0.63*out.transient);
            out.tonal=stationary*relevance;
            out.noise=(1-out.tonal)*(1-0.7*out.transient)*relevance;
            out.percussive=out.transient*(1-0.75*out.tonal);
            if (b==0) out.percussive=std::max(out.percussive,evidence.lowAttack);
            out.contamination=unit(0.85*out.percussive+0.65*out.noise);
            const double w=std::sqrt(p);
            weight+=w;
            transient+=w*out.transient; percussive+=w*out.percussive;
            noise+=w*out.noise; tonal+=w*out.tonal;
        }
        evidence.transient=transient/(weight+1.e-12);
        evidence.percussive=percussive/(weight+1.e-12);
        evidence.tonal=tonal/(weight+1.e-12);
        evidence.noise=noise/(weight+1.e-12);
        evidence.lowOpportunity=evidence.bands[0].percussive*unit(lowFast/(lowFast+1.e-7));
    }

    template <int Size>
    static void resolvedPower(const Transform<Size>& transform,std::array<double,bandCount>& resolved)
    {
        for (int p=0; p<transform.spectrum.count; ++p)
        {
            const auto& peak=transform.spectrum.peaks[p];
            const int k=static_cast<int>(std::lround(peak.hz/transform.spectrum.binHz));
            const auto& power=transform.power;
            const double pedestal=std::max(power[std::max(1,k-2)],power[std::min(transform.end,k+2)]);
            resolved[bandFor(peak.hz)]+=1.5*peak.power*unit(1-pedestal/(peak.power+1.e-20));
        }
    }

    int channels=0, stages=0, hop=1, write=0, tick=0;
    unsigned frameNumber=0;
    std::int64_t clock=-1;
    double rate=0, lowFast=0, lowBed=0, lowFollow=0, lowQuick=0, lowSlow=0;
    std::array<double,2> low {};
    std::array<std::array<loudness::dsp::HalfBandDecimator,12>,2> decimate {};
    std::array<Complex,512> ring {};
    Transform<256> fast;
    Transform<512> detailed;
    std::array<double,129> previous {};
    Frame evidence;
};
}
