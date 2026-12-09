"""Bake the guardian's Blender shape keys, material colours and coat atlas."""
from pathlib import Path
import re
import sys
import bpy
import numpy as np

root=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/'tools'))
from pack_texture import pack,write_array

def array(row):
    return '{'+','.join(str(int(x)) for x in row)+'}'

def export(path):
    obj=bpy.data.objects['Guardian']
    mesh=obj.data
    colors=np.array([[int(round(channel*255)) for channel in mat.diffuse_color[:3]] for mat in mesh.materials])
    palette_text=(root/'material_data.hpp').read_text().split('palette[256]={',1)[1].split('}',1)[0]
    palette=np.array([int(s) for s in palette_text.split(',') if s.strip()])
    rgb=np.column_stack((((palette>>11)&31)*255/31,((palette>>5)&63)*255/63,(palette&31)*255/31))
    atlas=np.zeros((64,64),np.uint8)
    for i,mat in enumerate(mesh.materials):
        x,y=i%3*21,i//3*21
        for v in range(21):
            for u in range(21):
                grain=np.sin(u*.82+v*.36)*.045+np.sin(u*.21-v*.92)*.04
                fur=np.sin(u*.68+1.9*np.sin(v*.45))+.65*np.cos(v*.89+u*.14)
                shade=1+grain-(.31 if mat.name=='pelt' and .45<fur<1.12 else 0)
                dist=((rgb-colors[i]*shade)**2).sum(axis=1)
                dist[208:224]=1.e9
                atlas[y+v,x+u]=dist.argmin()
    uv=mesh.uv_layers.active.data
    keys=mesh.shape_keys.key_blocks
    with path.open('w') as f:
        f.write('// Generated from resources/guardian/guardian.blend by tools/export_guardian.py.\n#pragma once\n#include <cstdint>\nnamespace relic::guardian {\n')
        write_array(f,'atlas',pack(atlas.ravel()))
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
            tex=[c for i in loops for c in (round(m%3*21+1+uv[i].uv.x*18),round(m//3*21+1+(1-uv[i].uv.y)*18))]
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
