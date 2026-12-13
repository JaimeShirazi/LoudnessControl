"""Measure moving upper-frequency EQ edges in aligned dry/wet renders."""
import argparse
import json
from pathlib import Path

import numpy as np
import soundfile as sf
from scipy import signal

from audio_metrics import alignment, db, read, spectrum


def percentile(values, valid, q=90):
    return round(float(np.percentile(values[valid], q)), 3) if valid.any() else None


def measure(dry, wet, rate, details=False):
    f, time, x = spectrum(dry, rate, 0.032)
    _, _, y = spectrum(wet, rate, 0.032)
    xx = np.sum(abs(x)**2, axis=2)
    yy = np.sum(abs(y)**2, axis=2)
    xy = np.sum(x.conj()*y, axis=2)
    edges = 1250*2**(np.arange(24)/6)
    edges = edges[edges < 0.48*rate]
    starts = np.searchsorted(f, edges)
    if len(starts) < 6 or np.any(np.diff(starts) == 0):
        raise ValueError("Insufficient frequency resolution for treble edge measurements")

    def pool(power):
        return np.stack([power[:, lo:hi].sum(axis=1, dtype=np.result_type(power.dtype, np.float64))
                         for lo, hi in zip(starts[:-1], starts[1:])], axis=1)

    p, q, cross = pool(xx), pool(yy), pool(xy)
    level = xx.sum(axis=1)
    supported = (level[:, None] > level.max()*1e-4) & (p > level[:, None]*1e-5) & (p > p.max(axis=0)*1e-4)
    coherent = abs(cross)**2 > 0.85*p*q
    gain = db(q) - db(p)
    phase = np.angle(cross)
    # Wide enough to resolve the contour through moving musical partials.
    # The slope rejects broadband level movement by construction.
    slope = 3*(gain[:, 2:] - gain[:, :-2])
    valid = supported & coherent
    slope_valid = valid[:, 2:] & valid[:, :-2]
    shift = 4  # 32 ms
    move = slope[shift:] - slope[:-shift]
    move_valid = slope_valid[shift:] & slope_valid[:-shift]
    phase_move = np.angle(np.exp(1j*(phase[shift:] - phase[:-shift])))
    phase_valid = valid[shift:] & valid[:-shift]

    # Broad correction and edge motion are reported together so an inert EQ
    # cannot pass on the strength of a low edge score.
    octave_gain = []
    for i in range(0, len(starts)-6, 6):
        p0, q0 = p[:, i:i+6].sum(axis=1), q[:, i:i+6].sum(axis=1)
        good = valid[:, i:i+6].sum(axis=1) >= 3
        octave_gain.append((db(q0) - db(p0), good))
    broad = {f"{edges[i*6]:.0f}-{edges[(i+1)*6]:.0f}": {
                "gain_median_db": percentile(g, ok, 50),
                "gain_swing_db": round(float(np.ptp(np.percentile(g[ok], [10, 90]))), 3) if ok.any() else None,
                **({"above_body_median_db": percentile(g-octave_gain[0][0], ok & octave_gain[0][1], 50)}
                   if i else {})}
             for i, (g, ok) in enumerate(octave_gain)}
    centres = np.sqrt(edges[:-1]*edges[1:])
    high = centres[1:-1] >= 2500
    high_phase = centres >= 2500
    energy = p[:, :-2] + p[:, 2:]
    event = np.where(move_valid & high, abs(move)*np.sqrt(energy[shift:]), 0.0)
    ranked = signal.find_peaks(event.max(axis=1), distance=12)[0]
    best = sorted(ranked, key=lambda i: event[i].max(), reverse=True)[:5]
    result = {
        "edge_motion_p90_db_per_oct": percentile(abs(move), move_valid & high),
        "phase_motion_p90_deg": percentile(abs(np.degrees(phase_move)), phase_valid & high_phase),
        "phase_p90_deg": percentile(abs(np.degrees(phase)), valid & high_phase),
        "supported_fraction": round(float(np.mean((valid & high_phase)[:, high_phase])), 3),
        "broad": broad,
        "edge_events": [{"s": round(float(time[i+shift]), 3),
                         "hz": round(float(centres[1:-1][np.argmax(event[i])])),
                         "slope_change_db_per_oct": round(float(move[i, np.argmax(event[i])]), 3)}
                        for i in best if event[i].max() > 0],
    }
    if details:
        result["trace"] = {"seconds": time.tolist(), "centres_hz": centres.tolist(),
                           "gain_db": np.where(valid, gain, None).tolist(),
                           "phase_degrees": np.where(valid, np.degrees(phase), None).tolist()}
    return result


