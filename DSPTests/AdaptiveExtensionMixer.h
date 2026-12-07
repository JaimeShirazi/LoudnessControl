#pragma once

#include "AdaptiveReconstruction.h"
#include "PercussiveReconstruction.h"
#include "ProfileTreble.h"

namespace bass_test
{
// All dB slope values describe band power per octave, travelling outwards.
struct MixerTuning
{
    double sourceSlow=.14, sourceFast=.48;       // fraction of missing edge power requested
    double targetShare=.70;                     // additional budget at SI=1, Speed=0
    double bassRolloff=7, trebleRolloff=10;      // steepest extrapolated slope, dB/oct
    double gentleRolloff=2;                     // never extrapolate a rising edge indefinitely
    double fullSlowDb=.25, fullFastDb=1.15;      // local lift where the envelope is already occupied
    double edgeSlowDb=4,edgeFastDb=12;           // source-relative receiving power increase at a clear edge
    double targetTopDb=26;                      // ceiling on actual HF lift of a target-deficient signal
    double missingBassFloor=.012;               // fraction of projected edge usable beneath an absent note
    std::array<double,3> ceilingDb {16,20,32};   // harmonic, percussion, Lift, before joint allocation
    double harmonicPriority=.85, percussionPriority=1, eventHarmonicShare=.65;
    double lightNoiseSend=.15;                  // remaining treble budget on a noise-like top
    double controlSeconds=.004;
    double envelopeSlow=.095,envelopeFast=.032;
    double gainOpenSlow=.043,gainOpenFast=.012;
    double gainCloseSlow=.018,gainCloseFast=.005;
};

class AdaptiveExtensionMixer
{
public:
    enum class Tap { final, preSI, generated, harmonic, percussion, lift };
    struct Settings
    {
        double si=.5,speed=.5;
        bool enabled=true;
        Tap tap=Tap::final;
        // Negative = automatic, zero = muted, otherwise an absolute linear wet gain.
        std::array<double,3> fixed {-1,-1,-1};
    };
    AdaptiveExtensionMixer(double sampleRate,int channelCount,Settings settings,MixerTuning tuning={})
        : cfg(tuning),p(settings),rate(sampleRate),channels(channelCount),
          harmonic(rate,channels,AdaptiveReconstruction::Suppression::both,AdaptiveReconstruction::Monitor::generated),
          percussion(rate,channels,PercussiveReconstruction::Mode::resonator,false),lift(rate,channels,false)
    {
        delay=lift.latency();
        hop=std::max(1,int(std::lround(rate*cfg.controlSeconds)));
        dt=hop/rate;
        open=follow(1/rate,mix(cfg.gainOpenSlow,cfg.gainOpenFast,p.speed));
        close=follow(1/rate,mix(cfg.gainCloseSlow,cfg.gainCloseFast,p.speed));
        topAmplitude=loudness::dsp::fromDb(mix(mix(cfg.edgeSlowDb,cfg.edgeFastDb,p.speed),
            cfg.targetTopDb,p.si*(1-p.speed)))-1;
        for (int j=0;j<7;++j)
        {
            bands[j].active=hz[j]<.45*rate;
            const double w=tau*std::min(.44,hz[j]/rate);
            const double a=std::sin(w)*.48, norm=1/(1+a);
            bands[j].coeff={a*norm,0,-a*norm,-2*std::cos(w)*norm,(1-a)*norm};
            bands[j].alpha=follow(dt,std::max(1.8/hz[j],mix(cfg.envelopeSlow,cfg.envelopeFast,p.speed)));
        }
        bassSplit.configure(105,rate); topSplit.configure(8500,rate);
        for (int j:{0,1,5,6}) bands[j].meterSplit.configure(j<2 ? 105 : 8500,rate);
        for (int i=0;i<3;++i) ceilings[i]=loudness::dsp::fromDb(cfg.ceilingDb[i]);
        prepareReference();
    }

    int latency() const { return delay; }

