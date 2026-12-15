"""Add route controls and the two highland layouts to a Coastal Circuit workshop."""
import argparse
import math
from pathlib import Path
import sys
import bpy
from mathutils import Vector

ROUTES = (
    ((-48, -22), (-49, 13), (-39, 42), (-10, 53), (10, 41), (35, 47),
     (57, 23), (48, -4), (57, -28), (32, -53), (1, -46), (-29, -55)),
    ((-60, -23), (-60, 11), (-40, 41), (-11, 52), (20, 48), (48, 30),
     (25, 10), (41, -7), (58, -34), (26, -52), (4, -25), (-32, -41)),
    ((-52, -43), (-59, -8), (-49, 27), (-24, 53), (7, 49), (28, 29),
     (51, 40), (65, 11), (57, -26), (36, -51), (7, -59), (-25, -53)),
    ((-54, -28), (-64, 8), (-47, 36), (-24, 29), (-10, 57), (20, 57),
     (52, 39), (62, 7), (49, -24), (19, -46), (-8, -34), (-34, -48)),
)
HEIGHTS = ((2.7, 2.4, .9), (2.7, 2.4, 2.1), (3.9, 3.6, 1.65), (6.2, 4.5, 2.15))


def geometry(group, name, vertices, faces=(), material=None, edges=()):
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(vertices, edges, faces)
    mesh.update()
    obj = bpy.data.objects.new(name, mesh)
    group.objects.link(obj)
    if material:
        obj.data.materials.append(material)
    return obj


def material(name, color):
    mat = bpy.data.materials.get(name) or bpy.data.materials.new(name)
    srgb = tuple(c / 255 for c in bytes.fromhex(color))
    mat.diffuse_color = (*[c / 12.92 if c <= .04045 else ((c + .055) / 1.055) ** 2.4 for c in srgb], 1)
    mat.use_nodes = True
    mat.node_tree.nodes.get("Principled BSDF").inputs["Base Color"].default_value = mat.diffuse_color
    return mat


def asset(name):
    scene = bpy.data.scenes.new("Workshop · " + name)
    scene["kart_asset"] = name
    scene.frame_start, scene.frame_end, scene.render.fps = 1, 49, 24
    group = bpy.data.collections.new(name)
    scene.collection.children.link(group)
    return group


