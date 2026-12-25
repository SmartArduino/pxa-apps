"""Harbour3D offline mesh tools. Open the low-poly .blend in Blender background mode."""
import argparse
import json
from pathlib import Path
import sys

import bpy

sys.path.insert(0, str(Path(__file__).resolve().parent))
from harbour.baking import Bake, Surface
from harbour.lod import write_level
from harbour.texture_data import heatmap
from harbour.uv_metrics import audit, mesh_triangles


def arguments(argv):
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    uv = commands.add_parser("audit", help="UV stretch, density and chart diagnostics")
    uv.add_argument("--grid", type=int, default=0, help="subtexels per pixel, e.g. 16 for Q4")
    uv.add_argument("--unique", action="store_true", help="check intersections on an exclusive atlas")
    uv.add_argument("--mark", action="store_true", help="save a review copy with problem faces selected")
    proj = commands.add_parser("bake", help="transfer high-poly surface to one low object")
    proj.add_argument("--high", required=True, action="append", help="source mesh name, repeat for a group")
    proj.add_argument("--high-file", type=Path, help="optional external source .blend")
    proj.add_argument("--cage", type=float, default=.025, help="ray length each way in metres")
    proj.add_argument("--curvature-scale", type=float, default=.012)
    proj.add_argument("--samples", type=int, choices=(1,2,4), default=2, help="samples per axis")
    proj.add_argument("--rays", type=int, default=8, help="AO samples per subpixel")
    proj.add_argument("--radius", type=float, default=.045, help="AO radius in metres")
    proj.add_argument("--gutter", type=int, default=2)
    proj.add_argument("--max-miss", type=float, default=.02)
    proj.add_argument("--smooth-cage", action="store_true")
    lod = commands.add_parser("lod", help="generate rigid-mesh LOD Blender files")
    lod.add_argument("--ratios", type=float, nargs="+", default=[.6,.3])
    lod.add_argument("--crease", type=float, default=48., help="protect folds this sharp (degrees)")
    lod.add_argument("--max-error", type=float, default=0., help="root quadric error bound, 0 disables")
    for p in (uv, proj, lod):
        p.add_argument("--output", required=True, type=Path)
        p.add_argument("--object", action="append", required=p is proj,
                       help="mesh name, omit for all visible meshes in audit/lod")
        p.add_argument("--layer", help="UV layer for inspection, baking or an optional LOD stretch limit")
        p.add_argument("--width", type=int, default=256)
        p.add_argument("--height", type=int, default=256)
        p.add_argument("--limit", type=float, default=4., help="maximum UV anisotropy")
    for p in (uv, proj):
        p.add_argument("--strict", action="store_true", help="fail on stretch warnings as well")
    return parser.parse_args(argv)


def write_json(path, data):
    path.write_text(json.dumps(data, indent=2, allow_nan=False, ensure_ascii=False)+"\n", encoding="utf-8")


def mark_review(path, objects, report):
    """Select problem faces in an independent .blend, including subpixel triangles."""
    if bpy.data.filepath and path.resolve() == Path(bpy.data.filepath).resolve():
        raise ValueError("review output would replace the source")
    issues = ("stretch", "collapsed", "outside", "overlap")
    selected = {}
    for row in report["faces"]:
        key = (row["object"], row["face"])
        peak, flags = selected.get(key, (0., 0))
        flags |= sum(1 << i for i,issue in enumerate(issues) if issue in row["issues"])
        selected[key] = max(peak, row["stretch"] or 0.), flags
    bpy.ops.object.select_all(action="DESELECT")
    first = None
    for obj in objects:
        if obj.data.users > 1:
            obj.data = obj.data.copy()
        m = obj.data
        for key, kind in (("h3d_stretch","FLOAT"),("h3d_flags","INT")):
            if key in m.attributes:
                m.attributes.remove(m.attributes[key])
            m.attributes.new(key, kind, "FACE")
        for v in m.vertices:
            v.select = False
        for e in m.edges:
            e.select = False
        for face in m.polygons:
            peak, flags = selected.get((obj.name,face.index),(0.,0))
            m.attributes["h3d_stretch"].data[face.index].value = peak
            m.attributes["h3d_flags"].data[face.index].value = flags
            face.select = bool(flags)
            if flags:
                obj.select_set(True)
                first = first or obj
    bpy.context.view_layer.objects.active = first or objects[0]
    bpy.context.tool_settings.mesh_select_mode = (False,False,True)
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_as_mainfile(filepath=str(path), copy=True, compress=True)


