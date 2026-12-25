"""blender -b --python-exit-code 1 -P tests/actor_uv_test.py"""
from pathlib import Path
import re
import bpy

root=Path(__file__).resolve().parents[1]
atlas=(root/'generated/head_uv.inc').read_text()
head=[tuple(map(int,uv)) for uv in re.findall(r'\{(\d+),(\d+),\d+,\d+\}',atlas)]
assert len(head)==240


def orient(a,b,c):
    return (b[0]-a[0])*(c[1]-a[1])-(c[0]-a[0])*(b[1]-a[1])


def overlap(a,b):
    # Separating axes of both triangles. A shared edge is allowed.
    for p,q in ((a,b),(b,a)):
        sign=1 if orient(*p)>0 else -1
        for j in range(3):
            if all(sign*orient(p[j],p[(j+1)%3],v)<=0 for v in q):
                return False
    return True


def check(name):
    bpy.ops.wm.open_mainfile(filepath=str(root/'art'/(name+'.blend')),load_ui=False)
    if name not in ('distant','courierLow','benchGuest'):
        m=bpy.data.objects['Jaw and cheekbones' if name=='courier' else 'Head'].data
        uv=m.uv_layers[0].data
        actual=[(round(uv[i].uv.x*255),round((1-uv[i].uv.y)*255))
                for f in m.polygons if m.materials[f.material_index].name=='HEAD'
                for i in f.loop_indices]
        assert actual==head, name
    if name in ('vendor','local'):
        shell=bpy.data.objects['Brushed bob'].data
        assert len(shell.polygons)==(126 if name=='vendor' else 50)
        # Exactly one open loop at the hem. No duplicate internal hair cards.
        counts={}
        for p in shell.polygons:
            for edge in p.edge_keys:
                counts[edge]=1+counts.get(edge,0)
        assert max(counts.values())==2
        assert sum(v==1 for v in counts.values())==(14 if name=='vendor' else 10)
    triangles=[]
    for ob in bpy.context.scene.objects:
        if ob.type!='MESH' or ob.hide_render: continue
        mesh=ob.data
        uv=mesh.uv_layers['HarbourUV'].data
        for mat in mesh.materials:
            tex=mat.node_tree.nodes['Close-up']
            assert tuple(tex.image.size)==(128,188)
            assert tex.image.filepath=='//baked/'+name+'_UV.png'
        for p in mesh.polygons:
            tri=[(round(uv[i].uv.x*128*16),round((1-uv[i].uv.y)*188*16)) for i in p.loop_indices]
            assert all(0<=x<=128*16 and 0<=y<=188*16 for x,y in tri)
            assert orient(*tri)!=0, (ob.name,p.index)
            (x,X),(y,Y)=[(min(axis),max(axis)) for axis in zip(*tri)]
            for a,A,b,B,t,tag in triangles:
                if x<A and X>a and y<B and Y>b:
                    assert not overlap(t,tri), (name,tag,ob.name,p.index)
            triangles.append((x,X,y,Y,tri,(ob.name,p.index)))
    print(name,len(triangles),'UV triangles, no overlaps or collapsed triangles')


for model in ('vendor','local','courier','clerk','docker','pedestrian','wai','fung','casualty','distant','courierLow','benchGuest'):
    check(model)
print('Portraits match the Blender bake on all nine heads.')
