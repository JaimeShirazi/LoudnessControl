#pragma once

#include "BassPrototypes.h"
#include "TonalActivity.h"
#include <cstdint>

namespace bass_test
{
// Two overlapping donor lanes at 2x, with a shared half-band output stage.
// All delay and filter storage is fixed. Construct a fresh instance on reset.
class TrebleReconstruction
{
public:
    enum class Mode { saturation, detail };
    static constexpr int latency=15;

    TrebleReconstruction(double rate,int channels,Mode mode)
      : channels(channels), detail(mode==Mode::detail), levelFast(follow(0.008,rate)),
        levelSlow(follow(0.080,rate)), change(follow(0.016,rate))
    {
        const double scale=std::min(1.0,rate/36000);
        donor[0].configure(rate,scale,750,3200,3100,10500);
        donor[1].configure(rate,scale,2250,6300,5500,15500);
        noiseHp[0].set(4900*scale,rate,true); noiseLp[0].set(8700*scale,rate,false);
        noiseHp[1].set(8400*scale,rate,true); noiseLp[1].set(14700*scale,rate,false);
        activityHigh.set(7250*scale,rate,true);
        double sum=0;
        for (int i=0; i<8; ++i)
        {
            const double k=2*i-15, angle=tau*k/30;
            const double window=0.42+0.5*std::cos(angle)+0.08*std::cos(2*angle);
            halfBand[i]=window*std::sin(0.25*tau*k)/(0.5*tau*k);
            sum+=halfBand[i];
        }
        for (auto& c:halfBand) c*=0.25/sum;
    }

    Stereo push(Stereo x,const TonalActivity::Frame* analysis)
    {
        if (analysis)
        {
            diffuse=0.25+0.75*std::max(analysis->bands[5].noise,analysis->bands[6].noise);
            attack=analysis->transient;
        }
        std::array<std::array<double,2>,2> filtered {};
        double highPower=0;
        for (int c=0; c<channels; ++c)
        {
            const double t=activityHigh.run(c,x[c]);
            highPower+=t*t;
            for (int b=0; b<2; ++b)
                filtered[b][c]=donor[b].in2.run(c,donor[b].in1.run(c,donor[b].hp.run(c,x[c])));
        }
        existingHigh+=levelFast*(highPower/channels-existingHigh);
        for (int b=0; b<2; ++b)
        {
            auto& lane=donor[b];
            double w=0;
            for (int c=0; c<channels; ++c)
            {
                const double p=filtered[b][c]*filtered[b][c];
                lane.power[c]+=levelFast*(p-lane.power[c]);
                w+=lane.power[c];
            }
            lane.level+=levelSlow*(w/channels-lane.level);
        }
        if ((clock&31)==0)
        {
            for (int b=0; b<2; ++b)
            {
                auto& lane=donor[b];
                const double body=std::sqrt(lane.level);
                lane.target=std::clamp(0.58/(0.027+body),1.8,13.0);
                // Restrict the receiving lane where the source is already
                // bright. Keep a meaningful floor for ordinary detailing.
                const double occupied=existingHigh/(donor[0].level+donor[1].level+1.e-9);
                lane.sendTarget=1-(b==0 ? 0.28 : 0.65)*unit(occupied)*(0.74+0.26*attack);
                if (detail)
                {
                    const double coherent=lane.curvatureCross*lane.curvatureCross
                        /(lane.curvaturePower*lane.centrePower+1.e-35);
                    lane.airTarget=unit(1.35*(1-coherent))*(1-0.75*unit(2.5*occupied));
                }
            }
        }
        std::array<std::array<double,2>,2> shaped {};
        for (int b=0; b<2; ++b)
        {
            auto& lane=donor[b];
            lane.drive+=change*(lane.target-lane.drive);
            lane.send+=change*(lane.sendTarget-lane.send);
            if (detail) lane.airMix+=change*(lane.airTarget-lane.airMix);
            double centre=0, curvature=0, cross=0;
            for (int c=0; c<channels; ++c)
            {
                auto& h=lane.samples[c];
                h[position]=filtered[b][c];
                if (detail)
                {
                    const double previous=h[(position+15)&15];
                    const double second=h[position]-2*previous+h[(position+14)&15];
                    centre+=previous*previous; curvature+=second*second; cross+=previous*second;
                }
                const double even=2*convolve(h);
                const double odd=h[(position+9)&15];
                shaped[c][0]+=excite(lane,c,even,b);
                shaped[c][1]+=excite(lane,c,odd,b);
            }
            // The second difference of a sine is a constant times its
            // centre sample. Its prediction error is useful above the
            // shared decimated spectrum's range as well as within it.
            if (detail)
            {
                lane.centrePower+=levelFast*(centre-lane.centrePower);
                lane.curvaturePower+=levelFast*(curvature-lane.curvaturePower);
                lane.curvatureCross+=levelFast*(cross-lane.curvatureCross);
            }
        }
        Stereo output {};
        const auto air=detail ? noise() : std::array<double,2>{};
        for (int c=0; c<channels; ++c)
        {
            downEven[c][position]=shaped[c][0];
            downOdd[c][position]=shaped[c][1];
            output[c]=loudness::dsp::finiteFloat(convolve(downEven[c])+0.5*downOdd[c][(position+8)&15]+air[c]);
        }
        position=(position+1)&15;
        ++clock;
        return output;
    }

private:
    struct Lane
    {
        Filter hp,in1,in2,receive1,receive2,ceiling;
        std::array<std::array<double,16>,2> samples {};
        std::array<double,2> power {};
        double level=0, drive=2, target=2, send=1, sendTarget=1;
        double centrePower=0,curvaturePower=0,curvatureCross=0,airTarget=0,airMix=0;
        void configure(double rate,double scale,double lower,double upper,double receive,double top)
        {
            hp.set(lower*scale,rate,true);
            in1.set(upper*scale,rate,false); in2.set(upper*scale,rate,false);
            receive1.set(receive*scale,2*rate,true); receive2.set(receive*scale,2*rate,true);
            ceiling.set(top*scale,2*rate,false);
        }
    };

