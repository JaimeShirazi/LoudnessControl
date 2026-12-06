#pragma once

#include "BassPrototypes.h"

namespace bass_test
{
// Standalone treble auditions. Both return an additive wet signal.
class SourceTreble
{
public:
    enum class Mode { contour, grain };

    SourceTreble(double rate, int channelCount, Mode candidate)
        : channels(channelCount), mode(candidate),
          hop(std::clamp(int(std::lround(rate*.002)), 12, 256)),
          search(std::clamp(int(std::lround(rate*.00048)), 3, 64)),
          firDelay(std::clamp(int(std::lround(rate/3000)),8,64)),
          fast(-std::expm1(-1/(rate*.004))), slow(-std::expm1(-1/(rate*.045)))
    {
        const double scale = std::min(1.0, rate/40000.0);
        donorHp.set(1550*scale,rate,true);
        donorLp.set(6200*scale,rate,false);
        donorStop.set(6200*scale,rate,false);
        highMeter.set(5400*scale,rate,true);
        generatedHp.set(3300*scale,rate,true);
        generatedLp.set(std::min(14400*scale,.39*rate),rate,false);
        constexpr std::array<double,7> centres {1550,1953,2461,3100,3906,4921,6200};
        for (size_t j=0; j<lanes.size(); ++j)
        {
            const double f=centres[j]*scale/rate;
            const double r=std::exp(-tau*.225*f);
            lanes[j].pole=std::polar(r,tau*f);
            lanes[j].feed=1-r;
            lanes[j].weight=std::min(1.0,3500/centres[j]);
        }
        // Symmetric windowed bandpass for phase-aligned reuse of existing detail.
        for (int j=0; j<=firDelay; ++j)
        {
            const double lo=3900*scale/rate, hi=std::min(15500*scale/rate,.43);
            const double window=.42+.5*std::cos(.5*tau*j/firDelay)+.08*std::cos(tau*j/firDelay);
            textureFir[j]=window*(j ? (std::sin(tau*hi*j)-std::sin(tau*lo*j))/(.5*tau*j) : 2*(hi-lo));
        }
        // Exact DC rejection including at unusually high host rates.
        double dc=textureFir[0];
        for (int j=1; j<=firDelay; ++j) dc+=2*textureFir[j];
        textureFir[0]-=dc;
        for (int j=0; j<hop; ++j) fade[j]=.5-.5*std::cos(.5*tau*j/hop);
    }

    int latency() const { return mode==Mode::grain ? std::max(firDelay,hop+search+1) : firDelay; }

    Stereo push(Stereo x)
    {
        input[pos]=x;
        double donorPower=0, topPower=0;
        for (int c=0; c<channels; ++c)
        {
            const double v=donorStop.run(c,donorLp.run(c,donorHp.run(c,x[c])));
            donor[pos][c]=loudness::dsp::finiteFloat(v);
            donorPower+=v*v;
            const double high=highMeter.run(c,x[c]);
            topPower+=high*high;
        }
        immediate+=fast*(donorPower/channels-immediate);
        body+=slow*(donorPower/channels-body);
        top+=fast*(topPower/channels-top);
        // One linked send. Strong fricatives and sudden broadband edges already
        // carry detail. A stationary, dark harmonic donor keeps its articulation.
        if ((pos&15)==0)
        {
            const double occupied=top/(immediate+top+1.e-10);
            const double attack=std::max(0.0,immediate-body)/(immediate+body+1.e-10);
            target=(1-.76*occupied)*(1-.37*attack);
        }
        send+=fast*(target-send);
        Stereo wet {};
        if (mode==Mode::grain && age==0) launchGrain();
        for (int c=0; c<channels; ++c)
        {
            double v;
            if (mode==Mode::grain)
            {
                const double previous=oldLevel*grainSample(oldLag,oldFraction,c);
                const double next=newLevel*grainSample(newLag,newFraction,c);
                v=.60*(previous+fade[age]*(next-previous));
            }
            else
            {
                v=0;
                for (auto& lane:lanes) v+=lane.doubleBand(c,x[c]);
                v*=.30;
            }
            const double generated=generatedLp.run(c,generatedHp.run(c,v));
            nonlinear[pos][c]=loudness::dsp::finiteFloat(generated*send);
            const int align=latency();
            double detail=textureFir[0]*input[index(align)][c];
            for (int j=1; j<=firDelay; ++j)
                detail+=textureFir[j]*(double(input[index(align-j)][c])+input[index(align+j)][c]);
            const double lift=mode==Mode::contour ? .65 : .31;
            wet[c]=loudness::dsp::finiteFloat(lift*detail*(.4+.6*send)
                + nonlinear[index(mode==Mode::grain ? 0 : align)][c]);
        }
        if (mode==Mode::grain)
        {
            --oldLag;
            --newLag;
            if (++age==hop) age=0;
        }
        pos=(pos+1)&mask;
        return wet;
    }

private:
    struct Lane
    {
        Complex pole {};
        double feed=0,weight=1;
        std::array<std::array<Complex,4>,2> state {};
        double doubleBand(int c,double x)
        {
            Complex z(x,0);
            for (auto& s:state[c]) { s=pole*s+feed*z; z=s; }
            // Only the second harmonic for an isolated analytic sinusoid.
            // Normalise gently in the complex envelope domain, once per lane.
            return 2*weight*(z.real()*z.real()-z.imag()*z.imag())/std::sqrt(std::norm(z)+.000012);
        }
    };

