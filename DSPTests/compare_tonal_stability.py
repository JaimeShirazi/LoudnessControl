"""Compare source-aligned tonal renders around loudness rises and bass hits."""
import argparse
import json
from pathlib import Path

import numpy as np
import pyloudnorm as pyln
from scipy import signal

from audio_metrics import alignment, db, kweight, lufs, read


def energy(x, width, hop):
    total = np.r_[0.0, np.cumsum(np.sum(x*x, axis=1))]
    starts = np.arange(0, len(x)-width+1, hop)
    return (total[starts+width]-total[starts])/width


def measure(dry, alternatives, rate):
    meter = pyln.Meter(rate)
    width, hop = round(0.020*rate), round(0.005*rate)
    window = lambda x: energy(x, width, hop)
    bands = ((25, 140), (140, 500), (500, 2000), (2000, 6000), (6000, min(16000, rate*0.45)))
    filters = [signal.butter(3, band, btype="bandpass", fs=rate, output="sos") for band in bands if band[0] < band[1]]

    def measure_channels(x):
        return np.stack([window(kweight(x, meter)),
                         *[window(signal.sosfiltfilt(sos, x, axis=0)) for sos in filters]])

    x = measure_channels(dry)
    if x.shape[1] < 20:
        raise ValueError("At least 120 ms of audio required")
    time = (width/2 + hop*np.arange(x.shape[1])) / rate
    if x[0].max() <= 1e-15:
        raise ValueError("Raw audio has no usable programme energy")
    start = np.flatnonzero(x[0] > x[0].max()*1e-3)[0]
    active = x[0] > x[0].max()*1e-4

    def events(i, delay, prominence):
        indices = signal.find_peaks(db(x[i]), distance=round(delay*rate/hop), prominence=prominence,
                                    height=db(x[i].max())-22)[0]
        return np.asarray(sorted(indices, key=lambda j: x[i, j], reverse=True)[:12], dtype=int)

    bass, loud = events(1, 0.12, 3), events(0, 0.075, 3)
    bass_share = x[1]/np.maximum(1e-15, x[1:].sum(axis=0))
    light_bass, dominant_bass = np.percentile(bass_share[active], [25, 75])
    source_level = lufs(dry, meter)
    result = {}
    for name, wet in alternatives.items():
        y = measure_channels(wet)
        gain = db(y)-db(x)
        delta = db(window(wet-dry))-db(window(dry))
        trim = lufs(wet, meter)
        sound = gain[0]
        on = (time >= time[start]) & (time < time[start]+0.160) & active
        pre = np.arange(-8, -2)
        post = np.arange(5, 23)

        def event_rows(indices):
            def item(i):
                after = np.clip(i+post, 0, len(time)-1)
                before = np.clip(i+pre, 0, len(time)-1)
                center = round(time[i]*rate)
                span = slice(max(0, center-width//2), center+width//2)
                dry_peak, wet_peak = np.max(abs(dry[span])), np.max(abs(wet[span]))
                return {"s": time[i], "peak_delta_db": db(wet_peak**2)-db(dry_peak**2),
                        "bass_db": gain[1, i],
                        "body_db": gain[2, i],
                        "k_energy_db": sound[i],
                        "bass_tail_db": np.median(gain[1, after]),
                        "bass_gain_change_from_before_db": gain[1, i]-np.median(gain[1, before])}
            return [item(i) for i in indices]

        p10, p90 = np.percentile(sound[active], [10, 90])
        result[name] = {
            "integrated_lu": trim-source_level if trim is not None and source_level is not None else None,
            "peak_change_db": 20*np.log10(np.max(abs(wet))/np.max(abs(dry))),
            "local_k_gain_p10_p90_db": [p10, p90],
            "local_k_gain_swing_db": p90-p10,
            "startup_k_gain_range_db": np.percentile(sound[on], [10, 90]).tolist(),
            "relative_delta_p10_p50_p90_db": np.percentile(delta[active], [10, 50, 90]).tolist(),
            "average_band_gains_db": (db(y[1:].mean(axis=1))-db(x[1:].mean(axis=1))).tolist(),
            "bass_light_median_band_gain_db": np.median(gain[1:, active & (bass_share <= light_bass)], axis=1).tolist(),
            "bass_heavy_median_band_gain_db": np.median(gain[1:, active & (bass_share >= dominant_bass)], axis=1).tolist(),
            "bass_events": event_rows(bass),
            "loud_events": event_rows(loud),
        }
    return {"band_limits_hz": bands, "active_start_s": time[start], "renders": result}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--raw", type=Path, required=True)
    parser.add_argument("--wet", type=Path, action="append", required=True)
    options = parser.parse_args()
    dry, rate = read(options.raw)
    wet, timing = {}, {}
    for path in options.wet:
        audio, sample_rate = read(path)
        if audio.shape != dry.shape or sample_rate != rate:
            raise ValueError(f"{path}: format or length mismatch")
        timing[str(path)] = alignment(dry, audio, rate)
        if timing[str(path)]["status"] == "suspected_shift":
            raise ValueError(f"{path}: suspected sample offset")
        wet[str(path)] = audio
    print(json.dumps(measure(dry, wet, rate) | {"alignment": timing}, indent=2))


if __name__ == "__main__":
    main()
