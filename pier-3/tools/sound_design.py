"""Deterministic 48 kHz modal synthesis. Pack mono S16 for the PXA audio host."""
from pathlib import Path
import argparse
import subprocess
import numpy as np
from scipy import signal
from scipy.io import wavfile

parser = argparse.ArgumentParser()
parser.add_argument('--masters', type=Path)
masters = parser.parse_args().masters
root = Path(__file__).resolve().parents[1]/'assets/audio'
root.mkdir(parents=True, exist_ok=True)
if masters:
    masters.mkdir(parents=True, exist_ok=True)
sr = 48000
rng = np.random.default_rng(1998)
pi = np.pi
preview = []

def clock(seconds):
    return np.arange(round(sr*seconds))/sr

def noise(t, lo, hi):
    data = rng.normal(size=t.shape)
    filt = signal.butter(2, (lo,hi), btype='bandpass', fs=sr, output='sos')
    y = signal.sosfilt(filt,data)
    return y/(np.std(y)+1e-8)

def wave(t, freq):
    return np.sin(2*pi*t*freq)

def modes(t, frequencies, decay):
    return sum(wave(t,f)*np.exp(-t*(i*.26+1)/decay)/(1+.25*i)
               for i,f in enumerate(frequencies))

def add(data,delay,event,gain=1):
    start=round(delay*sr)
    n=min(len(data)-start,len(event))
    if n>0:
        data[start:start+n] += gain*event[:n]

# The Host keeps all active samples in a single 512 KiB resident pool.
# Retain the unabridged 48 kHz masters. Trim only the release tails in-game.
lengths = dict(idle=.47, drive=.48, rev=.46, step=.16, heel=.16, land=.27, door=.43,
    swing=.23, punch=.24, crash=.70, crate=.55, splash=.66, stroke=.38, brake=.50,
    fare=.42, key=.11, blast=1.19, glass=.66, fire=.75, siren=.92, rung=.25,
    jump=.22, ratchet=.58, horn=.47, pickup=.44, record=.52, fail=.43, quay=1.35, avenue=1.14, gravel=.15, chime=.51, fizz=.19)
assert sum(lengths.values())*32000 < 512*1024

