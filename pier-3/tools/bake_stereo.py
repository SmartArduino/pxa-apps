"""Compose five original West District cassette sides. No external samples.
The mix wraps drum tails, ambience and delay taps around a 16-bar loop.
"""
from pathlib import Path
import subprocess
import numpy as np
from scipy import signal

ROOT = Path(__file__).resolve().parents[1]/'assets/audio'
SR = 32000
TAU = 2*np.pi
# Each chart is a bass root and an upper voicing on a four-beat bar.
# Fmaj9, Em7, Dm9, G13 and their inversions in a few related keys.
chords = {
 'F': (41,57,60,64,67), 'E':(40,55,59,62,67), 'A':(33,55,60,64,71),
 'D':(38,53,60,64,69), 'G':(31,53,59,64,69), 'C':(36,55,59,64,67),
 'B':(35,57,62,65,69), 'V':(40,56,59,62,65), 'R':(45,55,61,64,70),
 'H':(34,53,57,60,65), 'J':(43,55,58,62,69), 'K':(36,52,58,62,67)
}
# A cassette ballad, night-drive synth pop, harbour funk, a slow lounge tune
# and a four-on-the-floor club mix. Each hook has an answering second phrase.
songs = [
 (82, 0,'FEADFEGCCEGADFGB',[
 [76,74,72,69,67,69],[71,72,74,71],[72,76,79,76,74],[69,65,64,67],
 [69,72,79,81,79],[76,74,71,67],[69,71,74,76,74],[72,67,64,62]]),
 (114, 2,'AAFVAAEGFAEGDFVV',[
 [69,72,76,79,81,79],[76,72,69,72,67],[65,69,72,76,77,76],[74,71,68,64],
 [69,72,76,81,84,81],[79,76,72,71,69],[67,71,74,76,79,76],[74,69,71,67]]),
 (103,-2,'DJCKDJVAHFGCDGCF',[
 [74,77,76,72,69,65],[67,70,74,77,79],[76,74,72,67],[70,69,64,67,70],
 [74,72,69,65,64],[67,70,74,79,77],[76,74,71,68],[69,72,76,72,67]]),
 (73, 3,'CFEADFGERDFGEAVV',[
 [67,71,72,76],[77,76,72,69,67],[67,71,74,76],[72,71,69,64],
 [65,69,72,74,76],[77,79,81,76],[74,76,71,67,64],[62,64,65,59]]),
 (123,-1,'DFACDFAGDEFAFGVA',[
 [62,69,72,74,77,76],[72,77,81,84,81,77],[76,72,69,67,64,67],[67,71,72,76,74],
 [74,69,74,77,81,79],[77,72,69,65,67],[69,72,76,79,81],[79,76,74,71,67]])]

