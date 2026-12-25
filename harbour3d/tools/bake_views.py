"""Bake transparent directional sprites from an editable Blender model.

Run headless with the source .blend already open and arguments following --.
The tool never saves changes to the source scene.
"""
import argparse
from math import pi, cos, sin, radians
from pathlib import Path
import json
import sys

import bpy
from mathutils import Vector


def bake(output, views, size, elevation, samples, extra):
    scene = bpy.context.scene
    if not bpy.app.background:
        raise RuntimeError("Run in a separate Blender background process")
    for path in extra:
        with bpy.data.libraries.load(str(path), link=False) as (src, dst):
            dst.objects = list(src.objects)
        for obj in dst.objects:
            if obj and obj.type == "MESH":
                scene.collection.objects.link(obj)
    bpy.context.view_layer.update()
    meshes = [o for o in scene.objects if o.type == "MESH" and not o.hide_render]
    if not meshes:
        raise ValueError("No renderable meshes")
    points = [o.matrix_world @ Vector(corner) for o in meshes for corner in o.bound_box]
    low = Vector(min(p[i] for p in points) for i in range(3))
    high = Vector(max(p[i] for p in points) for i in range(3))
    center = (low + high) / 2
    # Keep a common world scale and pivot across directions to avoid popping
    # between sprite frames. Use projected extrema rather than a sphere.
    cameras = []
    extent = 0
    tilt = radians(elevation)
    for i in range(views):
        a = i * 2*pi / views
        direction = Vector((sin(a)*cos(tilt), -cos(a)*cos(tilt), sin(tilt)))
        rotation = (-direction).to_track_quat('-Z', 'Y')
        inv = rotation.inverted()
        for p in points:
            q = inv @ (p-center)
            extent = max(extent, abs(q.x), abs(q.y))
        cameras.append((direction,rotation))
    if extent <= 0:
        raise ValueError("Empty bounds")
    camera = bpy.data.cameras.new('Orthographic bake')
    camera.type = 'ORTHO'
    camera.ortho_scale = extent * 2.12
    camera.clip_start = .001
    camera.clip_end = max(20.,(high-low).length * 5)
    eye = bpy.data.objects.new('Bake camera', camera)
    scene.collection.objects.link(eye)
    scene.camera = eye
    for obj in scene.objects:
        if obj.type == "LIGHT":
            obj.hide_render = True
    sun = bpy.data.lights.new('Key', 'SUN')
    sun.energy, sun.angle = 2.3, radians(9)
    key = bpy.data.objects.new('Key',sun)
    scene.collection.objects.link(key)
    key.rotation_euler = (radians(32),radians(-28),radians(26))
    world = bpy.data.worlds.new('Ambient')
    world.color = (.88,.94,1)
    scene.view_settings.view_transform="AgX"
    scene.view_settings.exposure=.65
    scene.world = world
    scene.render.engine='CYCLES'
    scene.cycles.device='CPU'
    scene.cycles.samples=samples
    scene.cycles.use_denoising=False
    scene.cycles.max_bounces=2
    scene.render.film_transparent=True
    scene.render.resolution_percentage=100
    scene.render.resolution_x=scene.render.resolution_y=size
    scene.render.image_settings.file_format='PNG'
    scene.render.image_settings.color_mode='RGBA'
    output.mkdir(exist_ok=True,parents=True)
    data={"size":size,"width_m":camera.ortho_scale,"center_m":list(center),"views":[]}
    for i,(direction,rotation) in enumerate(cameras):
        eye.location=center+direction*camera.clip_end*.5
        eye.rotation_euler=rotation.to_euler()
        file=output/f"view-{i:02d}.png"
        scene.render.filepath=str(file)
        bpy.ops.render.render(write_still=True)
        pivot=rotation.inverted() @ (-center)
        data["views"].append({"image":file.name,"direction":list(direction),
                              "origin_uv":[.5+pivot.x/camera.ortho_scale,.5-pivot.y/camera.ortho_scale]})
    (output/'views.json').write_text(json.dumps(data,indent=2)+'\n')


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output",type=Path,required=True)
    parser.add_argument("--views",type=int,default=8)
    parser.add_argument("--size",type=int,default=256)
    parser.add_argument("--elevation",type=float,default=18)
    parser.add_argument("--samples",type=int,default=8)
    parser.add_argument("--also",type=Path,action="append",default=[])
    args=parser.parse_args(sys.argv[sys.argv.index("--")+1:])
    if not (1<=args.views<=128 and 8<=args.size<=4096 and args.samples>=1 and abs(args.elevation)<90):
        parser.error("Expected views 1..128, size 8..4096, samples > 0 and |elevation| < 90")
    bake(args.output.resolve(),args.views,args.size,args.elevation,args.samples,[x.resolve() for x in args.also])
