"""Angle-weighted normals for a welded, one-normal-per-point export."""
from math import atan2, cos, radians, sqrt


def dot(a, b):
    return a[0]*b[0] + a[1]*b[1] + a[2]*b[2]


def corner_angle(a, p, b):
    u = tuple(x-y for x, y in zip(a, p))
    v = tuple(x-y for x, y in zip(b, p))
    d = dot(u, v)
    return atan2(sqrt(max(0., dot(u, u)*dot(v, v)-d*d)), d)


class SmoothFans:
    """Group by shared edges, never just by a shared point or texture UV."""
    def __init__(self):
        self.fans = {}

    def add(self, indices, coords, normal, group, degrees, face=None):
        assert len(indices) == len(coords) and len(set(indices)) == len(indices)
        for i, index in enumerate(indices):
            after = (i+1) % len(indices)
            angle = corner_angle(coords[i-1], coords[i], coords[after])
            if angle > 1.e-6:
                self.fans.setdefault(index, []).append((
                    (indices[i-1], indices[after]), tuple(normal), angle, group, cos(radians(degrees)), face))

    def resolve(self, index):
        fan = self.fans.get(index, ())
        # With a single byte per point, give the dominant curved fan the
        # normal. Caps and other fans at that point use their own flat light.
        best, axis, faces = 0., None, ()
        left = set(range(len(fan)))
        while left:
            first = min(left)
            left.remove(first)
            patch = [first]
            for i in patch:
                edges, n, _, group, threshold, _ = fan[i]
                for j in sorted(left):
                    other, m, _, material, cutoff, _ = fan[j]
                    if (group == material and (edges[0] in other or edges[1] in other)
                            and dot(n, m) >= max(threshold, cutoff)):
                        left.remove(j)
                        patch.append(j)
            if len(patch) < 2:
                continue
            weight = sum(fan[i][2] for i in patch)
            v = tuple(sum(fan[i][1][k]*fan[i][2] for i in patch) for k in range(3))
            length = sqrt(dot(v, v))
            if length < 1.e-6 or any(dot(fan[i][1], v) < .44*length for i in patch):
                continue
            # Even a flat patch needs smooth shade at the transition to
            # its curved neighbours. Prefer curvature to a flat end cap.
            score = weight + (7 if length < .9999*weight else 0)
            if score > best:
                best, axis = score, tuple(x/length for x in v)
                faces = tuple(fan[i][5] for i in patch)
        return axis, faces
