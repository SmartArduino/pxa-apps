"""Bake the static aquascape with Cycles. Dynamic animals, vegetation and water live in C++."""
import bpy as b
import math, random, sys
from mathutils import Vector, noise
from math import sin, cos, pi, exp
from random import uniform as U, choice
random.seed(4711)
b.ops.wm.read_factory_settings(use_empty=True)
scene = b.context.scene
scene.render.engine = 'CYCLES'
scene.cycles.samples = 12
scene.cycles.use_denoising = True
scene.cycles.max_bounces = 3
scene.render.resolution_x, scene.render.resolution_y = 1536, 960
scene.render.resolution_percentage = 100
scene.render.film_transparent = True
scene.view_settings.view_transform = 'AgX'
scene.view_settings.look = 'AgX - Medium High Contrast'
scene.world = b.data.worlds.new('Skylight')
scene.world.use_nodes = True
scene.world.node_tree.nodes['Background'].inputs[0].default_value = (.22,.59,.68,1)
scene.world.node_tree.nodes['Background'].inputs[1].default_value = .62
b.ops.object.camera_add(location=(0,-9,4.4))
cam = scene.camera = b.context.object
cam.rotation_euler = (Vector((0,0,2.12))-cam.location).to_track_quat('-Z','Y').to_euler()
cam.data.lens = 29.8

def surface(name, color, texture=0, strength=.35, glow=0):
    m=b.data.materials.new(name)
    m.use_nodes=True
    tree=m.node_tree
    n=tree.nodes
    link=tree.links.new
    new=lambda k: n.new('ShaderNode'+k)
    p=n['Principled BSDF']
    p.inputs['Roughness'].default_value=.68
    p.inputs[0].default_value=(*color,1)
    if glow:
        p.inputs['Emission Color'].default_value=(*color,1)
        p.inputs['Emission Strength'].default_value=glow
    if texture:
        coord=new('TexCoord')
        t=new('TexNoise')
        link(coord.outputs['Object'],t.inputs['Vector'])
        t.inputs['Scale'].default_value=texture
        t.inputs['Detail'].default_value=6
        t.inputs['Roughness'].default_value=.7
        r=new('ValToRGB')
        for e,f,w in zip(r.color_ramp.elements,[.13,1.65],[.28,.71]):
            e.position=w
            e.color=(*(c*f for c in color),1)
        link(t.outputs[0],r.inputs[0])
        link(r.outputs[0],p.inputs[0])
        bump=new('Bump')
        bump.inputs['Strength'].default_value=strength
        bump.inputs['Distance'].default_value=.084
        link(t.outputs[0],bump.inputs['Height'])
        link(bump.outputs[0],p.inputs['Normal'])
    # Beer-Lambert haze in the back of the ravine.
    rng=new('MapRange')
    rng.inputs[1].default_value=9.5
    rng.inputs[2].default_value=18
    rng.inputs[4].default_value=1.0
    link(new('CameraData').outputs['View Distance'],rng.inputs[0])
    fog=new('Emission')
    fog.inputs[0].default_value=(.009,.115,.15,1)
    mx=new('MixShader')
    link(rng.outputs[0],mx.inputs[0])
    link(p.outputs[0],mx.inputs[1])
    link(fog.outputs[0],mx.inputs[2])
    link(mx.outputs[0],n['Material Output'].inputs[0])
    return m

sand=surface('Shell sand',(.69,.56,.35),37,.33)
stone=[surface('Basalt',c,3.3,.59) for c in [(.108,.104,.082),(.078,.086,.077),(.18,.15,.097),(.046,.062,.058)]]
wood=surface('Sunken cedar',(.115,.05,.02),5,.38)
gravel=stone+[surface('Quartz',(.46,.35,.21))]
leaf=[surface('Leaves',c,0,0,.21) for c in
      [(.012,.15,.025),(.024,.27,.035),(.098,.39,.018),(.21,.49,.024),(.025,.315,.16),
       (.11,.39,.16),(.48,.065,.019),(.70,.20,.042),(.29,.028,.029)]]
moss=surface('Moss',(.13,.28,.021),14,.62,.1)
def obj(name,verts,faces,mat,smooth=False):
    mesh=b.data.meshes.new(name)
    mesh.from_pydata(verts,[],faces)
    mesh.materials.append(mat)
    if smooth:
        for f in mesh.polygons: f.use_smooth=True
    ob=b.data.objects.new(name,mesh)
    scene.collection.objects.link(ob)
    return ob

