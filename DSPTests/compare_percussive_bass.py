"""Render the percussive comparison and short controlled probes."""
import argparse
import json
from pathlib import Path
import tempfile

import numpy as np
import soundfile as sf
from scipy.signal import butter, sosfilt, sosfiltfilt

from compare_bass import CLI, ROOT, SOURCES, db, render, rms

TARGET = ROOT / "Result/BWE_PercussiveBass"
RATE = 48000
PREFERRED = "percussion-resonator"
COMPARATOR = "percussion-nonlinear"
VARIANTS = ("music_1", "music_13", "piano", "voice_masc_1")


def batch(cli, target):
    result, max_error, max_peak = {}, 0., 0.
    for name in SOURCES:
        source = ROOT/"Raw"/f"{name}.wav"
        folder = target/name
        dry, rate = sf.read(source, always_2d=True)
        result[name] = {}
        for mode in (PREFERRED, COMPARATOR) if name in VARIANTS else (PREFERRED,):
            label = mode.removeprefix("percussion-")
            solo, mix = (folder/f"{label}-{stem}.wav" for stem in ("solo", "mix"))
            extra = ("--evidence", str(folder/"evidence.csv")) if mode==PREFERRED else ()
            render(cli, mode, source, solo, extra=extra)
            render(cli, mode, source, mix, mix=True)
            wet, wr = sf.read(solo, always_2d=True)
            mixed, mr = sf.read(mix, always_2d=True)
            assert wr==mr==rate and wet.shape==mixed.shape==dry.shape
            assert all(sf.info(p).subtype=="FLOAT" for p in (solo,mix))
            error = float(np.max(np.abs(mixed-wet-dry)))
            assert error<3.e-6 and np.isfinite(mixed).all()
            max_error = max(max_error,error)
            max_peak = max(max_peak,float(np.max(np.abs(mixed))))
            result[name][label] = db(rms(wet)/max(1.e-12,rms(dry)))
        estimated = folder/"estimated-donor.wav"
        render(cli,PREFERRED,source,estimated,extra=("--monitor","donor"))
        monitor, actual_rate = sf.read(estimated,always_2d=True)
        assert actual_rate==rate and monitor.shape==dry.shape and np.isfinite(monitor).all()
        if name in VARIANTS:
            render(cli,PREFERRED,source,folder/"combined-mix.wav",mix=True,extra=("--with-harmonic","true"))
            harmonic = ROOT/"Result/BWE_Phase2C_Bass"/name/"transient-aware-solo.wav"
            if harmonic.exists():
                mixed, _=sf.read(folder/"combined-mix.wav",always_2d=True)
                pitched, _=sf.read(harmonic,always_2d=True)
                percussive, _=sf.read(folder/"resonator-solo.wav",always_2d=True)
                assert np.max(np.abs(mixed-dry-pitched-percussive))<3.e-6
        if name in ("music_1","music_13"):
            for mode in (PREFERRED,COMPARATOR):
                label=mode.removeprefix("percussion-")
                render(cli,mode,source,folder/f"{label}-mix-plus6.wav",gain=6,mix=True)
    return {"solo_vs_dry_rms_db":result,"max_mix_minus_solo_minus_raw":max_error,"max_primary_float_peak":max_peak}


