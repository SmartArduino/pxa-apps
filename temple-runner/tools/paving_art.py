"""Pack causeway albedo and quantized tangent normals into one indexed sampler."""
from pathlib import Path
import numpy as np
from PIL import Image, ImageChops, ImageOps


def relief_and_shadow(luma, theme, variant):
    rows, cols = np.indices(luma.shape)
    relief = np.clip((luma-64)/108, 0, 1)
    neighbors = sum(np.roll(relief, offset, axis) for axis in (0, 1) for offset in (-1, 1)) * .25
    recess = np.maximum(neighbors-relief, 0)
    across = cols if variant else 127-cols
    axis = rows-16-.36*across+6*np.sin(.066*across+variant)
    palm = np.exp(-.25*axis**2)
    for branch in range(9):
        bend = across-6*branch-9-.78*np.abs(axis)-.018*axis**2
        palm = np.maximum(palm, np.exp(-.23*bend**2-(axis/(18-branch))**2))
    feather = np.clip(np.minimum(rows, 63-rows)/7, 0, 1)
    strength = (.28, .16, .10)[theme]
    return .5*(relief+neighbors), .025-.54*recess-strength*feather*palm


def normal_response():
    directions = np.array([(across*.31, along*.31, 1.)
                           for along in (-1, 0, 1) for across in (-1, 0, 1)])
    directions /= np.linalg.norm(directions, axis=1, keepdims=True)
    for sun in ((-.62, -.43, .66), (.72, -.48, .50), (-.42, -.62, .65)):
        light = sun / np.linalg.norm(sun)
        halfway = light + (0, .88, .475)
        halfway /= np.linalg.norm(halfway)
        diffuse = directions @ light - light[2]
        reflection = np.maximum(directions @ halfway, 0)**30
        yield from np.rint(128*(1+.71*diffuse+.19*reflection)).astype(int)


def encode_tile(shade, moss, height, step):
    def filtered(values):
        return values.reshape(64//step, step, 128//step, step).mean(axis=(1, 3))

    along, across = np.gradient(filtered(height), step)
    def slope(gradient):
        return np.clip(np.rint(-gradient*7), -1, 1).astype(int)+1

    normal = slope(along)*3+slope(across)
    value = filtered(shade)
    albedo = np.where(filtered(moss) >= .5, 20+np.rint(7*value), np.rint(19*value))
    return (1+normal*28+albedo).astype(np.uint8)


def paving(theme):
    pixels_out=np.zeros((112,256), dtype=np.uint8)
    for variant in range(2):
        # Re-use the same wear field at each resolution. Only the mineral and
        # vegetation ramps change between the three sections of the causeway.
        source = Image.open(Path(__file__).resolve().parents[1]/'resources/valley/causeway.webp').convert('RGB')
        if variant:
            source = ImageChops.offset(ImageOps.flip(source), source.width//3, source.height//3)
        stone = np.asarray(source.resize((128,64), Image.Resampling.LANCZOS), dtype=float)
        y,x = np.mgrid[:64,:128]
        luma = stone @ [0.30,0.59,0.11]
        edge = (abs(x-63.5)/63.5)**2
        # Raised, exposed stone catches the light while damp moss collects in
        # recessed mortar, especially outside the polished footpath.
        grain = (luma-117)/52
        pockets = np.sin(x*.13+y*.09+variant)+np.cos(y*.19-x*.07)
        relief, shadow = relief_and_shadow(luma,theme,variant)
        shade = np.clip(.52+grain*.27-edge*.10+shadow-(.06 if theme==2 else 0),0,1)
        moss=(theme==0) & (luma < 70+57*edge+7*pockets) & (pockets+1.6*edge>-.22)
        for step,y0 in [(1,0),(2,64),(4,96)]:
            tile=encode_tile(shade,moss,relief,step)
            rows,cols=tile.shape
            pixels_out[y0:y0+rows,variant*cols:(variant+1)*cols]=tile
    return pixels_out
