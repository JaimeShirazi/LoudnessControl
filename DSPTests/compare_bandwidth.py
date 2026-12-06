"""Render reusable, consistent fixed-gain BWE listening batches."""
import argparse
import json
from pathlib import Path
import tempfile

import numpy as np
import soundfile as sf
from scipy.signal import butter, sosfilt, sosfiltfilt

from compare_bass import CLI, ROOT, SOURCES, db, render, rms
from compare_percussive_bass import probes as percussion_probes
from compare_percussive_bass import register_sweep

RESULT = ROOT / "Result"


def write_metrics(target, data):
    (target/"metrics.json").write_text(json.dumps(data,indent=2)+"\n")


def auditions(cli, target, sources, candidates, gains_for, extras=None):
    result={}
    for name in sources:
        source=ROOT/"Raw"/f"{name}.wav"
        folder=target/name
        dry, rate=sf.read(source,always_2d=True)
        result[name]={}
        for label, mode, options in candidates:
            peak=0.
            for gain in gains_for(name):
                suffix=f"-plus{gain}" if gain else ""
                solo=folder/f"{label}-solo{suffix}.wav"
                mix=folder/f"{label}-mix{suffix}.wav"
                render(cli,mode,source,solo,gain=gain,extra=options)
                render(cli,mode,source,mix,gain=gain,mix=True,extra=options)
                wet, wr=sf.read(solo,always_2d=True)
                mixed, mr=sf.read(mix,always_2d=True)
                assert wr==mr==rate and wet.shape==mixed.shape==dry.shape
                assert sf.info(solo).subtype==sf.info(mix).subtype=="FLOAT" and np.isfinite(mixed).all()
                assert np.max(np.abs(mixed-dry-wet))<4.e-6
                peak=max(peak,float(np.max(np.abs(mixed))))
                if gain==0:
                    result[name][label]={"native_solo_vs_dry_db":db(rms(wet)/max(1.e-12,rms(dry)))}
            result[name][label]["peak_across_mixes"]=peak
        if extras:
            extras(cli,source,folder)
    return result


def percussion(cli,target):
    candidates=[(label,f"percussion-{label}",()) for label in ("resonator","nonlinear")]
    def combined(cli,source,folder):
        for label,mode,_ in candidates:
            render(cli,mode,source,folder/f"harmonic-{label}-mix.wav",mix=True,
                   extra=("--with-harmonic","true"))
    def gains(name):
        return (0,6,12) if name in ("music_1","music_13") else (0,6)
    data=auditions(cli,target,SOURCES,candidates,gains,combined)
    with tempfile.TemporaryDirectory(dir=target) as tmp:
        data["controlled"]=percussion_probes(cli,Path(tmp))
    write_metrics(target,data)


def harmonic(cli,target):
    choices=(("phase2c","adaptive-revised",()),("closeout","adaptive-closeout",()))
    sources=("lowbrass","highbrass","piano","voice_masc_1","voice_masc_2","voice_masc_3","vintage_3")
    data=auditions(cli,target,sources,choices,lambda _: (0,))
    with tempfile.TemporaryDirectory(dir=target) as tmp:
        data["register"]=register_sweep(cli,Path(tmp),("adaptive-revised","adaptive-closeout"))
    write_metrics(target,data)


def treble(cli,target,final):
    candidates=(("saturation","treble-saturation",()),("detail","treble-detail",()))
    sources=(*SOURCES,"vintage_1","vintage_8") if final else ("highbrass","piano","voice_fem_2","vintage_3","music_7","music_8")
    data=auditions(cli,target,sources,candidates,lambda _: (0,6) if final else (0,))
    if final:
        with tempfile.TemporaryDirectory(dir=target) as tmp:
            data["controlled"]=treble_probes(cli,Path(tmp),candidates)
    write_metrics(target,data)


