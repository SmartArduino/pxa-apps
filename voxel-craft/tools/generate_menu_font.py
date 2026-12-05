#!/usr/bin/env python3
"""Bake three grayscale coverage atlases. The Guest loads just one of them."""
import json
import re
from pathlib import Path
from PIL import Image,ImageDraw,ImageFont
root=Path(__file__).resolve().parents[1]
labels=[]
for name in ['voxel_session.inc','voxel_menu.inc','voxel_items.hpp','main.cpp','voxel_creatures.inc','voxel_pad.hpp']:
 for text in re.findall(r'"([^"\n]*)"',(root/name).read_text()):
  if re.search('[\u4e00-\u9fff]',text):labels.append(text)
chars=''.join(dict.fromkeys('VOXEL CRAFT0123456789SELECTABXYLRSTARTXboxSwitch+/'+''.join(labels)))
chars=''.join(c for c in chars if c.isalnum() or c in ' +/')
columns=14
assert len(chars)<=columns*(256//14),len(chars)
# TTC face 0 is CL, not the mainland Simplified Chinese face. Do not rely
# on fontconfig's locale fallback or the collection's default face.
font_path='/usr/share/fonts/sarasa-gothic/Sarasa-SemiBold.ttc'
font_face=1
def bake_atlas(size):
    # At 10 ppem, hinting rounds the ink of some ideographs to 11 rows.
    # Sample the whole line at 4x and area-average into the original grid.
    sampling = 4 if size == 10 else 1
    cell = size * sampling
    rows = (len(chars) + columns - 1) // columns
    font = ImageFont.truetype(font_path, cell, index=font_face)
    assert font.getname() == ('Sarasa Gothic SC', 'SemiBold'), font.getname()
    boxes = {c: font.getbbox(c, anchor='ls') for c in chars if c != ' '}
    top = min(box[1] for box in boxes.values())
    bottom = max(box[3] for box in boxes.values())
    assert bottom - top <= cell, (size, top, bottom)
    baseline = (cell - (bottom - top)) // 2 - top

    atlas = Image.new('L', (cell * columns, cell * rows))
    draw = ImageDraw.Draw(atlas)
    for i, c in enumerate(chars):
        if c == ' ':
            continue
        left, _, right, _ = boxes[c]
        assert right - left <= cell, (size, c)
        x = (i % columns) * cell + (cell - (right - left)) // 2 - left
        y = (i // columns) * cell + baseline
        draw.text((x, y), c, font=font, fill=255, anchor='ls')
    if sampling > 1:
        atlas = atlas.resize((size * columns, size * rows), Image.Resampling.BOX)
    return atlas

def hud_font_tail():
 size=18;capacity=columns*(256//size);stride=216
 source=bake_atlas(size)
 per_row=stride//size
 extra=len(chars)-capacity
 tail=Image.new('L',(stride,((extra+per_row-1)//per_row)*size))
 for i in range(extra):
  glyph=i+capacity;x=(glyph%columns)*size;y=(glyph//columns)*size
  tail.paste(source.crop((x,y,x+size,y+size)),((i%per_row)*size,(i//per_row)*size))
 assert 176+tail.height<=256
 return tail

def main():
 description=json.loads((root/'resources.json').read_text())
 for size in [10,14,18]:
  im=bake_atlas(size)
  if size==18:im=im.crop((0,0,im.width,columns*size))
  (root/f'resources/menu-font-{size}.a8').write_bytes(im.tobytes())
  for asset in description['assets']:
   if asset['path']==f'assets/menu-font-{size}.pxr':asset.update(width=im.width,height=im.height)
  print('Font',size,'glyphs',len(chars),'bytes',len(im.tobytes()))
 for asset in description['assets']:
  if asset['path']=='assets/hud.pxr':asset['height']=176+hud_font_tail().height
 (root/'resources.json').write_text(json.dumps(description,ensure_ascii=False,indent=2)+'\n')
 (root/'voxel_font.hpp').write_text('''#pragma once
#include <string_view>
#include <cstdint>
namespace voxel {
inline constexpr int kFontColumns='''+str(columns)+''';
inline constexpr std::u32string_view kFontCharacters=U"'''+chars+'''";
inline constexpr int kLargeFontPageGlyphs=kFontColumns*(256/18);
inline constexpr int kHudFontTop=176,kHudFontColumns=216/18;
inline int select_font_size(float scale)noexcept {return scale>=1.5f?18:scale>=1.25f?14:10;}
inline int font_index(char32_t c)noexcept {auto p=kFontCharacters.find(c);return p==kFontCharacters.npos?-1:int(p);}
inline char32_t font_next(std::string_view s,std::size_t& at)noexcept {
    auto first=static_cast<unsigned char>(s[at++]);if(first<128)return first;
    unsigned n=first<224?1:first<240?2:3;char32_t c=first&((1u<<(6-n))-1);
    while(n--&&at<s.size())c=(c<<6)|(static_cast<unsigned char>(s[at++])&63);return c;
}
} // namespace voxel
''')

if __name__=='__main__':
 main()
