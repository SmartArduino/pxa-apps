"""Build the Tideport coupe with `blender -b --factory-startup --python tools/build_coupe.py`."""

from math import cos, pi, sin
from pathlib import Path

import bpy
import sys
from mathutils import Vector


compact = "--compact" in sys.argv
OUTPUT = Path(__file__).resolve().parents[1] / "art" / ("coupeLow.blend" if compact else "coupe.blend")

SURFACES = {
    "car_paint": ((0.24, 0.036, 0.053), 0.53, 0.35),
    "car_roof": ((0.61, 0.56, 0.48), 0.27, 0.48),
    "car_glass": ((0.063, 0.092, 0.102), 0.37, 0.20),
    "car_rear": ((0.47, 0.093, 0.053), 0.16, 0.38),
    "car_front": ((0.43, 0.42, 0.36), 0.49, 0.28),
    "car_rim": ((0.20, 0.207, 0.197), 0.39, 0.53),
    "car_trim": ((0.065, 0.066, 0.066), 0.29, 0.55),
    "car_tire": ((0.038, 0.040, 0.039), 0.00, 0.78),
    "car_chrome": ((0.63, 0.65, 0.64), 0.78, 0.26),
}

UV_FULL = ((0, 0), (1, 0), (1, 1), (0, 1))


class MeshBuilder:
    def __init__(self, name):
        self.name = name
        self.vertices = []
        self.indices = {}
        self.faces = []
        self.data = []

    def face(self, points, material, outward, uv=UV_FULL):
        points = [tuple(round(component, 6) for component in point) for point in points]
        points = list(zip(points, uv, strict=True))
        a, b, c = (Vector(entry[0]) for entry in points[:3])
        normal = (b - a).cross(c - a)
        if outward is not None and normal.dot(Vector(outward)) < 0:
            points.reverse()
        indices = []
        for point, _ in points:
            if point not in self.indices:
                self.indices[point] = len(self.vertices)
                self.vertices.append(point)
            indices.append(self.indices[point])
        self.faces.append(indices)
        self.data.append((material, [texture for _, texture in points]))

    def bow_windows(self, belt, roof, front, rear, *, front_only=False, radius=.012):
        """One shared section through pillars, seals and moving panes.

        Work on the assembled shell before assigning hinge origins. Interpolate
        the original UVs so the blade texture still spans the whole screen.
        """
        cut = belt + .58*(roof-belt)
        source = list(zip(self.faces, self.data))
        vertices = self.vertices
        self.vertices, self.indices, self.faces, self.data = [], {}, [], []
        for ids, (material, uv) in source:
            ring = [(vertices[i], t) for i,t in zip(ids,uv)]
            def emit(poly):
                # Retain the parent's winding even when bending a thin
                # quarter-window seal rotates its normal through 90 degrees.
                self.face([p for p,t in poly], material, None, [t for p,t in poly])

            cuts = {}
            for i, (p,t) in enumerate(ring):
                q,u = ring[(i+1)%len(ring)]
                if (p[2]<cut)==(q[2]<cut): continue
                # Always evaluate from the lower end, including the copy
                # of this edge on the other side of a door hinge.
                if q[2]<p[2]: p,q,t,u=q,p,u,t
                if front_only and p[1]<-.47: continue
                # Intersect a common height, not a fraction of each edge.
                # A narrow quarter light has much shorter inner seals.
                t_cut=(cut-p[2])/(q[2]-p[2])
                x,y,z = Vector(p).lerp(Vector(q),t_cut)
                dy = max(-1,min(1,y/(front if y>=0 else -rear)))
                # Keep upright pillars straight in side elevation. Only the
                # sloping screens bow longitudinally. Do not bend the B post.
                rake = min(1., abs(q[1]-p[1])/.40)
                offset = (radius*(1 if x>0 else -1), radius*dy*rake, .003*rake)
                cuts[i] = (tuple(Vector((x,y,z))+Vector(offset)), tuple(Vector(t).lerp(Vector(u),t_cut)))
            if not cuts:
                emit(ring)
            elif len(cuts)==1:
                # The coupe's B pillar joins the uncut rear quarter light.
                i,mid = next(iter(cuts.items()))
                seq=ring[i:]+ring[:i]
                emit([seq[0],mid,seq[-1]])
                emit([mid,*seq[1:]])
            else:
                assert len(cuts)==2
                i,j=cuts
                for poly in ([cuts[i],*ring[i+1:j+1],cuts[j]],
                             [cuts[j],*ring[j+1:],*ring[:i+1],cuts[i]]):
                    # Crown across the width, with the centre shared by
                    # both halves. Leave the bonnet and roof edges intact.
                    if material in ('car_glass','WIPERS','GLASS') and poly[0][0][0]*poly[-1][0][0]<0:
                        p,t=poly[0]
                        q,u=poly[-1]
                        middle=(Vector(p)+Vector(q))*.5
                        middle.y+=(radius+.021)*(1 if middle.y>0 else -1)
                        middle.z+=.010
                        mid=(tuple(middle),tuple((Vector(t)+Vector(u))*.5))
                        for left,right in zip(poly,poly[1:]): emit([left,right,mid])
                    else:
                        emit(poly)

    def object(self, materials):
        mesh = bpy.data.meshes.new(self.name)
        mesh.from_pydata(self.vertices, [], self.faces)
        assert not mesh.validate(verbose=True)
        mesh.update()
        obj = bpy.data.objects.new(self.name, mesh)
        bpy.context.collection.objects.link(obj)
        for material in materials.values():
            mesh.materials.append(material)
        material_indices = {name: i for i, name in enumerate(materials)}
        uv_layer = mesh.uv_layers.new(name="UVMap")
        for polygon, (material, coordinates) in zip(mesh.polygons, self.data, strict=True):
            polygon.material_index = material_indices[material]
            for loop, uv in zip(polygon.loop_indices, coordinates, strict=True):
                uv_layer.data[loop].uv = uv
        return obj


