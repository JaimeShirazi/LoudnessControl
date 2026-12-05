#pragma once

#include "BassPrototypes.h"
#include "TonalActivity.h"
#include <utility>

namespace bass_test
{
// Consumes the same dry samples and published TonalActivity evidence as the
// harmonic path. Render one candidate or its causal, source-derived donor.
class PercussiveReconstruction
{
public:
    enum class Mode { nonlinear, resonator };
    struct Evidence
    {
        std::int64_t onset=-1;
        double bodyRise=0, shoulderRise=0, frequency=0, harmonicSpacing=0;
        double confidence=0, bodyFraction=0, gain=0, bodyPower=0, shoulderPower=0;
    };

    PercussiveReconstruction(double rate,int channels,Mode mode,bool monitor)
      : rate(rate), channels(channels), mode(mode), monitor(monitor),
        quick(follow(0.004,rate)), slow(follow(0.075,rate)),
        open(follow(0.004,rate)), close(follow(0.013,rate)), shapeFollow(follow(0.011,rate)),
        donorStride(std::max(1,static_cast<int>(std::lround(rate/2000))))
    {
        body.high.set(32,rate,true); body.low.set(116,rate,false);
        shoulder.high.set(105,rate,true); shoulder.low.set(370,rate,false);
        edge.high.set(420,rate,true); edge.low.set(1900,rate,false);
        rectifierDC.set(34,rate,true);
        receiving.set(112,rate,false); receiving2.set(112,rate,false);
        setResonance(65,0.85);
    }

    Stereo push(Stereo input,const TonalActivity& activity,bool published)
    {
        ++clock;
        const auto low=body.push(input,channels,quick,slow);
        const auto donor=shoulder.push(input,channels,quick,slow);
        edge.push(input,channels,quick,slow);
        shape+=shapeFollow*(body.fast+shoulder.fast-shape);
        if (++donorTick==donorStride)
        {
            donorHistory[donorWrite]=donor;
            donorWrite=(donorWrite+1)%donorHistory.size();
            donorTick=0;
        }
        // Use same-direction crossings in the strongest channel at the
        // decision point. Separate memories keep stereo source changes safe.
        for (int c=0; c<channels; ++c)
        {
            if (lastLow[c]<=0 && low[c]>0)
            {
                const auto period=clock-lastCross[c];
                if (lastCross[c]>=0 && period>=rate/118 && period<=rate/32)
                {
                    previousHz[c]=periodHz[c];
                    periodHz[c]=rate/period;
                    frequencyTime[c]=clock;
                }
                lastCross[c]=clock;
            }
            lastLow[c]=low[c];
        }
        if (published) decide(activity);
        state.gain+=(gainTarget>state.gain ? open : close)*(gainTarget-state.gain);
        directBlend+=open*(directTarget-directBlend);
        Stereo y {};
        for (int c=0; c<channels; ++c)
        {
            if (monitor)
            {
                y[c]=loudness::dsp::finiteFloat(state.gain*(directBlend*low[c]+(1-directBlend)*donor[c]));
                continue;
            }
            // The short event window is upstream of the resonator. Its tail
            // comes from the filter state and remains continuous on retrigger.
            const double nonlinear=rectifierDC.run(c,std::abs(donor[c]));
            const double excitation=state.gain*(directBlend*low[c]+1.85*(1-directBlend)*nonlinear);
            const double wet=mode==Mode::resonator ? resonate(c,excitation)
                                                  : receiving2.run(c,receiving.run(c,excitation));
            y[c]=loudness::dsp::finiteFloat(wet);
        }
        return y;
    }

    const Evidence& evidence() const { return state; }

private:
    struct Band
    {
        Filter high,low;
        double fast=0, bed=0;
        std::array<double,2> channelPower {};
        std::array<double,2> push(Stereo input,int channels,double quick,double slow)
        {
            std::array<double,2> sample {};
            double power=0;
            for (int c=0; c<channels; ++c)
            {
                sample[c]=low.run(c,high.run(c,input[c]));
                const double p=sample[c]*sample[c];
                channelPower[c]+=quick*(p-channelPower[c]);
                power+=p;
            }
            power/=channels;
            fast+=quick*(power-fast);
            bed+=slow*(power-bed);
            return sample;
        }
    };
    static double follow(double seconds,double rate) { return -std::expm1(-1/(seconds*rate)); }
    static double unit(double x) { return std::clamp(x,0.0,1.0); }

