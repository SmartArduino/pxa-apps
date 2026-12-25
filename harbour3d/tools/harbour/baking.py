"""Selected-to-active geometry transfer for Blender. No scene lights or GPU required."""
from collections import defaultdict
from math import atan2, cos, isfinite, sin, sqrt, tanh
from mathutils import Vector
from mathutils.bvhtree import BVHTree

from .texture_data import samples, write_map


def blend(values, w):
    return values[0]*w[0] + values[1]*w[1] + values[2]*w[2]


def mean_curvature(points, faces):
    """Signed integrated dihedral curvature per barycentric dual area (1/m).
    On an outward-wound sphere the result tends to +1/r. Ignore open edges.
    """
    edges = defaultdict(list)
    area = [0.] * len(points)
    total = [0.] * len(points)
    for face in faces:
        a, b, c = (points[i] for i in face)
        n = (b-a).cross(c-a)
        if n.length_squared <= 1.e-24:
            raise ValueError("degenerate high-poly triangle")
        share = n.length / 6
        n.normalize()
        for i, j in zip(face, (*face[1:], face[0])):
            area[i] += share
            edges[min(i,j), max(i,j)].append((i, n))
    for (i, j), pair in edges.items():
        if len(pair) != 2 or pair[0][0] == pair[1][0]:
            continue
        (start, n), (_, m) = pair
        edge = points[j] - points[i] if start == i else points[i] - points[j]
        angle = atan2(edge.normalized().dot(n.cross(m)), n.dot(m))
        value = .25 * edge.length * angle
        total[i] += value
        total[j] += value
    return [q / a if a else 0. for q, a in zip(total, area)]


class Surface:
    """One isolated projection group. Each can contain multiple high-poly objects."""
    def __init__(self, points, faces, normals):
        if not faces:
            raise ValueError("empty high-poly surface")
        self.points, self.faces, self.normals = points, faces, normals
        self.curve = mean_curvature(points, faces)
        self.tree = BVHTree.FromPolygons(points, faces, all_triangles=True)

    @classmethod
    def evaluated(cls, objects):
        import bpy
        graph = bpy.context.evaluated_depsgraph_get()
        points, faces, normals = [], [], []
        for obj in objects:
            ref = obj.evaluated_get(graph)
            m = ref.to_mesh()
            try:
                offset = len(points)
                world = ref.matrix_world
                matrix = world.to_3x3().inverted().transposed()
                order = (0, 2, 1) if world.is_negative else (0, 1, 2)
                points.extend(world @ v.co for v in m.vertices)
                corners = [(matrix @ n.vector).normalized() for n in m.corner_normals]
                for tri in m.loop_triangles:
                    faces.append(tuple(offset + tri.vertices[i] for i in order))
                    normals.append(tuple(corners[tri.loops[i]] for i in order))
            finally:
                ref.to_mesh_clear()
        return cls(points, faces, normals)

    def project(self, pos, axis, cage):
        # Trace both directions from the low surface. A single ray starting at
        # the outer cage would pick a nearby strap before the jacket itself.
        best = None
        distance = cage
        for direction in (axis, -axis):
            hit, n, face, d = self.tree.ray_cast(pos, direction, distance)
            if hit is not None and n.dot(axis) > .02:
                best, distance = (hit, face), d
        if best is None:
            return None
        hit, idx = best
        face = self.faces[idx]
        a, b, c = (self.points[i] for i in face)
        e, f, delta = b-a, c-a, hit-a
        n = e.cross(f)
        inv = 1. / n.length_squared
        y, z = delta.cross(f).dot(n)*inv, e.cross(delta).dot(n)*inv
        weights = (1-y-z, y, z)
        normal = blend(self.normals[idx], weights).normalized()
        curve = blend([self.curve[i] for i in face], weights)
        return hit, normal, curve, (hit-pos).dot(axis)

    def visibility(self, hit, n, rays, radius):
        if not rays:
            return 1.
        t = n.orthogonal().normalized()
        b = n.cross(t)
        origin = hit + n * (radius * .001)
        blocked = 0.
        for i in range(rays):
            r = sqrt((i+.5)/rays)
            angle = i*2.39996323
            a = t*(r*cos(angle)) + b*(r*sin(angle)) + n*sqrt(1-r*r)
            d = self.tree.ray_cast(origin, a, radius)[3]
            if d is not None:
                blocked += 1-d/radius
        return 1-blocked/rays


