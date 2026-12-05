"""Extend the world palette in index slots unused by the existing art."""
from pathlib import Path
import json

# Locked indices keep existing indexed textures and menu glyphs compatible.
PIGMENTS = {
    10:'dc9991', 25:'ba7475', 26:'f0bbb0', 28:'b66168', 32:'bd494d',
    40:'eba178', 41:'b83a33', 42:'bc6060', 55:'f3b69c', 57:'b84452',
    59:'df9f41', 61:'f0d9b1', 62:'fff2d4', 64:'ced7d4', 73:'909ba0',
    75:'cf7950', 81:'f9c585', 82:'713d2a', 88:'a88066', 94:'806580',
    95:'a85673', 96:'4a475a', 97:'b6b19d', 104:'e6dfc8', 117:'8f502d',
    127:'c09b81', 129:'f5d8aa', 136:'353741', 142:'676974', 144:'e0a540',
}

def world_palette(app: Path):
    palette=json.loads((app/'resources/palette-lit.json').read_text())
    white=max(range(1,256),key=lambda i:(palette[i]>>11)+(palette[i]>>5&63)+(palette[i]&31))
    for level in range(len(palette)//256):
        white_level=palette[level*256+white]
        for index,color in PIGMENTS.items():
            r,g,b=bytes.fromhex(color)
            def shade(component,shift,mask):
                reference=max(1,palette[white]>>shift&mask)
                weight=white_level>>shift&mask
                return round(component*mask*weight/(255*reference))<<shift
            palette[level*256+index]=shade(r,11,31)|shade(g,5,63)|shade(b,0,31)
    return palette
