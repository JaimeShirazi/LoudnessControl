"""Render the Phase 2C comparison and measure a few controlled cases."""
import argparse
import json
from pathlib import Path
import tempfile

import numpy as np
import soundfile as sf

from compare_bass import CLI, ROOT, PHASE2_SOURCES, SOURCES, db, render, rms

TARGET = ROOT / "Result/BWE_Phase2C_Bass"
MODES = ("adaptive", "revised", "transient-aware")


def audition(cli, name, source, dest, **kwargs):
    if name in ("adaptive", "manual", "dry"):
        return render(cli, name, source, dest, **kwargs)
    suppression = {"revised": "off", "transient-aware": "both"}.get(name, name)
    extra = ["--suppression", suppression, *kwargs.pop("extra", ())]
    return render(cli, "adaptive-revised", source, dest, extra=extra, **kwargs)


def batch(cli, target, sources=PHASE2_SOURCES):
    results = {}
    maximum_error = max_peak = 0.
    for name in sources:
        source = ROOT / "Raw" / (name + ".wav")
        folder = target / name
        dry, rate = sf.read(source, always_2d=True)
        results[name] = {}
        modes = list(MODES)
        if name == "highbrass":
            modes.append("manual")
        if name in ("piano", "music_13"):
            modes.extend(("pre", "post"))
        for mode in modes:
            solo, mix = (folder / f"{mode}-{kind}.wav" for kind in ("solo", "mix"))
            extra = ["--evidence", str(folder/"evidence.csv")] if mode == "transient-aware" else []
            audition(cli, mode, source, solo, extra=extra)
            audition(cli, mode, source, mix, mix=True)
            wet, wet_rate = sf.read(solo, always_2d=True)
            out, out_rate = sf.read(mix, always_2d=True)
            old = ROOT / "Result/BWE_Phase2B_Bass" / name / "adaptive-solo.wav"
            if mode == "adaptive" and old.exists():
                assert np.array_equal(sf.read(old, always_2d=True)[0], wet)
            assert dry.shape == wet.shape == out.shape and rate == wet_rate == out_rate
            assert all(sf.info(p).subtype == "FLOAT" for p in (solo,mix))
            assert np.isfinite(out).all()
            error = float(np.max(np.abs(out-wet-dry)))
            assert error < 3.e-6
            maximum_error = max(maximum_error, error)
            max_peak = max(max_peak,float(np.max(np.abs(out))))
            results[name][mode] = db(rms(wet) / rms(dry))
        for kind in ("tonal","percussive"):
            audition(cli,"transient-aware",source,folder/f"estimated-{kind}.wav",extra=["--monitor",kind])
        if name == "highbrass":
            for mode in (*MODES,"manual"):
                audition(cli,mode,source,folder/f"{mode}-mix-plus6.wav",mix=True,gain=6)
    return {"solo_relative_to_dry_rms_db":results,"max_mix_minus_wet_minus_dry":maximum_error,
            "max_float_mix_peak":max_peak}


def probes(cli,tmp):
    rate=48000
    t=np.arange(rate*2)/rate
    elapsed=np.maximum(0,t-.25)
    active=(t>=.25)&(t<1.75)
    steady=(t>=.5)&(t<1.5)
    def sinusoid(hz):
        return np.sin(2*np.pi*hz*elapsed)

    def series(hz):
        return .09*sinusoid(2*hz)+.1*sinusoid(3*hz)+.07*sinusoid(4*hz)

    kick_time=np.maximum(0,t-.9)
    kick=.4*np.exp(-40*kick_time)*np.sin(2*np.pi*(53*kick_time+1.5*(1-np.exp(-60*kick_time))))
    rng=np.random.default_rng(9)
    phase=2*np.pi*np.cumsum(105+4*np.sin(2*np.pi*5*t))/rate
    examples={
        "missing":(series(100),[100,200]),
        "missing_kick":(series(100)+kick,[100,200]),
        "unrelated":(.15*(sinusoid(232)+sinusoid(319)),[87]),
        "overlap":(series(94)+.8*series(133),[94,133,78,117,156]),
        "short_note":(series(100)*np.exp(-elapsed/.038),[]),
        "vibrato":(.09*np.sin(2*phase)+.1*np.sin(3*phase)+.07*np.sin(4*phase),[]),
        "noise":(.08*rng.standard_normal(len(t)),[]),
        "silence":(np.zeros(len(t)),[]),
        "upper":(series(510),[510]),
    }
    source,out=tmp/"input.wav",tmp/"out.wav"
    results, reference = {}, {}
    for case,(x,freqs) in examples.items():
        sf.write(source,x*active,rate,subtype="FLOAT")
        results[case]={}
        modes=(*MODES,"pre","post") if case in ("overlap","missing_kick","noise") else MODES
        for mode in modes:
            audition(cli,mode,source,out)
            y,_=sf.read(out)
            assert np.isfinite(y).all() and len(y)==len(t)
            window=np.hanning(steady.sum())
            amplitudes={f:db(2*abs(np.sum(window*y[steady]*np.exp(-2j*np.pi*f*t[steady])))/window.sum()) for f in freqs}
            row={"steady_rms_dbfs":db(rms(y[steady])),"tone_peak_dbfs":amplitudes}
            levels=np.sqrt(np.mean(y.reshape(-1,240)**2,axis=1))
            if case in ("missing","short_note"):
                above=np.flatnonzero(levels[50:350]>.25*(rms(y[steady]) if case=="missing" else max(levels)))
                row["onset_ms"]=int(above[0])*5 if len(above) else None
                row["first_60_ms_rms_dbfs"]=db(rms(y[12000:14880]))
            if case=="missing":
                reference[mode]=y
            if case=="missing_kick" and mode in reference:
                early=(t>=.9)&(t<1.02)
                late=(t>=1.10)&(t<1.35)
                row["kick_change_db_rel_baseline"]=[db(rms((y-reference[mode])[m])/rms(reference[mode][m])) for m in (early,late)]
            if case=="vibrato":
                envelope=levels[100:300]
                row["5ms_rms_p90_to_p10_db"]=db(np.percentile(envelope,90)/max(1.e-12,np.percentile(envelope,10)))
            if case=="silence":
                assert np.count_nonzero(y)==0
            results[case][mode]=row
    x,sr=sf.read(ROOT/"Raw/music_13.wav",always_2d=True)
    sf.write(source,np.tile(x,(6,1)),sr,subtype="FLOAT")
    times={m:round(float(np.median([audition(cli,m,source,out,timing=True) for _ in range(3)])),2)
           for m in ("dry",*MODES)}
    return {"probes":results,"desktop_processing_ms_per_audio_second":times}


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli",type=Path,default=CLI)
    parser.add_argument("--output",type=Path,default=TARGET)
    parser.add_argument("--only",choices=("probes","batch"))
    parser.add_argument("--regular",action="store_true",help="Use the updated eleven-recording collection")
    args=parser.parse_args()
    if args.regular and args.output.resolve()==TARGET.resolve():
        parser.error("--regular requires a new --output folder")
    args.output.mkdir(parents=True,exist_ok=True)
    if args.only!="batch":
        with tempfile.TemporaryDirectory(dir=args.output) as folder:
            result=probes(args.cli,Path(folder))
        (args.output/"probes.json").write_text(json.dumps(result,indent=2)+"\n")
    if args.only!="probes":
        sources=SOURCES if args.regular else PHASE2_SOURCES
        (args.output/"listening.json").write_text(json.dumps(batch(args.cli,args.output,sources),indent=2)+"\n")
    print(args.output)
