"""Metric car body UVs. Project the assembled vehicle, with both doors shut."""
from pathlib import Path
import bpy
import re

sizes = {name.lower(): (-int(back)/1000, int(front)/1000)
         for name, front, back in re.findall(r'ROAD_BODY\((\w+),\s*(\d+),\s*(\d+)\)',
         (Path(__file__).resolve().parents[1]/"vehicle_size.inc").read_text())}


def outer_station(name, y):
    # Resize overhangs beyond the wheel arches only. This preserves hinges,
    # wheel centres, the passenger entry point and the common steering rig.
    tail, nose = sizes[name]
    if y < -1.630:
        return -1.630 + (y+1.630)*(-tail-1.630)/.375
    if y > 1.630:
        return 1.630 + (y-1.630)*(nose-1.630)/.445
    return y

styles = ("coupe","taxi","van","pickup","hatch","wagon","shuttle","lorry")

def finish(objects, name, paints, belt, distant=False):
    mat=bpy.data.materials.new("COACH"+str(styles.index(name)))
    mat.use_nodes=True
    tree=mat.node_tree
    tex=tree.nodes.new("ShaderNodeTexImage")
    tex.location=(-370,260)
    file=Path(__file__).resolve().parents[1]/'art/baked'/(mat.name+'.png')
    tex.image=bpy.data.images.load(str(file),check_existing=True)
    tex.image.filepath="//baked/"+file.name
    tex.interpolation="Closest"
    shader=tree.nodes["Principled BSDF"]
    tree.links.new(tex.outputs['Color'],shader.inputs['Base Color'])
    shader.inputs['Roughness'].default_value=.39
    shader.inputs['Metallic'].default_value=.27
    bpy.context.view_layer.update()
    for obj in objects:
        mesh=obj.data
        if 'wheel' in obj.name.lower(): continue
        to_local=obj.matrix_world.inverted()
        points=[obj.matrix_world @ v.co for v in mesh.vertices]
        for vert,p in zip(mesh.vertices,points):
            # Tuck the lower valance in. All copies of a door seam use the
            # same model-space function, independent of their hinge origin.
            original=p.copy()
            if name!='coupe':
                original.y=outer_station(name,p.y)
                if p.y>2.074 and not distant:
                    # Same bumper and bonnet stations on both sides of the
                    # LOD change. The bumper lip defines the collision limit.
                    if p.z<.29:
                        original.y-=.065
                        original.z=.263
                        original.x*=.961
                    elif p.z<.33:
                        original.y-=.017
                        original.x*=.984
                    elif p.z>.43:
                        original.y-=.026 if p.z<.60 else .041
                        original.x*=.983
                vert.co=to_local @ original
            if not distant and name!='coupe' and abs(p.x)>.70 and p.z<.77:
                t=max(0,min(1,(.77-p.z)/.59))
                original.x*=1-.034*t*t
                vert.co=to_local @ original
        mesh.update()
        equipment=obj.name.startswith("04 Fleet")
        uv=mesh.uv_layers.active.data
        mesh.materials.append(mat)
        for poly in mesh.polygons:
            if mesh.materials[poly.material_index].name == 'STENCIL':
                poly.material_index=len(mesh.materials)-1
                continue
            if mesh.materials[poly.material_index].name == 'POST':
                # Sample clean enamel in the plan island, away from handles
                # and side mouldings, on painted pillars and roof gutters.
                poly.material_index=len(mesh.materials)-1
                for i in poly.loop_indices:
                    u,v=uv[i].uv
                    uv[i].uv=((.723+.11*u) if name=="taxi" else (.31+.25*u),.155+.077*v)
                continue
            if equipment or mesh.materials[poly.material_index].name not in paints: continue
            ps=[points[i] for i in poly.vertices]
            axis=max(range(3),key=lambda i:abs(poly.normal[i]))
            if axis==1 or (axis==0 and min(abs(p.x) for p in ps)<.67): continue
            if distant and min(p.z for p in ps)>belt+.8: continue  # cargo box and taxi lamp
            coords=[]
            for x,y,z in ps:
                u=(2.5+67*max(0,min(1,(y+2.005)/4.08)))/72
                if axis==2:
                    v=(47.5+22*(.5+x/1.76))/72
                else:
                    v=((2.5 if x>0 else 25.5)+18*max(0,min(1,(belt-z)/(belt-.155))))/72
                coords.append((u,1-v))
            q=[(round(u*255),round(v*255)) for u,v in coords]
            if len(set(q))!=len(q) or not sum(a*d-c*b for (a,b),(c,d) in zip(q,q[1:]+q[:1])): continue
            poly.material_index=len(mesh.materials)-1
            for loop,xy in zip(poly.loop_indices,coords): uv[loop].uv=xy
            poly.use_smooth=True
        mesh.update()