# Original compact coupe. Keep the S13 wheelbase and track, but bring the
# bumpers inboard to suit the wide chase lens. The wheels and cabin stay put.
TAIL, NOSE = -2.005, 2.075
def build_shell(materials):
    skin=MeshBuilder("01 Coupe shell")
    doors=[MeshBuilder("02 Left door"),MeshBuilder("03 Right door")]
    trim=MeshBuilder("04 Front and rear valances")
    # y, half-width at the character line, wheel opening, belt height
    stations=[
      (TAIL,.744,.215,.774),(-1.905,.803,.189,.811),(-1.662,.838,.173,.822),
      (-1.592,.84,.455,.825),(-1.455,.844,.622,.828),(-1.238,.845,.682,.826),
      (-1.019,.845,.622,.824),(-.883,.845,.455,.822),(-.82,.843,.167,.82),
      (-.568,.842,.159,.818),(-.465,.842,.159,.815),(.72,.842,.159,.782),
      (.822,.843,.163,.777),(.884,.844,.455,.774),(1.020,.845,.622,.769),
      (1.237,.845,.68,.761),(1.456,.843,.622,.747),(1.592,.84,.455,.738),
      (1.657,.836,.177,.732),(1.947,.805,.19,.672),(NOSE,.737,.222,.624)]
    rear,front=4,12
    def cross(i,side):
        y,x,sill,belt=stations[i]
        inset=.028 if sill<.24 else 0
        return [(side*(x-inset),y,sill),(side*x,y,belt-.065),
                (side*(x-.034),y,belt),(side*(x-.076),y,belt+.006)]
    # The belt follows the fenders. The roof has its own stations. In particular
    # the B pillar is almost upright and stays on the shell when a door opens.
    roof=[
        (-.861,.641,1.182,1.222), (-.704,.642,1.219,1.257),
        (-.516,.642,1.236,1.279), (-.419,.642,1.241,1.286),
        ( .052,.639,1.238,1.290), ( .166,.634,1.216,1.276),
        ( .255,.625,1.197,1.245),
    ]
    def rail(i,side):
        y,x,z,_=roof[i]
        return side*x,y,z
    def crown(i,side):
        y,x,_,z=roof[i]
        return side*(x-.062),y,z
    def paint_uv(points,zone):
        # Map all facets of a panel into a single island with edge padding.
        result=[]
        for x,y,z in points:
            if zone in ("door","rear","front"):
                a,b={"door":(-.465,.72),"rear":(TAIL,-.465),"front":(.72,NOSE)}[zone]
                u=.016+.968*(y-a)/(b-a)
                v=(.760 if zone=="door" else .510)+.228*(z-.16)/.689
            elif zone=="bonnet":
                u=.25+.285*x
                v=.471-.437*(y-.822)/(NOSE-.822)
            elif zone=="roof":
                u=.75+.303*x
                v=.025+.45*(y+.795)/1.07
            elif zone=="boot":
                u=.75+.284*x
                v=.033+.418*(y-TAIL)/(-1.455-TAIL)
            else:
                u=.75+x*.173
                v=.215+z*.093
            result.append((max(.012,min(.988,u)),max(.012,min(.988,v))))
        return result

    def paint(obj,points,normal,zone="small"):
        obj.face(points,"car_paint",normal,paint_uv(points,zone))

    # A narrow piece of plain rubber from the trim atlas. Keep studs and
    # horizontal seams out of the tiny window posts, even after UV packing.
    rubber=((.055,.51),(.205,.51),(.205,.62),(.055,.62))
    def gasket(obj,points,normal):
        obj.face(points,"car_trim",normal,rubber[:len(points)])
    def window(obj,points,normal):
        centre=sum((Vector(v) for v in points),Vector())*.25
        rim=[tuple(Vector(v).lerp(centre,.069)) for v in points]
        for i in range(4):
            j=(i+1)%4
            gasket(obj,(points[i],points[j],rim[j],rim[i]),normal)
        obj.face(rim,"car_glass",normal,((.05,.05),(.95,.05),(.95,.95),(.05,.95)))

    def side_window(obj,side,bottom,top,inner):
        # Outer loop follows the body and roof exactly. The inner aperture
        # has its own corners. Share all border edges, including the narrow
        # quarter glass, and use one continuous planar UV projection per pane.
        normal=(side,0,.35)
        def point(y,z):
            return (side*(.765-.293*(z-.816)),y,z)
        pane=[point(y,z) for y,z in inner]
        # Bottom may have more segments than the window (wheel arch below).
        sill=[pane[0]]
        for pt in bottom[1:-1]:
            t=(pt[1]-bottom[0][1])/(bottom[-1][1]-bottom[0][1])
            sill.append(tuple(Vector(pane[0]).lerp(Vector(pane[1]),t)))
        sill.append(pane[1])
        for l,r,a,b in zip(bottom,bottom[1:],sill,sill[1:]):
            gasket(obj,(l,r,b,a),normal)
        # Split the glass along the same sill vertices to avoid T-junctions
        # when the camera clips the side of the car.
        upper=pane[2:][::-1]
        def glass(points):
            uv=[(.05+.90*(p[1]+1.24)/1.96,.05+.90*(p[2]-.80)/.45) for p in points]
            obj.face(points,"car_glass",normal,uv)
        if len(top)==2:
            ridge=[upper[0]]
            for pt in bottom[1:-1]:
                t=(pt[1]-bottom[0][1])/(bottom[-1][1]-bottom[0][1])
                ridge.append(tuple(Vector(upper[0]).lerp(Vector(upper[1]),t)))
            ridge.append(upper[-1])
            for l,r,a,b in zip(sill,sill[1:],ridge,ridge[1:]):
                glass((l,r,b,a))
            # A fan keeps the top seal on a single, continuous roof edge.
            gasket(obj,(top[0],top[1],ridge[-1]),normal)
            for l,r in zip(ridge,ridge[1:]):
                gasket(obj,(top[0],r,l),normal)
        else:
            assert len(top)==3 and len(sill)==2
            glass((pane[0],pane[1],pane[3],pane[4]))
            glass((pane[1],pane[2],pane[3]))
            for l,r,a,b in zip(top,top[1:],upper,upper[1:]):
                gasket(obj,(l,r,b,a),normal)
        gasket(obj,(bottom[0],top[0],upper[0],pane[0]),normal)
        gasket(obj,(bottom[-1],top[-1],upper[-1],pane[1]),normal)
    def line(p,z):
        l,h=p[0],p[1]
        return (l[0]+(h[0]-l[0])*(z-l[2])/(h[2]-l[2]),l[1],z)

    # Boundaries are identical coordinates on both sides of a movable seam.
    # Creases are actual facets, never an overlay offset by a few millimetres.
    for i in range(len(stations)-1):
        for j,side in enumerate((-1,1)):
            a,b=cross(i,side),cross(i+1,side)
            part=doors[j] if i==10 else skin
            # Merge the two narrow highlights below the belt at 160x120.
            # Keep every greenhouse edge, door pivot and wheel opening.
            for k,last in ([(0,1),(1,3)] if compact else [(0,1),(1,2),(2,3)]):
                zone="rear" if i<10 else "front" if i>=11 else "door"
                if k == 0 and i in (0, len(stations) - 2):
                    # The bumper is split into three bands. Match its packed
                    # corner positions instead of leaving two T-junctions.
                    end, other = (a, b) if i == 0 else (b, a)
                    level = .397 if i == 0 else .348
                    lo, hi = line(end, level - .070), line(end, level)
                    paint(part,(end[0],other[0],lo),(side,0,0),zone)
                    paint(part,(lo,other[0],hi),(side,0,0),zone)
                    paint(part,(hi,other[0],other[1],end[1]),(side,0,0),zone)
                else:
                    paint(part,(a[k],b[k],b[last],a[last]),(side,0,.48*k),zone)
            if i in (*range(2,8),*range(12,18)):
                ia,ib=(side*.594,*a[0][1:]),(side*.594,*b[0][1:])
                skin.face((a[0],b[0],ib,ia),"car_tire",(0,0,-1))
                skin.face((ia,ib,(side*.594,ib[1],.112),(side*.594,ia[1],.112)),"car_tire",(side,0,0))
        if i<rear or i>=front:
            paint(skin,(cross(i,-1)[3],cross(i,1)[3],cross(i+1,1)[3],cross(i+1,-1)[3]),
                  (0,0,1),"boot" if i<rear else "bonnet")

    for j,side in enumerate((-1,1)):
        shoulder=[cross(i,side)[3] for i in range(len(stations))]
        edge=[rail(i,side) for i in range(len(roof))]
        normal=(side,0,.35)
        # C pillar, fixed quarter light, B pillar, frameless door, A pillar.
        paint(skin,(shoulder[4],shoulder[5],edge[1],edge[0]),normal)
        side_window(skin,side,shoulder[5:10],edge[1:3],
                    [(-1.174,.858),(-.588,.851),(-.541,1.204),(-.686,1.187)])
        gasket(skin,(shoulder[9],shoulder[10],edge[3],edge[2]),normal)
        side_window(doors[j],side,shoulder[10:12],edge[3:6],
                    [(-.444,.849),(.630,.824),(.140,1.181),(.038,1.205),(-.394,1.206)])
        paint(skin,(shoulder[11],shoulder[12],edge[6],edge[5]),normal)
        for i in range(len(roof)-1):
            paint(skin,(edge[i],edge[i+1],crown(i+1,side),crown(i,side)),(side,0,1),"roof")
    for i in range(len(roof)-1):
        paint(skin,(crown(i,-1),crown(i,1),crown(i+1,1),crown(i+1,-1)),(0,0,1),"roof")
    for i,k,direction in ((rear,0,-1),(front,-1,1)):
        left,right=cross(i,direction)[3],cross(i,-direction)[3]
        high_l,high_r=rail(k,direction),rail(k,-direction)
        window(skin,(left,right,high_r,high_l),(0,direction,1))
        paint(skin,(high_l,high_r,crown(k,-direction),crown(k,direction)),(0,direction,1))
    for i,direction in ((0,-1),(-1,1)):
        a=cross(i,direction);b=cross(i,-direction)
        level=.397 if direction<0 else .348
        for start,end,mat in ((a[0][2],level-.070,"car_paint"),(level-.070,level,"car_trim"),
                              (level,a[1][2],"car_rear" if direction<0 else "car_front")):
            trim.face((line(a,start),line(b,start),line(b,end),line(a,end)),mat,(0,direction,0))
        for k,last in ([(1,3)] if compact else [(1,2),(2,3)]):
            trim.face((a[k],b[k],b[last],a[last]),"car_paint",(0,direction,0))
    for j,side in enumerate((-1,1)):
        door=doors[j]
        # One solid mirror on a stem. A dark recessed sill is visible while boarding.
        mirror=[(side*.727,.441,.84),(side*.928,.412,.859),(side*.947,.559,.843),(side*.728,.603,.835)]
        cap=[(x,y,z+.081) for x,y,z in mirror]
        for i,normal in enumerate(((0,-1,0),(side,0,0),(0,1,0),(-side,0,0))):
            k=(i+1)%4
            door.face((mirror[i],mirror[k],cap[k],cap[i]),"car_glass" if not i else "car_paint",normal)
        paint(door,cap,(0,0,1))
        gasket(door,mirror,(0,0,-1))
        trim.face(((side*.64,-.68,.18),(side*.64,.73,.18),(side*.64,.73,.744),(side*.64,-.68,.744)),
                  "car_tire",(side,0,0))
    # Cabin floor closes the shell at the sill (also visible while opening).
    trim.face(((-.816,-.82,.161),(.816,-.82,.161),(.816,.822,.161),(-.816,.822,.161)),"car_tire",(0,0,1))
    for panel in (skin,*doors):
        panel.bow_windows(.83,1.2,.53,-1.12,front_only=True,radius=.014)
    objs=[skin.object(materials),trim.object(materials)]
    for j,door in enumerate(doors):
        obj=door.object(materials)
        obj["part"]=5+j
        objs.append(obj)
    # The opaque windows conceal these surfaces except during boarding.
    # Part 7 is drawn only while one door is open.
    cabin=MeshBuilder("05 Interior")
    def bolster(x,half,back,front,low,high,tilt):
        base=[(x-half,back,low),(x+half,back,low),(x+half,front,low),(x-half,front,low)]
        cap=[(X,Y+tilt,high) for X,Y,_ in base]
        for i,n in enumerate(((0,-1,0),(1,0,0),(0,1,0),(-1,0,0))):
            j=(i+1)%4
            cabin.face((base[i],base[j],cap[j],cap[i]),"car_trim",n)
        cabin.face(cap,"car_trim",(0,0,1))
    for side in (-1,1):
        bolster(.356*side,.24,-.370,-.255,.305,.893,-.115)
        bolster(.356*side,.145,-.467,-.346,.893,1.061,-.025)
    bolster(0,.675,.413,.735,.51,.770,.048)
    interior=cabin.object(materials)
    interior["part"]=7
    # Ensure a complete shared contour around the two doors after millimetre packing.
    def coords(obj):
        return {tuple(round(c*1000) for c in v.co) for v in obj.data.vertices}
    for door in objs[2:]:
        # The merged belt removes one shared vertex at each end of the door.
        assert len(coords(objs[0]) & coords(door)) >= (8 if compact else 10)
    # Check the exported coordinates rather than the editable, unrounded mesh.
    # Every pane must meet either another pane segment or its surrounding seal.
    from collections import Counter
    edges=Counter()
    glazing=[]
    for obj in objs:
        m=obj.data
        for face in m.polygons:
            points=[tuple(round(1000*c) for c in m.vertices[i].co) for i in face.vertices]
            for a,b in zip(points,points[1:]+points[:1]):
                edge=tuple(sorted((a,b)))
                edges[edge]+=1
                if m.materials[face.material_index].name=="car_glass":
                    glazing.append(edge)
    assert glazing and all(edges[e]==2 for e in glazing), [e for e in glazing if edges[e]!=2]
    assert all(count==2 for (a,b),count in edges.items() if min(a[2],b[2])>790), "Open greenhouse seam"
    # A UV projection for any small painted edge or bumper with default UVs.
    for obj in objs:
        m=obj.data
        for poly in m.polygons:
            if m.materials[poly.material_index].name!="car_paint":continue
            uv=m.uv_layers.active.data
            if all(uv[i].uv.x in (0.,1.) and uv[i].uv.y in (0.,1.) for i in poly.loop_indices):
                for loop in poly.loop_indices:
                    u,v=uv[loop].uv
                    uv[loop].uv=(.63+.22*u,.14+.20*v)
            coords=[uv[i].uv.copy() for i in poly.loop_indices]
            area=sum(a.x*b.y-b.x*a.y for a,b in zip(coords,coords[1:]+coords[:1]))
            packed=[(round(255*v.x),round(255*v.y)) for v in coords]
            packed_area=sum(a*d-b*c for (a,b),(c,d) in zip(packed,packed[1:]+packed[:1]))
            if abs(area)<.0005 or not packed_area:
                for loop,(u,v) in zip(poly.loop_indices,UV_FULL):
                    uv[loop].uv=(.63+.22*u,.14+.20*v)
    return [*objs,interior]

