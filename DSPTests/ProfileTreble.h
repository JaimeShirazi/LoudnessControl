#pragma once

#include "BassPrototypes.h"

namespace bass_test
{
// CLI prototype. Both modes return the same additive, dry-phase lift.
// The optional harmonic path only sees the delayed donor at the same source time.
class ProfileTreble
{
public:
    ProfileTreble(double rate, int channelCount, bool addHarmonics)
        : channels(channelCount), extend(addHarmonics), usable(rate>=12000),
          delay(std::clamp(int(std::lround(rate/1500)), 8, 128)),
          hop(std::clamp(int(std::lround(rate/3000)), 1, 128)),
          fast(follow(.0015,rate)), sustained(follow(.045,rate)),
          reduce(follow(.003,rate)), restore(follow(.030,rate)),
          evidence(follow(.014,rate/hop))
    {
        controlRate=rate/hop;
        const double top=std::min(15000.0,.43*rate);
        for (int j=0; j<=delay; ++j)
        {
            const double lo=5050/rate, hi=top/rate;
            const double window=.42+.5*std::cos(.5*tau*j/delay)+.08*std::cos(tau*j/delay);
            taps[j]=j ? window*(std::sin(tau*hi*j)-std::sin(tau*lo*j))/(.5*tau*j) : 2*(hi-lo);
        }
        double sum=taps[0];
        for (int j=1; j<=delay; ++j) sum+=2*taps[j];
        taps[0]-=sum;

        midHp.set(1450,rate,true);
        midLp.set(3900,rate,false);
        constexpr std::array<double,4> centres {1880,2350,2940,3675};
        for (double hz:centres)
        {
            if (3*hz>.39*rate) break;
            auto& lane=lanes[count++];
            const double poleRadius=std::exp(-tau*.19*hz/rate);
            lane.pole=std::polar(poleRadius,tau*hz/rate);
            lane.feed=1-poleRadius;
        }
    }

    int latency() const { return usable ? delay : 0; }
    double currentLiftGain() const { return lift; }

    Stereo push(Stereo x)
    {
        Stereo wet {};
        if (!usable) return wet;
        history[pos]=x;
        const int centre=(pos-delay+512)&511;
        Stereo upper {};
        double midPower=0, upperPower=0;
        for (int c=0; c<channels; ++c)
        {
            double air=taps[0]*history[centre][c];
            for (int j=1; j<=delay; ++j)
                air+=taps[j]*(double(history[(centre-j+512)&511][c])+history[(centre+j)&511][c]);
            upper[c]=loudness::dsp::finiteFloat(air);
            const double donor=midLp.run(c,midHp.run(c,history[centre][c]));
            midPower+=donor*donor;
            upperPower+=air*air;
        }
        midFast+=fast*(midPower/channels-midFast);
        midBody+=sustained*(midPower/channels-midBody);
        topFast+=fast*(upperPower/channels-topFast);
        topBody+=sustained*(upperPower/channels-topBody);
        const bool update=++tick==hop;
        if (update)
        {
            tick=0;
            const double ratio=std::max(topFast/(midFast+1.e-12),topBody/(midBody+1.e-12));
            const double rise=std::max(0.0,midFast-midBody)/(midFast+midBody+1.e-12);
            const double articulation=1-smooth(.22,.82,rise);
            const double present=midBody/(midBody+2.e-8);
            // A broad brightness decision for reuse. Harmonic generation
            // requires a much steeper drop and sustained donor energy.
            liftTarget=.49*present*articulation/(1+30*ratio);
            harmonicTarget=.15*present*articulation*(1-smooth(.000035,.0012,ratio));
        }
        slew(lift,liftTarget);
        slew(harmonic,harmonicTarget);
        for (int c=0; c<channels; ++c) wet[c]=loudness::dsp::finiteFloat(lift*upper[c]);
        if (extend)
        {
            if (update) measurePulses();
            for (int b=0; b<count; ++b)
            {
                auto& lane=lanes[b];
                for (int c=0; c<channels; ++c) lane.filter(c,history[centre][c]);
                if (update) lane.measure(channels,slot,evidence);
                slew(lane.send,std::max(lane.target,.65*pulses));
                for (int c=0; c<channels; ++c)
                    wet[c]+=loudness::dsp::finiteFloat(harmonic*lane.send*lane.third(c));
            }
            if (update) slot=(slot+1)%5;
        }
        pos=(pos+1)&511;
        return wet;
    }

private:
    static double follow(double seconds,double rate) { return -std::expm1(-1/(seconds*rate)); }
    static double smooth(double lo,double hi,double x)
    {
        const double u=std::clamp((x-lo)/(hi-lo),0.0,1.0);
        return u*u*(3-2*u);
    }
    void slew(double& value,double target) const
    {
        value+=(target<value ? reduce : restore)*(target-value);
    }

