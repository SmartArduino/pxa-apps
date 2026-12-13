"""Bake the Explorer Blender actions and atlas UVs for the PXA game renderer."""
import argparse
import math
from pathlib import Path
import sys

import bpy
import numpy as np

CLIPS = ('Idle', 'Run', 'Jump', 'Slide', 'Recover', 'BankLeft', 'BankRight', 'Land', 'Fall', 'RangerRun', 'DiverRun', 'StepLeft', 'StepRight', 'Plunge', 'Trip', 'TripDown', 'Caught')
STANCES = ('ScoutStand', 'RangerStand', 'DiverStand')
POSITION_SCALE = 1024


def export(output):
    scene = bpy.context.scene
    obj = scene.objects['Explorer']
    mesh = obj.data
    keys = mesh.shape_keys
    vertices = len(mesh.vertices)
    if not 0 < vertices < 65536:
        raise ValueError('Explorer needs 1–65535 vertices')
    uv_map = mesh.uv_layers.active.data
    two_sided = mesh.attributes['two_sided']
    faces = []
    for poly in mesh.polygons:
        loops = list(reversed(poly.loop_indices))
        if len(loops) not in (3, 4):
            raise ValueError(f'Face {poly.index} must be a triangle or quad')
        if len(loops) == 3:
            loops.append(loops[-1])
        ids = [mesh.loops[i].vertex_index for i in loops]
        uv = [(round(uv_map[i].uv.x * 2048), round((1-uv_map[i].uv.y) * 2048)) for i in loops]
        tiles = {x//512 + 4*(y//512) for x,y in uv}
        if len(tiles) != 1 or any(not 0 <= c < 2048 for pair in uv for c in pair):
            raise ValueError(f'Face {poly.index} crosses an atlas tile')
        tile = tiles.pop()
        faces.append('{'+array(ids)+','+array([c for pair in uv for c in pair])+f',{tile},{int(two_sided.data[poly.index].value)}'+'}')

    # One byte per vertex addresses a nearly uniform sphere of normal vectors.
    k = np.arange(128); h = 1-(2*k+1)/128; r = np.sqrt(1-h*h)
    angle = k*math.pi*(3-math.sqrt(5))
    directions = np.stack((r*np.cos(angle),h,r*np.sin(angle)),axis=1)
    clips, poses = [], []
    for name in (*CLIPS, *STANCES):
        action = bpy.data.actions[name]
        keys.animation_data.action = action
        if len(action.slots) != 1:
            raise ValueError(f'{name} must target the Explorer shape keys')
        keys.animation_data.action_slot = action.slots[0]
        start,end = map(round,action.frame_range)
        interval = int(action['interval'])
        loop = bool(action['loop'])
        if interval <= 0 or (end-start)%interval:
            raise ValueError(f'Invalid sample interval for {name}')
        first = len(poses)
        for frame in range(start, end+(0 if loop else 1), interval):
            scene.frame_set(frame)
            evaluated = obj.evaluated_get(bpy.context.evaluated_depsgraph_get()).data
            if len(evaluated.vertices) != vertices or len(evaluated.polygons)!=len(faces):
                raise ValueError(f'{name} changes mesh topology at frame {frame}')
            xyz = np.empty(vertices*3,np.float32)
            normals = np.empty_like(xyz)
            evaluated.vertices.foreach_get('co',xyz)
            evaluated.vertices.foreach_get('normal',normals)
            # Blender Z-up to the game's Y-up frame. Face winding was reversed above.
            xyz = np.rint(xyz.reshape(-1,3)[:,[0,2,1]]*POSITION_SCALE).astype(int)
            if xyz.min() < -4096 or xyz.max() > 4095:
                raise ValueError(f'{name} exceeds fixed-point position limits')
            index = (normals.reshape(-1,3)[:,[0,2,1]]@directions.T).argmax(axis=1)
            poses.append([array(v) for v in np.column_stack((xyz,index))])
        if name in CLIPS and len(poses)-first<2:
            raise ValueError(f'{name} needs at least two samples')
        clips.append(f'inline constexpr Clip {name}={array([first,len(poses)-first])};')
    source = Path(bpy.data.filepath).name
    lines=[f'// Generated from resources/runner/{source} by tools/export_runner.py.',
           '#pragma once','#include <cstdint>','namespace relic::explorer {',
           'struct Face { uint16_t ids[4], uv[8]; uint8_t tile, two_sided; };',
           'struct [[gnu::packed]] Point { int16_t x:13,y:13,z:13; uint8_t normal; };',
           'static_assert(sizeof(Point)==6);',
           'struct Clip { unsigned first,count; };',*clips,
           f'inline constexpr unsigned vertex_count={vertices}, units={POSITION_SCALE};',
           'inline constexpr int8_t normals[][3]={',','.join(array(row) for row in np.rint(directions*127).astype(int)),'};',
           'inline constexpr Face faces[]={',',\n'.join(faces),'};',
           'inline constexpr Point poses[][vertex_count]={']
    for points in poses:
        lines.append('{\n'+',\n'.join(','.join(points[i:i+10]) for i in range(0,len(points),10))+'},')
    lines.extend(['};','}',''])
    output.write_text('\n'.join(lines))
    print(f'{vertices} vertices, {len(faces)} faces, {len(poses)} sampled poses',flush=True)


def array(values):
    return '{'+','.join(str(int(x)) for x in values)+'}'


if __name__ == '__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output',type=Path)
    export(parser.parse_args(sys.argv[sys.argv.index('--')+1:]).output)
