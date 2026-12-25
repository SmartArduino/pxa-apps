"""Recover the flat paving rectangles split into convex ears in Blender.

Keep the original corner UVs, material, normal and packed solar samples.
Never join neighbours across a drain, a painted line or a UV chart edge.
"""

REPEATING = {"ROAD", "ASPHALT", "TAPE", "SIDEWALK"}


def compact_paving(points, faces):
    result = []
    corners = {}
    area = 0
    for ids, uv, normal, day, night, material, flags in faces:
        key = normal, material, flags
        if not corners:
            surface = key
        if surface != key or normal != (0, 127, 0):
            return faces
        # texture_coords rebases every Blender polygon independently. An
        # ear can therefore start one full repeat away from its neighbour.
        # Unwrap against a shared corner before collecting the outer quad.
        if corners:
            for k, index in enumerate(ids):
                x, _, z = points[index]
                if (x, z) in corners:
                    ref = corners[x, z][1]
                    delta = (ref[0]-uv[2*k], ref[1]-uv[2*k+1])
                    if delta != (0, 0):
                        if material not in REPEATING or any(n % 256 for n in delta):
                            return faces
                        uv = tuple(v + delta[i % 2] for i, v in enumerate(uv))
                    break
            else:
                return faces
        for k, index in enumerate(ids):
            x, y, z = points[index]
            if y != 0:
                return faces
            previous, _, north = points[ids[k - 1]]
            area += previous * z - north * x
            corner = index, uv[2*k:2*k+2], day[k], night[k]
            if corners.setdefault((x,z), corner) != corner:
                return faces
        xs, zs = zip(*corners)
        l, r, b, t = min(xs), max(xs), min(zs), max(zs)
        if area != 2 * (r-l) * (t-b):
            continue
        outline = ((l,b), (r,b), (r,t), (l,t))
        if any(p not in corners for p in outline):
            return faces
        ids, uvs, day, night = zip(*(corners[p] for p in outline))
        result.append((ids, sum(uvs, ()), normal, day, night, material, flags))
        area = 0
        corners.clear()
    if corners:
        return faces
    merged = merge_strips(points, result)
    for i, (ids, uv, normal, day, night, material, flags) in enumerate(merged):
        if material in REPEATING:
            origin = [min(uv[j::2]) // 256 * 256 for j in range(2)]
            uv = tuple(v - origin[k % 2] for k, v in enumerate(uv))
            merged[i] = ids, uv, normal, day, night, material, flags
    return merged


def join(points, a, b, axis):
    """Join consecutive strips only where UV and four light ramps stay continuous."""
    if a[2] != b[2] or a[5:] != b[5:]:
        return
    start, end = ((0, 3), (1, 2)) if axis == 0 else ((0, 1), (3, 2))
    if any(a[0][i] != b[0][j] for i, j in zip(end, start)):
        return
    def coord(face, index):
        return points[face[0][index]][axis]
    length = coord(b, end[0]) - coord(a, start[0])
    if length > 2500:
        return
    t = (coord(a, end[0]) - coord(a, start[0])) / length
    def uv(face, k, channel):
        return face[1][k*2 + channel]
    adjusted = list(b[1])
    for channel in range(2):
        offset = uv(a, end[0], channel) - uv(b, start[0], channel)
        if offset and (a[5] not in REPEATING or offset % 256):
            return
        for i, j in zip(start, end):
            seam = uv(a, j, channel)
            if seam != uv(b, i, channel) + offset:
                return
            outer = uv(b, j, channel) + offset
            if abs(seam - ((1-t)*uv(a, i, channel) + t*outer)) > 1:
                return
            adjusted[2*j+channel] = outer
    for field in (3, 4):
        for i, j in zip(start, end):
            if a[field][j] != b[field][i]:
                return
            for decode in (lambda v: v & 63, lambda v: (v >> 6) * 3):
                estimate = (1-t)*decode(a[field][i]) + t*decode(b[field][j])
                if abs(estimate-decode(a[field][j])) > 2:
                    return
    def pair(field):
        return tuple((a if i in start else b)[field][i] for i in range(4))
    coords = tuple((a[1] if i//2 in start else adjusted)[i] for i in range(8))
    return pair(0), coords, a[2], pair(3), pair(4), *a[5:]


def merge_strips(points, faces):
    while True:
        size = len(faces)
        for axis in (0, 2):
            by_start = {f[0][0]: i for i, f in enumerate(faces)}
            for i, a in enumerate(faces):
                if not a:
                    continue
                j = by_start.get(a[0][1 if axis == 0 else 3])
                if j is not None and faces[j]:
                    merged = join(points, a, faces[j], axis)
                    if merged:
                        faces[i], faces[j] = merged, None
            faces = [f for f in faces if f]
        if size == len(faces):
            return faces