def treble_iteration2(cli, target):
    candidates=[(n,"treble-"+n,()) for n in ("contour","grain")]
    data=auditions(cli,target,(*SOURCES,"vintage_1","vintage_8"),candidates,lambda _: (0,6))
    matched=("highbrass","piano","voice_fem_2","vintage_3","music_8")
    for name, row in data.items():
        folder=target/name
        dry,rate=sf.read(ROOT/"Raw"/f"{name}.wav",always_2d=True)
        sos=butter(4,[4000,14000],btype="bandpass",fs=rate,output="sos")
        def upper_level(x):
            return rms(sosfilt(sos,x,axis=0))
        ref_level=upper_level(sf.read(folder/"contour-solo.wav",always_2d=True)[0])
        for label in ("contour","grain","saturation","detail"):
            previous=label in ("saturation","detail")
            source=(RESULT/"BWE_TrebleAuditions"/name) if previous else folder
            wet,sr=sf.read(source/f"{label}-solo.wav",always_2d=True)
            assert sr==rate and dry.shape==wet.shape
            level=upper_level(wet)
            entry=row.setdefault(label,{})
            entry["wet_4_14k_dbfs"]=db(level)
            entry["mix_4_14k_change_db"]=db(upper_level(dry+wet)/upper_level(dry))
            if name in matched:
                gain=ref_level/max(1.e-15,level)
                entry["matched_wet_gain_db"]=round(float(20*np.log10(gain)),3)
                path=folder/f"{label}-mix-matched.wav"
                sf.write(path,dry+gain*wet,rate,subtype="FLOAT")
                check,sr=sf.read(path,always_2d=True)
                assert sr==rate and np.max(abs(check-dry-gain*wet))<4.e-6
    with tempfile.TemporaryDirectory(dir=target) as tmp:
        data["controlled"]=treble_probes(cli,Path(tmp),candidates)
        data["real_passage_6_2_to_10k_dbfs"]=cutoff_checks(cli,Path(tmp),candidates)
    write_metrics(target,data)


def cutoff_checks(cli, tmp, candidates):
    from audio_metrics import spectrum

    # Measure the missing octave directly in FFT bins. A receiving IIR meter's
    # transition band can otherwise pick up the much louder surviving donors.
    result={}
    for name,start in (("highbrass",.25),("voice_masc_3",.25),("music_8",1.25)):
        dry,rate=sf.read(ROOT/"Raw"/f"{name}.wav",always_2d=True)
        clip=dry[int(rate*start):int(rate*(start+1.5))]
        filtered=sosfilt(butter(12,3100,fs=rate,output="sos"),clip,axis=0)
        source,out=tmp/"cut.wav",tmp/"out.wav"
        sf.write(source,filtered,rate,subtype="FLOAT")
        def band_rms(x):
            f,_,z=spectrum(x[int(.025*rate):],rate,.04)
            power=np.sum(abs(z[:,(f>=6200)&(f<10000)])**2,axis=1)
            return db(np.sqrt(2*np.mean(power)/round(.04*rate)))
        row={"original":band_rms(clip),"lowpassed":band_rms(filtered)}
        for label,mode,options in candidates:
            render(cli,mode,source,out,extra=options)
            row[label]=band_rms(sf.read(out,always_2d=True)[0])
        result[name]=row
    return result


def treble_profile(cli,target):
    from audio_metrics import spectrum

    candidates=[(n,"treble-"+n,()) for n in ("lift","extend")]
    sources=(*SOURCES,"vintage_1","vintage_8")
    data=auditions(cli,target/"originals",sources,candidates,lambda _: (0,6))

    def measure(folder,dry,rate,isolated=False,match=False):
        lift=sf.read(folder/"lift-solo.wav",always_2d=True)[0]
        extend=sf.read(folder/"extend-solo.wav",always_2d=True)[0]
        harmonic=extend-lift
        def bands(x):
            f,_,z=spectrum(x,rate,.04)
            return np.array([2*np.sum(abs(z[:,(f>=lo)&(f<hi)])**2,axis=1).mean()/round(.04*rate)
                             for lo,hi in ((1000,3500),(6000,10000),(4000,14000))])
        base=bands(dry)
        changes=lambda x: np.round(10*np.log10(bands(dry+x)/np.maximum(base,1.e-25)),3).tolist()
        row=dict(lift_mix_changes_db=changes(lift),extend_mix_changes_db=changes(extend),
                 dry_6_10k_dbfs=db(np.sqrt(base[1])),
                 harmonic_only_6_10k_dbfs=db(np.sqrt(bands(harmonic)[1])))
        if isolated:
            sf.write(folder/"harmonic-only.wav",harmonic,rate,subtype="FLOAT")
        if match:
            # Trim the louder wet branch. Keep unity dry and the native comparisons.
            levels=[max(1.e-25,bands(wet)[2]) for wet in (lift,extend)]
            gains=np.sqrt(min(levels)/np.array(levels))
            row["matched_4_14k_wet_gain_db"]={}
            for label,wet,gain in zip(("lift","extend"),(lift,extend),gains):
                path=folder/f"{label}-mix-matched.wav"
                sf.write(path,dry+gain*wet,rate,subtype="FLOAT")
                checked,sr=sf.read(path,always_2d=True)
                assert sr==rate and np.max(abs(checked-dry-gain*wet))<4.e-6
                row["matched_4_14k_wet_gain_db"][label]=db(gain)
        return row

    for name in sources:
        dry,rate=sf.read(ROOT/"Raw"/f"{name}.wav",always_2d=True)
        data[name].update(measure(target/"originals"/name,dry,rate))

    def custom(folder,dry,rate,match):
        folder.mkdir(parents=True,exist_ok=True)
        source=folder/"input.wav"
        sf.write(source,dry,rate,subtype="FLOAT")
        dry,_=sf.read(source,always_2d=True)
        for label,mode,_ in candidates:
            solo,mixed=folder/f"{label}-solo.wav",folder/f"{label}-mix.wav"
            render(cli,mode,source,solo)
            render(cli,mode,source,mixed,mix=True)
            wet,sr=sf.read(solo,always_2d=True)
            out,mr=sf.read(mixed,always_2d=True)
            assert sr==mr==rate and wet.shape==out.shape==dry.shape
            assert np.max(abs(out-dry-wet))<4.e-6
        return measure(folder,dry,rate,isolated=True,match=match)

    for group,retained in (("cutoff",0),("rolloff",.4)):
        data[group]={}
        for name in ("highbrass","lowbrass","voice_masc_1","music_7"):
            raw,rate=sf.read(ROOT/"Raw"/f"{name}.wav",always_2d=True)
            limited=sosfiltfilt(butter(8,3100,fs=rate,output="sos"),raw,axis=0)
            source=limited+retained*(raw-limited)
            data[group][name]=custom(target/group/name,source,rate,match=retained>0)
    brass,rate=sf.read(ROOT/"Raw/highbrass.wav",always_2d=True)
    strings,sr=sf.read(ROOT/"Raw/music_7.wav",always_2d=True)
    assert sr==rate
    mix=.5*(brass[round(.25*rate):round(2.25*rate)]+strings[round(5.4*rate):round(7.4*rate)])
    data["overlap"]=custom(target/"overlap",mix,rate,match=False)
    with tempfile.TemporaryDirectory(dir=target) as tmp:
        data["controlled"]=treble_probes(cli,Path(tmp),candidates)
    write_metrics(target,data)


