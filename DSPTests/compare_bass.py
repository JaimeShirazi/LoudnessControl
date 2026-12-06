"""Render the Phase 2B listening batch and run short source-derived bass probes."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import time

import numpy as np
import soundfile as sf

ROOT = Path(__file__).resolve().parent
CLI = ROOT.parent / "build/cmake/windows/DSPTests/Release/LoudnessControlCLI.exe"
BATCH = ROOT / "Result/BWE_Phase2B_Bass"
MODES = ("manual", "adaptive", "difference", "octave")
PHASE2_SOURCES = ("lowbrass", "highbrass", "voice_masc_1", "voice_fem_2", "piano", "vintage_3", "music_13")
SOURCES = (*PHASE2_SOURCES, "voice_masc_2", "voice_masc_3", "music_1", "music_7", "music_8")
# Fixed across recordings. Solos carry the same wet level as their corresponding mixes.
GAINS = dict(manual=0, adaptive=0, difference=6, octave=0)


def render(cli, mode, source, dest, gain=0, mix=False, timing=False, extra=()):
    args = [str(cli), "bass", "--mode", mode, "--input", str(source), "--output", str(dest),
            "--gain-db", str(gain), "--mix", str(mix).lower(), *extra]
    if timing:
        line=subprocess.check_output([*args, "--timing", "true"], text=True)
        return float(line.split()[-1])
    subprocess.run(args, check=True)


def rms(x):
    return np.sqrt(np.mean(np.square(x)))


def db(x):
    return round(float(20 * np.log10(max(1.e-12, x))), 1)


def batch(cli, target, sources=PHASE2_SOURCES):
    ratios, null = {}, 0.0
    for name in sources:
        source = ROOT / "Raw" / (name + ".wav")
        dry, rate = sf.read(source, always_2d=True)
        ratios[name] = {}
        for mode in MODES:
            solo = target / name / (mode + "-solo.wav")
            mixed = target / name / (mode + "-mix.wav")
            render(cli, mode, source, solo, GAINS[mode])
            render(cli, mode, source, mixed, GAINS[mode], True)
            if name == "highbrass":
                render(cli, mode, source, target/name/(mode+"-mix-plus6.wav"), GAINS[mode]+6, True)
            wet, sr = sf.read(solo, always_2d=True)
            out, sr2 = sf.read(mixed, always_2d=True)
            assert sr == sr2 == rate and wet.shape == out.shape == dry.shape
            assert all(sf.info(p).subtype == "FLOAT" for p in (solo, mixed))
            error = np.max(np.abs(out - wet - dry))
            null = max(null, error)
            assert error < 3.e-6 and np.isfinite(out).all()
            ratios[name][mode] = db(rms(wet) / rms(dry))
    return {"solo_relative_to_dry_rms_db": ratios, "max_mix_minus_wet_minus_dry": float(null)}


def probes(cli, tmp):
    sr = 48000
    t = np.arange(sr * 2) / sr
    active = (t >= 0.25) & (t < 1.75)
    steady = (t >= .5) & (t < 1.5)
    def sine(hz):
        return np.sin(2*np.pi*hz*t)

    def series(hz):
        return .09*sine(2*hz) + .1*sine(3*hz) + .07*sine(4*hz)

    freq = np.where(t < 1, 96., 132.) + 3*np.sin(2*np.pi*4*t)
    phase = 2*np.pi*np.cumsum(freq)/sr
    kick_time = np.maximum(0., t-.9)
    kick = .4*np.exp(-40*kick_time)*np.sin(2*np.pi*(53*kick_time + 1.5*(1-np.exp(-60*kick_time))))
    cases = {
        "missing": (series(100), [50, 100, 150, 200]),
        "unrelated": (.15*(sine(232)+sine(319)), [87, 116, 159.5]),
        "overlap": (series(94)+.8*series(133), [94, 133, 47, 66.5, 78, 117, 156]),
        "timbre": (.025*sine(100)+(.09+.07*sine(2))*sine(200)+.1*sine(300)+.07*sine(400), [50, 100, 150]),
        "glide_step": (.13*np.sin(phase)+.1*np.sin(2*phase)+.08*np.sin(3*phase), []),
        "kick": (series(100)+kick, [50, 100, 150, 200]),
    }
    source, dest = tmp/"input.wav", tmp/"output.wav"
    results = {}
    baseline = {}
    for case, (x, freqs) in cases.items():
        sf.write(source, x*active, sr, subtype="FLOAT")
        results[case] = {}
        for mode in MODES:
            render(cli, mode, source, dest)
            y, _ = sf.read(dest)
            assert len(y)==len(t) and np.isfinite(y).all()
            def amplitude(hz):
                window = np.hanning(steady.sum())
                return abs(np.sum(window*y[steady]*np.exp(-2j*np.pi*hz*t[steady])))*2/window.sum()
            row = {"rms_dbfs": db(rms(y[steady])),
                   "tone_dbfs": {str(f): db(amplitude(f)) for f in freqs}}
            if case == "missing":
                baseline[mode] = y
                # Time of first 5 ms RMS block above 25% of steady output. Put
                # the file's compensated time back on the causal device clock.
                blocks = np.sqrt(np.mean(y.reshape(-1,240)**2,axis=1))
                first = np.flatnonzero(blocks > .25*rms(y[steady]))[0]
                latency_ms = 1000*((512//2+32)*8+7*(8-1))/sr if mode in ("difference","octave") else 0
                row["causal_onset_ms"] = round(5*int(first)-250+latency_ms, 1)
            if case == "glide_step":
                # Estimate the local line in a short steady section of each note.
                hz = np.fft.rfftfreq(sr, 1/sr)
                for start in (.58, 1.38):
                    region=y[int(start*sr):int(start*sr)+sr//5]
                    mag=abs(np.fft.rfft(region*np.hanning(len(region)),n=sr))
                    mask=(hz>=30)&(hz<=200)
                    row[f"strongest_{start}s_hz"]=float(hz[mask][np.argmax(mag[mask])])
            if case == "kick":
                early=(t>=.9)&(t<1.02)
                late=(t>=1.10)&(t<1.35)
                row["kick_change_db_rel_baseline"]=[db(rms((y-baseline[mode])[m])/rms(baseline[mode][m]))
                                                    for m in (early,late)]
            results[case][mode] = row
    # Matched stereo file I/O baseline. Long enough to amortise process launch.
    music, rate = sf.read(ROOT/"Raw/music_13.wav",always_2d=True)
    sf.write(source,np.tile(music,(6,1)),rate,subtype="FLOAT")
    duration=6*len(music)/rate
    timing, processing = {}, {}
    for mode in ("dry", *MODES):
        times, measured = [], []
        for _ in range(3):
            start=time.perf_counter()
            measured.append(render(cli,mode,source,dest,timing=True))
            times.append(time.perf_counter()-start)
        timing[mode]=round(1000*float(np.median(times))/duration,2)
        processing[mode]=round(float(np.median(measured)),2)
    return {"native_probes":results,"desktop_wall_ms_per_audio_second":timing,
            "desktop_processing_ms_per_audio_second":processing}


if __name__ == "__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli",type=Path,default=CLI)
    parser.add_argument("--output",type=Path,default=BATCH)
    parser.add_argument("--only",choices=("batch","probes"))
    parser.add_argument("--regular",action="store_true",help="Use the regular twelve-recording collection")
    args=parser.parse_args()
    if args.regular and args.output.resolve()==BATCH.resolve():
        parser.error("--regular requires a new --output folder")
    args.output.mkdir(parents=True,exist_ok=True)
    if args.only != "probes":
        sources=SOURCES if args.regular else PHASE2_SOURCES
        (args.output/"listening.json").write_text(json.dumps(batch(args.cli,args.output,sources),indent=2)+"\n")
    if args.only != "batch":
        with tempfile.TemporaryDirectory(dir=args.output) as folder:
            summary=probes(args.cli, Path(folder))
        (args.output/"probes.json").write_text(json.dumps(summary,indent=2)+"\n")
    print(args.output)