class Bake:
    """Write normal (+Y tangent), signed curvature, height, AO and diffuse detail."""
    def __init__(self, width, height, *, cage=.025, curvature_scale=.012, ss=2,
                 rays=8, radius=.045):
        if (min(width, height) < 1 or ss not in (1,2,4) or rays < 0 or
                not all(isfinite(v) and v > 0 for v in (cage, curvature_scale, radius))):
            raise ValueError("invalid geometry bake settings")
        self.w, self.h = width, height
        self.cage, self.scale = cage, curvature_scale
        self.ss, self.rays, self.radius = ss, rays, radius
        self.values = {}
        self.coverage = {}
        self.groups = []

    def transfer(self, low, high, layer, *, smooth_cage=False):
        m = low.data
        uv = m.uv_layers.get(layer) if layer else m.uv_layers.active
        if uv is None:
            raise ValueError(f"{low.name}: no bake UVs")
        m.calc_tangents(uvmap=uv.name)
        world = low.matrix_world
        matrix = world.to_3x3().inverted().transposed()
        parity = -1 if world.is_negative else 1
        points = [world @ v.co for v in m.vertices]
        loops = m.loops
        normals = [(matrix @ v.normal).normalized() for v in (m.vertices if smooth_cage else loops)]
        hits = tested = 0
        for tri in m.loop_triangles:
            xyz = [points[i] for i in tri.vertices]
            coords = [(uv.data[i].uv.x*self.w, uv.data[i].uv.y*self.h) for i in tri.loops]
            ns = [normals[i] for i in (tri.vertices if smooth_cage else tri.loops)]
            ts = [world.to_3x3() @ loops[i].tangent for i in tri.loops]
            sign = parity * loops[tri.loops[0]].bitangent_sign
            for idx, weights, sub in samples(coords, self.w, self.h, self.ss):
                mask = self.coverage.get(idx, 0)
                if mask & (1 << sub):
                    continue
                self.coverage[idx] = mask | (1 << sub)
                tested += 1
                p = blend(xyz, weights)
                axis = blend(ns, weights).normalized()
                sample = high.project(p, axis, self.cage)
                if sample is None:
                    continue
                pos, normal, curve, offset = sample
                tangent = blend(ts, weights)
                tangent = (tangent-axis*tangent.dot(axis)).normalized()
                bitangent = axis.cross(tangent)*sign
                ao = high.visibility(pos, normal, self.rays, self.radius)
                bend = tanh(curve * self.scale)
                # Subtract the low-frequency lobe already handled by vertex
                # lighting. Keep dynamic lights and the moving sun out of RGB.
                gain = 1 + .31*(normal.z-axis.z) + .095*bend - .44*(1-ao)
                values = (normal.dot(tangent), normal.dot(bitangent), normal.dot(axis),
                          bend, offset/self.cage, ao, max(.65, min(1.28, gain)), 1)
                acc = self.values.setdefault(idx, [0.]*len(values))
                for i, v in enumerate(values):
                    acc[i] += v
                hits += 1
        m.free_tangents()
        self.groups.append(dict(object=low.name, low=len(m.loop_triangles),
                                high=len(high.faces), samples=tested, hits=hits))

    def stats(self):
        tested = sum(g["samples"] for g in self.groups)
        hits = sum(g["hits"] for g in self.groups)
        return dict(groups=self.groups, samples=tested, hits=hits,
                    miss_fraction=1-hits/tested if tested else 1.,
                    width=self.w, height=self.h, cage=self.cage,
                    curvature_scale=self.scale, ss=self.ss, rays=self.rays, radius=self.radius)

    def save(self, directory, gutter=2):
        directory.mkdir(parents=True, exist_ok=True)
        def byte(q):
            return max(0, min(255, round(q)))
        def grey(q):
            return (byte(q),)*3
        size = self.w*self.h
        maps = {k: [c]*size for k, c in (
            ("normal", (128,128,255)), ("curvature", grey(128)), ("height", grey(128)),
            ("ao", grey(255)), ("detail", grey(128)), ("coverage", grey(0)))}
        for idx in self.coverage:
            maps["coverage"][idx] = (237,49,31)
        for idx, acc in self.values.items():
            x, y, z, curve, offset, ao, gain, _ = [v/acc[-1] for v in acc]
            normal = Vector((x, y, z)).normalized()
            maps["normal"][idx] = tuple(byte(127.5+127.5*q) for q in normal)
            maps["curvature"][idx] = grey(127.5 + 127.5*curve)
            maps["height"][idx] = grey(127.5 + 127.5*offset)
            maps["ao"][idx] = grey(255*ao)
            maps["detail"][idx] = grey(128*gain)
            maps["coverage"][idx] = grey(255*acc[-1]/self.coverage[idx].bit_count())
        # Only grow into empty texels, leaving actual ray misses visible.
        filled = set(self.coverage)
        edge = list(self.values)
        for _ in range(gutter):
            more = []
            for i in edge:
                for j in (i-self.w, i+self.w, i-1, i+1):
                    if j in filled or j < 0 or j >= size or abs(j%self.w-i%self.w) > 1:
                        continue
                    filled.add(j)
                    more.append(j)
                    for name, pixels in maps.items():
                        if name != "coverage":
                            pixels[j] = pixels[i]
            edge = more
        for name, pixels in maps.items():
            write_map(directory/(name+".png"), self.w, self.h, pixels)