def treble_probes(cli,tmp,candidates):
    source,out=tmp/"input.wav",tmp/"output.wav"
    result={}
    for rate in (44100,48000,96000):
        t=np.arange(rate)/rate
        def sine(f):
            return np.sin(2*np.pi*f*t)
        rng=np.random.default_rng(23)
        lowNoise=sosfilt(butter(6,3100,fs=rate,output="sos"),rng.normal(size=len(t)))*0.12
        burst=0.28*lowNoise*np.where(t>=.25,np.exp(-np.maximum(0,t-.25)/.018),0)
        pure=.13*sine(1700)
        examples={
            "sine":(pure,(1700,)), "near_upper_donor":(.19*sine(5480),(5480,)),
            "quiet":(.1*pure,(1700,)), "loud":(4*pure,(1700,)),
            "two_tone":(.11*sine(1900)+.12*sine(2670),()),
            "overlap":(sum(.10/k*(sine(383*k)+sine(479*k)) for k in range(1,7)),()),
            "bandlimited_noise":(lowNoise,()), "bright_attack":(burst,()),
            "clipped":(np.clip(4*pure,-.16,.16),(1700,)),
            "silence":(np.zeros_like(t),()),
        }
        for name,(x,harmonic) in examples.items():
            if rate!=48000 and name not in ("near_upper_donor","silence"):
                continue
            sf.write(source,x,rate,subtype="FLOAT")
            row={}
            for label,mode,options in candidates:
                render(cli,mode,source,out,extra=options)
                y,sr=sf.read(out)
                assert sr==rate and len(y)==len(t) and np.isfinite(y).all()
                if name=="silence": assert np.count_nonzero(y)==0
                size=rate//2
                wind=np.hanning(size)
                first=rate//4
                hz=np.fft.rfftfreq(size,1/rate)
                xPower=abs(np.fft.rfft(wind*x[first:first+size]))**2*2/(size*np.sum(wind**2))
                yPower=abs(np.fft.rfft(wind*y[first:first+size]))**2*2/(size*np.sum(wind**2))
                regions={}
                for lo,hi in ((3000,6000),(6000,12000),(12000,18000)):
                    m=(hz>=lo)&(hz<hi)
                    regions[str(lo)]=[db(np.sqrt(np.sum(p[m]))) for p in (xPower,yPower)]
                summary={"bands_dry_then_wet_dbfs":regions,"wet_rms_dbfs":db(rms(y))}
                if harmonic:
                    f=harmonic[0]
                    line=np.abs(hz-np.round(hz/f)*f)<=6
                    summary["off_harmonic_above_3k_dbfs"]=db(np.sqrt(np.sum(yPower[(hz>=3000)&~line])))
                    summary["wet_line_rms_dbfs"]={str(k):db(np.sqrt(np.sum(yPower[abs(hz-k*f)<=6])))
                                                   for k in range(1,min(8,int(rate/(2*f))+1))}
                if name=="two_tone":
                    summary["wet_im_line_rms_dbfs"]={str(f):db(np.sqrt(np.sum(yPower[abs(hz-f)<=6])))
                                                    for f in (3430,4570,5340,6470,7240)}
                if name=="bright_attack":
                    onset=int(.25*rate)
                    summary["wet_peak_dbfs"]=db(np.max(abs(y)))
                    summary["wet_peak_ms_after_onset"]=round(1000*(np.argmax(abs(y))-onset)/rate,1)
                    summary["late_wet_rms_dbfs"]=db(rms(y[int(.40*rate):]))
                row[label]=summary
            result[f"{rate}_{name}"]=row
    music,rate=sf.read(ROOT/"Raw/music_8.wav",always_2d=True)
    sf.write(source,np.tile(music,(3,1)),rate,subtype="FLOAT")
    result["desktop_processing_ms_per_audio_second"]={
        label:round(float(np.median([render(cli,mode,source,out,timing=True,extra=options) for _ in range(3)])),2)
        for label,mode,options in (("dry","dry",()),*candidates)}
    return result


