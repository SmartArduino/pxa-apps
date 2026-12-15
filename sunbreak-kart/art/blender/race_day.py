"""Author roadside landmarks and place them beside the four existing layouts."""

from math import atan2, pi
from pathlib import Path
import sys

import bpy
from mathutils import Vector

sys.path.insert(0, str(Path(__file__).parent))
from extend_courses import asset, box, geometry, instance, material, sample_route


def shelter(name, roof_color, ridge=False):
    group = asset(name)
    timber = material("Shelter frame", "86563d")
    base = material("Shelter stone", "e3c8a4")
    roof = material(name + " roof", roof_color)
    box(group, "Stone deck", 0, 0, -.28, 4.1, 2.9, .49, base)
    for x in (-1.75, 1.75):
        for y in (-1.1, 1.1):
            box(group, f"Post {x} {y}", x, y, .2, .24, .24, 2.2, timber)
    corners = [(-2.25, -1.53, 2.37), (2.25, -1.53, 2.37), (2.25, 1.53, 2.37),
               (-2.25, 1.53, 2.37), (-2.25, 0, 3.24), (2.25, 0, 3.24)]
    geometry(group, "Canopy", corners, ((0, 1, 5, 4), (4, 5, 2, 3)), roof)
    if ridge:
        for x in (-1.30, 0, 1.30):
            box(group, f"Lookout rail {x}", x, 1.25, .83, 1.29, .14, .17, timber)
    else:
        for n in range(3):
            box(group, "Grandstand terrace", 0, .16 + n * .47, .21, 3.22, .43, .29 + n * .22, roof)
    return group


def beacon():
    group = asset("CourseBeacon")
    steel = material("Beacon steel", "365764")
    amber = material("Beacon amber", "ffb341")
    white = material("Beacon ivory", "fff1c7")
    box(group, "Footing", 0, 0, -.28, 1.43, 1.43, .55, steel)
    box(group, "Mast", 0, 0, .25, .42, .42, 3.4, steel)
    for z in (1.28, 2.42, 3.36):
        box(group, "High visibility band", 0, 0, z, .45, .45, .33, white)
    box(group, "Lens", 0, 0, 3.72, .78, .78, .52, amber)
    box(group, "Cap", 0, 0, 4.22, 1.02, 1.02, .18, steel)
    return group


def launch_posts():
    stands = [shelter("HarborGrandstand", "1b9797"), shelter("RidgeLookout", "538d79", ridge=True)]
    marker = beacon()
    sites = {
        0: [(3, 11.9, stands[0]), (43, 11.5, marker), (100, 12.4, stands[0])],
        1: [(4, 12.9, stands[0]), (76, 11.9, marker), (117, 12.9, marker)],
        2: [(3, 11.1, marker), (29, 11.1, marker), (91, 12.3, marker)],
        3: [(4, 12.6, stands[1]), (73, 12.6, stands[1]), (103, 12.1, marker)],
    }
    for scene in (s for s in bpy.data.scenes if "kart_course" in s):
        course = scene["kart_course"]
        path = sample_route(course)
        for section, lane, collection in sites[course]:
            heading = path[(section + 1) % len(path)] - path[section - 1]
            turn = atan2(-heading.x, heading.y) + pi / 2
            center = path[section] + Vector((heading.y, -heading.x, 0)).normalized() * lane
            span = max(Vector((v.co.x, v.co.y)).length for obj in collection.objects for v in obj.data.vertices)
            edge = min(
                Vector((center.x - closest.x, center.y - closest.y)).length
                for a, b in zip(path, path[1:] + path[:1])
                for line in [Vector((b.x - a.x, b.y - a.y, 0))]
                for closest in [a + line * max(0, min(1, (center - a).dot(line) / line.length_squared))]
            )
            if edge < 7.5 + span + .3:
                raise ValueError(f"Course {course}, section {section}: insufficient verge clearance {edge:.2f}")
            instance(scene, path, section, lane, collection, turn)


if __name__ == "__main__":
    launch_posts()
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_as_mainfile(filepath=sys.argv[sys.argv.index("--") + 1], compress=True)
