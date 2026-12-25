"""Conservative endpoint quadric decimation for rigid Blender mesh parts."""
from heapq import heappop, heappush
from math import cos, isfinite, radians
from pathlib import Path
import bmesh
import bpy
from .uv_metrics import metric


def orient(a, b, c):
    return (b[0]-a[0])*(c[1]-a[1]) - (b[1]-a[1])*(c[0]-a[0])


def reduce_mesh(bm, world, ratio, crease, max_error, uv_policy):
    """Plan collapses in world space. Weld Blender data once, retaining loop layers."""
    bmesh.ops.triangulate(bm, faces=list(bm.faces), quad_method="FIXED")
    bm.normal_update()
    bm.verts.index_update()
    bm.faces.index_update()
    verts = list(bm.verts)
    pos = [world @ v.co for v in verts]
    faces = [tuple(v.index for v in f.verts) for f in bm.faces]
    incident = [{f.index for f in v.link_faces} for v in verts]
    layers = list(bm.loops.layers.uv.values())
    charts = [{(loop.face.index, v.index): tuple(loop[layer].uv)
               for v in verts for loop in v.link_loops} for layer in layers]
    watched = None
    if uv_policy:
        name, width, height, limit = uv_policy
        if width <= 0 or height <= 0 or not isfinite(limit) or limit < 1:
            raise ValueError("invalid UV stretch policy")
        watched = next((chart for layer,chart in zip(layers, charts) if layer.name == name), None)
        if watched is None:
            raise ValueError(f"missing protected UV layer {name!r}")

        def stretch(ids, uv):
            pixels = [(u*width,v*height) for u,v in uv]
            return metric([pos[i] for i in ids], pixels)[0] or float("inf")

        ceilings = [max(limit,stretch(face,[watched[j,v] for v in face])) for j,face in enumerate(faces)]
    locked = set()
    for v in verts:
        if not v.is_manifold or not v.link_faces:
            locked.add(v.index)
        for chart in charts:
            if len({chart[f, v.index] for f in incident[v.index]}) > 1:
                locked.add(v.index)

    def area_normal(face):
        a, b, c = (pos[i] for i in face)
        return (b-a).cross(c-a)

    normals = [area_normal(f).normalized() for f in faces]
    cutoff = cos(radians(crease))
    for edge in bm.edges:
        if (edge.seam or not edge.smooth or not edge.is_contiguous or
                len(edge.link_faces) != 2 or
                edge.link_faces[0].material_index != edge.link_faces[1].material_index or
                normals[edge.link_faces[0].index].dot(normals[edge.link_faces[1].index]) < cutoff):
            locked.update(v.index for v in edge.verts)

    # An accumulated plane quadric evaluated at the surviving endpoint.
    # Using only endpoints keeps exact UVs, animation anchors and quantized positions.
    quadrics = [[0.]*10 for _ in verts]
    for face, n in zip(faces, normals):
        plane = (*n, -n.dot(pos[face[0]]))
        coeff = [a*b*(1 if i==j else 2) for i,a in enumerate(plane) for j,b in enumerate(plane) if i<=j]
        for i in face:
            quadrics[i] = [a+b for a,b in zip(quadrics[i], coeff)]
    coords = [(p.x*p.x,p.x*p.y,p.x*p.z,p.x,p.y*p.y,p.y*p.z,p.y,p.z*p.z,p.z,1.) for p in pos]
    queue, version = [], [0]*len(verts)
    target = max(1, round(len(faces)*ratio))
    count = len(faces)
    parents = {}

    def neighbors(i):
        return {v for f in incident[i] for v in faces[f]} - {i}

    def push(a, b):
        if a in locked or b in locked:
            return
        error = max(0., sum(q*x for q,x in zip(quadrics[a], coords[b])))
        if max_error and error > max_error**2:
            return
        penalty = (pos[a]-pos[b]).length_squared * .0005
        heappush(queue, (error+penalty, a, b, version[a], version[b]))

    def legal(a, b):
        shared = incident[a] & incident[b]
        if len(shared) != 2:
            return False
        # Link condition, plus the tetrahedron case (two coincident faces).
        if len(neighbors(a) & neighbors(b)) != 2:
            return False
        other = {frozenset(faces[i]) for i in incident[b]-shared}
        for i in incident[a] - shared:
            src = faces[i]
            dst = tuple(b if v == a else v for v in src)
            if frozenset(dst) in other:
                return False
            n = area_normal(dst)
            if n.length_squared < 1.e-22 or n.normalized().dot(normals[i]) < .72:
                return False
            for chart in charts:
                old = [chart[i,v] for v in src]
                new = [chart[next(iter(incident[b])),b] if v==a else chart[i,v] for v in src]
                du, dv = orient(*old), orient(*new)
                if du*dv <= 0 or abs(dv) < .12*abs(du):
                    return False
                if chart is watched and stretch(dst,new) > ceilings[i] + 1.e-5:
                    return False
        return True

    for i in range(len(verts)):
        for j in neighbors(i):
            push(i, j)
    while queue and count-2 >= target:
        _, a, b, va, vb = heappop(queue)
        if va != version[a] or vb != version[b] or not legal(a, b):
            continue
        src_b = next(iter(incident[b]))
        for i in list(incident[a]):
            if b in faces[i]:
                for j in faces[i]:
                    incident[j].remove(i)
                count -= 1
            else:
                faces[i] = tuple(b if v == a else v for v in faces[i])
                incident[b].add(i)
                for chart in charts:
                    chart[i,b] = chart[src_b,b]
        incident[a].clear()
        parents[a] = b
        quadrics[b] = [x+y for x,y in zip(quadrics[a], quadrics[b])]
        version[a] += 1
        version[b] += 1
        for j in neighbors(b):
            push(b, j)
            push(j, b)
    mapping = {}
    for a, b in parents.items():
        while b in parents:
            b = parents[b]
        mapping[verts[a]] = verts[b]
        for chart, layer in zip(charts, layers):
            uv = chart[next(iter(incident[b])), b]
            for loop in verts[a].link_loops:
                loop[layer].uv = uv
    if mapping:
        bmesh.ops.weld_verts(bm, targetmap=mapping)
        bm.normal_update()
    if len(bm.faces) != count or any(len(f.verts) != 3 for f in bm.faces):
        raise ValueError("unexpected topology after decimation")
    return dict(input=len(faces), target=target, output=count, locked=len(locked),
                collapsed=len(parents), reached=count<=target+1)


