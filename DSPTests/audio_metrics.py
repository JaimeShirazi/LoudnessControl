"""Local measurements for aligned WAV pairs. Arrays stay in this module."""

import html

import numpy as np
import pyloudnorm as pyln
import soundfile as sf
from scipy import signal, stats


FLOOR = 1e-15
EDGES = (0, 80, 160, 320, 640, 1250, 2500, 5000, 10000, 20000, np.inf)
DOMAINS = ("spectral", "dynamics", "spatial")


def read(path):
    x, rate = sf.read(path, dtype="float64", always_2d=True)
    if not len(x) or x.shape[1] not in (1, 2) or rate < 4000 or not np.isfinite(x).all():
        raise ValueError(f"{path.name}: expected finite, non-empty mono/stereo WAV at ≥4 kHz")
    return x, rate


def db(power):
    return 10 * np.log10(np.maximum(FLOOR, power))


def finite(value):
    return round(float(value), 4) if np.isfinite(value) else None


def distribution(values):
    values = np.asarray(values)
    values = values[np.isfinite(values)]
    if not values.size:
        return {"n": 0}
    p = np.percentile(values, [10, 50, 90])
    return {"n": int(values.size), "p10": finite(p[0]), "median": finite(p[1]), "p90": finite(p[2])}


def alignment(x, y, rate):
    """Check several energetic 250 ms anchors for shifts within ±100 ms."""
    if max(np.max(np.abs(x)), np.max(np.abs(y))) < 1e-8:
        return {"status": "silent", "lags_samples": []}
    channel = int(np.argmax(np.mean(x*x, axis=0)))
    a, b = x[:, channel], y[:, channel]
    width = min(round(0.25*rate), len(a))
    search = round(0.1*rate)
    starts = np.unique(np.linspace(0, len(a)-width, 13).astype(int))
    candidates = [max(group, key=lambda i: np.mean(a[i:i+width]**2))
                  for group in np.array_split(starts, min(3, len(starts)))]
    lags, scores, shifted, uncertain = [], [], [], 0
    for start in candidates:
        anchor = a[start:start+width]
        anchor = anchor-np.mean(anchor)
        p = np.dot(anchor, anchor)
        if p/width < 1e-12:
            continue
        left, right = max(0, start-search), min(len(b), start+width+search)
        segment = b[left:right]
        integral = np.r_[0, np.cumsum(segment)]
        square = np.r_[0, np.cumsum(segment**2)]
        energy = square[width:]-square[:-width] - (integral[width:]-integral[:-width])**2/width
        numerator = signal.correlate(segment, anchor, mode="valid", method="fft")
        corr = np.divide(numerator, np.sqrt(np.maximum(FLOOR, p*energy)),
                         out=np.zeros_like(numerator), where=energy > p*1e-8)
        corr = np.clip(corr, -1, 1)
        at_zero = abs(corr[start-left])
        peak = int(np.argmax(np.abs(corr)))
        best = abs(corr[peak])
        lag = int(peak+left-start)
        lags.append(lag)
        scores.append(finite(at_zero))
        if best >= 0.55 and best-at_zero > 0.10 and abs(lag) > 1:
            shifted.append(lag)
        elif at_zero < 0.45 or (best-at_zero > 0.055 and abs(lag) > 2):
            uncertain += 1
    agreeing = any(abs(a-b) <= 2 for i, a in enumerate(shifted) for b in shifted[i+1:])
    if agreeing or (len(scores) == 1 and shifted):
        status = "suspected_shift"
    elif not scores or uncertain or shifted:
        status = "uncertain"
    else:
        status = "consistent_with_zero_lag"
    return {"status": status, "lags_samples": lags, "zero_lag_abs_correlation": scores}


def check_pair(raw, processed, rate, other_rate):
    if rate != other_rate or raw.shape != processed.shape:
        raise ValueError(f"sample rate/frame/channel mismatch: {rate} Hz {raw.shape} vs {other_rate} Hz {processed.shape}")
    return alignment(raw, processed, rate)


def kweight(x, meter):
    # Use the same K-weighting filters as the integrated loudness meter.
    for section in meter._filters.values():
        x = section.apply_filter(x.T).T
    return x


