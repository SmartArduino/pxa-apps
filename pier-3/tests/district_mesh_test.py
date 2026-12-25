"""Check axis-aligned overlaps on the same 5 mm grid as export_district.py.

Run with blender -b --python-exit-code 1 -P tests/district_mesh_test.py.
"""
from collections import defaultdict
from pathlib import Path
import bpy


import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "harbour3d" / "tools"))
from harbour.mesh_checks import separated

def check_tree(obj):
    mesh = obj.data
    def faces(material):
        return [f for f in mesh.polygons if mesh.materials[f.material_index].name == material]

    wood, leaves = faces("WOOD"), faces("LEAVES")
    assert wood and len(leaves) == 20, obj.name
    trunk = [mesh.vertices[i].co for f in wood for i in f.vertices]
    x, y = [(min(v[k] for v in trunk) + max(v[k] for v in trunk)) / 2 for k in range(2)]
    crown = [mesh.vertices[i].co for f in leaves for i in f.vertices]
    # No side of either ring may be culled when viewed from outside.
    for f in leaves:
        if len(f.vertices) == 4:
            assert (f.center.x-x)*f.normal.x + (f.center.y-y)*f.normal.y > 0, obj.name
        else:
            assert (f.center.z - max(v.z for v in trunk))*f.normal.z > 0, obj.name
    assert min(v.z for v in crown) < max(v.z for v in trunk) < max(v.z for v in crown)
    assert max((v.x-x)**2 + (v.y-y)**2 for v in trunk) < min(
        (v.x-x)**2 + (v.y-y)**2 for v in crown) * .75


def check_tram():
    body = bpy.context.scene.objects["Western terminus tram"].data
    gear = bpy.context.scene.objects["Tram underframe"].data
    counts = [0, 0, 0, 0]
    for face in body.polygons:
        assert not body.attributes["flags"].data[face.index].value & 16, "floating decal on tram"
        if body.materials[face.material_index].name != "TRAM":
            continue
        # A whole polygon must stay within one 24x24 subcell, including
        # when reduced to the 12x12 traffic mip.
        islands = set()
        for loop in face.loop_indices:
            u, v = body.uv_layers.active.data[loop].uv
            islands.add(int(u > .5) + 2 * int(v < .5))
        assert len(islands) == 1
        counts[islands.pop()] += 1
    # 28 side windows, 12 end windows, four doors and two headlamps.
    assert counts[0] == 40 and counts[1] == 4 and counts[3] == 2, counts
    assert len(gear.vertices) == 4 * 16
    for vertex in gear.vertices:
        x, y, height = vertex.co
        assert min(abs(y - 35.26), abs(y - 36.34)) < .066
        assert .044 <= height <= .636 and -3.48 < x < 1.15
    # Reject a return to single billboard wheel faces.
    from collections import Counter
    edges = Counter(edge for face in gear.polygons for edge in face.edge_keys)
    assert all(count == 2 for count in edges.values())


def check():
    bpy.ops.wm.open_mainfile(filepath=str(Path(__file__).resolve().parents[1] / 'art/district.blend'),
                             load_ui=False)
    check_tram()
    # Sweep the standing head and foot space across both front faces. This
    # catches closed shop windows and misplaced jambs even if no faces overlap.
    from mathutils import Vector
    deps = bpy.context.evaluated_depsgraph_get()
    for x,side,lo,hi in ((-22.35,1,13.46,15.10),(-8.35,-1,18.05,19.95)):
        def hit(z,h):
            return bpy.context.scene.ray_cast(deps,Vector((x+.24*side,z,h)),
                                              Vector((-side,0,0)),distance=.54)[0]
        for h in (.11,1.15,1.8,2.37):
            assert not any(hit(z,h) for z in (lo+.08,(lo+hi)*.5,hi-.08))
            assert hit(lo-.08,h) and hit(hi+.08,h)
        assert hit((lo+hi)*.5,2.64)
    planes = defaultdict(list)
    paint = 0
    shores = []
    trees = 0
    for obj in bpy.context.scene.objects:
        if obj.type != 'MESH' or obj.hide_render:
            continue
        m = obj.data
        xyz = [tuple(round(200 * c) for c in obj.matrix_world @ v.co) for v in m.vertices]
        if obj.name.startswith(("Plane tree ", "Park trees ")):
            check_tree(obj)
            trees += 1
        if obj.name.startswith("Kowloon waterfront "):
            toe = [v for v in xyz if v[2] < 0]
            assert toe and max(v[2] for v in toe) < -.46 * 200
            # Every skyline facade starts inland and above the revetment.
            for f in m.polygons:
                if m.materials[f.material_index].name in {"WINDOWS", "WALL"}:
                    assert all(xyz[i][1] > 138*200 and xyz[i][2] >= 2*200 for i in f.vertices)
            shores.append((min(toe), max(toe)))
        for face in m.polygons:
            corners = [xyz[i] for i in face.vertices]
            if m.materials[face.material_index].name=="TAPE" and int(obj.get("range_m",0))==145:
                paint+=1
                for x,z,y in corners:
                    grade = min(320,max(0,(x-5600)*.2)) + min(600,max(0,(-11250-z)*.16))
                    grade += min(850,max(0,(-17500-z)*.17))
                    assert abs(y-grade)<=1,(obj.name,x,z,y,grade)
            assert not obj.name.startswith(("Northbound tape ", "Cross street tape ",
                                            "Freight lane ", "Loading box ", "Outer junction "))
            for axis in range(3):
                if len({p[axis] for p in corners}) != 1:
                    continue
                polygon = [p[:axis] + p[axis+1:] for p in corners]
                xs, ys = zip(*polygon)
                double = m.attributes['flags'].data[face.index].value & 1
                normal = obj.matrix_world.to_3x3().inverted().transposed() @ face.normal
                side = 0 if double else (1 if normal[axis] > 0 else -1)
                label = (obj.name, face.index, m.materials[face.material_index].name)
                planes[axis, corners[0][axis]].append(
                    (min(xs), max(xs), min(ys), max(ys), side, label, polygon))
                break
    conflicts = []
    for plane, faces in planes.items():
        faces.sort()
        for i, (x, X, y, Y, side, name, a) in enumerate(faces):
            for j in range(i + 1, len(faces)):
                u, U, v, V, other, label, b = faces[j]
                if u >= X:
                    break
                if side * other < 0 or v >= Y or V <= y:
                    continue
                if not separated(a, b) and not separated(b, a):
                    conflicts.append((plane, name, label))
    shores.sort()
    assert trees >= 3 and len(shores) == 10
    assert all(a[1] == b[0] for a, b in zip(shores, shores[1:])), shores
    print('Checked', trees, 'tree crowns and', len(shores), 'waterfront segments')
    assert paint>200
    print('Checked',paint,'inlaid road marking faces')
    print('Coplanar overlaps:', len(conflicts), 'across', sum(map(len, planes.values())), 'faces')
    assert not conflicts, conflicts[:16]


check()