    Stereo push(Stereo x)
    {
        Inputs in;
        in.dry=x;
        Stereo top {};
        if (p.enabled)
        {
            const bool ready=harmonic.push(x,in.h);
            in.p=percussion.push(x,harmonic.analysis(),ready);
            top=lift.push(x);
            const auto& f=harmonic.frame();
            in.event=std::clamp(percussion.evidence().gain,0.0,1.0);
            in.sub=std::clamp((harmonic.receiving()[0]-.10)/.90,0.0,1.0);
            in.tonal=f.tonal;
            in.noise=f.noise;
            in.attack=f.transient;
        }
        if (delay)
        {
            std::swap(in,pipe[cursor]);
            if (++cursor==delay) cursor=0;
        }
        if (!p.enabled)
            return p.tap==Tap::final || p.tap==Tap::preSI ? in.dry : Stereo {};

        for (int j=0;j<7;++j)
        {
            auto& band=bands[j];
            if (!band.active) continue;
            for (int c=0;c<channels;++c)
            {
                const double d=band.filter(0,c,in.dry[c]);
                band.block[dd]+=d*d;
                if (j==0 || j==1 || j>=5)
                {
                    const double a=band.filter(1,c,j>=5 ? top[c] : in.h[c]);
                    band.block[aa]+=a*a;
                    band.block[da]+=d*a;
                    std::array<double,5> sample {d,band.meterSplit.low(0,c,a),0,0,0};
                    sample[2]=a-sample[1];
                    if (j<2)
                    {
                        const double b=band.filter(2,c,in.p[c]);
                        band.block[bb]+=b*b; band.block[db]+=d*b; band.block[ab]+=a*b;
                        sample[3]=band.meterSplit.low(1,c,b); sample[4]=b-sample[3];
                    }
                    // Crossover and meter are both LTI. Measuring their
                    // composition here retains neighbour leakage and phase.
                    const int n=j<2 ? 5 : 3;
                    for (int u=0;u<n;++u)
                        for (int v=0;v<=u;++v) band.products[u][v]+=sample[u]*sample[v];
                }
            }
        }
        if (++tick==hop) { update(in); tick=0; }
        for (int j=0;j<4;++j)
            for (int k=0;k<(j<2 ? 2 : 1);++k)
            {
                auto& g=gains[j][k];
                g+=(targets[j][k]<g ? close : open)*(targets[j][k]-g);
            }
        Stereo out {};
        // Lift is a known scaled copy of a linear-phase passband. A weak or
        // narrow source can leak into a broad observer from below that band.
        // Bound its actual passband change even in this case, in signal units.
        const double topTrim=p.fixed[2]>=0 ? 1. : std::min(1.,topAmplitude/
            (1.e-15+lift.currentLiftGain()*std::max(gains[2][0],gains[3][0])));
        for (int c=0;c<channels;++c)
        {
            const double h=apply(in.h[c],bassSplit.low(0,c,in.h[c]),0,0);
            const double b=apply(in.p[c],bassSplit.low(1,c,in.p[c]),0,1);
            const double l=topTrim*apply(top[c],topSplit.low(0,c,top[c]),2,0);
            double value=h+b+l;
            switch (p.tap)
            {
                case Tap::harmonic: value=h; break;
                case Tap::percussion: value=b; break;
                case Tap::lift: value=l; break;
                case Tap::generated: break;
                default: value+=in.dry[c]; break;
            }
            out[c]=loudness::dsp::finiteFloat(value);
        }
        return out;
    }

private:
    static constexpr std::array<double,7> hz {62,185,480,1250,3200,6500,11500};
    enum Moment { dd,aa,bb,da,db,ab,moments };
    using Stats=std::array<double,moments>;
    struct Split
    {
        double k=0;
        std::array<std::array<double,2>,2> state {};
        void configure(double f,double rate)
        {
            const double g=std::tan(.5*tau*std::min(.44,f/rate)); k=g/(1+g);
        }
        double low(int lane,int c,double x)
        {
            auto& s=state[lane][c]; const double v=(x-s)*k; const double y=v+s; s=y+v; return y;
        }
    };
    using Gram=std::array<std::array<double,5>,5>;
    struct Band
    {
        bool active=false;
        double alpha=0;
        loudness::dsp::BiquadCoefficients coeff {};
        std::array<std::array<std::array<std::array<double,2>,2>,2>,3> state {};
        Stats block {},mean {},forecast {};
        Split meterSplit;
        Gram products {},smoothProducts {};
        double bed=0;
        double filter(int lane,int c,double x)
        {
            for (auto& stage:state[lane][c]) x=loudness::dsp::filterSample(x,coeff,stage);
            return x;
        }
    };
    struct Inputs { Stereo dry {},h {},p {}; double event=0,sub=0,tonal=0,noise=0,attack=0; };
    static double unit(double x) { return std::clamp(x,0.0,1.0); }
    static double mix(double a,double b,double v) { return a+(b-a)*v; }
    static double follow(double t,double seconds) { return -std::expm1(-t/seconds); }
    static double powDb(double d) { return std::pow(10.0,.1*d); }
    static double logPower(double p) { return 10*std::log10(std::max(1.e-18,p)); }

