#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Check the actual shipped PCM sounds and decoded music, without playback."""
import array, json, math, subprocess, sys
import numpy as np
from pathlib import Path
root=Path(__file__).resolve().parents[1]
out=Path(sys.argv[1]);out.mkdir(parents=True,exist_ok=True)
rows=[];total=0
for path in sorted((root/'assets/sfx').glob('*.pcm')):
    data=path.read_bytes();samples=[(x-128)/128 for x in data];total+=len(data)
    peak=max(map(abs,samples));rms=math.sqrt(sum(x*x for x in samples)/len(samples))
    assert 0<len(data)<=16000 and data[0]==data[-1]==128, path
    assert abs(sum(samples)/len(samples))<.01 and .01<rms<.3 and peak<.65, path
    rows.append({'name':path.name,'bytes':len(data),'peak':peak,'rms':rms})
names = ('coin','coin2','coin3','coin4','coin5','coin6','jump','slide','land','turn','hit','confirm','reward','monster','magnet','shield','seal','rush','plunge','trip','sidestep','grab')
voices={f'{role}-{event}.pcm' for role in ('scout','ranger','diver') for event in ('start','find')}
assert {row['name'] for row in rows}=={s+'.pcm' for s in names}|voices
# The bank holds eight resident sounds, even when all clips ship together.
exclusive=voices|{'trip.pcm','plunge.pcm','grab.pcm'}
effects=sorted((r['bytes'] for r in rows if r['name'] not in exclusive),reverse=True)
largest_feature=max(r['bytes'] for r in rows if r['name'] in exclusive)
resident=max(sum(effects[:8]),largest_feature+sum(effects[:7]))
assert resident<=49152
for name,semitones in zip(names[:6],(0,3,5,7,10,12)):
    x=np.frombuffer((root/'assets/sfx'/f'{name}.pcm').read_bytes(),'u1').astype(float)-128
    assert .075<=len(x)/16000<=.10
    spectrum=abs(np.fft.rfft(x*np.hanning(len(x)),16384))
    pitch=spectrum.argmax()*16000/16384
    assert abs(12*math.log2(pitch/(783.99*2**(semitones/12))))<.12,(name,pitch)
pcm=subprocess.check_output(['ffmpeg','-hide_banner','-loglevel','error','-i',str(root/'assets/temple.ogg'),'-ar','16000','-ac','1','-f','s16le','pipe:1'])
music=array.array('h',pcm)
if sys.byteorder!='little':music.byteswap()
peak=max(map(abs,music))/32768
assert len(music)==48*16000 and peak<.4 and abs(music[-1]-music[0])<512
# Even the maximum allowed peak in all four categories plus music has headroom.
ceiling=.65*(10**(-11/20)+10**(-12/20)+10**(-7/20)+10**(-10/20))+peak*10**(-9/20)
assert ceiling<1
result={'passed':True,'clips':rows,'packaged_pcm_bytes':total,'resident_pcm_upper_bound':resident,'music_seconds':len(music)/16000,'decoded_music_peak':peak,'conservative_mix_peak_bound':ceiling}
(out/'quality.json').write_text(json.dumps(result,indent=2)+'\n')
print('Audio passed: six tuned pickup notes, distinct effects, bounded resident PCM, 48-second loop seam and four-track mix headroom')
