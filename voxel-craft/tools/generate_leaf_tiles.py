#!/usr/bin/env python3
"""Paint indexed leaves from clustered shades in the game's own palette."""
from pathlib import Path
import argparse

root = Path(__file__).resolve().parents[1]
shades = (9, 204, 103, 229, 231, 165, 85)
holes = {(1, 4), (8, 0), (12, 2), (5, 7), (10, 10), (4, 14), (14, 13), (0, 11)}

def paint(face):
    data = bytearray()
    for y in range(16):
        for x in range(16):
            # Nearby texels share a base tone. Stagger the rows so branches
            # read as overlapping clusters instead of flat random noise.
            cx, cy = (x + (y // 3) % 2) // 3, y // 3
            shade = (cx * 11 + cy * 7 + cx * cy * 3 + face * 5) % 5 + 1
            if (x + y + cx * 2) % 5 == 0:
                shade = min(6, shade + 1)
            elif (x + 2 * y + face) % 7 == 0:
                shade = max(0, shade - 1)
            hx, hy = (x + face * 3) % 16, (y + 1 + face * 5) % 16
            air = (hx, hy) in holes or ((hx - 1, hy) in holes and hy % 3 == 1)
            data.append(0 if air else shades[shade])
    return data

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--check', action='store_true')
check = parser.parse_args().check
tiles = [(root/f'resources/b{15+i:02}.index8', paint(i)) for i in range(3)]
tiles.append((root/'resources/leaves-dense.index8', bytes(c or shades[1] for c in paint(1))))
for path, data in tiles:
    if check:
        if path.read_bytes() != data:
            parser.error(f'{path.name} is stale')
    else:
        path.write_bytes(data)