    std::pair<double,double> donorPeriod() const
    {
        const double reducedRate=rate/donorStride;
        const int lowLag=static_cast<int>(std::ceil(reducedRate/108));
        constexpr int width=32;
        double best=0, shorter=0, frequency=0;
        for (int lag=static_cast<int>(std::ceil(reducedRate/245)); lag<=static_cast<int>(reducedRate/44); ++lag)
        {
            double a=0,b=0,cross=0;
            for (int i=0; i<width; ++i)
            {
                const auto& now=donorHistory[(donorWrite+128-1-i)&127];
                const auto& past=donorHistory[(donorWrite+128-1-i-lag)&127];
                for (int ch=0; ch<channels; ++ch)
                {
                    a+=now[ch]*now[ch]; b+=past[ch]*past[ch]; cross+=now[ch]*past[ch];
                }
            }
            const double score=cross/(std::sqrt(a*b)+1.e-12)*unit(3*a/(b+1.e-12));
            if (lag<lowLag-2) shorter=std::max(shorter,score);
            if (lag>=lowLag && score>best) { best=score; frequency=reducedRate/lag; }
        }
        // A strongly periodic higher donor can correlate at its second cycle
        // too. That alone is weak evidence for a missing lower body.
        return {frequency,best*unit((0.92-shorter)/0.20)};
    }

    // Strongest adjacent pair with independent support. Only used for events
    // with insufficient measurable low body and a decaying shoulder.
    static std::pair<double,double> missingBody(const TonalActivity::Spectrum& spectrum)
    {
        double best=0, hz=0;
        for (int i=0; i<spectrum.count; ++i)
        {
            const auto a=spectrum.peaks[i];
            if (a.hz<115 || a.hz>330) continue;
            for (int j=i+1; j<spectrum.count; ++j)
            {
                const auto b=spectrum.peaks[j];
                const double gap=b.hz-a.hz;
                if (gap>110 || b.hz>425) break;
                if (gap<40) continue;
                const double order=std::round(a.hz/gap);
                const double fit=unit(1-std::abs(a.hz-order*gap)/(0.16*gap));
                if (order<2 || order>5 || fit==0) continue;
                for (int k=0; k<spectrum.count; ++k)
                {
                    if (k==i || k==j) continue;
                    const auto p=spectrum.peaks[k];
                    const int h=static_cast<int>(std::round(p.hz/gap));
                    if (h<2 || h>7 || p.hz>560 || h==order || h==order+1) continue;
                    const double agree=unit(1-std::abs(p.hz-h*gap)/(0.22*gap));
                    const double score=fit*agree*std::min({a.power,b.power,2*p.power});
                    if (score>best) { best=score; hz=gap; }
                }
            }
        }
        return {hz,best};
    }