def lufs(x, meter):
    if len(x) < round(0.4*meter.rate):
        return None
    with np.errstate(divide="ignore", invalid="ignore"):
        return finite(meter.integrated_loudness(x))


def spectrum(x, rate, seconds):
    size = min(len(x), max(2, round(seconds*rate)))
    hop = max(1, size//4)
    starts = np.arange(0, len(x)-size+1, hop)
    window = signal.windows.hann(size, sym=False)
    f = np.fft.rfftfreq(size, 1/rate)
    frames = np.empty((len(starts), len(f), x.shape[1]), dtype=np.complex64)
    for first in range(0, len(starts), 128):
        ix = starts[first:first+128, None]+np.arange(size)
        frames[first:first+128] = np.fft.rfft(x[ix]*window[None, :, None], axis=1)/np.sqrt(np.sum(window**2))
    return f, (starts+size/2)/rate, frames


def band_masks(f):
    return {f"{low:g}-{high:g}": (f >= low) & (f < high)
            for low, high in zip(EDGES[:-1], EDGES[1:]) if np.any((f >= low) & (f < high))}


def band_energy(power, masks):
    return {name: np.sum(power[:, mask], axis=1, dtype=np.float64) for name, mask in masks.items()}


def operating_frames(power):
    return power > max(FLOOR, np.max(power)*1e-4)


def activity(f, frames):
    power = np.sum(np.abs(frames)**2, axis=2, dtype=np.float64)
    total = power.sum(axis=1)
    active = operating_frames(total)
    shape = np.sqrt(power/np.maximum(FLOOR, total[:, None]))
    flux = np.r_[0, np.linalg.norm(np.maximum(0, np.diff(shape, axis=0)), axis=1)]
    level_rise = np.r_[0, np.maximum(0, np.diff(db(total)))]
    events = flux + 0.025*np.minimum(level_rise, 20)
    transient = active & (events >= max(0.10, np.percentile(events[active], 85) if active.any() else 0.10))
    body = (f >= 100) & (f <= 9000)
    if body.any():
        p = power[:, body]
        flat = np.exp(np.log(np.maximum(FLOOR, p)).mean(axis=1))/np.maximum(FLOOR, p.mean(axis=1))
    else:
        flat = np.ones(len(power))
    sustained = active & (events < 0.10) & (flat < 0.12)
    return power, active, events, transient, sustained, flat


def spatial(a, b):
    left, right = np.sum(np.abs(a)**2), np.sum(np.abs(b)**2)
    if left+right <= FLOOR:
        return None
    cross = np.sum(a*np.conj(b))
    return {"right_over_left_db": finite(db(right)-db(left)),
            "correlation": finite(cross.real/np.sqrt(left*right)) if left*right > FLOOR**2 else None,
            "side_over_mid_db": finite(db(max(0, left+right-2*cross.real))-db(max(0, left+right+2*cross.real)))}


def describe(x, meter, f, frames, active, events, transient, sustained, flat, domains):
    result = {}
    if "dynamics" in domains:
        result["dynamics"] = {"integrated_lufs": lufs(x, meter), "rms_dbfs": finite(db(np.mean(x*x))),
                              "peak_dbfs": finite(db(np.max(x*x))),
                              "crest_db": finite(db(np.max(x*x))-db(np.mean(x*x))),
                              "transient_frame_fraction": finite(np.mean(transient[active])) if active.any() else None,
                              "sustained_tonal_frame_fraction": finite(np.mean(sustained[active])) if active.any() else None,
                              "activity": distribution(events[active])}
    if "spectral" in domains:
        spectrum_active = operating_frames(np.sum(np.abs(frames)**2, axis=(1, 2)))
        p = np.sum(np.abs(frames[spectrum_active])**2, axis=(0, 2), dtype=np.float64)
        total = p.sum()
        if total > FLOOR:
            centroid = np.dot(f, p)/total
            result["spectral"] = {"centroid_hz": finite(centroid),
                                  "spread_hz": finite(np.sqrt(np.dot((f-centroid)**2, p)/total)),
                                  "rolloff95_hz": finite(f[np.searchsorted(np.cumsum(p), 0.95*total)]),
                                  "flatness": distribution(flat[active]),
                                  "band_share_db": {n: finite(db(p[m].sum()/total)) for n, m in band_masks(f).items()}}
    if "spatial" in domains and x.shape[1] == 2:
        result["spatial"] = {"overall": spatial(x[:, 0], x[:, 1]),
                             "bands": {name: spatial(frames[:, m, 0], frames[:, m, 1])
                                       for name, m in band_masks(f).items()}}
    return result


def local_energy(k, rate, seconds):
    width = min(len(k), round(0.020*rate))
    centre = np.rint(seconds*rate).astype(int)
    start = np.clip(centre-width//2, 0, len(k)-width)
    integral = np.r_[0, np.cumsum(np.sum(k*k, axis=1))]
    return np.maximum(0, (integral[start+width]-integral[start])/width)


def relation(x, y, minimum=20):
    usable = np.isfinite(x) & np.isfinite(y)
    a, b = np.asarray(x)[usable], np.asarray(y)[usable]
    rho = stats.spearmanr(a, b).statistic if len(a) >= minimum and np.ptp(a) > 0 and np.ptp(b) > 0 else np.nan
    return {"n": len(a), "spearman": finite(rho)}


def analyse(x, rate, targets, domains, offset, detailed):
    meter = pyln.Meter(rate)
    # Longer windows resolve bass and steady response. Short windows track events.
    f, _, base = spectrum(x, rate, 0.085)
    fast_f, time, fast = spectrum(x, rate, 0.024)
    px, active, events, transient, sustained, flat = activity(fast_f, fast)
    kx = kweight(x, meter)
    energy = local_energy(kx, rate, time)
    valid = active & (db(energy) > -75)
    source = describe(x, meter, f, base, active, events, transient, sustained, flat, domains)
    comparisons = {}
    traces = {}
    for label, y in targets.items():
        _, _, processed = spectrum(y, rate, 0.085)
        _, _, processed_fast = spectrum(y, rate, 0.024)
        py = np.sum(np.abs(processed_fast)**2, axis=2, dtype=np.float64)
        ky = kweight(y, meter)
        broadband = db(local_energy(ky, rate, time))-db(energy)
        masks = band_masks(fast_f)
        x_bands, y_bands = band_energy(px, masks), band_energy(py, masks)
        ratios = np.full((len(time), len(masks)), np.nan)
        bands = list(masks)
        for i, name in enumerate(bands):
            p, q = x_bands[name], y_bands[name]
            reliable = valid & (p > px.sum(axis=1)*1e-4) & (p > np.max(p)*1e-4) & (p > FLOOR)
            ratios[reliable, i] = db(q[reliable])-db(p[reliable])
        # Remove broadband movement before estimating changes in relative tone.
        tone = ratios-broadband[:, None]
        changes = np.abs(np.diff(tone, axis=0, prepend=np.full((1, len(bands)), np.nan)))
        count = np.sum(np.isfinite(changes), axis=1)
        velocity = np.divide(np.nansum(changes, axis=1), count, out=np.full(len(time), np.nan), where=count >= 2)
        if len(time) > 1:
            velocity /= (time[1]-time[0])*1e3/10  # dB per 10 ms
        onset = np.flatnonzero(transient & ~np.r_[False, transient[:-1]])
        moved = np.flatnonzero(np.isfinite(velocity))
        worst = moved[np.argsort(velocity[moved])[-3:][::-1]]
        report = {
            "conditional": {name: {"tone_move_db_per_10ms": distribution(velocity[mask]),
                                   "k_energy_change_db": distribution(broadband[mask])}
                            for name, mask in (("transient", transient & valid), ("sustained_tonal", sustained & valid),
                                               ("other_active", valid & ~transient & ~sustained))},
            "activity_vs_tone_movement": relation(events[valid], velocity[valid]),
            "largest_tone_moves_s": [finite(t+offset) for t in time[worst]],
        }
        if "dynamics" in domains:
            ly, lx = lufs(y, meter), source["dynamics"]["integrated_lufs"]
            active_indices = np.flatnonzero(valid)
            extremes = active_indices[np.argsort(np.abs(broadband[valid]))[-3:][::-1]]
            report["dynamics"] = {"integrated_change_lu": finite(ly-lx) if lx is not None and ly is not None else None,
                                  "k_energy_change_db": distribution(broadband[valid]),
                                  "peak_change_db": finite(db(np.max(y*y))-db(np.max(x*x))),
                                  "largest_local_changes": [{"s": finite(time[i]+offset), "db": finite(broadband[i])}
                                                            for i in extremes]}
        if "spectral" in domains:
            p = np.sum(np.abs(base)**2, axis=(0, 2), dtype=np.float64)
            q = np.sum(np.abs(processed)**2, axis=(0, 2), dtype=np.float64)
            cross = np.sum(np.conj(base)*processed, axis=(0, 2))
            supported = p > max(FLOOR, np.max(p)*1e-6)
            predicted = np.zeros_like(p)
            predicted[supported] = np.minimum(q[supported], np.abs(cross[supported])**2/p[supported])
            report["spectral"] = {
                "band_change_db": {name: distribution(ratios[:, i]) for i, name in enumerate(bands)},
                "static_fit_coherent_gain_db": {name: finite(db(predicted[m & supported].sum())-db(p[m & supported].sum()))
                                                for name, m in band_masks(f).items() if (m & supported).any()},
                "static_fit_unexplained_fraction": finite(1-predicted.sum()/q.sum()) if q.sum() > FLOOR else None,
                "output_fraction_in_weak_input_bins": finite(q[~supported].sum()/q.sum()) if q.sum() > FLOOR and p.sum() > FLOOR else None,
                "onset_tone_move_db_per_10ms": {},
            }
            for delay in (-18, 0, 18, 36):
                index = onset+round(delay/1000/(time[1]-time[0])) if len(time) > 1 else onset
                index = index[(index >= 0) & (index < len(time))]
                report["spectral"]["onset_tone_move_db_per_10ms"][str(delay)] = distribution(velocity[index])
        if "spatial" in domains and x.shape[1] == 2:
            report["spatial"] = {"overall": spatial(y[:, 0], y[:, 1]),
                                 "bands": {n: spatial(processed[:, m, 0], processed[:, m, 1]) for n, m in band_masks(f).items()}}
        if detailed:
            traces[label] = (time+offset, events, broadband, velocity, ratios, bands)
        comparisons[label] = report
    return source, comparisons, traces


def save_detail(directory, stem, traces):
    """Keep frame-level CSV and a small diagnostic SVG on disk."""
    for label, (time, activity_score, gain, movement, ratios, names) in traces.items():
        prefix = directory / f"{stem}-{label}"
        np.savetxt(str(prefix)+".csv", np.column_stack((time, activity_score, gain, movement, ratios)),
                   delimiter=",", header="seconds,source_activity,k_energy_change_db,tone_move_db_per_10ms,"+
                   ",".join(names), comments="", fmt="%.6g")
        take = np.linspace(0, len(time)-1, min(len(time), 900)).astype(int)
        series = [(gain, "K-energy change (dB)", "#245ca6"), (movement, "Relative tone movement (dB / 10 ms)", "#b1531c")]
        svg = ['<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 900 390"><rect width="900" height="390" fill="white"/>']
        for i, (values, title, colour) in enumerate(series):
            top = 25+i*170
            limit = max(1, np.max(np.abs(values[np.isfinite(values)]), initial=0))
            points = " ".join(f"{55+790*j/max(1,len(take)-1):.1f},{top+84-60*np.nan_to_num(values[n])/limit:.1f}"
                              for j, n in enumerate(take))
            svg.append(f'<text x="55" y="{top}" font-size="15">{html.escape(title)} · ±{limit:.1f}</text>'
                       f'<path d="M55 {top+84}H845" stroke="#bbb"/><polyline points="{points}" fill="none" stroke="{colour}"/>')
        svg.append(f'<text x="55" y="365" font-size="13">{time[0]:.2f} to {time[-1]:.2f} s</text></svg>')
        (directory / (prefix.name+".svg")).write_text("".join(svg), encoding="utf-8")
