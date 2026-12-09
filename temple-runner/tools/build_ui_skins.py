#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Prepare matching skin edges and extruded texel gutters for native Canvas.
Included PNGs are offline build inputs; combined resident pixels stay below
those of the original 128-square panel plus 256x64 button.
"""
from pathlib import Path
from PIL import Image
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
image=prepare('panel-source.png',(128,128));spans=((0,24),(60,68),(104,128));resident=0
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
image=prepare('button-source.png',(192,48))
# Use a clean left cap at both ends; the generated right cap carries a stray mark.
image.paste(image.crop((0,0,48,48)).transpose(Image.Transpose.FLIP_LEFT_RIGHT),(144,0))
for col,(x0,x1) in enumerate(((0,48),(48,144),(144,192))):
    core=image.crop((x0,0,x1,48))
    if col==1:
        for y in range(48):
            for x in range(5):
                t=x/5
                core.putpixel((x,y),mix(image.getpixel((47,y)),core.getpixel((x,y)),t))
                core.putpixel((95-x,y),mix(image.getpixel((144,y)),core.getpixel((95-x,y)),t))
    resident+=save(core,f'button-{col}.png')
assert resident<=128*128*4+256*64*4
logo=Image.open(root/'resources/ui/title-logo.png').convert('RGBA')
logo=logo.crop(logo.getchannel('A').getbbox())
logo.thumbnail((224,80),Image.Resampling.LANCZOS)
logo.save(root/'resources/ui/title-compact.png',optimize=True)
print('Panel and button pieces with continuous edges and two-pixel gutters:',resident,'resident bytes')
