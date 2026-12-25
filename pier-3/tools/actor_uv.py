"""Blender authoring for the close-up cast. Retain the original wardrobe layer."""
import bpy
from math import sin, cos, sqrt
from mathutils import Vector
from mathutils.bvhtree import BVHTree
from harbour.unwrap import patches, pack

layer = "HarbourUV"
# Top-right and lower strips extend three non-repeating 128px material pages.
# Keep a separate, full-size chart for editing and the atlas scale for export.
actors = ("courier","vendor","clerk","wai","distant","docker","pedestrian","casualty",
          "fung","local","courierLow","benchGuest")
def placement(name):
    if name=="benchGuest": return "TYRE",0,211,64,36
    k=actors.index(name)
    if k<2:
        return "TYRE",64,124*k,128,124
    page=("FLEET","PAINT","DETAIL")[(k-2)//3]
    return (page,*((128,0,96,128),(0,128,112,88),(112,128,112,88))[(k-2)%3])

def profile(name):
    return {"vendor":0,"local":0,"docker":1,"casualty":1,"clerk":2,"fung":2,"wai":1}.get(name,3)

# Extra controls are generated per welded point, including strap anchors.
def influence(obj, point):
    x,y,z,joint=point
    name=obj.name.partition('.')[0]
    if name in ("Gusseted dispatch satchel","Continuous shoulder sling"):
        return 12,max(0,min(255,round((1410-z)*255/305)))
    if name in ("Apron skirt","Tie end","Skirt"):
        return 13,max(0,min(255,round(((1120 if name=="Tie end" else 995)-z)*255/300)))
    if name=="Brushed bob":
        return 14,max(0,min(255,round((1585-z)*255/180)))
    if joint in (7,8,10,11) and ("sleeve" in name or name in ("Upper arm","Forearm")):
        return (joint+3 if joint<10 else joint-3),max(0,round(105*(1-abs(z-1155)/103)))
    if joint in (1,2,3,4) and name.lower().endswith(("thigh","shin","calf")):
        return (joint+2 if joint<=2 else joint-2),max(0,round(80*(1-abs(z-480)/90)))
    return 0,0

width,height = 128,188

def region(obj, face):
    material = obj.data.materials[face.material_index].name
    if material == 'HEAD': return 'face'
    if material=='SKIN' and obj.name in ('Head','Jaw and cheekbones') and len(obj.data.vertices)==72:
        # On a sculpted head the first two rings wrap behind both ears.
        if 12 <= max(face.vertices) < 36: return 'face'

    if obj.name in ('Swept crop','Brushed bob') and obj.get('separate_hair',False): return 'hair'
    return 'body'

def portrait_u(q):
    # Leave the eyes, nose and lips at their original density. Reserve a
    # narrow continuation at each temple. Matches unwrapPortraits().
    return q + round(16*max(0,85-q)/85) - round(16*max(0,q-170)/85)

def assign(objects,name):
    charts = []
    for obj in objects:
        if obj.name in ("Swept crop","Brushed bob"): obj["separate_hair"]=name in actors[:2]
        m = obj.data
        if layer in m.uv_layers:
            m.uv_layers.remove(m.uv_layers[layer])
        uv = m.uv_layers.new(name=layer, do_init=False)
        m.uv_layers.active_index = 0
        src = m.uv_layers[0].data
        front = {}
        for p in m.polygons:
            if m.materials[p.material_index].name=='HEAD':
                for j in p.loop_indices:
                    u,v=src[j].uv
                    front[m.loops[j].vertex_index]=(portrait_u(round(u*255)),round((1-v)*255))
        body = []
        for p in m.polygons:
            part = region(obj,p)
            if part=='body':
                body.append(p.index)
                continue
            for j in p.loop_indices:
                u,v = src[j].uv
                if part=='face':
                    ix = m.loops[j].vertex_index
                    if m.materials[p.material_index].name=='HEAD':
                        a,b=portrait_u(round(u*255)),round((1-v)*255)
                    else:
                        # A single continuous island from cheek to nape.
                        # Only the rear centreline is split. The two shared
                        # temple edges use the same quantized corner values.
                        row,col=divmod(ix,12)
                        right=any(k%12 in (8,9) for k in p.vertices)
                        a,b=front[row*12+(8 if right else 0)]
                        fraction = ((col-8) if right else ((12-col)%12))*.5
                        a=round(a+((255 if right else 0)-a)*fraction)
                    x,y=1+a*62/255,1+b*62/255
                else:
                    # The crop top used to occupy the same texels as the back.
                    # Reserve its own strip above the cylindrical sides.
                    if obj.name=='Swept crop':
                        if len(m.vertices)-1 in p.vertices:
                            u,v = .05+.9*u,.74+.25*v
                        else:
                            v = .71*v
                    x,y = 64.5+63*u,63.5-63*v
                uv.data[j].uv = (x/width,1-y/height)
        charts.extend(patches(obj,body))
    for obj, faces, xy in pack(charts,width,height-64):
        uv = obj.data.uv_layers[layer].data
        for j,(x,y) in xy.items():
            uv[j].uv=(x/width,1-(64+y)/height)
    print('Packed',len(charts),'body islands')

def bake_input(objects, name, out):
    from cloth_relief import garment
    # Only occlude between parts which move together. Sleeves must not
    # leave a permanent silhouette on the jacket when the arm lifts.
    trees = {}
    print(profile(name), *placement(name)[3:], file=out)
    for obj in objects:
        points, faces = trees.setdefault(obj['part'],([],[]))
        start = len(points)
        points.extend(obj.matrix_world @ v.co for v in obj.data.vertices)
        faces.extend([start+i for i in p.vertices] for p in obj.data.polygons)
    trees = {k:BVHTree.FromPolygons(*data,all_triangles=True) for k,data in trees.items()}
    rays=[]
    for i in range(72):
        z=(2*i+1)/72-1
        r=sqrt(1-z*z)
        rays.append(Vector((r*cos(i*2.39996323),r*sin(i*2.39996323),z)))
    def visibility(pos,n,tree):
        shade=weight=0
        for ray in rays:
            s=n.dot(ray)
            if s<.025: continue
            weight+=s
            d=tree.ray_cast(pos+n*.002,ray,.105)[3]
            if d is not None: shade+=s*(1-d/.105)
        return 1-.43*shade/weight
    for obj in objects:
        m = obj.data
        uv = m.uv_layers[layer].data
        src = m.uv_layers[0].data
        matrix = obj.matrix_world.to_3x3().inverted().transposed()
        points = [obj.matrix_world @ v.co for v in m.vertices]
        normals = [(matrix @ v.normal).normalized() for v in m.vertices]
        ao = [visibility(p,n,trees[obj['part']]) for p,n in zip(points,normals)]
        fabric = int(garment(obj))
        for p in m.polygons:
            if region(obj,p)=='face': continue
            mat = m.materials[p.material_index].name
            feature = 1 if obj.name.startswith('Pearl stud') else 2 if obj.name.endswith(' ear') else 3 if obj.name=='Neck' else 0
            print(mat, feature, obj['part'], fabric, file=out)
            for j in p.loop_indices:
                i=m.loops[j].vertex_index
                u,v=src[j].uv
                x,y=uv[j].uv
                print(x*width,(1-y)*height,u,1-v,*points[i],*normals[i],ao[i],file=out)

def preview(objects, name, root):
    # Keep original UVMap and the wardrobe shader. A second explicit UV
    # node displays the same assembled sheet as the game in material view.
    image=bpy.data.images.load(str(root/'art/baked'/(name+'_UV.png')),check_existing=True)
    image.filepath='//baked/'+name+'_UV.png'
    for mat in {mat for o in objects for mat in o.data.materials}:
        mat.use_nodes=True
        tree=mat.node_tree
        uv=tree.nodes.get(layer) or tree.nodes.new('ShaderNodeUVMap')
        uv.name=uv.uv_map=layer
        uv.location=(-840,-130)
        atlas=tree.nodes.get('Close-up') or tree.nodes.new('ShaderNodeTexImage')
        atlas.name='Close-up'
        atlas.location=(-500,-130)
        atlas.image=image
        atlas.interpolation='Closest'
        tree.links.new(uv.outputs[0],atlas.inputs['Vector'])
        tree.links.new(atlas.outputs['Color'],tree.nodes['Principled BSDF'].inputs['Base Color'])
