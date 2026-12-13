#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Prepare matching skin edges and extruded texel gutters for native Canvas.
Included PNGs are offline build inputs; combined resident pixels stay below
those of the original 128-square panel plus 256x64 button.
"""
from pathlib import Path
from PIL import Image, ImageFilter, ImageOps
root=Path(__file__).resolve().parents[1]
def prepare(name,size):
    image=Image.open(root/'resources/brand'/name).convert('RGBA')
    bounds=image.getchannel('A').point(lambda a:255 if a>127 else 0).getbbox()
    return image.crop(bounds).resize(size,Image.Resampling.LANCZOS)
def mix(a,b,t):return tuple(round(x+(y-x)*t) for x,y in zip(a,b))
def save(core,name):
    w,h=core.size;tile=Image.new('RGBA',(w+4,h+4))
    for x in range(w+4):
        for y in range(h+4):tile.putpixel((x,y),core.getpixel((min(w-1,max(0,x-2)),min(h-1,max(0,y-2)))))
    tile.save(root/'resources/ui'/name,optimize=True)
    return tile.width*tile.height*4
image=prepare('jade-frame-source.png',(128,128));spans=((0,24),(60,68),(104,128));resident=0
for row,(y0,y1) in enumerate(spans):
    for col,(x0,x1) in enumerate(spans):
        core=image.crop((x0,y0,x1,y1));w,h=core.size
        for x in range(w):
            for y in range(h):
                if col==1:
                    top=mix(image.getpixel((23,y0+y)),image.getpixel((104,y0+y)),x/(w-1))
                    if row==1:
                        top=mix(image.getpixel((23,23)),image.getpixel((104,23)),x/(w-1))
                        bottom=mix(image.getpixel((23,104)),image.getpixel((104,104)),x/(w-1))
                        top=mix(top,bottom,y/(h-1))
                    core.putpixel((x,y),top)
                elif row==1:core.putpixel((x,y),mix(image.getpixel((x0+x,23)),image.getpixel((x0+x,104)),y/(h-1)))
        resident+=save(core,f'panel-{row*3+col}.png')
image=prepare('menu-plaque-source.png',(236,48))
# Keep the inset gems at their original aspect ratio. Compress only the
# undecorated span, which stretches to the remaining width at runtime.
cap=34
center=image.crop((cap,0,image.width-cap,image.height)).resize((40,image.height),Image.Resampling.LANCZOS)
pieces=(image.crop((0,0,cap,image.height)),center,image.crop((image.width-cap,0,image.width,image.height)))
for col,core in enumerate(pieces):
    if col==1:
        for y in range(core.height):
            for x in range(5):
                t=x/5
                right=core.width-1-x
                core.putpixel((x,y),mix(pieces[0].getpixel((cap-1,y)),core.getpixel((x,y)),t))
                core.putpixel((right,y),mix(pieces[2].getpixel((0,y)),core.getpixel((right,y)),t))
    resident+=save(core,f'button-{col}.png')
assert resident<=128*128*4+256*64*4
for stem,variants in (
    ('title-landscape', (('', (320,180)), ('-medium', (512,288)), ('-large', (960,540)))),
    ('title-background', (('', (180,320)), ('-medium', (288,512)), ('-large', (450,800)))),
    ('title-square', (('', (256,256)),)),
):
    source_name=stem if stem=='title-landscape' else 'sun-gate'
    with Image.open(root/'resources/brand'/f'{source_name}-source.png') as source:
        cover=source.convert('RGB')
        for suffix,size in variants:
            frame=ImageOps.fit(cover,size,Image.Resampling.LANCZOS)
            frame.filter(ImageFilter.UnsharpMask(radius=.75,percent=90,threshold=3)).save(
                root/'resources/ui'/f'{stem}{suffix}.png',optimize=True)
logo=Image.open(root/'resources/ui/title-logo.png').convert('RGBA')
logo=logo.crop(logo.getchannel('A').getbbox())
logo.thumbnail((228,86),Image.Resampling.LANCZOS)
logo.save(root/'resources/ui/title-compact.png',optimize=True)
print('Panel and button pieces with continuous edges and two-pixel gutters:',resident,'resident bytes')
