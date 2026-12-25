"""Build the Tideport district with Blender in background mode.

blender -b --factory-startup --python-exit-code 1 --python tools/build_district.py
"""

from bisect import bisect_left, bisect_right
from collections import defaultdict
from functools import cache
from math import ceil, hypot
from pathlib import Path
import re

import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "harbour3d" / "tools"))
from harbour.architecture import Architecture
from harbour.lighting import bake_ground, StaticLightField
sys.path.insert(0, str(Path(__file__).resolve().parent))
from atlas import cells, atlas_uv, shop_tiles
from neighborhood import streetscape,loft,tree
import bpy
from mathutils import Vector


ROOT = Path(__file__).resolve().parents[1]
ART = ROOT / "art"
DAY, NIGHT, ALWAYS = 1, 2, 3
ALL_STAGES, PARCEL_STAGES = 7, 5
AT_YARD, INSTALLED = 4, 8
DOUBLE, SEA, BLADE, DECAL = 1, 2, 4, 16
# Mark before atlas packing. Other cells on the same pages are solid walls.
WALL_ART = {"NOTICE", "POSTERS", "FAN", "SODA", "CONTAINER", "PANTRY", "ARCADE",
            "BAR", "BOARD", "BLINDS", "SWITCH", "DIAL", "BREAKER", "WAYBILL", "REPAIRSHOP"}

COLORS = {
    "CEM": "818176", "SHUT": "59554d", "ROAD": "686660", "ASPHALT":"484749", "TAPE": "c2b27e",
    "IRON": "44443d", "HULL": "4f5d50", "WAKE": "515f5f", "WIND": "70736a",
    "CAB": "a29c84", "LAMP": "c9b578", "NUM": "937936", "NOTICE": "928569",
    "TRIM": "43413d", "DECK": "9d7d44", "CRANE": "8b6241", "WALL": "948879",
    "BRICK": "826759", "STORE": "635645", "CURB": "8e846f", "WINDOWS": "7d8074",
    "NEON": "693a30", "NEON2": "4e5b65", "WOOD": "896e4c", "STONE": "827969",
    "SIDEWALK": "8b8174", "PANEL":"564831", "TYRE":"181615",
}


COLORS.update({name:"928579" for name in cells})
COLORS.update({name:"887d6f" for name in shop_tiles})

def bind_texture(material):
    filename = ART / "baked" / (material.name + ".png")
    if not filename.is_file():
        return
    tree = material.node_tree
    texture = tree.nodes.get("District Tile") or tree.nodes.new("ShaderNodeTexImage")
    texture.name = "District Tile"
    texture.location = (-350, 260)
    texture.interpolation = "Closest"
    texture.image = bpy.data.images.load(str(filename), check_existing=True)
    texture.image.filepath = "//baked/" + filename.name
    tree.links.new(texture.outputs["Color"], tree.nodes["Principled BSDF"].inputs["Base Color"])


def materials():
    result = {}
    for name, rgb in COLORS.items():
        srgb = [int(rgb[i:i + 2], 16) / 255 for i in (0, 2, 4)]
        color = tuple(c / 12.92 if c < 0.04045 else ((c + 0.055) / 1.055) ** 2.4 for c in srgb)
        material = bpy.data.materials.new(name)
        material.diffuse_color = (*color, 1)
        material.use_nodes = True
        shader = material.node_tree.nodes["Principled BSDF"]
        shader.inputs["Base Color"].default_value = (*color, 1)
        shader.inputs["Roughness"].default_value = 0.82
        if name in {"IRON", "CRANE", "TRIM"}:
            shader.inputs["Metallic"].default_value = 0.35
        bind_texture(material)
        result[name] = material
    return result


class District:
    def __init__(self, palette):
        self.palette = palette
        self.collections = {}

    def group(self, section, name, distance=91, lighting=ALWAYS, stages=ALL_STAGES):
        if section not in self.collections:
            collection = bpy.data.collections.new(section)
            bpy.context.scene.collection.children.link(collection)
            self.collections[section] = collection
        return Geometry(self.collections[section], self.palette, name, distance, lighting, stages)


def hillside(z):
    # Keep the two rising streets and their level junctions in sync with terrain().
    return min(3,max(0,(-56.25-z)*.16))+min(4.25,max(0,(-87.5-z)*.17))

class Geometry(Architecture):
    def __init__(self, collection, palette, name, distance, lighting, stages):
        self.collection = collection
        self.palette = palette
        self.name = name
        self.distance = distance
        self.lighting = lighting
        self.stages = stages
        self.points = []
        self.indices = {}
        self.faces = []
        self.properties = []
        self.flat_z = None
        self.shop = 0
        # Use the downhill entrance as the datum for each rigid building.
        # The rear wall extends below the uphill pavement. Slabs stay level.
        if name.startswith("Block "): self.flat_z=footprints("blocks")[int(name.split()[1])][3]
        elif name.startswith("Foundry "): self.flat_z=footprints("southLots")[int(name.split()[1])][3]
        elif name.startswith(("Outer block ","Outer trim ")): self.flat_z=footprints("extensions")[int(name.split()[2])][3]

    def polygon(self, material, points, light, shade=(0, 0), uv=None, normal=None, flags=0, vertex_light=None):
        # Points are X, north, height in Blender. UV input has image origin at the top left.
        if self.name!="Hill seawall" and not flags&SEA and not self.name.startswith("Kowloon waterfront"):
            origin=None if material=="SIDEWALK" and self.name.startswith("Outer block ") else self.flat_z
            points=[(x,z,h+max(0,min(1.6,(x-28)*.2))+hillside(z if origin is None else origin)) for x,z,h in points]
        super().polygon(material,points,light,shade,uv,normal,flags,vertex_light)

    def floor(self, material, x0, z0, x1, z1, h, light, uv=None, shade=(0, 0), flags=0, down=False):
        if self.flat_z is None and not flags&SEA:
            for k in (-112.5,-87.5,-75,-56.25):
                if z0<k<z1:
                    u,v,du,dv=uv or (0,0,(x1-x0)*.32,(z1-z0)*.32)
                    split=dv*(z1-k)/(z1-z0)
                    self.floor(material,x0,k,x1,z1,h,light,(u,v,du,split),shade,flags,down)
                    self.floor(material,x0,z0,x1,k,h,light,(u,v+split,du,dv-split),shade,flags,down)
                    return
        span = uv or (0, 0, (x1 - x0) * .32, (z1 - z0) * .32)
        ow, oh, width, height = span
        nx, nz = ceil((x1 - x0) / 12.5), ceil((z1 - z0) / 12.5)
        # All tiles in a strip have matching boundary vertices and wave phases.
        if flags&SEA:
            nx=ceil((x1-x0)*6/25) if -50<=x0<25 else 2
            nz=ceil((z1-z0)/4) if z0<80 else 2
        for ix in range(nx):
            for iz in range(nz):
                a, b, c, d = ix / nx, (ix + 1) / nx, iz / nz, (iz + 1) / nz
                x, X = x0 + (x1 - x0) * a, x0 + (x1 - x0) * b
                z, Z = z0 + (z1 - z0) * c, z0 + (z1 - z0) * d
                if material=="ROAD" and h==0 and not flags and self.distance==145:
                    # Outer roads use the same UV datum and grade as the city grid.
                    # Partition the existing slab, never add paint above it.
                    for (u,v,U,V),surface in inlaid((x,z,X,Z), material):
                        self.polygon(surface, ((u,V,0),(U,V,0),(U,v,0),(u,v,0)),
                                     (24,16) if surface=="TAPE" else light,
                                     uv=[(px*.32,-pz*.32) for px,pz in ((u,V),(U,V),(U,v),(u,v))],
                                     normal=(0,0,1))
                    continue
                tex = ((ow + width * a, oh + height * (1 - d)), (ow + width * b, oh + height * (1 - d)),
                       (ow + width * b, oh + height * (1 - c)), (ow + width * a, oh + height * (1 - c)))
                low = (light[0] + shade[0] * (1 - d), light[1] + shade[1] * (1 - d))
                gradient = shade[0] * (d - c), shade[1] * (d - c)
                self.polygon(material, ((x, Z, h), (X, Z, h), (X, z, h), (x, z, h)),
                             low, gradient, tex, (0, 0, -1 if down else 1), flags)

    def wall(self, material, x, z, X, Z, low, high, light, uv=None, shade=(0, 0), flags=0):
        if material in WALL_ART:
            flags |= DECAL
        length = hypot(X - x, Z - z)
        width, height = uv or (length / 4, (high - low) / 3)
        if material in cells:
            nx,ny=max(1,round(width)),max(1,round(height))
            if nx>1 or ny>1:
                for ix in range(nx):
                    for iy in range(ny):
                        aa,bb=ix/nx,(ix+1)/nx
                        lo,hi=low+(high-low)*iy/ny,low+(high-low)*(iy+1)/ny
                        tile=material
                        if material=="BALCONY":
                            # Adjacent flats share the same bay dimensions, not the same tenants.
                            n=(round(x*7+z*3)+ix*11+iy*5+ix*iy*3)%13
                            tile=("LAUNDRY","ACWINDOW","DRYING","MINTFLAT",material)[n%5]
                        self.wall(tile,x+(X-x)*aa,z+(Z-z)*aa,x+(X-x)*bb,z+(Z-z)*bb,
                                  lo,hi,light,(1,1),shade,flags)
                return
            width,height=1,1
        nx, ny = ceil(length / 12), ceil((high - low) / 12)
        for ix in range(nx):
            a, b = ix / nx, (ix + 1) / nx
            ax, az = x + (X - x) * a, z + (Z - z) * a
            bx, bz = x + (X - x) * b, z + (Z - z) * b
            for iy in range(ny):
                c, d = iy / ny, (iy + 1) / ny
                lo, hi = high - (high - low) * d, high - (high - low) * c
                tex = ((a * width, c * height), (b * width, c * height),
                       (b * width, d * height), (a * width, d * height))
                top = light[0] + shade[0] * c, light[1] + shade[1] * c
                gradient = shade[0] * (d - c), shade[1] * (d - c)
                self.polygon(material, ((ax, az, hi), (bx, bz, hi), (bx, bz, lo), (ax, az, lo)),
                             top, gradient, tex, (Z - z, x - X, 0), flags)

@cache
def footprints(name):
    source = (ROOT / "simulation.hpp").read_text()
    table = re.search(rf"\b{name}\[\]\s*=\s*\{{(.*?)\}};", source, re.S).group(1)
    return [tuple(float(part.strip().rstrip("f")) for part in row.split(","))
            for row in re.findall(r"\{([^{}]+)\}", table)]


def blade(group, tile, x, z, X, Z, low, high):
    # Give the reverse side its own UV winding so the lettering reads from both streets.
    u, v = tile % 4 * .25, tile // 4 * .5
    pad = .006
    uv = ((u+pad,v+pad),(u+.25-pad,v+pad),(u+.25-pad,v+.5-pad),(u+pad,v+.5-pad))
    dx, dz = X-x, Z-z
    length = hypot(dx,dz)
    ex, ez = dz*.046/length, -dx*.046/length
    for side in (-1,1):
        a,b,c,d = (x,z,X,Z) if side==1 else (X,Z,x,z)
        a, b, c, d = a+side*ex,b+side*ez,c+side*ex,d+side*ez
        group.polygon("NEON", ((a,b,high),(c,d,high),(c,d,low),(a,b,low)),
                      (24,34),uv=uv,flags=BLADE,normal=(side*dz,-side*dx,0))
    group.wall("TRIM",X-ex,Z-ez,X+ex,Z+ez,low,high,(15,9),(1,2),flags=DOUBLE|BLADE)
    group.wall("IRON",x,z,X,Z,high,high+.075,(17,11),(1,1),flags=DOUBLE|BLADE)


DOOR_HEAD = 2.52

def door_sign(g, x, lo, hi, side, cafe):
    # The transom IS the fascia. Use reading order separately on both sides.
    a,b = (lo,hi) if side > 0 else (hi,lo)
    v = 24 if cafe else 48
    uv = tuple(((64+du)/192,(v+dv)/192) for du,dv in ((1,1),(63,1),(63,23),(1,23)))
    g.polygon("PANEL", ((x,a,2.97),(x,b,2.97),(x,b,DOOR_HEAD),(x,a,DOOR_HEAD)),
              (29,37),uv=uv,normal=(side,0,0))


