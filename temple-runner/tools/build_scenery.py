"""Bake the photographic sky faces and UI art with dedicated RGB565 palettes."""
from pathlib import Path
import math
import numpy as np
from PIL import Image, ImageOps, ImageFilter, ImageDraw
from pack_texture import pack, write_array
from paving_art import normal_response, paving

root = Path(__file__).resolve().parents[1]
resources = root / 'resources'
resize = Image.Resampling.LANCZOS


def indexed(image):
    rgb = image.convert('RGB')
    swatch = rgb.quantize(colors=255, method=Image.Quantize.MEDIANCUT)
    pal = np.array(swatch.getpalette(), dtype=np.uint16).reshape(-1, 3)
    colors = ((pal[:, 0] >> 3) << 11) | ((pal[:, 1] >> 2) << 5) | (pal[:, 2] >> 3)
    # Diffuse against the final display colours, including RGB565 rounding.
    display = np.column_stack(((colors >> 11)*255//31, ((colors >> 5)&63)*255//63, (colors&31)*255//31))
    swatch.putpalette(display.astype('uint8').tobytes())
    data = np.array(rgb.quantize(palette=swatch, dither=Image.Dither.FLOYDSTEINBERG), dtype=np.uint16)
    # Mask extra entries PIL pads with black. Zero is reserved for cutouts.
    data = np.minimum(data, len(colors)-1) + 1
    if image.mode == 'RGBA':
        data[np.asarray(image.getchannel('A')) < 100] = 0
    return data.astype('uint8'), np.pad(colors, (1,255-len(colors)))


def panorama(name, theme):
    source = np.asarray(Image.open(resources/'sky'/f'{name}.webp').convert('RGB').resize((1024,128),resize),float)
    if theme==0:
        # Cool the upper atmosphere while keeping the sunrise and foothills warm.
        tint=np.linspace(1,0,128)[:,None,None]*np.array([-11,2,17])
        source=np.clip(source+tint,0,255)
    # Crossfade the last eighth over the first before projecting onto the cube.
    overlap=128
    t=np.linspace(0,1,overlap)[None,:,None]
    t=t*t*(3-2*t)
    source[:,:overlap]=source[:,-overlap:]*(1-t)+source[:,:overlap]*t
    source=source[:,:-overlap]
    bearing=np.arange(source.shape[1])*math.tau/source.shape[1]
    depth=np.arange(source.shape[0])[:,None]
    distant=((99,132,116),(176,110,84),(68,96,124))[theme]
    near=((46,88,78),(111,76,61),(27,58,77))[theme]
    for layer,tint in enumerate((distant,near)):
        angle=bearing+.37*layer+.65*theme
        ridge=72+17*layer+9*np.sin(angle*9)+6*np.sin(angle*19)+3*np.sin(angle*44)+1.6*np.sin(angle*95)
        haze=np.clip((depth-ridge)*.44,0,1)*(.58+.23*layer)
        source[:]=source*(1-haze[:,:,None])+np.array(tint)*haze[:,:,None]
    if theme==0:
        # The shrine occupies one hillside at a fixed compass bearing. Fade
        # the lateral edges in panorama space, before cutting the cube faces.
        width=source.shape[1]; patch_width=round(width*.27)
        start=round(width*.48)-patch_width//2
        shrine=Image.open(resources/'valley/shrine.webp').convert('RGB').resize((patch_width,76),resize)
        w=np.clip((1-np.abs(np.linspace(-1,1,patch_width)))*4,0,1)
        w=(w*w*(3-2*w))[None,:,None]
        # Keep the original upper sky and place the masonry behind a veil of
        # valley haze. The top and sides fade continuously into the foothills.
        height_mix=np.clip(np.arange(76)/17,0,1)
        w=w*(height_mix**2*(3-2*height_mix))[:,None,None]
        hillside=np.asarray(shrine)*.69+np.array([153,174,151])*.31
        window=source[47:123,start:start+patch_width]
        window[:]=hillside*w+window*(1-w)
    # Project the panorama into the four ninety-degree side faces.
    faces=[]
    for side in range(4):
        angle=side*math.pi/2+np.arctan(np.linspace(-1,1,128))
        col=(angle/(2*math.pi)+(.48,.68,.53)[theme])%1*source.shape[1]
        lo=col.astype(int);frac=(col-lo)[None,:,None]
        faces.append(source[:,lo]*(1-frac)+source[:,(lo+1)%source.shape[1]]*frac)
    mist=[(145,170,154),(197,165,132),(82,110,124)][theme]
    t=np.clip((np.arange(128)-106)/21,0,1)[:,None,None];t=t*t*(3-2*t)
    sheet=Image.new('RGB',(256,160))
    for side,face in enumerate(faces):
        frame=Image.fromarray(np.uint8(face*(1-t)+np.array(mist)*t))
        sheet.paste(frame.resize((128,80),resize),(side%2*128,side//2*80))
    data,palette=indexed(sheet)
    for side in range(4):
        nxt=(side+1)%4
        data[side//2*80:side//2*80+80,side%2*128+127]=data[nxt//2*80:nxt//2*80+80,nxt%2*128]
    # The sky and the road sample different palette rows of the same atlas.
    tiles=paving(theme)
    combined=np.zeros((256,256),dtype=np.uint8)
    combined[:160]=data
    combined[160:224]=tiles[:64]
    combined[224:256,:128]=tiles[64:96,:128]
    combined[224:240,128:192]=tiles[96:112,:64]
    along,across=np.mgrid[:32,:64]
    wave=along*(math.tau/31)
    wake=np.sin(4*wave+.12*across)+.55*np.cos(9*wave-.24*across)+.4*np.sin(15*wave+.71*across)
    gleam=np.exp(-((across-32-9*np.cos(wave))/13)**2)*np.maximum(wake,0)**2
    shade=np.clip(np.rint(6.6-.55*wake-1.56*gleam),0,7).astype(np.uint8)
    combined[224:,192:]=161+16*theme+2*shade
    return combined,palette


def write_texture(out,name,image,palette):
    write_array(out,name,pack(image.tobytes()))
    out.write(f'inline constexpr uint16_t {name}_palette[256]={{'+','.join(map(str,palette))+'};\n')


with (root/'sky_data.hpp').open('w') as out:
    out.write('// Generated by tools/build_scenery.py.\n#pragma once\n#include <cstdint>\nnamespace relic::scenery {\n')
    # A 256-wide atlas preserves the ends of the original bronze plaque.
    sheet=Image.new('RGBA',(256,256));sheet.paste(Image.open(resources/'ui/title-square.png').resize((192,192),resize),(0,0))
    logo=Image.open(resources/'ui/title-logo.png').convert('RGBA');logo=logo.crop(logo.getchannel('A').getbbox())
    logo.thumbnail((190,62),resize);sheet.paste(logo,((192-logo.width)//2,192+(64-logo.height)//2))
    plaque=Image.open(resources/'ui/hud-plaque.png').convert('RGB').resize((192,40),resize)
    # Keep the engraving at the edge. Darken and soften the stone behind text.
    inside=plaque.crop((15,7,177,33)).filter(ImageFilter.GaussianBlur(1.6))
    plaque.paste(Image.blend(inside,Image.new('RGB',inside.size,(22,40,32)),.67),(15,7))
    icons=Image.open(resources/'ui/controls-glyphs.png').convert('RGBA').resize((96,64),resize)
    for i in range(24):
        x,y=(i%6)*16,(i//6)*16
        sheet.paste(icons.crop((x,y,x+16,y+16)),(192+(i%4)*16,160+(i//4)*16))
    # The right-hand column stores the plaque on its side, above the icons.
    sheet.paste(plaque.rotate(90,expand=True).resize((40,158),resize),(192,0))
    write_texture(out,'interface_art',*indexed(sheet))
    gallery=Image.open(resources/'ui/gallery.webp').convert('RGB').resize((192,160),resize)
    mask=Image.new('L',gallery.size)
    ImageDraw.Draw(mask).ellipse((81,109,113,117),fill=118)
    gallery.paste((48,36,26),(0,0,*gallery.size),mask.filter(ImageFilter.GaussianBlur(2.8)))
    write_array(out,'normal_gain',list(normal_response()))
    write_texture(out,'gallery',*indexed(gallery))
    for i,name in enumerate(('day','dusk','night')):
        write_texture(out,name,*panorama(name,i))
    out.write('}\n')
