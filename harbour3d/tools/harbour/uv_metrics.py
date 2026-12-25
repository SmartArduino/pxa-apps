"""UV diagnostics. Positions in world metres, texture coordinates in actual texels."""
from math import ceil, isfinite, sqrt
from .mesh_checks import separated


def metric(points, texels):
    """Principal stretch, density (texels/metre) and orientation of a triangle."""
    a, b, c = points
    (x, y), (u, v), (s, t) = texels
    if not all(isfinite(q) for p in (*points, *texels) for q in p):
        raise ValueError("non-finite position or UV")
    e, f = [[j - i for i, j in zip(a, p)] for p in (b, c)]
    u, v, s, t = u - x, v - y, s - x, t - y
    area = sqrt(sum((e[i] * f[i-1] - e[i-1] * f[i])**2 for i in range(3)))
    det = u * t - s * v
    if area <= 1e-12 or abs(det) <= 1e-9:
        return None, 0., 0
    # Trace and determinant of J^T J in an orthonormal surface frame.
    # sigma_max / sigma_min = sigma_max^2 / |det J|, stable on slivers.
    trace = sum((s * i - u * j)**2 + (t * i - v * j)**2 for i, j in zip(e, f)) / area**2
    jac = abs(det) / area
    half = max(1., trace / (2 * jac))
    return half + sqrt(half * half - 1), sqrt(jac), (1 if det > 0 else -1)


def audit(triangles, width, height, limit=4., unique=False):
    """Each input is (object name, polygon index, world triangle, UV in texels).
    Overlap checks are only appropriate for a single, non-repeating atlas.
    """
    if width <= 0 or height <= 0 or limit < 1 or not isfinite(limit):
        raise ValueError("invalid texture extent or stretch limit")
    rows, bounds, ratios = [], [], []
    for name, face, xyz, uv in triangles:
        ratio, density, winding = metric(xyz, uv)
        row = dict(object=name, face=face, stretch=ratio, density=density,
                   mirrored=winding < 0, issues=[])
        rows.append(row)
        if any(x < -1e-5 or y < -1e-5 or x > width + 1e-5 or y > height + 1e-5 for x, y in uv):
            row["issues"].append("outside")
        if not winding:
            row["issues"].append("collapsed")
            continue
        ratios.append(ratio)
        if ratio > limit:
            row["issues"].append("stretch")
        if unique:
            x, y = zip(*uv)
            bounds.append((min(x), max(x), min(y), max(y), len(rows)-1, uv))
    active = []
    for box in sorted(bounds):
        x, end, y, top, idx, tri = box
        active = [other for other in active if other[1] > x]
        for _, _, low, high, j, other in active:
            if high <= y or top <= low or separated(tri, other) or separated(other, tri):
                continue
            for k in (idx, j):
                if "overlap" not in rows[k]["issues"]:
                    rows[k]["issues"].append("overlap")
        active.append(box)
    if not rows:
        raise ValueError("no UV triangles")
    ratios.sort()
    counts = {key: sum(key in r["issues"] for r in rows)
              for key in ("collapsed", "outside", "overlap", "stretch")}
    return dict(triangles=len(rows), limit=limit, counts=counts, width=width, height=height,
                p95=ratios[ceil(.95 * len(ratios))-1] if ratios else None,
                worst=ratios[-1] if ratios else None, faces=rows)


def mesh_triangles(objects, layer, width, height, grid=0):
    """Blender adapter. Optional grid rounds each coordinate to 1/grid texels."""
    def snap(t):
        return round(t * grid) / grid if grid else t
    for obj in objects:
        mesh = obj.data
        uv = mesh.uv_layers.get(layer) if layer else mesh.uv_layers.active
        if uv is None:
            raise ValueError(f"{obj.name}: missing UV layer {layer!r}")
        points = [tuple(obj.matrix_world @ v.co) for v in mesh.vertices]
        for tri in mesh.loop_triangles:
            texels = [(snap(uv.data[i].uv.x * width), snap(uv.data[i].uv.y * height))
                      for i in tri.loops]
            yield obj.name, tri.polygon_index, [points[i] for i in tri.vertices], texels
