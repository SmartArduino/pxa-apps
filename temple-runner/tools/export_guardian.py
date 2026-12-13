"""Bake the guardian's Blender shape keys, material colours and atlas UVs."""
from pathlib import Path
import sys
import bpy
import numpy as np

def array(row):
    return '{'+','.join(str(int(x)) for x in row)+'}'

def export(path):
    obj=bpy.data.objects['Guardian']
    mesh=obj.data
    colors=np.array([[int(round(channel*255)) for channel in mat.diffuse_color[:3]] for mat in mesh.materials])
    uv=mesh.uv_layers.active.data
    keys=mesh.shape_keys.key_blocks
    with path.open('w') as f:
        f.write(f'// Generated from resources/guardian/{Path(bpy.data.filepath).name} by tools/export_guardian.py.\n#pragma once\n#include <cstdint>\nnamespace relic::guardian {{\n')
        names=[material.name for material in mesh.materials]
        f.write(f'inline constexpr unsigned mantle={names.index("mantle")},mask={names.index("mask")};\n')
        f.write('inline constexpr bool textured[]='+array([name in ('pelt','jade','mantle','mask') for name in names])+';\n')
        f.write('inline constexpr uint32_t colors[]={'+','.join(hex(int(r)*65536+int(g)*256+int(b)) for r,g,b in colors)+'};\n')
        f.write('struct Face {uint16_t ids[4]; uint8_t uv[8],material; bool two_sided;};\ninline constexpr Face faces[]={\n')
        from collections import Counter
        edges=Counter(e for p in mesh.polygons for e in p.edge_keys)
        for poly in mesh.polygons:
            loops=list(reversed(poly.loop_indices))
            if len(loops)==3:loops.append(loops[-1])
            if len(loops)!=4:raise ValueError('Only triangles and quads can be exported')
            m=poly.material_index
            ids=[mesh.loops[i].vertex_index for i in loops]
            tex=[c for i in loops for c in (round(uv[i].uv.x*63),round((1-uv[i].uv.y)*63))]
            if min(tex)<0 or max(tex)>63:raise ValueError('Guardian UV outside 64x64 atlas')
            f.write('{'+array(ids)+','+array(tex)+','+str(m)+','+str(any(edges[e]==1 for e in poly.edge_keys)).lower()+'},\n')
        f.write('};\nstruct Point {int16_t x,y,z;};\n')
        for name,n in [('Gallop',8),('Pounce',6)]:
            f.write(f'inline constexpr Point {name}[][{len(mesh.vertices)}]={{\n')
            for i in range(n):
                xyz=np.array([v.co[:] for v in keys[f'{name} {i:02}'].data])[:,[0,2,1]]
                f.write('{'+','.join(array(v) for v in np.rint(xyz*1024))+'},\n')
            f.write('};\n')
        f.write('}\n')
    print(f'{len(mesh.vertices)} vertices, {len(mesh.polygons)} faces')
export(Path(sys.argv[-1]))