def simplify(obj, ratio=.5, crease=48., max_error=0., uv_policy=None):
    """Return an unlinked object and statistics. Never change the input datablock."""
    if not (0 < ratio <= 1 and 0 < crease <= 180 and max_error >= 0 and isfinite(max_error)):
        raise ValueError("invalid LOD settings")
    if obj.data.shape_keys or obj.modifiers or obj.vertex_groups:
        raise ValueError(f"{obj.name}: apply modifiers and freeze weighted deformation first")
    bm = bmesh.new()
    try:
        bm.from_mesh(obj.data)
        stats = reduce_mesh(bm, obj.matrix_world, ratio, crease, max_error, uv_policy)
        result = obj.copy()
        result.data = obj.data.copy()
        if stats["collapsed"]:
            bm.to_mesh(result.data)
            if "strip" in result.data.attributes:
                result.data.attributes.remove(result.data.attributes["strip"])
            result.data.update()
            if result.data.validate(verbose=False):
                raise ValueError(f"{obj.name}: invalid LOD")
    finally:
        bm.free()
    stats["object"] = obj.name
    return result, stats


def write_level(objects, path, ratio, crease=48., max_error=0., uv_policy=None):
    """Write a separate Blender scene. Preserve rigid part IDs and object names."""
    if bpy.data.filepath and path.resolve() == Path(bpy.data.filepath).resolve():
        raise ValueError("LOD output would replace the source")
    scene = bpy.data.scenes.new("Harbour LOD")
    rows, copies = [], []
    try:
        for obj in objects:
            reduced, info = simplify(obj, ratio, crease, max_error, uv_policy)
            rows.append(info)
            reduced.parent = None
            reduced.hide_render = False
            reduced.hide_viewport = False
            reduced.matrix_world = obj.matrix_world
            scene.collection.objects.link(reduced)
            copies.append((obj, reduced, obj.name))
        for obj, reduced, name in copies:
            obj.name = "Source " + name
            reduced.name = name
        path.parent.mkdir(exist_ok=True, parents=True)
        bpy.data.libraries.write(str(path), {scene}, path_remap="RELATIVE_ALL", compress=True)
    finally:
        bpy.data.scenes.remove(scene)
        for obj, reduced, name in copies:
            mesh = reduced.data
            bpy.data.objects.remove(reduced, do_unlink=True)
            bpy.data.meshes.remove(mesh)
            obj.name = name
    return dict(ratio=ratio, input=sum(r["input"] for r in rows),
                output=sum(r["output"] for r in rows), objects=rows)
