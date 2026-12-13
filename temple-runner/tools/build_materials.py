#!/usr/bin/env python3
"""Original indexed paving, moss, timber and carved-stone atlas with prefiltered distance levels (256x256).
Generated material samples are baked into the existing texture sizes.
"""
from pathlib import Path
import math,random
import numpy as np
from PIL import Image, ImageDraw, ImageOps
from cast_atlas import bake_cast
from pack_texture import pack, write_array
from paving_art import stone_tile
from scene_details import effect_masks, waymarks
from sky_art import SKY_COLORS, MIST, RIVER, gradient_colors, water_colors
root=Path(__file__).resolve().parents[1]
if not (root/'core.hpp').exists():root=Path(__file__).resolve().parent

def material_samples(path):
 with Image.open(root/'resources'/path) as sheet:
  w,h=sheet.width//2,sheet.height//2
  samples=[]
  for x,y in ((0,0),(w,0),(0,h),(w,h)):
   patch=sheet.crop((x+3,y+3,x+w-3,y+h-3)).convert('RGB')
   samples.append(patch.resize((64,64),Image.Resampling.LANCZOS))
  return samples

cloth,leather,basalt,jade=material_samples('brand/expedition-materials-source.png')
masonry=dict(zip((10,4,6,11),material_samples('valley/masonry-source.png')))
masonry[7]=Image.open(root/'resources/valley/guardian-stone-source.png').convert('RGB').resize((64,64),Image.Resampling.LANCZOS)
stone_relief=list(ImageOps.autocontrast(basalt.convert('L'),cutoff=2).getdata())
jade_relief=list(ImageOps.autocontrast(jade.convert('L'),cutoff=2).getdata())
colors=[0]*256
ramps=[((47,62,61),(198,195,171)),((12,48,41),(169,191,72)),((55,34,25),(180,126,70)),((27,68,64),(137,175,141))]
for tile,(low,high) in enumerate(ramps):
 for i in range(48):
  rgb=[round(l+(h-l)*i/47)for l,h in zip(low,high)]
  colors[16+tile*48+i]=(rgb[0]>>3)<<11|(rgb[1]>>2)<<5|(rgb[2]>>3)
for offset,low,high in [(224,(94,65,27),(239,201,116)),(240,(104,85,61),(199,178,133))]:
 for i in range(16):
  rgb=[round(l+(h-l)*i/15)for l,h in zip(low,high)];colors[offset+i]=(rgb[0]>>3)<<11|(rgb[1]>>2)<<5|(rgb[2]>>3)
for i, color in [*enumerate(SKY_COLORS, 2), *gradient_colors(), *water_colors()]:
 colors[i]=((color>>19)&31)<<11 | ((color>>10)&63)<<5 | ((color>>3)&31)
colors[1]=65535;pixels=[0]*(256*256)

def ramp_index(low,steps,value,stride=2):
 return low+stride*max(0,min(steps-1,round(value*(steps-1))))

def timber_texel(red,green,blue):
 luma=.30*red+.59*green+.11*blue
 if green>red*.53 and red>85:return ramp_index(224,16,(luma-50)/182,1)
 return ramp_index(112,24,(luma-12)/115)

