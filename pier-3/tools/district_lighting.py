"""Bake shop lightmaps from the same meshes used by export_district."""
from harbour.lighting import StaticLightField
from pathlib import Path
from math import exp
import bpy
import numpy as np


def bake(objects, out):
    charts = {}
    # A full-room abrasion mask is sampled only during baking. Blender returns
    # rows from the bottom, while both room charts start on the north wall.
    path = Path(__file__).resolve().parents[1]/"art/textures/western-wear.png"
    image = bpy.data.images.load(str(path), check_existing=False)
    image.colorspace_settings.name = 'Non-Color'
    w, h = image.size
    pixels = np.empty(w*h*4, dtype=np.float32)
    image.pixels.foreach_get(pixels)
    bpy.data.images.remove(image)
    top = pixels.reshape(h,w,4)[::-1][:h//2,:,1]

    out.write("// Baked from the ceiling fixtures, counters and booths in district.blend.\n")
    out.write("inline constexpr uint8_t roomLight[2][41][33] = {\n")
    for index, (name, material) in enumerate((("Bing sutt", "TERRAZZO"), ("Roast kitchen", "PARQUET"))):
        meshes = [o for o in objects if o.type == "MESH" and o.name.startswith(name+" ")
                  and o.get("shop") == index+1 and not o.hide_render]
        lights, floor, counter, door = [], [], [], []
        wear = top[5:-5, (1-index)*w//2+5:(2-index)*w//2-5]
        average = float(wear.mean())
        for obj in meshes:
            for f in obj.data.polygons:
                tile = obj.data.materials[f.material_index].name
                if tile == "SILL" and obj.name.endswith(" room") and f.normal.z > .99:
                    door.append(obj.matrix_world @ f.center)
                if obj.name.endswith(" service") and tile == "SLABS" and f.normal.z > .99:
                    counter.extend(obj.matrix_world @ obj.data.vertices[k].co for k in f.vertices)
                if tile == "LAMP" and obj.name.endswith(" dining"):
                    x, z, y = obj.matrix_world @ f.center
                    # Sample both ends of a fluorescent tube, just below its casing.
                    lights.extend((x+dx,z,y-.06,5.5,.55) for dx in (-.51,.51))
                if tile == material and obj.name.endswith(" room") and f.normal.z > .99:
                    floor.extend(obj.matrix_world @ obj.data.vertices[k].co for k in f.vertices)
        # Nineteen complete floor panels and four trapezoids around the mat.
        assert len(floor) == 92 and len(lights) == 8, (name,len(floor),len(lights))
        xs,zs,ys = zip(*floor)
        left,right,south,north = min(xs),max(xs),min(zs),max(zs)
        assert max(ys)-min(ys) < .001
        charts[name+" room"] = (material, left, north, right-left, north-south)
        field = StaticLightField.from_blender(meshes,lights)
        assert len(door)==1 and counter
        cx = max(v.x for v in counter)+.49 if not index else min(v.x for v in counter)-.49
        z0,z1 = min(v.y for v in counter), max(v.y for v in counter)
        gains = []
        out.write("{\n")
        for j in range(41):
            row = []
            for i in range(33):
                # Use one chart for all twenty floor faces. Keep perimeter
                # samples inside the walls rather than exactly on the plane.
                x = left + (right-left)*min(.997,max(.003,i/32))
                z = north - (north-south)*min(.997,max(.003,j/40))
                ao, lamp = field.sample((x,z,ys[0]))
                # A walked strip and the darker dirt just inside the threshold
                # follow the actual counter edge and opening, not the UV repeat.
                u, v = int(i*(wear.shape[1]-1)/32), int(j*(wear.shape[0]-1)/40)
                patch = wear[max(0,v-6):v+7,max(0,u-6):u+7]
                patina = max(-22, min(11, (float(patch.mean())-average)*235))
                step = exp(-((x-door[0].x)**2*.7 + (z-door[0].y)**2*1.4))
                lane = exp(-((x-cx)**2*1.8 + max(z0-z,z-z1,0)**2))
                gain = 112 - 77*ao + 62*lamp + patina - 22*step + 9*lane
                row.append(round(max(52, min(172, gain))))
            out.write("{" + ",".join(map(str,row)) + "},\n")
            gains.extend(row)
        assert min(gains)<92 and max(gains)>136
        print(f"{name} lightmap: {len(gains)} luxels, range {min(gains)}..{max(gains)}")
        out.write("},\n")
    out.write("};\n")
    return charts


def chart_uv(chart, points):
    _, left, north, width, depth = chart
    uv = tuple(round(c*640) for p in points for c in
               ((p.x-left)*4/width, (north-p.y)*5/depth))
    assert 0 <= min(uv[::2]) < max(uv[::2]) <= 160*16
    assert 0 <= min(uv[1::2]) < max(uv[1::2]) <= 200*16
    return uv
