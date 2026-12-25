"""Build a REJECT table from the permanent walls of the actual Blender scene."""
from collections import defaultdict
from harbour.visibility import rectangles, shadows


def bake(points, faces, groups, proxies, supports, out):
    edge, half = 12, 7
    cells = [(x-1, 80, z-1, x+edge*200+1, 840, z+edge*200+1)
             for z in range(-half*edge*200, half*edge*200, edge*200)
             for x in range(-half*edge*200, half*edge*200, edge*200)]
    bounds, walls, keep = [], [], set(supports)
    for i, (_, _, _, first, count, distance, lighting, stages, lod) in enumerate(groups):
        batch = faces[first:first+count]
        xyz = list(zip(*(points[v] for face in batch for v in face[0])))
        bounds.append(tuple(fn(row) for fn in (min, max) for row in xyz))
        if lod == 255 or distance == 150 or stages != 7 or lighting != 3:
            keep.add(i)
        if not 0 < lod < 255 or i in keep:
            continue
        x, z, X, Z, y, Y, _ = proxies[lod-1]
        shell = (x,y,z,X,Y,Z)
        pieces = defaultdict(list)
        for indices, uv, normal, day, night, tile, flags in batch:
            if flags & ~1 or len(set(indices)) != 4:
                continue
            for axis in (0, 2):
                if abs(normal[axis]) != 127:
                    continue
                sign = 1 if normal[axis] > 0 else -1
                plane = shell[axis + (3 if sign > 0 else 0)]
                # Require the simplified shell to cover the same plane too.
                verts = [points[v] for v in indices]
                if any(p[axis] != plane for p in verts):
                    continue
                u, v = ({p[k] for p in verts} for k in (2-axis, 1))
                if len(u) == len(v) == 2:
                    pieces[axis, sign, plane].append((*sorted(u), *sorted(v)))
        for key, parts in pieces.items():
            walls.extend((*key, *r) for r in rectangles(parts) if r[1]-r[0] >= 360 and r[3]-r[2] >= 300)
    rejected = shadows(cells, bounds, walls, 45, 72*200)
    rejected[:, list(keep)] = False
    assert walls and rejected.any()
    # The same words can reject groups beyond their maximum draw distance
    # even at the closest point of this finer cell. Keep the unoccluded,
    # coarser BlockMap for arbitrary camera heights and offshore travel.
    import numpy as np
    geo = int(rejected.sum())
    boxes = np.asarray(cells, dtype=np.int64)
    for k, (x, z, radius, _, _, distance, _, _, lod) in enumerate(groups):
        span = 114 if lod or distance == 150 else distance
        reach = radius + span*200 + 6
        dx = np.maximum(0, np.maximum(boxes[:,0]-x,x-boxes[:,3]))
        dz = np.maximum(0, np.maximum(boxes[:,2]-z,z-boxes[:,5]))
        rejected[:,k] |= dx*dx+dz*dz > reach*reach
    print(f"Occluded by walls: {geo} cell/group pairs")
    print(f"Visibility: {len(walls)} occluders, {len(cells)} cells, {rejected.sum()}/{rejected.size} hidden")
    out.write(f"inline constexpr harbour3d::Visibility<{edge},{half},{len(groups)}> streetVisibility = {{.4f,4.2f,{{\n")
    for row in rejected:
        words = [sum(int(v)<<j for j,v in enumerate(row[k:k+32])) for k in range(0,len(row),32)]
        out.write("{" + ",".join(f"0x{w:x}u" if w else "0" for w in words) + "},\n")
    out.write("}};\n")
