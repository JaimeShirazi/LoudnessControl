"""Measure frequency-specific insertion from the production WAV renderer."""

import argparse
import json
from pathlib import Path
import subprocess
import tempfile

import numpy as np
import soundfile as sf
from scipy import signal

ROOT = Path(__file__).resolve().parents[1]


def amplitude(x, frequency, rate):
    window = np.hanning(len(x))
    carrier = np.exp(-2j*np.pi*frequency*np.arange(len(x))/rate)
    return abs(np.dot(window*x, carrier))*2/window.sum()


def db(value):
    return round(20*np.log10(max(1e-9, value)), 2)


def render(cli, folder, x, rate, si, enabled, block=512):
    source, output = folder/'input.wav', folder/'output.wav'
    sf.write(source, x, rate, subtype='FLOAT')
    subprocess.run([str(cli), '--input', str(source), '--output', str(output),
                    '--speed', '100', '--spectral-independence', str(si),
                    '--bandwidth-extension', str(int(enabled)), '--block-size', str(block),
                    '--pregain', '0', '--upward', '0', '--downward', '0',
                    '--silence-enabled', 'false', '--limiter-enabled', 'false'], check=True)
    y, sr = sf.read(output, dtype='float64')
    if sr != rate or x.shape != y.shape or not np.isfinite(y).all():
        raise ValueError('Unexpected output format or non-finite audio')
    return y


