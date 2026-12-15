#!/usr/bin/env python3
"""Compile native character grids, terrain and tools into RGB565 horizontal spans."""
from pathlib import Path
from PIL import Image, ImageDraw
from farmer_pixels import farmer
from villager_pixels import villager
from valley_sprites import valley_sprites
from harvest_pixels import palette as harvest_palette, pixel_art
import json
import hashlib
import colorsys
import math

ROOT=Path(__file__).resolve().parents[1]
SOURCE=ROOT/'art/world-v2'

def native(image,size):
    image=image.convert('RGBA')
    mask=image.getchannel('A').point(lambda a:255 if a>=160 else 0)
    bounds=mask.getbbox()
    assert bounds,'empty source sprite'
    return image.crop(bounds).resize(size,Image.Resampling.NEAREST)

def watering_frames(out,output,harvest):
    # A can turns in depth. Keep the handle upright in the two foreshortened
    # views and register the water to the outer edge of the brass rose.
    # Each pose records (size, handle, outlet) on the original pixel grid.
    poses={'hand': ((16,13),(6,1),(15,3)), 'tilt': ((16,14),(6,1),(15,5)),
           'pour': ((16,14),(6,1),(15,8)),
           'north': ((11,13),(5,6),(5,0)), 'south': ((11,13),(5,1),(5,12))}
    for mirrored in (False,True):
        frames=[]
        for angle in range(16):
            turn=(-angle if mirrored else angle)%16
            name={0:'north',3:'tilt',4:'pour',8:'south'}.get(turn,'hand')
            size,grip,tip=poses[name]
            key='held_can0_'+('mirror_' if mirrored else '')+name
            sign=-1 if mirrored else 1
            if key not in output:
                pose=Image.new('RGBA',(44,44))
                image=pixel_art('can_'+name,size,harvest)
                left=grip[0]
                if mirrored:
                    image=image.transpose(Image.Transpose.FLIP_LEFT_RIGHT)
                    left=size[0]-1-left
                pose.paste(image,(22-left,22-grip[1]))
                output[key]=compile_sprite(out,key,pose)
            tx,ty=sign*(tip[0]-grip[0]),tip[1]-grip[1]
            fx,fy=round(16*math.sin(angle*math.pi/8)),round(-16*math.cos(angle*math.pi/8))
            frames.append(f'{{&{key},{tx},{ty},0,0,{fx},{fy}}}')
        label='held_can0_'+('mirrors' if mirrored else 'frames')
        out.write(f'inline constexpr HeldFrame {label}[]={{'+','.join(frames)+'};\n')

def held_tool(name,grade):
    canvas=Image.new('RGBA',(44,44))

    metal=[
        ('454453','68758a','a3b5c6','fff6dc'),
        ('693b37','ad5832','ee9650','ffe29a'),
        ('39495f','7794b4','cedeeb','fffef0'),
    ][grade]
    colors=dict(zip('dsbh',metal))
    colors.update({'#':'40232a','w':'934325','o':'d87532','l':'ffbb5c',
                   'g':'ed9f19','y':'ffec88','r':'bd4124'})
    def stamp(left,top,rows):
        for row,line in enumerate(rows):
            for column,symbol in enumerate(line):
                if symbol!='.':
                    value=bytes.fromhex(colors[symbol])
                    canvas.putpixel((left+column,top+row),(*value,255))
    if name=='rod':
        stamp(20,2,[
            '........##','.....##ly#','....#lo##','...#lg#','...#ow#',
            '..#lo#','..#ow#','..#yg#','..#ow#','.#lo#',
            '.#ow#','.#ro#','.#yg#','.#ow###','.#w#hbhd',
            '.#o#bggd','.#w#sggd','.#g#dsd','.#yo##','.#ow#',
            '.#ow#','.#ow#','.#ww#','..##'])
        return canvas,(29,2),(23,16),(0,-16)
    if name=='axe':
        stamp(17,12,[
            '........ddd..ddd','.......dhbbddbbhd','.......dbssbbbbbhd',
            '......ddssdssbbbbd','.......dddsssssbbh','.......#ygdsssssbh',
            '......#ygw#dsssbbh','.....#low#..dsbbhd','.....#ow#....dhhd',
            '....#low#.....dd','...#low#','...#ow#','..#low#','..#ww#',
            '...##'])
        return canvas,(34,17),(25,18),(16,0)
    if name=='pick':
        # The shaft passes through the centre of the arched head. The
        # ferrule, end cap and both grips share column 22 at every grade.
        stamp(13,5,[
            '........###........',
            '.....ddd#o#ddd.....',
            '...ddhbbhhhbbhdd...',
            '..dhbbbsdbdsbbbhd..',
            '.dhbssddbsbddssbbd.',
            'dbsddd.#dyd#.dddssd',
            'dsd....#ygy#....dsd',
            'dd......#l#......dd'])
        stamp(21,13,['#lo#','#ow#','#lo#','#lo#','#ow#','#ow#',
                     '#yg#','#ow#','#lo#','#lo#','#ow#','#ww#','.##'])
        return canvas,(31,12),(22,16),(6,-15)
    stamp(20,9,[
        '..dddddddddd','.dhhhhhhhhbd','.dbbbbbbbbsd','..dsssssddd',
        '...dbsdd','...dbsd','...#yg#','...#gw#','..#lo#',
        '..#ow#','..#ow#','..#yg#','.#lo#','.#ow#','.#ow#',
        '.#ww#','..##'])
    return canvas,(29,9),(24,17),(0,-16)

