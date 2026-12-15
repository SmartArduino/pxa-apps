#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Check actual prepared skin pixels for discontinuities and filter gutters."""
from pathlib import Path
import sys
from PIL import Image
root=Path(__file__).resolve().parents[1]/'resources/ui'
sys.path.insert(0,str(root.parents[1]/'tools'))
from build_hud_skin import HD, COMPACT, SKILLS
def load(name):
    tile=Image.open(root/name).convert('RGBA');w,h=tile.size
    core=tile.crop((2,2,w-2,h-2))
    for x in range(w):
        for y in range(h):
            if x<2 or y<2 or x>=w-2 or y>=h-2:
                assert tile.getpixel((x,y))==core.getpixel((min(core.width-1,max(0,x-2)),min(core.height-1,max(0,y-2)))),name
    return core,w*h*4
panels=[load(f'panel-{i}.png') for i in range(9)]
buttons=[load(f'button-{i}.png') for i in range(3)]
for row in range(3):
    for col in range(2):
        a,b=panels[row*3+col][0],panels[row*3+col+1][0]
        assert all(a.getpixel((a.width-1,y))==b.getpixel((0,y)) for y in range(a.height)),('panel horizontal',row,col)
for row in range(2):
    for col in range(3):
        a,b=panels[row*3+col][0],panels[(row+1)*3+col][0]
        assert all(a.getpixel((x,a.height-1))==b.getpixel((x,0)) for x in range(a.width)),('panel vertical',row,col)
for col in range(2):
    a,b=buttons[col][0],buttons[col+1][0]
    assert all(a.getpixel((a.width-1,y))==b.getpixel((0,y)) for y in range(a.height)),('button horizontal',col)
resident=sum(n for _,n in panels+buttons)
assert resident<=128*128*4+256*64*4
print('UI skins passed: all adjoining RGBA edges match, all gutters repeat edge pixels, resident bytes',resident)

def image_bytes(name,mode,size=None):
    with Image.open(root/f'{name}.png') as image:
        assert image.mode==mode and (size is None or image.size==size),name
        return image.width*image.height*(2 if mode=='RGB' else 4)

title_bytes=resident+sum(image_bytes(name,'RGBA') for name in ('title-compact','controls-glyphs','action-0'))
image_bytes('controls-glyphs','RGBA',(144,96))
with Image.open(root/'controls-glyphs.png') as icons:
    for i in range(24):
        x,y=i%6*24,i//6*24
        assert icons.crop((x,y,x+24,y+24)).getchannel('A').getextrema()==(0,255),i
image_bytes('hud-type','RGBA',(192,160))
image_bytes('hud-hd','RGBA',(320,274))
for regions,width,height,reserved in ((HD,320,274,[(0,146,192,96),(192,146,128,128)]),
                                       (COMPACT+SKILLS,256,256,[(0,0,192,160)])):
    for left,top,wide,high in regions:
        assert 0<=left<left+wide<=width and 0<=top<top+high<=height
        for other_x,other_y,other_w,other_h in reserved:
            assert left+wide<=other_x or other_x+other_w<=left or top+high<=other_y or other_y+other_h<=top
        reserved.append((left,top,wide,high))
    for region,ratio in zip(regions,(69/58,55/27,1,79/24,79/24,76/20)):
        assert abs(region[2]/region[3]/ratio-1)<.03,region
with Image.open(root/'hud-hd.png') as atlas:
    for x,y,w,h in HD[:6]:
        assert all(atlas.getpixel((x+i,y+h//2))[3]>=250 for i in range(w//5,w-w//5))
        for offset in (0,1):
            for row in (y+offset,y+h-1-offset):
                assert all(atlas.getpixel((col,row))[0]>=64 for col in range(x+w//4,x+3*w//4))
            for col in (x+offset,x+w-1-offset):
                assert all(atlas.getpixel((col,row))[0]>=64 for row in range(y+h//4,y+3*h//4))
with Image.open(root/'hud-type.png') as font:
    for i in range(11):
        x,y=i%8*24,i//8*32
        ink=font.crop((x,y,x+24,y+32)).getchannel('A')
        assert ink.getextrema()==(0,255),i
        assert ink.getbbox()[0]>0 and ink.getbbox()[2]<24,i
for stem,sizes in (
    ('title-landscape', ((320,180),(512,288),(960,540))),
    ('title-background', ((180,320),(288,512),(450,800))),
):
    for suffix,size in zip(('','-medium','-large'),sizes):
        cover_bytes=image_bytes(stem+suffix,'RGB',size)
        if suffix=='-medium':
            # ESPP4-A's 512 KiB cache also supplies short sound cues.
            assert title_bytes+cover_bytes<=496*1024
image_bytes('title-square','RGB',(256,256))
for i in (1,2):
    image_bytes(f'action-{i}','RGBA')
print('Title artwork passed: RGB565 cover tiers, action captions and cache budget')
