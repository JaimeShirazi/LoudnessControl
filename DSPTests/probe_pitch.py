"""Small known-pitch checks for the production harmonic tracker via the CLI."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import time

import numpy as np
import soundfile as sf

ROOT = Path(__file__).resolve().parent
CLI = ROOT.parent / 'build/cmake/windows/DSPTests/Release/LoudnessControlCLI.exe'
NEUTRAL = ['--bandwidth-extension', 'false', '--spectral-independence', '0',
           '--upward', '0', '--downward', '0', '--silence-enabled', 'false', '--limiter-enabled', 'false']


def render(cli, source, output, extra=()):
    subprocess.run([str(cli), '--input', str(source), '--output', str(output), *NEUTRAL, *extra],
                   check=True)


def probe(cli, folder):
    rate = 48000
    t = np.arange(2*rate)/rate
    sine = lambda hz: np.sin(2*np.pi*hz*t)
    harmonic = lambda hz: sum(sine(h*hz)/h for h in range(1,5))
    known = np.where(t < 1, 97., 148.)
    glide = 135 + 26*t + 4*np.sin(2*np.pi*5*t)
    phase = 2*np.pi*np.cumsum(glide)/rate
    kick_time = (t+0.17)%0.46
    kick = 0.65*np.sin(2*np.pi*(48*kick_time+95*(1-np.exp(-42*kick_time))/42))*np.exp(-kick_time*55)
    items = {
        'sine_high': (0.2*sine(553), [553]),
        'missing': (0.1*(sine(200)+sine(300)+sine(400)), [100]),
        'octave': (0.1*(sine(200)+sine(400)+sine(600)), [200]),
        'unrelated': (0.1*(sine(232)+sine(319)), [232, 319]),
        'quiet_lower': (0.034*harmonic(106)+0.25*harmonic(351), [106,351]),
        'nearby_low': (0.1*(harmonic(80)+harmonic(93)), [80,93]),
        'changing': (0.14*np.where(t<1,harmonic(97),harmonic(148))+0.18*harmonic(311), [known,311]),
        'glide': (0.2*(np.sin(phase)+0.4*np.sin(2*phase)+0.2*np.sin(3*phase)), [glide]),
        'kick': (0.15*harmonic(103)+kick, [103]),
        'silence': (np.zeros_like(t), []),
        'noise': (0.06*np.random.default_rng(8).normal(size=len(t)), []),
        'opposite': (0.14*np.column_stack([harmonic(136),-harmonic(136)]), [136]),
        'split': (np.column_stack([0.07*harmonic(111),0.22*harmonic(291)]), [111,291]),
        'release': (0.2*np.where(t<1.2,harmonic(126),0), [126]),
    }
    summary = {}
    for name,(x, expected) in items.items():
        source,out, trace = (folder/s for s in ('source.wav','pilot.wav','trace.ndjson'))
        sf.write(source,x,rate,subtype='FLOAT')
        render(cli,source,out,['--spectral-tap','pitch-pilot','--pitch-trace',str(trace)])
        rows = [json.loads(line) for line in trace.read_text().splitlines()]
        confirmed = [r for r in rows if r['tracks'] and r['tracks'][0]['state'] != 'release']
        steady = [r for r in rows if r['sample'] >= rate//4 and (name != 'release' or r['sample'] < 1.15*rate)]
        def hit(row, pitch, rank):
            when = max(0, min(len(t)-1,round(row['phase_sample'])))
            hz = pitch[when] if isinstance(pitch,np.ndarray) else pitch
            return len(row['tracks']) > rank and abs(row['tracks'][rank]['hz']/hz-1) < 0.04
        selected = [r['tracks'][0]['hz'] for r in steady if r['tracks']]
        result = {'active':round(len(selected)/len(steady),3),
                  'lowest_median_hz':round(float(np.median(selected)),2) if selected else None,
                  'first_ms':round(1000*confirmed[0]['sample']/rate,1) if confirmed else None,
                  'lowest_ids':len({r['tracks'][0]['id'] for r in confirmed}),
                  'ordered_match': [round(sum(hit(r,p,i) for r in steady)/len(steady),3)
                                    for i,p in enumerate(expected)]}
        if name == 'release':
            last = max((r['sample'] for r in rows if r['tracks']),default=0)
            result['last_track_after_stop_ms'] = round(1000*(last/rate-1.2),1)
        summary[name] = result
    return summary


def timing(cli, folder):
    output = folder/'timed.wav'
    source = ROOT/'Raw/music_13.wav'
    seconds = sf.info(source).duration
    elapsed = [[],[]]
    for i in range(6):
        variant = i%2
        start = time.perf_counter()
        render(cli,source,output,['--spectral-tap','pitch-pilot'] if variant else [])
        elapsed[variant].append(time.perf_counter()-start)
    return {'neutral_x_realtime':round(seconds/np.median(elapsed[0]),1),
            'pitch_pilot_x_realtime':round(seconds/np.median(elapsed[1]),1)}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cli',type=Path,default=CLI)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as temp:
        path = Path(temp)
        print(json.dumps({'probes':probe(args.cli.resolve(),path),
                          'desktop':timing(args.cli.resolve(),path)},indent=2))
