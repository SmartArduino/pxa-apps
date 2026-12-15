"""Bake and losslessly compress the game's indexed paintings, sprites and RGB565 materials."""
from contextlib import contextmanager
from io import StringIO
from math import sqrt
from pathlib import Path
import struct
import sys
import wave
import zlib

from PIL import Image, ImageEnhance, ImageOps, ImageFilter

ROOT = Path(__file__).parent


def source(name):
    with Image.open(ROOT / (name + ".jpg")) as image:
        return image.convert("RGB")


def rgb565(r, g, b):
    return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)


def emit(out, name, ctype, values):
    out.write(f"static constexpr {ctype} {name}[] = {{\n")
    for i in range(0, len(values), 24):
        out.write(",".join(map(str, values[i:i + 24])) + ",\n")
    out.write("};\n")


def deflate(data):
    codec = zlib.compressobj(level=9, wbits=-15)
    return codec.compress(data) + codec.flush()


class ArtBank(StringIO):
    """Build contiguous typed arrays so the renderer keeps its normal pixel pointers."""
    def __init__(self):
        super().__init__()
        self.data = {"uint8_t": bytearray(), "uint16_t": bytearray()}

    def array(self, name, ctype, values):
        raw = self.data[ctype]
        offset = len(raw) if ctype == "uint8_t" else len(raw) // 2
        raw.extend(bytes(values) if ctype == "uint8_t" else struct.pack(f"<{len(values)}H", *values))
        self.write(f"constexpr auto {name} = pixels_{ctype} + {offset};\n")


@contextmanager
def art_bank(path):
    bank = ArtBank()
    yield bank
    with path.open("w") as out:
        for ctype, raw in bank.data.items():
            size = len(raw) if ctype == "uint8_t" else len(raw) // 2
            out.write(f"static {ctype} pixels_{ctype}[{size}];\n")
            emit(out, f"packed_{ctype}", "uint8_t", deflate(raw))
        out.write(bank.getvalue())
        out.write("static void load_bank() {\n")
        for ctype in bank.data:
            out.write(f"    coast::expand_pixels(pixels_{ctype}, sizeof(pixels_{ctype}), "
                      f"packed_{ctype}, sizeof(packed_{ctype}));\n")
        out.write("}\n")


def painting(out, name, image):
    quantized = image.quantize(colors=192, dither=Image.Dither.NONE)
    rgb = quantized.getpalette()
    out.array(name + "_palette", "uint16_t", [rgb565(*rgb[i:i + 3]) for i in range(0, len(rgb), 3)])
    emit(out, name + "_packed", "uint8_t", deflate(quantized.tobytes()))


def sprite(out, name, rgba, size):
    alpha = rgba.getchannel("A")
    box = alpha.point(lambda a: 255 if a >= 128 else 0).getbbox()
    image = rgba.crop(box).resize(size, Image.Resampling.LANCZOS)
    indexed = image.convert("RGB").quantize(colors=95, dither=Image.Dither.NONE)
    rgb = indexed.getpalette()
    palette = [0] + [rgb565(*rgb[i:i + 3]) for i in range(0, len(rgb), 3)]
    pixels = [v + 1 if a >= 112 else 0 for v, a in zip(indexed.tobytes(), image.getchannel("A").tobytes())]
    out.array(name + "_pal", "uint16_t", palette)
    out.array(name + "_px", "uint8_t", pixels)
    out.write(f"constexpr studio::Image {name}{{{size[0]}, {size[1]}, {name}_pal, {name}_px}};\n")


