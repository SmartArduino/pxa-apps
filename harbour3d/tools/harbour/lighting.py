"""Offline shadow rays and static light falloff for the four vertex channels."""
from math import hypot

def bake_ground(x, z, blocks, lights, shelter=0):
    """Light one ground vertex. Blocks use (x0,z0,x1,z1,height,style).
    Lights use (x,z,range,energy). Shelter gives additional canopy occlusion.
    The result is (day, night, morning shadow, noon shadow).
    """
    def blocked(sx, sz, dx, dz, rise):
        for xa, za, xb, zb, height, _ in blocks:
            ax,bx=sorted(((xa-sx)/dx,(xb-sx)/dx))
            az,bz=sorted(((za-sz)/dz,(zb-sz)/dz))
            if max(ax,az,0)<min(bx,bz,height/rise):
                return True
        return False
    def shade(dx,dz,rise):
        rays=((0,0),(.94,0),(-.94,0),(0,1.15),(0,-1.15))
        return sum(blocked(x+sx,z+sz,dx,dz,rise) for sx,sz in rays)
    # Direction to the sun, morning through late afternoon. Quantise the
    # extra two shadow samples to two bits per corner at export time.
    east=shade(.94,-.342,.85)
    noon=shade(.03,-1,3.4)
    day=22-shade(-.94,-.342,.85)*1.85
    day-=4*shelter
    east=min(5,east+3*shelter)
    noon=min(5,noon+4*shelter)
    night = 8
    for lx, lz, radius, intensity in lights:
        distance = hypot(x - lx, z - lz) / radius
        if distance < 1:
            night += intensity * (1 - distance) ** 2 * (1 + 2 * distance)
    return round(day), round(min(night, 35)), round(east*.6), round(noon*.6)




class StaticLightField:
    """Blender-space samples (X, north, height). The trace callback takes
    origin, unit direction, range and returns hit distance or None. Short,
    deterministic hemisphere rays keep occlusion local to recesses and eaves.
    The same point and normal always get the same result across UV seams.
    """
    def __init__(self, trace, lights=(), radius=3.6):
        from math import cos, sin, tau, sqrt
        self.trace = trace
        self.lights = tuple(lights)
        self.radius = radius
        self.rays = []
        for i in range(24):
            z = (2*i+1)/24-1
            r = sqrt(1-z*z)
            a = i*tau*.38196601125
            self.rays.append((r*cos(a), r*sin(a), z))
        self.samples = {}

    def sample(self, point, normal=(0., 0., 1.)):
        key = tuple(round(v*200) for v in point) + tuple(round(v*127) for v in normal)
        if key in self.samples:
            return self.samples[key]
        nx, ny, nz = normal
        x, y, z = origin = tuple(key[i]/200 + normal[i]*.035 for i in range(3))
        total = blocked = 0.
        for dx,dy,dz in self.rays:
            incidence = dx*nx + dy*ny + dz*nz
            if incidence <= .05:
                continue
            weight = incidence*(1+.45*dz)
            total += weight
            hit = self.trace(origin, (dx,dy,dz), self.radius)
            if hit is not None:
                blocked += weight * max(0., 1-hit/self.radius)
        glow = 0.
        for lx,ly,lz,radius,power in self.lights:
            dx,dy,dz = lx-x,ly-y,lz-z
            dist2 = dx*dx+dy*dy+dz*dz
            if not .0025 < dist2 < radius*radius:
                continue
            dist = dist2**.5
            incidence = (dx*nx+dy*ny+dz*nz)/dist
            if incidence <= 0:
                continue
            if self.trace(origin, (dx/dist,dy/dist,dz/dist), dist-.045) is None:
                glow += power*incidence*(1-dist2/(radius*radius))**2
        value = min(1., blocked/max(.001,total)), min(1.,glow)
        self.samples[key] = value
        return value

    @classmethod
    def from_blender(cls, objects, lights):
        from mathutils.bvhtree import BVHTree
        coords, polygons = [], []
        for obj in objects:
            mesh = obj.data
            base = len(coords)
            coords.extend(obj.matrix_world @ vertex.co for vertex in mesh.vertices)
            for face in mesh.polygons:
                polygons.append(tuple(base+v for v in face.vertices))
        tree = BVHTree.FromPolygons(coords, polygons)
        return cls(lambda p,d,r: tree.ray_cast(p,d,r)[3], lights)

    def shade_mesh(self, obj, emissive):
        """Apply to a freshly built mesh once, before material deduplication.
        Leave animated, projected and multi-sun surfaces in their own pipeline.
        """
        mesh = obj.data
        channels = [[mesh.attributes[f"{k}_{i}"].data for i in range(4)] for k in ('day','night')]
        normal_matrix = obj.matrix_world.to_3x3().inverted().transposed()
        changed = 0
        for face in mesh.polygons:
            index = face.index
            if mesh.attributes["flags"].data[index].value & (2|8|16):
                continue
            if mesh.materials[face.material_index].name in emissive:
                continue
            normal = (normal_matrix @ face.normal).normalized()
            for corner, v in enumerate(face.vertices):
                pos = obj.matrix_world @ mesh.vertices[v].co
                ao, lamp = self.sample(pos,normal)
                for channel, adjustment in zip(channels, (-7*ao+1.8*lamp, -4*ao+6*lamp)):
                    attr = channel[corner][index]
                    if attr.value < 31:
                        level = max(1, min(30, attr.value+round(adjustment)))
                        changed += level != attr.value
                        attr.value = level
        return changed

    def probe(self, point):
        """A byte stores daylight occlusion and nighttime incident light."""
        ao, lamp = self.sample(point)
        return round(ao*15)<<4 | round(lamp*15)
