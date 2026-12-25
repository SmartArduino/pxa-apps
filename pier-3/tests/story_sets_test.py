"""Open editable cinematic sets in Blender and verify their game-space contracts."""
from pathlib import Path
import sys

import bpy
from mathutils import Vector

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from build_sets import SETS

assert len(set(SETS)) == len(SETS)
animated = {
    "hold": ("Hinged cover", "Handle", "Guard rail"),
    "teaRoom": ("Fan blade",),
    "tenement": ("Fan blade",),
    "backLane": ("Sliding door", "Latch"),
    "roofline": ("Shirts",),
    "recordDeck": ("Vinyl", "Label"),
    "casualty": ("Rescue blanket",),
    "relayBox": ("Breaker",),
    "driverCab": ("Wheel rim", "Wheel spoke", "Horn pad"),
    "signalShirt": ("Hem", "Hem reverse"),
    "wheelDeck": ("Wheel spoke", "Wheel rim", "Boss"),
    "launchDeck": ("Sliding cabin door", "Brass pull"),
    "cassetteDeck": ("Spool", "Hub"),
}
surfaces = set()
triangle_count = 0
for name in SETS:
    bpy.ops.wm.open_mainfile(filepath=str(ROOT / "art" / (name + ".blend")), load_ui=False)
    scene = bpy.context.scene
    # Printed parts must use a face of their parent solid. Separate transport
    # spools and buttons are animated and deliberately retain their own mesh.
    obsolete = {"Gauges", "Tread edge", "Lamp lens", "Chop paper", "Signed copy",
                "Fresh produce", "Fish crates", "Tape transport", "Cassette face"}
    for obj in scene.objects:
        tag = obj.name.partition(".")[0]
        assert tag not in obsolete and not tag.startswith("Inset "), (name, tag)
        if name == "teaRoom":
            assert tag not in {"Frosted glass", "Mullion", "Sill"}, "window blocks cafe entrance"
    vertices = set()
    for obj in scene.objects:
        assert obj.type == "MESH" and not obj.hide_render, (name, obj.name)
        mesh = obj.data
        part = obj["part"]
        assert 0 <= part < 12
        vertices.update(
            (*[round(c * 1000) for c in obj.matrix_world @ v.co], part) for v in mesh.vertices
        )
        uv = mesh.uv_layers.active.data
        for face in mesh.polygons:
            why = (name, obj.name, face.index)
            assert len(face.vertices) == 3 and face.area > 1e-9, why
            triangle_count += 1
            mat = mesh.materials[face.material_index]
            surfaces.add(mat.name)
            cast = "HarbourUV" in mesh.uv_layers
            tex = mat.node_tree.nodes["Close-up" if cast else "Atlas"]
            path = Path(bpy.path.abspath(tex.image.filepath)).resolve()
            source = name+"_UV" if cast else mat.name
            assert path == (ROOT / "art/baked" / (source + ".png")).resolve(), why
            assert path.is_file() and tex.outputs[0].is_linked, why
            texels = [uv[i].uv for i in face.loop_indices]
            assert all(0 <= c <= 1 for point in texels for c in point), why
            a, b, c = (Vector([round(s * 255) for s in p]) for p in texels)
            assert (b - a).cross(c - a) != 0, why
    assert 0 < len(vertices) <= 640, name
    for joint in animated.get(name, ()):
        assert scene.objects[joint]["part"] == 1, (name, joint)
    if name == "launchDeck":
        assert all(scene.objects.get(tag) for tag in
                   ("Canopy", "Cabin plating", "Life ring", "Masthead light", "Inside lining"))
        assert len([o for o in scene.objects if o.name.startswith("Window post")]) == 5
        assert not any(o.name.startswith("Cabin glazing") for o in scene.objects)
        # A fan of rays from eye level crosses the windscreen, including
        # the join between forward and starboard frames.
        for dx in (-.46, 0, .23):
            for dz in (-.12,0,.14):
                hit = scene.ray_cast(bpy.context.evaluated_depsgraph_get(),
                                     Vector((.90,2.08,1.65)),Vector((dx,1,dz)),distance=6)
                assert not hit[0], (dx,dz,hit[4])
        # The open leaf clears both shoulders of the departing skipper.
        leaf = scene.objects["Sliding cabin door"]
        assert min(v.co.x for v in leaf.data.vertices) + 1.341 > .64
    if name == "wheelDeck":
        for obj in scene.objects:
            if obj.name.startswith(("Wheel rim","Boss","Instrument case","Helm pedestal")):
                assert all(.42 < v.co.x < 1.36 and 2.48 < v.co.y < 3.17 for v in obj.data.vertices)
            if obj.name.startswith("Bow sheer"):
                assert max(v.co.z for v in obj.data.vertices) < 1.02
        assert all(scene.objects.get(tag) for tag in ("Stern bench", "Bow sheer", "Launch shell"))
        assert len([o for o in scene.objects if o.name.startswith("Wet deck")]) == 9
    if name == "driverCab":
        assert scene.objects["Seat release"]["part"] == 2
        assert scene.objects["Speed pointer"]["part"] == 3
    if name == "cassetteDeck":
        assert scene.objects["Spool.001"]["part"] == 2
        assert scene.objects["Play"]["part"] == 3
    if name == "busSign":
        # The two signs must be readable from opposite directions.
        signs = [o for o in scene.objects if o.name.startswith("Repair sign")]
        assert len(signs) == 2
        assert {round(obj.data.polygons[0].normal.y) for obj in signs} == {-1, 1}
        for obj in signs:
            face = obj.data.polygons[0]
            uv = obj.data.uv_layers.active.data
            dx = obj.data.vertices[face.vertices[1]].co.x-obj.data.vertices[face.vertices[0]].co.x
            du = uv[face.loop_indices[1]].uv.x-uv[face.loop_indices[0]].uv.x
            assert -face.normal.y * dx * du > 0
    if name == "busStreet":
        assert len([o for o in scene.objects if o.name.startswith("Kerb")]) == 12
        assert not any(o.name.startswith("End block") for o in scene.objects)
    if name == "harbour":
        assert all(abs(v) <= 131068 for point in vertices for v in point[:3])
        assert len([obj for obj in scene.objects if obj.name.startswith("Wharf facade")]) >= 45
        assert len([obj for obj in scene.objects if obj.name.startswith("Sea wall")]) == 24
        # The same world-space point on the two ends of a bearing sector
        # must really be shared after packing the coordinates in 4 mm units.
        for group in ("Sea wall", "Mountain ridge", "Channel"):
            edges = {}
            for obj in scene.objects:
                if obj.name.startswith(group):
                    a,b,c,d=[tuple(round(v*250) for v in obj.matrix_world @ pt.co) for pt in obj.data.vertices]
                    for edge in ((a,d),(b,c)):
                        edges[edge]=edges.get(edge,0)+1
            assert edges and set(edges.values())=={2}, (name,group)
    if name == "casualty":
        for child in ("Sleeve","Cuff","Fingers"):
            assert scene.objects[child]["part"] == 2, child
    if name == "hold":
        # Ignore the moveable lid. A ray through each shoe position must
        # reach a successively lower step, never a continuous floor plane.
        def top_at(x, y):
            hits = []
            for obj in scene.objects:
                if obj["part"]:
                    continue
                inv = obj.matrix_world.inverted()
                hit, point, _, _ = obj.ray_cast(inv @ Vector((x, y, 2)), (0, 0, -1))
                if hit:
                    hits.append((obj.matrix_world @ point).z)
            return max(hits)

        assert abs(top_at(-.216, .244)) < .001
        for step in range(5):
            for lane in (.212, .421):
                level = top_at(.23 + .196 * step, lane)
                assert abs(level + .001 + .239 * step) < .002, (step, level)
        assert abs(top_at(1.26, .35) + 1.82) < .002

assert set("TAPEUNIT RIVETS STRIPE GRATE SWITCHBOARD GLAZE CROCKERY REEDGLASS FORMICA CURTAIN "
           "FIRSTAID BINDERS TOOLS LOUVRES DOCKETS PRODUCE TENEMENT".split()) <= surfaces
assert set("TREADPLATE PIERSTONE TEACHIPS RAINROAD IRONGATE WALKUP FERRYCAB AWNINGSTRIPE "
           "TAPEDECK DAMPFORM MEDBAG BEDCOVER FUSEBOARD TUNER COUNTERTOP WHEELDOOR".split()) <= surfaces
assert set("ESTATE RIBBON CURTAINWALL GALLERY GODOWN SEAWALL RIDGE HARBOURWATER".split())<=surfaces
print(f"Checked {len(SETS)} sets and props, {triangle_count} textured triangles, "
      f"{len(surfaces)} materials, pivots and open hatch.")