art_path = Path(sys.argv[1])
def music(out, path):
    wav = path.read_bytes()
    assert wav[:4] == b"RIFF" and wav[8:12] == b"WAVE"
    chunks = {}
    at = 12
    while at + 8 <= len(wav):
        tag, length = struct.unpack_from("<4sI", wav, at)
        chunks[tag] = wav[at + 8:at + 8 + length]
        at += 8 + length + length % 2
    codec, channels, rate, _, block, bits, _, frames = struct.unpack("<HHIIHHHH", chunks[b"fmt "])
    samples, = struct.unpack("<I", chunks[b"fact"])
    data = chunks[b"data"]
    if (codec, channels, rate, bits) != (17, 1, 12000, 4) or frames != 1 + (block - 4) * 2:
        raise ValueError("Expected mono 12 kHz IMA ADPCM")
    if len(data) % block or not 0 < samples <= frames * (len(data) // block):
        raise ValueError("Invalid music block count")
    if any(data[i + 2] > 88 or data[i + 3] for i in range(0, len(data), block)):
        raise ValueError("Invalid IMA block header")
    out.write(f"constexpr int music_block_bytes={block}, music_block_frames={frames}, music_frames={samples};\n")
    out.write(f"static uint8_t music_data[{len(data)}];\n")
    emit(out, "music_packed", "uint8_t", deflate(data))


with art_path.with_name("kart_music.inc").open("w") as out:
    music(out, ROOT / "breakwater.wav")
    data = bytearray()
    ends = [0]
    for name in ("bumper", "skid", "green", "item", "trick", "land", "lap"):
        if name in ("bumper", "skid", "green"):
            raw = (ROOT / "feedback" / (name + ".s16")).read_bytes()
            original = [sample for sample, in struct.iter_unpack("<h", raw)]
            samples = [(a + b) // 2 for a, b in zip(original[::2], original[1::2])]
        else:
            with wave.open(str(ROOT / "feedback" / (name + ".wav")), "rb") as clip:
                if (clip.getnchannels(), clip.getsampwidth(), clip.getframerate()) != (1, 2, 8000):
                    raise ValueError(f"{name}: expected mono 8 kHz PCM")
                samples = [sample for sample, in struct.iter_unpack("<h", clip.readframes(clip.getnframes()))]
        data.extend((sample >> 8) + 128 for sample in samples)
        ends.append(len(data))
    out.write(f"static uint8_t cues[{len(data)}];\n")
    emit(out, "cue_offsets", "uint16_t", ends)
    emit(out, "cues_packed", "uint8_t", deflate(data))

def bake_meshes(path):
    import re
    source = (ROOT / "blender/coastal_meshes.inc").read_text()
    formats = {"MeshPoint": "hhh", "MeshFace": "HHHBB", "uint16_t": "H"}
    buffers = []

    def reserve(match):
        kind, name, data = match.groups()
        fmt = formats[kind]
        values = list(map(int, re.findall(r"-?\d+", data)))
        if len(values) % len(fmt):
            raise ValueError(f"Invalid mesh array {name}")
        count = len(values) // len(fmt)
        raw = struct.pack("<" + fmt * count, *values)
        buffers.append((name, raw))
        # The format describes the existing field layout and guest WASM is little-endian.
        return (f"static_assert(sizeof({kind}) == {struct.calcsize('<' + fmt)});\n"
                f"static {kind} {name}[{count}];")

    source = re.sub(r"static constexpr (MeshPoint|MeshFace|uint16_t) (\w+)\[\] = \{(.*?)\n\};",
                    reserve, source, flags=re.S)
    if not buffers:
        raise ValueError("No mesh arrays to pack")
    with path.open("w") as out:
        out.write(source)
        for name, raw in buffers:
            emit(out, name + "_packed", "uint8_t", deflate(raw))
        out.write("static void load_meshes() {\n")
        for name, _ in buffers:
            out.write(f"    expand_pixels({name}, sizeof({name}), {name}_packed, sizeof({name}_packed));\n")
        out.write("}\n")

bake_meshes(art_path.with_name("kart_meshes.inc"))

with art_bank(art_path.with_name("kart_ui.inc")) as out, Image.open(ROOT / "rally-ui.png") as sheet:
    # The artwork has a generous gutter between its two rows, above the vertical midpoint.
    w, h = sheet.width // 2, sheet.height
    split = h * 2 // 5
    for i, name in enumerate(("blue_plate", "gold_plate", "lighthouse_badge", "cove_badge")):
        x = i % 2 * w
        region = sheet.crop((x, split if i >= 2 else 0, x + w, h if i >= 2 else split))
        sprite(out, name, region, (48, 48) if i >= 2 else (124, 26))
    with Image.open(ROOT / "wordmark.png") as logo:
        sprite(out, "wordmark", logo.convert("RGBA"), (139, 62))

    for sheet_name, entries in (
        ("items", (("turbo_icon", 30, 30), ("shield_icon", 29, 30), ("buoy_icon", 30, 28), ("ring_icon", 30, 30))),
        ("controls", (("wheel_icon", 52, 52), ("gas_icon", 32, 44), ("brake_icon", 31, 23), ("drift_icon", 30, 30))),
    ):
        with Image.open(ROOT / (sheet_name + ".png")) as atlas:
            w, h = atlas.width // 2, atlas.height // 2
            for i, (name, sw, sh) in enumerate(entries):
                x, y = i % 2 * w, i // 2 * h
                sprite(out, name, atlas.crop((x, y, x + w, y + h)), (sw, sh))

with art_bank(art_path) as out:
    painting(out, "cover", ImageOps.fit(source("concept"), (288, 192), method=Image.Resampling.LANCZOS,
                                        centering=(.5, .96)))
    painting(out, "panorama", source("horizon").resize((640, 180), Image.Resampling.LANCZOS))
    # Across the curb: paint lip, worn beveled crown and darker outer edge.
    # Along it: alternating blocks with a thin joint and a subtle diagonal cut.
    curb = []
    for y in range(32):
        for x in range(32):
            phase = (y + (x - 16) // 8) % 32
            color = (209, 77, 53) if phase < 16 else (247, 225, 180)
            relief = .79 if x < 3 else 1.06 if x < 7 else .98 if x < 24 else .80
            if phase % 16 == 0:
                relief *= .79
            curb.append(rgb565(*(min(255, round(c * relief)) for c in color)))
    out.array("curb_blocks", "uint16_t", curb)
    flag = [rgb565(*((248, 232, 191) if (x // 16 + y // 16) % 2 else (42, 52, 65)))
            for y in range(32) for x in range(32)]
    out.array("finish_checks", "uint16_t", flag)
    atlas = source("materials")
    w, h = atlas.width // 2, atlas.height // 2
    for i, name in enumerate(("asphalt", "rock", "grass")):
        x, y = i % 2 * w, i // 2 * h
        tile = atlas.crop((x, y, x + w, y + h)).resize((32, 32), Image.Resampling.LANCZOS)
        if name == "asphalt":
            tile = ImageOps.colorize(tile.convert("L"), "#434354", "#77767b")
        distant = tile.filter(ImageFilter.GaussianBlur(2.0)).tobytes()
        out.array(name + "_far", "uint16_t", [rgb565(*distant[j:j+3]) for j in range(0, len(distant), 3)])
        rgb = tile.tobytes()
        out.array(name, "uint16_t", [rgb565(*rgb[j:j + 3]) for j in range(0, len(rgb), 3)])

    with Image.open(ROOT / "kart-livery.png") as livery:
        w, h = livery.width // 2, livery.height // 2
        tile = livery.crop((w+3, h+3, 2*w-3, 2*h-3)).convert("RGB").resize((32,32),Image.Resampling.LANCZOS)
        # Molded rubber shoulders reflect the sky. Limit contrast in the rolling grooves.
        tile = ImageOps.colorize(tile.convert("L"), "#191d29", "#667078")
        for x in range(32):
            crown = .74 + .26 * sqrt(max(0., 1. - ((x - 15.5) / 16.) ** 2))
            for y in range(32):
                tile.putpixel((x, y), tuple(round(c * crown) for c in tile.getpixel((x, y))))
        raw = tile.tobytes()
        out.array("tire_rubber", "uint16_t", [rgb565(*raw[j:j+3]) for j in range(0,len(raw),3)])

    with Image.open(ROOT / "driver.png") as pilot:
        w, h = pilot.width // 2, pilot.height // 2
        for i, name in enumerate(("pilot_face", "pilot_helmet", "suit_back", "suit_front")):
            x, y = (i % 2) * w, (i // 2) * h
            tile = pilot.crop((x + 2, y + 2, x + w - 2, y + h - 2)).convert("RGB")
            pixels = tile.resize((32, 32), Image.Resampling.LANCZOS).tobytes()
            # Each panel wraps around a curved surface. Bake broad lighting once
            # so even a small helmet has visible volume without per-pixel lighting.
            colors = []
            for y in range(32):
                for x in range(32):
                    nx = (x - 15.5) / 16
                    nz = sqrt(1 - nx * nx)
                    light = .65 + .31 * nz - .14 * nx + .10 * (1 - y / 31)
                    if name == "pilot_face":
                        light = .5 + .5 * light
                    j = (y * 32 + x) * 3
                    colors.append(rgb565(*(min(255, round(c * light)) for c in pixels[j:j+3])))
            out.array(name, "uint16_t", colors)

    with Image.open(ROOT / "coast-props.png") as props:
        # The widest tree extends left of the center line. Split at the actual gutter.
        w,h=props.size
        boxes = ((0,0,.445,.485),(.445,0,1,.485),(0,.485,.49,1),(.49,.485,1,1))
        for name, box in zip(("palm","cypress","kiosk","parasol"),boxes):
            icon=props.crop(tuple(int(v*(w if i%2==0 else h)) for i,v in enumerate(box)))
            icon=icon.crop(icon.getchannel("A").point(lambda a: 255 if a>=128 else 0).getbbox())
            icon.thumbnail((60,64),Image.Resampling.LANCZOS)
            indexed=icon.convert("RGB").quantize(colors=80,dither=Image.Dither.NONE)
            rgb=indexed.getpalette()
            out.array(name+"_colors","uint16_t",[0]+[rgb565(*rgb[j:j+3]) for j in range(0,len(rgb),3)])
            out.array(name+"_pixels","uint8_t",[v+1 if a>=112 else 0 for v,a in zip(indexed.tobytes(),icon.getchannel("A").tobytes())])
            out.write(f"constexpr CoastSprite {name}{{{icon.width},{icon.height},{name}_colors,{name}_pixels}};\n")
