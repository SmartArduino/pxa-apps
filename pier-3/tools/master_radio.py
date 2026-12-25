"""Fit selected ACE-Step and Stable Audio performances to the radio and S16 pool."""
from pathlib import Path
import argparse
import numpy as np
import soundfile as sf
from scipy.signal import butter, sosfilt, resample_poly
from scipy.ndimage import maximum_filter1d, gaussian_filter1d
from bake_performances import RATE, encode, ROOT

# Asset, selected recording, start in seconds, soft tail in ms.
# The body of a splash and its small trailing bubbles are separate layers.
EFFECTS = [
    ('door','door_00001',.320,65), ('horn','horn_00001',.057,32),
    ('brake','brake_00001',.272,72), ('glass','newglass01_00001',.084,135),
    ('crash','newcrash11_00001',.393,98), ('splash','water3_00001',.490,125),
    ('stroke','water0_00001',4.735,89), ('step','newstep01_00001',2.376,34),
    ('heel','newstep01_00001',.868,37),
]


def source(directory, name):
    x, sr = sf.read(directory/(name+'.flac'))
    if x.ndim == 2:
        x = x.mean(axis=1)
    x = resample_poly(x,RATE,sr)
    return sosfilt(butter(2,47,fs=RATE,btype='highpass',output='sos'),x)


def loop(x, bpm, bars, start):
    # Place the join between drum hits. Crossfade the lead-in to the
    # first downbeat against the matching beat in the next phrase.
    n = int(round(RATE*60*4*bars/bpm))
    a = round(start*RATE)
    pre = round(RATE*.28)
    y = x[a:a+n].copy()
    assert len(y)==n and a>pre
    theta = np.linspace(0,np.pi/2,pre)
    y[-pre:] = y[-pre:]*np.cos(theta)+x[a-pre:a]*np.sin(theta)
    return y


def limit(x, rms, peak):
    x = (x-x.mean()) * (rms/np.std(x))
    env = maximum_filter1d(abs(x),801,mode='wrap')
    return x*gaussian_filter1d(np.minimum(1,peak/(env+1e-6)),90,mode='wrap')


def main(directory, out):
    out.mkdir(parents=True, exist_ok=True)
    for asset, name, start, ms in EFFECTS:
        size = (ROOT/'assets/audio'/(asset+'.s16')).stat().st_size//2
        i = round(start*RATE)
        x = source(directory,name)[i:i+size]
        assert len(x) == size
        if asset in ('splash','stroke'):
            bubbles = source(directory,'water5_00001')[44000:44000+size]
            x = x/np.std(x)+bubbles/np.std(bubbles)*.39
        if asset == 'crash':
            fragments = source(directory,'newglass01_00001')[:size]
            x = x/np.std(x)+fragments/np.std(fragments)*.28
        x = limit(x,.110 if asset in ('step','heel','horn') else .145,.83)
        x[:64] *= np.linspace(0,1,64)
        x[-ms*16:] *= np.linspace(1,0,ms*16)
        (x*32767).astype('<i2').tofile(out/(asset+'.s16'))
    for name, bpm, bars, start in [('fm0',82,12,3.42),('fm1',114.6,16,1.78)]:
        x = source(directory,name+'_00002')
        y = loop(x,bpm,bars,start)
        y = limit(y,.137,.78)
        encode(y,out/(name+'.ogg'),3)
        print(name,len(y)/RATE,20*np.log10(np.std(y)))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory',type=Path)
    parser.add_argument('--output',type=Path,default=ROOT/'assets/audio')
    args = parser.parse_args()
    main(args.directory,args.output)
