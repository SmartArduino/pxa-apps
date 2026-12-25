"""Unwrap triangle pairs on a texel grid with subpixel precision. Blender authoring only."""
from collections import defaultdict
from math import ceil
from mathutils import Vector


def patches(obj, selected):
    """Split along hard turns, never along the batching diagonal of a quad."""
    m = obj.data
    strip = m.attributes.get("strip")
    by_edge = defaultdict(list)
    groups, normals = [], []
    for i in selected:
        p = m.polygons[i]
        if strip and strip.data[i].value == 2 and groups and groups[-1][-1] == i-1:
            groups[-1].append(i)
        else:
            groups.append([i])
    for k, group in enumerate(groups):
        normals.append(sum((m.polygons[i].normal for i in group), Vector()).normalized())
        for i in group:
            for e in m.polygons[i].edge_keys:
                by_edge[e].append(k)
    left = set(range(len(groups)))
    while left:
        seed = min(left)
        axis = normals[seed]
        pending = [seed]
        patch = []
        while pending:
            k = pending.pop()
            if k not in left or normals[k].dot(axis) < .30:
                continue
            left.remove(k)
            patch.extend(groups[k])
            for i in groups[k]:
                for e in m.polygons[i].edge_keys:
                    pending.extend(q for q in by_edge[e] if q in left and normals[k].dot(normals[q]) > .43)
        # Choose a tangent from the longest boundary to avoid diagonal
        # slings and thin straps wasting most of their rectangle.
        loops = [j for i in patch for j in m.polygons[i].loop_indices]
        pos = {j: m.vertices[m.loops[j].vertex_index].co for j in loops}
        edges = [m.vertices[b].co - m.vertices[a].co for i in patch
                 for a,b in m.polygons[i].edge_keys if len(set(by_edge[a,b])) > 1 or len(by_edge[a,b]) == 1]
        major = max(edges, key=lambda v: v.length_squared) if edges else axis.orthogonal()
        y = axis.cross(major).normalized()
        x = y.cross(axis)
        yield obj, patch, {j: (p.dot(x),p.dot(y)) for j,p in pos.items()}


def pack(charts, width, height):
    """Pack charts with a one-pixel bleed on all sides, allowing quarter turns."""
    rects = []
    for obj, faces, xy in charts:
        a, b = map(min, zip(*xy.values()))
        c, d = map(max, zip(*xy.values()))
        assert c>a and d>b, (obj.name,faces)
        pos = {j: ((u-a)/(c-a), (v-b)/(d-b)) for j,(u,v) in xy.items()}
        # Leave a bit more area for the face of a coat than a shoe sole.
        factor = 2.3 if obj.name in ("Coat","Canvas bomber") else 1.52 if "Apron" in obj.name or "upper sleeve" in obj.name or "Upper arm" in obj.name else 1
        rects.append((obj, faces, pos, (c-a)*factor, (d-b)*factor))

    def fit(scale):
        sizes = [(max(3,ceil(w*scale))+2, max(3,ceil(h*scale))+2)
                 for _,_,_,w,h in rects]
        skyline = [0]*width
        result = {}
        for i in sorted(range(len(sizes)), key=lambda j: (-max(sizes[j]),-min(sizes[j]))):
            w,h = sizes[i]
            options = ((max(skyline[x:x+a])+b, x, a, b, rot)
                       for a,b,rot in ((w,h,False),(h,w,True)) for x in range(width-a+1))
            bottom,x,a,b,rot = min(options, default=(height+1,0,0,0,0))
            if bottom > height:
                return None
            skyline[x:x+a] = [bottom]*a
            result[i] = x+1,bottom-b+1,a-2,b-2,rot
        return result

    lo, hi = 0, 180
    while hi - lo > 1:
        test = (lo+hi)//2
        if fit(test) is None: hi=test
        else: lo=test
    result = fit(lo)
    if not result:
        raise ValueError("UV islands do not fit with gutters")
    for i, (obj, faces, pos, _, _) in enumerate(rects):
        x,y,w,h,rot = result[i]
        coords = {}
        for j,(u,v) in pos.items():
            if rot: u,v = 1-v,u
            coords[j] = x+u*w,y+v*h
        yield obj, faces, coords
