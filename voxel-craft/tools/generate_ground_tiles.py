#!/usr/bin/env python3
"""Bake the original terrain materials to the existing 16x16 tile slots."""
import argparse
import json
from functools import cache
from pathlib import Path

root = Path(__file__).resolve().parents[1]
palette = json.loads((root/'resources/palette-lit.json').read_text())[:256]
colors = [((v>>11)*255//31, ((v>>5)&63)*255//63, (v&31)*255//31) for v in palette]

@cache
def shades(*rgb):
    return tuple(min(range(1,256),key=lambda i:sum(w*(c-a)**2
        for w,c,a in zip((2,3,1),colors[i],target))) for target in rgb)

def noise(x,y):
    return ((x*37+y*63+x*y*19)^(x*13+y*7))&31

def grain(x,y):
    return (noise(x//3,y//3)//8+(noise(x,y)==0))%4

grass=shades((53,101,44),(71,128,50),(88,149,55),(113,168,65))
soil=shades((79,48,31),(101,65,39),(117,77,43),(139,92,53))
rock=shades((70,75,80),(90,95,101),(112,117,121),(133,138,140))
sand=shades((171,145,98),(204,182,132),(222,201,146),(239,217,166))
bark=shades((72,51,31),(92,65,36),(114,78,42),(139,96,49))
rings=shades((102,68,35),(141,94,44),(174,119,58),(190,140,72))
planks=shades((101,68,36),(148,98,54),(170,118,65),(189,138,76))

def grass_side(x,y):
    verge=3+(noise(x//2,2)%4)
    return grass[grain(x,y)] if y<verge else soil[grain(x,y)]

def rock_face(x,y):
    crack=(x+(y//4))%9==0 and y%8<5
    return rock[0 if crack else 1+(grain(x,y)%3)]

def sand_face(x,y):
    detail=noise(x,y)
    if detail in (0,21):return sand[3]
    return sand[1+int(noise(x//3,y//3)%5==0)]

def bark_face(x,y):
    streak=(x+int(noise(x//3,y//7)%2))%8
    return bark[0 if streak==0 else 3 if streak==2 else 1+(noise(x//2,y//4)%2)]

def bark_end(x,y):
    distance=max(abs(x-7),abs(y-7))
    if distance>6:return bark[grain(x,y)]
    return rings[1+((distance+(x<6)+(y>11))%3)]

def plank_face(x,y):
    if y%4==0 or (x+(y//4)*5)%16==0:return planks[0]
    return planks[1+noise(x//5,y)//11]

tiles={0:lambda x,y:grass[grain(x,y)],1:grass_side,2:lambda x,y:soil[grain(x,y)],
       3:lambda x,y:soil[grain(x,y)],4:lambda x,y:soil[grain(x,y)],
       5:lambda x,y:soil[grain(x,y)],6:rock_face,7:rock_face,8:rock_face,
       9:sand_face,10:sand_face,11:sand_face,
       12:bark_end,13:bark_face,14:bark_end,21:plank_face,22:plank_face,23:plank_face}
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--check',action='store_true')
check=parser.parse_args().check
for slot,paint in tiles.items():
    path=root/f'resources/b{slot:02d}.index8'
    data=bytes(paint(x,y) for y in range(16) for x in range(16))
    if check:
        if path.read_bytes()!=data:parser.error(f'{path.name} is stale')
    else:path.write_bytes(data)