def self_check():
    rate = 48000
    dry = np.random.default_rng(27).normal(0, 0.1, rate*3)
    f, t, frames = signal.stft(dry, rate, nperseg=768, noverlap=576)
    freq = np.maximum(f[:, None], 1.0)
    amplitude = 0.68 + 0.18*np.sin(t*2*np.pi*3)
    cutoff = 5000*2**(0.95*np.sin(t*2*np.pi*3))
    shelf = 0.32 + 0.68 / (1 + (5000/freq)**10)
    sweep = 0.32 + 0.68 / (1 + (cutoff/freq)**10)
    shapes = {"static_shelf": shelf, "broadband_motion": amplitude, "sweeping_edge": sweep}
    results = {name: measure(dry[:, None], signal.istft(g*frames, rate, nperseg=768,
                            noverlap=576)[1][:len(dry), None], rate)
               for name, g in shapes.items()}
    scores = {key: r["edge_motion_p90_db_per_oct"] for key, r in results.items()}
    if scores["sweeping_edge"] < 4*max(scores["static_shelf"], scores["broadband_motion"]):
        raise RuntimeError(f"Moving-edge positive control failed: {scores}")
    return scores


def phase_auditions(dry, wet, rate, directory):
    """Offline counterfactuals for short aligned passages with generators off."""
    window = round(0.016*rate)
    overlap = 3*window//4
    directory.mkdir(parents=True, exist_ok=True)
    _, _, x = signal.stft(dry.T, rate, nperseg=window, noverlap=overlap)
    _, _, y = signal.stft(wet.T, rate, nperseg=window, noverlap=overlap)
    written = {}
    for label, magnitude, phase in (("wet-magnitude-dry-phase", abs(y), np.angle(x)),
                                    ("dry-magnitude-wet-phase", abs(x), np.angle(y))):
        _, samples = signal.istft(magnitude*np.exp(1j*phase), rate, nperseg=window, noverlap=overlap)
        dest = directory/f"{label}.wav"
        sf.write(dest, samples[:, :len(dry)].T, rate, subtype="FLOAT")
        written[label] = str(dest)
    return written


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--raw", type=Path)
    parser.add_argument("--wet", type=Path, action="append", default=[])
    parser.add_argument("--detail", action="store_true", help="Include supported time/frequency gain and phase")
    parser.add_argument("--self-check", action="store_true")
    parser.add_argument("--phase-audition-dir", type=Path,
                        help="Write two float WAV counterfactuals for one aligned pair with BWE off")
    options = parser.parse_args()
    if options.phase_audition_dir is not None and len(options.wet) != 1:
        parser.error("--phase-audition-dir requires exactly one --wet")
    results = {}
    if options.self_check:
        results["self_check"] = self_check()
    if options.wet:
        if not options.raw:
            parser.error("--raw is required with --wet")
        dry, rate = read(options.raw)
        for path in options.wet:
            wet, wet_rate = read(path)
            aligned = np.repeat(dry/np.sqrt(2), 2, axis=1) if dry.shape[1] == 1 and wet.shape[1] == 2 else dry
            if aligned.shape != wet.shape or rate != wet_rate:
                raise ValueError(f"{path}: format or length mismatch")
            timing = alignment(aligned, wet, rate)
            if timing["status"] == "suspected_shift":
                raise ValueError(f"{path}: suspected sample offset {timing['lags_samples']}")
            results[str(path)] = {"alignment": timing["status"]} | measure(aligned, wet, rate, options.detail)
            if options.phase_audition_dir is not None:
                if timing["status"] != "consistent_with_zero_lag":
                    raise ValueError(f"{path}: phase auditions require reliable alignment")
                results["phase_auditions"] = phase_auditions(aligned, wet, rate, options.phase_audition_dir)
    if not results:
        parser.error("provide --raw and --wet, or --self-check")
    print(json.dumps(results, indent=2))


if __name__ == "__main__":
    main()
