"""Time-local evidence for treble auditions. Work with complex Raw/reference frames in float."""
import json
from pathlib import Path

import numpy as np
from scipy import signal, stats

from audio_metrics import activity, check_pair, db, read, spectrum

ROOT = Path(__file__).resolve().parent
BANDS = [(750, 1800), (1800, 3500), (3500, 6000), (6000, 10000), (10000, 16000)]
SOURCES = ("highbrass", "lowbrass", "piano", "voice_fem_2", "voice_masc_1",
           "vintage_3", "vintage_1", "music_3", "music_7", "music_8", "vintage_4")


def inspect(name):
    x, rate = read(ROOT / "Raw" / f"{name}.wav")
    y, other = read(ROOT / "Reference/BandwidthExtension" / f"{name}.wav")
    if x.shape[1] == 1 and y.shape[1] == 2:
        x = np.repeat(x, 2, axis=1)
    aligned = check_pair(x, y, rate, other)
    f, t, a = spectrum(x, rate, .040)
    _, _, b = spectrum(y, rate, .040)
    power, active, events, attack, stable, _ = activity(f, a)
    masks = [(f >= lo) & (f < hi) for lo, hi in BANDS]
    def energies(p):
        return np.column_stack([p[:, m].sum(axis=1) for m in masks])
    raw = energies(power)
    ref = energies((abs(b)**2).sum(axis=2))
    local = {}
    total = power.sum(axis=1)
    for label, eligible, score in (
        ("attack", attack, events), ("sustain", stable, total),
        ("quiet", active, -abs(db(total)-np.percentile(db(total[active]), 15))),
        ("dense", active, raw[:, 2:].sum(axis=1))):
        if not eligible.any():
            continue
        i = np.argmax(np.where(eligible, score, -np.inf))
        sl = slice(max(0, i-4), min(len(t), i+5))
        delta = db(ref[sl].sum(axis=0))-db(raw[sl].sum(axis=0))
        # Fit one complex gain per bin and channel over this neighbourhood.
        # High explained power can include generation coherent with the dry.
        xa, yb = a[sl], b[sl]
        explained = abs((yb*xa.conj()).sum(axis=0))**2 / np.maximum(1.e-25, (abs(xa)**2).sum(axis=0))
        ypower = (abs(yb)**2).sum(axis=0)
        coherence = [explained[m].sum()/max(1.e-25, ypower[m].sum()) for m in masks]
        row = dict(time_s=round(float(t[i]), 3), band_change_db=delta.round(1).tolist(),
                   dry_predictable_fraction=[round(float(v), 2) for v in coherence])
        # Check the held-out centre against nearby windows with disjoint samples.
        train = np.flatnonzero((abs(t-t[i]) >= .041) & (abs(t-t[i]) <= .105))
        if len(train) >= 3:
            h = (b[train]*a[train].conj()).sum(axis=0)/(abs(a[train])**2).sum(axis=0).clip(1.e-15)
            err = abs(b[i]-h*a[i])**2
            row["held_frame_error_to_ref_db"] = [
                round(float(db(err[m].sum()/max(1.e-15, (abs(b[i,m])**2).sum()))),1) for m in masks]
        if name.endswith("brass") and label == "sustain":
            # A single brass note allows an independent period estimate.
            start = round((t[i]-.02)*rate)
            wave = x[start:start+round(.04*rate), 0]
            ac = signal.correlate(wave, wave, method="fft")[len(wave)-1:]
            peaks = signal.find_peaks(ac)[0]
            periods = peaks[(peaks >= rate/1500) & (peaks <= rate/65)]
            if len(periods):
                lag = periods[np.argmax(ac[periods])]
                hz = rate / (lag+.5*(ac[lag-1]-ac[lag+1])/(ac[lag-1]-2*ac[lag]+ac[lag+1]))
                distances = abs(f/hz-np.rint(f/hz))*hz
                # Tolerance includes Hann resolution and small intra-frame drift.
                line = distances < np.minimum(.23*hz, 38+.002*f)
                upper = (f >= 3500) & (f < 10000)
                row.update(f0_hz=round(hz,1), grid_fraction=[
                    round(float(v[upper & line].sum()/v[upper].sum()), 2)
                    for v in (power[i], (abs(b[i])**2).sum(axis=1))])
                orders = (np.arange(2, int(10000/hz))*hz)
                row["strongest_ref_orders_above_3500"] = sorted(
                    (int(round(o/hz)) for o in orders if o > 3500),
                    key=lambda n: -ypower[abs(f-n*hz)<max(38,.002*n*hz)].sum())[:5]
                # The difference of two harmonic grids still looks harmonic.
                # Compare the slope of consecutive line powers in each recording.
                orders = orders[(orders > 3500) & (orders < 9000)]
                row["line_slope_db_per_octave_raw_ref"] = [
                    round(float(stats.theilslopes(
                        [db(v[abs(f-o)<max(38, .002*o)].sum()) for o in orders],
                        np.log2(orders)).slope), 1)
                    for v in (power[i], (abs(b[i])**2).sum(axis=1))]
        local[label] = row
    # Relative shape relationships remove a common level change from either recording.
    base = db(raw.sum(axis=1))
    upper = db(ref[:, 3:].sum(axis=1))-db(ref.sum(axis=1))
    association = [round(float(stats.spearmanr((db(raw[:, j])-base)[active], upper[active]).statistic),2)
                   for j in range(3)]
    return dict(alignment=aligned, passages=local, donor_shape_correlations=association)


if __name__ == "__main__":
    dest = ROOT / "Result/BWE_TrebleIteration2"
    dest.mkdir(parents=True, exist_ok=True)
    data = {n: inspect(n) for n in SOURCES}
    (dest/"reference_passages.json").write_text(json.dumps(data, indent=2)+"\n")
    for n, r in data.items():
        print(n, r["alignment"]["status"], r["donor_shape_correlations"])
        for label in ("sustain", "attack", "quiet", "dense"):
            if label in r["passages"]:
                p = r["passages"][label]
                print(label, p["time_s"], p["band_change_db"], p["dry_predictable_fraction"][2:],
                      p.get("f0_hz", ""), p.get("grid_fraction", ""), p.get("strongest_ref_orders_above_3500", ""))
