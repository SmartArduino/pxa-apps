"""A small secondary traffic mesh with the same running gear as the coupe."""
from pathlib import Path
from math import cos, sin, pi
import sys
sys.path.insert(0,str(Path(__file__).resolve().parent))
from build_coupe import MeshBuilder, setup, bpy, OUTPUT
materials=setup()
body=MeshBuilder("Distant sedan")
rings=[]
for z,x,y0,y1 in [(.171,.817,-2.005,2.075),(.777,.841,-2.005,2.075),(.820,.766,-1.455,.822),(1.273,.624,-.861,.255)]:
    rings.append([(-x,y0,z),(x,y0,z),(x,y1,z),(-x,y1,z)])
for layer,(a,b) in enumerate(zip(rings,rings[1:])):
    for i in range(4):
        n=(i+1)%4
        mat=("car_rear","car_paint","car_front","car_paint")[i] if layer==0 else "car_paint" if layer==1 else "car_glass"
        normal=((0,-1,0),(1,0,0),(0,1,0),(-1,0,0))[i] if layer!=1 else (0,0,1)
        uv=((.56,.05),(.95,.05),(.95,.46),(.56,.46)) if mat=="car_paint" else ((0,0),(1,0),(1,1),(0,1))
        body.face([a[i],a[n],b[n],b[i]],mat,normal,uv)
body.face(rings[-1],"car_roof",(0,0,1),((.56,.05),(.95,.05),(.95,.46),(.56,.46)))
import coachwork
coachwork.finish([body.object(materials)],"coupe",("car_paint","car_roof"),.86,distant=True)
for side,label in ((-1,"left"),(1,"right")):
    for name,y,z in (("Front",1.237,.308),("Rear",-1.238,.308)):
        wheel=MeshBuilder(f"{name} {label} wheel")
        a=[(side*.852,y+.3075*cos(i*pi/3),.3075*(1+sin(i*pi/3))) for i in range(6)]
        b=[(side*.61,v,w) for _,v,w in a]
        for i in range(6):
            j=(i+1)%6
            wheel.face([a[i],a[j],b[j],b[i]],"car_tire",(0,a[i][1]-y,a[i][2]-z))
        for ids in ((0,1,2,3),(3,4,5,0)):
            wheel.face([a[i] for i in ids],"car_rim",(side,0,0),[(.5+.5*cos(i*pi/3),.5+.5*sin(i*pi/3)) for i in ids])
        wheel.object(materials)
bpy.context.preferences.filepaths.save_version=0
bpy.ops.wm.save_as_mainfile(filepath=str(OUTPUT.with_name("sedan.blend")))
