from pathlib import Path

import numpy as np
from PIL import Image, ImageOps

from pack_texture import pack, write_array


resources = Path(__file__).resolve().parents[1] / 'resources'
costumes = {
    'scout': {0: ('#052636', '#2eacb5'), 1: ('#8b472b', '#ffcc95'), 2: ('#553c29', '#d3b779'),
              9: ('#200e1b', '#8b4328'), 10: ('#8d1420', '#ff6733')},
    'ranger': {0: ('#360e23', '#cc4332'), 1: ('#492025', '#c77d51'), 2: ('#1a2032', '#69605d'),
               9: ('#0a0b1a', '#492a21'), 10: ('#a54d15', '#ffe992')},
    'diver': {0: ('#19134a', '#7462d4'), 1: ('#793425', '#efad76'), 2: ('#161733', '#626e9b'),
              9: ('#100e26', '#464475'), 10: ('#04717c', '#65ffea')},
}


def sample(sheet, grid, column, row, size):
    assert sheet.width == sheet.height and sheet.width % grid == 0
    span = sheet.width // grid
    bounds = (column * span + 2, row * span + 2, (column + 1) * span - 2, (row + 1) * span - 2)
    return sheet.crop(bounds).resize((size, size), Image.Resampling.LANCZOS)


def costume(sheet, name, row, leather):
    swatches = Image.open(resources / 'runner' / (name + '-atlas.png')).convert('RGB')
    for tile in range(16):
        origin = (tile % 4 * 96, tile // 4 * 96)
        patch = sample(swatches, 4, tile % 4, tile // 4, 96)
        if tile in (4, 12, 15):
            patch = sample(sheet, 3, (4, 12, 15).index(tile), row, 96)
        elif tile in (7, 13):
            patch = Image.blend(patch, leather.resize(patch.size, Image.Resampling.LANCZOS), .24)
        elif tile in costumes[name] or tile == 3:
            values = ImageOps.autocontrast(patch.convert('L'), cutoff=2)
            patch = ImageOps.colorize(values, *costumes[name][1 if tile == 3 else tile])
        swatches.paste(patch, origin)
    return swatches


def guardian_atlas(size):
    guardian = Image.open(resources / 'guardian/eclipse-source.png').convert('RGB')
    face = Image.open(resources / 'guardian/jaguar-face-source.png').convert('RGB')
    atlas = Image.new('RGB', (2 * size, 2 * size))
    for tile in range(3):
        column, line = tile % 2, tile // 2
        atlas.paste(sample(guardian, 2, column, line, size), (column * size, line * size))
    atlas.paste(sample(face, 1, 0, 0, size), (size, size))
    return atlas


def finish_surface(patch, tile, cloth):
    if tile not in (0, 2, 4, 5, 6, 7, 8, 10, 11, 12, 13, 14):
        return patch
    rgb = np.asarray(patch, dtype=float)
    height = rgb @ [.30, .59, .11] / 255
    along, across = np.gradient(height)
    slope = .83*across+.55*along
    rows, columns = np.indices(height.shape)
    if tile in (0, 2, 4, 10, 12):
        grain = cloth + .045*np.sin(2.4*columns-1.6*rows)
        gain = 1 + .55*slope + grain
        sheen = 5*np.maximum(0, 1-height*1.45)
    elif tile == 11:
        gain = .96 + .71*slope
        sheen = 68*np.exp(-((columns+rows*.55-18)/3.3)**2)*np.sqrt(height)
    else:
        gain = .92 + .79*slope
        sheen = 26*np.exp(-((slope-.11)/.073)**2)*np.sqrt(height)
    result = rgb*gain[:,:,None]+sheen[:,:,None]
    return Image.fromarray(np.uint8(np.clip(result,0,255)))


def bake_cast(output, fallback, cloth, leather):
    sheet = Image.open(resources / 'runner/expedition-cast-source.png').convert('RGB')
    atlases = {}
    weave = ImageOps.autocontrast(cloth.convert('L').resize((32,32), Image.Resampling.LANCZOS), cutoff=2)
    grain = (np.asarray(weave,dtype=float)-128)/1400
    for row, name in enumerate(costumes):
        outfit = costume(sheet, name, row, leather)
        atlas = Image.new('RGB', (128, 128))
        for tile in range(16):
            column, line = tile % 4, tile // 4
            patch = finish_surface(sample(outfit, 4, column, line, 32), tile, grain)
            atlas.paste(patch, (column * 32, line * 32))
        atlases['actor_' + name] = atlas
    eclipse = guardian_atlas(32)
    training = Image.new('RGB', (128, 512))
    for row, atlas in enumerate(atlases.values()):
        training.paste(atlas, (0, row * 128))
    training.paste(eclipse.resize((128, 128), Image.Resampling.NEAREST), (0, 384))
    atlases['eclipse'] = eclipse
    lookup = training.quantize(colors=255, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    channels = lookup.getpalette()[:765]
    lookup.putpalette(channels + channels[:3])
    inks = list(zip(channels[::3], channels[1::3], channels[2::3]))
    colors = [(red >> 3) << 11 | (green >> 2) << 5 | (blue >> 3) for red, green, blue in inks]
    output.write('inline constexpr uint16_t cast_colors[256]={0,' + ','.join(map(str, colors)) + '};\n')
    remap = [0] + [min(range(1, 256), key=lambda index: sum((src - dst) ** 2 for src, dst in zip(pixel, fallback[index])))
                   for pixel in inks]
    write_array(output, 'cast_fallback', remap)
    indices = bytes(range(1, 256)) + b'\x01'
    for name, atlas in atlases.items():
        pixels = atlas.quantize(palette=lookup, dither=Image.Dither.NONE).tobytes().translate(indices)
        write_array(output, name, pack(pixels))


if __name__ == '__main__':
    import sys
    destination = Path(sys.argv[1])
    source = Image.open(resources / 'runner/expedition-cast-source.png').convert('RGB')
    hide = Image.open(resources / 'brand/expedition-materials-source.png').convert('RGB')
    costume(source, 'scout', 0, sample(hide, 2, 1, 0, 64)).save(destination / 'scout-v3.png')
    guardian_atlas(384).save(destination / 'eclipse-v3.png')
