"""Blender integration tests. All generated scenes and maps stay under the build tree."""
from pathlib import Path
from math import sin, pi
import json
import sys

import bpy
from mathutils import Vector

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import asset_pipeline as cli
from harbour.baking import Bake, Surface, mean_curvature
from harbour.lod import simplify
from harbour.sculpt import sculpt
from harbour.uv_metrics import audit, mesh_triangles

out = Path(sys.argv[sys.argv.index("--")+1]).resolve()
out.mkdir(exist_ok=True, parents=True)
bpy.ops.wm.read_factory_settings(use_empty=True)


def grid(name, n, z, uv=True):
    points = [(x/n, y/n, z(x/n,y/n)) for y in range(n+1) for x in range(n+1)]
    faces = [(i,i+1,i+n+2,i+n+1) for y in range(n) for x in range(n) for i in [y*(n+1)+x]]
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(points, [], faces)
    mesh.update()
    if uv:
        layer = mesh.uv_layers.new(name="Transfer")
        for loop in mesh.loops:
            layer.data[loop.index].uv = points[loop.vertex_index][:2]
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    obj.location = (4,-1,.3)
    obj.scale = (1.25,.75,1)
    obj["part"] = 5
    return obj


low = grid("panel", 1, lambda x,y: 0)
source = grid("relief", 16, lambda x,y: .022*sin(2*pi*x)*sin(pi*y), uv=False)
bpy.context.view_layer.update()
surface = Surface.evaluated([source])
up = Vector((0,0,1))
for x, sign in ((.25,1),(.75,-1)):
    p = low.matrix_world @ Vector((x,.5,0))
    hit, n, curve, h = surface.project(p,up,.035)
    assert abs(h - sign*.022) < 1e-5
    assert n.z > .99 and curve*sign > 0
    assert surface.project(p,up,.005) is None
assert mean_curvature([Vector((0,0,0)),Vector((1,0,0)),Vector((0,1,0))],[(0,1,2)]) == [0.]*3

# Use a distinct file, with no UVs on the source and no common topology.
external = out/"independent.blend"
bpy.data.libraries.write(str(external), {source})
settings = ["bake","--object",low.name,"--high",source.name,"--high-file",str(external),
            "--layer","Transfer","--width","48","--height","32","--cage",".035","--rays","4"]
cli.run(cli.arguments(settings+["--output",str(out/"maps")]))
report = json.loads((out/"maps/bake.json").read_text())
assert report["hits"] == report["samples"] == 48*32*4
assert report["groups"][0]["high"] == 512
for channel in ("normal","height","detail","curvature","ao","coverage","stretch"):
    image = bpy.data.images.load(str(out/"maps"/(channel+".png")))
    image.colorspace_settings.name = "Non-Color"
    assert tuple(image.size) == (48,32)
    if channel in ("curvature","height"):
        assert image.pixels[(16*48+12)*4] > .5 > image.pixels[(16*48+36)*4]
try:
    cli.run(cli.arguments(settings+["--cage",".0001","--output",str(out/"miss")]))
    raise AssertionError("projection failure was silently accepted")
except ValueError as e:
    assert "projection misses" in str(e), e

# Height and winding must survive a mirrored world transform.
low.scale.x = -1.25
bpy.context.view_layer.update()
raised = sculpt(low, lambda p,n: .01, cuts=7)
bpy.context.view_layer.update()
maps = Bake(16,16,ss=1,rays=0)
maps.transfer(low, Surface.evaluated([raised]), "Transfer")
assert maps.stats()["hits"] == 256
assert all(abs(data[4]-.4) < 1e-4 and data[2] > .999 for data in maps.values.values())
assert len(low.data.polygons) == 1

# Strict failure must still leave a usable review copy, even for one small face.
try:
    cli.run(cli.arguments(["audit","--object",low.name,"--layer","Transfer","--width","64",
                           "--height","8","--mark","--strict","--output",str(out/"review")]))
    raise AssertionError("strict audit missed a stretched chart")
except ValueError as e:
    assert "UV check failed" in str(e), e
assert (out/"review/review.blend").is_file()
assert low.data.polygons[0].select
assert low.data.attributes["h3d_flags"].data[0].value == 1
assert low.data.attributes["h3d_stretch"].data[0].value > 4

# Material splits, hard creases, open boundaries, extra UV layers and part IDs.
patch = grid("panel with seam", 14, lambda x,y: .025*sin(pi*x)*sin(pi*y))
bpy.context.view_layer.update()
m = patch.data
for name in ("outer","inner"):
    m.materials.append(bpy.data.materials.new(name))
second = m.uv_layers.new(name="Paint")
for f in m.polygons:
    f.material_index = int(f.center.x > .5)
    for i in f.loop_indices:
        x,y = m.uv_layers["Transfer"].data[i].uv
        second.data[i].uv = ((x+.5) % 1 if x < .5 else x-.5, y)
for edge in m.edges:
    a,b = (m.vertices[i].co for i in edge.vertices)
    if a.y == b.y == .5:
        edge.use_seam = True
baseline = [tuple(v.co) for v in m.vertices]
fixed = {p for p in baseline if p[0] in (0,.5,1) or p[1] in (0,.5,1)}
for ratio in (.75,.45):
    reduced, stats = simplify(patch, ratio, uv_policy=("Transfer",128,128,2.))
    assert stats["output"] < stats["input"] and stats["output"] >= stats["target"]
    assert fixed <= {tuple(v.co) for v in reduced.data.vertices}
    assert reduced["part"] == 5 and len(reduced.data.uv_layers)==2
    assert {p.material_index for p in reduced.data.polygons} == {0,1}
    uv = list(mesh_triangles([reduced],"Transfer",128,128,16))
    assert not any(audit(uv,128,128,unique=True)["counts"].values())
    assert baseline == [tuple(v.co) for v in m.vertices]
cli.run(cli.arguments(["lod","--object",patch.name,"--ratios",".75",".45","--output",str(out)]))
assert patch.name == "panel with seam"
for i in range(1,3):
    with bpy.data.libraries.load(str(out/f"lod{i}.blend")) as (src, dst):
        assert src.objects == [patch.name]
        dst.objects = list(src.objects)
    obj = dst.objects[0]
    assert obj["part"] == 5 and len(obj.data.loop_triangles) < len(m.loop_triangles)
print("Harbour3D geometry projection, curvature and LOD checks passed")