    static constexpr int mask=1023;
    int index(int lag) const { return (pos-lag+mask+1)&mask; }

    double grainSample(int lag, double fraction, int c) const
    {
        const double a=donor[index(lag)][c];
        return a+fraction*(donor[index(lag+1)][c]-a);
    }

    void launchGrain()
    {
        oldLag=newLag;
        oldFraction=newFraction;
        oldLevel=newLevel;
        const int nominal=latency()+hop;
        if (!started) { oldLag=nominal-hop; started=true; }
        double best=-2;
        int offset=0;
        // Compare the two waveform trajectories using only samples already
        // received. One offset serves both channels, including side-only audio.
        const int stride=std::max(1,hop/70);
        const int length=std::min(hop,32*stride);
        std::array<double,129> scores;
        for (int shift=-search; shift<=search; ++shift)
        {
            double cross=0, energy=1.e-9;
            for (int j=0; j<length; j+=stride)
            {
                // Sample the donor densely enough to distinguish the two
                // sides of a high-frequency cycle at 44.1 as well as 48 kHz.
                const auto& b=donor[index(nominal+shift-j)];
                for (int c=0; c<channels; ++c)
                {
                    const double u=grainSample(oldLag-j,oldFraction,c), v=b[c];
                    cross+=u*v;
                    energy+=u*u+v*v;
                }
            }
            const double score=2*cross/energy-.045*std::abs(shift)/search;
            scores[shift+search]=score;
            if (score>best) { best=score; offset=shift; }
        }
        double fraction=0;
        if (std::abs(offset)<search)
        {
            const double left=scores[offset+search-1],right=scores[offset+search+1];
            fraction=std::clamp(.5*(right-left)/std::max(1.e-12,2*best-left-right),-.5,.5);
        }
        newLag=nominal+offset+(fraction<0 ? -1 : 0);
        newFraction=fraction<0 ? 1+fraction : fraction;
        // Strongly repeating carrier waves already have a distinctive pitch.
        // Keep their octave below the reused detail. Change gain on the new
        // grain only so the overlap itself ramps between decisions.
        newLevel=1-.64*std::clamp((best-.30)/.65,0.0,1.0);
    }

    int channels;
    Mode mode;
    int hop,search,firDelay,pos=0,age=0,oldLag=0,newLag=0;
    double oldLevel=1,newLevel=1,oldFraction=0,newFraction=0;
    bool started=false;
    double fast,slow,immediate=0,body=0,top=0,target=1,send=1;
    std::array<double,256> fade {};
    std::array<double,65> textureFir {};
    std::array<Lane,7> lanes {};
    Filter donorHp,donorLp,donorStop,highMeter,generatedHp,generatedLp;
    std::array<Stereo,mask+1> input {},donor {},nonlinear {};
};
}