def make(index, song):
    bpm,shift,chart,melodies = song
    beat=60/bpm
    total=round(len(chart)*4*beat*SR/2)*2
    rng=np.random.default_rng(9500+index)
    drums,band,solo=(np.zeros(total) for _ in range(3))
    def stamp(dst,pos,x,amplitude):
        start=round(SR*pos*beat)%total
        n=min(total-start,len(x))
        dst[start:start+n]+=x[:n]*amplitude
        dst[:len(x)-n]+=x[n:]*amplitude
    def voice(dst,pos,length,pitch,volume,kind):
        freq=440*2**((pitch-69+shift)/12)
        release={'bass':.05,'tine':.26,'pad':.46,'lead':.21,'pick':.12}[kind]
        t=np.arange(round(SR*(beat*length+release)))/SR
        end=np.clip((t-length*beat)/release,0,1)
        a=TAU*freq*t
        if kind=='bass':
            a+=.48*(1-np.exp(-49*t))
            y=(np.sin(a+.92*np.sin(a)*np.exp(-t*11))+.26*np.sin(2*a)+.083*np.sin(3*a))*np.exp(-1.6*t)
        elif kind=='pad':
            y=np.sum([np.sin(a*detune+.33*np.sin(a*detune)) for detune in (.996,1,1.004)],axis=0)/3
            y*=1-np.exp(-t*6)
        elif kind=='tine':
            y=np.sin(a+(.82*np.exp(-5*t)+.12)*np.sin(2*a))+.23*np.sin(4.01*a)*np.exp(-13*t)
            y*=np.exp(-2.7*t)
        elif kind=='pick':
            y=(np.sin(a)+.39*np.sin(a*2.001)+.2*np.sin(a*3.01)+.08*np.sin(a*5.009))*np.exp(-7*t)
        else:
            a+=.35*np.sin(33*t)*np.minimum(1,t*3)+1.32*np.exp(-t*24)
            color=(.16,.61,.35,.14,.52)[index]
            y=(np.sin(a+color*np.sin(a))+.18*np.sin(a*2.004)+.06*np.sin(3*a))*np.exp(-.92*t)
            y*=1-np.exp(-t*(31 if index in (0,3) else 93))
        y*=np.minimum(1,t*220)*(1-end)**2
        stamp(dst,pos,y,volume)
    def noise(t,lo,hi):
        z=signal.sosfilt(signal.butter(3,(lo,hi),btype='bandpass',fs=SR,output='sos'),rng.normal(size=len(t)))
        return z/np.std(z)
    t=np.arange(int(.57*SR))/SR
    kick=np.sin(TAU*(56*t+2.86*(1-np.exp(-t*47))))*np.exp(-t*12)
    kick+=.12*noise(t,850,2500)*np.exp(-t*272)
    snare=(.33*noise(t,870,5850)*np.exp(-t*16)+.47*np.sin(TAU*193*t)*np.exp(-t*25))
    snare+=.19*noise(t,250,2100)*np.exp(-t*8)*(t<.173)
    hats=noise(t,4380,7260)
    for i,letter in enumerate(chart):
        root,*ch=chords[letter]
        base=i*4
        swing=(.02,.024,.068,.076,.005)[index]
        busy=4<=i<12
        for p in ([0,1,2,3] if index==4 else [0,1.5,2.75] if index in (1,2) else [0,2.5]):
            stamp(drums,base+p,kick,.85 if p==0 else .69)
        for p in [1,3]:
            stamp(drums,base+p+.014,snare,.6 if index!=3 else .41)
        if i%4==3:
            for p in (3.48,3.75):
                stamp(drums,base+p,snare,.21)
        for j in range(8):
            h=hats*np.exp(-t*(15 if j==7 and i%2 else 49))
            stamp(drums,base+j*.5+(j%2)*swing,h,.055 if j%2==0 else rng.uniform(.069,.11))
        for k,note in enumerate(ch):
            voice(band,base,3.94,note,.075 if busy else .063,'pad')
            for p in ([0,1.75,2.5] if index in (1,2,4) else [0,2.5]):
                voice(band,base+p+k*.009,1.12 if p==0 else .47,note,.108 if p==0 else .064,'tine')
        for p,l,note in [(0,1.26,root),(1.5,.41,root+12),(2,.68,root+7),(3,.61,root)]:
            voice(band,base+p,l,note,.46 if not p else .318,'bass')
        if busy or index in (2,4):
            for j in (1,3,4,6,7):
                voice(band,base+j*.5+swing,.22,ch[(j+i)%4]+12,.083,'pick')
        phrase=melodies[i%8]
        if i>=8:
            # Turn the opening motives into replies over the bridge harmony.
            phrase=[ch[(j+2)%4]+12 for j in range(3)]+[ch[1]+12,ch[0]+12]
        rhythm={4:[.0,.84,1.52,2.45],5:[0,.55,1.5,2,2.8],6:[0,.52,1,1.74,2.45,3.05]}[len(phrase)]
        for j,(p,note) in enumerate(zip(rhythm,phrase)):
            length=(rhythm+[3.92])[j+1]-p
            if i==15 and j>2: continue
            voice(solo,base+p+.016,length*.83,note,.178 if not j else .149,'lead' if index!=3 else 'tine')
    wet=solo+.36*band
    mix=band+solo+drums
    for delay,gain in ((.031,.088),(.068,.058),(.75*beat,.21),(1.5*beat,.084)):
        mix+=np.roll(wet,int(delay*SR))*gain
    # A short printed reverb and a soft radio limiter. Periodic filtering
    # preserves the beat across the end/start boundary.
    ir=rng.normal(size=int(.75*SR))*np.exp(-np.arange(int(.75*SR))/(SR*.154))
    ir/=np.linalg.norm(ir)
    mix+=.107*np.fft.irfft(np.fft.rfft(wet)*np.fft.rfft(ir,total),n=total)
    x=signal.sosfilt(signal.butter(3,(55,7060),btype='bandpass',fs=SR,output='sos'),np.r_[mix[-4096:],mix])[4096:]
    x=signal.resample_poly(.92*np.tanh(x*(.225/x.std())),1,2,padtype='wrap')
    assert np.isfinite(x).all() and abs(x).max()<1
    dest=ROOT/f'fm{index}.ogg'
    subprocess.run(['ffmpeg','-loglevel','error','-y','-f','s16le','-ar','16000','-ac','1',
                    '-i','pipe:0','-c:a','libvorbis','-q:a','3','-fflags','+bitexact',str(dest)],
                   check=True,input=np.rint(x*32767).astype('<i2').tobytes())
    print(dest.name,bpm,round(len(x)/16000,2),dest.stat().st_size,flush=True)
if __name__=='__main__':
    for i,song in enumerate(songs):
        make(i,song)