def floor(x,y):
    return -.33+.012*y+.11*sin(1.5*x+y)*cos(1.3*y)+.56*exp(-((x+3.8)**2+(y-.1)**2)*.38)+.38*exp(-((x-3.6)**2+(y-.4)**2)*.66)+max(y-2,0)*.031
def grid(n,m):
    return [(i,i+1,i+n+1,i+n) for j in range(m-1) for i in range(j*n,j*n+n-1)]
obj('Dunes',[(x/10,y/10,floor(x/10,y/10)) for y in range(-60,145) for x in range(-105,106)],grid(211,205),sand,True)
# Reuse icosphere connectivity, displace each rock in its local basis.
import bmesh
def ico(level):
    mesh=bmesh.new()
    bmesh.ops.create_icosphere(mesh,subdivisions=level,radius=1)
    mesh.verts.index_update()
    return [v.co.copy() for v in mesh.verts], [tuple(v.index for v in f.verts) for f in mesh.faces]
spheres=[ico(k) for k in (1,2,4)]
def rock(x,y,z,w,d,h,mat,level=2,tilt=.17):
    base,faces=spheres[level]
    pts=[]
    seed=Vector((U(-50,50),U(-50,50),0))
    for v in base:
        r=1+(.22*noise.fractal(seed+v*2,1.1,2.3,4) if level else 0)
        a,b,c=v*r
        c=math.copysign(abs(c)**.76,c)
        pts.append((x+w*a-tilt*h*c,y+d*b,z+h*(c+.16*a)))
    obj('Stone',pts,faces,mat,level==1)
for side in (-1,1):
    for i in range(25):
        x,y=side*U(2.8,8),U(1.7,8)
        r=U(.5,1.7)
        rock(x,y,floor(x,y),r,r,r*U(1.1,2.1),choice(stone),2,side*.26)
for x,y,w,h in [(-3.9,.55,1.58,1.68),(-2.5,.66,.86,1.04),(-1.89,1.13,.68,.55),
                  (-4.9,-1,1.17,.87),(3.83,.92,1.2,1.31),(2.85,.39,.94,.79),(2.05,.6,.76,.54),
                  (4.5,-1.49,1.04,.56),(-.3,5.4,1.4,.4),(.8,6.2,1.8,.88)]:
    rock(x,y,floor(x,y),w,.91*w,h,choice(stone),2,math.copysign(.33,x))
    for i in range(38):
        a=U(0,2*pi)
        u,v=x+w*U(.75,1.33)*cos(a),y+w*U(.8,1.24)*sin(a)
        r=U(.04,.39)
        rock(u,v,floor(u,v),r,.85*r,r*U(.52,1.06),choice(stone+[moss]),1)
for i in range(1350):
    x,y=U(-6,6),U(-3.5,5.5)
    r=U(.012,.05)*(U(1,3) if abs(x)>1.7 else 1)
    rock(x,y,floor(x,y),r,.82*r,r*.63,choice(gravel),0)

def branch(pts,r,order=0):
    curve=b.data.curves.new('Bough','CURVE')
    curve.dimensions='3D'
    curve.bevel_depth=r
    curve.bevel_resolution=2
    curve.resolution_u=5
    sp=curve.splines.new('BEZIER')
    sp.bezier_points.add(len(pts)-1)
    for i,(k,p) in enumerate(zip(sp.bezier_points,pts)):
        k.co=p
        k.handle_left_type=k.handle_right_type='AUTO'
        k.radius=(1-i/len(pts))**1.36*U(.75,1.13)
        if order<2 and 0<i<len(pts)-1 and U(0,1)<.72:
            v=(Vector(pts[i+1])-Vector(pts[i-1]))*.145+Vector((U(-.22,.22),U(-.26,.26),U(-.25,.31)))
            branch([Vector(p)+j*v+Vector((0,U(-.1,.1),U(-.11,.11))) for j in range(4)],r*.31,order+1)
    ob=b.data.objects.new('Root',curve)
    curve.materials.append(wood)
    scene.collection.objects.link(ob)
for i in range(9):
    x=U(-4.9,-3.5)
    y=U(-.72,.8)
    end=U(-2.3,-.86)
    branch([(x,y,.28),(x+.3,y+.46,1.32),(x+.8,y+.36,U(1.73,2.41)),
            (x+1.45,y+.31,U(1.81,2.47)),(end-.31,y+.22,U(2.12,3.17)),(end,y,U(2.34,3.48))],U(.075,.23))