    static double follow(double seconds,double rate) { return -std::expm1(-1/(seconds*rate)); }
    static double unit(double x) { return std::clamp(x,0.0,1.0); }

    double convolve(const std::array<double,16>& h) const
    {
        double sum=0;
        for (int i=0; i<8; ++i)
            sum+=halfBand[i]*(h[(position+16-i)&15]+h[(position+1+i)&15]);
        return sum;
    }

    double excite(Lane& lane,int c,double x,int band) const
    {
        const double u=x*lane.drive, sq=u*u;
        // The odd term subtracts the tangent on this very sample. Both terms
        // have zero small-signal slope and need no unmatched dry subtraction.
        const double odd=x*(1/std::sqrt(1+sq)-1);
        const double even=(sq/(1+sq))/lane.drive;
        const double balance=band==0 ? 0.72 : 0.56;
        const double generated=(detail ? 0.76 : 1.0)*(balance*even+0.62*odd);
        return lane.send*lane.ceiling.run(c,lane.receive2.run(c,lane.receive1.run(c,generated)));
    }

    std::array<double,2> noise()
    {
        std::array<double,2> result {};
        for (int b=0; b<2; ++b)
        {
            rng^=rng<<13; rng^=rng>>17; rng^=rng<<5;
            const double white=2.0*rng/4294967296.0-1.0;
            const double texture=noiseLp[b].run(0,noiseHp[b].run(0,white));
            const auto& lane=donor[b];
            for (int c=0; c<channels; ++c)
            {
                const double p=lane.power[c];
                const double level=std::sqrt(p);
                const double activity=level/(0.008+level);
                const double envelope=level*activity*diffuse*lane.send*lane.airMix*(b==0 ? 0.39 : 0.31);
                const double delayed=airHistory[b][c][(position+1)&15];
                airHistory[b][c][position]=envelope;
                result[c]+=delayed*texture;
            }
        }
        return result;
    }

    int channels,position=0;
    bool detail;
    double levelFast,levelSlow,change,existingHigh=0,diffuse=0.25,attack=0;
    std::uint64_t clock=0;
    std::uint32_t rng=0x752bf43d;
    std::array<Lane,2> donor {};
    std::array<double,8> halfBand {};
    std::array<std::array<double,16>,2> downEven {},downOdd {};
    std::array<std::array<std::array<double,16>,2>,2> airHistory {};
    std::array<Filter,2> noiseHp {},noiseLp {};
    Filter activityHigh;
};
}
