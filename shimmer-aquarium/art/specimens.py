"""Map the source plates onto the game's 3D meshes and texture pages."""
from pathlib import Path
import numpy as np
from PIL import Image
from scipy.ndimage import map_coordinates
from scipy.interpolate import PchipInterpolator

# Body stations in source pixels, from tail root to snout. The same profile
# defines the unwrapped skin UVs and the physical cross sections in the Guest.
# Each list contains x, dorsal y and ventral y. Fins have separate moving joints.
profiles = [
    [(201,103,208),(306,104,198),(438,78,221),(571,58,236),(720,58,236),
     (827,81,231),(917,115,222),(974,149,208),(993,177,191)],
    [(305,411,457),(384,407,457),(474,391,475),(550,367,496),(635,370,501),
     (713,385,489),(773,405,475),(810,420,458),(827,436,444)],
    [(404,686,737),(437,673,732),(470,619,779),(517,594,805),(560,600,801),
     (613,625,779),(666,651,732),(696,669,704),(711,679,685)],
    [(382,1032,1117),(454,1034,1111),(544,1016,1147),(643,993,1162),(721,997,1159),
     (798,1018,1147),(853,1041,1134),(893,1069,1109),(903,1081,1096)],
    [(364,1342,1419),(418,1343,1420),(477,1316,1452),(559,1303,1468),
     (640,1295,1473),(691,1309,1461),(743,1340,1440),(775,1373,1423),(790,1394,1405)]
]
tails = [(13,42,209,273),(163,359,314,527),(225,632,411,849),(50,962,394,1223),(216,1273,376,1478)]
bounds = [(11,8,1003,295),(163,311,836,544),(219,545,721,931),(51,932,911,1226),(214,1227,799,1523)]


def plate(name):
    return Image.open(Path(__file__).with_name(name + '.png')).convert('RGB')


def cutout(src, box, size, threshold=30):
    # Pure black on the packing sheet maps to cutout index 0, not a body pigment.
    region = src.crop(box)
    rgb = np.asarray(region)
    alpha = np.uint8((rgb.max(axis=2) > threshold) * 255)
    region.putalpha(Image.fromarray(alpha))
    return region.resize(size, Image.Resampling.LANCZOS)


def skins():
    sheet = plate('scales')
    atlas = Image.new('RGBA',(192,240))
    thumbnails = Image.new('RGBA',(192,200))
    rgb = np.asarray(sheet, dtype=np.float32)
    head = ['#pragma once', 'namespace bay {',
            'struct Station { float x, dorsal, belly; };',
            'inline constexpr Station hull[5][9] = {']
    for kind, profile in enumerate(profiles):
        x, top, bottom = np.asarray(profile, dtype=float).T
        span = x[-1]-x[0]
        axis = (top[0]+bottom[0])*.5
        height = max(bottom-top)*.5
        data = zip((x-x[0])/span,(axis-top)/height,(axis-bottom)/height)
        head.append('    {'+', '.join('{%.5ff,%.5ff,%.5ff}'%row for row in data)+'},')
        # Bake UVs supersampled; the runtime requires only ordinary indexed polygons.
        h,w = 144,384
        xs = np.linspace(x[0],x[-1],w)
        t,b = PchipInterpolator(x, np.array([top,bottom]),axis=1)(xs)
        ys = np.linspace(t,b,h)
        coords = [ys,np.broadcast_to(xs,ys.shape)]
        body = np.stack([map_coordinates(ch,coords,order=1) for ch in rgb.transpose(2,0,1)],axis=2)
        atlas.paste(Image.fromarray(np.uint8(body)).resize((128,48),Image.Resampling.LANCZOS),(0,kind*48))
        atlas.paste(cutout(sheet,tails[kind],(61,46),26),(130,kind*48+1))
        l,t,r,b = bounds[kind]
        ratio = min(94/(r-l),39/(b-t))
        size = (round((r-l)*ratio),round((b-t)*ratio))
        thumbnails.paste(cutout(sheet,bounds[kind],size),((96-size[0])//2,40*kind+(40-size[1])//2))
    Path('hull.hpp').write_text('\n'.join(head+['};','}'])+'\n')
    return atlas, thumbnails


def specimens():
    sheet=plate('life')
    atlas=Image.new('RGBA',(192,192))
    for i,box in enumerate([(171,36,309,601),(479,46,761,596),(840,157,1224,542)]):
        atlas.paste(cutout(sheet,box,(64,128),27),(64*i,0))
    for i,box in enumerate([(13,789,424,1009),(462,796,810,1012),(857,707,1206,1161)]):
        atlas.paste(cutout(sheet,box,(64,64),31),(64*i,128))
    return atlas


def resident_skins(palette):
    """Unwrap the photographed flanks onto rings, keeping limbs off the shell."""
    rgb = np.asarray(plate('life'), dtype=np.float32)
    tex = np.zeros((256, 128, 3), np.uint8)

    def strip(start, end, stations):
        x, top, bottom = np.asarray(stations).T
        u = np.linspace(x[0], x[-1], 128)
        t, b = PchipInterpolator(x, [top, bottom], axis=1)(u)
        v = np.linspace(t, b, end-start)
        coords = (v, np.broadcast_to(u, v.shape))
        tex[start:end] = np.stack([map_coordinates(c, coords, order=1)
                                   for c in rgb.transpose(2, 0, 1)], axis=-1)

    strip(0, 48, [(68,906,913),(92,892,913),(138,879,921),(174,869,930),
                  (225,877,933),(275,871,934),(308,872,914),(327,873,889),(342,875,877)])
    strip(48, 112, [(468,901,934),(481,872,953),(518,832,971),(570,807,963),
                    (610,803,952),(668,831,949),(705,890,949),(718,937,945)])
    strip(112, 176, [(869,846,861),(897,790,875),(955,744,883),(1019,719,896),
                     (1068,722,898),(1145,759,909),(1184,809,906),(1196,846,881)])
    strip(176, 192, [(494,990,996),(556,977,994),(644,960,994),(706,957,993),(737,972,993)])
    # Small UV islands for appendages, rims, the eye and its catchlight.
    for i, c in enumerate([(219,68,46),(253,161,121),(167,31,22),(25,17,16),
                           (239,250,247),(183,130,71),(163,180,219),(103,109,159)]):
        tex[192:208,16*i:16*i+16] = c
    strip(208, 240, [(27,929,932),(43,919,934),(59,912,924),(74,907,914)])
    from scipy.spatial import cKDTree
    return (137+cKDTree(palette[137:248]).query(tex)[1]).astype(np.uint8)
