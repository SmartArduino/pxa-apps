"""Conservative potential visibility for a street-height camera in an XZ cell.
All input positions use the same integer grid as the exported mesh.
"""
from collections import defaultdict


def rectangles(parts):
    """Join exact neighbours only. Never span a missing door or window."""
    parts = sorted(set(parts))
    while True:
        previous = len(parts)
        for _ in range(2):
            strips = defaultdict(list)
            for a, b, c, d in parts:
                strips[c, d].append((a, b))
            parts = []
            for (c, d), intervals in strips.items():
                line = []
                for a, b in sorted(intervals):
                    if line and a <= line[-1][1]:
                        line[-1] = line[-1][0], max(b, line[-1][1])
                    else:
                        line.append((a, b))
                parts.extend((c, d, a, b) for a, b in line)
        if len(parts) == previous:
            return sorted(parts)


def shadows(eyes, targets, walls, guard, reach):
    """Return [cell, target] proof of occlusion by an opaque rectangle.

    Boxes have XYZ minima followed by XYZ maxima. With positive distances
    a (eye) and b (target) to the plane, the crossing is (b*eye+a*target) /
    (a+b). The extrema of a/(a+b) and the two endpoints bound the full
    bundle, including rays through the middle of the cell. No sampled rays.
    """
    import numpy as np
    eyes = np.asarray(eyes, dtype=np.float64)
    targets = np.asarray(targets, dtype=np.float64)
    hidden = np.zeros((len(eyes), len(targets)), dtype=bool)
    for axis, sign, plane, left, right, sill, head in walls:
        cross = 2 - axis
        if min(right-left, head-sill) <= 2*guard:
            continue
        src = (eyes[:, [axis, axis+3]] - plane)*sign
        dst = (plane - targets[:, [axis, axis+3]])*sign
        # Guard the near plane, both edges and the wall's far cutoff.
        si = np.flatnonzero((src.min(1) > guard) & (src.max(1) < reach))
        ti = np.flatnonzero(dst.min(1) > guard)
        if not len(si) or not len(ti):
            continue
        near, far = src[si].min(1)[:, None], src[si].max(1)[:, None]
        alpha = near / (near + dst[ti].max(1))
        beta = far / (far + dst[ti].min(1))
        block = True
        for i, low, high in ((cross, left, right), (1, sill, head)):
            for k, edge, direction in ((i, low, 1), (i+3, high, -1)):
                p = (eyes[si, k, None] - edge)*direction
                q = (targets[ti, k] - edge)*direction
                block &= (p + (q-p)*alpha > guard) & (p + (q-p)*beta > guard)
        hidden[np.ix_(si, ti)] |= block
    return hidden
