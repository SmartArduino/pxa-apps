"""Refine the runner and guardian silhouettes across their existing shape keys.

Run inside Blender with the original model open. Pass the new .blend path
after --. Vertex correspondence, UVs and animation actions stay intact.
"""
import sys
from mathutils import Vector
import bpy


def reshape(key, vertices, scale, offset=0, anchor=None):
    coords = key.data
    if anchor is None:
        anchor = sum((coords[i].co for i in vertices), Vector()) / len(vertices)
    for i in vertices:
        point = coords[i].co - anchor
        coords[i].co = anchor + Vector((
            point.x * scale[0] + offset, point.y * scale[1], point.z * scale[2]))


def explorer(mesh):
    if len(mesh.vertices) != 692:
        raise ValueError("Expected the original Explorer mesh")
    for key in mesh.shape_keys.key_blocks:
        # The side satchel and its buckle use the same deformation.
        reshape(key, range(454, 482), (1.25, 1.19, 1.20), -.027)
        # Grow the loose end out from the neck while it follows the pose.
        collar = sum((key.data[i].co for i in range(494, 512)), Vector()) / 18
        reshape(key, range(512, 517), (1.22, 1.19, 1.08), anchor=collar)


def guardian(mesh):
    if len(mesh.vertices) != 496:
        raise ValueError("Expected the original Guardian mesh")
    for mat, color in {
        "pelt": (.23, .26, .30, 1.0),
        "ruff": (.16, .19, .23, 1.0),
        "belly": (.41, .41, .42, 1.0),
        "jade": (.23, .57, .46, 1.0),
        "edge": (.72, .55, .31, 1.0),
        "amber": (1.0, .78, .33, 1.0),
    }.items():
        mesh.materials[mat].diffuse_color = color
    for key in mesh.shape_keys.key_blocks:
        for side, plates, jewel in ((-1, 137, 131), (1, 312, 306)):
            for i in range(3):
                # The bronze rim and jade inset belong to a single plate.
                start = plates + 8 * i
                reshape(key, range(start, start + 8),
                        (1.19 - .03 * i, 1.40 - .08 * i, 1.18), side * .025)
            reshape(key, range(jewel, jewel + 3), (1.0, 1.22, 1.24), side * .013)


if __name__ == "__main__":
    obj = next(o for o in bpy.context.scene.objects if o.type == "MESH")
    {"Explorer": explorer, "Guardian": guardian}[obj.name](obj.data)
    bpy.ops.wm.save_as_mainfile(filepath=sys.argv[sys.argv.index("--") + 1], compress=True)
