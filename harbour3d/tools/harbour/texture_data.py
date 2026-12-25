"""Write linear 8-bit data textures. No display transform or gamma correction."""
from math import ceil, floor
from pathlib import Path
import struct
import zlib


def write_map(path, width, height, pixels):
    """RGB triplets, first row at v=0 (bottom, Blender convention)."""
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))

    if len(pixels) != width * height:
        raise ValueError("data texture dimensions do not match")
    header = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    raw = bytearray()
    for y in reversed(range(height)):
        raw.append(0)
        for rgb in pixels[y*width:(y+1)*width]:
            raw.extend(rgb)
    Path(path).write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header)
                           + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


def samples(uv, width, height, ss=1):
    """Pixel centre quadrature in lower-left texel coordinates."""
    (a, b), (u, v), (s, t) = uv
    x, y = zip(*uv)
    u, v, s, t = u-a, v-b, s-a, t-b
    det = u*t-v*s
    if abs(det) < 1.e-9:
        return
    for j in range(max(0, floor(min(y)*ss)), min(height*ss, ceil(max(y)*ss))):
        dy = (j+.5)/ss - b
        for i in range(max(0, floor(min(x)*ss)), min(width*ss, ceil(max(x)*ss))):
            dx = (i+.5)/ss - a
            q, r = (dx*t - dy*s) / det, (dy*u - dx*v) / det
            p = 1-q-r
            if min(p, q, r) >= -1.e-7:
                yield (j//ss)*width + i//ss, (p, q, r), (j%ss)*ss + i%ss


def heatmap(path, report, triangles):
    w, h = report["width"], report["height"]
    data = [(18, 22, 31)] * (w*h)
    for row, (_, _, _, uv) in zip(report["faces"], triangles, strict=True):
        if "overlap" in row["issues"]:
            color = (229, 55, 192)
        elif row["issues"]:
            color = (244, 59, 33)
        else:
            q = min(1, (row["stretch"]-1) / max(.001, report["limit"]-1))
            color = (int(46 + 201*q), int(190 - 17*q), int(165 - 140*q))
        for index, _, _ in samples(uv, w, h, 2):
            data[index] = color
    write_map(path, w, h, data)
