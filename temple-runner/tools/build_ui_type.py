#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Game headings and engraved action captions from Noto Serif CJK Bold (SIL OFL).
Body text stays native and scalable. Normal builds consume the included PNGs.
"""
from pathlib import Path
from PIL import Image,ImageFont,ImageDraw,ImageFilter,ImageChops
root=Path(__file__).resolve().parents[1]
font_path='/usr/share/fonts/noto-cjk/NotoSerifCJK-Bold.ttc'
labels=['暂停旅程','操作指南','旅程结束','新纪录']
for size in (48,96):
    factor=size//48;cw=256*factor;ch=64*factor
    atlas=Image.new('RGBA',(cw*2,ch*2))
    font=ImageFont.truetype(font_path,size)
    for i,text in enumerate(labels):
        mask=Image.new('L',(cw,ch));draw=ImageDraw.Draw(mask);box=draw.textbbox((0,0),text,font=font)
        draw.text(((cw-box[2]+box[0])//2-box[0],(ch-box[3]+box[1])//2-box[1]),text,font=font,fill=255)
        tile=Image.new('RGBA',(cw,ch));edge=mask.filter(ImageFilter.MaxFilter(3))
        tile.paste((35,47,29,255),(0,0,cw,ch),edge)
        gold=Image.new('RGBA',(cw,ch));gd=ImageDraw.Draw(gold)
        for y in range(ch):
            t=y/max(1,ch-1);gd.line((0,y,cw,y),fill=(255-round(43*t),241-round(78*t),185-round(104*t),255))
        tile.paste(gold,(0,0),mask);atlas.alpha_composite(tile,((i%2)*cw,(i//2)*ch))
    for i in range(4):
        tile=atlas.crop(((i%2)*cw,(i//2)*ch,(i%2+1)*cw,(i//2+1)*ch))
        bounds=tile.getbbox();tile=tile.crop(bounds)
        target=root/'resources/ui'/f'heading-{size}-{i}.png';tile.save(target,optimize=True);print(target)

font=ImageFont.truetype(font_path,42,index=2)
for i,text in enumerate(('开始探险','继续探险','重来')):
    left,top,right,bottom=font.getbbox(text)
    size=(right-left+8,bottom-top+8)
    mask=Image.new('L',size)
    ImageDraw.Draw(mask).text((4-left,4-top),text,font=font,fill=255)
    tile=Image.new('RGBA',size)
    tile.paste((18,23,16,255),(0,0,*size),ImageChops.offset(mask.filter(ImageFilter.MaxFilter(5)),0,1))
    gold=Image.new('RGBA',size)
    draw=ImageDraw.Draw(gold)
    for y in range(size[1]):
        t=y/(size[1]-1)
        draw.line((0,y,size[0],y),fill=(255-round(38*t),235-round(76*t),168-round(84*t),255))
    tile.paste(gold,(0,0),mask)
    rim=ImageChops.subtract(mask,ImageChops.offset(mask,0,1))
    tile.paste((255,244,204,255),(0,0,*size),rim)
    target=root/'resources/ui'/f'action-{i}.png'
    tile.crop(tile.getbbox()).save(target,optimize=True)
    print(target)