    void decide(const TonalActivity& activity)
    {
        const auto& f=activity.frame();
        state.bodyPower=body.fast; state.shoulderPower=shoulder.fast;
        state.bodyRise=unit((body.fast/(body.bed+1.e-10)-1.6)/3.5);
        state.shoulderRise=unit((shoulder.fast/(shoulder.bed+1.e-10)-1.6)/3.5);
        state.bodyFraction=body.fast/(body.fast+shoulder.fast+edge.fast+1.e-12);
        const double total=body.fast+shoulder.fast+edge.fast;

        const int dominant=body.channelPower[0]>=body.channelPower[1] ? 0 : 1;
        const bool recent=clock-frequencyTime[dominant]<0.026*rate;
        const double measured=recent ? periodHz[dominant] : 0;
        const double lowEvidence=std::max(f.lowOpportunity,0.65*f.bands[0].percussive);
        const double bodyMotion=unit((state.bodyFraction-0.24)/0.48);
        const double sharedAttack=std::max(f.bands[1].transient,f.bands[2].transient);
        const double lowOnset=std::max(state.bodyRise,lowEvidence);
        const double lowScore=lowOnset*bodyMotion*unit((body.fast/(body.bed+1.e-10)-1)/1.5);
        const double midScore=state.shoulderRise*unit((shoulder.fast/(total+1.e-12)-0.41)/0.40)
                              *std::max(sharedAttack,0.25*state.shoulderRise);

        double age=state.onset<0 ? 1.0 : (clock-state.onset)/rate;
        const double shortPower=body.fast+shoulder.fast;
        if (age>=0.040) trough=std::min(trough,shape);
        const bool previousHitDecayed=trough<0.48*shapePeak;
        const double renewed=age<0.11 && previousHitDecayed && shortPower>0.40*eventPeak
            ? bodyMotion*unit((shortPower/(trough+1.e-10)-2.4)/2.5)*unit((shortPower/(shape+1.e-10)-1.15)/0.7) : 0;
        const double overall=std::max({lowScore,midScore,renewed});
        // The activity window and time-domain release allow a new hit after
        // the previous peak has dropped. Periodic crest alone cannot rearm it.
        if (age>=0.055 && total>2.e-7 && overall>0.25 &&
            (age>0.11 || renewed>0.28 || shortPower>eventPeak*1.25))
        {
            state.onset=clock;
            age=0;
            eventPeak=shortPower;
            shapePeak=trough=shape;
            onsetScore=overall;
            state.harmonicSpacing=0;
            eventHadBody=std::max(lowScore,renewed)>0.23;
        }
        gainTarget=0;
        if (age>=0.095) { state.confidence=0; return; }
        eventPeak=std::max(eventPeak,shortPower);
        shapePeak=std::max(shapePeak,shape);
        const double decay=shortPower/(eventPeak+1.e-12);
        const double falling=unit((0.94-shape/(shapePeak+1.e-12))/0.23);
        const double tail=unit((0.090-age)/0.041);
        const double endOfAttack=1-unit((age-0.025)/0.017)*unit((decay-0.48)/0.48);
        if (bodyMotion>0.45 && lowScore>0.24 && age<0.025) eventHadBody=true;
        const double kickCharacter=unit((state.bodyFraction-0.22)/0.5);
        if (eventHadBody && measured>0)
        {
            state.frequency=std::clamp(measured,40.0,108.0);
            directTarget=0.88;
            const bool localCycle=frequencyTime[dominant]>state.onset+rate/100;
            const double pitchFall=localCycle ? unit((previousHz[dominant]/measured-1.045)/0.075) : 0;
            const double shapeEvidence=std::max(pitchFall,falling);
            gainTarget=0.95*unit(1.3*onsetScore)*kickCharacter*endOfAttack*tail*(0.18+0.82*shapeEvidence);
        }
        else if (age>=0.019 && (decay<0.82 || falling>0))
        {
            const auto [gap,pair]=missingBody(activity.sustainedSpectrum());
            const auto [period,agreement]=donorPeriod();
            const bool partials=gap>0 && pair>0.008*shoulder.fast;
            if (partials || (age<0.058 && agreement>0.59))
            {
                state.harmonicSpacing=partials ? gap : period;
                state.frequency=state.harmonicSpacing;
                directTarget=0.03;
                const double support=partials ? 1.0 : 0.8*unit((agreement-0.53)/0.23);
                gainTarget=1.50*unit(1.5*onsetScore)*tail*std::max(0.48,falling)*support;
            }
        }
        state.confidence=gainTarget;
        if (gainTarget>0 && mode==Mode::resonator)
        {
            // Broader while the attack is evolving, narrower on a clear
            // decaying body. Bound Q to keep ringing to a few cycles.
            resonanceHz+=0.48*(state.frequency-resonanceHz);
            setResonance(resonanceHz,1.0+0.85*unit(1-decay));
        }
    }

    void setResonance(double hz,double q)
    {
        const double g=std::tan(0.5*tau*hz/rate);
        damping=1/q;
        a1=1/(1+g*(g+damping)); a2=g*a1; a3=g*a2;
    }

    double resonate(int c,double input)
    {
        auto& s=resonance[c];
        const double v3=input-s[1];
        const double v1=a1*s[0]+a2*v3;
        const double v2=s[1]+a2*s[0]+a3*v3;
        s[0]=2*v1-s[0]; s[1]=2*v2-s[1];
        return damping*v1;
    }

    double rate;
    int channels;
    Mode mode;
    bool monitor;
    double quick,slow,open,close,shapeFollow;
    int donorStride,donorTick=0;
    std::size_t donorWrite=0;
    std::array<std::array<double,2>,128> donorHistory {};
    Band body,shoulder,edge;
    Filter rectifierDC,receiving,receiving2;
    std::array<std::array<double,2>,2> resonance {};
    std::array<double,2> lastLow {},periodHz {},previousHz {};
    std::array<std::int64_t,2> lastCross {-1,-1},frequencyTime {-1000000,-1000000};
    std::int64_t clock=-1;
    double eventPeak=0,shape=0,shapePeak=0,trough=0,onsetScore=0,gainTarget=0,directTarget=0,directBlend=0;
    double resonanceHz=65,damping=0,a1=0,a2=0,a3=0;
    bool eventHadBody=false;
    Evidence state;
};
}
