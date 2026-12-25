"""Compile the 3D materials, skin UVs, creek and HUD into PXA textures."""
import math, random
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw, ImageFont
from scipy.ndimage import map_coordinates
from scipy.spatial import cKDTree
import cairosvg, io
from specimens import skins, specimens, resident_skins
rng=np.random.default_rng(3916)
random.seed(447)
def noise(y,x,h,w):
    return map_coordinates(rng.random((h,w)),[y*h,x*w],mode='grid-wrap')
def cells(x,y):
    pts=np.mgrid[-1:2, -1:2].reshape(2,-1).T
    seeds=rng.random((36,2))
    tree=cKDTree((pts[:,None,:]+seeds).reshape(-1,2))
    dd=tree.query(np.stack([x%1,y%1],axis=-1),2)[0]
    return np.exp(-np.square((dd[...,1]-dd[...,0])*76))
def vector(w,h,commands):
    svg=f'<svg width="{w}" height="{h}" xmlns="http://www.w3.org/2000/svg">{commands}</svg>'
    raw=cairosvg.svg2png(bytestring=svg.encode(),scale=3)
    return Image.open(io.BytesIO(raw)).convert('RGBA').resize((w,h),Image.Resampling.LANCZOS)
def path(d,c,stroke='none',width=1):
    return f'<path d="{d}" fill="{c}" stroke="{stroke}" stroke-width="{width}" stroke-linecap="round" stroke-linejoin="round"/>'
def dot(x,y,r,c):
    return f'<circle cx="{x}" cy="{y}" r="{r}" fill="{c}"/>'
def grad(name,colors):
    stops=''.join(f'<stop offset="{i/(len(colors)-1)}" stop-color="{c}"/>' for i,c in enumerate(colors))
    return f'<linearGradient id="{name}" x1="0" y1="0" x2=".25" y2="1">{stops}</linearGradient>'
def encode(src,count,start):
    a=np.array(src.convert('RGBA'))
    alpha=a[:,:,3]>=119
    sample=Image.fromarray(a[alpha,:3].reshape((-1,1,3)))
    colors=np.array(sample.quantize(count,method=Image.Quantize.MEDIANCUT).getpalette(),dtype=np.uint8).reshape(-1,3)[:count]
    # Refine palette centroids against the scales and specimen colours.
    training=a[alpha,:3][::4].astype(float)
    for _ in range(5):
        labels=cKDTree(colors).query(training)[1]
        sums=np.stack([np.bincount(labels,weights=ch,minlength=count) for ch in training.T],axis=-1)
        counts=np.bincount(labels,minlength=count)[:,None]
        colors=np.where(counts>0,sums/np.maximum(counts,1),colors)
    colors=np.uint8(colors+.5)
    pal[start:start+len(colors)]=colors
    dst=np.zeros(alpha.shape,dtype=np.uint8)
    tree=cKDTree(colors)
    pixels=a[alpha,:3]
    dst[alpha]=start+tree.query(pixels)[1]
    return dst

def masks():
    a=np.zeros((192,192),dtype=np.uint8)
    y,x=np.mgrid[:64,:64]/31.5-1
    r=np.hypot(y,x)
    a[:64,:64]=np.uint8(255*np.clip((1-r)*28,0,1))
    a[:64,64:128]=np.uint8(255*np.maximum(1-r*r,0)**2)
    a[:64,128:]=np.uint8(255*np.clip(.12*np.exp(-r*r)+.65*np.exp(-((r-.81)/.11)**2)+np.exp(-((x+.37)**2+(y+.48)**2)*25),0,1))
    for i,opacity in enumerate((48,86,145)):
        a[64:128,i*64:(i+1)*64]=np.uint8(opacity*np.maximum(1-r*r,0)**2)
    return a[:128]

