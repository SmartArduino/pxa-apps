"""Pack causeway albedo and quantized tangent normals into one indexed sampler."""
from pathlib import Path
import numpy as np
from PIL import Image


def relief_and_shadow(luma, theme, variant):
    rows, cols = np.indices(luma.shape)
    relief = np.clip((luma-84)/108, 0, 1)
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
    cavities = np.zeros_like(relief)
    for reach in (2, 4, 8):
        horizon = sum(np.roll(relief, shift, axis) for axis in (0, 1) for shift in (-reach, reach)) * .25
        cavities += np.maximum(horizon-relief, 0) / reach
    return .5*(relief+neighbors), .025-.38*recess-.27*cavities-strength*feather*palm


def normal_response():
    directions = np.array([(across*.31, along*.31, 1.)
                           for along in (-1, 0, 1) for across in (-1, 0, 1)])
    directions /= np.linalg.norm(directions, axis=1, keepdims=True)
    for sun in ((-.62, -.43, .66), (.72, -.48, .50), (-.42, -.62, .65)):
        light = sun / np.linalg.norm(sun)
        halfway = light + (0, .88, .475)
        halfway /= np.linalg.norm(halfway)
        diffuse = directions @ light - light[2]
        reflection = np.maximum(directions @ halfway, 0)
        yield np.rint(128*(1+.77*diffuse+.11*reflection**14)).astype(int)
        yield np.rint(128*(1+.52*diffuse+.64*reflection**28)).astype(int)


def encode_tile(shade, moss, brass, height, step):
    def filtered(values):
        rows, columns = values.shape
        return values.reshape(rows//step, step, columns//step, step).mean(axis=(1, 3))

    along, across = np.gradient(filtered(height), step)
    def slope(gradient):
        return np.clip(np.rint(-gradient*7), -1, 1).astype(int)+1

    normal = slope(along)*3+slope(across)
    value = filtered(shade)
    albedo = np.where(filtered(moss) >= .5, 20+np.rint(4*value), np.rint(19*value))
    albedo = np.where(filtered(brass) >= .5, 25+np.rint(2*value), albedo)
    return (1+normal*28+albedo).astype(np.uint8)


def stone_tile(luma, moss, step, exposure, brass=None):
    height = np.clip((luma-23)/168, 0, 1)
    neighbors = sum(np.roll(height, shift, axis) for shift in (-1, 1) for axis in (0, 1)) * .25
    cavity = np.maximum(neighbors-height, 0)
    value = np.clip((height-.48)*.91+exposure-.65*cavity, 0, 1)
    if brass is None:
        brass = np.zeros_like(moss)
    return encode_tile(value, moss, brass, .65*height+.35*neighbors, step)


def paving(theme):
    pixels_out=np.zeros((120,256), dtype=np.uint8)
    source = Image.open(Path(__file__).resolve().parents[1]/'resources/valley/inlaid-stone-source.png').convert('RGB')
    rows,cols = np.mgrid[:64,:128]
    distance = np.minimum(rows, 63-rows)
    margin = np.minimum(cols, 127-cols)
    joint = np.clip(distance/3, 0, 1)
    base = np.asarray(source.resize((128,64), Image.Resampling.LANCZOS), dtype=float)
    for variant in range(2):
        stone = np.flip(base, (0,1)).copy() if variant else base.copy()
        stone[:, margin[0]<9] = base[:, margin[0]<9]
        luma = stone @ [0.30,0.59,0.11]
        edge = (abs(cols-63.5)/63.5)**2
        seam = np.where(margin<8, 131, 115 + 6*np.cos(cols*.17))
        luma = seam + (luma-seam)*joint
        grain = (luma-159)/66
        pockets = np.sin(cols*.13+rows*.09+variant)+np.cos(rows*.19-cols*.07)
        relief, shadow = relief_and_shadow(luma,theme,variant)
        shade = np.clip(.54+grain*.38-edge*.07+shadow-(.06 if theme==2 else 0),0,1)
        moss=(theme==0) & (luma < 113+32*edge+7*pockets) & (pockets+1.6*edge>-.22)
        brass=(margin<8) & (stone[:,:,0] > stone[:,:,1]*1.09)
        moss |= (margin<8) & ~brass
        for step,y0 in [(1,0),(2,64),(4,96),(8,112)]:
            tile=encode_tile(shade,moss,brass,relief,step)
            tile[0] = tile[-1] = 1+4*28+np.where(margin[0,::step]<8, 25, 7)
            height,width=tile.shape
            pixels_out[y0:y0+height,variant*width:(variant+1)*width]=tile
    return pixels_out
