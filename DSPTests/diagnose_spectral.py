"""Render isolated spectral paths and report source-clock component measurements."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess

import numpy as np
import soundfile as sf
from scipy import signal

ROOT = Path(__file__).resolve().parent
CLI = ROOT.parent / 'build/cmake/windows/DSPTests/Release/LoudnessControlCLI.exe'
MODES = {'neutral': (0, False, None), 'source': (0, True, None), 'target': (0, True, 100),
         'eq': (100, False, None), 'combined': (100, True, None)}
BANDS = [(70, 220), (220, 650), (650, 1600), (1600, 3200), (3200, 6000), (6000, 14500)]


def render(cli, source, out, mode, tap='output', speed=100):
    si, enabled, target = MODES[mode]
    args = [str(cli), '--input', str(source), '--output', str(out), '--spectral-independence', str(si),
            '--bandwidth-extension', str(int(enabled)), '--speed', str(speed), '--upward', '0', '--downward', '0',
            '--silence-enabled', 'false', '--silence-compress', '0', '--limiter-enabled', 'false', '--pregain', '0',
            '--sidechain', 'false', '--stereo-independence', '0', '--spectral-tap', tap]
    if target is not None:
        args += ['--bwe-target-influence', str(target)]
    subprocess.run(args, check=True)
    return sf.read(out, always_2d=True)[0]


def power(x):
    return 10*np.log10(max(1e-20, np.mean(x*x)))


def band_levels(x, rate, intervals):
    result = [[] for _ in intervals]
    for lo, hi in BANDS:
        filtered = signal.sosfilt(signal.butter(4, [lo, min(hi, .48*rate)], fs=rate,
                                               output='sos', btype='bandpass'), x, axis=0)
        for row, (a, b) in zip(result, intervals):
            row.append(round(power(filtered[round(a*rate):round(b*rate)]), 2))
    return result


def investigate(cli, dest):
    dest.mkdir(parents=True, exist_ok=False)
    data = {'cli_sha256': hashlib.sha256(cli.read_bytes()).hexdigest(), 'band_edges': BANDS, 'recordings': {}}
    for name in ('piano', 'copyright_music_1', 'music_7'):
        source = ROOT/'Raw'/(name+'.wav')
        raw, r = sf.read(source, always_2d=True)
        length = len(raw)/r
        intervals = ([(0, length)] if name == 'piano' else
                     [(0,.05),(.05,.15),(.15,.35),(.35,.75),(.75,1.5),(1.5,2.5),(2.5,3.5),(3.5,4.5)]
                     if name.startswith('copyright') else [(t,t+.25) for t in np.arange(4,6,.25)])
        metrics = {'intervals_s': intervals, 'raw_dbfs': band_levels(raw,r,intervals)}
        paths = {}
        for mode in MODES:
            audio = render(cli, source, dest/mode/source.name, mode)
            metrics[mode+'_dbfs'] = band_levels(audio,r,intervals)
            metrics[mode+'_delta_dbfs'] = band_levels(audio-raw,r,intervals)
            paths[mode] = audio
        taps = {}
        tap_names = ['bass','treble','post-eq','match','air-send','eq-4k-db']
        if name == 'music_7':
            tap_names.extend(['eq-11k-db','evidence-11k'])
        for tap in tap_names:
            y = render(cli, source, dest/'components'/name/(tap+'.wav'), 'combined', tap)
            taps[tap] = y
            if tap in ('match','air-send','eq-4k-db','eq-11k-db','evidence-11k'):
                metrics[tap] = [round(float(np.mean(y[round(a*r):round(b*r)])),4) for a,b in intervals]
            else:
                metrics[tap+'_dbfs'] = band_levels(y,r,intervals)
        metrics['decomposition_max_error'] = float(np.max(abs(paths['combined']-taps['match']*
                                                        (taps['post-eq']+taps['bass']+taps['treble']))))
        data['recordings'][name] = metrics
    # Identical half-second passages from cold start, after repetition, and after silence.
    source,r = sf.read(ROOT/'Raw/copyright_music_1.wav',always_2d=True)
    n = r//2
    loop = np.concatenate([np.tile(source[:n],(10,1)), np.zeros((r,source.shape[1])),
                           np.tile(source[:n],(4,1))])
    probe = dest/'repeat.wav'
    sf.write(probe,loop,r,subtype='FLOAT')
    data['repetition'] = {}
    for speed in (25,100):
        req = render(cli,probe,dest/f'repeat-eq-{speed}.wav','eq','eq-4k-db',speed)
        last = req[9*n:10*n]
        data['repetition'][str(speed)] = [round(float(np.sqrt(np.mean((req[i*n:(i+1)*n]-last)**2))),3)
                                          for i in (*range(10),12,13,14,15)]
    (dest/'measurements.json').write_text(json.dumps(data,indent=2),encoding='utf-8')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('destination',type=Path)
    parser.add_argument('--cli',type=Path,default=CLI)
    opts = parser.parse_args()
    investigate(opts.cli.resolve(),opts.destination.resolve())