def icons():
    pen=lambda d: path(d,'none','white',3.8)
    pics=[pen('M9 24 Q25 1 41 24 Q25 47 9 24 L3 34 L3 14 Z M21 12 Q15 24 21 36')+dot(30,21,2.5,'white'),
          pen('M22 41 L23 19 M23 30 Q5 30 5 13 Q20 12 23 30 M23 25 Q22 7 41 6 Q41 23 23 25 M12 41 L34 41'),
          pen('M4 28 C7 1 41 1 44 28 Q38 34 31 28 Q24 34 17 28 Q10 34 4 28 M15 31 Q11 35 15 41 M24 32 L24 39 M33 31 Q29 35 33 41')+dot(18,21,2,'white')+dot(30,21,2,'white'),
          pen('M8 17 L20 5 L36 21 L24 33 Z M9 26 L29 6 M26 34 L36 24')+dot(37,35,3,'white')+dot(28,41,2.8,'white')+dot(43,42,2.4,'white'),
          pen('M6 13 H42 M18 12 V6 H30 V12 M11 14 L14 41 H34 L37 14 M21 21 V34 M27 21 V34'),
          pen('M24 4 V8 M24 40 V44 M4 24 H8 M40 24 H44 M10 10 L13 13 M35 35 L38 38 M10 38 L13 35 M35 13 L38 10')+dot(24,24,11,'white'),
          pen('M4 17 V6 H16 M32 6 H44 V17 M4 31 V42 H16 M32 42 H44 V31'),
          pen('M11 11 L37 37 M11 37 L37 11'),
          pen('M23 5 C7 6 -1 32 20 41 Q37 46 44 26 Q19 33 23 5 Z'),
          path('M24 3 Q25 22 45 24 Q25 25 24 45 Q23 25 3 24 Q23 22 24 3','white'),
          pen('M8 24 L18 34 L40 12'),pen('M6 25 Q24 3 42 25 Q24 45 6 25')+dot(24,25,6,'white')]
    pics+=[
        pen('M8 14 Q24 22 40 14 L37 20 Q50 39 29 41 L19 41 Q0 39 11 20 Z M11 10 Q24 5 37 10 M10 29 Q24 34 38 29'),
        pen('M7 10 Q7 5 13 5 H27 L43 21 L23 42 L7 26 Z')+dot(16,15,3,'white'),
        pen('M6 10 Q18 1 32 9 Q38 20 29 29 Q18 37 8 29 Q2 20 6 10 Z M29 29 L43 43 M6 14 L27 31 M14 7 L33 23 M7 24 L24 6 M13 31 L32 11'),
        pen('M6 14 H42 V34 H6 Z M12 9 H36 M12 39 H36')+dot(24,24,6,'white')]
    return np.asarray(vector(192,192,''.join(f'<g transform="translate({48*(i%4)} {48*(i//4)})">{p}</g>' for i,p in enumerate(pics))).getchannel('A'))

