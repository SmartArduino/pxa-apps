"""Export edited .blend files without regenerating the source mesh.
Run with -- --bind once after generating the source to connect the atlas nodes.
"""
from pathlib import Path
from functools import cache
import json
import struct
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "harbour3d" / "tools"))
from harbour.mesh_checks import check_face
from harbour.uv_metrics import metric
from harbour.normals import SmoothFans
sys.path.insert(0, str(Path(__file__).resolve().parent))
from atlas import cells, atlas_uv
import actor_uv
import bpy
from math import sin, cos, sqrt
from mathutils import Vector

# The spare byte in Point selects one direction on a Fibonacci sphere.
# Zero denotes hard edges and distant models with flat lighting.
def direction(i):
    z=1-(2*i+1)/249
    r=sqrt(1-z*z)
    return Vector((r*cos(i*2.39996323),r*sin(i*2.39996323),z))

directions=[direction(i) for i in range(249)]
directions.extend(Vector(v) for v in ((1,0,0),(-1,0,0),(0,1,0),(0,-1,0),(0,0,1),(0,0,-1)))
actors={"courier","courierLow","clerk","docker","vendor","local","pedestrian","fung","wai","casualty"}
smooth={"HEAD","SKIN","HAIR","CLOTH","JACKET","DENIM","FLEET","WORKCOAT","APRON","KHAKI",
        "SHIRT","FLORAL","SAILOR","BLUE","HARBOURCOAT","RACER","ZIP","HELMET"}
cars={"coupe","coupeLow","parkedCoupe","taxi","van","pickup","hatch","wagon","shuttle","lorry"}
props={"tea","umbrella","wetUmbrella","fishTub","foodCarrier","fender","reelTape","bags",
       "wardStool","stool","stretcher","dolly","wheelDeck","launchDeck","soupBowl","weddingRing"}

def smoothing(name, slot):
    if name in actors and slot in smooth:
        if slot in ("HEAD","SKIN"): return "skin", 78
        if slot in ("JACKET","ZIP"): return "coat", 66
        return slot, 68
    if name in cars:
        if slot in ("GLASS","WIPERS"): return "glazing", 48
        if slot in ("PAINT","FLEET","MOTOR") or slot.startswith("COACH"): return "bodywork", 51
        if slot=="TYRE": return slot, 55
    if name in props and slot in ("CAB","IRON","RACER","DENIM","WOOD","KITBAG","PAINT","HULL"):
        return slot, 57
    return None



root=Path(__file__).resolve().parents[1]
uv_report = next((Path(arg.split("=",1)[1]) for arg in sys.argv if arg.startswith("--uv-report=")), None)

@cache
def image_extent(slot):
    with (root/"art/baked"/(slot+".png")).open("rb") as image:
        image.seek(16)
        return struct.unpack(">II",image.read(8))

wheels={"Front left wheel":1,"Front right wheel":2,"Rear left wheel":3,"Rear right wheel":4}
slots={"car_paint":"PAINT","car_roof":"PAINT","car_glass":"GLASS","car_rear":"REAR",
       "car_front":"NOSE","car_rim":"RIM","car_trim":"TRIM","car_tire":"TYRE","car_chrome":"CAB"}
