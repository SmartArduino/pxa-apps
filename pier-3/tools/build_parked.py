"""Build the closed, street-distance coupe. Export with tools/export_models.py."""
from math import cos, pi, sin
from pathlib import Path
import sys
sys.path.insert(0, str(Path(__file__).resolve().parent))
from build_coupe import MeshBuilder, OUTPUT, NOSE, TAIL, bpy, cap, setup
import coachwork

materials = setup()
shell = MeshBuilder("Street coupe")
# Same overhangs, wheel centres, glass perimeter and COACH0 UVs as the driving rig.
# Lower and upper rails share each cross-section, including at the wheel arches.
# y, sill height, belt height, half width
stations = [
    (TAIL, .215, .774, .744), (-1.662, .173, .822, .838),
    (-1.455, .622, .828, .844), (-1.238, .682, .826, .845),
    (-1.019, .622, .824, .845), (-.820, .167, .820, .843),
    (-.568, .159, .818, .842), (-.465, .159, .815, .842),
    (.720, .159, .782, .842), (.822, .163, .777, .843),
    (1.020, .622, .769, .845), (1.237, .680, .761, .845),
    (1.456, .622, .747, .843), (1.657, .177, .732, .836),
    (NOSE, .222, .624, .737),
]
roof = [(-.861, 1.222), (-.704, 1.257), (-.636, 1.269), (-.571, 1.274),
        (-.516, 1.279), (-.419, 1.286), (.166, 1.276), (.255, 1.245)]
def windscreen(points, sign):
    # A narrow recessed seal keeps the reflected sky off the paint and
    # preserves the rear window outline at a shallow viewing angle.
    centre = [sum(axis)*.25 for axis in zip(*points)]
    glass = [tuple(.92*v+.08*c for v,c in zip(point,centre)) for point in points]
    for i in range(4):
        shell.face([points[i-1],points[i],glass[i],glass[i-1]],"car_trim",(0,sign,1))
    shell.face(glass,"car_glass",(0,sign,1))


rails = {}
for side in (-1, 1):
    bottom = [(side * (x - (.028 if h < .24 else 0)), y, h) for y, h, z, x in stations]
    belt = [(side * (x - .040), y, z) for y, h, z, x in stations]
    top = [(side * .636, y, z) for y, z in roof]
    rails[side] = bottom, belt, top
    for i in range(len(bottom)-1):
        a,b = bottom[i:i+2]
        shell.face([a,b,belt[i+1],belt[i]], "car_paint", (side,0,0))
    for i, mat in enumerate(("car_paint","car_glass","car_glass","car_glass","car_trim","car_glass","car_paint")):
        q = [belt[i+2],belt[i+3],top[i+1],top[i]]
        uv = [(.05+.90*(y+1.24)/1.96,.05+.90*(z-.78)/.51) for x,y,z in q]
        shell.face(q, mat, (side,0,.35), uv if mat=="car_glass" else ((0,0),(1,0),(1,1),(0,1)))
    # Close the wheel wells behind the moving wheels.
    for first in (1, 9):
        ring = bottom[first:first+5]
        back = [(side*.59,y,z) for x,y,z in ring]
        for i in range(4):
            shell.face([ring[i+1],ring[i],back[i],back[i+1]],"car_tire",(0,ring[i+1][2]-ring[i][2],-1))
        shell.face([back[0],back[1],back[3],back[4]],"car_tire",(side,0,0))
        shell.face(back[1:4],"car_tire",(side,0,0),((0,0),(.5,1),(1,0)))

left, right = rails[-1], rails[1]
for i in range(len(stations)-1):
    if i<2 or i>=9:
        shell.face([left[1][i],right[1][i],right[1][i+1],left[1][i+1]],"car_paint",(0,0,1))
for i in range(len(roof)-1):
    shell.face([left[2][i],right[2][i],right[2][i+1],left[2][i+1]],"car_roof",(0,0,1))
for sign, end, glass in ((-1,0,2),(1,-1,9)):
    a,b=rails[sign],rails[-sign]
    shell.face([a[0][end],b[0][end],b[1][end],a[1][end]],
               "car_rear" if sign<0 else "car_front",(0,sign,0))
    windscreen([a[1][glass],b[1][glass],b[2][end],a[2][end]],sign)
coachwork.finish([shell.object(materials)],"coupe",("car_paint","car_roof"),.86,distant=True)
for side,label in ((-1,"left"),(1,"right")):
    for name,y in (("Front",1.237),("Rear",-1.238)):
        wheel = MeshBuilder(f"{name} {label} wheel")
        h = .3075
        profile = [(cos(i*pi/4),sin(i*pi/4)) for i in range(8)]
        a,b = [[(side*x,y+h*c,h+h*s) for c,s in profile] for x in (.830,.635)]
        for i,(c,s) in enumerate(profile):
            j=(i+1)%8
            wheel.face([a[i],a[j],b[j],b[i]],"car_tire",(0,c,s))
        cap(wheel,a[0][0],y,h,"car_rim",side)
        cap(wheel,b[0][0],y,h,"car_tire",-side)
        wheel.object(materials)
bpy.context.preferences.filepaths.save_version=0
bpy.ops.wm.save_as_mainfile(filepath=str(OUTPUT.with_name("parkedCoupe.blend")))