def rgb565(r,g,b):return ((r&248)<<8)|((g&252)<<3)|(b>>3)

def grade_sprite(im,name):
    """Bound saturation and palette size offline; preserve the authored alpha."""
    foliage=name in ('oak','oak_summer') or name.startswith(('birch','pine','orchard','clover','daisies','herbs'))
    character=name.startswith(('south','north','east','west','villager','female_'))
    pixels=im.load();graded=Image.new('RGBA',im.size);target=graded.load();opaque=[]
    for y in range(im.height):
        for x in range(im.width):
            r,g,b,a=pixels[x,y]
            if a<160:continue
            h,s,v=colorsys.rgb_to_hsv(r/255,g/255,b/255)
            if foliage and 45/360<=h<=155/360:
                h+=(96/360-h)*.55
                s*=.90;v=min(.94,v*.99+.006)
            else:
                s*=.97 if character else .93
                v=min(.98,v*.99+.004)
            rr,gg,bb=(round(c*255)for c in colorsys.hsv_to_rgb(h,s,v))
            # Warm title-illustration light: cream highlights, amber/olive
            # shadows. Preserve blue tools, denim and water as cool accents.
            light=(rr+gg+bb)/765
            rr=min(255,round(rr*1.025+2));gg=min(255,round(gg*1.005+1))
            bb=round(bb*(.92 if light>.55 else .96))
            target[x,y]=(rr,gg,bb,255);opaque.append((rr,gg,bb))
    # The actors already have a shared, hand-picked palette. Quantizing the
    # four views independently can shift the skin and hair when turning.
    if character:return graded
    count=40 if name in ('cottage','ranch_shed') else 24
    samples=Image.new('RGB',(len(opaque),1));samples.putdata(opaque)
    palette=samples.quantize(colors=count,method=Image.Quantize.MEDIANCUT,dither=Image.Dither.NONE)
    mapped=graded.convert('RGB').quantize(palette=palette,dither=Image.Dither.NONE).convert('RGB')
    mapped.putalpha(graded.getchannel('A'))
    return mapped