def cap(wheel,x,axle,h,material,facing):
    # The sidewall is a cutout disk in the depth buffer. Keep its real
    # axial depth. Its corners do not define tyre-ground contact.
    plane=[(-1,-1),(1,-1),(1,1),(-1,1)]
    wheel.face([(x,axle+h*y,h+h*z) for y,z in plane],material,(facing,0,0),
               [(.5+.5*facing*y,.5+.5*z) for y,z in plane])

def build_wheel(materials, side, axle, height, name):
    wheel = MeshBuilder(name)
    count = 8 if compact else 16
    radius = height
    profile = [(cos(2 * pi * i / count), sin(2 * pi * i / count))
               for i in range(count)]
    inside = [(side * (0.635 if axle>0 else .6325), axle + radius * y, height + radius * z) for y, z in profile]
    outside = [(side * (.83 if axle>0 else .8275), axle + radius * y, height + radius * z) for y, z in profile]
    for i in range(count):
        n = (i + 1) % count
        direction = (0, profile[i][0] + profile[n][0], profile[i][1] + profile[n][1])
        wheel.face((inside[i], inside[n], outside[n], outside[i]), "car_tire", direction,
                   ((i / count, 0), ((i + 1) / count, 0), ((i + 1) / count, 1), (i / count, 1)))
    if compact:
        for ring, label, facing in ((inside, "car_tire", -side), (outside, "car_rim", side)):
            uv = [(0.5 + facing * y * 0.5, 0.5 + z * 0.5) for y, z in profile]
            for i in range(count // 2 - 1):
                indices = (i, i + 1, count-2-i, count-1-i)
                wheel.face(tuple(ring[j] for j in indices), label, (facing, 0, 0),
                           tuple(uv[j] for j in indices))
    else:
        for ring, label, facing in ((inside,"car_tire",-side),(outside,"car_rim",side)):
            cap(wheel,ring[0][0],axle,height,label,facing)
    return wheel.object(materials)


def setup():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    materials = {}
    for name, (color, metal, roughness) in SURFACES.items():
        material = bpy.data.materials.new(name)
        material.diffuse_color = (*color, 1.0)
        material.use_nodes = True
        shader = material.node_tree.nodes.get("Principled BSDF")
        shader.inputs["Base Color"].default_value = (*color, 1.0)
        shader.inputs["Metallic"].default_value = metal
        shader.inputs["Roughness"].default_value = roughness
        materials[name] = material
    return materials


def verify(objects):
    faces = 0
    triangles = 0
    for obj in objects:
        mesh = obj.data
        faces += len(mesh.polygons)
        mesh.calc_loop_triangles()
        triangles += len(mesh.loop_triangles)
        for polygon in mesh.polygons:
            assert 3 <= len(polygon.vertices) <= 4 and polygon.area > 0.000001, (obj.name, polygon.index)
            corners = [mesh.vertices[i].co for i in polygon.vertices]
            for i in range(len(corners)):
                a, b, c = corners[i - 2], corners[i - 1], corners[i]
                assert (b - a).cross(c - b).dot(polygon.normal) > 0.000001, (obj.name, polygon.index)
        for loop in mesh.uv_layers.active.data:
            assert all(0 <= coordinate <= 1 for coordinate in loop.uv)
    assert triangles <= 800, (faces, triangles)
    print(f"Coupe: {len(objects)} editable meshes, {faces} faces, {triangles} triangles")


def main():
    materials = setup()
    objects = build_shell(materials)
    for side, side_name in ((-1, "left"), (1, "right")):
        objects.append(build_wheel(materials, side, -1.238, .3075, f"Rear {side_name} wheel"))
        objects.append(build_wheel(materials, side, 1.237, .3075, f"Front {side_name} wheel"))
    import sys
    sys.path.insert(0,str(Path(__file__).resolve().parent))
    import coachwork
    coachwork.finish(objects,"coupe",("car_paint","car_roof"),.86)
    verify(objects)

    for screen in bpy.data.screens:
        for area in screen.areas:
            if area.type == "VIEW_3D":
                view = area.spaces.active
                view.shading.color_type = "MATERIAL"
                view.region_3d.view_distance = 6.8
                view.region_3d.view_location = (0, 0, 0.70)
                view.region_3d.view_rotation = Vector((4.1, -6.3, 3.1)).to_track_quat("Z", "Y")

    OUTPUT.parent.mkdir(parents=True, exist_ok=True)
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_as_mainfile(filepath=str(OUTPUT))


if __name__ == "__main__":
    main()
