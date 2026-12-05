#!/usr/bin/env python3
"""Pack indexed digits, touch controls and the title logo for PXA GameRender."""
import argparse
from functools import cache
import json
from pathlib import Path
from PIL import Image, ImageDraw

root = Path(__file__).resolve().parents[1]
base = json.loads((root/'resources/palette-lit.json').read_text())[:256]

def expand(value):
    return ((value>>11)*255//31, ((value>>5)&63)*255//63, (value&31)*255//31)

colors = [expand(v) for v in base]

@cache
def closest(r,g,b):
    return min(range(1,256),key=lambda i:
        2*(r-colors[i][0])**2+3*(g-colors[i][1])**2+(b-colors[i][2])**2)

digits = (root/'resources/hud-digits.index8').read_bytes()
stride = 216
atlas = bytearray(stride*176)
for row in range(32):
    atlas[row*stride:row*stride+64] = digits[row*64:(row+1)*64]

# Three fill levels, each with a cool and a low-air palette.
bubble = ("  ooo  ", " oH..o ", "oH....o", "o.....o", "o.....o", " o...o ", "  ooo  ")
for index, level in enumerate((0,1,2,0,1,2)):
    outline=closest(236,176,83) if index>=3 else closest(119,203,226)
    fill=closest(248,185,66) if index>=3 else closest(79,173,207)
    for y,row in enumerate(bubble):
        for x,ch in enumerate(row):
            if ch==" ":continue
            lit=level==2 or (level==1 and y>=3)
            color=fill if lit else closest(22,49,62)
            if ch=="o":color=outline
            if ch=="H" and level:color=closest(246,253,255)
            atlas[y*stride+72+8*index+x]=color

def pack_art(name, width, height, top):
    art = Image.open(root/'art'/name).convert('RGBA')
    assert art.size == (width, height)
    pixels = art.load()
    for y in range(height):
        row = (top+y)*stride
        for x in range(width):
            r,g,b,a = pixels[x,y]
            if a>=128:
                atlas[row+x] = closest(r,g,b)

pack_art('controls.png',128,64,32)
pack_art('title-logo.png',216,48,128)

# The ten original damage masks grow from the same junction. Leave transparent
# gutters around each tile for clipped, oblique faces sampling near its edge.
branches = [
    [[(7,8),(8,7),(9,7)]],
    [[(7,8),(6,9),(6,10)],[(8,7),(7,6)]],
    [[(7,6),(6,5),(5,5),(4,4)],[(9,7),(10,6),(11,6)]],
    [[(6,10),(5,11),(4,11),(3,12)],[(8,8),(9,9),(10,9),(11,10)]],
    [[(4,4),(3,3),(3,2)],[(11,6),(12,5),(12,4),(13,3)],[(6,10),(7,11),(7,13)]],
    [[(3,12),(2,12),(1,14)],[(11,10),(11,11),(12,12),(14,12)],[(7,6),(8,4),(8,2)]],
    [[(3,2),(2,1),(0,1)],[(5,5),(3,6),(1,6),(0,7)],[(13,3),(14,3),(15,2)]],
    [[(7,13),(6,14),(6,15)],[(10,6),(11,8),(13,8),(15,7)],[(8,2),(9,1),(9,0)]],
    [[(14,12),(15,13)],[(11,11),(10,13),(11,15)],[(1,14),(0,15)],[(3,3),(4,1),(5,0)]],
    [[(3,12),(2,10),(0,9)],[(12,4),(11,2),(12,0)],[(7,13),(9,14),(10,13)],[(13,8),(13,10),(14,12)]],
]
mask = Image.new('1',(16,16))
draw = ImageDraw.Draw(mask)
core, edge = closest(38,33,30), closest(85,78,68)
for stage, paths in enumerate(branches):
    for path in paths:
        draw.line(path,fill=1)
    radius = min(8,stage+2)
    left, top = 129+(stage%4)*18, 1+(stage//4)*18
    for y in range(8-radius,8+radius):
        for x in range(8-radius,8+radius):
            if mask.getpixel((x,y)):
                atlas[(top+y)*stride+left+x]=core
            elif x and y and (x+2*y)%4==0 and mask.getpixel((x-1,y-1)):
                atlas[(top+y)*stride+left+x]=edge

for y in range(32):
    for x in range(32):
        # Dense amber cap for the thumb stick, with a readable shadow.
        radius=(x-15.5)**2+(y-15.5)**2
        if radius<=15**2:
            atlas[(96+y)*stride+x]=closest(*(
                (59,97,86) if radius>12**2 else (226,181,97) if y<17 else (139,99,61)))

# Extra 18 px menu glyphs share the already-bound HUD texture. The font
# renderer draws this region as coverage, independently of the HUD palette.
from generate_menu_font import hud_font_tail
atlas.extend(hud_font_tail().tobytes())

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--check',action='store_true')
path=root/'resources/hud.index8'
if parser.parse_args().check:
    if path.read_bytes()!=atlas:
        parser.error(f'{path.name} is stale')
else:
    path.write_bytes(atlas)