def contact_profile(im,name):
    """Compile local ground contact once, following the opaque base contour.

    Character contact comes only from the planted boot on row 29. A lifted
    boot must not drag a dark contact shadow into the air. A faint, shallow
    footprint stays centred beneath the body throughout the gait.
    """
    character=name.startswith(('south','north','east','west','villager','female_'))
    if name.startswith('held_'):return (22,22),[]
    bases={
        'oak':(27,64,55), 'oak_summer':(27,64,55),
        'oak_fall':(27,64,55), 'oak_winter':(27,64,55),
        'cottage':(48,88,72), 'rocks':(11,18,12), 'grass':(9,20,17),
        'chest':(12,21,14), 'mine_chest':(12,21,14), 'well':(16,33,27), 'board':(13,30,28),
        'ranch_shed':(31,49,47), 'cattails':(9,19,16), 'jetty':(24,16,25),
        'sprinkler':(8,18,15),
    }
    base=(12,30,29) if character else bases.get(name)
    if name.startswith(('grove_', 'vein_')):
        base=(36 if name=='grove_willow' else im.width//2,im.height,im.height-4)
    if name.startswith('plant_'):
        base=(im.width//2,im.height,im.height-2)
    if base is None and name.startswith(('oak_','birch','pine','orchard','rock_','clover','daisies','herbs','tree_seed','tree_stump')):
        base=(im.width//2,im.height,max(0,im.height-(8 if im.height>=30 and name.startswith(('oak_','birch','pine','orchard')) else 3)))
    if base is None:return (0,0),[]
    ax,ay,first=base
    pixels=im.load();points={}
    def mark(x,y,alpha):
        # Opaque source pixels hide their own ground shadow. Removing these
        # offline avoids repeated work and prevents self-darkening.
        if 0<=x<im.width and 0<=y<im.height and pixels[x,y][3]>=160:return
        points[x,y]=max(alpha,points.get((x,y),0))
    if character:
        for y,left,width in [(28,8,8),(29,5,14),(30,8,8)]:
            for x in range(left,left+width):mark(x,y,1)
    for x in range(im.width):
        bottom=next((y for y in range(im.height-1,first-1,-1) if pixels[x,y][3]>=160),None)
        if bottom is None:continue
        mark(x,bottom+1,3 if character else 2)
        mark(x-1,bottom+1,1);mark(x+1,bottom+1,1)
        if not character:mark(x,bottom+2,1)
    spans=[]
    for y in sorted({y for x,y in points}):
        xs=sorted(x for x,yy in points if yy==y);at=0
        while at<len(xs):
            x=xs[at];alpha=points[x,y];end=x+1;at+=1
            while at<len(xs) and xs[at]==end and points[xs[at],y]==alpha:
                end+=1;at+=1
            assert -128<=x<128 and -128<=y<128
            spans.append((y,x,end-x,alpha))
    assert spans,'grounded sprite has no base'
    return (ax,ay),spans

def compile_rig(out,name,im,runs,colors):
    npc=int(name.split('_')[1]) if name.startswith('villager_') else -1
    direction=name.removeprefix('female_') if npc<0 else ('south','east','north','west')[int(name[-1])]
    # The flared hem stays on the torso. Only the boots travel below it.
    skirt=npc in (0,3)
    hip=27 if skirt else 23
    # Bind the neutral standing artwork to four independent limbs. Parts
    # reference the original RGB565 pixel array; no PNGs or runtime masks.
    assert im.size==(24,32), (name,im.size)
    side=direction in ('east','west')
    # Parts may overlap. Each has its own source offsets so a raised hand
    # reveals fabric instead of either a transparent notch or another hand.
    parts={key:{} for key in ('body','arm0','arm1','leg0','leg1')}
    def column(x):
        return 23-x if direction=='west' else x
    lookup={}
    for y,x,count,offset in runs:
        for i in range(count):
            xx=x+i
            lookup[xx,y]=offset+i
            # The grids all use the same seams, including indigo sleeves.
            # The far arm and leg are mirrored in depth by the compositor.
            arm=None
            if side and 16<=y<=24:
                # On the last row the palm ends before the denim/apron.
                if column(xx)<=(11 if y==24 else 12):arm=0
            elif not side and 16<=y<=23:
                if xx<=8:arm=0
                elif xx>=15:arm=1
            if arm is not None:
                parts['arm'+str(arm)][xx,y]=offset+i
                # Front/back cuff outlines also close the waistband.
                if side or y!=23 or xx not in (8,15):continue
            key='body' if y<hip else 'leg0' if side or xx<12 else 'leg1'
            parts[key][xx,y]=offset+i
    if side:
        # Row 25 is the first complete row below the hand. Continue its
        # outline and fabric up under the wrist, following the hip or flare.
        seam=min(column(x) for x,y in lookup if y==25)
        fabric=parts['body' if skirt else 'leg0']
        for y,left,end in ((23,9,13),(24,8 if skirt else seam,12)):
            for x in range(left,end):
                fabric[column(x),y]=lookup[column(seam+x-left),25]
        parts['arm1']=parts['arm0']
        parts['leg1']=parts['leg0']
    for part,points in parts.items():
        spans=[];rows=[0]
        for y in range(32):
            xx=0
            while xx<24:
                if (xx,y) not in points:xx+=1;continue
                first=xx;off=points[xx,y];xx+=1
                while xx<24 and points.get((xx,y))==off+xx-first:xx+=1
                spans.append((y,first,xx-first,off))
            rows.append(len(spans))
        assert spans and len(spans)<256,(name,part)
        key=name+'_'+part
        out.write(f'inline constexpr Span {key}_spans[]={{'+','.join('{'+','.join(map(str,v))+'}' for v in spans)+'};\n')
        out.write(f'inline constexpr Sprite {key}={{24,32,{len(spans)},{key}_spans,{name}_pixels,12,30,nullptr}};\n')
        if part!='body':
            out.write(f'inline constexpr uint8_t {key}_rows[]={{'+','.join(map(str,rows))+'};\n')
            out.write(f'inline constexpr Bone {key}_bone={{&{key},{key}_rows}};\n')
    # Sample the actual shirt and waistband, avoiding outlines and hands.
    def sample(x,y):
        return colors[lookup[column(x),y]]
    cloth_color=sample(14,22)
    shirt_color=sample(10 if side else 7,17)
    ends=[max(y for x,y in parts['arm'+str(i)]) for i in range(2)]
    out.write(f'inline constexpr Rig {name}_rig={{&{name}_body,{{&{name}_arm0_bone,&{name}_arm1_bone}},{{&{name}_leg0_bone,&{name}_leg1_bone}},{{{ends[0]},{ends[1]}}},{cloth_color},{shirt_color},{str(side).lower()},{hip}}};\n')

def compile_sprite(out,name,im):
    im=grade_sprite(im,name)
    w,h=im.size
    pixels=im.load();colors=[];runs=[]
    # Full-size cave props keep the atlas artwork. The sampled perimeter
    # sometimes lands inside a highlight instead of on its dark outline.
    cave_prop = (name.startswith('vein_') and not name.endswith('_icon')) or name in ('descend','ascend','brazier')
    for y in range(h):
        x=0
        while x<w:
            if pixels[x,y][3]<160:x+=1;continue
            start=x;offset=len(colors)
            while x<w and pixels[x,y][3]>=160:
                color=rgb565(*pixels[x,y][:3])
                if cave_prop and (x==start or x+1==w or y==0 or y+1==h or
                                  pixels[x+1,y][3]<160 or pixels[x,y-1][3]<160 or pixels[x,y+1][3]<160):
                    color=rgb565(190,66,27) if name=='brazier' and y<11 else rgb565(61,37,51)
                colors.append(color)
                x+=1
            runs.append((y,start,x-start,offset))
    out.write(f'inline constexpr uint16_t {name}_pixels[]={{'+','.join(map(str,colors))+'};\n')
    out.write(f'inline constexpr Span {name}_spans[]={{'+','.join('{'+','.join(map(str,r))+'}'for r in runs)+'};\n')
    if name in ('south','east','north','west') or name.startswith(('villager_','female_')):compile_rig(out,name,im,runs,colors)
    anchor,contact=contact_profile(im,name)
    shadow='nullptr'
    if contact:
        out.write(f'inline constexpr ShadowSpan {name}_shadow_spans[]={{'+','.join('{'+','.join(map(str,r))+'}'for r in contact)+'};\n')
        out.write(f'inline constexpr Shadow {name}_shadow={{{len(contact)},{name}_shadow_spans}};\n')
        shadow='&'+name+'_shadow'
    out.write(f'inline constexpr Sprite {name}={{{w},{h},{len(runs)},{name}_spans,{name}_pixels,{anchor[0]},{anchor[1]},{shadow}}};\n')
    return dict(width=w,height=h,opaque_pixels=len(colors),spans=len(runs),colors=len(set(colors)),ground_anchor=anchor,contact_spans=len(contact))

def main():
    output={}
    trees={}
    with (ROOT/'sprites.hpp').open('w')as out:
        out.write('// Compiled original character art and authored tool pixels by tools/build_sprites.py.\n#pragma once\n#include "pixel_sprite.hpp"\nnamespace sprites {\n')
        for name,size in [('oak',(54,64)),('cottage',(96,88))]:
            im=native(Image.open(SOURCE/(name+'.png')),size)
            output[name]=compile_sprite(out,name,im)
            if name=='oak':
                trees[name]=im
                for season in ['summer','fall','winter']:
                    variant=im.copy();px=variant.load()
                    for y in range(im.height):
                        for x in range(im.width):
                            r,g,b,a=px[x,y]
                            if a<160 or g<r*.86 or g<b*1.1:continue
                            lum=(r*3+g*6+b)//10
                            if season=='summer':r,g,b=int(r*.86),min(255,int(g*.96)),min(255,int(b*1.15))
                            elif season=='fall':r,g,b=min(255,int(lum*1.25+28)),int(lum*.77+18),int(lum*.29+12)
                            else:r,g,b=min(255,int(lum*.8+65)),min(255,int(lum*.8+78)),min(255,int(lum*.75+76))
                            px[x,y]=(r,g,b,a)
                    output['oak_'+season]=compile_sprite(out,'oak_'+season,variant)
                    trees['oak_'+season]=variant
        # Only neutral art is stored. All walking and idle frames are posed
        # on this exact grid in gait.hpp, including the equipped variants.
        for col,direction in enumerate(('south','east','north','west')):
            output[direction]=compile_sprite(out,direction,farmer(direction))
            for row in range(4):
                name=f'villager_{row}_{col}'
                output[name]=compile_sprite(out,name,villager(row,direction))
        out.write('inline constexpr const Sprite &villager=villager_3_0;\n')
        output['villager']={**output['villager_3_0'],'alias':'villager_3_0'}
        atlas=Image.open(SOURCE/'props.png').convert('RGBA')
        harvest=harvest_palette(Image.open(SOURCE/'harvest-v3.png').convert('RGBA'))
        for key,surface in valley_sprites(SOURCE):
            output[key]=compile_sprite(out,key,surface)
        pond=Image.open(SOURCE/'pondside.png').convert('RGBA')
        for key,box,size in (
            ('ranch_shed',(32,75,656,525),(63,49)),
            ('chest',(819,194,1121,450),(24,21)),
            ('jetty',(192,681,465,1148),(48,32)),
            ('cattails',(784,709,1094,1054),(18,19))):
            source=pond.crop(box)
            if key=='jetty':
                surface=Image.new('RGBA',size)
                boards=source.transpose(Image.Transpose.ROTATE_90)
                surface.paste(boards.resize((48,22),Image.Resampling.NEAREST),(0,6))
                pen=ImageDraw.Draw(surface)
                for edge in (0,47):
                    pen.line((edge,6,edge,27),fill='#593624')
                for row,shade in [(5,'#663c28'),(6,'#f3be76'),(26,'#91542e'),(27,'#623525')]:
                    pen.line((0,row,47,row),fill=shade)
                post=pond.crop((164,644,239,783)).resize((7,12),Image.Resampling.NEAREST)
                for column in (1,40):
                    for row in (0,20):
                        surface.paste(post,(column,row),post)
            else:
                surface=source.resize(size,Image.Resampling.NEAREST)
            if key=='chest':
                pen=ImageDraw.Draw(surface)
                pen.rectangle((10,9,13,11),fill='#673f23')
                pen.rectangle((11,9,12,10),fill='#edb34b')
                pen.line((9,14,11,16,14,13),fill='#486023',width=2)
                pen.line((12,15,14,13),fill='#9db740')
            output[key]=compile_sprite(out,key,surface)
        for kind,(young,ripe) in enumerate([((11,10),(13,14)),((12,11),(14,14)),
                                              ((12,14),(14,17)),((13,10),(15,13))]):
            for stage,size in enumerate([young,ripe]):
                key=f'plant_{kind}_{stage}'
                output[key]=compile_sprite(out,key,pixel_art(key,size,harvest))
        props=[('hoe',(20,20)),('axe',(19,21)),('pick',(22,21)),('can',(23,21)),('seeds',(16,20)),('rod',(21,25)),('basket',(22,19)),('chest',(24,21)),('rocks',(23,18)),('grass',(18,20)),('well',(32,33)),('board',(27,30)),('logs',(20,17)),('stones',(20,16)),('sprinkler',(16,18)),('fish',(22,15))]
        for i,(name,size)in enumerate(props):
            col,row=i%4,i//4
            cell=atlas.crop((col*atlas.width//4,row*atlas.height//4,(col+1)*atlas.width//4,(row+1)*atlas.height//4))
            if name=='chest':
                output['mine_chest']=compile_sprite(out,'mine_chest',pixel_art(name,size,harvest))
                continue
            im=pixel_art(name,size,harvest) if i<7 else native(cell,size)
            output[name]=compile_sprite(out,name,im)
            if name=='seeds':output['seed_handbag']=compile_sprite(out,'seed_handbag',pixel_art('seed_handbag',(10,11),harvest))
            if name=='can':
                watering_frames(out,output,harvest)
            if name in ('hoe','axe','pick','rod'):
                # All tools use the same real grip (22,22), with angle 0
                # pointing north. Runtime never guesses an atlas-specific axis.
                for grade in range(3 if name in ('axe','pick') else 1):
                    canvas,tip,second,face=held_tool(name,grade)
                    for mirror in (False,True):
                        keys=[];geometry=[]
                        for angle in range(16):
                            a=(-angle if mirror else angle)*math.pi/8
                            pose=canvas.rotate(-a*180/math.pi,resample=Image.Resampling.NEAREST,center=(22.5,22.5))
                            if mirror:
                                flipped=pose.transpose(Image.Transpose.FLIP_LEFT_RIGHT)
                                pose=Image.new('RGBA',(44,44));pose.paste(flipped,(1,0))
                            def point(px,py):
                                dx,dy=px-22,py-22
                                x=round(dx*math.cos(a)-dy*math.sin(a));y=round(dx*math.sin(a)+dy*math.cos(a))
                                return (-x if mirror else x),y
                            tx,ty=point(*tip);sx,sy=point(*second)
                            fx,fy=point(22+face[0],22+face[1])
                            key=f'held_{name}{grade}_{"mirror_" if mirror else ""}{angle}'
                            output[key]=compile_sprite(out,key,pose);keys.append(key)
                            geometry.append((tx,ty,sx,sy,fx,fy))
                        label=f'held_{name}{grade}_{"mirrors" if mirror else "frames"}'
                        out.write(f'inline constexpr HeldFrame {label}[]={{'+','.join('{&'+key+','+','.join(map(str,g))+'}' for key,g in zip(keys,geometry))+'};\n')
        scenery=Image.open(SOURCE/'scenery-v1.png').convert('RGBA')
        bands=[(0,525),(550,850),(875,1190)]
        assets=[('birch',(40,64)),('pine',(44,64)),('orchard',(54,60)),
                ('rock_granite',(24,18)),('rock_slate',(23,22)),('rock_weathered',(24,17)),
                ('clover',(20,12)),('daisies',(20,22)),('herbs',(20,20))]
        for i,(name,size) in enumerate(assets):
            col,row=i%3,i//3
            y0,y1=bands[row]
            im=native(scenery.crop((col*scenery.width//3,y0,(col+1)*scenery.width//3,y1)),size)
            output[name]=compile_sprite(out,name,im)
            if name in ('birch','pine','orchard'):trees[name]=im
            if name in ('birch','orchard'):
                for season in ('summer','fall','winter'):
                    variant=im.copy();px=variant.load()
                    for y in range(im.height):
                        for x in range(im.width):
                            r,g,b,a=px[x,y]
                            if a<160 or g<r*.86 or g<b*1.1:continue
                            lum=(r*3+g*6+b)//10
                            if season=='summer':r,g,b=int(r*.86),min(255,int(g*.96)),min(255,int(b*1.15))
                            elif season=='fall':r,g,b=min(255,int(lum*1.25+28)),int(lum*.77+18),int(lum*.29+12)
                            else:r,g,b=min(255,int(lum*.8+65)),min(255,int(lum*.8+78)),min(255,int(lum*.75+76))
                            px[x,y]=(r,g,b,a)
                    output[name+'_'+season]=compile_sprite(out,name+'_'+season,variant)
                    trees[name+'_'+season]=variant
        for name,im in trees.items():
            young=im.resize((max(18,im.width*3//5),im.height*3//5),Image.Resampling.NEAREST)
            output[name+'_young']=compile_sprite(out,name+'_young',young)
        for kind in range(4):
            im=Image.new('RGBA',(12,14));d=ImageDraw.Draw(im)
            d.rectangle((5,6,6,13),fill=(109,77,42,255))
            d.rectangle((4,13,7,13),fill=(114,79,43,255))
            if kind==2:
                for yy,wide in [(2,1),(5,3),(8,4)]:
                    d.polygon([(5,yy),(5-wide,yy+3),(6+wide,yy+3)],fill=(75,112,46,255))
                    d.line((5,yy,5-wide+1,yy+2),fill=(136,160,71,255))
            else:
                d.line((5,9,2,7),fill=(81,113,44,255))
                d.line((6,7,9,5),fill=(81,113,44,255))
                d.polygon([(0,5),(3,5),(4,7),(2,8),(0,7)],fill=(100,137,50,255))
                d.polygon([(7,4),(10,3),(11,5),(9,6),(7,5)],fill=(119,150,59,255))
                d.point((1,5),fill=(160,179,80,255));d.point((9,3),fill=(168,185,89,255))
            output['tree_seed'+str(kind)]=compile_sprite(out,'tree_seed'+str(kind),im)
        im=Image.new('RGBA',(12,8));d=ImageDraw.Draw(im)
        d.rectangle((2,2,9,6),fill=(105,69,37,255));d.rectangle((1,6,10,7),fill=(102,70,38,255))
        d.rectangle((3,1,8,2),fill=(191,141,75,255));d.rectangle((2,2,9,3),fill=(181,125,65,255))
        d.rectangle((4,2,7,3),fill=(131,85,42,255));d.line((3,4,3,6),fill=(158,104,52,255))
        output['tree_stump']=compile_sprite(out,'tree_stump',im)
        out.write('}\n')
    provenance={"compiler":"tools/build_sprites.py","encoding":"RGB565 contiguous opaque spans; thresholded source alpha; nearest-grid sampling; title-matched amber/cream lighting and olive foliage; 24/32/40-color median-cut palette","walk_frames":8,"character_scaling":"Native 16x28 character grids. Both farmers and four villagers share eye lines, seam coordinates, skin tones and boot anchors.","gait":"neutral-art limb binding; eight distance-driven phases; both arms exactly opposite their matching legs; independent planted/swinging feet","sprites":output,"sources":{p.name:hashlib.sha256(p.read_bytes()).hexdigest()for p in SOURCE.glob('*.png')}}
    provenance['farmer_rig']='tools/farmer_pixels.py, native 16x28 palette grid and bilateral leg/arm bindings'
    provenance['villagers']='tools/villager_pixels.py, four identities with directional grids and skirt-aware limb bindings'
    provenance['harvest']='tools/harvest_pixels.py, native pixel grids and harvest-v3 material swatches, registered grip and edge for each tool'
    provenance['goods']='tools/goods_pixels.py, native item grids with a one-pixel outline compiled into the opaque spans'
    provenance['pondside']='pondside.png, registered stable facade, shipping bin, mooring posts and shoreline reeds'
    provenance['sources']=dict(sorted(provenance['sources'].items()))
    (SOURCE/'compiled.json').write_text(json.dumps(provenance,indent=2)+'\n')
    print(json.dumps(output,indent=2))

if __name__=='__main__':main()
