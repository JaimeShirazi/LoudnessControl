#pragma once

#include "BassPrototypes.h"
#include "TonalActivity.h"

namespace bass_test
{
class AdaptiveReconstruction
{
public:
    enum class Suppression { off, pre, post, both };
    enum class Monitor { generated, tonal, percussive };
    static constexpr int branchCount=4;
    struct BranchEvidence
    {
        double quick=0, sustained=0, target=0, gain=0, preLow=1, preHigh=1;
    };

    AdaptiveReconstruction(double rate,int channels,Suppression suppression,Monitor monitor,bool closeout=false)
      : channels(channels), suppression(suppression), monitor(monitor), closeout(closeout),
        rise(-std::expm1(-1/(0.007*rate))), fall(-std::expm1(-1/(0.018*rate)))
    {
        activity.prepare(rate,channels);
        if (closeout) ranges[3][0]=575;
        for (int i=0; i<branchCount; ++i)
        {
            auto& b=donors[i];
            b.hp.set(ranges[i][0],rate,true);
            b.split.set(ranges[i][1],rate,false);
            b.lp.set(ranges[i][2],rate,false);
            b.dc.set(i==3 ? (closeout ? 235 : 255) : 38,rate,true);
        }
        sub.set(90,rate,false);
        bass.set(closeout ? 255 : 235,rate,false); bass2.set(closeout ? 255 : 235,rate,false);
        body.set(630,rate,false); body2.set(630,rate,false);
        kickMonitor.set(125,rate,false);
        subFollow=-std::expm1(-tau*88/rate);
    }

    bool push(Stereo x,Stereo& y)
    {
        const bool published=activity.push(x);
        if (published) update();
        if (monitor==Monitor::percussive) kickAudition+=rise*(activity.frame().lowOpportunity-kickAudition);
        for (int j=0; j<3; ++j) receiveGain[j]+=rise*(receiveTarget[j]-receiveGain[j]);
        if (closeout) subCut+=rise*(subTarget-subCut);
        std::array<double,2> low {}, high {}, tonal {}, percussion {};
        for (int i=0; i<branchCount; ++i)
        {
            auto& b=donors[i];
            auto& e=branches[i];
            e.gain+=(e.target>e.gain ? rise : fall)*(e.target-e.gain);
            e.preLow+=rise*(b.lowTarget-e.preLow);
            e.preHigh+=rise*(b.highTarget-e.preHigh);
            b.percussion+=rise*(b.percussionTarget-b.percussion);
            for (int c=0; c<channels; ++c)
            {
                const double raw=b.lp.run(c,b.hp.run(c,x[c]));
                const double lower=b.split.run(c,raw);
                const double input=e.preLow*lower+e.preHigh*(raw-lower);
                // Remove rectifier bias before moving the branch gain.
                const double generated=0.7*e.gain*b.dc.run(c,std::abs(input));
                (i==3 ? high : low)[c]+=generated;
                if (monitor==Monitor::tonal) tonal[c]+=0.5*e.gain*input;
                if (monitor==Monitor::percussive && i<3) percussion[c]+=0.45*b.percussion*raw;
            }
        }
        for (int c=0; c<channels; ++c)
        {
            const double bassAudio=bass2.run(c,bass.run(c,low[c]));
            const double subAudio=sub.run(c,bassAudio);
            const double bodyAudio=body2.run(c,body.run(c,high[c]));
            double out=receiveGain[0]*subAudio+receiveGain[1]*(bassAudio-subAudio)+receiveGain[2]*bodyAudio;
            if (closeout)
            {
                subEstimate[c]+=subFollow*(out-subEstimate[c]);
                out-=subCut*subEstimate[c];
            }
            if (monitor==Monitor::tonal) out=tonal[c];
            if (monitor==Monitor::percussive) out=percussion[c]+kickAudition*kickMonitor.run(c,x[c]);
            y[c]=loudness::dsp::finiteFloat(out);
        }
        return published;
    }