def probes(cli, folder):
    t=np.arange(RATE*2)/RATE
    def hit(at, hz=55):
        q=np.maximum(0,t-at)
        window=(1-np.exp(-q/.0014))*np.exp(-q/.042)
        phase=2*np.pi*(hz*q+26*.012*(1-np.exp(-q/.012)))
        return window*(.55*np.sin(phase)+.24*np.sin(2*phase)+.17*np.sin(3*phase)+.12*np.sin(4*phase))

    original=hit(.25)
    high=butter(4,115,btype="highpass",fs=RATE,output="sos")
    removed=sosfilt(high,original)
    clipped=np.clip(original*5,-.19,.19)
    arrival=np.maximum(0,t-.25)
    envelope=(1-np.exp(-arrival/.002))
    sustained=np.where(t>=.1,.11*np.sin(2*np.pi*83*t)+.095*np.sin(2*np.pi*166*t),0)
    rng=np.random.default_rng(9)
    sharp=np.where(t>=.25,.25*rng.normal(size=len(t))*np.exp(-arrival/.003),0)
    examples = {
        "full_kick": original,
        "removed_body": removed,
        "clipped": clipped,
        "kick_over_bass": original+sustained,
        "bass_only":sustained,
        "sharp_noise":sharp,
        "tonal_onset":envelope*(.16*np.sin(2*np.pi*62*arrival)+.12*np.sin(2*np.pi*124*arrival)+.09*np.sin(2*np.pi*186*arrival)),
        "rapid_hits":hit(.25)+.92*hit(.33,66)+.82*hit(.41,51),
        "noise": .08*rng.normal(size=len(t)),
        "silence": np.zeros_like(t),
    }
    band=butter(2,[35,105],btype="bandpass",fs=RATE,output="sos")
    def body_db(x, start, end):
        y=sosfiltfilt(band,x)
        return db(rms(y[int(start*RATE):int(end*RATE)]))

    source,out,trace=(folder/s for s in ("input.wav","output.wav","trace.csv"))
    result = {"full_body_dbfs":body_db(original,.25,.36),"removed_body_dbfs":body_db(removed,.25,.36)}
    for key,x in examples.items():
        sf.write(source,x,RATE,subtype="FLOAT")
        result[key]={}
        for mode in (PREFERRED,COMPARATOR):
            render(cli,mode,source,out,extra=("--evidence",str(trace)))
            y,_=sf.read(out)
            f=np.genfromtxt(trace,names=True,delimiter=",")
            assert np.isfinite(y).all() and len(y)==len(x)
            if key=="silence": assert np.count_nonzero(y)==0
            onset,frequency,events=[],[],[]
            for when in ((.25,.33,.41) if key=="rapid_hits" else (.25,)):
                a=int(when*RATE)
                r=np.sqrt(np.mean(y[a:a+3840].reshape(-1,240)**2,axis=1))
                above=np.flatnonzero(r>max(1.e-6,0.25*max(r)))
                onset.append(int(above[0])*5 if len(above) else None)
                mask=(f["sample"]/RATE>=when)&(f["sample"]/RATE<when+.08)&(f["confidence"]>0)
                frequency.append(round(float(np.median(f["frequency"][mask])),1) if mask.any() else None)
            visible=np.unique(f["onset_sample"][f["confidence"]>0.035])
            events=[round(float(sample)/RATE*1000,1) for sample in visible]
            result[key][mode]={"body_35_105_dbfs":body_db(y,.25,.36),"late_wet_rms_dbfs":db(rms(y[int(.54*RATE):])),
                              "window_wet_peak_rms_dbfs":db(np.max(np.sqrt(np.mean(y.reshape(-1,240)**2,axis=1)))),
                              "onset_ms":onset,"median_frequency_hz":frequency,"event_onsets_ms":events,
                              "dry_plus_wet_body_35_105_dbfs":body_db(x+y,.25,.36),
                              "body_at_fixed_wet_gain_dbfs":{str(g):body_db(x+y*10**(g/20),.25,.36)
                                                           for g in (0,6,12)}}
    music,rate=sf.read(ROOT/"Raw/music_13.wav",always_2d=True)
    sf.write(source,np.tile(music,(6,1)),rate,subtype="FLOAT")
    result["desktop_processing_ms_per_audio_second"]={}
    for mode in ("dry",PREFERRED,COMPARATOR,"adaptive-revised","combined"):
        extra=("--with-harmonic","true") if mode=="combined" else ()
        chosen=PREFERRED if mode=="combined" else mode
        times=[render(cli,chosen,source,out,timing=True,extra=extra) for _ in range(3)]
        result["desktop_processing_ms_per_audio_second"][mode]=round(float(np.median(times)),2)
    return result


def register_sweep(cli, folder, modes=("adaptive","adaptive-revised")):
    t=np.arange(RATE)/RATE
    source,out=(folder/s for s in ("register-input.wav","register-output.wav"))
    fundamentals=(45,60,80,105,140,185,220,260,300,350,420,510,610,680)
    profiles = {"dense":(.85,1,.65,.45,.24), "odd_only":(0,1,0,.6,0),
                "weak_with_steep_tilt":(1,.50,.24,.12,.07)}
    result={}
    for f in fundamentals:
        result[f]={}
        for label,weights in profiles.items():
            x=.015*np.sin(2*np.pi*f*t) if label=="weak_with_steep_tilt" else np.zeros_like(t)
            for k,w in enumerate(weights,2):
                x+=.12*w*np.sin(2*np.pi*k*f*t)
            sf.write(source,x,RATE,subtype="FLOAT")
            row={}
            for mode in modes:
                render(cli,mode,source,out)
                y,_=sf.read(out)
                mid=(t>=.25)&(t<.85)
                window=np.hanning(mid.sum())
                tone=2*abs(np.sum(y[mid]*window*np.exp(-2j*np.pi*f*t[mid])))/window.sum()
                row[mode]=[db(tone),db(rms(y[mid]))]
            result[f][label]=row
    return result


if __name__ == "__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli",type=Path,default=CLI)
    parser.add_argument("--output",type=Path,default=TARGET)
    parser.add_argument("--only",choices=("batch","probes","register"))
    args=parser.parse_args()
    args.output.mkdir(parents=True,exist_ok=True)
    if args.only!="batch":
        with tempfile.TemporaryDirectory(dir=args.output) as temp:
            folder=Path(temp)
            for name,run in (("probes",probes),("register",register_sweep)):
                if args.only in (None,name):
                    (args.output/f"{name}.json").write_text(json.dumps(run(args.cli,folder),indent=2)+"\n")
    if args.only in (None,"batch"):
        (args.output/"listening.json").write_text(json.dumps(batch(args.cli,args.output),indent=2)+"\n")
    print(args.output)