relief_tiles={4:.45,6:.43,7:.42,10:.54}
for tile in range(12):
 if tile in relief_tiles:continue
 if tile==11:
  for offset,color in enumerate(masonry[tile].getdata()):
   row,column=divmod(offset,64)
   pixels[(tile//4*64+row)*256+tile%4*64+column]=timber_texel(*color)
  continue
 rng=random.Random(0x52454c49+tile*277)
 for y in range(64):
  for x in range(64):
   noise=rng.uniform(-1.25,1.25);edge=min(x,y,63-x,63-y);r=math.hypot(x-31.5,y-31.5);a=math.atan2(y-31.5,x-31.5)
   value=30+noise+math.sin(x*.17+y*.13)*.8;palette_tile=0;direct=None
   if tile in (0,1,5):
    # Broad bevel, a thin recessed joint and quiet honed stone grain.
    if edge<1:value=7
    elif edge<3:value=39 if x+y<64 else 20
    if x>46 and 5<y<24 and abs(x-(52+2*math.sin(y*.26)))<.7:value=16
    if edge>3:
     # Offset masonry courses with a recessed joint and a sunlit upper lip.
     course=y//22
     seam=(x+course*19)%41
     chipped=math.sin(x*.38+math.sin(y*.41))*math.cos(y*.74)
     value+=2.4*math.sin(x*.12+y*.18)+1.6*chipped
     if tile in (0,1) and (y%22==0 or seam==0):value-=13
     elif tile in (0,1) and (y%22==1 or seam==1):value+=5
    if tile==1 and ((x<18 and y<15+3*math.sin(x*.4)) or (x>51 and y>50)):
     palette_tile=1;value=20+6*math.sin(x*.3)*math.cos(y*.27)+noise
    if tile==5:
     value-=6
     if edge>8 and (abs(x-31.5)<1 or abs(y-31.5)<1):value-=5
     if (8<x<15 or 49<x<56) and (8<y<15 or 49<y<56):palette_tile=3;value=30+noise
   elif tile==2:
    # Furrowed bark, with winding ridges and an eye around a broken twig.
    palette_tile=2
    grain=x+.09*y+2.8*math.sin(y*.10+x*.14)+1.8*math.cos(y*.064-x*.19)
    furrow=(1+math.cos(grain*.79))*.5
    knot=math.hypot((x-36)*1.35,(y-33)*.54)
    value=26-16*furrow**4+5*math.sin(grain*1.57)+noise
    value+=5*math.cos(knot*1.6)*math.exp(-knot/10)
   elif tile==8:
    # A feather palm leaf. Transparent spaces between pinnae survive the
    # smaller mip levels; the midrib connects the root and tip in both.
    t=y/63
    center=31.5+1.1*math.sin(t*math.pi)
    dx=x-center
    breadth=29*math.sin(math.pi*(.03+.94*t))**.8
    along=y-.54*abs(dx)-.005*dx*dx
    phase=(along+(1.6 if dx>0 else 0))%6.6
    blade=abs(dx)<breadth and phase<5.4-2.1*(abs(dx)/max(1,breadth))
    direct=0
    if blade:
     direct=64+2*max(1,min(22,round(8+6*(dx<0)+.34*phase+3*math.sin(along*.17)+2*t)))
    if abs(dx)<1.35-.65*t:direct=102
   elif tile==9:
    palette_tile=2
    ring_y=(y+2.1*math.sin(x*.085))%16
    value=14+17*math.sin((x+.5)/64*math.pi)+3*math.sin(x*.42)+noise+4*(ring_y<3)-6*(ring_y<1.3)
   else:
    palette_tile=3;value=26+noise
    if 22<r<25 or 26<r<28:direct=231+round(2*math.cos(a+.6))
    if 17<r<20 and math.cos(12*a)>.25:direct=232
    diamond=abs(x-31.5)+abs(y-31.5)
    if 10<diamond<14:direct=237 if x+y<63 else 228
    if diamond<8:direct=188 if y>30 else 198
    if r>28:value-=6
   if direct is None:
    if tile in (0,1,5):value+=(stone_relief[y*64+x]-128)/12
    if tile==3:value+=(jade_relief[y*64+x]-128)/9
   value=max(0,min(47,round(value)));px=x+(tile%4)*64;py=y+(tile//4)*64
   pixels[py*256+px]=direct if direct is not None else 16+48*palette_tile+(value & ~1)
# Box-filter in RGB space. Quantize back to colors used by the source tile,
# since averaging atlas indices would mix unrelated palette ramps.
def channels(c):
 return ((c>>11)*255//31,((c>>5)&63)*255//63,(c&31)*255//31)

rgb565=[channels(c) for c in colors]
atlas=np.asarray(pixels,dtype=np.uint8).reshape(256,256)
for tile in range(12):
 ox,oy=tile%4*64,tile//4*64
 if tile in relief_tiles:
  sample=np.asarray(masonry[tile], dtype=float)
  red,green,blue=sample.transpose(2,0,1)
  moss=(tile==10)&(green>blue*1.4)&(green>red*.93)
  brass=(tile==7)&(red>green*1.08)&(green>blue*1.55)&(red>100)
  eyes=(tile==7)&(green>red*1.5)&(blue>red*1.4)&(green>75)
  for size,tx,ty in [(64,ox,oy),(32,tile%8*32,192+tile//8*32),(16,128+tile%8*16,224+tile//8*16)]:
   step=64//size
   result=stone_tile(sample@[.30,.59,.11],moss,step,relief_tiles[tile],brass)
   if tile==7:
    luminous=eyes.reshape(size,step,size,step).mean(axis=(1,3))>.32
    intensity=green.reshape(size,step,size,step).mean(axis=(1,3))
    result[luminous]=253+np.clip((intensity[luminous]-75)//65,0,2).astype(np.uint8)
    if size==16:
     base=(result.astype(int)-1)%28
     miniature=np.where(result>=253,202,np.where(base>=25,226+6*(base-25),16+2*((23*base+9)//19)))
   atlas[ty:ty+size,tx:tx+size]=result
  continue
 source=[[pixels[(oy+y)*256+ox+x] for x in range(64)] for y in range(64)]
 candidates=sorted({index for row in source for index in row})
 for size in (32,16):
  tx=(tile%8)*size+(128 if size==16 else 0)
  ty=(192 if size==32 else 224)+(tile//8)*size
  step=64//size
  for y in range(size):
   for x in range(size):
    indices=[source[y*step+j][x*step+i] for j in range(step) for i in range(step)]
    if tile==8:
     opaque=[v for v in indices if v]
     if len(opaque)*2 < len(indices):
      atlas[ty+y,tx+x]=0
      continue
     indices=opaque
    block=[rgb565[v] for v in indices]
    avg=tuple(sum(c[k] for c in block)//len(block) for k in range(3))
    atlas[ty+y,tx+x]=min(candidates,key=lambda n:sum((a-b)**2 for a,b in zip(rgb565[n],avg)))
atlas[240:,192:]=waymarks()
pixels=atlas.tobytes()
p=root/'material_data.hpp'
with p.open('w')as f:
 f.write('// Generated by tools/build_materials.py; original MIT-licensed artwork.\n#pragma once\n#include <cstdint>\nnamespace relic::materials {\n')
 for name,values in [('mist', MIST), ('river', RIVER)]:
  f.write(f'inline constexpr uint32_t {name}[3]={{'+','.join(map(hex,values))+'};\n')
 f.write('inline constexpr uint16_t palette[256]={'+','.join(map(str,colors))+'};\n')
 write_array(f,'atlas',pack(pixels))
 f.write('}\n')
# Four object faces share a separate atlas so they can keep their aspect
# ratio on the model. Each tile also has two box-filtered distance levels.
prop_pixels = bytearray(256*128)
for tile in range(4):
 for y in range(64):
  for x in range(64):
   u,v=(x-31.5)/31.5,(y-31.5)/31.5
   radius=math.hypot(u,v)
   if tile==0:  # Hammered coin with a square central stamp and a milled edge.
    idx=233+round(2*(-u-v)+math.sin(x*.75)*.6)
    if radius>.82:idx=226 if radius>.94 else 238
    if .71<radius<.77:idx=230
    if .83<radius<.94 and math.cos(24*math.atan2(v,u))>.6:idx=232
    if .35<abs(u)+abs(v)<.49:idx=226
    if abs(u)+abs(v)<.24:idx=224 if u+v>.03 else 239
   elif tile==1:  # Jade escutcheon, brass outline and central ridge.
    idx=170 if u<0 else 178
    contour=max(abs(u)-.67,abs(u)*.75+v-.78,-v-.7)
    if -.13<contour<.02:idx=235
    if contour>=.02:idx=162
    if abs(u)<.07 and -.53<v<.59:idx=198
   elif tile==2:  # Horseshoe magnet, with distinct pole shoes.
    idx=164
    horseshoe=(v>=0 and .35<radius<.72) or (v<0 and v>-.69 and .35<abs(u)<.72)
    if horseshoe:idx=(239 if v<-.39 else 228+round(4*(1-u)))
   else:  # One enamel inset signals the low clearance.
    idx=168 if radius<.86 else 226 if radius<.95 else 132
    if .76<radius<.83:idx=182
    if abs(u)<.55 and abs(v-(.28-.72*abs(u)))<.105:idx=238
   prop_pixels[y*256+tile*64+x]=idx
 for size in (32,16):
  step=64//size
  for y in range(size):
   for x in range(size):
    block=[prop_pixels[(y*step+j)*256+tile*64+x*step+i] for j in range(step) for i in range(step)]
    avg=[sum(rgb565[c][k] for c in block)/len(block) for k in range(3)]
    prop_pixels[(64+y)*256+(128 if size==16 else 0)+tile*size+x]=min(sorted(set(block)),key=lambda c:sum((a-b)**2 for a,b in zip(rgb565[c],avg)))
# Hanging ornaments share the unused band below the item mipmaps.
for biome in range(3):
 ornament=Image.new('L',(32,32),0)
 brush=ImageDraw.Draw(ornament)
 if biome==0:
  for k,stem in enumerate([[(2,0),(5,5),(16,9),(23,6),(28,0)],
                           [(7,0),(9,8),(7,16),(11,26),(10,31)],
                           [(23,0),(20,9),(23,15),(20,22)]]):
   brush.line(stem,fill=132,width=2)
   for j,(x,y) in enumerate(stem[1:-1]):
    for sign in (-1,1):
     yy=y+(2 if sign<0 else -1)
     brush.polygon([(x,yy),(x+4*sign,yy-1),(x+6*sign,yy+4),(x+2*sign,yy+3)],
                   fill=80+4*((k+j+(sign>0))%5))
 else:
  dark,mid,light=(124,138,150) if biome==1 else (166,180,194)
  brush.polygon([(6,2),(26,2),(25,20),(23,27),(21,23),(17,31),(14,25),
                 (11,28),(10,20),(6,18)],fill=mid)
  brush.polygon([(7,3),(12,3),(11,15),(14,25),(10,20)],fill=dark)
  brush.line([(24,3),(23,17),(21,22)],fill=light,width=2)
  brush.line([(10,9),(16,14),(22,9)],fill=230,width=2)
  brush.line([(11,14),(16,18),(21,14)],fill=light)
  brush.line([(3,1),(28,1)],fill=234,width=2)
 art=ornament.tobytes()
 for y in range(32):
  begin=(96+y)*256+biome*32
  prop_pixels[begin:begin+32]=art[y*32:(y+1)*32]
# Quantize inventory and HUD art to the shared scene palette.
ink=[i for i in range(2,256) if i not in range(208,224)]
for name,tx,width in [('jade-seal',96,32),('hud-plaque',128,96)]:
 source=Image.open(root/'resources/ui'/f'{name}.png').convert('RGB').resize((width,32),Image.Resampling.LANCZOS)
 for y in range(32):
  for x in range(width):
   pixel=source.getpixel((x,y))
   idx=0 if name=='jade-seal' and max(pixel)<32 else min(ink,key=lambda i:sum((v-u)**2 for v,u in zip(rgb565[i],pixel)))
   prop_pixels[(96+y)*256+tx+x]=idx

def undergrowth(sheet,biome):
 size=sheet.height
 assert sheet.width==3*size
 patch=sheet.crop((biome*size,0,(biome+1)*size,size))
 card=bytearray(32*32)
 for offset,(red,green,blue,alpha) in enumerate(patch.resize((32,32),Image.Resampling.LANCZOS).getdata()):
  if alpha<104:continue
  luma=.30*red+.59*green+.11*blue
  if (biome==0 and red>green*1.15) or (biome==1 and luma>109):
   card[offset]=ramp_index(224,16,luma/200,1)
  elif biome==2 and green>194:
   card[offset]=1 if red>142 else 5 if green>222 else 4
  else:card[offset]=ramp_index(64+48*biome,24,(luma-20)/148)
 return card

understory=Image.open(root/'resources/valley/understory-source.png').convert('RGBA')
for biome,(origin_x,origin_y) in enumerate(((192,64),(224,64),(224,96))):
 foliage=undergrowth(understory,biome)
 for row in range(32):
  offset=(origin_y+row)*256+origin_x
  prop_pixels[offset:offset+32]=foliage[row*32:row*32+32]

# Reserve the first 16 texels for single-color mesh clients in the shared slot.
# Sample each swatch independently to avoid filtering across garment boundaries.
actor_colors=[0x364967,0xd6a57d,0xa2885a,0xb77e5b,0x4d6783,0x6a4832,0x9c6743,0x795238,
              0x2b342f,0x4d3328,0xc8a36c,0xe8c378,0x283548,0x762d29,0xaf7b4c,0x915e45]
actor_palette=list(rgb565)
for i,color in enumerate(actor_colors):actor_palette[208+i]=((color>>16)&255,(color>>8)&255,color&255)

with p.open('a') as f:
 f.write('namespace relic::materials {\n')
 write_array(f,'props',pack(prop_pixels))
 # Square title art for direct-render menus. The lower quarter holds the
 # transparent wordmark so it keeps its proportions at every screen size.
 scene=ImageOps.fit(Image.open(root/'resources/brand/title-background-source.png').convert('RGB'),(192,192))
 logo=Image.open(root/'resources/ui/title-logo.png').convert('RGBA')
 logo=logo.crop(logo.getchannel('A').getbbox())
 logo.thumbnail((188,60),Image.Resampling.LANCZOS)
 sheet=Image.new('RGBA',(192,256));sheet.paste(scene,(0,0));sheet.paste(logo,((192-logo.width)//2,192+(64-logo.height)//2))
 # Reuse neutral, brass and jungle colours from the gameplay palette.
 lut=Image.new('P',(1,1))
 lut.putpalette([c for i in range(256) for c in rgb565[i if i in ink else 16]])
 indexed=bytearray(sheet.convert('RGB').quantize(palette=lut,dither=Image.Dither.FLOYDSTEINBERG).tobytes())
 for i,alpha in enumerate(sheet.getchannel('A').getdata()):
  if alpha<100:indexed[i]=0
  elif indexed[i] not in ink:indexed[i]=16
 write_array(f,'sanctum',pack(indexed))
 f.write('inline constexpr uint32_t actor_colors[16]={'+','.join(map(hex,actor_colors))+'};\n')
 bake_cast(f,actor_palette,cloth,leather)
 f.write('}\n')
print(p)

trees=Image.new('L',(256,96),0)
# Store each canopy as a cutout in the existing indexed texture. Resolve
# coverage after filtering so pale matte edges cannot become bright leaves.
canopies=Image.open(root/'resources/valley/canopies-source.png').convert('RGBA')
span=canopies.width//2
for xoff,start in ((0,0),(64,span)):
 crown=canopies.crop((start+4,0,start+span-4,canopies.height))
 crown=crown.crop(crown.getchannel('A').getbbox())
 crown=crown.resize((64,96),Image.Resampling.LANCZOS)
 tile=Image.new('L',crown.size)
 for y in range(96):
  for x in range(64):
   r,g,b,a=crown.getpixel((x,y))
   if a<102:continue
   light=max(0,min(23,round((.30*r+.59*g+.11*b-21)/7.4+2.4-4.6*y/95)))
   index=64+2*light
   if r>g*1.16 and r>b*1.4:index=224+light//2 if g>90 else 118+2*light
   tile.putpixel((x,y),index)
 trees.paste(tile,(xoff,0))
# Broken bedding planes and lichen veins give the cliff a readable vertical
# scale. The terrace uses the same mineral ground with an open moss cover.
for y in range(64):
 for x in range(64):
  grain=math.sin(.56*x+.18*y)*math.cos(.35*y)+.55*math.sin(.82*x-.41*y)
  fold=y+2.7*math.sin(x*.09)+1.8*math.sin(.15*x+.04*y)
  seam=fold%15.4
  fissure=(x+.15*y+2.2*math.sin(y*.10))%26.7
  detail=(stone_relief[y*64+x]-128)/16
  shade=22+4.2*math.sin(fold*.21)+grain+detail
  if seam<1.3:shade-=9
  elif seam<2.8:shade+=5
  if fissure<1 and seam>7:shade-=6
  color=16+2*max(1,min(22,round(shade/2)))
  moss=math.sin(.11*x+.085*y)+math.cos(.145*y-.07*x)
  tendril=math.sin(x*.48+.7*math.sin(y*.32))
  if y<5+2.6*moss+14*max(tendril,0)**9+grain:color=82+2*round(2*moss+grain+.48*detail)
  trees.putpixel((128+x,y),color)
  top=80+2*round(2.2*moss+grain+.52*detail)
  if moss+.12*detail < -.78:top=34+2*round(1.4*grain+2*moss+.54*detail)
  trees.putpixel((192+x,y),top)
cliff=np.asarray(trees.crop((128,0,192,64)))
rock_luma=np.array(rgb565)[cliff]@[.30,.59,.11]
trees.paste(Image.fromarray(stone_tile(rock_luma,cliff>=64,1,.42)),(128,0))
# Small distant wayside props share the unused strip below the rock textures.
for prop in range(4):
 card=Image.new('L',(32,32),0);brush=ImageDraw.Draw(card)
 if prop<2:
  brush.rectangle((13,12,18,31),fill=36);brush.rectangle((14,13,15,31),fill=46)
  brush.polygon([(8,10),(24,10),(20,15),(12,15)],fill=138)
  brush.line([(8,10),(24,10)],fill=236,width=2)
  brush.polygon([(12,9),(13,5),(16,0),(17,5),(19,3),(21,9)],fill=232 if prop==0 else 188)
  brush.polygon([(15,9),(16,4),(18,9)],fill=238 if prop==0 else 200)
 elif prop==2:
  brush.rectangle((6,28,25,31),fill=36);brush.rectangle((10,14,21,28),fill=44)
  brush.rectangle((5,2,26,4),fill=54)
  card.paste(Image.fromarray(miniature.astype(np.uint8)).resize((16,12),Image.Resampling.NEAREST),(8,5))
  brush.rectangle((13,18,18,22),fill=180)
 else:
  brush.rectangle((4,28,27,31),fill=38);brush.rectangle((10,3,21,28),fill=48)
  brush.rectangle((11,4,13,28),fill=58);brush.rectangle((18,4,20,28),fill=38)
  brush.polygon([(5,3),(7,1),(18,2),(24,0),(26,4),(5,5)],fill=56)
 trees.paste(card,(128+32*prop,64))
with p.open('a') as f:
 f.write('namespace relic::materials {\n')
 write_array(f,'treetops',pack(trees.tobytes()+effect_masks()))
 f.write('}\n')