    // Unweighted music and speech density laws from SpectralBalance.cpp.
    // Integrate through the allocator's actual raw-audio meters during prepare.
    void prepareReference()
    {
        constexpr std::array<double,10> f {45,100,200,400,800,1600,3150,6300,8000,16000};
        constexpr std::array<double,10> v {-16,5.8,10.8,9.6,2.9,-6.1,-14.7,-20,-20.6,-37};
        const double step=std::pow(.5*rate/8,1./320);
        for (double edge=8;edge<rate*.5;edge*=step)
        {
            const double freq=edge*std::sqrt(step);
            const double musicDb=-5*std::log2(std::clamp(freq,85.,4000.)/1000)
                +13*std::min(0.,std::log2(freq/85))-8.5*std::max(0.,std::log2(freq/4000));
            double speechDb=v.back()-18*std::log2(freq/f.back());
            if (freq<=f.front()) speechDb=v.front()+16*std::log2(freq/f.front());
            else for (size_t i=1;i<f.size();++i)
                if (freq<=f[i]) { speechDb=mix(v[i-1],v[i],std::log(freq/f[i-1])/std::log(f[i]/f[i-1])); break; }
            const auto z=std::polar(1.,-tau*freq/rate);
            for (int j=0;j<7;++j)
            {
                if (!bands[j].active) continue;
                const auto& c=bands[j].coeff;
                const double response=std::norm(c.b0*(1.-z*z)/(1.+c.a1*z+c.a2*z*z));
                const double area=response*response*edge*(step-1);
                music[j]+=area*powDb(musicDb); speech[j]+=area*powDb(speechDb);
            }
        }
        for (auto* curve:{&music,&speech})
        {
            const double anchor=(*curve)[2]+(*curve)[3]+(*curve)[4];
            for (auto& value:*curve) value/=std::max(1.e-18,anchor);
        }
    }

    double extrapolate(int dest,int shoulder,int inside,double shoulderPower,double slopeLimit) const
    {
        const double span=std::abs(std::log2(hz[shoulder]/hz[inside]));
        const double slope=(logPower(bands[shoulder].mean[dd])-logPower(bands[inside].mean[dd]))/span;
        return shoulderPower*powDb(std::clamp(slope,-slopeLimit,-cfg.gentleRolloff)
                                 *std::abs(std::log2(hz[dest]/hz[shoulder])));
    }