for i in range(6):
    x=U(3.81,4.85)
    branch([(x,-.4,.18),(x-.31,-.18,1.28),(x-.68,.12,1.64),(x-U(1.1,1.95),.42,U(1.85,2.48))],.14)

# Each leaf is a folded, tapered strip. Keep draw data grouped by material.
bags=[([],[]) for _ in leaf]
def plant(x,y,z,size,colors,count,kind):
    for j in range(count):
        a=U(0,2*pi)
        c,s=cos(a),sin(a)
        l=size*U(.45,1.3)
        span=U(.19,.76)
        w=l*U(.014,.041) if kind==0 else l*U(.088,.159)
        verts,faces=bags[choice(colors)]
        k=len(verts)
        for i in range(8):
            t=i/7
            dr=l*span*t**1.45
            width=w*(.001+sin(t*pi)**.84)
            h=l*(t-.57*span*t**3)
            for q in (-1,0,1):
                verts.append((x+c*dr+s*q*width+.083*l*sin(t*5),y+s*dr-c*q*width,z+h-abs(q)*width*.39))
        faces.extend(tuple(k+u for u in f) for f in grid(3,8))
for side in (-1,1):
    for i in range(115):
        x,y=side*U(1.4,7.5),U(2,8)
        plant(x,y,floor(x,y),U(.5,2.45)*min(1.5,abs(x)*.30),[0,1,2,4,5],18,0)
    for i in range(76):
        x,y=side*U(1.62,5.8),U(-2.2,1.1)
        l=U(.3,1.08)*min(1,abs(x)*.38)
        plant(x,y,floor(x,y),l,choice([[0,1,2,3],[1,4,5],[0,1,3]]),16,choice([0,1]))
    for i in range(23):
        x=side*U(3.93,5.7)
        y=U(-.7,1.2)
        plant(x,y,floor(x,y),U(1.35,3.7),[0,1,2,3,4],9,0)
    for i in range(33):
        x=side*U(2.88,4.04)
        y=U(-.7,.2)
        z=floor(x,y)
        l=U(.84,2.17) if side>0 else U(.51,1.37)
        for j in range(8):
            plant(x-.024*j,y,z+l*j*.12,.38-.019*j,[6,7,8] if side>0 else [1,2,3],4,1)
for i in range(120):
    x=U(-4.8,4.8)
    y=U(-3.1,3.2)
    if abs(x)>.94+.53*cos(y*1.75):
        plant(x,y,floor(x,y),U(.09,.38),[1,2,3],11,0)
for i,(v,f) in enumerate(bags):
    obj('Garden',v,f,leaf[i],True)

def light(pos,power,size,color):
    b.ops.object.light_add(type='AREA',location=pos)
    l=b.context.object
    l.data.energy=power
    l.data.shape='DISK'
    l.data.size=size
    l.data.color=color
    l.rotation_euler=(Vector((0,0,.6))-l.location).to_track_quat('-Z','Y').to_euler()
light((1.4,-.2,7.5),1350,2,(1,.95,.69))
light((-2.5,3,5.2),805,3,(.47,1,.81))
light((1,-4,4.7),285,4,(.55,.92,1))
if '--creek' in sys.argv:
    # A second camera peers along a stony river bend under overhanging roots.
    cam.location=(2.64,-5.95,6.27)
    cam.rotation_euler=(Vector((-.9,.58,.33))-cam.location).to_track_quat('-Z','Y').to_euler()
    cam.data.lens=26
    scene.render.resolution_x,scene.render.resolution_y=1152,720
    for i in range(120):
        x,y=U(-2.3,2.6),U(-3.6,4.8)
        r=U(.12,.53)
        rock(x,y,floor(x,y),r,.82*r,r*U(.26,.64),choice(gravel+[moss]),1)
    for i in range(34):
        x,y=U(-3,3),U(-3,2)
        plant(x,y,floor(x,y),U(.23,.58),[1,2,3,5],7,0)
    for i in range(4):
        branch([(4,-2.3,.92),(2.91,-1.85,.71),(2.56,-1.72,.33),(1.82,-1.15,.31),(1.04,-1.06,.21)],.13)
    light((-1,-3.5,5.8),640,1.37,(1,.86,.46))
scene.render.filepath=sys.argv[-1]
b.ops.render.render(write_still=True)
