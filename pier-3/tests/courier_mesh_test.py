"""Run with blender -b --python-exit-code 1 -P tests/courier_mesh_test.py."""
from pathlib import Path

import bpy
from mathutils import Vector
from mathutils.bvhtree import BVHTree

ART = Path(__file__).resolve().parents[1] / 'art'


import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "harbour3d" / "tools"))
from harbour.mesh_checks import solid

def check_crop():
    # Test the actual exported millimetre positions. The forehead used to
    # penetrate the swept side of the crown during a raised side view.
    hair = bpy.data.objects['Swept crop']
    head = bpy.data.objects['Jaw and cheekbones']
    assert hair['part'] == head['part'] == 9
    assert all(m.name == 'HAIR' for m in hair.data.materials)
    def packed(obj):
        return [Vector(tuple(round(c * 1000) / 1000 for c in obj.matrix_world @ v.co))
                for v in obj.data.vertices]
    points = packed(hair)
    faces = [list(face.vertices) for face in hair.data.polygons]
    shell = BVHTree.FromPolygons(points, faces, all_triangles=True)
    for point in packed(head):
        if point.z < 1.79:
            continue
        _, _, _, clearance = shell.ray_cast(point, Vector((0, 0, 1)))
        assert clearance is not None and clearance > .001, (point, clearance)
    # The UV seam belongs on the rear centreline. No side triangle may
    # interpolate all the way across the island at the wrap.
    crown = len(points) - 1
    uv = hair.data.uv_layers.active.data
    for tri in hair.data.polygons:
        if crown not in tri.vertices:
            u = [uv[i].uv.x for i in tri.loop_indices]
            assert max(u) - min(u) < .25


def check(filename, section_size):
    bpy.ops.wm.open_mainfile(filepath=str(ART / filename), load_ui=False)
    check_crop()
    sling = bpy.data.objects['Continuous shoulder sling']
    bag = bpy.data.objects['Gusseted dispatch satchel']
    assert sling['part'] == bag['part'] == 0, 'Both anchors must follow the torso'
    strap_tree, bag_tree = solid(sling), solid(bag)
    assert strap_tree.overlap(bag_tree), filename
    assert solid(sling, True).overlap(solid(bag, True)), filename
    # The first and last sections of the sweep are the two embedded ends.
    verts = [sling.matrix_world @ v.co for v in sling.data.vertices]
    ends = (verts[:section_size], verts[-section_size:])
    anchors = [sum(section, Vector((0, 0, 0))) / len(section) for section in ends]
    assert anchors[1].x - anchors[0].x > .2, 'Anchors must be on opposite sides of the bag'
    for anchor in anchors:
        point, normal, _, distance = bag_tree.find_nearest(anchor)
        assert (anchor - point).dot(normal) < 0 and distance > .003, (filename, anchor)
    assert any(p.z > 1.49 and p.x > .12 for p in verts), 'Missing shoulder'
    assert any(p.y > .17 and p.z > 1.2 for p in verts), 'Missing chest'
    for side in ('Left', 'Right'):
        for part in ('upper sleeve', 'lower sleeve'):
            solid(bpy.data.objects[f'{side} {part}'])
    print(filename, 'hair clearance, UVs, closed sling, both anchors, bag and sleeves passed')


check('courier.blend', 4)
check('courierLow.blend', 3)
