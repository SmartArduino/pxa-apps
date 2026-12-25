"""Make an independent high/low pair in a fresh Blender background process."""
from math import exp, hypot, tanh
from pathlib import Path
import sys
import bpy

if not bpy.app.background or bpy.data.filepath:
    raise RuntimeError("use a new background process with --factory-startup")
out = Path(sys.argv[sys.argv.index("--")+1]).resolve()
out.mkdir(parents=True, exist_ok=True)
bpy.ops.wm.read_factory_settings(use_empty=True)


def surface(x, y):
    # Millimetres. Raised flange, compressed gasket, countersunk fasteners
    # and five pressed ventilation ribs with a recessed lower lip.
    edge = hypot(max(abs(x)-128,0), max(abs(y)-68,0))
    z = 2.2*tanh((edge-11)/2.6) - 2.4*exp(-((edge-5)/2.4)**2)
    hole = hypot(abs(x)-132, abs(y)-72)
    z -= 2.5*exp(-((hole-9)/2)**2)
    z += 3.8*exp(-(hole/7)**4)
    z -= 2.1*exp(-((abs(x)-132)/1.5)**2-((abs(y)-72)/5)**6)
    for row in (-2,-1,0,1,2):
        d = y-22*row
        fade = .5*(1-tanh((abs(x)-90)/6))
        z += fade*(5.8*exp(-((d-2)/5.5)**2) - 3.8*exp(-((d+4)/2.7)**2))
    return z/1000


def panel(name, cols, rows, high):
    coords = [(i/cols, j/rows) for j in range(rows+1) for i in range(cols+1)]
    vertices = []
    for u,v in coords:
        x, y = (u-.5)*320, (v-.5)*200
        vertices.append((x/1000, y/1000, surface(x,y) if high else 0))
    faces = [(a,a+1,a+cols+2,a+cols+1) for j in range(rows)
             for i in range(cols) for a in [j*(cols+1)+i]]
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(vertices,[],faces)
    mesh.update()
    uv = mesh.uv_layers.new(name="PanelUV")
    for loop in mesh.loops:
        u,v = coords[loop.vertex_index]
        uv.data[loop.index].uv = ((4+320*u)/328, (4+200*v)/208)
    for p in mesh.polygons:
        p.use_smooth = high
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    obj.hide_render = high
    obj.hide_set(high)


panel("Panel",1,1,False)
panel("Sculpt",160,100,True)
bpy.context.preferences.filepaths.save_version = 0
bpy.ops.wm.save_as_mainfile(filepath=str(out/"panel.blend"),compress=True)
