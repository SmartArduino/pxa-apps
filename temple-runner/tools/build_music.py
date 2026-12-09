#!/usr/bin/env python3
"""Master the remote ComfyUI audio exports for the 16 kHz game mixer."""
import argparse
from pathlib import Path
import subprocess
import numpy as np
from scipy.signal import butter, sosfilt

ROOT = Path(__file__).resolve().parents[1]
RATE = 16000
DURATIONS = dict(jump=.23, slide=.22, land=.14, turn=.12, hit=.25, confirm=.12,
                 reward=.35, monster=.41, magnet=.32, shield=.37, seal=.25, rush=.43)
COIN_SEMITONES = (0, 3, 5, 7, 10, 12)


def decode(path):
    raw = subprocess.check_output(['ffmpeg', '-v', 'error', '-i', str(path), '-ac', '1',
                                   '-ar', str(RATE), '-f', 'f32le', '-'])
    return np.frombuffer(raw, '<f4').astype(float)


def one_shot(path, duration, cutoff):
    samples = sosfilt(butter(3, [85, cutoff], fs=RATE, btype='band', output='sos'), decode(path))
    block = 80
    energy = np.mean(samples[:len(samples)//block*block].reshape(-1, block)**2, axis=1)
    if energy.max() < 1e-9:
        raise ValueError(f'Silent export: {path}')
    # Find a strong event, then work back to the onset of that event.
    count = round(duration*RATE)
    peak_block = int(energy.argmax())
    first = max(0, peak_block-count//block+3)
    attack = np.flatnonzero(energy[first:peak_block+1] > energy.max()*.026)[0]+first
    start = max(0, attack-1)*block
    clip = samples[start:start+count].copy()
    clip -= clip.mean()
    clip *= np.minimum(1., np.arange(len(clip))/32)
    clip *= np.minimum(1., np.arange(len(clip))[::-1]/min(550, count//4))
    return clip * (.54/np.max(np.abs(clip)))


def write_pcm(name, x):
    (ROOT/'assets/sfx'/f'{name}.pcm').write_bytes(np.rint(128+127*x).astype('uint8').tobytes())


def write_wav(path, x):
    import wave
    with wave.open(str(path), 'wb') as out:
        out.setparams((1, 2, RATE, 0, 'NONE', ''))
        out.writeframes(np.rint(32767*x).astype('<i2').tobytes())


def import_effects(source):
    def take(name):
        paths = list(source.glob(name+'_*.flac'))
        if len(paths) != 1:
            raise ValueError(f'Expected one FLAC for {name}, found {len(paths)}')
        return paths[0]
    for name, duration in DURATIONS.items():
        write_pcm(name, one_shot(take(name), duration, 5500))
    build_coins(take('coin'))


def build_coins(source):
    # Blend the initial contact of the original remote metal recording with
    # three damped resonances. Only the shortest overtone follows the strike.
    tap = one_shot(source, .075, 6000)
    onset = int(np.flatnonzero(abs(tap) > .12*np.max(abs(tap)))[0])
    strike = tap[max(0,onset-8):][:round(.014*RATE)]
    for i, semitones in enumerate(COIN_SEMITONES):
        freq = 783.99 * 2**(semitones/12)
        t = np.arange(round((.094-.003*i)*RATE))/RATE
        phase = 2*np.pi*freq*t
        attack = 1-np.exp(-t/.0012)
        note = attack*(np.sin(phase)*np.exp(-t/.020)
                       + .43*np.sin(2.46*phase)*np.exp(-t/.009)
                       + .18*np.sin(3.9*phase)*np.exp(-t/.004))
        note[:len(strike)] += .29*strike*np.exp(-t[:len(strike)]/.003)
        note *= np.minimum(1,(len(t)-1-np.arange(len(t)))/80)
        note *= .56/max(abs(note))
        note[0] = note[-1] = 0
        write_pcm('coin' if i==0 else f'coin{i+1}', note)


def import_music(source, output):
    # The selected 120 BPM take has a stable middle section. Join the same
    # beat 24 bars apart while preserving the tail that leads into the repeat.
    x = sosfilt(butter(2, [65, 6500], fs=RATE, btype='band', output='sos'), decode(source))
    start, length, overlap = 16*RATE, 48*RATE, RATE//7
    if len(x) < start+length+overlap:
        raise ValueError('Score export is too short for the 24-bar loop')
    loop = x[start:start+length].copy()
    fade = np.sin(np.linspace(0,np.pi/2,overlap))**2
    loop[:overlap] = x[start+length:start+length+overlap]*(1-fade)+loop[:overlap]*fade
    loop = np.tanh(loop/np.sqrt(np.mean(loop**2))*.40)*.34
    # Center the encoded seam at a slow zero crossing, preserving the beat.
    idx = np.argmin(abs(loop[:800])+abs(np.diff(loop[:801])))
    loop = np.roll(loop,-idx)
    master = output/'score-master.wav'
    write_wav(master,loop)
    subprocess.run(['ffmpeg','-v','error','-y','-i',str(master),'-c:a','libvorbis','-q:a','3',
                    '-map_metadata','-1',str(ROOT/'assets/temple.ogg')],check=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output',type=Path)
    parser.add_argument('--music-from',type=Path)
    parser.add_argument('--effects-from',type=Path)
    args = parser.parse_args()
    if not (args.music_from or args.effects_from):
        parser.error('Specify --music-from or --effects-from')
    args.output.mkdir(parents=True,exist_ok=True)
    if args.effects_from:
        import_effects(args.effects_from)
    if args.music_from:
        import_music(args.music_from,args.output)