def buildings(city):
    for i, (x0, z0, x1, z1, h, style) in enumerate(footprints("blocks")):
        if i==14:continue  # Purpose-built market shell below.
        dx, dz = x1 - x0, z1 - z0
        thin = min(dx, dz) < 1
        block = city.group("02 Buildings", f"Block {i:02} shell")
        street = city.group("02 Buildings", f"Block {i:02} shop fittings", 29)
        roof = city.group("02 Buildings", f"Block {i:02} roof vent", 34)
        upper = "CEM" if style == 2 else "WINDOWS" if style == 4 else "WALL"
        ground = "STORE" if style in (1, 3) else "SHUT" if style == 2 else "BRICK"
        window_pitch = (9, 8) if upper == "WINDOWS" else (8, 5.5) if upper == "WALL" else (4, 2.75)
        if style==0 or i in (10,13,14,19): upper="BALCONY"
        if style==4: upper="OFFICE"
        if upper=="BALCONY": window_pitch=(4.4,2.92)
        if style==2: ground="SHUTBLUE" if i%3 else "BULKHEAD"
        if style==1 or style==3: ground=("STORE","CAFE","STORE","SHUTBLUE")[i%4]
        if i==10: ground="TEAWINDOW"
        if i==13: ground="ROAST"
        if not thin:
            if i in (11,15,18,21,24,29,32):
                ground=("TAILOR","HERBS","ROAST")[i%3]
            if i in (9,16,20,23,30,34): ground="ROLLER"
            if i in (9,13,16,19,22,30,32): upper,window_pitch="PINKFLAT",(4.2,5.7)
            if i in (8,21,29,31,33): upper,window_pitch="MILL",(5.1,6.7)
            if i in (12,15,23,35): upper,window_pitch="MINTFLAT",(4,3.1)
        facades = ((x0, z0, x1, z0, 0, -1, dx, (22, 11)), (x1, z1, x0, z1, 0, 1, dx, (16, 9)),
                   (x0, z1, x0, z0, -1, 0, dz, (15, 9)), (x1, z0, x1, z1, 1, 0, dz, (24, 11)))
        for x, z, X, Z, nx, nz, length, light in facades:
            if thin and ((i in (4,5) and nx==1) or (i in (6,7) and nx==-1)):
                # Recess returns meet at the jamb. Keep only the exposed strip.
                if nx==-1:
                    if i==6: Z+=.5
                    else: z-=.5
                else:
                    continue
            if thin or length < 2:
                block.wall("CEM" if thin else upper, x, z, X, Z, 0, h, light, shade=(-3, -3))
                continue
            block.wall(upper, x, z, X, Z, 3, h, light,
                       (length / window_pitch[0], (h - 3) / window_pitch[1]), (-2, -2))
            # Bare residential masonry uses the continuous 64 px brick repeat.
            if style == 0 and ground == "BRICK":
                block.wall("BRICK",x,z,X,Z,0,3,light,shade=(-4,-4))
                continue
            # Set the shop pitch once so the sign centres, columns and shop windows agree.
            trade={"ROAST":7, "TAILOR":8, "HERBS":9, "ROLLER":10}.get(ground)
            bays=max(1,round(length/4))
            lamps=29 if ground=="TEAWINDOW" else 23 if ground in ("ROAST","HERBS","TAILOR") else 18 if ground in ("STORE","CAFE") else light[1]-2
            tx, tz = (X - x) / length, (Z - z) / length
            # Bake the pier and lintel into each bay. Posters and notices
            # keep their full texture resolution in wall cutouts.
            bay_width = length / bays
            for j in range(bays):
                first, last = j*bay_width, (j+1)*bay_width
                tile = {"BRICK": "BRICKBAY"}.get(ground, ground)
                if i == 10 and nx == 1:
                    tile = "TEABAY"
                inserts = []
                for index,side,_,door0,door1 in footprints("shops"):
                    if index == i and side == nx:
                        left,right = sorted(((door0-z)*tz-first,(door1-z)*tz-first))
                        if right+.105 > 0 and left-.105 < bay_width:
                            # A door can cross the boundary between two shop windows.
                            if left >= 0:
                                for a,b in ((left-.105,left),(right,right+.105)):
                                    block.wall("PARQUET",x,z+(first+a)*tz,x,z+(first+b)*tz,
                                               0,2.97,(23,21),(1,1))
                                door_sign(block, x, door0, door1, side, i == 10)
                            inserts.append((None,max(0,left-.105),min(bay_width,right+.105),0,2.97,light))
                if j == 0 and style in (1,3) and length>5 and not (i==10 and nx==1):
                    inserts.append(("NOTICE",.55,1.11,.89,1.82,(22,14)))
                if j == bays-1 and style==1 and length>6 and h>5 and (nx or nz<0):
                    inserts.append(("POSTERS",bay_width-1.47,bay_width-.35,.55,2.24,(23,14)))
                if i == 10 and nx == 1 and j == 0:
                    inserts.append(("NOTICE",bay_width-1.03,bay_width-.22,.94,1.85,(21,28)))
                block.bay(tile, (x+tx*first,z+tz*first), (x+tx*last,z+tz*last),
                          0,3,(light[0]-1,lamps),inserts,(-4,-4))
            if trade and length>5 and (nx or nz>0):
                mid=length*(bays//2+.5)/bays
                width=min(3.52,length/bays-.2)
                def pt(along,offset):
                    return (x+tx*along+nx*offset,z+tz*along+nz*offset)
                left,right=mid-width/2,mid+width/2
                # A framed sign set high over the correct window. Projecting
                # signs receive a separate one-sided face in each direction.
                mount=.39 if i not in (13,15) else 1.02
                lo=3.28
                fascia_sign(street,trade,pt(left,mount),pt(right,mount),lo,lo+.98)
                for y in (lo-.056,lo+.98):
                    street.wall("TRIM",*pt(left-.05,mount+.02),*pt(right+.05,mount+.02),y,y+.056,(18,16),(1,1),flags=DOUBLE)
                if length>=8 and (i+int(nz))%2==0:
                    edge=.5 if i%3 else length-.57
                    for y in (4.15,4.95):
                        street.wall("IRON",*pt(edge,.01),*pt(edge,2.52),y,y+.074,(17,15),(1,1),flags=DOUBLE)
                    fascia_sign(street,trade,pt(edge,.47),pt(edge,2.48),4.22,4.95)
            if length>6 and style in (0,1,3) and h>5 and (nx or nz<0):
                def facade_detail(mat,at,w,y,H,depth):
                    street.wall(mat,x+at*tx+nx*depth,z+at*tz+nz*depth,
                                x+(at+w)*tx+nx*depth,z+(at+w)*tz+nz*depth,y,y+H,(23,14),(1,1))
                facade_detail("FAN",1.1,1.12,3.4,.8,.19)
                if style==1:
                    if not (i==10 and nx==1):
                        for n in range(max(1,int(length/4))):
                            a=n*4+.19
                            b=min(length-.15,a+3.6)
                            def point(t,d,h):return (x+t*tx+d*nx,z+t*tz+d*nz,h)
                            street.polygon("CANOPY" if i%2 else "GREENAWNING",
                                (point(a,.18,3.07),point(b,.18,3.07),point(b,.98,2.63),point(a,.98,2.63)),
                                (24,15),flags=DOUBLE)
            if style in (1, 3) and length > 5 and not (i==10 and nx==1):
                ax, az = x + tx * 4.4, z + tz * 4.4
                kind = (1,2,4,5,6,7)[(i+int(nx*2+nz))%6]
                if not trade: blade(street,kind,ax,az,ax+nx*1.22,az+nz*1.22,2.60,5.04)
        if i in (9,11,12,15,18,20,21,23,29,30,32):
            # Brick stair bulkhead, canopy and a gravity tank on the roof.
            roof.box("LIMEWALL",x1-3.5,z0+.6,h,2.5,2.72,1.92,(23,12))
            roof.box("CEM",x1-3.68,z0+.44,h+1.92,2.86,3.02,.16,(24,14))
            from math import sin,cos,tau
            def tank(k,y): return (x1-2.24+.87*cos(k*tau/8),z0+1.86+.87*sin(k*tau/8),h+y)
            for k in range(8):
                roof.polygon("BULKHEAD",(tank(k,3.5),tank(k+1,3.5),tank(k+1,2.08),tank(k,2.08)),(21,13),
                             normal=(cos((k+.5)*tau/8),sin((k+.5)*tau/8),0))
                roof.polygon("TRIM",(tank(k,3.5),tank(k+1,3.5),(x1-2.24,z0+1.86,h+3.5)),(20,10),normal=(0,0,1))
        block.floor("IRON", x0, z0, x1, z1, h, (16, 8))
        if not thin:
            r = min(1.3, min(dx, dz) / 3)
            roof.box("IRON", x0 + r, z0 + r, h - .025, 1.7, 1.5, .97, (20, 10))
        block.finish()
        roof.finish()
        street.finish()


def dining_rooms(city):
    # True openings through the two street fronts. The inside faces and
    # door reveals meet at the collision planes, including the threshold.
    thick = float(re.search(r"shopWall = ([.0-9]+)f", (ROOT/"simulation.hpp").read_text())[1])
    fixtures = footprints("shopFixtures")
    for idx,(block,side,back,lo,hi) in enumerate(footprints("shops")):
        x,z,X,Z,_,_ = footprints("blocks")[int(block)]
        front = X if side > 0 else x
        inner = front-side*thick
        x,X = sorted((back,inner))
        z,Z = z+thick,Z-thick
        cafe = idx == 0
        name = "Bing sutt" if cafe else "Roast kitchen"
        def part(label, distance):
            group = city.group("03 Interiors", name+" "+label, distance)
            group.shop = idx+1
            return group
        room = part("room",36)
        # The shell is cut from the street mesh, so this is the only floor.
        n,m = 4,5
        for j in range(n):
            for k in range(m):
                a,b = x+(X-x)*j/n,x+(X-x)*(j+1)/n
                c,d = z+(Z-z)*k/m,z+(Z-z)*(k+1)/m
                shade = 26 if j in (1,2) and k in (1,3) else 22
                material = "TERRAZZO" if cafe else "PARQUET"
                if (j,k) == ((3,0) if cafe else (0,2)):
                    # The doormat is flush with the floor. Locate it relative
                    # to the opening, inside the swinging-door clearance.
                    l,r = sorted((inner-side*.085,inner-side*(.82 if cafe else .95)))
                    room.floor_inset(material,(a,c,b,d),0,(shade,shade-2),"DOORMAT",
                                     (l,lo+.14,r,hi-.14),(24,22),turn=True)
                else:
                    room.floor(material,a,c,b,d,0,(shade,shade-2),(0,0,1,1))
        room.floor("CEM",x,z,X,Z,2.97,(22,19),(0,0,3,4),down=True)
        for a,b,c,d in ((X,z,x,z),(x,Z,X,Z),
                         (back,z if cafe else Z,back,Z if cafe else z),
                         (inner,lo if cafe else z,inner,z if cafe else lo),
                         (inner,Z if cafe else hi,inner,hi if cafe else Z)):
            room.wall("TILEGREEN" if cafe else "WOOD",a,b,c,d,0,1.03,(22,21), (hypot(c-a,d-b)/1.6,1))
            room.wall("WOOD" if cafe else "TRIM",a,b,c,d,1.03,1.11,(20,19))
            room.wall("PLASTER" if cafe else "LIMEWALL",a,b,c,d,1.11,2.97,(28,27),shade=(-5,-4))
        door_sign(room,inner,lo,hi,-side,cafe)
        a,b = sorted((inner,front))
        room.wall("PARQUET",b,lo,a,lo,0,DOOR_HEAD,(25,23))
        room.wall("PARQUET",a,hi,b,hi,0,DOOR_HEAD,(24,23))
        room.floor("LAMP",a,lo,b,hi,DOOR_HEAD,(32,38),(0,0,1,1),down=True)
        room.polygon("SILL",((a,lo,0),(a,hi,0),(b,hi,0),(b,lo,0)),
                     (25,23),normal=(0,0,1))
        room.finish()
        g=part("service",36)
        counter,booth1,booth2,seat = fixtures[idx*4:idx*4+4]
        a,c,b,d = counter
        edge = b if cafe else a
        left,right = sorted((edge,edge-side*.72))
        face = "east" if cafe else "west"
        # The staff aisle is reserved behind the till. Each glazed display
        # replaces a cabinet face; wood, steel and dishes have physical depth.
        def cabinet(j,count,tile,light):
            skins={face:(tile,light)}
            if j: skins["south"]=None
            if j+1<count: skins["north"]=None
            return skins
        for j in range(3):
            k=c+(d-c)*j/3
            tile = ("BAR","PANTRY","FREEZER")[j] if cafe else ("FREEZER","BAR","PANTRY")[j]
            g.box("WOOD",left,k,0,right-left,(d-c)/3,.93,(21,19),skins=cabinet(j,3,tile,(27,26)))
        g.box("PARQUET",left-.05,c,.93,.82,d-c,.095,(25,25),skins={"top":("SLABS",(32,29))})
        for j in range(4):
            k=c+(d-c)*j/4
            l,r=sorted((back+.04*side,back+.41*side))
            tile = ("PANTRY","BAR","PANTRY","BLINDS")[j] if cafe else ("PANTRY","ROAST","ROAST","BAR")[j]
            g.box("WOOD",l,k,.87,r-l,(d-c)/4,1.65,(20,18),skins=cabinet(j,4,tile,(29,32)))
        for j in range(3):
            mid = d-.59-j*.86 if cafe else c+.53+j*.78
            g.box("PARQUET",left+.11,mid-.24,1.025,.49,.48,.16+j*.09,(24,23),
                  skins={"top":("STEAMER" if cafe else "SEAFOOD",(29,29))})
        g.box("TRIM",left+.1,d-1.15 if not cafe else c+2.16,1.025,.5,.46,.34,(22,21),
              skins={face:("DIAL",(29,30))})
        g.finish()

        g=part("dining",31)
        fabric="BOOTH" if cafe else "PARQUET"
        def porcelain(tile, cx, cz, radius, rise):
            # Six-sided, flared enamel rim. Two quads share a diameter.
            ring = ((1,0),(.5,.866),(-.5,.866),(-1,0),(-.5,-.866),(.5,-.866))
            def rim(i, top):
                u,v = ring[i]
                r = radius if top else radius*.72
                return (cx+r*u,cz+r*v,.785+rise*top)
            for i in range(6):
                g.polygon("JADETOP",(rim(i-1,0),rim(i,0),rim(i,1),rim(i-1,1)),(28,26))
            for indices in ((0,1,2,3),(3,4,5,0)):
                uv = tuple((.5+.49*ring[i][0],.5-.49*ring[i][1]) for i in indices)
                g.polygon(tile,tuple(rim(i,1) for i in indices),(31,29),uv=uv)
        for place,(a,c,b,d) in enumerate((booth1,booth2,seat)):
            for at,sign in ((d,-1),(c,1)) if d-c>1 else ((d,-1),):
                k = at if sign>0 else at-.56
                g.box("PARQUET",a,k,0,b-a,.56,.43,(21,19),skins={"top":(fabric,(27,26))})
                g.box(fabric,a,at if sign>0 else at-.14,.43,b-a,.14,.59,(23,21))
            if d-c>1:
                mid=(c+d)*.5
                g.box("IRON",(a+b)*.5-.09,mid-.1,0,.18,.2,.7,(18,15))
                g.box("PARQUET",a+.07,mid-.38,.7,b-a-.14,.76,.085,(22,21),
                      skins={"top":("JADETOP",(29,27))})
                g.box("WOOD",a+.14,mid-.16,.785,.135,.32,.08,(21,20),
                      skins={"top":("CHOPSTICKS",(29,26))})
                porcelain("TEACUP",a+.45,mid+(.18 if place else -.16),.07,.098)
                if place == idx:
                    porcelain("RICEDISH",a+.82,mid+(.11 if place else -.11),.18,.043)
                elif cafe:
                    g.box("WOOD",a+.68,mid-.14,.785,.30,.30,.085,(24,23),
                          skins={"top":("STEAMER",(29,26))})
        # A tear-off calendar over the end of the banquette, away from the
        # wall fan. Omit the back face, which would coincide with plaster.
        if cafe:
            g.box("WOOD",x+3.00,Z-.045,1.43,.62,.045,.81,(16,14),
                  skins={"north":None,"south":None})
            g.bay("WOOD",(x+3.00,Z-.045),(x+3.62,Z-.045),1.43,2.24,(16,14),
                  (("CALENDAR",.045,.575,1.50,2.17,(29,27)),))
        # A wall fan, backlit menu and fluorescent pendants are separate
        # solids. No labels are drawn over an existing cabinet or light.
        g.box("WOOD",x+1.45,z+.025,1.51,2.64,.105,.95,(19,18),
              skins={"north":("BOARD" if cafe else "ROAST",(30,32))})
        g.box("IRON",X-1.56,Z-.29,1.85,.81,.23,.81,(18,16),skins={"south":("FAN",(27,25))})
        for cx in (x+2.04,X-2.04):
            for cz in (z+2.48,Z-2.48):
                g.box("TRIM",cx-.81,cz-.135,2.69,1.62,.27,.16,(20,19))
                g.floor("LAMP",cx-.81,cz-.135,cx+.81,cz+.135,2.69,(36,42),(0,0,1,1),down=True)
                g.box("IRON",cx-.06,cz-.05,2.85,.12,.1,.12,(18,16))
        g.finish()


def rooms(city):
    for i, (x0, z0, x1, z1, height, _) in enumerate(footprints("rooms")):
        name, (cx, cz) = (("Warehouse", (-35, 46)), ("Shop", (10, -38.5)))[i]
        room = city.group("03 Interiors", name + " roof and signage")
        room.floor("IRON", x0, z0, x1, z1, height + .008, (8, 8), down=True)
        room.floor("IRON", x0, z0, x1, z1, height + .018, (14, 9))
        room.wall("NUM", x1 + .03, z0 + .64, x1 + .03, z0 + 2.23, 1.4, 2.92, (29, 29), (1, 1), flags=DECAL)
        room.wall("PARQUET", x1 + .04, z0 + 2.2, x1 + .04, z1 - 2.2, height - .91, height - .13, (28, 28), (5, 1), flags=DECAL)
        blade(room,1 if i else 5,x1+.03,z1-1.5,x1+1.22,z1-1.5,height-2.46,height-.08)
        room.finish()
        loft(city,i,footprints("lofts")[i])
        inside = city.group("03 Interiors", f"Inside{i} ceiling and shelves", 25)
        for j in range(3):
            z = z0 + 1 + j * 2.44
            inside.box("PANTRY" if i else "CRATE", x0 + .56, z, 2.8, 1.28, 1.93, 1.82 if i else 1.02 + j * .26, (20, 16))
            inside.box("IRON", x0 + .5, z, height - .33, x1 - x0 - 1, .24, .34, (12, 12), True, True)
        inside.box("IRON", cx - .93, cz, height - .53, 1.86, .25, .2, (14, 14), True)
        inside.floor("LAMP", cx - .90, cz, cx + .90, cz + .26, height - .56, (45, 45), (0, 0, 2, 1), down=True)
        inside.finish()
        parcel = city.group("03 Interiors", name + " parcel", 33, stages=PARCEL_STAGES)
        parcel.box("WOOD", cx - .36, cz - .3, .03, .72, .60, .54, (22, 22))
        parcel.finish()


def ferry(city):
    ship = city.group("05 Port", "Ferry", 127)
    # The rub rail and black rubbing strakes occupy holes in the shell.
    # There is exactly one surface on any ray, even at reciprocal-Z ties.
    # The rows meet on the same sloping stem and stern, keyed to waterline.
    def end_x(y, port):
        t = (y + .8) / 4.4
        return -32 - 3*t if port else .5 + 2.5*t

    for z in (76, 83.4):
        outward = (0, -1 if z == 76 else 1, 0)
        for bottom, top in zip((-.8,.64,1.60,2.47,2.91),(.64,1.60,2.47,2.91,3.6)):
            edges = [-25.5, -16., -6.5]
            if z == 76 and bottom == .64:
                edges += [-31 + i*5 + j for i in range(7) for j in (0,1)]
            edges = [None] + sorted(set(edges)) + [None]
            for a,b in zip(edges,edges[1:]):
                def ends(y):
                    return (end_x(y,True) if a is None else a,
                            end_x(y,False) if b is None else b)
                l,r = ends(top)
                L,R = ends(bottom)
                band = bottom == 2.47
                pad = z == 76 and bottom == .64 and ((l+r)/2+31)%5 < 1 and -31 <= l <= -1
                points = ((l,z,top),(r,z,top),(R,z,bottom),(L,z,bottom))
                # World-aligned UVs continue through every split, including
                # the two tapered end bays. Rebase by whole repeats.
                shift = int((l+35)//9.5)
                uv = tuple(((x+35)/9.5-shift,(3.6-y)/4.4) for x,_,y in points)
                ship.polygon("TRIM" if band or pad else "HULL", points,
                             (8,8) if band else (12,12) if pad else (23,13),
                             uv=None if band or pad else uv, normal=outward)
    for low, high, normal in ((-32, -35, (-1, 0, 0)), (.5, 3, (1, 0, 0))):
        ship.polygon("HULL", ((high, 76, 3.6), (high, 83.4, 3.6), (low, 83.4, -.8), (low, 76, -.8)), (20, 11), normal=normal)
    ship.floor("CAB", -35, 76, 3, 83.4, 3.6, (23, 14))
    # Whole window bays allow the distant filtered page to wrap cleanly.
    for x,z,w,d,lo,hi,n in ((-32,76.01,31,7.2,3.6,5.93,8),(-29,76.5,26,6.2,5.93,7.8,7)):
        for x1,z1,x2,z2,count in ((x,z,x+w,z,n),(x+w,z+d,x,z+d,n),
                                 (x,z+d,x,z,2),(x+w,z,x+w,z+d,2)):
            for j in range(count):
                def point(k):
                    return x1+(x2-x1)*k/count,z1+(z2-z1)*k/count
                ship.wall("WIND", *point(j), *point(j+1), lo, hi, (22,18), (1,1))
        if hi < 7.8:
            ship.floor("CAB", x,z,x+w,z+d,hi,(23,14))
    ship.box("CAB", -29.5, 76, 7.8, 27, 7.1, .27, (23, 11), bottom=True, wrap=True)
    ship.box("CRANE", -21, 77, 8.07, 3.8, 3, 3.48, (26, 17))
    ship.box("IRON", -21, 77, 11.55, 3.8, 3, .49, (13, 13))
    ship.box("IRON", -7, 76.035, 8.07, .22, .26, 4.83, (16, 16))
    ship.box("IRON", -8.4, 75.98, 11.4, 3, .2, .16, (14, 14), True)
    ship.finish()


def floating_store(city):
    # Independent streaming groups under the sea-level datum. Only the steel
    # hold cover, rescuer, passengers and launch require articulated meshes.
    def unit(name, reach=22):
        return city.group("05 Port", "Barge " + name, reach)
    shell=unit("shell",31)
    # Stem and transom flare towards the weather deck. The black rub rail
    # replaces a strip of hull planking and has no coincident backing face.
    outline=((14,100),(24,100),(24,114.8),(22.2,117.4),(19,118.65),(15.8,117.4),(14,114.8))
    for (x,z),(X,Z) in zip(outline,outline[1:]+outline[:1]):
        for lo,hi,mat,light in ((-.77,.28,'HULL',(16,10)),(.28,.53,'TRIM',(13,9)),
                                 (.53,2.08,'HULL',(23,15)),(2.08,2.44,'DECK',(26,18))):
            def edge(a,b,h):
                k=max(0,.28-h)*.052
                return (a+(19-a)*k,b+(108-b)*k,h)
            shell.polygon(mat,(edge(x,z,lo),edge(X,Z,lo),edge(X,Z,hi),edge(x,z,hi)),
                          light,normal=(Z-z,x-X,0))
        if z>=114.8 and Z>=114.8:
            shell.polygon('IRON',((19,114.8,2.44),(x,z,2.44),(X,Z,2.44)),(19,15),normal=(0,0,1))
    shell.box('CAB',14.48,109.06,2.44,9,5.31,2.43,(23,14),
              skins={'south':('BLINDS',(22,21))})
    shell.box('TEAL',14.27,108.86,4.87,9.42,5.68,.23,(21,16))
    shell.box('IRON',21.22,111,5.1,1.2,1.53,1.44,(18,12))
    shell.box('TRIM',21.17,110.95,6.54,1.3,1.63,.34,(16,11))
    shell.box('IRON',18.98,110,5.1,.13,.13,3.19,(21,12))
    shell.box('TAPE',17.83,109.88,7.17,2.45,.12,.11,(23,19))
    shell.box('LAMP',18.91,109.94,8.29,.27,.25,.27,(37,38))
    shell.finish()
    deck=unit('work deck',28)
    # The opening exactly fits the coaming on the articulated hold kit.
    for x,X,z,Z in ((14,24,100,104.3),(14,14.75,104.3,108.62),
                    (16.55,19.125,104.3,108.62),(20.335,24,104.3,108.62),
                    (19.125,20.335,104.3,105.719),(19.125,20.335,107.026,108.62),
                    (14,24,108.62,114.8)):
        # One UV origin on both sides of the hatch and the companionway.
        deck.floor('IRON',x,z,X,Z,2.44,(24,17),((x-14)*.32,(114.8-Z)*.32,(X-x)*.32,(Z-z)*.32))
    deck.finish()
    deck=unit('deck fittings',28)
    for x,z,X,Z in ((14,100,24,100),(24,100,24,108.58),(14,108.58,14,103.36),
                    (14,101.64,14,100),(16.55,104.3,16.55,108.62)):
        for h in (2.86,3.35):
            deck.wall('TAPE',x,z,X,Z,h,h+.067,(25,19),flags=DOUBLE)
        for i in range(4):
            u=i/4
            deck.box('IRON',x+u*(X-x)-.04,z+u*(Z-z)-.04,2.44,.08,.08,.98,(18,12))
    deck.box('CAB',16.56,108.61,2.44,4.88,.18,3.49,(22,14),
             skins={'south':None})
    for x in (14,21.44):
        deck.box('BULKHEAD',x,108.61,2.44,2.56,.18,2.39,(21,17))
    deck.box('CONTAINER',22.33,105.36,2.44,1.31,2.65,1.36,(23,17))
    deck.box('CRATE',22.6,104.14,2.44,.92,.96,.94,(21,16))
    deck.finish()
    # Proper tread and riser pairs, descending from the port side to the lit
    # lower compartment. The passage continues underneath the bridge.
    bay=unit('companionway',16)
    for i in range(12):
        y=104.3+.36*i
        h=2.44-.2*i
        bay.floor('DECK',14.75,y,16.55,y+.36,h,(24,19),(0,0,1,1))
        bay.wall('IRON',16.55,y+.36,14.75,y+.36,h-.2,h,(19,13))
    for x in (14.75,16.55):
        bay.wall('HULL',x,104.3,x,108.62,.04,2.44,(19,13),(2,1),flags=DOUBLE)
        x+=.058 if x<15 else -.058
        bay.polygon('TAPE',((x,104.3,3.21),(x,108.62,.81),(x,108.62,.91),(x,104.3,3.31)),
                    (27,22),flags=DOUBLE)
    bay.floor('IRON',14,108.62,24,114.8,.04,(20,16))
    bay.floor('HULL',14,108.62,24,114.8,2.39,(16,13),down=True)
    for x,z,X,Z in ((14,108.62,14,114.8),(14,114.8,24,114.8),(24,114.8,24,108.62),
                    (24,108.62,16.55,108.62),(14.75,108.62,14,108.62)):
        bay.wall('BULKHEAD',x,z,X,Z,.04,2.39,(21,16),(max(1,round(hypot(X-x,Z-z)/2.5)),1))
    for x in (15.6,19,22.4):
        bay.box('LAMP',x-.48,111.2,2.24,.96,.36,.15,(36,36),bottom=True)
        bay.box('IRON',x-.07,114.47,.04,.14,.32,2.35,(21,16))
    bay.finish()
    cargo=unit('cargo and bunks',13)
    for x in (16.84,19.06,21.28):
        cargo.box('IRON',x,113.39,.04,2.09,1.02,.32,(18,13))
        cargo.box('KHAKI',x,113.39,.36,2.09,1.02,.17,(24,20))
        cargo.box('IVORY',x+.16,113.54,.53,.46,.73,.112,(24,19))
    for x,z in ((14.24,112.43),(14.24,113.44),(22.64,109.11),(21.60,109.11)):
        cargo.box('CRATE',x,z,.04,.97,.96,.89,(23,18))
    cargo.box('IRON',18.72,108.67,.04,1.28,.61,1.92,(25,20),
              skins={'north':('BREAKER',(27,22))})
    cargo.box('TAPE',16.56,108.64,.04,.14,.14,2.34,(25,22))
    cargo.finish()
    # Two entirely separate gangways. The western end of the offshore one
    # meets the workboat's starboard boarding gap after it ties up.
    for name,a,b,z,h,H in (('east pier',-8.06,-6.91,66.5,.01,.16),
                            ('boarding ramp',9.12,14.,102.5,.16,2.44)):
        gang=unit(name,22)
        gang.polygon('DECK',((a,z-.86,h),(b,z-.86,H),(b,z+.86,H),(a,z+.86,h)),
                     (26,20),normal=(0,0,1),flags=DOUBLE)
        for edge in (z-.86,z+.86):
            for off in (-.104,.79):
                gang.polygon('TAPE',((a,edge,h+off),(b,edge,H+off),
                        (b,edge,H+off+.09),(a,edge,h+off+.09)),(27,21),flags=DOUBLE)
        gang.finish()
        gang=unit(name+' stanchions',22)
        for edge in (z-.86,z+.86):
            for i in range(5):
                u=i*.25
                gang.box('TRIM',a+(b-a)*u-.035,edge-.035,h+(H-h)*u,.07,.07,.85,(17,14))
        gang.finish()


def harbor(city):
    for i,(x,z,X,Z) in enumerate(footprints("looseCargo")):
        crate=city.group("05 Port",f"LooseCargo{i}",36)
        crate.box("CRATE",x,z,0,X-x,Z-z,.95,(24,15))
        crate.finish()
    for x in range(-150, 150, 25):
        for z in range(56, 152, 24):
            sea = city.group("06 Sea", f"Water {x:+04} {z:03}", 150)
            # Don't run a water polygon through the recessed rescue ladder.
            cells = ((-25,56,-24,69),(-8,56,0,69),(-25,69,0,80)) if (x,z)==(-25,56) else ((x,z,x+25,z+24),)
            for a,b,c,d in cells:
                sea.floor("WAKE",a,b,c,d,-.46,(21,12),
                          (a*.10,-d*.17,(c-a)*.10,(d-b)*.17), flags=SEA)
            sea.finish()
    for x in range(-70, 71, 10):
        if -25 <= x <= -6:
            continue
        seawall = city.group("05 Port", f"Quay {x:+03}", 58)
        # The rising east dock already has a full retaining wall.
        if x < 30:
            seawall.wall("CEM", x - 5, 56, x + 5, 56, 0, .65, (17, 9), (3, 1), flags=DOUBLE)
        elif x==30:
            seawall.wall("CEM",25,56,28,56,0,.65,(17,9),(.9,1),flags=DOUBLE)
        seawall.box("DECK", x - 1, 55.85, .04, 2, .28, .68, (23, 13))
        seawall.finish()
    pier = city.group("05 Port", "Ferry pier", 65)
    # The hatch now belongs to the vessel. Restore the uninterrupted stone quay.
    pier.floor("STONE",-24,56,-8,69,0,(19,10),(0,0,5,5))
    # The water is 46 cm below the walking surface. Close the vertical
    # gap along all three exposed sides, including the ladder recess.
    for x,z,X,Z in ((-24,56,-24,69),(-24,69,-8,69),(-8,69,-8,56)):
        pier.wall("STONE",x,z,X,Z,-.75,0,(18,10),flags=DOUBLE)
    pier.finish()
    footing = city.group("05 Port", "Quay foundation", 100)
    for x,X in ((-75,-24),(-8,28)):
        footing.wall("STONE",x,56,X,56,-.75,0,(18,10),flags=DOUBLE)
    footing.finish()
    pier = city.group("05 Port", "Ferry pier hardware", 65)
    for i in range(-2, 3):
        x = -16 + i * 3.8
        pier.box("DECK", x - 1.5, 68.95, 0, 3, .15, .44, (24, 14))
    for x in (-24, -8):
        for start,end in (((56,61.26),(62.74,65.77),(67.23,69)) if x==-8 else ((56,69),)):
            for h in (.35,.79):
                pier.wall("IRON",x,start,x,end,h,h+.085,(19,12),((end-start)/3,1),flags=DOUBLE)
        for z in range(56, 70, 4):
            pier.box("DECK", x - .18, z, 0, .36, .36, .89, (21, 15))
        for z in (60, 67):
            pier.box("IRON", x - .31, z+.025, -.75, .62, .62, .784, (15, 8))
    for z in (61.55,62.45):
        pier.box("TAPE",-8.06,z-.042,-1.48,.10,.084,2.12,(26,17))
    for h in (-1.4,-1.05,-.7,-.35,0):
        pier.box("DECK",-7.99,61.54,h,.079,.91,.07,(23,17))
    pier.finish()

    # The cabinet closes the gap between the beams. Nothing runs behind the
    # letters, even when distant surfaces quantize to the same depth value.
    gantry = city.group("05 Port", "Pier number gantry", 55)
    xl, xr, front, back, low, high = -17.62, -14.38, 41.86, 42.45, 4.27, 6.44
    for a, b, z in ((xl, xr, front), (xr, xl, back)):
        gantry.wall("NUM", a, z, b, z, low, high, (26, 31), (1, 1))
    gantry.wall("TRIM", xl, back, xl, front, low, high, (17, 12), (1, 1))
    gantry.wall("TRIM", xr, front, xr, back, low, high, (17, 12), (1, 1))
    for height, down in ((low, True), (high, False)):
        gantry.floor("DECK", xl, front, xr, back, height, (18, 13), (0, 0, 1, 1), down=down)
    for a, b in ((-23.4, xl), (xr, -8.68)):
        gantry.box("IRON", a, 42, 5.06, b-a, .30, .35, (15, 11), True)
    for x in (-23.4, -9.0):
        gantry.box("IRON", x, 42, 0, .27, .31, 5.06, (15, 9))
        gantry.box("DECK", x - .14, 41.87, 0, .55, .57, 1.21, (22, 16))
    gantry.box("IRON",-8.99,41.74,.92,.43,.30,.66,(20,12),True,
                skins={"west":("BREAKER",(29,25)), "south":None})
    gantry.bay("BREAKER",(-8.99,41.74),(-8.56,41.74),.92,1.58,(27,23),
               [("LAMP",.05,.38,1.14,1.42,(35,52))])
    for x in (-22.9, -10):
        gantry.wall("LAMP", x, 41.95, x + .75, 41.95, 4.83, 5.08, (21, 54), (1, 1), flags=DECAL)
    gantry.finish()
    ferry(city)
    floating_store(city)

    for x in (-51, 10, 54):
        crane = city.group("05 Port", f"Shore crane {x:+03}", 104)
        for k in (-1, 1):
            z = 54 + k * 1.2
            crane.polygon("CRANE", ((x - 1, z, 8), (x, z, 8), (x - 2, z, 0), (x - 3, z, 0)), (19, 12), flags=DOUBLE)
            crane.polygon("CRANE", ((x, z, 8), (x + 1, z, 8), (x + 3, z, 0), (x + 2, z, 0)), (17, 12), flags=DOUBLE)
        crane.box("CRANE", x - 3, 52.4, 7.5, 6, 3.2, 2.5, (22, 13), True)
        crane.box("WIND", x - 2, 52.6, 10, 2.9, 2.2, 1.6, (17, 17))
        for z in (53.78, 54.22):
            crane.polygon("CRANE", ((x, z, 10), (x + 1.5, z, 10), (x + 6.75, z, 15), (x + 5.6, z, 15.4)), (23, 14), flags=DOUBLE)
            crane.polygon("CRANE", ((x + 5.6, z, 15.4), (x + 6.75, z, 15), (x + 12, z, 20), (x + 11.2, z, 20.8)), (23, 14), flags=DOUBLE)
            crane.polygon("IRON", ((x - 2, z, 10), (x - 1.7, z, 10), (x - 3.7, z, 17.5), (x - 4, z, 17.5)), (12, 12), flags=DOUBLE)
        crane.polygon("IRON", ((x - 4, 54, 17.5), (x - 4, 54, 17.22), (x + 11.5, 54, 20.51), (x + 11.5, 54, 20.8)), (12, 12), flags=DOUBLE)
        crane.wall("TRIM", x + 11.5, 54, x + 11.67, 54, 12, 20.3, (13, 13), (1, 1), flags=DOUBLE)
        crane.box("DECK", x + 11.1, 53.8, 11, .93, .4, 1, (20, 20), True)
        crane.finish()


def lighting(city, x, z):
    light = city.group("04 Street Lights", f"Streetlamp {x:+05.1f} {z:+03.0f}", 49)
    arm = 1 if x < -16 else -1
    light.box("IRON", x - .073, z - .073, 0, .146, .146, 5.12, (19, 10))
    light.box("IRON", x + min(0, 1.25 * arm), z - .075, 5.12, 1.25, .15, .12, (19, 11), True)
    x += arm * 1.16
    light.box("LAMP", x - .34, z - .16, 4.96, .68, .32, .17, (22, 54), True)
    light.finish()


def arcade(city):
    ice = city.group("02 Buildings", "Ice house arcade", 38)
    ice.floor("IRON", -22.35, 13, -19.96, 24, 2.85, (15, 8), (0, 0, 2, 4), flags=DOUBLE)
    ice.wall("DECK", -19.96, 13, -19.96, 24, 2.73, 2.91, (18, 11), (8, 1), flags=DOUBLE)
    for z in (13.04, 18.4, 22.8):
        ice.box("IRON", -22.35, z, 2.58, 1.61, .13, .15, (16, 11), True)
        ice.box("IRON", -22.27, z, 0, .12, .12, 2.58, (15, 9))
    # Keep both sides of the blade and its brackets above the last
    # arcade post, clear of the entire 14.4..19.35 m fascia and balcony.
    post = 22.86
    blade(ice,0,-21.69,post,-20.05,post,2.98,6.02)
    for y in (3.16,5.72):
        ice.box("TRIM",-22.35,post-.06,y,.68,.12,.09,(14,9),True)
    ice.wall("REDCANVAS",-19.931,13,-19.931,24,2.48,2.78,(25,24),(5,1),flags=DOUBLE)
    for z in (15.28,19.84,22.16):
        ice.box("WOOD",-22.14,z,2.28,.05,.048,.49,(14,11))
        # Red glass pendants and brass collars below the arcade.
        from math import cos,sin,tau
        for k in range(6):
            def ring(n,y,r):
                return (-22.115+cos(n*tau/6)*r,z+.024+sin(n*tau/6)*r,y)
            ice.polygon("LAMP",(ring(k,2.34,.094),ring(k+1,2.34,.094),
                        ring(k+1,1.99,.18),ring(k,1.99,.18)),(25,46),normal=(cos((k+.5)*tau/6),sin((k+.5)*tau/6),0))
        ice.box("DECK",-22.208,z-.075,1.945,.19,.19,.052,(21,26),True)
    counter=city.group("03 Interiors","Ice house takeout window",32)
    # Leave a bay for the vending machine at 19.55 .. 20.48.
    counter.box("WOOD",-22.28,17.09,.03,.54,2.32,.83,(20,18))
    counter.box("TILEGREEN",-22.33,17.05,.86,.68,2.43,.14,(26,25))
    for j in range(3):
        z=17.22+j*.71
        top=1.14 if j!=1 else 1.29
        counter.box("DECK",-22.21,z,1,.46,.52,top-1,(22,22),skins={"top":("STEAMER",(28,31))})
    counter.finish()
    ice.box("LAMP", -22.18, 16.25, 2.21, .23, .25, .4, (22, 53), True)
    ice.finish()

    # The gully covers are cut directly into the pavement by ground().
    for j,z in enumerate((13.19,23.74)):
        fitting=city.group("02 Buildings","Arcade downpipe "+str(j),21)
        fitting.box("IRON",-22.12,z,.08,.14,.14,2.47,(20,13))
        for h in (.24,1.62):
            fitting.box("TRIM",-22.138,z-.02,h,.184,.18,.082,(21,14))
        fitting.finish()
    # Reflectors and a recessed fluorescent strip under the actual canopy.
    # One shaded face per side, no lamp geometry in the walking volume.
    for j,z in enumerate((15.56,19.31,22.29)):
        fixture=city.group("02 Buildings","Arcade tube "+str(j),19)
        fixture.floor("IRON",-21.47,z-.73,-21.16,z+.73,2.791,(14,15),(0,0,1,1),down=True)
        fixture.floor("LAMP",-21.38,z-.68,-21.24,z+.68,2.744,(28,38),(0,0,1,1),down=True)
        fixture.wall("TRIM",-21.155,z-.73,-21.155,z+.73,2.73,2.8,(20,18),(1,1))
        fixture.finish()


LIGHTS = tuple((x, z, 5.8, 17) for x in (-47.44, -21.04, 31.24)
               for z in (-45, -22, 5, 24, 43)) + ((-21.8, 16.4, 4.4, 13), (-16, 42, 6.3, 8),
                  (-21.32, 15.56, 3.25, 7), (-21.32, 19.31, 3.9, 12), (-21.32, 22.29, 3, 8),
                  (-10.45, 15.18, 4.8, 12), (-10.48, 20.51, 4.4, 9),
                  (10.88, 24.56, 3.4, 12), (15.09, 24.56, 3.4, 12))


@cache
def ground_light(x, z):
    shelter=max(0,min(1,(x+23.15)*2,(-19.25-x)*.9,(z-12.45)*1.7,(24.55-z)*1.7))
    return bake_ground(x,z,footprints("blocks"),LIGHTS,shelter)


def cut_rectangle(rect, zone):
    x0, z0, x1, z1 = rect
    a, b, c, d = max(x0, zone[0]), max(z0, zone[1]), min(x1, zone[2]), min(z1, zone[3])
    if c - a < .005 or d - b < .005:
        return None, [rect]
    outside = ((x0, z0, a, z1), (c, z0, x1, z1), (a, z0, c, b), (a, d, c, z1))
    return (a, b, c, d), [r for r in outside if r[2] - r[0] >= .005 and r[3] - r[1] >= .005]


def ground_faces(points):
    # Clip convex ears, retaining every point placed along an adjoining rectangle's edge.
    def corner(a, b, c):
        return (b[0] - a[0]) * (c[1] - b[1]) - (b[1] - a[1]) * (c[0] - b[0])

    def convex(poly):
        return all(corner(poly[i - 2], poly[i - 1], poly[i]) > 0.000001 for i in range(len(poly)))

    def area_twice(poly):
        return sum(a[0] * b[1] - a[1] * b[0] for a, b in zip(poly, poly[1:] + poly[:1]))

    while len(points) >= 3:
        if len(points) <= 4 and convex(points):
            yield tuple(points)
            return
        ear = None
        for i in range(len(points)):
            perimeter = points[i:] + points[:i]
            for count in (4, 3):
                face = perimeter[:count]
                remainder = perimeter[:1] + perimeter[count - 1:]
                if convex(face) and area_twice(remainder) > 0.000001:
                    ear = face, remainder
                    break
            if ear is not None:
                break
        assert ear is not None, points
        face, points = ear
        yield tuple(face)


def road_paint():
    for x in (-54,-16,27):
        for z in range(-72,53,8):
            if z != 24 and all(abs(z-j)>6 for j in (-12,33,-52)):
                yield x-.105,z,x+.105,z+3.84
        for z in range(-132,-86,9):
            yield x-.105,z,x+.105,z+4
    for z in (-52,-12,33):
        for x in range(-72,74,8):
            yield x,z-.1,x+3.9,z+.1
    for z in (57,64,71,78):
        yield -110.1,z,-109.9,z+3
    for z in (83,91):
        yield -114,z,-106,z+.18
    for x in (-114,-106.18):
        yield x,83.18,x+.18,91
    for side in (-1,1):
        for z in (-119,-81,-52,-12,33):
            for dx in range(76,146,9):
                if (side>0 and dx==76 and z in (-52,-12,33)) or (abs(dx-110)<6 and
                        ((side<0 and z in (-81,33)) or (side>0 and z in (-52,-12)))):
                    continue
                x=side*dx
                yield x-2,z-.1,x+2,z+.1
        for i in range(8):
            for j in (0,8,16):
                x=110*side
                z=-137.5+25*i+j
                yield x-.11,z,x+.11,min(z+4,56)
    for i,(x,z) in enumerate(((-110,33),(110,-52),(110,-15),(-110,-81),(-16,27))):
        for side in (-1,1):
            for a,b in (((-3.18,2.12),(2.4,2.93)) if i==0 else ((-3.18,3.18),)):
                yield x+side*3.2-.12,z+a,x+side*3.2+.12,z+b
            for edge in (-1,1):
                a=x+side*2.45
                b=z+edge*(3.05 if i==0 and edge>0 else 3.3)
                yield a-.78,b-.12,a+.78,b+.12


@cache
def paint_grid():
    grid=defaultdict(list)
    for box in road_paint():
        box=tuple(round(v*200)/200 for v in box)
        x,z,X,Z=box
        for i in range(int(x//25),int(X//25)+1):
            for j in range(int(z//25),int(Z//25)+1):
                grid[i,j].append(box)
    return grid


def inlaid(rect, material):
    # Paint takes the place of the underlying road. The union of overlapping
    # strokes has a single owner, including the corners of the loading bays.
    x,z,X,Z=rect
    parts=[rect]
    for i in range(int(x//25),int((X-.001)//25)+1):
        for j in range(int(z//25),int((Z-.001)//25)+1):
            for box in paint_grid().get((i,j),()):
                if box[0]>=X or box[1]>=Z or box[2]<=x or box[3]<=z:
                    continue
                rest=[]
                horizontal=box[2]-box[0]>box[3]-box[1]
                def orient(r):
                    return (r[1],r[0],r[3],r[2]) if horizontal else r
                for piece in parts:
                    inside,outside=cut_rectangle(orient(piece),orient(box))
                    if inside:
                        yield orient(inside),"TAPE"
                    rest.extend(map(orient,outside))
                parts=rest
    for piece in parts:
        yield piece,material


def ground(city):
    tiles = defaultdict(list)
    vertical, horizontal = defaultdict(set), defaultdict(set)
    solids = [(x, z, X, Z) for x, z, X, Z, _, _ in footprints("blocks") if min(X - x, Z - z) >= 1]
    interiors = [(x, z, X, Z) for x, z, X, Z, _, _ in footprints("rooms")]
    sidewalks = [(x - .84, z - .84, X + .84, Z + .84) for x, z, X, Z in solids]
    zones = [(zone, name) for areas, name in ((solids, None), (interiors, "STONE"), (sidewalks, "SIDEWALK")) for zone in areas]

    zones=[(interiors[0],"STONE"),(interiors[1],"TERRAZZO")]+zones
    # Keep the runoff strip inside the pavement mesh. Drain covers take
    # priority over stone, and both replace the road, at exactly zero depth.
    for left,right,drains in ((-20.31,-19.95,(9.85,16.05,22.35)),
                              (-12.25,-11.89,(10.42,17.15,21.85))):
        for centre in drains:
            zones.append(((left,centre-.33,right,centre+.33),"GULLY"))
        zones.append(((left,8.84,right,24.8),"KERBSTONE"))
    zones.append(((-25,48.65,0,49),"KERBSTONE"))
    # Use the same shared edge grid and global UV phase as the roads.
    zones.extend([((-22.4,12,-19.95,24.8),"SLABS"),((-9.3,13,-6.8,24.8),"PAVERS"),
                  ((7.6,24.1,18.4,26.38),"PAVERS"),((-48,49,30,56),"QUAYSTONE"),
                  ((-19.95,-48,-12.25,47),"ASPHALT"),((22.9,-68,31.1,45),"ASPHALT"),
                  ((-72,-15,72,-9),"OILROAD")])
    zones.extend([((-46,26,-27,31),"GRASS"),((36,26,73,31),"GRASS"),
                  ((36,47,75,56),"GRAVEL"),((-72,-57,-59,-44),"GRAVEL"),
                  ((-73,47,-47,55),"GRANITE")])

    def add(tile, rectangle, material):
        x, z, X, Z = (round(value * 200) / 200 for value in rectangle)
        if X <= x or Z <= z:
            return
        if material=="SIDEWALK":
            material="SLABS" if z>10 else "PAVERS" if x>6 else material
        if material in ("ROAD","ASPHALT","OILROAD"):
            for rect,surface in inlaid((x,z,X,Z),material):
                record(tile,rect,surface)
        else:
            record(tile,(x,z,X,Z),material)

    def record(tile,rect,material):
        x,z,X,Z=rect
        tiles[tile].append((rect, material))
        vertical[x].update((z, Z))
        vertical[X].update((z, Z))
        horizontal[z].update((x, X))
        horizontal[Z].update((x, X))

    for tx in range(-75, 75, 25):
        for tz in range(-75, 56, 25):
            north = min(56, tz + 25)
            tx_edges = [tx + i * 6.25 for i in range(5)]
            tx_edges=sorted(set(tx_edges+[v for v in (28,36) if tx<v<tx+25]))
            tz_edges = sorted({tz+i*(north-tz)/4 for i in range(5)} | {v*6.25 for v in range(-12,10) if tz<v*6.25<north})
            local = [(lx, lz) for lx, lz, _, _ in LIGHTS if tx < lx < tx + 25 and tz < lz < north]
            for a, b in zip(tx_edges, tx_edges[1:]):
                for c, d in zip(tz_edges, tz_edges[1:]):
                    lamps = [(lx, lz) for lx, lz in local if a + .05 < lx < b - .05 and c + .05 < lz < d - .05]
                    xs = sorted({a, b, *(lx for lx, _ in lamps)})
                    zs = sorted({c, d, *(lz for _, lz in lamps)})
                    for x, X in zip(xs, xs[1:]):
                        for z, Z in zip(zs, zs[1:]):
                            remaining = [(x, z, X, Z)]
                            for zone, material in zones:
                                outside = []
                                for rect in remaining:
                                    inside, rest = cut_rectangle(rect, zone)
                                    if inside and material:
                                        add((tx, tz), inside, material)
                                    outside.extend(rest)
                                remaining = outside
                                if not remaining:
                                    break
                            for rect in remaining:
                                add((tx, tz), rect, "ROAD")

    vertical = {key: sorted(values) for key, values in vertical.items()}
    horizontal = {key: sorted(values) for key, values in horizontal.items()}

    def edge(values, lower, upper):
        return values[bisect_left(values, lower):bisect_right(values, upper)]

    for (tx, tz), surfaces in tiles.items():
        section = city.group("01 Streets", f"Pavement {tx:+03} {tz:+03}", 145)
        for (x, z, X, Z), material in surfaces:
            south = [(vx, z) for vx in edge(horizontal[z], x, X)][:-1]
            east = [(X, vz) for vz in edge(vertical[X], z, Z)][:-1]
            north = [(vx, Z) for vx in reversed(edge(horizontal[Z], x, X))][:-1]
            west = [(x, vz) for vz in reversed(edge(vertical[x], z, Z))][:-1]
            scale = .5 if material == "SIDEWALK" else .32
            # All cut cells share a 6.25 m global phase for padded atlas materials.
            # Split cells at repeat boundaries before the conforming triangulation.
            for polygon in ground_faces(south + east + north + west):
                uv=[(vx*scale,-vz*scale) for vx,vz in polygon]
                if material in ("KERBSTONE","GULLY"):
                    if material == "GULLY":
                        uv=[((vx-x)/(X-x),(Z-vz)/(Z-z)) for vx,vz in polygon]
                    elif z >= 48.65:
                        uv=[((vz-z)/.35, (vx-x)/6.25) for vx,vz in polygon]
                    else:
                        origin = (z+Z)*.5//6.25 * 6.25
                        uv=[((vx-x)/.36 if x < -16 else (X-vx)/.36,
                             (vz-origin)/6.25) for vx,vz in polygon]
                if material in cells:
                    sx=int((x+X)*.5//6.25)*6.25
                    sz=int((z+Z)*.5//6.25)*6.25
                    uv=[((vx-sx)/6.25,1-(vz-sz)/6.25) for vx,vz in polygon]
                section.polygon(material, [(vx, vz, 0) for vx, vz in polygon], (24, 16) if material=="TAPE" else (22, 9),
                                uv=uv,
                                vertex_light=None if material=="TAPE" else [ground_light(vx, vz) for vx, vz in polygon])
        section.finish()


def streets(city):
    ground(city)
    for x in range(-75, 75, 25):
        boundary = city.group("01 Streets", f"South boundary {x:+03}", 100)
        boundary.wall("BRICK", x, -137.5, x + 25, -137.5, 0, 4.1, (16, 8), flags=DOUBLE)
        boundary.finish()
    for x in (-54, -16, 27):
        for z in (-45, -22, 5, 24, 43):
            lighting(city, x + (-6.2 if x == -16 else 5.4), z)
        cross = city.group("01 Streets", f"Crosswalk {x:+03}", 38)
        for i in range(-5, 6):
            cross.floor("CURB", x + i * 1.01, 25.73, x + i * 1.01 + .59, 28, .042, (25, 14), (0, 0, 1, 1))
        cross.finish()
    arcade(city)


def loading_bays(g,mat,x,X,z,h,pitch):
    # Continuous primary mesh, including the shutter and the lit header.
    # Carry both into the shell LOD, leaving no bare wall behind the door.
    n=max(1,round((X-x)/pitch))
    w=(X-x)/n
    g.wall(mat,X,z,x,z,3.56,h,(20,11))
    for j in range(n):
        a=x+j*w
        g.wall("SHUTBLUE" if j%2 else "SHUT",a+w-.38,z,a,z,0,3.28,(22,15),(1,1))
        g.wall("LAMP",a+w-.38,z,a,z,3.28,3.56,(24,37),(3,1))
        g.wall("IRON",a+w,z,a+w-.38,z,0,3.56,(17,10),(.15,1))


def yards(city):
    # The extension shares the old grid's phase and its east-side ramp.
    xs=sorted(set([-75+i*12.5 for i in range(13)]+[28,36]))
    for i,(x,X) in enumerate(zip(xs,xs[1:])):
        g=city.group("01 Streets",f"South apron {i}",145)
        for k in range(5):
            z=-137.5+12.5*k
            g.floor("ROAD",x,z,X,z+12.5,0,(21,10),(x*.32,-(z+12.5)*.32,(X-x)*.32,4))
        g.finish()
    for i,(x,z,X,Z) in enumerate(footprints("southLots")):
        g=city.group("07 South",f"Foundry {i}",81)
        h=4.1+(i%3)*1.78
        mat=("BRICK","IRON","CEM","SHUT")[i%4]
        g.box(mat,x,z,0,X-x,Z-z,h,(20,11),wrap=True,skins={"north":None})
        g.box("DECK",x-.18,z-.18,h,X-x+.36,Z-z+.36,.22,(15,9))
        loading_bays(g,mat,x,X,Z,h,5)
        if i%2==0:
            g.box("RUST",x+1,z+1,h+.23,1.1,1.1,5.3,(20,12))
        g.finish()
    for i,(x,z) in enumerate(((-16,-81),(-16,-119),(27,-119),(27,-81),(-42,-81))):
        g=city.group("07 South",f"Checkpoint {i}",51)
        for dx in (-1,1):
            for k in range(4):
                a=x+dx*(.6+.84*k)
                g.floor("CURB",a-.28,z-1,a+.28,z+1,.035,(26,24),(0,0,1,1))
        if i==4:
            g.box("IRON",x-4,z-3,3.5,8,6,.16,(25,17),True)
            g.wall("NEON",x-2,z-3.01,x+2,z-3.01,3.2,4.2,(22,35),(1,1), flags=DECAL)
        g.finish()
    park=city.group("01 Streets","Promenade",41)
    park.box("BRICK",-8,31.1,0,7,.38,.89,(21,13))
    park.box("CEM",-8,31.065,.89,7,.45,.09,(25,15))
    for x in (-5,-3.16):
        park.box("IRON",x,28.47,0,.16,.47,.44,(17,11))
        park.box("IRON",x,28.92,.44,.16,.09,.50,(17,11))
    for z in (28.42,28.61,28.8):
        park.box("WOOD",-5.18,z,.425,2.36,.17,.065,(24,14))
    park.box("WOOD",-5.18,28.96,.64,2.36,.08,.29,(24,14))
    park.finish()


def west_quay(city):
    # Keep the driving surface and the seawall in the base layer, with the
    # exact UV phase of the approach to avoid a joint across the driveway.
    section = "12 West cargo pier"
    deck = city.group(section, "Breakbulk apron", 145)
    for x, X in ((-131, -125), (-125, -100), (-100, -89)):
        for z in (56, 76):
            deck.floor("ROAD", x, z, X, z+20, 0, (21, 10), (x*.32, -(z+20)*.32, (X-x)*.32, 6.4))
    deck.finish()
    for i, (x, z, X, Z) in enumerate(((-131, 56, -131, 96), (-89, 96, -89, 56), (-131, 96, -89, 96))):
        edge = city.group(section, f"Quay fenders {i}", 100)
        edge.wall("STONE", x, z, X, Z, -.68, .18, (19, 10), flags=DOUBLE)
        edge.wall("TAPE", x, z, X, Z, .18, .41, (25, 20), (14, 1), flags=DOUBLE)
        edge.wall("IRON", x, z, X, Z, .76, .87, (20, 12), flags=DOUBLE)
        for j in range(8):
            t = (j+.5)/8
            u, v = x+(X-x)*t, z+(Z-z)*t
            edge.wall("IRON", u-.08, v-.08, u+.08, v+.08, .41, .76, (17, 14), flags=DOUBLE)
        edge.finish()
    # The two warehouses use the same collision and proxy footprints as
    # other outer blocks. Rollers and cargo numbers face the centre lane.
    for side, wall in ((-1, -118), (1, -102)):
        detail = city.group(section, f"Loading shutters {side}", 40)
        x = wall - side*.06
        for j, z in enumerate((65, 70, 75)):
            a, b = (z, z+4) if side < 0 else (z+4, z)
            detail.wall(("ROLLER", "SHUTBLUE", "CONTAINER")[j], x, a, x, b, .1, 3.4,
                        (22, 16), (1, 1), flags=DECAL)
            detail.wall("LAMP", x, a, x, b, 3.63, 3.87, (28, 52), (1, 1), flags=DECAL)
            detail.box("IRON", min(wall, wall-side*1.22), z, 3.98, 1.22, 4, .14,
                       (23, 14), bottom=True)
        detail.wall("WINDOWS", x, 65, x, 79, 4.22, 5.08, (22, 21), (4, 1), flags=DOUBLE | DECAL)
        detail.finish()

    crane = city.group(section, "West transfer crane gantry", 91)
    for x, h in ((-121.4, 6.49), (-99.6, 5.49)):
        for z in (71, 75):
            crane.box("CRANE", x, z, h, .94, 1.08, 11.6-h, (24, 12))
        crane.box("TAPE", x-.12, 70.8, 11.6, 1.18, 5.43, .76, (22, 19))
    crane.box("CRANE", -124, 72, 12.36, 28, 2.97, 1.35, (25, 15), True, True)
    crane.box("DECK", -115, 71.89, 11.1, 3.4, 3.24, 1.26, (23, 19), True)
    for x in (-114.6, -112.4):
        crane.wall("TRIM", x, 73.4, x+.09, 73.4, 6.12, 11.1, (14, 9), flags=DOUBLE)
    crane.box("TAPE", -115, 73.05, 5.68, 3.12, .82, .44, (23, 19), True)
    crane.box("WIND", -121.8, 71.64, 13.71, 3.6, 3.64, 1.86, (25, 27))
    crane.box("CEM", -122, 71.44, 15.57, 4, 4.04, .27, (22, 12))
    crane.finish()

    # A moored tug beyond the western rail. Raked bow and separate cabin.
    boat = city.group(section, "Moored harbour tug", 68)
    hull = [(-141, 68), (-134, 68), (-134, 83), (-137.5, 87), (-141, 83)]
    for i, (x, z) in enumerate(hull):
        X, Z = hull[(i+1) % len(hull)]
        boat.wall("HULL", x, z, X, Z, -.75, .98, (23, 13), flags=DOUBLE)
        boat.wall("TRIM", x, z, X, Z, .98, 1.15, (16, 9), flags=DOUBLE)
    boat.floor("DECK", -141, 68, -134, 83, 1.15, (24, 13))
    boat.polygon("DECK", ((-141, 83, 1.15), (-134, 83, 1.15), (-137.5, 87, 1.15)),
                 (24, 13), normal=(0, 0, 1))
    boat.box("CAB", -140, 75, 1.15, 5, 5.3, 1.52, (24, 17))
    boat.box("WIND", -139.9, 75.1, 2.67, 4.8, 5.1, 1.23, (22, 21), wrap=True)
    boat.box("IRON", -140.25, 74.8, 3.9, 5.5, 5.68, .22, (18, 14))
    boat.box("RUST", -138.3, 72, 1.15, 1.6, 1.6, 3.7, (22, 12))
    boat.box("IRON", -137.64, 77, 4.12, .28, .26, 3.19, (19, 14))
    boat.box("LAMP", -137.72, 76.94, 7.31, .44, .38, .27, (28, 51))
    boat.finish()


def outskirts(city):
    # Preserve the existing asphalt UV phase across both old boundary roads.
    for side in (-1,1):
        section="08 Breakbulk" if side<0 else "09 High Street"
        for i in range(3):
            x=75+25*i
            x0,x1=(x,x+25) if side>0 else (-x-25,-x)
            for j in range(8):
                z=-137.5+25*j
                end=min(z+25,56)
                g=city.group(section,f"Outer lanes {side} {i} {j}",145)
                g.floor("ROAD",x0,z,x1,end,0,(21,10),(x0*.32,-end*.32,8,(end-z)*.32))
                g.finish()
        for i in range(8):
            z=-137.5+25*i
            g=city.group(section,f"Outer boulevard {side} {i}",51)
            g.wall("CEM",side*150,z,side*150,min(z+25,56),0,2.35,(19,9),flags=DOUBLE)
            g.finish()
        lo,hi=(75,150) if side>0 else (-150,-75)
        for edge in (-137.5,56):
            g=city.group(section,f"Outer waterfront {side} {edge}",70)
            if side < 0 and edge == 56:
                for a, b in ((lo, -131), (-89, hi)):
                    g.wall("DECK", a, edge, b, edge, 0, .98, (20, 12), flags=DOUBLE)
            else:
                g.wall("DECK",lo,edge,hi,edge,0,.98 if edge==56 else 2.5,(20,12),flags=DOUBLE)
            # The harbour grid already spans the entire waterfront. A second
            # sea at the same waterline produced alternating wave patterns.
            g.finish()
    for i,(x,z,X,Z,h,style) in enumerate(footprints("extensions")):
        section="08 Breakbulk" if x<0 else "09 High Street"
        g=city.group(section,f"Outer block {i:02}",76)
        d=city.group(section,f"Outer trim {i:02}",32)
        roof=("IRON","SHUT","CEM","WINDOWS","WALL","BRICK")[int(style)]
        g.box(roof,x,z,0,X-x,Z-z,h,(21,12),wrap=True,
              skins={"north":None, **({"south":None} if x>0 else {})})
        g.box("DECK" if x<0 else "IRON",x-.11,z-.11,h,X-x+.22,Z-z+.22,.19,(20,12))
        g.floor("SIDEWALK",x-1,z-1,X+1,Z+1,.034,(23,13))
        front=Z+.06
        if style==1:
            g.wall("CONTAINER",X,Z,x,Z,0,2.84,(22,13),((X-x)/4,1))
            g.wall(roof,X,Z,x,Z,2.84,h,(19,10))
        elif x<0:
            loading_bays(g,roof,x,X,Z,h,6)
            if style==2:
                for dx in (2.7,5.1):
                    g.box("RUST",x+dx,z+2,h+.18,1.23,1.23,7,(17,13))
                    d.box("TAPE",x+dx-.04,z+1.96,h+5,1.31,1.31,.44,(25,23))
        else:
            g.wall(roof,X,Z,x,Z,3.1,h,(20,12))
            n=max(1,round((X-x)/4))
            for j in range(n):
                a,b=x+j*(X-x)/n,x+(j+1)*(X-x)/n
                g.wall(("SHUTBLUE","CAFE","STORE","ARCADE")[(i+j)%4],b,Z,a,Z,0,3.1,(24,25),(1,1))
                d.polygon("CANOPY" if i%2 else "GREENAWNING",
                    ((a,front,3.2),(b,front,3.2),(b,front+1,2.75),(a,front+1,2.75)),(25,15),flags=DOUBLE)
            blade(d,(1,2,4,5,6,7)[i%6],X-1.22,front,X-1.22,front+1.4,3.12,6.5)
            g.wall(roof,x,z,X,z,0,h-.55,(21,12))
            g.wall("LAMP",x,z,X,z,h-.55,h-.26,(21,40),((X-x)/2,1))
            g.wall("IRON",x,z,X,z,h-.26,h,(20,11))
            g.box("CEM",x+1,z+1,h+.18,3,3,1.5,(17,10))
        g.finish()
        d.finish()
    for i,(x,z) in enumerate(footprints("avenues")):
        g=city.group("09 High Street",f"Plane tree {i:02}",31)
        g.floor("GRASS",x-1.75,z-1.74,x+1.75,z+1.74,.045,(20,11),(0,0,1,1))
        tree(g,x,z,4.6+(i%3)*.42)
        g.finish()
    # Truss cranes occupy the roofs. Leave all active roads driveable underneath.
    for i,(x,z,h) in enumerate(((-139,45,6),(-136,-30,6.4),(-99,-67,9.2))):
        g=city.group("08 Breakbulk",f"West transfer crane {i}",91)
        for dx in (-2.6,2.6):
            g.box("CRANE",x+dx,z,h,.93,1.27,10.6,(24,14))
        g.box("CRANE",x-5,z-.2,h+10.3,22,1.58,1.44,(24,14),True,True)
        g.box("TAPE",x+5,z-.54,h+8.65,2.7,2.54,1.8,(23,19))
        g.wall("IRON",x+15,z,x+15.15,z,h+3.76,h+10.3,(13,8),flags=DOUBLE)
        g.box("TAPE",x+14.5,z-.1,h+3.2,1.2,.47,.57,(23,16))
        g.finish()


def generator(city,x,z,h,side,mask):
    # Both locations use the solid roof of an existing kiosk. The east socket
    # stays empty until delivery, even after loading a saved game.
    g=city.group("10 Working harbour","West pickup" if side>0 else "Cold room backup",34,ALWAYS|mask)
    g.box("TRIM",x,z,h,.94,1.83,.11,(20,15))
    face = "east" if side > 0 else "west"
    g.box("DECK",x+.05,z+.04,h+.11,.84,1.75,.81,(25,22),skins={face:None})
    front = x+.89 if side>0 else x+.05
    a,b = (z+.04,z+1.79) if side>0 else (z+1.79,z+.04)
    lights = [("LAMP",.30,.51,h+.69,h+.79,(34,54))] if mask==INSTALLED else []
    g.bay("GENSET",(front,a),(front,b),h+.11,h+.92,(29,27),lights)
    g.box("IRON",x+.62,z+.24,h+.92,.15,.16,.46,(18,14))
    g.box("TRIM",x+.57,z+.19,h+1.38,.25,.26,.06,(19,14),True)
    for p in (z+.03,z+1.71):
        g.box("IRON",x,p,h+.11,.94,.09,.89,(19,14))
    g.finish()

def roadside(city):
    generator(city,-114.015,27.08,2.32,1,AT_YARD)
    generator(city,117.64,-19.02,2.71,-1,INSTALLED)
    # The gameplay table also supplies collision and camera bounds.
    for i,(x,z,X,Z,h,style) in enumerate(footprints("workSites")):
        g=city.group("10 Working harbour",f"Dispatch {i:02}",38)
        w,d=X-x,Z-z
        if style in (0,1):
            g.box("FREEZER" if style else "LIMEWALL",x,z,0,w,d,h,(23,16))
            g.box("TAPE" if style else "DECK",x-.12,z-.16,h,w+.24,d+.32,.16,(26,20),True)
            g.wall("LAMP",x-.04,Z-.24,x-.04,z+.24,h-.41,h-.21,(26,45),(1,1),flags=DECAL)
            if style:
                g.box("IRON",x-.135,z+.75,.98,.15,1.02,1.07,(16,14),True,
                      skins={"west":("DIAL",(23,25))})
                g.box("DECK",x-.19,Z-.79,1.02,.20,.58,.57,(25,17),True)
                g.wall("TRIM",x-.21,Z-.27,x-.21,Z-.73,1.42,1.51,(12,11),(1,1),flags=DECAL)
                g.wall("BULKHEAD",x-.025,Z-.12,x-.025,z+.12,.08,.92,(20,15),(2,1),flags=DECAL)
            else:
                g.box("WOOD",x-.205,z+.27,.88,.226,d-.54,.12,(24,21),True)
                g.wall("FILES",x-.024,Z-.07,x-.024,z+.07,.08,.87,(24,21),(3,1),flags=DECAL)
                g.wall("BOARD",x-.024,Z-.22,x-.024,z+.22,1,2.08,(22,19),(1,1))
                g.wall("WAYBILL",x-.05,z+1.87,x-.05,z+1.1,1.04,2.01,(19,21),(1,1))
                for dz in (.34,2.52):
                    g.box("WOOD",x-.15,z+dz,1,.146,.11,1.6,(22,15))
                g.box("REDCANVAS",x-.47,z-.05,h-.16,.47,d+.1,.19,(24,23),True)
        elif style in (2,3):
            g.box("CONTAINER" if style==2 else "SHUTBLUE",x,z,.02,w,d,h,(22,12),
                  skins={"east":None})
            g.bay("CONTAINER" if style==2 else "SHUTBLUE",(X,z),(X,Z),.02,h+.02,(22,12),
                  [("FAN" if style==2 else "CAUTION",.10,d-.1,.55,h-.14,(24,18))])
            g.box("TAPE",x,z,h+.02,w,d,.20,(24,14))
        elif style==4:
            g.box("PLASTER",x,z,0,w,d,h,(26,18))
            for dx in (x-.035,X+.035):
                for vertical in (True,False):
                    height,span=(.96,.20) if vertical else (.20,.96)
                    mid=(z+Z)*.5
                    offset=.012 if vertical else 0
                    g.wall("LAMP",dx-offset,mid-span,dx-offset,mid+span,1.45-height,1.45+height,(29,46),(1,1),flags=DOUBLE)
            g.box("GREENAWNING",x-.18,z-.15,h,w+.36,d+.3,.3,(22,20),True)
        elif style<=6:
            material = "CONTAINER" if style==6 else "RUST"
            g.box(material,x,z,0,w,d,h,(21,11),skins={"north":None})
            g.bay(material,(X,Z),(x,Z),0,h,(21,11),[("CAUTION",.45,1.45,.7,1.52,(27,16))])
            g.box("CONTAINER",x+.17,z+.08,h,w-.34,d-.16,h*.84,(19,14))
        else:
            g.box("WOOD",x,z,.03,w,d,.87,(20,12),
                  skins={"north":("WOOD" if style==7 else "CAFE",(24,16))})
            for edge in (x+.035,X-.165):
                g.box("IRON",edge,z+.64,.90,.13,.13,h-.90,(15,10))
            g.box("CANOPY" if style==7 else "GREENAWNING",x-.24,z-.1,h,w+.48,d+.45,.34,(24,17),True)
            g.box("CRATE",x+.5,z+.8,.9,1,.87,.63,(22,15),
                  skins={"top":("FRUIT",(25,20))} if style==7 else None)
            g.box("LAMP",x+1.34,z+.78,h-.18,w-2.68,.22,.16,(27,48),True)
        if style==0:
            fascia_sign(g,11,(x-.08,Z-.07),(x-.08,z+.07),2.72,3.33)
        g.finish()
    for i,(x,z) in enumerate(footprints("floats")):
        g=city.group("10 Working harbour",f"Mail float {i}",39)
        g.box("TAPE",x-.42,z-.42,-.62,.84,.84,.46,(26,20))
        g.box("IRON",x-.07,z-.07,-.16,.14,.14,.95,(14,10))
        g.box("LAMP",x-.13,z-.13,.79,.26,.26,.26,(32,48))
        g.finish()


def hong_kong(city):
    # Two island streets above the quay. Longitudinal grades meet the cross
    # streets on level landings. These stairs face downhill towards the water.
    g=city.group("11 Hong Kong","Centre Street stone steps",36)
    for i in range(25):
        z=-87.5-i
        h=.17
        g.flat_z=z
        g.floor("STONE",-24.96,z-1,-22.96,z,h,(25,13),(.0,0,.54,.44))
        g.wall("CEM",-22.96,z,-24.96,z,0,h,(17,9),(1,.14))
    g.flat_z=None
    for x in (-24.9,-23.0):
        g.wall("IRON",x,-112.5,x,-87.5,.96,1.045,(24,14),flags=DOUBLE)
        for i in range(9):
            z=-112.43+i*3.1
            g.wall("IRON",x+.018,z,x+.018,z+.077,.01,.995,(20,11),(1,1),flags=DOUBLE)
    g.finish()

    # The southern skyline is a folded ridge, beyond the collision boundary.
    # Its height remains below the signed centimetre grid limit on export.
    for j in range(3):
        g=city.group("11 Hong Kong","Island ridge "+str(j),134)
        for i in range(5):
            k=j*5+i
            x=-150+20*k
            heights=(11,13,18,22,17,19,21,26,24,18,17,21,16,13,16,19)
            def peak(n):return (-150+20*n,-157+2*(n%3),heights[n])
            A=(x,-140,0);B=(x+20,-140,0)
            g.polygon("LEAVES",(A,peak(k),peak(k+1)),(12+k%4,5),normal=(0,1,0))
            g.polygon("LEAVES",(A,peak(k+1),B),(15+k%4,6),normal=(0,1,0))
        g.finish()

    # Terraced residential slabs separate the upper streets from the ridge.
    # Roof enclosures and lift cores break up the silhouettes at street level.
    for i in range(18):
        x=-146+i*16.4;z=-150+2.4*(i%3)
        h=(12,17,22,16,25,18,14)[i%7]
        g=city.group("11 Hong Kong",f"Hillside flats {i}",88)
        g.box("WINDOWS" if i%3 else "WALL",x,z,0,11,6,h,(16+i%5,12),wrap=True)
        g.box("CEM",x+1,z+1,h,4,3,1.8,(16,9))
        g.wall("CEM",x+7.28,z+6.03,x+6.38,z+6.03,0,h,(19,10),flags=DECAL)
        g.finish()
    # The far shore is seen from the ferry landing and the quay. It is outside
    # the navigable area. Keep it independent of the near-water detail budget.
    # The mainland has its own sea-level datum. A continuous stone revetment
    # hides the block footings even from the raised east quay. Submit the
    # revetment before the matching skyline in each visibility cell.
    for i in range(10):
        g=city.group("11 Hong Kong",f"Kowloon waterfront {i}",115)
        a=-160+32*i
        def edge(k):
            return 125+(0,3,1,-1,-2,2,0,-3,1,4,0)[k]
        z,Z=edge(i),edge(i+1)
        g.wall("GRANITE",a,z,a+32,Z,-1.6,1.08,(14,8),(5,1))
        g.wall("CEM",a,z,a+32,Z,1.08,1.49,(23,14),(6,1))
        g.polygon("GRASS",((a,z,1.49),(a+32,Z,1.49),(a+32,138,2.38),(a,138,2.38)),
                  (17,9),normal=(0,0,1))
        g.wall("LEAVES",a,138,a+32,138,1.9,4.5+(i*7%3),(12,6),(6,1))
        for k in range(2):
            n=2*i+k
            x=a+1+15*k
            depth=139+(5*n%4)
            h=(13,9,16,12,20,11,15,10)[n%8]
            width=9+(n*3%5)
            g.wall("WINDOWS" if n%3 else "WALL",x,depth,x+width,depth,2.3,h,(14+n%4,12),(1.3,h/6))
            for side in (0,width):
                u,v=(depth+5,depth) if side==0 else (depth,depth+5)
                g.wall("CEM",x+side,u,x+side,v,2.3,h,(13,8),(.85,h/5))
        g.finish()

    # Closed double-decker at a fictional western terminus. Keep both
    # directions of the road free for drivers. The wire ends at the pole.
    for i in range(6):
        a=-145+i*25;b=a+25
        rail=city.group("11 Hong Kong","Tramway "+str(i),45)
        for z in (35.26,36.34):
            rail.floor("IRON",a,z-.067,b,z+.067,.046,(22,14),(0,0,3,.2),flags=DECAL)
        rail.polygon("TRIM",((a,35.77,5.73),(b,35.77,5.73),(b,35.83,5.73),(a,35.83,5.73)),(12,9),flags=DOUBLE)
        rail.finish()
    for i,x in enumerate((-142,-114,-89,-65,-40,-25,4.85)):
        pole=city.group("11 Hong Kong","Wire post "+str(i),42)
        pole.box("IRON",x-.065,37.94,0,.13,.13,5.88,(18,9))
        pole.wall("IRON",x,38.02,x,35.7,5.7,5.79,(21,11),flags=DOUBLE)
        pole.finish()
    terminus_tram(city)

    # A red-brick market with granite bands, arched fanlights, a stepped
    # gable and corner piers. Existing shops occupy the ground-floor footprint.
    g=city.group("11 Hong Kong","Western market facade",50)
    g.wall("BRICK",17,24.04,9,24.04,0,9.21,(22,12),(3,4),flags=DECAL)
    g.wall("BRICK",8.95,24.04,8.95,14,0,9.21,(21,11),(4,4),flags=DECAL)
    g.wall("BRICK",9,13.96,17,13.96,0,9.21,(20,10),(3,4),flags=DECAL)
    g.wall("BRICK",17.05,14,17.05,24.04,0,9.21,(20,10),(4,4),flags=DECAL)
    g.floor("IRON",9,14,17,24,9.21,(17,11))
    for x in (9.04,16.41):
        g.box("BRICK",x-.18,23.53,0,.75,.83,9.79,(24,14),wrap=True)
        g.box("CEM",x-.28,23.45,9.79,.95,1,.27,(26,14))
    for h in (.18,3.38,6.63,8.92):
        g.wall("CEM",17.07,24.09,8.91,24.09,h,h+.218,(26,17),(4,.3),flags=DECAL)
        g.wall("CEM",8.89,24.09,8.89,13.95,h,h+.218,(24,15),(4,.3),flags=DECAL)
    for i in range(3):
        x=10.89+2.105*i
        for h in (0,3.84):
            g.wall("SHUT" if not h else "WIND",x+.78,24.12,x-.78,24.12,h+.12,h+1.91,(19,14),(1,1),flags=DECAL)
            for k in range(4):
                from math import cos,sin,pi
                def arch(j,r):return (x+r*cos(j*pi/4),24.14,h+1.91+r*sin(j*pi/4))
                g.polygon("WIND",((x,24.14,h+1.91),arch(k,.78),arch(k+1,.78)),(20,15),normal=(0,1,0))
                g.polygon("CEM",(arch(k,.78),arch(k,.93),arch(k+1,.93),arch(k+1,.78)),(26,16),normal=(0,1,0))
    for j in range(3):
        g.wall("BRICK",15.8-j*.64,24.08,10.2+j*.64,24.08,9.2+.47*j,9.67+.47*j,(21,14),(2,.32),flags=DOUBLE)
    fascia_sign(g,3,(10.58,24.18),(15.42,24.18),7.26,8.57)
    fascia_sign(g,3,(8.86,16),(8.86,21.1),3.84,5.31)
    g.finish()

    # Two sales pitches flank the market entrance. The awnings are pitched
    # away from the brickwork, independently of the collision at counter height.
    for j,x in enumerate((10.88,15.09)):
        g=city.group("11 Hong Kong","Market stalls "+str(j),29)
        g.box("WOOD",x-.94,24.21,.02,1.88,.99,.69,(18,13))
        for k in (-1,1):
            a=x+.445*k
            g.box("CRATE",a-.426,24.27,.71,.852,.882,.25,(23,16))
            g.polygon("SEAFOOD" if j else "FRUIT",((a-.414,24.31,1.19),(a+.414,24.31,1.19),
                               (a+.414,25.1,.977),(a-.414,25.1,.977)),(26,24),flags=DOUBLE)
        g.polygon("GREENAWNING" if j else "CANOPY",((x-1.02,24.16,2.83),(x+1.02,24.16,2.83),
            (x+1.02,25.61,2.32),(x-1.02,25.61,2.32)),(27,17),flags=DOUBLE)
        g.wall("LAMP",x+.48,24.56,x-.48,24.56,2.42,2.54,(24,39),(1,1),flags=DOUBLE)
        g.finish()

    for i,(x,z,side) in enumerate(((-22.35,14,1),(-8.35,15,-1),(-27,-2,1),(-5,-2,-1))):
        g=city.group("11 Hong Kong","Tong lau "+str(i),34)
        for j in range(2):
            h=3.21+2.66*j
            X=x+side*.79
            inset = i==0 and j==0
            g.box("CEM",min(x,X)-(.02 if side>0 else 0),z,h,.81,7.8,.17,(20,12),True,
                  skins={"east":None} if inset else None)
            # The cabinet replaces the balcony edge and rail in its bay.
            # A second opaque surface behind the lettering can win a depth tie.
            spans=((z,z+.4),(z+5.35,z+7.8)) if inset else ((z,z+7.8),)
            for a,b in spans:
                if inset:
                    g.wall("CEM",X,a,X,b,h,h+.17,(17,10))
                g.wall("IRON",X,a,X,b,h+.17,h+.73,(16,10),((b-a)*5/7.8,1),flags=DOUBLE)
            for k in range(3):
                y=z+.15+2.61*k
                g.box("CEM",min(x,X)+.29,y,h+.17,.19,.21,2.49,(24,14))
                g.box("FAN",min(x,x+side*.46),y+.47,h+1.37,.46,.64,.45,(22,12))
        # The butcher and tailor have their own mounted fascias. Give the
        # other two corners a cafe sign and a smaller road plaque.
        if i in (0,2):
            sign=city.group("11 Hong Kong","Shop fascia "+str(i),34)
            if i==0:
                low,high=3.06,4.05
                g.box("TRIM",x+.79,z+.4,low,.34,4.95,high-low,(19,12),True,skins={"east":None})
                fascia_sign(sign,4,(x+1.13,z+.4),(x+1.13,z+5.35),low,high,mounted=True)
            if i==2: fascia_sign(sign,0,(x+side*.82,z+.4),(x+side*.82,z+2.42),3.04,3.64)
            sign.finish()
        g.finish()

def terminus_tram(city):
    """A timber double-decker with inset wheelsets and a single exterior skin.

    In the district grid +X is east. Every strip runs towards the viewer's
    right so the route blinds are legible in both directions. The quartered
    TRAM cell has 24 px islands, aligned even in the 4x reduced atlas.
    """
    g = city.group("11 Hong Kong", "Western terminus tram", 52)
    a, b, z, Z = -5.45, 3.12, 34.8, 36.8
    left, right = a + .285, b - .285
    upper, lower = 2.805, 1.145
    roof, skirt = 4.065, .345
    glass, door, panel, lamp = range(4)

    def strip(p, q, lo, hi, tile, light, shade=(0, 0)):
        x, y = p
        X, Y = q
        if isinstance(tile, int):
            u, v = (tile % 2) * .53, (tile // 2) * .53
            uv = ((u, v), (u + .47, v), (u + .47, v + .47), (u, v + .47))
            tile = "TRAM"
        elif isinstance(tile, tuple):
            # A flush enamel plate is part of the wall, never a second
            # overlaid rectangle at a slightly different depth.
            k, = tile
            u, v = k % 3 * 64, k // 3 * 24
            uv = tuple(((u + i) / 192, (v + j) / 192) for i, j in ((1,1),(63,1),(63,23),(1,23)))
            tile = "PANEL"
        else:
            uv = None
        g.polygon(tile, ((x,y,hi),(X,Y,hi),(X,Y,lo),(x,y,lo)), light, shade,
                  uv, (Y-y,x-X,0))

    # Eight bays, with a real full-height vestibule at each end.
    for y, start, step in ((z, left, 1), (Z, right, -1)):
        bay = [(start + step * i, y) for i in range(9)]
        for i in range(8):
            p, q = bay[i], bay[i+1]
            strip(p, q, upper, 3.905, glass, (31, 30), (-4, -6))
            if i in (0, 7):
                strip(p, q, .50, 2.015, door, (27, 19), (-4, -5))
            else:
                strip(p, q, lower, 2.015, glass, (29, 26), (-3, -4))
        strip(bay[1], bay[7], .50, lower, panel, (26, 16), (-6, -4))
        strip(bay[0], bay[8], skirt, .50, "TRIM", (15, 9))
        strip(bay[0], bay[3], 2.015, upper, "IVORY", (26, 17))
        strip(bay[3], bay[5], 2.015, upper, (5,), (32, 37))
        strip(bay[5], bay[8], 2.015, upper, "IVORY", (26, 17))
        strip(bay[0], bay[8], 3.905, roof, panel, (24, 16))

    for x, y, step, route in ((b, z + .28, 1, 2), (a, Z - .28, -1, 1)):
        bay = [(x, y + step * i * .48) for i in range(4)]
        for i in range(3):
            p, q = bay[i], bay[i+1]
            strip(p, q, lower, 2.015, glass, (30, 27))
            strip(p, q, upper, 3.905, glass, (30, 29))
            strip(p, q, .50, lower, lamp if i == 1 else panel,
                  (35, 49) if i == 1 else (24, 14))
        strip(bay[0], bay[3], 2.015, upper, (route,), (31, 39))
        strip(bay[0], bay[3], skirt, .50, "TRIM", (15, 9))
        strip(bay[0], bay[3], 3.905, roof, panel, (23, 14))

    rim = [(left,z), (right,z), (b,z+.28), (b,Z-.28),
           (right,Z), (left,Z), (a,Z-.28), (a,z+.28)]
    for i, p in enumerate(rim):
        q = rim[(i + 1) % 8]
        if i % 2:
            strip(p, q, skirt, 2.015, panel, (24, 15), (-7, -5))
            strip(p, q, 2.015, upper, "IVORY", (25, 16))
            strip(p, q, upper, roof, panel, (25, 16))
        strip(p, q, roof, 4.215, "IVORY", (30, 17), (-5, -4))
    # The top is a shallow three-panel cap. The trolley pole ends at the wire.
    for indices in ((0,1,4,5),(1,2,3,4),(5,6,7,0)):
        g.polygon("CAB", [(*rim[i], 4.215) for i in indices], (24, 16), normal=(0,0,1))
    g.box("IRON", -2.08, 35.57, 4.215, 1.46, .46, .115, (17, 10))
    g.polygon("TRIM", ((-4.73,35.8,5.73),(-4.835,35.8,5.73),
                       (-1.545,35.8,4.33),(-1.44,35.8,4.33)), (18,11), flags=DOUBLE)
    # Dark continuous valance. Axle ends sit behind the lower apron on the
    # 1.08 m gauge. Only the contact arc is exposed beneath the sill.
    g.box("TRIM", left+.12, z+.16, .185, 7.76, 1.68, .16, (10, 6), bottom=True)
    g.finish()

    gear = city.group("11 Hong Kong", "Tram underframe", 29)
    for x in (-3.18, .85):
        for rail, side in ((35.26, -1), (36.34, 1)):
            # Closed octagonal steel wheel, never a billboard on the body.
            ring = [(-.125,.045),(.125,.045),(.295,.215),(.295,.465),
                    (.125,.635),(-.125,.635),(-.295,.465),(-.295,.215)]
            outer = [(x+u, rail+side*.065, h) for u,h in ring]
            inner = [(x+u, rail-side*.065, h) for u,h in ring]
            for ids in ((0,1,2,7),(7,2,3,6),(6,3,4,5)):
                gear.polygon("IRON", [outer[i] for i in ids], (10,6), normal=(0,side,0))
                gear.polygon("IRON", [inner[i] for i in ids], (8,5), normal=(0,-side,0))
            for i in range(8):
                j = (i+1) % 8
                gear.polygon("IRON", (outer[i],outer[j],inner[j],inner[i]), (13,8),
                             normal=(ring[i][0]+ring[j][0],0,ring[i][1]+ring[j][1]-.68))
    gear.finish()


def fascia_sign(g,index,p,q,lo,hi,mounted=False):
    # Screen-right U for both street-facing directions. Two independent faces.
    a,b=index%3*64,index//3*24
    for p0,p1 in (((p,q),) if mounted else ((p,q),(q,p))):
        x,z=p0;X,Z=p1
        dx=.006*(1 if Z>z else -1 if Z<z else 0);dz=.006*(1 if x>X else -1 if x<X else 0)
        if not mounted:
            x+=dx;X+=dx;z+=dz;Z+=dz
        uv=tuple(((a+u)/192,(b+v)/192) for u,v in ((1,23),(63,23),(63,1),(1,1)))
        g.polygon("PANEL",((x,z,lo),(X,Z,lo),(X,Z,hi),(x,z,hi)),(28,37),uv=uv,normal=(Z-z,x-X,0),
                  flags=0 if mounted else DECAL)


def bake_street_light():
    # Only permanent opaque geometry casts baked shadows. A missing delivery
    # crate, the ferry and switched lights must never leave a ghost behind.
    bpy.context.view_layer.update()
    shells = ("Block ", "Outer block ", "Foundry ", "Ice house arcade", "Tong lau ",
              "Bing sutt ", "Roast kitchen ", "Western market", "Inside", "Warehouse roof",
              "Shop roof", "Barge shell", "Barge companionway")
    static = [o for o in bpy.context.scene.objects if o.type == 'MESH' and
              o.name.startswith(shells) and o.get('stages') == ALL_STAGES and
              o.get('lighting') == ALWAYS and not o.hide_render]
    lamps = [(x,z,3.15,r,min(.96,power/18)) for x,z,r,power in LIGHTS]
    for block,side,back,lo,hi in footprints("shops"):
        bounds = footprints("blocks")[int(block)]
        x = (bounds[2 if side>0 else 0] + back)*.5
        for fraction in (.28,.72):
            lamps.append((x,bounds[1]+(bounds[3]-bounds[1])*fraction,2.68,4.6,.87))
    field = StaticLightField.from_blender(static, lamps)
    luminous = {"LAMP","NEON","NEON2","PANEL","NUM","NOTICE","POSTERS","DIAL","STORE","TEAWINDOW"}
    changes = sum(field.shade_mesh(obj,luminous) for obj in static)
    assert changes > 0
    # Sample shoulder height on the main streets and inside the two shops.
    # The neutral border makes the outside fallback continuous.
    with (ROOT/"generated"/"probes.inc").open("w") as out:
        out.write("// Baked by tools/build_district.py. X east, Z north, 2 m spacing.\n")
        out.write("inline constexpr uint8_t streetLight[73][81] = {\n")
        for z in range(-76,69,2):
            row = []
            for x in range(-80,81,2):
                height = hillside(z)+max(0,min(1.6,(x-28)*.2))+1.3
                row.append(field.probe((x,z,height)) if abs(x)<80 and -76<z<68 else 0)
            out.write("{" + ",".join(map(str,row)) + "},\n")
        out.write("};\n")
    print(f"Baked {len(static)} objects, {changes} corner channels, {len(field.samples)} unique lighting samples")


def main():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.preferences.filepaths.save_version = 0
    city = District(materials())
    streets(city)
    buildings(city)
    rooms(city)
    dining_rooms(city)
    harbor(city)
    streetscape(city)
    yards(city)
    outskirts(city)
    west_quay(city)
    roadside(city)
    hong_kong(city)
    bake_street_light()
    for screen in bpy.data.screens:
        for area in screen.areas:
            if area.type == "VIEW_3D":
                view = area.spaces.active
                view.shading.color_type = "MATERIAL"
                view.shading.type = "MATERIAL"
                view.clip_end = 600
                view.region_3d.view_distance = 53
                view.region_3d.view_location = (-16, 34, 1.3)
                view.region_3d.view_rotation = Vector((.019, -1, .19)).to_track_quat("Z", "Y")
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_as_mainfile(filepath=str(ART / "district.blend"), compress=True)


if __name__ == "__main__":
    main()