def text():
    chars='鱼群水草生灵投喂移除锦鲤红绿灯神仙金苦蝴蝶小榕樱花虾斑马螺月光母点选择位置取消满了种下已放养请稍后跟随晨昼暮夜时自动保存失败0123456789:+×'
    chars=''.join(dict.fromkeys(chars))
    chars=''.join(dict.fromkeys(chars+'星币浅溪野采回缸网剩收获空再试蓝钻造景陶罐石桥晶确认卖出成幼体喂食繁殖进度饱和可待需两只秒已入点按下新诞配对中返回换钱点击喂养正在冷却继续加速数量不足捞到跑掉无空位幼鱼长大面态分株芽苗熟尾棵%未物看正−'))
    assert len(chars)<=168
    # Center every glyph on its advance, with one baseline for the whole line.
    # Ink bounds differ by design (e.g. 面 vs 水) and must never set the baseline.
    sz, baseline = 28, 24
    font=ImageFont.truetype('/usr/share/fonts/adobe-source-han-sans/SourceHanSansCN-Medium.otf',26)
    han,digit,colon=(round(font.getlength(c)) for c in '水0:')
    assert all(round(font.getlength(c))==digit for c in '0123456789')
    assert all(round(font.getlength(c))==han for c in chars if ord(c)>255 and c!="−")
    Path('glyphs.hpp').write_text(
        '#pragma once\nnamespace bay {\n'
        f'inline constexpr char32_t glyphs[]=U"{chars}";\n'
        f'inline constexpr int emCell={sz}, hanAdvance={han}, digitAdvance={digit}, colonAdvance={colon};\n'
        '}\n')
    im=Image.new('L',(sz*8,sz*21))
    d=ImageDraw.Draw(im)
    for i,ch in enumerate(chars):
        # The clock separator is aligned to the mid-height of the numerals.
        origin=(sz*(i%8)+sz//2, sz*(i//8)+baseline-(2 if ch==':' else 0))
        l,t,r,b=d.textbbox(origin,ch,font=font,anchor='ms')
        assert l>=sz*(i%8) and r<=sz*(i%8+1) and t>=sz*(i//8) and b<=sz*(i//8+1), ch
        d.text(origin,ch,font=font,anchor='ms',fill=255)
    return np.split(np.asarray(im),3)

def extras():
    atlas=Image.new('RGBA',(192,192))
    g=grad('clay',['#ffce7a','#c56932','#572b24'])
    g+=path('M13 12 L50 12 L47 19 C64 34 54 59 41 60 L22 60 C6 57 4 33 17 19 Z','url(#clay)')
    g+=path('M13 12 Q32 1 50 12 Q32 23 13 12','#281f21','#ffcb81',3)
    g+=path('M11 33 Q32 42 53 33 M11 38 Q31 48 53 38','none','#fed48c',2)
    atlas.paste(vector(64,64,g),(0,0))
    g=grad('slate',['#e2d399','#738265','#223936'])
    g+=path('M1 57 L4 28 L14 12 L32 6 L53 14 L62 27 L63 56 L47 56 Q49 26 32 25 Q15 25 17 57 Z','url(#slate)')
    g+=path('M4 29 L15 31 M15 12 L23 27 M38 8 L36 23 M55 16 L43 29 M47 37 L62 35','none','#354843',2)
    for i in range(21):
        x=random.uniform(10,53)
        g+=dot(x,10+.024*(x-30)**2,random.uniform(2,5),random.choice(['#308038','#5cab3a','#acc750']))
    atlas.paste(vector(64,64,g),(64,0))
    g=grad('ice',['#d5fffa','#25dade','#2c419c'])
    for x,y in [(3,26),(38,19),(20,4)]:
        g+=path(f'M{x} {y+9} l10 -9 l11 9 L{x+18} 59 L{x+3} 59 Z','url(#ice)')
        g+=path(f'M{x} {y+9} l10 4 l11 -4 M{x+10} {y+13} L{x+10} 55','none','#d7fffa',1.5)
    atlas.paste(vector(64,64,g),(128,0))
    # Translucent rayed fins, with a separate UV island for top and paired fins.
    for j, tint in enumerate(['#b2cbd3','#ebba6c','#98b4ba']):
        g=grad('r',[tint,'#678b94',tint])
        g+=path('M3 7 Q23 4 62 41 L13 45 Q5 30 3 7Z','url(#r)')
        g+=path('M68 38 Q84 10 124 5 L124 19 Q111 40 68 38Z','url(#r)')
        for k in range(7):
            g+=path(f'M{15+7*k} 42 L{5+4*k} {8+k*2} M122 {7+k*2} L{72+k*5} 36','none','#ebefd1',.65)
        atlas.paste(vector(128,48,g).resize((64,48),Image.Resampling.LANCZOS),(64*j,64))
    return atlas.crop((0,0,192,112))

def mesh():
    a=np.zeros((192,192),dtype=np.uint8)
    y,x=np.mgrid[:128,:128]-63.5
    r=np.hypot(x,y)
    net=(np.abs(((x+y)%14)-7)<1.25)|(np.abs(((x-y)%14)-7)<1.25)
    a[:128,:128]=np.uint8(np.clip((61-r)*.7,0,1)*(net*80+15)+np.clip(2.5-np.abs(r-61),0,1)*150)
    a[:128,128:]=np.uint8(176*np.maximum(0,1-(r[:,::2]/64)**2)**3)
    y,x=np.mgrid[:64,:192]/np.array([64,192])[:,None,None]
    rip=noise(y,x,16,22)**2
    a[128:]=np.uint8(np.exp(-((y-.5)*3.4)**2)*np.sin(x*np.pi)*(rip*154))
    return a

pal=np.zeros((256,3),np.uint8)
# 1D absorption ramps for the water volume, polished glass and basalt.
# No scene pictures or orientation-specific backgrounds are packed.
for lo,hi,anchors in [(1,42,[(2,25,37),(2,64,79),(4,119,132),(49,180,187),(184,245,236)]),
                      (67,70,[(77,94,47),(144,153,79)]),
                      (71,84,[(105,94,64),(171,151,105),(229,211,157)]),
                      (85,110,[(10,34,23),(34,82,33),(130,179,44),(200,218,91)]),
                      (111,126,[(32,27,24),(79,58,39),(153,108,60)]),
                      (127,136,[(35,36,43),(99,108,107),(168,177,160)])]:
    for channel,values in enumerate(zip(*anchors)):
        pal[lo:hi+1,channel]=np.interp(np.linspace(0,len(values)-1,hi-lo+1),np.arange(len(values)),values)
body,thumb=skins()
fauna=encode(Image.fromarray(np.concatenate([np.asarray(i) for i in (body,specimens(),extras(),thumb)])),111,137)
# The engine supplies screen-locked coverage tiles for slots 1,3..6.
# Keep their palette columns and the full 64-row substrate ramp isolated.
slots=[0,2,12,13,15,16,17,18,19,20,28,29,37,38,39,40,41]
y,x=np.mgrid[:128,:128]/128.
wave=noise(y,x,19,9)
caustic=cells(x+.03*wave,y+.04*noise(y,x,8,7))
# Soft reflection seen through the underside of the moving mesh.
roll=np.sin(2*np.pi*(6*y+.38*wave+.19*np.sin(4*np.pi*x)))
mirror=np.uint8(np.clip(20+8*wave+3*roll+3*caustic,16,35))
pages=[np.arange(128,dtype=np.uint8)[None,:],mirror,np.pad(fauna[:240,:128],((0,16),(0,0))),
       fauna[240:432],masks(),icons(),*text(),fauna[432:544],mesh(),fauna[544:,:96],
       np.pad(fauna[:240,128:],((0,16),(0,0)))]
pages.append(resident_skins(pal))
# Periodic sand, shadows from overhanging plants and small sunlit ripples
# for the pitched ground plane. Reuse the scene palette and its day cycle.
y,x=np.mgrid[:128,:128]/128.
grain=.09+noise(y,x,120,120)*.23+noise(y,x,41,41)*.12
moss=np.clip((noise(y,x,7,7)-.73)*2.2+grain*.15,0,1)
bed=np.array([193,172,120])*(.61+grain+.12*noise(y,x,13,13))[...,None]
bed=bed*(1-moss[...,None])+np.array([80,108,48])*moss[...,None]
bed+=np.array([22,21,16])*cells(x+.04*noise(y,x,4,4),y+.025*noise(y,x,7,7))[...,None]
pages.append((67+cKDTree(pal[67:85]).query(bed)[1]).astype(np.uint8))
# Small repeating material swatches. Geometry supplies each silhouette.
swatches=np.r_[1:43,85:248].astype(np.uint8)
material_tree=cKDTree(pal[swatches])
def nearest(rgb):
    return swatches[material_tree.query(rgb)[1]]
materials=np.empty((128,128),np.uint8)
y,x=np.mgrid[:64,:32]/np.array([64,32])[:,None,None]
for i,base in enumerate([(72,81,67),(174,80,45),(86,201,215),(92,61,33),
                         (99,155,31),(201,55,39),(80,123,44),(69,127,45)]):
    fine=noise(y,x,45,32)
    if i>=4:
        # Central rib, veins and shading across the folded blade.
        vein=np.exp(-np.abs(x-.5)*38)+.19*np.sin(89*y+np.abs(x-.5)*23)
        light=.82+.21*fine+.31*vein+.22*np.sin(x*3.14)-.34*y
    elif i==3:
        light=.65+.23*fine+.5*noise(y,x,4,19)
    elif i==2:
        light=.60+.4*x+.36*(x>.67)+.22*(1-y)
    else:
        light=.56+.19*fine+.40*noise(y,x,8,6)+.24*(1-y)
        if i==1: light+=.45*((y>.19)&(y<.25))
    materials[64*(i//4):64*(i//4+1),32*(i%4):32*(i%4+1)]=nearest(np.array(base)*light[...,None])
pages.append(materials)
# A8 reflection lobes, with a feathered shoulder even at grazing angles.
# Each row has a different curvature. Columns encode illumination, not RGB.
y,x=np.mgrid[:24,:64]/np.array([23.,63.])[:,None,None]*2-1
glints=np.zeros((96,256),np.uint8)
for i in range(4):
    centre=.28*np.sin((2.3+i*.53)*x+i*2.17)+.10*np.sin(x*8.3+i)
    a=(y-centre)/(.14+.09*(.5+.5*np.cos(x*7+i)))
    envelope=np.maximum(0,1-x*x)**2*np.maximum(0,1-y*y)
    shimmer=envelope*(.64*np.exp(-a*a)+.26*np.exp(-.1*a*a)+.10*np.exp(-.4*(a-2.5)**2))
    for j,brightness in enumerate((32,66,108,164)):
        glints[24*i:24*i+24,64*j:64*j+64]=np.uint8(shimmer*brightness+.5)
pages.append(glints)
with open('assets/garden.bin','wb') as out:
    out.write(pal.tobytes())
    for tex in pages:
        assert 0<tex.size<=49152-20
        out.write(tex.tobytes())
assert len(pages)==len(slots)
Path('pages.hpp').write_text('#pragma once\nnamespace bay { struct Page { int slot, width, height; };\ninline constexpr Page pages[]={'+','.join('{%d,%d,%d}'%(slot,t.shape[1],t.shape[0]) for slot,t in zip(slots,pages))+'}; }\n')