def save(name,source,loop=False):
    x=source.copy()
    if not loop:
        # Early reflections from pavement, shopfronts, then diffuse decay.
        for delay, gain in ((.007,.13),(.019,.09),(.032,-.072),(.059,.042),(.076,-.03)):
            add(x,delay,source,gain)
        x=signal.sosfilt(signal.butter(2,46,btype='highpass',fs=sr,output='sos'),x)
        x[:48]*=np.linspace(0,1,48)
        x[-960:]*=np.linspace(1,0,960)
    x-=x.mean()
    x=np.tanh(x/max(1e-6,np.std(x))*0.18)
    x*=.81/np.max(np.abs(x))
    if masters:
        wavfile.write(masters/(name+'.wav'),sr,(x*32767).astype('<i2'))
    mono=signal.resample_poly(x,1,3,padtype='wrap' if loop else 'constant')
    n=round(lengths[name]*16000)
    if loop:
        # Join equivalent engine phases and overlap the non-periodic layers.
        if name in ("idle","drive","rev"):
            hz=dict(idle=15,drive=36,rev=64)[name]
            n=round(round(n*hz/16000)*16000/hz)
        width=min(1800,n//4,len(mono)-n)
        mix=np.linspace(0,1,width)
        mono[:width]=mono[n:n+width]*(1-mix)+mono[:width]*mix
        mono=mono[:n]
    else:
        mono=mono[:n]
        mono[-min(960,n//3):]*=np.linspace(1,0,min(960,n//3))
    assert np.isfinite(mono).all() and abs(mono).max()<1
    (root/(name+'.s16')).write_bytes(np.rint(mono*32767).astype('<i2').tobytes())
    preview.extend((mono,np.zeros(3200)))

# The shaft frequency, firing order, muffler and tire noise each have an
# independent level. Complete revolutions and periodic noise avoid loop clicks.
for name,rpm in [('idle',900),('drive',2160),('rev',3840)]:
    t=clock(1)
    hz=rpm/60
    ph=2*pi*hz*t+.14*wave(t,3)+.06*wave(t,7)
    pulses=sum(np.sin(k*ph+.08*k*k)*(.28 if k%2 else 1)*(
        .38+1.4*np.exp(-((hz*k-132)/53)**2)+.9*np.exp(-((hz*k-308)/76)**2))/(1+.062*k)
        for k in range(1,33))
    air=noise(t,90,1400)+.38*noise(t,1300,5600)
    air[:800]*=np.linspace(0,1,800)
    air[-800:]*=np.linspace(1,0,800)
    save(name,pulses*(1+.078*wave(t,5)) + air*(.45+.009*hz)*(.85+.22*np.cos(2*ph)),True)

for i,name in enumerate(('step','heel','land')):
    t=clock(.32 if i<2 else .46)
    f=(178,146,104)[i]
    foot=modes(t,[f,f*1.45,397,695],.034+.012*i)*.7
    sole=noise(t,240,1360)*np.exp(-t/.024)
    add(foot,.009,sole,.82)
    add(foot,.067+i*.013,noise(t,780,5200)*np.exp(-t/.043),.33)
    for _ in range(14):
        add(foot,rng.uniform(.04,.16),wave(t,rng.uniform(1200,4400))*np.exp(-t/.0017),rng.uniform(.04,.34))
    # Rubber soles have a softer attack than the previous hard heel click.
    # Suppress the high grit transient, especially on the small built-in speaker.
    foot=signal.sosfilt(signal.butter(3,1500 if i==2 else 940,fs=sr,output='sos'),foot)
    foot*=np.minimum(1,t/.013)
    save(name,foot)

t=clock(.59)
door=modes(t,[1540,2320,4822],.012)*.21
add(door,.049,modes(t,[830,1490,2750],.021),.41)
add(door,.134,modes(t,[88,152,216,356,731],.089)+noise(t,90,1400)*np.exp(-t/.04))
add(door,.157,modes(t,[762,1108,1740],.03),.37)
save('door',door)
t=clock(.41)
whoosh=(noise(t,120,800)+.19*noise(t,1900,4700))*np.exp(-((t-.093)/.048)**2)
save('swing',whoosh)
save('punch',modes(t,[111,184,324],.046)+noise(t,160,2900)*np.exp(-t/.026))
for name,wood in [('crash',False),('crate',True)]:
    t=clock(1.05 if not wood else .76)
    x=noise(t,75,1350)*np.exp(-t/.093)+modes(t,[79,143,237,591],.085)
    for i in range(20 if wood else 37):
        f=rng.uniform(295,1290) if wood else rng.uniform(422,2450)
        gap=rng.uniform(0,.56 if wood else .83)**1.45
        decay=rng.uniform(.009,.041 if wood else .104)
        event=modes(t,[f,1.61*f,2.15*f,2.47*f],decay)+noise(t,740,7200)*np.exp(-t/.008)
        add(x,gap,event,rng.uniform(.2,.74)*np.exp(-gap*4.3))
    if not wood:
        add(x,.025,noise(t,270,5800)*np.exp(-t/.121),.83)
        for i in range(38):
            add(x,rng.uniform(.13,.83),wave(t,rng.uniform(1800,6650))*np.exp(-t/.04),rng.uniform(.012,.19))
    save(name,x)
for name,scale in [('splash',1),('stroke',.58)]:
    t=clock(scale)
    x=noise(t,120,1000)*np.exp(-t/(.16*scale))+.42*noise(t,1000,6400)*np.exp(-t/(.225*scale))
    for i in range(110):
        f=rng.uniform(290,2800)
        add(x,rng.uniform(.01,.8)*scale,wave(t,f*(1+5*t))*np.exp(-t/rng.uniform(.004,.026)),rng.uniform(.02,.24))
    save(name,x*(1-np.exp(-t/.02)))
t=clock(.63)
save('brake',(wave(t,1270+43*wave(t,5))+noise(t,650,5400)*.65+wave(t,2930)*.48)*np.sin(pi*t/.63)**2)
t=clock(.52)
x=np.zeros_like(t)
for i,f in enumerate((970,1472,1957)):
    add(x,.094*i,modes(t,[f,1.99*f,2.97*f],.078))
save('fare',x)
t=clock(.17)
key=modes(t,[794,1400,2423],.019)+noise(t,280,3500)*np.exp(-t/.009)
# Multilayer collision and combustion sounds. Keep enough midrange for a
# small handheld transducer, with a longer low-frequency tail for headphones.
t=clock(1.63)
blast=(noise(t,60,580)*1.13+noise(t,640,5400)*.52)*np.exp(-t/.115)
blast+=signal.chirp(t,216,.30,51,method='hyperbolic')*np.exp(-t/.246)
add(blast,.047,noise(t,65,960)*np.exp(-t/.44),.55)
for delay in (.126,.244,.378):
    add(blast,delay,modes(t,[81,129,213,425],.17)+noise(t,130,1400)*np.exp(-t/.054),.42)
for i in range(28):
    add(blast,rng.uniform(.16,1.29),modes(t,[rng.uniform(590,3900),4230],.023),rng.uniform(.035,.18))
save('blast',blast)
t=clock(.83)
glass=noise(t,1200,7100)*np.exp(-t/.028)
for i in range(84):
    f=rng.uniform(1600,5700)
    add(glass,rng.uniform(.005,.78)**1.54,modes(t,[f,f*1.26],rng.uniform(.006,.039)),rng.uniform(.06,.35))
save('glass',glass)
def fade_loop(x):
    n=int(.025*sr)
    x[:n]*=np.linspace(0,1,n)
    x[-n:]*=np.linspace(1,0,n)
    return x
t=clock(1.28)
burn=noise(t,100,720)*(.13+.043*wave(t,4.35))+.055*noise(t,800,5400)
for i in range(64):
    add(burn,rng.uniform(.014,1.23),noise(t,1500,6200)*np.exp(-t/.0034),rng.uniform(.09,.65))
save('fire',fade_loop(burn),True)
t=clock(1.52)
phase=np.cumsum(725-217*np.cos(2*pi*t/.92))*2*pi/sr
save('siren',fade_loop(np.sin(phase)+.29*np.sin(2*phase)+.12*np.sin(3*phase)),True)
t=clock(.38)
save('rung',modes(t,[573,1019,1746,3120],.094)+noise(t,520,4200)*np.exp(-t/.015))
save('jump',noise(t,220,1470)*np.exp(-((t-.09)/.051)**2)+.63*modes(t,[168,427],.036))
t=clock(.78)
tools=np.zeros_like(t)
for j in range(9):
    add(tools,.045*j,modes(t,[914,1754,2730],.011)+noise(t,380,3400)*np.exp(-t/.008))
add(tools,.44,modes(t,[241,518,771,1702],.069))
save('ratchet',tools)
t=clock(.54)
horn=wave(t,398)+wave(t,498)+.36*wave(t,796)+.16*wave(t,996)
save('horn',horn*((t<.175)|((t>.245)&(t<.452)))*np.minimum(1,t*125))
t=clock(.69)
for name,notes in [('pickup',(736,925,1102)),('record',(587,880,1175,1397)),('fail',(587,440,293))]:
    x=np.zeros_like(t)
    for j,f in enumerate(notes):
        add(x,.101*j,modes(t,[f,f*2.007,f*3.05],.116),.73)
    save(name,x)
t=clock(2.9)
port=noise(t,90,335)*(.37+.18*wave(t,1.03))+noise(t,720,3650)*(.12+.06*wave(t,1.39))
horn=(wave(t,141)+.74*wave(t,178)+.4*wave(t,282)+.28*wave(t,358))*np.exp(-((t-.68)/.32)**4)
save('quay',fade_loop(port+horn*.39),True)
t=clock(2.62)
street=.49*noise(t,97,530)+.12*noise(t,1550,4720)
street+=(signal.chirp(t,362,2.62,216)+.73*noise(t,210,1300))*np.exp(-((t-.60)/.36)**2)
save('avenue',fade_loop(street),True)

# Quiet gravel, a mechanical tuning detent, tram bell and bottle cap.
t=clock(.83)
gravel=noise(t,113,620)*np.exp(-t/.039)
for n in range(13):
    add(gravel,rng.uniform(.01,.10),noise(t,430,1680)*np.exp(-t/.009),.12)
save("gravel",gravel*np.minimum(1,t/.017))
dial=noise(t,510,3040)*np.exp(-t/.032)*.31
for dt in (.006,.072):
    add(dial,dt,modes(t,[610,1343,2128],.008),.48)
add(dial,.01,key,.26)
save("key",dial)
chime=modes(t,[892,901,1468,2307],.29)
add(chime,.176,modes(t,[889,899,1469,2307],.281),.75)
save("chime",chime)
cap=signal.chirp(t,520,.06,184)*np.exp(-t/.021)
add(cap,.012,noise(t,1850,4790)*np.exp(-t/.085),.16)
save("fizz",cap)
# The ferry bell plays only when arriving in the district. Stream this
# longer decay to keep the resident effects pool under the host limit.
t=clock(2.05)
pier=modes(t,[392,789,1193,1982],.53)
add(pier,.405,modes(t,[587,1177,1763,2376],.6),.79)
pier*=np.clip(t*270,0,1)*np.clip((2.05-t)*5,0,1)
pier=signal.resample_poly(pier*.61,1,3)
subprocess.run(['ffmpeg','-loglevel','error','-y','-f','s16le','-ar','16000','-ac','1',
                '-i','pipe:0','-c:a','libvorbis','-q:a','3','-fflags','+bitexact',str(root/'pier.ogg')],
               input=(np.tanh(pier)*32767).astype('<i2').tobytes(),check=True)
assert sum(f.stat().st_size for f in root.glob('*.s16')) < 512*1024
if masters:
    wavfile.write(masters/'soundcheck.wav',16000,(np.concatenate(preview)*32767).astype('<i2'))
