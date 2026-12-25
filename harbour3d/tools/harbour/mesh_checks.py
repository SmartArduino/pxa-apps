"""Validation shared by Blender authoring, packed asset export and host tests."""

def signed_area(a, b, c, normal):
    x, y, z = (v - u for u, v in zip(a, b))
    X, Y, Z = (v - u for u, v in zip(b, c))
    return (y*Z-z*Y)*normal[0] + (z*X-x*Z)*normal[1] + (x*Y-y*X)*normal[2]



def outward(a,b,c,normal):
    return signed_area(a,b,c,normal)>0


def check_face(ids, uv, label="face"):
    """Input has three or four logical corners, before triangle padding."""
    if len(ids) not in (3,4) or len(ids)!=len(set(ids)):
        raise ValueError((label,"repeated or missing corner",ids))
    if len(uv)!=len(ids) or not all(0<=x<=255 and 0<=y<=255 for x,y in uv):
        raise ValueError((label,"invalid packed UV",uv))
    area=sum(a*d-b*c for (a,b),(c,d) in zip(uv,uv[1:]+uv[:1]))
    if not area:
        raise ValueError((label,"collapsed packed UV",uv))
    return area


def separated(a, b):
    # Separating axes of convex polygons. Triangles sharing their diagonal
    # and adjoining quads may touch, but must not cover the same area.
    for (x, y), (u, v) in zip(a, a[1:] + a[:1]):
        def project(pt):
            return (pt[0] - x) * (y - v) + (pt[1] - y) * (u - x)
        p, q = list(map(project, a)), list(map(project, b))
        if max(p) <= min(q) or max(q) <= min(p):
            return True
    return False


def solid(obj, quantize=False):
    """A single closed shell with consistent winding and no folded-through faces."""
    import bmesh
    from mathutils.bvhtree import BVHTree
    bm = bmesh.new()
    bm.from_mesh(obj.data)
    bm.transform(obj.matrix_world)
    if quantize:
        # The PXA mesh stores integer millimetres. Rounding must not
        # introduce a fold or a zero-area triangle along the thin edges.
        for v in bm.verts:
            v.co = tuple(round(c * 1000) / 1000 for c in v.co)
    bm.normal_update()
    assert all(f.calc_area() > 0 for f in bm.faces), obj.name
    assert all(e.is_manifold and e.is_contiguous for e in bm.edges), obj.name
    assert bm.calc_volume(signed=True) > 0, obj.name
    start = next(iter(bm.verts))
    seen, todo = {start}, [start]
    while todo:
        v = todo.pop()
        for edge in v.link_edges:
            other = edge.other_vert(v)
            if other not in seen:
                seen.add(other)
                todo.append(other)
    assert len(seen) == len(bm.verts), obj.name
    tree = BVHTree.FromBMesh(bm)
    bm.faces.ensure_lookup_table()
    for i, j in tree.overlap(tree):
        assert set(bm.faces[i].verts).intersection(bm.faces[j].verts), (obj.name, i, j)
    bm.free()
    return tree
