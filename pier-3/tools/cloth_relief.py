"""Metric cloth relief for the cast. Displace a separate subdivided mesh in bind pose."""
from math import exp, sin, tanh
import bpy
from harbour.baking import Bake, Surface
from harbour.sculpt import sculpt

fabric = {"JACKET", "ZIP", "DENIM", "WORKCOAT", "SHIRT", "APRON", "FLORAL",
          "KHAKI", "SAILOR", "HARBOURCOAT", "RACER"}


def garment(obj):
    m = obj.data
    return all(m.materials[p.material_index].name in fabric for p in m.polygons)


def relief(part, pos, normal):
    x, y, z = pos
    # Compression wrinkles accumulate at the waistband, elbow and knee.
    joint = 1.15 if part >= 7 else .49 if part else 1.02
    tension = exp(-((z-joint)/.165)**2)
    phase = 59*z + 13*y + 7*abs(x) + .85*sin(21*x + 4*z)
    folds = (.0014+.0039*tension)*(sin(phase) - .26*sin(2*phase+.35))
    if not part:
        # Rolled placket, pocket welt and a pinched seam on the jacket front.
        front = .5+.5*tanh(30*(y-.078))
        welt = exp(-((z-1.173-.13*abs(x))/.012)**2 - ((abs(x)-.128)/.07)**6)
        placket = exp(-(x/.016)**2) - .48*exp(-((abs(x)-.024)/.009)**2)
        folds += front*(.005*welt + .003*placket)
    return folds * (1 - abs(normal.z)**4)


def bake(objects, name, where, high_dir=None, save_high=False):
    from actor_uv import layer, width, height
    pieces = [o for o in objects if garment(o)]
    maps = Bake(width, height, cage=.012, curvature_scale=.013, ss=2, rays=6, radius=.026)
    if high_dir:
        path = high_dir/(name+".blend")
        with bpy.data.libraries.load(str(path), link=False) as (source, dest):
            dest.objects = [o.name+"_high" for o in pieces]
            missing = set(dest.objects) - set(source.objects)
            if missing:
                raise ValueError(f"{path}: missing high objects {sorted(missing)}")
        high = list(dest.objects)
        for obj in high:
            bpy.context.collection.objects.link(obj)
    else:
        high = [sculpt(o, lambda p,n: relief(o["part"],p,n), cuts=7, smooth_limit=.0035)
                for o in pieces]
    bpy.context.view_layer.update()
    if save_high:
        folder = where.parent/"high"
        folder.mkdir(exist_ok=True, parents=True)
        scene = bpy.data.scenes.new(name + " high")
        for obj in high:
            scene.collection.objects.link(obj)
        bpy.data.libraries.write(str(folder/(name+".blend")), {scene},
                                 path_remap="RELATIVE_ALL", compress=True)
        bpy.data.scenes.remove(scene)
    for low, src in zip(pieces, high, strict=True):
        maps.transfer(low, Surface.evaluated([src]), layer, smooth_cage=True)
    for obj in high:
        mesh = obj.data
        bpy.data.objects.remove(obj, do_unlink=True)
        if not mesh.users:
            bpy.data.meshes.remove(mesh)
    maps.save(where, gutter=1)
    return maps.stats()
