"""Render matched limiter auditions and measure gain around actual threshold crossings."""
import argparse
import json
import subprocess
from pathlib import Path

import numpy as np
import soundfile as sf
from scipy.signal import resample_poly

from compare_bass import CLI, ROOT


MODES = (("5clip2speed", -5, 0), ("5clip7speed", -5, 100), ("8clip2speed", -8, 0))
DEVELOPMENT = ("piano", "music_1", "music_7", "music_13", "voice_crowd_1", "ambience")
HELD_OUT = ("music_10", "vintage_8", "copyright_music_2", "voice_fem_2")


def db(value):
    return 20 * np.log10(np.maximum(np.abs(value), 1e-12))


def measure(source, reference, path, name, mode, ceiling, speed, cli):
    raw, rate = sf.read(source, always_2d=True)
    wet, sr = sf.read(reference / f"{name}_{mode}.wav", always_2d=True)
    delta, dr = sf.read(reference / f"{name}_{mode}_delta.wav", always_2d=True)
    assert rate == sr == dr and len(raw) == len(wet) and wet.shape == delta.shape
    # Recover the export's static trim and mono pan law without copying its dynamics.
    dry = np.broadcast_to(raw, wet.shape)
    trim = np.sum(dry * (wet - delta)) / np.sum(dry * dry)
    dry = dry * trim
    dest = path / f"{name}_{mode}.wav"
    subprocess.run([str(cli), "--input", str(source), "--output", str(dest),
                    "--limiter-enabled", "true", "--limiter-target", str(ceiling),
                    "--limiter-speed-linked", "false", "--limiter-speed", str(speed),
                    "--stereo-independence", "0", "--spectral-independence", "0",
                    "--bandwidth-extension", "false", "--upward", "0", "--downward", "0",
                    "--silence-enabled", "false", "--pregain", str(db(trim))], check=True)
    out, sr = sf.read(dest, always_2d=True)
    assert sr == rate and out.shape == raw.shape and np.isfinite(out).all()
    peak = db(np.max(np.abs(resample_poly(out, 4, 1, axis=0, window=("kaiser", 9.0)))))
    hop = round(rate * .001)

    def frames(x):
        return np.broadcast_to(x, wet.shape)[:len(x)//hop*hop].reshape(-1, hop, wet.shape[1])

    x = frames(dry)
    power = np.sum(x*x, axis=(1, 2))
    peak_db = db(np.max(np.abs(x), axis=(1, 2)))
    crossings = np.flatnonzero(peak_db > ceiling)
    active = np.zeros(len(power), dtype=bool)
    for event in crossings:
        active[max(0, event-8):event+121] = True
    active &= peak_db > -65

    def gain(y):
        return db(np.sum(x*frames(y), axis=(1, 2)) / np.maximum(power, 1e-20))

    diff = gain(out) - gain(wet)
    return dict(source=name, mode=mode, held_out=name in HELD_OUT,
                trim_db=round(float(db(trim)), 3), active_ms=int(active.sum()),
                gain_rmse_db=round(float(np.sqrt(np.mean(diff[active]**2))), 3) if active.any() else None,
                delta_closure_db=round(float(db(np.linalg.norm(wet-delta-dry)/np.linalg.norm(dry))), 1),
                peak_4x_dbfs=round(float(peak), 3))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", type=Path, default=CLI)
    parser.add_argument("--output", type=Path, default=ROOT / "Result/LimiterReference")
    parser.add_argument("--source", action="append", help="Reference basename, repeatable")
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    rows = []
    for name in args.source or DEVELOPMENT + HELD_OUT:
        source = ROOT / "Raw" / (("ambience_1" if name == "ambience" else name) + ".wav")
        for mode, ceiling, speed in MODES:
            rows.append(measure(source, ROOT/"Reference/Limiting", args.output, name,
                                mode, ceiling, speed, args.cli))
    (args.output/"metrics.json").write_text(json.dumps(rows, indent=2) + "\n")