def measure(cli, si, folder):
    rate = 48000
    t = np.arange(rate*2)/rate
    cases = [
        ('missing_100', [200, 300, 400], [100]),
        ('odd_partials_80', [240, 400], [80]),
        ('unrelated', [232, 319], [87]),
        ('near_fifth', [200, 313], [113, 87]),
        ('single_donor', [220], [110]),
        ('treble', [1900], [3800, 5700]),
        ('separate_donors', [1600, 4200], [3200, 8400, 5800, 2600]),
        ('alias', [17000], [14000, 3000]),
    ]
    rows = {}
    for name, donors, bins in cases:
        x = sum(0.2*np.sin(2*np.pi*f*t) for f in donors)
        delta = render(cli, folder, x, rate, si, True)-render(cli, folder, x, rate, si, False)
        rows[name] = {str(f): db(amplitude(delta[rate:], f, rate)/0.2) for f in bins}
    if si == 0:
        f = 92 + 9*np.sin(2*np.pi*3*t)
        phase = 2*np.pi*np.cumsum(f)/rate
        x = 0.22*(np.sin(2*phase)+np.sin(3*phase))
        x[t >= 1.5] = 0
        y = render(cli, folder, x, rate, si, True)
        delta = y-x
        low = signal.sosfiltfilt(signal.butter(6, 145, fs=rate, output='sos'), delta)
        a = slice(rate//2, rate*5//4)
        projection = 2*abs(np.mean(low[a]*np.exp(-1j*phase[a])))
        rows['vibrato'] = {'tracked_dbc': db(projection/0.22),
                           'tail_peak_dbfs_50ms': db(np.max(abs(delta[t > 1.55])))}
        # Identical and one-sided channels exercise shared decisions and local synthesis.
        for name, right in [('dual_mono', x), ('hard_left', x*0)]:
            stereo = np.column_stack([x, right])
            y = render(cli, folder, stereo, rate, si, True)
            rows[name] = {'channel_error_peak': float(np.max(abs(y[:, 1]-(y[:, 0] if name == 'dual_mono' else 0))))}
        z = render(cli, folder, x, rate, si, True, block=97)
        rows['block_size_peak_error'] = float(np.max(abs((z-x)-delta)))
        bright = 0.2*np.sin(2*np.pi*1900*t)
        side = np.column_stack([bright, -bright])
        y = render(cli, folder, side, rate, si, True)
        rows['side_only'] = {'mono_peak_after_startup': float(np.max(abs(y[rate:].mean(axis=1)))),
                             'retained_third_dbc': db(amplitude((y-side)[rate:, 0], 5700, rate)/0.2)}
        for gain in (0.1, 3.5):
            y = render(cli, folder, gain*x, rate, si, True)
            rows['level_'+str(gain)] = {'tracked_dbc': db(2*abs(np.mean((y-gain*x)[a]*np.exp(-1j*phase[a])))/(gain*0.22)),
                                        'input_peak': round(float(np.max(abs(gain*x))), 4)}
        # Remove the fundamental from a clipped, decaying pitched kick. Compare
        # the recovered line against the known kick phase during the body.
        u = t % 0.48
        kick_phase = 2*np.pi*72*u
        clipped = np.clip(2.5*np.sin(kick_phase), -1, 1)
        # The clipped sine's first Fourier coefficient, on a complete period.
        cycle = 2*np.pi*np.arange(4096)/4096
        first = 2*np.mean(np.clip(2.5*np.sin(cycle), -1, 1)*np.sin(cycle))
        kick = 0.8*(clipped-first*np.sin(kick_phase))*np.exp(-u/0.095)
        kick *= np.minimum(u/0.003, 1)
        bed = 0.13*(np.sin(2*np.pi*210*t)+np.sin(2*np.pi*315*t))
        for name, source in [('clipped_kick', kick), ('kick_and_bass', kick+bed)]:
            residual = render(cli, folder, source, rate, si, True)-source
            body = (u > 0.025) & (u < 0.15) & (t > 0.4)
            rows[name] = {'kick_72_dbfs': db(2*abs(np.mean(residual[body]*np.exp(-1j*kick_phase[body])))),
                          'bass_105_dbfs': db(amplitude(residual[rate:], 105, rate))}
        # Identical RMS and low-pass for a harmonic donor and noise. Measure
        # actual energy created above the cutoff rather than movement in the donor.
        rng = np.random.default_rng(481)
        lp = signal.butter(10, 2200, fs=rate, output='sos')
        hp = signal.butter(8, 3600, fs=rate, btype='highpass', output='sos')
        for name, donor in [('tonal', sum(np.sin(2*np.pi*k*185*t) for k in range(5, 13))),
                            ('noise', rng.standard_normal(len(t)))]:
            source = signal.sosfiltfilt(lp, donor)
            source *= 0.15/np.sqrt(np.mean(source**2))
            y = render(cli, folder, source, rate, si, True)
            added = signal.sosfilt(hp, y-source)[rate:]
            rows['lowpass_'+name] = {'upper_insertion_db_relative_to_source': db(np.sqrt(np.mean(added**2))/0.15)}
        for sr in (16000, 44100, 96000):
            # Keep a valid donor active while also injecting a remote tone. Test
            # the fold of its second harmonic at a known, empty frequency.
            clock = np.arange(sr*2)/sr
            high = round(sr*0.397)
            low = min(1900, round(sr*0.08))
            source = 0.2*(np.sin(2*np.pi*low*clock)+np.sin(2*np.pi*high*clock))
            residual = render(cli, folder, source, sr, si, True)-source
            rows['rate_'+str(sr)] = {'fold_dbc': db(amplitude(residual[sr:], sr-2*high, sr)/0.2),
                                     'second_dbc': db(amplitude(residual[sr:], 2*low, sr)/0.2)}
        full = 1.65*np.sin(2*np.pi*240*t)
        bypass = render(cli, folder, full, rate, si, False)
        rows['float_bypass_peak_error'] = float(np.max(abs(full.astype('float32')-bypass)))
    return rows


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cli', type=Path, default=ROOT/'build/cmake/windows/DSPTests/Release/LoudnessControlCLI.exe')
    parser.add_argument('--si', type=int, choices=(0, 50, 100), default=0)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        print(json.dumps(measure(args.cli.resolve(), args.si, Path(directory)), indent=2))