    const TonalActivity::Frame& frame() const { return activity.frame(); }
    const TonalActivity& analysis() const { return activity; }
    const auto& evidence() const { return branches; }
    const auto& receiving() const { return receiveTarget; }

private:
    struct Donor
    {
        Filter hp, lp, split, dc;
        double lowTarget=1, highTarget=1, percussion=0, percussionTarget=0;
    };
    struct Support
    {
        std::array<double,branchCount> branch {};
        std::array<double,TonalActivity::bandCount> participating {};
        std::array<double,3> destination {};
        double sub=0;
    };
    std::array<std::array<double,3>,branchCount> ranges {{
        {115,245,535}, {260,475,920}, {570,930,1630}, {740,1320,2490}
    }};
    static double unit(double x) { return std::clamp(x,0.0,1.0); }

    Support measure(const TonalActivity::Spectrum& s) const
    {
        Support result;
        std::array<double,branchCount> total {};
        std::array<double,32> participation {};
        for (int i=0; i<s.count; ++i)
            for (int b=0; b<branchCount; ++b)
                if (s.peaks[i].hz>=ranges[b][0] && s.peaks[i].hz<=ranges[b][2])
                    total[b]+=s.peaks[i].power;

        for (int i=0; i<s.count; ++i)
            for (int j=i+1; j<s.count; ++j)
            {
                const auto& lo=s.peaks[i];
                const auto& hi=s.peaks[j];
                const double spacing=hi.hz-lo.hz;
                if (spacing>625) break;
                if (spacing<std::max(42.0,2.1*s.binHz)) continue;
                const int order=static_cast<int>(std::round(lo.hz/spacing));
                if (order<1 || order>8) continue;
                const double error=std::abs(lo.hz-order*spacing);
                const double tolerance=std::min(0.16*spacing,0.38*s.binHz+0.018*lo.hz);
                const double fit=unit(1-error/tolerance);
                if (fit<=0) continue;
                const double pairPower=std::min(lo.power,hi.power);
                double witness=0;
                int witnessIndex=-1;
                for (int k=0; k<s.count; ++k)
                {
                    if (k==i || k==j) continue;
                    const auto& p=s.peaks[k];
                    const int h=static_cast<int>(std::round(p.hz/spacing));
                    if (h<1 || h>9 || h==order || h==order+1) continue;
                    const double proximity=unit(1-std::abs(p.hz-h*spacing)/std::min(0.19*spacing,
                                                    0.48*s.binHz+0.027*p.hz));
                    const double w=proximity*unit(std::sqrt(p.power/(0.18*pairPower)));
                    if (w>witness) { witness=w; witnessIndex=k; }
                }
                const double agreement=fit*(order==1 ? 0.48+0.52*witness : 0.12+0.88*witness);
                if (agreement<0.09) continue;
                for (int b=0; b<branchCount; ++b)
                {
                    if (lo.hz<ranges[b][0] || hi.hz>ranges[b][2]) continue;
                    // Reward significant local partials. Destinations below a
                    // branch's useful receiving band cannot open that branch.
                    const double range=b==3 ? (closeout ? unit((spacing-205)/145) : unit((spacing-255)/125))
                                             : (closeout ? unit((348-spacing)/93) : unit((330-spacing)/95));
                    const double support=range*agreement*unit(2.5*std::sqrt(pairPower/total[b]));
                    result.branch[b]=std::max(result.branch[b],support);
                    if (b==3) result.destination[2]=std::max(result.destination[2],support);
                    else
                    {
                        result.destination[0]=std::max(result.destination[0],support*unit((135-spacing)/52));
                        result.destination[1]=std::max(result.destination[1],support*unit((spacing-57)/55));
                        if (closeout)
                            result.sub=std::max(result.sub,support*unit((105-spacing)/17)*(order==1 ? 1.0 : witness));
                    }
                    participation[i]=std::max(participation[i],support);
                    participation[j]=std::max(participation[j],support);
                    if (witnessIndex>=0)
                        participation[witnessIndex]=std::max(participation[witnessIndex],support*witness);
                }
            }
        for (int i=0; i<s.count; ++i)
        {
            auto& supported=result.participating[TonalActivity::bandFor(s.peaks[i].hz)];
            supported=std::max(supported,participation[i]);
        }
        return result;
    }

