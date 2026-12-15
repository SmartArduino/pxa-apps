"""Check the seated driver's clearances in the editable Blender model."""
import bpy
from mathutils import Vector
from mathutils.bvhtree import BVHTree


def surface(objects):
    vertices, polygons = [], []
    for obj in objects:
        start = len(vertices)
        vertices.extend(obj.matrix_world @ v.co for v in obj.data.vertices)
        polygons.extend(tuple(start + index for index in face.vertices) for face in obj.data.polygons)
    assert vertices and polygons
    return BVHTree.FromPolygons(vertices, polygons), vertices


def height_at(tree, x, y, z, up):
    point, _, _, _ = tree.ray_cast(Vector((x, y, z)), Vector((0, 0, up)), 2)
    assert point is not None, (x, y, z)
    return point.z


kart = bpy.data.collections['Kart']
rider = bpy.data.collections['RiderBase']
seat, _ = surface([kart.objects['Molded bucket · shell, cushion and harness ports']])
pelvis, _ = surface([rider.objects['Seated pelvis']])
legs, _ = surface(rider.objects)
for part in kart.objects:
    if part.name.startswith(('Wedge nose', 'Honeycomb chassis', 'Flow channel', 'Cockpit rub rail', 'Steering shaft')):
        panel, _ = surface([part])
        assert not legs.overlap(panel), f'Driver intersects {part.name}'

# Centreline contact measures the gap above the actual cushion, accounting for
# the slope of both meshes. Soft fabric can settle slightly into the padding.
gap = height_at(pelvis, 0, -.20, .20, 1) - height_at(seat, 0, -.20, 1.5, -1)
assert -.003 <= gap <= .003, f'Pelvis/cushion gap {gap:.4f} m'

_, nose = surface([kart.objects['Wedge nose · enamel race plate']])
_, soles = surface([o for o in rider.objects if o.name.startswith('Blown rubber sole')])
clearance = min(p.y for p in nose) - max(p.y for p in soles)
assert clearance >= .025, f'Shoe/nose clearance {clearance:.4f} m'
for side in (-1, 1):
    x = side * .212
    pedal, _ = surface([p for p in kart.objects if p.name.startswith('Pedal') and p.location.x * side > 0])
    boot, _ = surface([p for p in rider.objects if p.name.startswith('Blown rubber sole') and p.location.x * side > 0])
    toe_gap = height_at(boot, x, .774, .2, 1) - height_at(pedal, x, .774, 1, -1)
    assert -.015 <= toe_gap <= .015, f'Boot/pedal gap {toe_gap:.4f} m'
print(f'Cockpit fit OK. Cushion gap {gap*1000:.1f} mm, toe-to-cowl clearance {clearance*1000:.1f} mm.')