def box(group, name, x, y, z, w, d, h, mat):
    corners = [(x + sx * w / 2, y + sy * d / 2, z + dz * h)
               for dz in (0, 1) for sx, sy in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    return geometry(group, name, corners, [(3, 2, 1, 0), (4, 5, 6, 7), (0, 1, 5, 4),
                                           (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)], mat)


def stratum(group, name, center, base, height, lower, upper, color):
    x, y = center
    outline = [Vector((math.cos(i * math.tau / 7), math.sin(i * math.tau / 7))) *
               (1 + .14 * math.sin(i * 4.1)) for i in range(7)]
    verts = [(x + p.x * radius + shift, y + p.y * radius, z)
             for radius, z, shift in ((lower, base, 0), (upper, base + height, .24)) for p in outline]
    faces = [(i, (i + 1) % 7, 7 + (i + 1) % 7, i + 7) for i in range(7)] + [tuple(range(7, 14))]
    geometry(group, name, verts, faces, material(name.split(" · ")[0], color))


def build_canyon():
    group = asset("CanyonStack")
    for x, y, size in ((0, 0, 1), (-2.9, 1.6, .59), (2.7, 1.8, .68)):
        for z, h, lo, hi, name, color in (
            (0, 1.25, 2.5, 2.35, "Iron sandstone", "b45b3f"),
            (1.25, 2.65, 2.35, 1.7, "Rust cliffs", "ce7750"),
            (3.9, .48, 1.7, 1.55, "Pale sediment", "f3ac73"),
            (4.38, 2.15, 1.55, 1.03, "Weathered mesa", "a94b36"),
        ):
            stratum(group, name + f" · {x}", (x, y), z * size, h * size, lo * size, hi * size, color)
    return group


def build_windmill():
    group = asset("RidgeMill")
    stone = material("Ridge limestone", "d8c9a5")
    timber = material("Ridge timber", "805a45")
    canvas = material("Ivory wind sails", "fff2c4")
    box(group, "Mill footing", 0, 0, 0, 3.15, 2.92, .45, timber)
    box(group, "Mill tower", 0, 0, .45, 2.5, 2.37, 4.08, stone)
    roof = [(-1.48, -1.33, 4.45), (1.48, -1.33, 4.45), (1.48, 1.33, 4.45),
            (-1.48, 1.33, 4.45), (0, -1.33, 5.85), (0, 1.33, 5.85)]
    geometry(group, "Gabled roof", roof, [(0, 1, 4), (3, 5, 2), (1, 2, 5, 4), (3, 0, 4, 5)],
             material("Ridge copper roof", "417471"))
    box(group, "Mill door", .63, -1.19, .44, .61, .10, 1.3, timber)
    for i in range(4):
        blade = box(group, f"Sail {i}", 0, 0, 1.02, .73, .12, 2.14, canvas)
        blade.location = (0, -1.52, 4.37)
        for frame in range(1, 50, 6):
            blade.rotation_euler.y = (i / 4 + (frame - 1) / 48) * math.tau
            blade.keyframe_insert(data_path="rotation_euler", frame=frame)
    box(group, "Sail axle", 0, -1.52, 4.23, .38, .65, .38, timber)
    return group


def sample_route(index):
    controls = [Vector(p) for p in ROUTES[index]]
    base, swell, detail = HEIGHTS[index]
    points = []
    for section in range(144):
        i, part = divmod(section, 12)
        t = part / 12
        a, b, c, d = (controls[(i + j) % len(controls)] for j in (-1, 0, 1, 2))
        point = (2*b + (c-a)*t + (2*a-5*b+4*c-d)*t*t + (3*b-a-3*c+d)*t*t*t) * .5
        phase = math.tau * section / 144
        height = base + swell * math.sin(2 * phase - .5) + detail * math.sin(3 * phase + .4)
        points.append(Vector((point.x, point.y, height)))
    return points


def layout(index, scene):
    group = bpy.data.collections.new("Route controls")
    scene.collection.children.link(group)
    scene["kart_height"] = HEIGHTS[index]
    count = len(ROUTES[index])
    route = geometry(group, "Course waypoints", [(x, y, 0) for x, y in ROUTES[index]],
                     edges=[(i, (i + 1) % count) for i in range(count)])
    route["kart_route"] = True
    route.display_type = 'WIRE'
    route.show_in_front = True
    points = sample_route(index)
    if index >= 2:
        verts = []
        for i, p in enumerate(points):
            delta = points[(i+1) % len(points)] - points[i-1]
            normal = Vector((delta.y, -delta.x, 0)).normalized()
            verts.extend((p - 5.4 * normal, p + 5.4 * normal))
        geometry(group, "Pavement preview", verts,
                 [(2*i, 2*i+1, (2*i+3) % len(verts), (2*i+2) % len(verts)) for i in range(len(points))],
                 material("Track asphalt", "555262"))
    return points


def instance(scene, points, section, distance, group, yaw, phase=0):
    i = section
    p = points[i]
    delta = points[(i+1) % len(points)] - points[i-1]
    normal = Vector((delta.y, -delta.x, 0)).normalized()
    obj = bpy.data.objects.new(f"{group.name} · {section:03}", None)
    scene.collection.objects.link(obj)
    obj.instance_type, obj.instance_collection = 'COLLECTION', group
    obj.location = p + distance * normal
    obj.rotation_euler.z = yaw
    obj["phase_seconds"] = phase


def main(output):
    start = bpy.context.window.scene
    canyon, mill = build_canyon(), build_windmill()
    for index, scene_name in ((0, "Lighthouse Bay · layout"), (1, "Switchback Cove · layout"),
                              (2, "Redstone Canyon · layout"), (3, "Pinewind Ridge · layout")):
        scene = bpy.data.scenes.get(scene_name) or bpy.data.scenes.new(scene_name)
        scene["kart_course"] = index
        points = layout(index, scene)
        if index == 2:
            for section, distance, yaw in ((9, 14, .25), (24, 15, .4), (81, 14, -.6), (124, 14, .1)):
                instance(scene, points, section, distance, canyon, yaw)
        if index == 3:
            for section, distance, yaw in ((15, 14, -.9), (53, 14, .6), (108, 14, 1.1)):
                instance(scene, points, section, distance, mill, yaw, section * .11)
        scene.view_settings.view_transform = 'Standard'
    bpy.context.window.scene = start
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_as_mainfile(filepath=str(output), compress=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    main(parser.parse_args(sys.argv[sys.argv.index("--")+1:]).output)