    // Several partials inside a lane can beat coherently once per glottal
    // pulse. Detect repetitions in their combined donor envelope without
    // converting a period into a synthesis pitch.
    void measurePulses()
    {
        envelopes[envelopePos]=std::sqrt(midFast);
        const int newest=envelopePos;
        envelopePos=(envelopePos+1)&255;
        if ((envelopePos&15)!=0) return;
        const int lastLag=std::clamp(int(controlRate/70),2,80);
        const int firstLag=std::clamp(int(controlRate/350),1,lastLag);
        const int length=std::clamp(int(.030*controlRate),6,160);
        const double samples=(length+1)/2;
        std::array<double,81> scores {};
        double best=0;
        for (int lag=std::max(1,firstLag/2); lag<=lastLag; ++lag)
        {
            double a=0,b=0,aa=0,bb=0,ab=0;
            for (int j=0; j<length; j+=2)
            {
                const double u=envelopes[(newest-j+256)&255];
                const double v=envelopes[(newest-j-lag+256)&255];
                a+=u; b+=v; aa+=u*u; bb+=v*v; ab+=u*v;
            }
            const double covariance=ab-a*b/samples;
            const double varA=std::max(0.0,aa-a*a/samples), varB=std::max(0.0,bb-b*b/samples);
            // Regularise by the total envelope energy so tiny ripples on
            // nearly steady noise cannot yield a confident normalised score.
            if (covariance>0)
                scores[lag]=covariance*covariance/((varA+.022*aa)*(varB+.022*bb)+1.e-20);
            // A single swell or tail can match itself at many lags. A pulse
            // train also has a trough between successive peaks.
            if (lag>=firstLag)
                best=std::max(best,scores[lag]*smooth(.10,.36,scores[lag]-scores[lag/2]));
        }
        pulses=smooth(.30,.68,best);
    }

    struct Lane
    {
        Complex pole {},agreement {};
        double feed=0,power=0,oldPower=0,send=0,target=0;
        std::array<std::array<Complex,4>,2> stages {};
        std::array<Phasors,5> previous {};

        void filter(int c,double x)
        {
            Complex z(x,0);
            for (auto& state:stages[c]) { state=pole*state+feed*z; z=state; }
        }

        void measure(int channels,int slot,double k)
        {
            Complex cross {};
            double now=0,old=0;
            for (int c=0; c<channels; ++c)
            {
                const auto z=stages[c].back(), past=previous[slot][c];
                now+=std::norm(z);
                old+=std::norm(past);
                cross+=z*std::conj(past);
                previous[slot][c]=z;
            }
            power+=k*(now/channels-power);
            oldPower+=k*(old/channels-oldPower);
            agreement+=k*(cross/double(channels)-agreement);
            // A single moving partial maintains a consistent phase advance.
            // A diffuse donor or two beating partials generally do not.
            target=smooth(.56,.91,std::norm(agreement)/(power*oldPower+1.e-22));
        }

        double third(int c) const
        {
            const auto z=stages[c].back();
            // Cubing an analytic sinusoid preserves polarity and puts its
            // product at 3f. Bound drive on attacks and let quiet lanes fade.
            const double triple=z.real()*(z.real()*z.real()-3*z.imag()*z.imag());
            return 2*triple/(std::max(power,std::norm(z))+1.e-6);
        }
    };

    int channels;
    bool extend,usable;
    int delay,hop,count=0,pos=0,tick=0,slot=0;
    double fast,sustained,reduce,restore,evidence;
    double midFast=0,midBody=0,topFast=0,topBody=0,lift=0,liftTarget=0,harmonic=0,harmonicTarget=0;
    std::array<double,129> taps {};
    std::array<double,256> envelopes {};
    int envelopePos=0;
    double controlRate=0,pulses=0;
    std::array<Stereo,512> history {};
    Filter midHp,midLp;
    std::array<Lane,4> lanes {};
};
}
