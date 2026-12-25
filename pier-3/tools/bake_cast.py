"""Run with blender -b --python-exit-code 1 -P tools/bake_cast.py before export_models.py."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

import bpy

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root/'tools'))
sys.path.insert(0, str(root.parent/'harbour3d/tools'))
import actor_uv
import cloth_relief
from harbour.uv_metrics import audit, mesh_triangles
from harbour.texture_data import heatmap

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--textures-only", action="store_true", help="Use existing HarbourUV, leave blends untouched")
parser.add_argument("--inspect", choices=actor_uv.actors, help="Read-only single character projection and audit")
parser.add_argument("--output", type=Path, help="Keep diagnostic maps, audits and high meshes here")
parser.add_argument("--high-dir", type=Path, help="Use matching sculpted high files in this directory")
args = parser.parse_args(sys.argv[sys.argv.index("--")+1:] if "--" in sys.argv else [])
if args.inspect and not args.output:
    parser.error("--inspect needs --output")
bpy.context.preferences.filepaths.save_version = 0
with TemporaryDirectory() as work:
    exe = Path(work)/'bake_tiles'
    if not args.inspect:
        subprocess.run([os.environ.get('CXX','g++'),'-std=c++17','-O2','tools/bake_tiles.cpp',
                        '-lpng','-o',exe],cwd=root,check=True)
    result = []
    for name in ([args.inspect] if args.inspect else actor_uv.actors):
        bpy.ops.wm.open_mainfile(filepath=str(root/'art'/(name+'.blend')),load_ui=False)
        objects = sorted((o for o in bpy.context.scene.objects if o.type=='MESH' and not o.hide_render),
                         key=lambda x:x.name)
        if not (args.textures_only or args.inspect):
            actor_uv.assign(objects,name)
        dest = (args.output or Path(work)).resolve()/name
        dest.mkdir(parents=True, exist_ok=True)
        w, h = actor_uv.width, actor_uv.height
        tris = list(mesh_triangles(objects, actor_uv.layer, w, h, grid=16))
        report = audit(tris, w, h, limit=4, unique=True)
        if args.output:
            (dest/'uv.json').write_text(json.dumps(report,indent=2))
            heatmap(dest/'stretch.png', report, tris)
        if any(report["counts"][k] for k in ("collapsed","outside","overlap")):
            raise ValueError((name, report["counts"]))
        stats = cloth_relief.bake(objects, name, dest, args.high_dir,
                                  save_high=bool(args.output and not args.high_dir))
        if args.output:
            (dest/'bake.json').write_text(json.dumps(stats,indent=2))
        print(name, "UV warnings", report["counts"]["stretch"], "cloth projection",
              stats["hits"], "/", stats["samples"], flush=True)
        if any(g["samples"] and g["hits"] < .97*g["samples"] for g in stats["groups"]):
            raise ValueError(f"{name}: excessive projection misses, inspect coverage.png")
        if args.inspect:
            continue
        with (Path(work)/'triangles').open('w+') as stream:
            actor_uv.bake_input(objects,name,stream)
            stream.seek(0)
            result.append(subprocess.check_output([exe,'--actor',name,dest/'detail.png'],
                                                  cwd=root,stdin=stream))
        if not args.textures_only:
            actor_uv.preview(objects,name,root)
            bpy.ops.wm.save_as_mainfile(filepath=bpy.data.filepath)
    if not args.inspect:
        (root/'generated/actor_tiles.inc').write_bytes(b''.join(result))