    void update(const Inputs& in)
    {
        for (auto& band:bands)
            for (int i=0;i<moments;++i)
            {
                const double latest=band.block[i]/(hop*channels);
                band.mean[i]+=band.alpha*(latest-band.mean[i]);
                band.forecast[i]=mix(band.mean[i],latest,.28);
                band.block[i]=0;
            }
        const double mid=bands[2].mean[dd]+bands[3].mean[dd]+bands[4].mean[dd];
        const double midDb=logPower(std::max(1.e-10,mid));
        if (!started) { fastMid=slowMid=midDb; started=true; }
        fastMid+=follow(dt,.032)*(midDb-fastMid);
        slowMid+=follow(dt,.13)*(midDb-slowMid);
        modulation+=follow(dt,.65)*(std::abs(fastMid-slowMid)-modulation);
        const double u=unit((modulation-1.1)/3.5),voice=.15+.75*u*u*(3-2*u);
        const double strength=mix(cfg.sourceSlow,cfg.sourceFast,p.speed);
        std::array<double,4> edge {};
        edge[1]=extrapolate(1,2,3,bands[2].mean[dd],cfg.bassRolloff);
        edge[0]=extrapolate(0,1,2,std::max(bands[1].mean[dd],strength*edge[1]),cfg.bassRolloff);
        edge[2]=extrapolate(5,4,3,bands[4].mean[dd],cfg.trebleRolloff);
        edge[3]=extrapolate(6,5,4,std::max(bands[5].mean[dd],strength*edge[2]),cfg.trebleRolloff);
        std::array<double,4> budgets {};
        for (int j=0;j<4;++j)
        {
            const int band=j<2 ? j : j+3;
            const auto& m=bands[band].forecast;
            const double ref=mid*mix(music[band],speech[band],voice);
            const double base=m[dd]*(powDb(mix(cfg.fullSlowDb,cfg.fullFastDb,p.speed))-1);
            const double relative=std::min(strength*std::max(0.,edge[j]-m[dd]),
                (powDb(mix(cfg.edgeSlowDb,cfg.edgeFastDb,p.speed))-1)
                *(m[dd]+(j<2 ? cfg.missingBassFloor*edge[j] : 0.)));
            const double aimed=cfg.targetShare*std::max(0.,ref-m[dd]);
            double budget=base+mix(relative,std::max(relative,aimed),unit(p.si*(1-p.speed)));
            double a=0,b=0;
            if (j<2)
            {
                const double support=j==0 ? in.sub : std::max(in.sub,in.tonal);
                const double attackRisk=in.attack*(1-support);
                a=ceilings[0]*cfg.harmonicPriority*(.12+.88*support)*(1-.8*attackRisk)
                    *mix(1.,cfg.eventHarmonicShare,in.event);
                b=ceilings[1]*cfg.percussionPriority*std::sqrt(in.event);
            }
            else
            {
                // A flat or rising, persistent top on a diffuse source is a
                // poor donor for high gain. Preserve transient detail already
                // selected by Lift. Silence cannot acquire an unlimited send.
                const double flat=unit(bands[6].mean[dd]/(bands[5].mean[dd]+1.e-12));
                auto& bed=bands[band].bed;
                bed+=follow(dt,m[dd]<bed ? .012 : .32)*(m[dd]-bed);
                const double stationary=unit(bed/(m[dd]+1.e-14));
                const double hiss=unit((in.noise*(1-in.tonal)+flat*stationary)*(.4+.6*flat));
                budget*=mix(1.,cfg.lightNoiseSend,hiss)*mid/(mid+1.e-8);
                a=ceilings[2];
            }
            solve(j,m,budget,a,b);
            budgets[j]=budget;
        }
        constrainPair(0,budgets);
        constrainPair(2,budgets);
    }

