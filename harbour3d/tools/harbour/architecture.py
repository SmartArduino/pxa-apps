"""Architecture in metres, X right, Z north and height up.
Override floor/wall for terrain splits or specialised atlas addressing.
Call finish() inside Blender to create a mesh with UV and baked light channels.
"""
from math import hypot

class Architecture:
    def __init__(self, name, palette=None, collection=None, distance=90, lighting=3, stages=7):
        self.name=name
        self.palette=palette
        self.collection=collection
        self.distance, self.lighting, self.stages=distance, lighting, stages
        self.shop=0
        self.faces, self.points, self.properties, self.indices=[],[],[],{}

    def floor(self, material, x,z,X,Z,h, light, uv=None, shade=(0,0), flags=0, down=False):
        u,v,w,d=uv or (0,0,X-x,Z-z)
        self.polygon(material,((x,z,h),(X,z,h),(X,Z,h),(x,Z,h)),light,shade,
                     ((u,v+d),(u+w,v+d),(u+w,v),(u,v)),(0,0,-1 if down else 1),flags)

    def wall(self,material,x,z,X,Z,low,high,light,uv=None):
        w,h=uv or (hypot(X-x,Z-z),high-low)
        self.polygon(material,((x,z,high),(X,Z,high),(X,Z,low),(x,z,low)),light,
                     uv=((0,0),(w,0),(w,h),(0,h)),normal=(Z-z,x-X,0))

    def polygon(self, material, points, light, shade=(0,0), uv=None, normal=None, flags=0, vertex_light=None):
        if uv is None:
            uv = ((0, 0), (1, 0), (1, 1), (0, 1)) if len(points) == 4 else ((0, 0), (1, 1), (0, 1))
        if vertex_light is None:
            steps = (0, 0, 1, 1) if len(points) == 4 else (0, 1, 1)
            vertex_light = [(round(light[0] + shade[0] * step), round(light[1] + shade[1] * step)) for step in steps]
        corners = [(tuple(round(value, 6) for value in point), (u, 1 - v), intensity)
                   for point, (u, v), intensity in zip(points, uv, vertex_light, strict=True)]
        if normal is not None:
            from .mesh_checks import signed_area
            if signed_area(*(item[0] for item in corners[:3]),normal)<0:
                corners.reverse()
        indices = []
        for point, _, _ in corners:
            if point not in self.indices:
                self.indices[point] = len(self.points)
                self.points.append(point)
            indices.append(self.indices[point])
        assert len(indices) in (3, 4) and len(set(indices)) == len(indices), (self.name, points)
        self.faces.append(indices)
        self.properties.append((material, corners, flags))

    def floor_inset(self, base, rect, height, light, tile, inset, tile_light, turn=False):
        """Cut a flush insert into a rectangular floor without splitting its outer edges.

        Four trapezoids keep the original face's UV phase and corner positions.
        The insert owns the entire hole, even from a grazing camera angle.
        """
        x,z,X,Z = rect
        l,b,r,t = inset
        assert x < l < r < X and z < b < t < Z, (rect, inset)
        def ring(a,c,A,C):
            return ((a,C,height),(a,c,height),(A,c,height),(A,C,height))
        outside, inside = ring(*rect), ring(*inset)
        for i in range(4):
            points = (outside[i-1],outside[i],inside[i],inside[i-1])
            uv = tuple(((u-x)/(X-x),(Z-v)/(Z-z)) for u,v,_ in points)
            self.polygon(base,points,light,uv=uv,normal=(0,0,1))
        uv = ((0,0),(0,1),(1,1),(1,0))
        self.polygon(tile,inside,tile_light,uv=uv[1:]+uv[:1] if turn else uv,normal=(0,0,1))

    def bay(self, base, start, end, lo, hi, light, inserts=(), shade=(0,0)):
        """Partition a planar bay around rectangular signs or working lights.
        All pieces share their plane, depth and corner grid. UVs on the
        surround are cropped from the original, never stretched or repeated.
        Inserts are (material, left, right, bottom, top, light) in metres.
        """
        x,z = start
        X,Z = end
        width = hypot(X-x, Z-z)
        def point(t,h):
            return x+(X-x)*t/width, z+(Z-z)*t/width, h
        def face(tile, l, r, b, t, level, trim=False):
            if tile is None or r-l < .001 or t-b < .001:
                return
            corners = (point(l,t), point(r,t), point(r,b), point(l,b))
            uv = ((0,0),(1,0),(1,1),(0,1))
            intensity = [level]*4
            if trim:
                uv = tuple(((l+(r-l)*u)/width, (hi-t+(t-b)*v)/(hi-lo)) for u,v in uv)
                intensity = [tuple(round(k+w*v) for k,w in zip(level,shade)) for _,v in uv]
            self.polygon(tile, corners, level, uv=uv, normal=(Z-z,x-X,0), vertex_light=intensity)
        regions = [(0,width,lo,hi)]
        for tile,l,r,b,t,level in inserts:
            found = next(((a,A,h,H) for a,A,h,H in regions
                          if a<=l<r<=A+.00001 and h<=b<t<=H+.00001), None)
            assert found, (self.name, tile, l,r,b,t, regions)
            regions.remove(found)
            a,A,h,H = found
            regions.extend(((a,l,h,H),(r,A,h,H),(l,r,h,b),(l,r,t,H)))
            face(tile,l,r,b,t,level)
        for rect in regions:
            face(base, *rect, light, True)

    def box(self, material, x, z, h, width, depth, height, light, bottom=False, wrap=False, skins=None):
        # A printed face replaces the side of the box. None leaves an
        # opening for a separately authored (e.g. multi-bay) wall.
        X, Z, top = x + width, z + depth, h + height
        skins = skins or {}
        for key, line, factor in (("south",(x,z,X,z),1), ("north",(X,Z,x,Z),1),
                                  ("west",(x,Z,x,z),.78), ("east",(X,z,X,Z),.83)):
            if key in skins:
                if skins[key] is not None:
                    tile, level = skins[key]
                    self.bay(tile, line[:2], line[2:], h, top, level)
            else:
                self.wall(material, *line, h, top, tuple(v*factor for v in light),
                          None if wrap else (1,1))
        uv = None if wrap else (0, 0, 1, 1)
        if "top" not in skins:
            self.floor(material, x, z, X, Z, top, (light[0] + 3, light[1] + 3), uv)
        elif skins["top"] is not None:
            tile, level = skins["top"]
            self.floor(tile, x, z, X, Z, top, level, (0,0,1,1))
        if bottom:
            self.floor(material, x, z, X, Z, h, light, uv, down=True)

    def finish(self):
        import bpy
        if not self.faces:
            return
        mesh = bpy.data.meshes.new(self.name)
        mesh.from_pydata(self.points, [], self.faces)
        assert not mesh.validate(verbose=True), self.name
        mesh.update()
        obj = bpy.data.objects.new(self.name, mesh)
        self.collection.objects.link(obj)
        obj["range_m"], obj["lighting"], obj["stages"] = self.distance, self.lighting, self.stages
        if self.shop: obj["shop"] = self.shop
        uv = mesh.uv_layers.new(name="UVMap")
        chosen = {}
        attrs = {name: mesh.attributes.new(name=name, type="INT", domain="FACE")
                 for name in ([f"{period}_{i}" for period in ("day", "night", "east", "noon") for i in range(4)] + ["flags"])}
        for polygon, (name, corners, flags) in zip(mesh.polygons, self.properties):
            if name not in chosen:
                chosen[name] = len(mesh.materials)
                mesh.materials.append(self.palette[name])
            polygon.material_index = chosen[name]
            if len(corners[0][2])==4: flags |= 8
            attrs["flags"].data[polygon.index].value = flags
            for i, (loop, (_, coords, light)) in enumerate(zip(polygon.loop_indices, corners)):
                uv.data[loop].uv = coords
                if len(light)==4:
                    attrs[f"east_{i}"].data[polygon.index].value = light[2]
                    attrs[f"noon_{i}"].data[polygon.index].value = light[3]
                attrs[f"day_{i}"].data[polygon.index].value = max(1, min(62, light[0]))
                attrs[f"night_{i}"].data[polygon.index].value = max(1, min(62, light[1]))


        return obj
