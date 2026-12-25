"""Blender source for the courier's roadster. Dimensions in metres, Y forward."""
import bpy
import sys
from math import cos, sin, tau
from mathutils import Vector
from pathlib import Path

bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.context.preferences.filepaths.save_version = 0
root = Path(__file__).resolve().parents[1]
far = "--far" in sys.argv


def part(name, points, faces, mat, bone=0):
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(points, [], faces)
    mesh.materials.append(bpy.data.materials.get(mat) or bpy.data.materials.new(mat))
    layer = mesh.uv_layers.new()
    for poly in mesh.polygons:
        for j, i in enumerate(poly.loop_indices):
            layer.data[i].uv = ((.05,.12),(.95,.12),(.95,.84),(.05,.84))[j]
    obj = bpy.data.objects.new(name, mesh)
    obj["part"] = bone
    bpy.context.collection.objects.link(obj)


def tube(name, a, b, r, mat="PAINT", bone=0, width=None):
    if far and name in ("Spokes","Hub","Rack brace","Crank","Pedal","Chain stay","Head tube","Reflector"):
        return
    if far and name in ("Seat stay","Fork") and a[0]<0:
        return
    delta = (Vector(b)-Vector(a)).normalized()
    u = delta.orthogonal().normalized()
    if abs(delta.x)<.001:
        u = Vector((1,0,0))
    v = delta.cross(u)*r
    u *= width or r
    points = [Vector(p) + i*u + j*v for p in (a,b) for i,j in ((1,1),(-1,1),(-1,-1),(1,-1))]
    faces = [(i,(i+1)%4,(i+1)%4+4,i+4) for i in range(4)]
    if width or name in ("Grips","Hub","Reflector"):
        faces.extend([(3,2,1,0),(4,5,6,7)])
    part(name, points, faces, mat, bone)


for index, y in enumerate((-.51,.54), 1):
    n = 12 if far else 16
    rim = []
    faces = []
    for i in range(n):
        t = tau*i/n
        for x,r in ((-.028,.336),(.028,.336),(.025,.287),(-.025,.287)):
            rim.append((x, y+r*cos(t), .336+r*sin(t)))
        for j in ((0,1,3) if far else range(4)):
            a, b = i*4+j, i*4+(j+1)%4
            faces.append((a,(a+4)%(4*n),(b+4)%(4*n),b))
    part("Tyre", rim, faces, "TYRE", index)
    for k in range(4):
        dy, dz = .296*cos(k*tau/8), .296*sin(k*tau/8)
        tube("Spokes",(0,y-dy,.336-dz),(0,y+dy,.336+dz),.007,"CAB",index)
    tube("Hub",(-.071,y,.336),(.071,y,.336),.034,"IRON",index)
    for side in (-.051,.051):
        tube("Fork" if index==2 else "Seat stay",(side,y,.336),
             (side,.48,.84) if index==2 else (side,-.112,.81),.016,"PAINT",3 if index==2 else 0)
        if index==1:
            tube("Chain stay",(side,y,.336),(side,.025,.33),.019,"IRON")
tube("Seat tube",(0,.025,.33),(0,-.13,.885),.025)
tube("Top tube",(0,-.10,.79),(0,.475,.855),.024)
tube("Down tube",(0,.025,.33),(0,.495,.742),.028)
tube("Head tube",(0,.488,.767),(0,.447,.99),.025,"CAB",3)
tube("Stem",(0,.447,.99),(0,.52,1.045),.018,"CAB",3)
tube("Grips",(-.34,.52,1.045),(.34,.52,1.045),.021,"TRIM",3)
tube("Saddle",(0,-.247,.902),(0,.006,.902),.034,"TRIM",width=.083)
tube("Rack",(0,-.74,.716),(0,-.33,.716),.018,"IRON",width=.091)
tube("Reflector",(-.073,-.751,.712),(.073,-.751,.712),.031,"PAINT")
tube("Stand",(-.055,-.27,.33),(-.26,-.32,.005),.014,"IRON",6)
for sign in (-1,1):
    x = sign*.107
    tube("Rack brace",(x*.53,-.51,.336),(x*.68,-.62,.716),.011,"CAB")
    tube("Crank",(x*.72,.025,.33),(x*.72,.025,.33+sign*.155),.015,"CAB",4)
    tube("Pedal",(x*.72,.025,.33+sign*.155),(x*1.43,.025,.33+sign*.155),.029,"TRIM",4)
bpy.ops.wm.save_as_mainfile(filepath=str(root/"art"/("bicycleFar.blend" if far else "bicycle.blend")))