def source_meshes(names, path=None):
    if path:
        with bpy.data.libraries.load(str(path.resolve()), link=False) as (src, dst):
            missing = set(names)-set(src.objects)
            if missing:
                raise ValueError(f"missing source meshes: {sorted(missing)}")
            dst.objects = list(names)  # Blender replaces names with objects on exit.
        objects = list(dst.objects)
        for obj in objects:
            bpy.context.scene.collection.objects.link(obj)
        bpy.context.view_layer.update()
    else:
        objects = [bpy.context.scene.objects[n] for n in names]
    if not objects or any(o.type != "MESH" for o in objects):
        raise ValueError("expected at least one mesh")
    return objects


def run(args):
    if not bpy.app.background:
        raise RuntimeError("use a Blender background process")
    bpy.context.view_layer.update()
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=True)
    names = args.object or sorted(o.name for o in bpy.context.scene.objects
                                  if o.type == "MESH" and not o.hide_render)
    objects = source_meshes(names)
    if args.command == "lod":
        if not 1 > args.ratios[0] or not args.ratios[-1] > 0 or any(
                a <= b for a,b in zip(args.ratios,args.ratios[1:])):
            raise ValueError("use descending ratios between zero and one")
        levels = []
        for i, ratio in enumerate(args.ratios, 1):
            path = out/f"lod{i}.blend"
            policy = (args.layer, args.width, args.height, args.limit) if args.layer else None
            result = write_level(objects, path, ratio, args.crease, args.max_error, policy)
            result["file"] = path.name
            print(path.name, result["input"], "->", result["output"], "triangles")
            levels.append(result)
        write_json(out/"lod.json", levels)
        return
    baking = args.command == "bake"
    if getattr(args, "grid", 0) < 0 or not (0 < args.width*args.height <= 4096**2):
        raise ValueError("invalid UV grid or map dimensions")
    tris = list(mesh_triangles(objects, args.layer, args.width, args.height, getattr(args,"grid",0)))
    report = audit(tris, args.width, args.height, args.limit, baking or args.unique)
    write_json(out/"uv.json", report)
    heatmap(out/"stretch.png", report, tris)
    if args.command == "audit" and args.mark:
        mark_review(out/"review.blend", objects, report)
    counts = report["counts"]
    print("UV:", report["triangles"], counts)
    if counts["collapsed"] or counts["outside"] or counts["overlap"] or (args.strict and counts["stretch"]):
        raise ValueError(f"UV check failed, see {out/'uv.json'}")
    if not baking:
        return
    if len(objects) != 1 or not 0 <= args.max_miss < 1 or not 0 <= args.gutter <= 32:
        raise ValueError("bake needs one low object, max-miss in [0,1) and gutter 0..32")
    low = objects[0]
    if low.modifiers or low.data.shape_keys:
        raise ValueError("apply modifiers and freeze the target mesh before projection")
    high = source_meshes(args.high, args.high_file)
    if low in high:
        raise ValueError("select a separate high-poly source")
    maps = Bake(args.width, args.height, cage=args.cage, curvature_scale=args.curvature_scale,
                ss=args.samples, rays=args.rays, radius=args.radius)
    maps.transfer(low, Surface.evaluated(high), args.layer, smooth_cage=args.smooth_cage)
    maps.save(out, args.gutter)
    stats = maps.stats()
    stats["sources"] = args.high
    write_json(out/"bake.json", stats)
    print("Projected", stats["hits"], "/", stats["samples"])
    if stats["miss_fraction"] > args.max_miss:
        raise ValueError(f"projection misses exceed limit, inspect {out/'coverage.png'}")


if __name__ == "__main__":
    run(arguments(sys.argv[sys.argv.index("--")+1:] if "--" in sys.argv else ["--help"]))