def combined(cli,target):
    sources=("music_1","music_13","piano","vintage_3")
    def options(h=0,p=0,t=0):
        return ("--harmonic-db",str(h),"--percussion-db",str(p),"--treble-db",str(t),"--treble-kind","detail")

    items={
        "harmonic-0":options(0,"off","off"),
        "resonator-plus6":options("off",6,"off"),
        "detail-plus6":options("off","off",6),
        "harmonic-0-resonator-plus6":options(0,6,"off"),
        "harmonic-0-resonator-plus6-detail-plus6":options(0,6,6),
    }
    candidates=[(label,"combined",args) for label,args in items.items()]
    levels=auditions(cli,target,sources,candidates,lambda _: (0,))
    for name in sources:
        folder=target/name
        h,p,t,bass,all_wet=[sf.read(folder/f"{k}-solo.wav",always_2d=True)[0] for k in items]
        assert np.max(np.abs(bass-h-p))<4.e-6 and np.max(np.abs(all_wet-h-p-t))<4.e-6
        denom=np.linalg.norm(h)*np.linalg.norm(p)
        levels[name]["harmonic_to_percussion_correlation"]=float(np.sum(h*p)/denom) if denom else 0
        levels[name]["coherent_bass_energy_delta_db"]=db(np.linalg.norm(bass)/max(1.e-12,np.sqrt(np.sum(h*h+p*p))))
    with tempfile.TemporaryDirectory(dir=target) as tmp:
        source=ROOT/"Raw/music_13.wav"
        first,second=(Path(tmp)/f"{n}.wav" for n in ("first","second"))
        for block,out in (("97",first),("2048",second)):
            render(cli,"combined",source,out,mix=True,extra=(*options(0,6,6),"--block-size",block))
        assert np.array_equal(sf.read(first)[0],sf.read(second)[0])
        render(cli,"combined",source,first,mix=True,extra=options("off","off","off"))
        assert np.array_equal(sf.read(first)[0],sf.read(source)[0])
        levels["desktop_combined_ms_per_audio_second"]=round(float(np.median(
            [render(cli,"combined",source,first,timing=True,extra=options(0,6,6)) for _ in range(3)])),2)
    write_metrics(target,levels)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("task",choices=("percussion","harmonic","treble-preview","treble","treble-2","treble-profile","combined"))
    parser.add_argument("--cli",type=Path,default=CLI)
    args=parser.parse_args()
    if args.task=="percussion":
        percussion(args.cli,RESULT/"BWE_PercussionAuditions")
    elif args.task=="harmonic":
        harmonic(args.cli,RESULT/"BWE_HarmonicCloseout")
    elif args.task=="combined":
        combined(args.cli,RESULT/"BWE_CombinedAuditions")
    elif args.task=="treble-2":
        treble_iteration2(args.cli,RESULT/"BWE_TrebleIteration2")
    elif args.task=="treble-profile":
        treble_profile(args.cli,RESULT/"BWE_TrebleProfilePrototype")
    else:
        final=args.task=="treble"
        treble(args.cli,RESULT/("BWE_TrebleAuditions" if final else "BWE_TreblePreview"),final)