    void update()
    {
        const auto quick=measure(activity.quickSpectrum());
        const auto& longSpectrum=activity.sustainedSpectrum();
        if (longSpectrum.sample!=confirmedAt)
        {
            confirmed=measure(longSpectrum);
            confirmedAt=longSpectrum.sample;
        }
        const bool pre=suppression==Suppression::pre || suppression==Suppression::both;
        const bool post=suppression==Suppression::post || suppression==Suppression::both;
        const auto& f=activity.frame();
        for (int i=0; i<branchCount; ++i)
        {
            auto& d=donors[i];
            auto& e=branches[i];
            e.quick=quick.branch[i];
            e.sustained=confirmed.branch[i];
            const double available=std::max(0.85*e.quick,e.sustained);
            // Fade out with the live donor spectrum even when long-window
            // evidence outlasts a short note. The wave itself supplies dynamics.
            const int first=TonalActivity::bandFor(ranges[i][0]);
            const int split=TonalActivity::bandFor(ranges[i][1]);
            const int last=TonalActivity::bandFor(ranges[i][2]);
            double power=0, bed=0, percussion=0, noise=0;
            std::array<double,2> weight {}, contamination {};
            for (int b=first; b<=last; ++b)
            {
                const auto& band=f.bands[b];
                const double w=std::sqrt(band.power);
                // Harmonic witnesses can protect a new tonal articulation
                // even before the persistence window has filled.
                const double support=std::max(quick.participating[b],confirmed.participating[b]);
                const double risk=band.contamination*(1-0.88*unit(1.5*support));
                const int side=b<split ? 0 : 1;
                contamination[side]+=w*risk;
                weight[side]+=w;
                power+=band.power;
                bed+=band.sustainedPower;
                percussion+=w*band.percussive*(1-support);
                noise+=w*band.noise;
            }
            e.target=unit(1.17*available)*unit(std::sqrt(power/(0.12*bed+1.e-10)));
            // Incidental spacings are common in diffuse spectra. Reduce
            // branch confidence only when diffuse energy dominates locally.
            if (pre)
            {
                const double diffuse=noise/(weight[0]+weight[1]+1.e-12);
                e.target*=1-0.92*unit((diffuse-0.43)/0.40);
            }
            d.lowTarget=pre ? 1-0.90*contamination[0]/(weight[0]+1.e-12) : 1;
            d.highTarget=pre ? 1-0.90*contamination[1]/(weight[1]+1.e-12) : 1;
            d.percussionTarget=percussion/(weight[0]+weight[1]+1.e-12);
        }
        for (int j=0; j<3; ++j)
        {
            const double support=unit(1.7*std::max(0.85*quick.destination[j],confirmed.destination[j]));
            receiveTarget[j]=post ? (j==0 ? 0.10+0.90*support : 0.25+0.75*support) : 1;
        }
        if (closeout)
            subTarget=0.85*(1-unit(2.5*std::max(quick.sub,confirmed.sub)));
    }

    int channels;
    Suppression suppression;
    Monitor monitor;
    bool closeout;
    double rise,fall;
    TonalActivity activity;
    std::array<Donor,branchCount> donors {};
    std::array<BranchEvidence,branchCount> branches {};
    std::array<double,3> receiveTarget {}, receiveGain {};
    Support confirmed {};
    std::int64_t confirmedAt=-1;
    double kickAudition=0;
    double subFollow=0, subCut=0, subTarget=0;
    std::array<double,2> subEstimate {};
    Filter sub,bass,bass2,body,body2,kickMonitor;
};
}
