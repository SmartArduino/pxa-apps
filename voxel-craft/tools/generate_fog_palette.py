#!/usr/bin/env python3
"""Pack fog rows and ordered-dither sky colors after the original palette."""
import argparse
import re
import struct
from pathlib import Path
from survival_palette import world_palette

root = Path(__file__).resolve().parents[1]
header = (root / 'voxel_atmosphere.hpp').read_text()

def values(name):
    return [int(v.strip(), 0) for v in re.search(name+r'\{([^}]+)\}', header)[1].split(',')]

def blend(from_color, to_color, weight):
    return sum(((((from_color>>shift)&mask)*(8-weight) +
                 ((to_color>>shift)&mask)*weight + 4)//8)<<shift
               for shift,mask in ((11,31),(5,63),(0,31)))

base = world_palette(root)
base_rows = int(re.search(r'kBasePaletteRows=(\d+)', header)[1])
light_rows = int(re.search(r'kFogLightRows=(\d+)', header)[1])
assert len(base) == base_rows*256
words = base + [blend(color, fog, weight)
                for fog in values('kFogColors')
                for weight in values('kFogWeights')[1:]
                for color in base[:light_rows*256]]
bayer = ((0, 8, 2, 10), (12, 4, 14, 6), (3, 11, 1, 9), (15, 7, 13, 5))

def sky_color(top, horizon, row, threshold):
    return sum(((((top>>shift)&mask)*(255-row) + ((horizon>>shift)&mask)*row)*32
                + (2*threshold+1)*255)//(32*255)<<shift
               for shift,mask in ((11,31),(5,63),(0,31)))

# A texel selects a triplet. The same 1 KiB texture serves all three phases.
ramp = list(zip(values('kZenithColors'),values('kFogColors')))
colors = {}
texels = bytearray()
for y in range(256):
    for threshold in bayer[y % 4]:
        triplet = tuple(sky_color(top,horizon,y,threshold) for top,horizon in ramp)
        texels.append(colors.setdefault(triplet,len(colors)))
for phase in range(len(ramp)):
    words.extend(color[phase] for color in colors)
    words.extend([0]*(256-len(colors)))
# Four baked damage-light rows preserve markings and face shading in a single draw.
for row in (0, 3, 7, 11):
    words.extend(blend(color, 0xf882, 4) for color in base[row*256:(row+1)*256])
assert len(words) <= 256*256
payload = struct.pack(f'<{len(words)}H', *words)
data = struct.pack('<4sHHHHHHIIQ', b'PXR1', 1, 0, 2, 2,
                   256, len(words)//256, len(payload), 32, 0) + payload
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--check', action='store_true')
check = parser.parse_args().check
for name,output in [('assets/palette-world.pxr',data),('resources/sky-ramp.index8',texels)]:
    target = root / name
    if check:
        if target.read_bytes() != output:
            parser.error(f'{name} is stale')
    else:
        target.write_bytes(output)