    // Guard the proposed regional gains together, including the complementary
    // crossover skirts. Fixed diagnostic gains are included but never trimmed.
    void constrainPair(int first,const std::array<double,4>& budgets)
    {
        const int n=first==0 ? 5 : 3;
        std::array<double,5> fixed {1}, automatic {};
        for (int i=1;i<n;++i)
        {
            const int lane=(i-1)/2,region=first+(i-1)%2;
            (p.fixed[first==2 ? 2 : lane]>=0 ? fixed : automatic)[i]=targets[region][lane];
        }
        double scale=1;
        for (int j=first;j<first+2;++j)
        {
            auto& band=bands[j<2 ? j : j+3];
            if (!band.active) continue;
            double baseline=0, cross=0, wet=0;
            for (int u=0;u<n;++u)
                for (int v=0;v<=u;++v)
                {
                    const double now=band.products[u][v]/(hop*channels);
                    auto& avg=band.smoothProducts[u][v];
                    avg+=band.alpha*(now-avg);
                    const double cov=mix(avg,now,.28);
                    band.products[u][v]=0;
                    const double symmetry=u==v ? 1. : 2.;
                    baseline+=symmetry*fixed[u]*fixed[v]*cov;
                    wet+=symmetry*automatic[u]*automatic[v]*cov;
                    cross+=(u==v ? fixed[u]*automatic[v] :
                        fixed[u]*automatic[v]+fixed[v]*automatic[u])*cov;
                }
            const double dry=band.forecast[dd];
            const double left=std::max(0.,budgets[j]-std::max(0.,baseline-dry));
            if (wet>1.e-22)
            {
                const double positive=std::max(0.,cross);
                scale=std::min(scale,left/(positive+std::sqrt(positive*positive+left*wet)+1.e-24));
                if (cross<0) scale=std::min(scale,.16*dry/(-cross+1.e-24));
            }
        }
        for (int i=1;i<n;++i)
            if (p.fixed[first==2 ? 2 : (i-1)/2]<0) targets[first+(i-1)%2][(i-1)/2]*=scale;
    }

    void solve(int j,const Stats& m,double budget,double a,double b)
    {
        const double fixedA=p.fixed[j<2 ? 0 : 2],fixedB=j<2 ? p.fixed[1] : 0;
        const double h=std::max(0.,fixedA), k=std::max(0.,fixedB);
        if (fixedA>=0) a=0;
        if (fixedB>=0) b=0;
        // Signed moments of aligned stereo channels. Reject a consistently
        // opposing donor and never spend extra budget to chase a null.
        a*=unit(1+m[da]/std::sqrt(m[dd]*m[aa]+1.e-30));
        b*=unit(1+m[db]/std::sqrt(m[dd]*m[bb]+1.e-30));
        const double fixedPower=h*h*m[aa]+k*k*m[bb]+2*(h*k*m[ab]+h*m[da]+k*m[db]);
        const double left=std::max(0.,budget-std::max(0.,fixedPower));
        const double separate=a*a*m[aa]+b*b*m[bb];
        const double quadratic=std::max(.65*separate,separate+2*a*b*m[ab]);
        const double cross=std::max(0.,a*(m[da]+h*m[aa]+k*m[ab])+b*(m[db]+h*m[ab]+k*m[bb]));
        const double scale=std::min(1.,left/(cross+std::sqrt(cross*cross+quadratic*left)+1.e-15));
        targets[j]={h+scale*a,k+scale*b};
    }

    double apply(double signal,double low,int band,int lane) const
    {
        const double fixed=p.fixed[band==2 ? 2 : lane];
        if (fixed>=0) return fixed*signal;
        return gains[band][lane]*low+gains[band+1][lane]*(signal-low);
    }

    MixerTuning cfg;
    Settings p;
    double rate,dt=0,open=0,close=0,topAmplitude=0;
    int channels,hop=1,tick=0,delay=0,cursor=0;
    AdaptiveReconstruction harmonic;
    PercussiveReconstruction percussion;
    ProfileTreble lift;
    std::array<Inputs,129> pipe {};
    std::array<Band,7> bands {};
    Split bassSplit,topSplit;
    std::array<double,7> music {},speech {};
    std::array<double,3> ceilings {};
    std::array<std::array<double,2>,4> targets {},gains {};
    double fastMid=0,slowMid=0,modulation=0;
    bool started=false;
};
}
