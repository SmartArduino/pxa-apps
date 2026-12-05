#!/usr/bin/env python3
"""Draw indexed terrain, animal skins and inventory icons with the world palette."""
import argparse
from functools import cache
from pathlib import Path
from survival_palette import world_palette
from PIL import Image, ImageDraw

root=Path(__file__).resolve().parents[1]
palette=world_palette(root)[:256]
rgb=[((p>>11)*255//31,((p>>5)&63)*255//63,(p&31)*255//31) for p in palette]

@cache
def ink(color):
    r,g,b=bytes.fromhex(color)
    return min(range(1,256),key=lambda i:2*(rgb[i][0]-r)**2+3*(rgb[i][1]-g)**2+(rgb[i][2]-b)**2)

def tile(base=None):
    return Image.new('L',(16,16),ink(base) if base else 0)

def box(im,xy,color):
    ImageDraw.Draw(im).rectangle(xy,fill=ink(color))

def line(im,xy,color,width=1):
    ImageDraw.Draw(im).line(xy,fill=ink(color),width=width)

def polygon(im,xy,color):
    ImageDraw.Draw(im).polygon(xy,fill=ink(color))

def ore(shadow,body,spark):
    im=Image.frombytes('L',(16,16),(root/'resources/b06.index8').read_bytes())
    for x,y,n in [(2,3,3),(10,2,2),(7,8,3),(1,12,2),(12,11,3)]:
        polygon(im,[(x,y),(x+n-1,y-1),(x+n,y+1),(x+1,y+n)],shadow)
        line(im,[(x,y+1),(x+n-1,y)],body,2)
        box(im,(x,y,x,y),spark)
    return im
assets={'coal-ore':ore('282831','33333b','525361'),'copper-ore':ore('713d2a','cf7950','f9c585'),
        'iron-ore':ore('795946','c09b81','f5d8aa')}
furnace=Image.frombytes('L',(16,16),(root/'resources/b30.index8').read_bytes())
box(furnace,(2,2,13,6),'454756');box(furnace,(3,3,12,5),'262631')
box(furnace,(2,8,13,14),'393840');box(furnace,(3,9,12,13),'171c25')
line(furnace,[(4,12),(6,11),(8,12),(10,11)],'a55e38');assets['furnace']=furnace
im=tile('ae6946');box(im,(1,1,14,14),'c98050')
line(im,[(0,15),(15,15),(15,0)],'814935');line(im,[(2,2),(12,2)],'e5ac79')
for x,y in [(2,3),(13,3),(2,12),(13,12)]:box(im,(x,y,x,y),'865238')
assets['copper-block']=im
im=tile();line(im,[(8,15),(8,3)],'56894a',2)
for x,y in [(2,5),(4,3),(12,4),(14,7),(2,10),(12,10)]:
    line(im,[(8,y+5),(x,y)],'366d41',2);line(im,[(x,y),(x+(1 if x<8 else -1),y+2)],'8ab55e',2)
assets['fern']=im
im=tile();box(im,(6,8,9,15),'d4bb92');box(im,(6,11,7,15),'a78664')
polygon(im,[(1,9),(2,6),(6,3),(10,3),(14,6),(15,9)],'ae4039')
line(im,[(2,9),(14,9)],'773735')
for x,y in [(4,6),(8,4),(10,7)]:box(im,(x,y,x+1,y+1),'f1d4a4')
assets['mushroom']=im
im=tile();line(im,[(8,15),(7,5)],'558148',2);line(im,[(7,13),(3,9)],'7b9b43',2)
for x,y in [(5,2),(8,2),(4,5),(9,5),(6,7)]:box(im,(x,y,x+2,y+2),'e7aa45')
box(im,(6,4,9,6),'813d28');assets['wildflower']=im

atlas=Image.new('L',(128,128))
def put(i,im):atlas.paste(im,((i%8)*16,(i//8)*16))
# Coat, head side, face, crown and legs. Each tile includes its own surface detail.
breeds=[
 ('895d42','49382f','e8ddbd','d7ae90'), ('4a475a','302d43','806580','a85673'),
 ('dc9991','ba7475','f0bbb0','b66168'), ('e6dfc8','b6b19d','f6f0dc','a88066'),
 ('f3e4be','cbbda0','fff2d4','df9f41')]
for kind,(base,shade,highlight,nose) in enumerate(breeds):
    for part in range(5):
        im=tile(base)
        for x,y in [(2,3),(10,11),(12,4),(5,13)]:
            if kind==0:
                polygon(im,[(x-2,y),(x+1,y-2),(x+3,y),(x+2,y+3),(x-2,y+2)],highlight)
            elif kind==1:line(im,[(x-1,y),(x+2,y+2)],shade,2)
            elif kind==2:line(im,[(x,y),(x+2,y)],highlight)
            elif kind==3:line(im,[(x-1,y),(x,y+1),(x+2,y+1),(x+3,y)],shade)
            else:line(im,[(x,y),(x+1,y+2),(x+2,y)],shade)
        if part==1:box(im,(10,5,12,7),'302d30')
        if part==2:
            box(im,(2,4,4,6),'352f32');box(im,(11,4,13,6),'352f32')
            box(im,(2,4,2,4),'fff1d8');box(im,(11,4,11,4),'fff1d8')
            box(im,(3,9,12,13),nose)
            if kind==4:box(im,(6,13,9,15),'b83a33')
            else:
                box(im,(5,10,6,11),shade);box(im,(10,10,11,11),shade)
        if part==4:box(im,(0,10,15,15),nose if kind==4 else shade)
        put(kind*5+part,im)

# In ItemId order, starting at kStick. The atlas is shared by world and UI.
def tool(shape,color):
    im=tile();line(im,[(3,13),(10,5)],'714b36',3);line(im,[(3,12),(9,5)],'bc8551')
    if shape==0:polygon(im,[(2,3),(8,1),(12,3),(14,8),(11,6),(9,4),(4,4)],color)
    if shape==1:polygon(im,[(7,2),(12,1),(14,4),(14,8),(10,9),(7,6)],color)
    if shape==2:polygon(im,[(9,2),(13,1),(15,4),(12,8),(8,7),(7,5)],color)
    return im
def food(kind):
    im=tile()
    if kind=='berry':
        line(im,[(7,6),(10,2),(13,3)],'699745',2)
        for x,y in [(3,6),(8,7),(6,10)]:box(im,(x,y,x+4,y+3),'bd494d');box(im,(x,y,x+1,y),'eba178')
    elif kind in ('meat','roast'):
        polygon(im,[(2,8),(6,3),(11,3),(14,6),(12,11),(6,14),(2,12)],'bc6060' if kind=='meat' else '8f502d')
        line(im,[(3,9),(7,5),(10,5)],'f3b69c' if kind=='meat' else 'df9b59',2)
    elif kind=='coal':
        polygon(im,[(2,7),(6,3),(11,2),(14,7),(12,12),(5,14),(2,11)],'353741');line(im,[(4,8),(7,5),(10,4)],'676974')
    elif kind in ('copper','iron'):
        a,b=('c27a54','f4bd87') if kind=='copper' else ('909ba0','e6e8db')
        polygon(im,[(1,8),(9,3),(14,5),(14,9),(6,14),(1,12)],a)
        polygon(im,[(2,8),(9,4),(13,5),(6,10)],b)
    elif kind=='shears':
        line(im,[(3,3),(12,13)],'bdc7c7',2);line(im,[(12,2),(4,13)],'e0dfc9',2)
        for x in (2,9):ImageDraw.Draw(im).rectangle((x,10,x+4,14),outline=ink('995b3e'),width=2)
    elif kind in ('egg','fried'):
        polygon(im,[(3,9),(6,3),(9,2),(12,7),(13,11),(10,14),(5,14),(3,12)],'f1dcbc')
        if kind=='fried':box(im,(6,7,10,10),'e0a540')
    else:
        polygon(im,[(1,7),(14,7),(12,12),(9,14),(5,14),(2,11)],'885533')
        box(im,(2,7,13,8),'c79862')
        if kind=='soup':box(im,(4,6,11,8),'c2703d');box(im,(6,6,8,7),'eed093')
        if kind=='fruit':box(im,(4,5,7,8),'b84452');box(im,(8,5,11,7),'ca5455')
    return im
icons=[tool(-1,''),*[tool(t,c) for c in ('bf8d55','a7afaf') for t in range(3)],
       *map(food,['berry','meat','coal','copper','iron','roast']),
       *[tool(t,c) for c in ('cd895b','ced7d4') for t in range(3)],
       *map(food,['shears','egg','fried','bowl','soup','fruit'])]
for i,im in enumerate(icons,25):put(i,im)
shorn=tile('bb9f88')
for x,y in [(2,3),(8,7),(12,3),(5,12),(13,13)]:
    line(shorn,[(x,y),(x+2,y)],'ccb59a')
put(56,shorn)
assets['survival-atlas']=atlas
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('--check',action='store_true');args=p.parse_args()
    for name,im in assets.items():
        path=root/'resources'/(name+'.index8')
        if args.check:
            if im.tobytes()!=path.read_bytes():p.error(str(path)+' is stale')
        else:path.write_bytes(im.tobytes())