def bind(name):

    for mat in bpy.data.materials:
        mid=slots.get(mat.name,mat.name)
        file=root/"art/baked"/(mid+".png")
        if not file.is_file(): continue
        img=bpy.data.images.load(str(file),check_existing=True)
        img.filepath="//baked/"+file.name
        u,v,w,h=0.,0.,1.,1.
        if mid in ("HEAD","SKIN"):
            index={"vendor":0,"local":0,"docker":1,"casualty":1,"clerk":2,"fung":2,"wai":1}.get(name,3)
            size=64 if mid=="HEAD" else 32
            w=h=(size-2)/(2*size)
            u=(index%2*size+1)/(2*size)
            v=((1-index//2)*size+1)/(2*size)
        elif mid=="HAIR":
            u=v=.5/64
            w=h=63/64
        guard=0 if mid in ("HEAD","SKIN","HAIR") else .001
        u+=guard;v+=guard;w-=2*guard;h-=2*guard
        mat.use_nodes=True
        tree=mat.node_tree
        if tree.nodes.get("Atlas"):
            old=tree.nodes.get("Atlas")
            old.image=img
            tree.nodes.get("Vector Math").inputs[1].default_value=(w,h,1)
            tree.nodes.get("Vector Math").inputs[2].default_value=(u,v,0)
            continue
        tex=tree.nodes.new("ShaderNodeTexImage")
        tex.name="Atlas"
        tex.image=img
        tex.location=(-400,300)
        coords=tree.nodes.new("ShaderNodeTexCoord")
        coords.location=(-1000,300)
        region=tree.nodes.new("ShaderNodeVectorMath")
        region.location=(-730,300)
        region.operation="MULTIPLY_ADD"
        region.inputs[1].default_value=(w,h,1)
        region.inputs[2].default_value=(u,v,0)
        tree.links.new(coords.outputs["UV"],region.inputs[0])
        tree.links.new(region.outputs[0],tex.inputs["Vector"])
        tree.links.new(tex.outputs["Color"],tree.nodes["Principled BSDF"].inputs["Base Color"])
    for screen in bpy.data.screens:
        for area in screen.areas:
            if area.type=="VIEW_3D": area.spaces.active.shading.color_type="TEXTURE"
    bpy.context.preferences.filepaths.save_version=0
    bpy.ops.wm.save_as_mainfile(filepath=bpy.data.filepath)

def fmt(values):
    return "{"+",".join(map(str,values))+"}"

def street_fixture(name, obj):
    """Use furniture from the authoring rooms. The streamed district owns the architecture."""
    tag = obj.name.partition('.')[0]
    if name in {'teaRoom','dispatch','tenement','sickBay','radioShop','coldRoom'}:
        return tag not in {'Wall bay','Flooring','Return wall','Plaster ceiling','Skirting',
                           'Fluorescent housing','Tube','Suspension','Boss','Fan blade',
                           'Bench','Upholstered back','Table leg','Dining table','Privacy screen','Curtain rod'}
    if name == 'hawker':
        return tag in {'Cabinet carcass','Zinc counter','Display','Price card'}
    if name == 'backLane':
        return tag in {'Cabinet carcass','Sliding door','Door jamb','Latch','Bills','Door light'}
    if name == 'roofline':
        return tag in {'Shirts','Laundry pole'}
    if name == 'hold':
        if tag in {'Non-slip plating','Deck overhead','Return bulkhead','Drainpipe','Vent'}:
            return False
        if tag in {'Plating','Rib','Lower rub rail'}:
            return abs(sum(v.co.x for v in obj.data.vertices)/len(obj.data.vertices)) < 2.36
    return True


def export(name,out):
    bpy.ops.wm.open_mainfile(filepath=str(root/"art"/(name+".blend")),load_ui=False)
    if "--bind" in sys.argv or "--bind="+name in sys.argv: bind(name)
    vertices={}
    fans=SmoothFans()
    # A door needs separate animated vertices, but closing it must restore
    # the same highlight as an uninterrupted side panel. Weld only the
    # lighting topology in the bind pose. SmoothFans still splits creases.
    paint_points={}
    light_index={}
    polys=[]
    close_uv=[]
    warnings=[]
    bindings={}
    tris=0
    # Keep detachable accessories in a suffix. The same clerk can set his
    # case down before taking a ledger, without duplicating the character.
    def accessory(obj):
        base=obj.name.partition('.')[0]
        # Keep the deck, seats, solid cabin and silhouette in the shared
        # prefix. The chase camera cannot resolve the wheel or interior.
        if name=='wheelDeck':
            return base in {'Wheel rim','Outer rim','Wheel spoke','Lower spoke','Boss',
                            'Axle','Steering column','Fender strap'}
        if name=='launchDeck':
            return base in {'Inside lining','Life ring edge','Chart ledge','Brass pull',
                            'Cabin light','Corner post','Door guide'}
        if name=='clerk': return base in ('Case handle','Leather tab','Briefcase')
        if name=='docker': return base in ('Brim','Helmet centre rib','Reflective hat band',
                                           'Webbing','Safety tape','Yoke','Radio clip','Antenna')
        return False
    core=None
    for obj in sorted(bpy.context.scene.objects,key=lambda o:(accessory(o),o.name)):
        if obj.type!="MESH" or obj.hide_render: continue
        if not street_fixture(name, obj): continue
        if accessory(obj) and core is None: core=len(vertices),len(polys)
        part=int(obj.get("part",wheels.get(obj.name,0)))
        assert 0<=part<(8 if name=="coupe" else 12)
        m=obj.data
        normals=obj.matrix_world.to_3x3().inverted().transposed()
        strip=m.attributes.get("strip")
        skip=False
        for poly in m.polygons:
            if skip:
                skip=False
                continue
            loops=list(poly.loop_indices)
            if strip and strip.data[poly.index].value==1 and poly.index+1<len(m.polygons):
                other=m.polygons[poly.index+1]
                if (strip.data[other.index].value==2 and poly.material_index==other.material_index
                    and len(loops)==len(other.loop_indices)==3 and poly.normal.dot(other.normal)>.88
                    and tuple(poly.vertices[::2])==tuple(other.vertices[:2])
                    and all((m.uv_layers.active.data[loops[j]].uv-
                         m.uv_layers.active.data[other.loop_indices[j//2]].uv).length<.0001 for j in (0,2))):
                    loops.append(other.loop_indices[2])
                    skip=True
            joint=part
            ids=[]
            positions=[]
            uv=[]
            for i in loops:
                pos=obj.matrix_world@m.vertices[m.loops[i].vertex_index].co
                # The wide harbour is stored in 4 mm units. Its local origin and
                # the metric coordinates in the editable scene stay unchanged.
                units=250 if name=="harbour" else 1000
                point=tuple(round(p*units) for p in pos)+(joint,)
                positions.append(tuple(c/units for c in point[:3]))
                assert all(-32768<=v<=32767 for v in point[:3]),(name,obj.name,point)
                ids.append(vertices.setdefault(point,len(vertices)))
                if name in actor_uv.actors:
                    target,weight=actor_uv.influence(obj,point)
                    if weight:
                        assert bindings.setdefault(ids[-1],(target,weight))==(target,weight)
                u,v=m.uv_layers.active.data[i].uv
                assert 0<=u<=1 and 0<=v<=1
                uv.extend((round(255*u),round(255*(1-v))))
            material=m.materials[poly.material_index].name
            slot=slots.get(material,material)
            if name in actor_uv.actors:
                assert actor_uv.layer in m.uv_layers, "Run tools/bake_cast.py after editing the cast"
                # Physical page locations are resolved here, including the
                # half-texel gutter. No per-frame atlas indexing or UV divide.
                uv2=m.uv_layers[actor_uv.layer].data
                region=actor_uv.region(obj,poly)
                actor=actor_uv.actors.index(name)
                page,ox,oy,aw,ah=actor_uv.placement(name)
                texels=[]
                for j in loops:
                    u,v=uv2[j].uv
                    x,y=round(u*128*16),round((1-v)*188*16)
                    if region=="hair":
                        x-=64*16
                        y+=(1+actor)*64*16
                    elif region=="body":
                        x=ox*16+round(u*aw*16)
                        y=oy*16+round(((1-v)*188-64)*ah*16/124)
                    texels.extend((x,y))
                if len(loops)==3: texels.extend(texels[-2:])
                if region=="face":
                    slot="HEAD"
                    uv=[round((q/16-1)*255/62) for q in texels[:2*len(loops)]]
                close_uv.append(texels)
            assert (root/"art/baked"/(slot+".png")).is_file(), (obj.name,slot)
            coords=list(zip(uv[::2],uv[1::2]))
            check_face(ids,coords,(name,obj.name,poly.index,material))
            # Audit the actual Q4 clothing layout (including page rescaling)
            # or the byte-quantized local chart before its atlas inset. A
            # repeated trim swatch can be intentionally anisotropic.
            if name in actor_uv.actors:
                chart = [(x/16,y/16) for x,y in zip(texels[::2],texels[1::2])]
            else:
                width,height = image_extent(slot)
                chart = [(x*width/255,y*height/255) for x,y in coords]
            for k in range(1,len(loops)-1):
                idx = (0,k,k+1)
                ratio,density,_ = metric([positions[j] for j in idx], [chart[j] for j in idx])
                if ratio is None:
                    raise ValueError((name,obj.name,poly.index,material,"collapsed triangle after packing"))
                if ratio>4:
                    warnings.append(dict(object=obj.name, face=poly.index, triangle=k-1, material=material,
                                         stretch=ratio, density=density))
            if slot in ("REAR","NOSE","VANBACK","TAILGATE","TRUCKFRONT","CITYBACK","WAGONBACK","BUSBACK","LORRYBACK","CITYNOSE","WAGONNOSE","BUSNOSE","LORRYNOSE") and abs(poly.normal.y)>.97:
                # Camera right in Blender's XY ground plane. Test the readable
                # surface in world space, also when viewed from the front.
                right=(-poly.normal.y,poly.normal.x)
                advance=sum((u-127.5)*(right[0]*p.x+right[1]*p.y) for (u,v),p in
                            zip(coords,[m.vertices[j].co for j in poly.vertices]))
                assert advance>0, (obj.name,slot,"mirrored")
            tris+=len(ids)-2
            if len(ids)==3: ids.append(ids[-1]);uv.extend(uv[-2:])
            normal=(poly.normal+other.normal).normalized() if skip else poly.normal
            n=(normals@normal).normalized()
            if name=="driverCab" and obj.name.startswith("Wheel rim"): slot="GRIPCOVER"
            if name in cars and name!="coupeLow" and 1<=part<=4 and abs(n.x)>.999:
                slot={"TYRE":"INNERDISC","RIM":"ALLOYDISC","STEELHUB":"STEELDISC"}.get(slot,slot)
            if slot in cells:
                packed=[atlas_uv(slot,u/255,v/255) for u,v in zip(uv[::2],uv[1::2])]
                uv=[round(c*255) for pair in packed for c in pair]
                slot=cells[slot][0]
            surface=smoothing(name,"WIPERS" if material=="WIPERS" else slot)
            if surface:
                coords=[obj.matrix_world@m.vertices[m.loops[i].vertex_index].co for i in loops]
                corners=ids[:len(loops)]
                if slot.startswith("COACH") and part in (0,5,6):
                    for idx, p in zip(corners,coords):
                        key=tuple(round(c*units) for c in p)
                        light_index[idx]=paint_points.setdefault(key,idx)
                    corners=[light_index[idx] for idx in corners]
                fans.add(corners,coords,n,*surface,len(polys))
            polys.append((ids,fmt(uv),fmt(round(c*127) for c in n),slot))
    print(name,len(vertices),"vertices,",len(polys),"polygons,",tris,"triangles")
    if warnings:
        print(name,"UV stretch > 4",len(warnings),"/",tris)
    if uv_report:
        uv_report.mkdir(parents=True,exist_ok=True)
        (uv_report/(name+".json")).write_text(json.dumps(dict(triangles=tris,warnings=warnings),indent=2))
    assert len(vertices)<=640
    if name in ('clerk','docker','launchDeck','wheelDeck'):
        assert core and core[0]<len(vertices) and core[1]<len(polys)
        print(f"static constexpr int {name}BodyPoints={core[0]}, {name}BodyPolys={core[1]};",file=out)
    print("static constexpr Point",name+"Points[]={",file=out)
    smooth_count=0
    masks=[0]*len(polys)
    for vertex,idx in vertices.items():
        normal,faces=fans.resolve(light_index.get(idx,idx))
        faces=[face for face in faces if idx in polys[face][0]]
        if normal is not None and faces:
            for face in faces:
                masks[face]|=1<<polys[face][0].index(idx)
            n=Vector(normal)
            code=1+max(range(len(directions)),key=lambda k:n.dot(directions[k]))
            vertex+=code,
            smooth_count+=1
        print(fmt(vertex)+",",file=out)
    if smooth_count: print(name, smooth_count, "smooth points")
    print("};\nstatic constexpr Poly",name+"Polys[]={",file=out)
    for mask,(ids,uv,n,slot) in zip(masks,polys):
        ids[0]|=mask<<12
        print(fmt((fmt(ids),uv,n,slot))+",",file=out)
    print("};",file=out)
    if close_uv:
        print(f"static constexpr Material {name}Page={page};",file=out)
        if bindings:
            print("static constexpr harbour3d::Influence "+name+"Weights[]={",file=out)
            for i,(target,weight) in sorted(bindings.items()):
                print(fmt((i,target,weight))+",",file=out)
            print("};",file=out)
        print("static constexpr uint16_t "+name+"UV[][8]={",file=out)
        for row in close_uv: print(fmt(row)+",",file=out)
        print("};",file=out)
        print(f"static_assert(std::size({name}UV)==std::size({name}Polys));",file=out)

if "--street-lod" in sys.argv:
    with (root/"generated/street_actors.inc").open("w") as out:
        print("// Blender street LODs. Run build_courier.py and export_models.py with -- --street-lod",file=out)
        for role in ("vendor","local","pedestrian","docker","clerk"):
            export(role+"Far",out)
    sys.exit(0)

if "--bicycle" in sys.argv:
    with (root/"generated/bicycle.inc").open("w") as out:
        print("// Generated by tools/export_models.py -- --bicycle", file=out)
        export("bicycle", out)
        export("bicycleFar", out)
    sys.exit(0)

if "--sets" in sys.argv:
    from build_sets import SETS
    with (root/"generated/set_models.inc").open("w") as out:
        print("// Blender scene kits. Run tools/export_models.py -- --sets", file=out)
        for model in SETS: export(model,out)
    sys.exit(0)

if "--night" in sys.argv:
    with (root/"generated/night_models.inc").open("w") as out:
        print("// Blender exports. Run tools/export_models.py -- --night", file=out)
        for model in ("fung","wai","umbrella","meal","bags","hatchway","counter","stool","dolly","stretcher"):
            export(model,out)
    sys.exit(0)

with (root/"generated/models.inc").open("w") as out:
    print("// Generated by tools/export_models.py from art/*.blend",file=out)
    print("static constexpr int8_t normals[][3]={",file=out)
    for n in directions: print(fmt(round(v*127) for v in n)+",",file=out)
    print("};",file=out)
    for model in ("courier","courierLow","coupe","coupeLow","parkedCoupe","pedestrian","sedan","taxi","van","pickup",
                  "hatch","wagon","shuttle","lorry",
                  "taxiFar","vanFar","pickupFar","hatchFar","wagonFar","shuttleFar","lorryFar","docker","clerk","vendor","local","distant","tea","stub","recorder","logbook"):export(model,out)
