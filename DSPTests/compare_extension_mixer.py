"""Render adaptive mixer corners, independently applied stems and SI-only controls."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import subprocess
import tempfile

import numpy as np
from scipy.signal import welch
import soundfile as sf

from compare_bass import CLI, ROOT, SOURCES


def mix(cli, source, dest, si, speed, tap="final", *extra):
    subprocess.run([str(cli), "mixer", "--input", str(source), "--output", str(dest),
                    "--si", str(si), "--speed", str(speed), "--tap", tap, *extra], check=True)


def powers(x, rate):
    f, p = welch(x, rate, nperseg=min(len(x), 4096), axis=0)
    return np.array([p[(f >= lo) & (f < hi)].sum() for lo, hi in
                     ((35, 100), (100, 300), (300, 650), (4000, 8000), (8000, 16000))])


def changes(x, y):
    return (10*np.log10(np.maximum(y, 1.e-25)/np.maximum(x, 1.e-25))).round(2).tolist()


def recording(cli, source, target):
    folder = target/source.stem
    dry, rate = sf.read(source, always_2d=True)
    raw = powers(dry, rate)
    report = {}

    def read(path):
        x, sr = sf.read(path, always_2d=True)
        assert sr == rate and x.shape == dry.shape and sf.info(path).subtype == "FLOAT"
        assert np.isfinite(x).all()
        return x

    states = [(0, 0), (0, 100), (100, 0), (100, 100)]
    if source.stem in SOURCES:
        states.append((50, 50))
    for si, speed in states:
        state = f"si{si}-speed{speed}"
        final = folder/f"{state}.wav"
        mix(cli, source, final, si, speed)
        out = read(final)
        # SI has no allocator influence at full Speed. Keep one set of identical stems.
        shared = si == 100 and speed == 100
        allocation = "si0-speed100" if shared else state
        diagnostics = folder/"stems"/allocation
        if not shared:
            for tap in ("harmonic", "percussion", "lift", "generated"):
                mix(cli, source, diagnostics/f"{tap}.wav", si, speed, tap)
            if si:
                mix(cli, source, diagnostics/"pre-si.wav", si, speed, "pre-si")
        pre_path = folder/f"{allocation}.wav" if not si or shared else diagnostics/"pre-si.wav"
        pre = read(pre_path)
        generated = read(diagnostics/"generated.wav")
        components = [read(diagnostics/f"{tap}.wav") for tap in ("harmonic","percussion","lift")]
        assert np.max(abs(sum(components)-generated)) < 3.e-6
        assert np.max(abs(dry+generated-pre)) < 3.e-6
        pre_power = powers(pre, rate)
        row = dict(pre_vs_raw_db=changes(raw, pre_power), final_vs_pre_db=changes(pre_power, powers(out, rate)),
                   component_rms_dbfs=[round(float(10*np.log10(np.mean(v*v)+1.e-24)),2) for v in components],
                   final_peak=float(np.max(abs(out))))
        if si:
            control = folder/"si-only"/f"{state}.wav"
            mix(cli, source, control, si, speed, "final", "--bwe", "false")
            row["si_only_vs_raw_db"] = changes(raw, powers(read(control), rate))
        if source.stem in ("piano","music_13"):
            with tempfile.TemporaryDirectory(dir=folder) as temp:
                other = Path(temp)/"check.wav"
                if shared:
                    mix(cli, source, other, si, speed, "pre-si", "--block-size", "79")
                    assert np.array_equal(read(other), pre)
                if si:
                    subprocess.run([str(cli), "--input", str(pre_path), "--output", str(other),
                        "--spectral-independence", str(si), "--speed", str(speed), "--upward","0",
                        "--downward","0","--silence-enabled","false","--limiter-enabled","false",
                        "--bandwidth-extension","false"], check=True)
                    assert np.array_equal(read(other), out)
        report[state] = row
    (folder/"metrics.json").write_text(json.dumps(report,indent=2)+"\n")
    return source.stem


if __name__ == "__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli",type=Path,default=CLI)
    parser.add_argument("--output",type=Path,default=ROOT/"Result/BWE_AdaptiveMixer")
    parser.add_argument("--source",action="append",help="Raw filename stem, repeatable")
    parser.add_argument("--jobs",type=int,choices=range(1,5),default=2)
    args=parser.parse_args()
    inputs=sorted((ROOT/"Raw").glob("*.wav"))
    if args.source:
        missing=set(args.source)-{p.stem for p in inputs}
        if missing: parser.error(f"Unknown Raw names: {sorted(missing)}")
        inputs=[p for p in inputs if p.stem in args.source]
    args.output.mkdir(parents=True,exist_ok=True)
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        for name in pool.map(lambda p: recording(args.cli,p,args.output),inputs):
            print(name,flush=True)
