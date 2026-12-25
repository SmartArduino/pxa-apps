"""Construct the editable metric courier mesh. X right, Y forward, Z up."""
import bpy
import sys
from math import cos, sin, pi, dist
from pathlib import Path
from mathutils import Vector

bpy.ops.wm.read_factory_settings(use_empty=True)
root = Path(__file__).resolve().parents[1]
materials = {}
compact = "--compact" in sys.argv
for name, color in {
    "JACKET": (.22,.16,.09), "ZIP": (.25,.19,.1), "DENIM": (.06,.08,.12),
    "SKIN": (.54,.28,.17), "HEAD": (.45,.2,.12), "BLACK": (.016,.012,.01),
    "HAIR": (.023,.021,.019), "SHOE": (.04,.02,.01), "TRIM": (.07,.04,.025), "CLOTH": (.21,.10,.05),
    "CAB": (.59,.55,.43), "TAPE": (.79,.53,.16)
}.items():
    mat = bpy.data.materials.new(name)
    mat.diffuse_color = (*color,1)
    materials[name] = mat

for name in ("HELMET","WORKCOAT","FLORAL","SHIRT","APRON","KHAKI","SAILOR"):
    materials[name]=bpy.data.materials.new(name)

def fit_street_patch(points, uv):
    # Keep both halves of an exported strip on one chart. Reproject narrow
    # straps and caps in a tangent frame while preserving the swatch centre,
    # orientation and bounds. Never alter a well-conditioned original.
    from harbour.uv_metrics import metric
    if all(metric([points[i] for i in (0,k,k+1)], [uv[i] for i in (0,k,k+1)])[0] < 3.65
           for k in range(1,len(uv)-1)):
        return uv
    origin=Vector(points[0])
    e,f=Vector(points[1])-origin,Vector(points[2])-origin
    u,v=Vector(uv[1])-Vector(uv[0]),Vector(uv[2])-Vector(uv[0])
    sign=1 if u.x*v.y-u.y*v.x>0 else -1
    tangent=(e*v.y-f*u.y).normalized()*sign
    bitangent=e.cross(f).normalized().cross(tangent)*sign
    xy=[((Vector(p)-origin).dot(tangent),(Vector(p)-origin).dot(bitangent)) for p in points]
    def extent(values):
        return [(min(row),max(row)) for row in zip(*values)]
    fit=extent(xy)
    original=extent(uv)
    scale=min((b-a)/(d-c) for (a,b),(c,d) in zip(original,fit))
    return [tuple((a+b)*.5+scale*(x-(c+d)*.5) for x,(a,b),(c,d) in zip(pair,original,fit))
            for pair in xy]

if "--street-lod" in sys.argv:
    sys.path.insert(0,str(root.parent/"harbour3d"/"tools"))

def mesh(name, part, points, polys, data):
    m = bpy.data.meshes.new(name)
    # Keep real triangles in the editable asset. The runtime exporter can batch
    # paired triangles without moving the shared vertices or changing the diagonal.
    faces,attributes=[],[]
    for poly,(mat,uv) in zip(polys,data,strict=True):
        if "--street-lod" in sys.argv:
            uv=fit_street_patch([points[i] for i in poly],uv)
        splits=((0,1,2),(0,2,3)) if len(poly)==4 else ((0,1,2),)
        for indices in splits:
            faces.append(tuple(poly[i] for i in indices))
            attributes.append((mat,[uv[i] for i in indices]))
    data=attributes
    m.from_pydata(points, [], faces)
    m.update()
    obj = bpy.data.objects.new(name, m)
    bpy.context.collection.objects.link(obj)
    obj["part"] = part
    pair = m.attributes.new(name="strip",type="INT",domain="FACE")
    ix=0
    for poly in polys:
        if len(poly)==4:
            pair.data[ix].value=1
            pair.data[ix+1].value=2
        ix+=len(poly)-2
    layer = m.uv_layers.new(name="UVMap")
    for poly, (material, uv) in zip(m.polygons,data):
        if material not in m.materials:
            m.materials.append(materials[material])
        poly.material_index = m.materials.find(material)
        for i, pair in zip(poly.loop_indices, uv):
            layer.data[i].uv = tuple(min(1,max(0,f)) for f in pair)
    return obj

def loft(name, part, mat, rings, n=6, cap=False):
    if part==9 and mat=="BLACK" and name!="Cap":
        mat="HAIR"
    if name in ("Jaw and cheekbones","Head") and not compact:
        sculpt(name, rings[0][0], rings[-1][0])
        return
    # Retain the same bone pivots and UV islands at half resolution.
    # The narrowest features cover less than one pixel at the follow distance.
    if compact:
        if name.endswith(("ear", "cuff")) or name in ("Nape","Ribbed collar"):
            return
        if name == "Canvas bomber":
            n=6
            rings=[rings[i] for i in (0,1,3,4,5)]
        elif name == "Jaw and cheekbones":
            n=6
            rings=[rings[i] for i in (0,1,2,4)]
        elif name in ("Cropped hair","Waist","Belt","Ribbed collar"):
            n=6
        else:
            n=4 if part not in (5,6) else 5
            if name.endswith(("lower sleeve","shin","thigh","hand")):
                rings=[rings[0],rings[-1]]
            elif len(rings)>3:
                rings=[rings[0],rings[1],rings[-1]]
            if n==4:
                rings=[(z,x,y,rx*1.19,ry*1.19) for z,x,y,rx,ry in rings]
    # Angular cross sections run from ankle/waist up, with a flat front and back.
    angles=[2*pi*(i+.5)/n for i in range(n)]
    points=[]
    for k,(z,x,y,rx,ry) in enumerate(rings):
        for a in angles:
            dx,dy=cos(a),sin(a)
            # Narrow the heel, slope the shoulders and lift the instep.
            taper=1
            dz=0
            if part in (5,6):
                taper=.83+.17*dy
                if k==1:dz=-max(0,dy)*.023
            if name in ("Canvas bomber","Coat") and k==len(rings)-2:
                dz=-.053*abs(dx)
            if mat=="HEAD" and k==0:
                dz=.027*(1-dy)
                taper=.86
            points.append((x+rx*dx*taper,y+ry*dy,z+dz))
    polys, data = [], []
    h = rings[-1][0]-rings[0][0]
    for k in range(len(rings)-1):
        for i in range(n):
            j=(i+1)%n
            indices=[k*n+i,k*n+j,(k+1)*n+j,(k+1)*n+i]
            polys.append(indices)
            front = sin(angles[i])+sin(angles[j]) > 0.001
            material = mat
            if mat=="JACKET" and part==0 and front: material="ZIP"
            if mat=="HEAD" and not front: material="HAIR" if k else "SKIN"
            uv=[]
            for idx in indices:
                z,x,y,rx,ry=rings[idx//n]
                u=.5+(-1 if front else 1)*cos(angles[idx%n])*.495
                v=(z-rings[0][0])/h
                if mat=="JACKET" and part:
                    u=.06+u*.37
                    # Only one reflective band, aligned with the chest yoke.
                    v=.48+.5*v if name.endswith("upper sleeve") else .035+.42*v
                # Only the front of a jacket gets a button placket and pockets.
                if mat in ("WORKCOAT","SHIRT") and (not front or part):
                    u=.025+u*.32
                    v=.025+v*.29
                if mat=="DENIM" and (part in (3,4) or front):
                    u=.045+.34*u
                if mat=="SHOE" and not front:
                    v=.04+.25*v
                uv.append((u,v))
            if mat=="HAIR":
                v0,v1=k/(len(rings)-1),(k+1)/(len(rings)-1)
                uv=[(i/n,v0),((i+1)/n,v0),((i+1)/n,v1),(i/n,v1)]
            if max(t[0] for t in uv)-min(t[0] for t in uv)<.035:
                # Side edges of an octagonal loft need a local projection.
                uv=[(.19 if j in (0,3) else .48, value[1]) for j,value in enumerate(uv)]
            data.append((material,uv))
    if cap:
        for start,step in [(n-1,-1),((len(rings)-1)*n,1)]:
            for i in range(1,n-1):
                polys.append((start,start+step*i,start+step*(i+1)))
                if mat=="HAIR":
                    data.append((mat,[(.5+.45*cos(angles[v%n]),.5+.45*sin(angles[v%n])) for v in polys[-1]]))
                elif mat=="JACKET":
                    # Project the sleeve caps into plain canvas below the reflective welt.
                    data.append((mat,[(.25+.16*cos(angles[v%n]),.36+.16*sin(angles[v%n]))
                                      for v in polys[-1]]))
                else:
                    data.append((mat,[(0,0),(1,0),(1,1)]))
    return mesh(name,part,points,polys,data)

def block(name,part,mat,x,y,z,w,d,h,slant=0):
    points=[(x+i*w/2+k*slant/2,y+j*d/2,z+k*h/2)
            for k in (-1,1) for i,j in ((-1,-1),(1,-1),(1,1),(-1,1))]
    faces=[(0,3,2,1),(4,5,6,7)]+[(i,(i+1)%4,(i+1)%4+4,i+4) for i in range(4)]
    mesh(name,part,points,faces,[(mat,[(0,0),(1,0),(1,1),(0,1)])]*6)

def pinna(sign):
    # Six-point helix with an inset concha and a buried root. Same twelve
    # triangles as the old capped rectangular ear, without its flat top.
    rim=[(.123,.018,1.665),(.128,.003,1.680),(.134,-.018,1.673),
         (.132,-.023,1.646),(.122,-.009,1.616),(.119,.012,1.623)]
    points=[(sign*x,y,z) for x,y,z in rim+[(.120,.001,1.651),(.094,0,1.648)]]
    faces=[]
    for i in range(6):
        j=(i+1)%6
        faces.extend([(6,i,j),(7,j,i)] if sign>0 else [(6,j,i),(7,i,j)])
    data=[("SKIN",[(.5+points[i][1]*16,(points[i][2]-1.61)*12) for i in f]) for f in faces]
    return mesh(("Right" if sign>0 else "Left")+" ear",9,points,faces,data)

# Distant actors share a lighter, fully articulated mesh and keep the same pivots.
def sculpt(name, bottom, top):
    # Cheekbone and nasal sidewalls are separate meridians. Keep landmarks
    # anchored down to the millimetre when fitting a short or long face.
    angles=(-90,-48,-23,-10,0,10,23,48,90,135,180,225)
    # Coordinates on the frontal source photograph. The outer eyes end
    # before the head turns away towards the ear.
    us=(0,.035,.277,.402,.5,.598,.723,.965,1)
    # relative height, V, half width, centre depth, radius, nasal relief
    rings=((0,0,.062,.043,.079,0),(.214,.205,.093,.026,.109,.004),
           (.415,.39,.112,.014,.121,.026),(.62,.666,.119,.011,.119,.014),
           (.735,.79,.12,.008,.13,.006),(1,1,.088,.002,.103,0))
    points=[]; polys=[]; data=[]; n=len(angles)
    # Reuse a single chart across all four portraits. Parameterise by the
    # length of each ring, with a little more room around eyes and lips.
    chart=[]
    for k,(z,v,rx,y,ry,bridge) in enumerate(rings):
        for i,angle in enumerate(angles):
            a=angle*pi/180
            depth=y+ry*cos(a)+bridge*(1 if i==4 else .25 if i in (3,5) else 0)
            lift=.032*(1-cos(a)) if k==0 else .012*(1-cos(a)) if k==1 else 0
            points.append((-sin(a)*rx,depth,bottom+(top-bottom)*z+lift))
        row=points[-n:][:9]
        run=[0.]
        for a,b in zip(row,row[1:]):
            run.append(run[-1]+dist(a[:2],b[:2]))
        width=(.78,.94,.99,1.,1.,.88)[k]
        chart.append([(.5+width*(.62*x/run[-1]+.38*u-.5),z) for x,u in zip(run,us)])
        if not k: continue
        for i in range(n):
            j=(i+1)%n
            polys.append(((k-1)*n+i,(k-1)*n+j,k*n+j,k*n+i))
            u0,u1=(us[i],us[i+1]) if i<8 else ((i-8)*.25,(i-7)*.25)
            v0=rings[k-1][1]
            mapping=([chart[k-1][i],chart[k-1][i+1],chart[k][i+1],chart[k][i]] if i<8
                     else [(u0,v0),(u1,v0),(u1,v),(u0,v)])
            data.append(("HEAD" if i<8 else "SKIN" if k<3 else "HAIR",mapping))
    for i in range(1,n-1):
        polys.append((0,i+1,i))
        data.append(("SKIN",[(0,0),(1,0),(.5,1)]))
    obj=mesh(name,9,points,polys,data)
    # Bake from the actual triangulation and the same 8-bit UVs used by
    # the runtime, including the flipped V axis and the one-texel inset.
    if name=="Head" and "--face-chart" in sys.argv:
        m=obj.data
        with (root/"generated/head_uv.inc").open("w") as out:
            print("// Blender head UV triangles. build_courier.py -- --refit-heads --face-chart",file=out)
            for tri in m.polygons:
                if m.materials[tri.material_index].name!="HEAD": continue
                corners=[]
                for loop in tri.loop_indices:
                    level,col=divmod(m.loops[loop].vertex_index,n)
                    u,v=m.uv_layers.active.data[loop].uv
                    corners.append("{%d,%d,%d,%d}" % (round(255*u),round(255*(1-v)),
                                     round(1000*us[col]),round(1000*(1-rings[level][1]))))
                print("{"+",".join(corners)+"},",file=out)

def bob(long):
    # A single shell from nape to crown. The first ring rolls in under
    # the hairline instead of leaving the undersides of intersecting locks.
    count=14 if long else 10
    profile=(1.404,1.415,1.444,1.481,1.585,1.686,1.708,1.718,
             1.698,1.674,1.587,1.468,1.438,1.416) if long else (
             1.495,1.492,1.50,1.632,1.701,1.72,1.701,1.624,1.494,1.488)
    points=[]; faces=[]; attrs=[]
    for i,z in enumerate(profile):
        a=i*2*pi/count
        x,y=sin(a),-cos(a)
        fore=max(0,y)
        edge=(x*(.15-.028*fore),-.009+y*(.163 if y>0 else .158),z)
        if long:
            points.append((edge[0]*.81,edge[1]*.77+.007,z+.009))
        points.append(edge)
        if long:
            points.append((x*(.161-.02*fore),-.011+y*.17,z+(1.752-z)*.52))
        points.extend(((x*.148-.006,-.009+y*.162,1.743+.019*y-.009*x),
                       (x*.109-.012,-.012+y*.115,1.805+.005*y-.009*x)))
    cols=5 if long else 3
    def uv(i,j):
        s=i/count
        v=((.012,.055,.406,.712,.93) if long else (.05,.676,.93))[j]
        return (s+.052*v*sin(pi*s),v)
    crown=len(points)
    points.append((-.024,-.026,1.828))
    for i in range(count):
        a,b=i*cols,((i+1)%count)*cols
        for j in range(cols-1):
            faces.append((a+j,b+j,b+j+1,a+j+1))
            attrs.append(("HAIR",[uv(i,j),uv(i+1,j),uv(i+1,j+1),uv(i,j+1)]))
        faces.append((a+cols-1,b+cols-1,crown))
        attrs.append(("HAIR",[uv(i,cols-1),uv(i+1,cols-1),(.5,1.)]))
    mesh("Brushed bob",9,points,faces,attrs)

def trim(name,part,mat,a,b,width):
    # A stitched strip follows its own seam with a continuous UV island.
    points=[(x+dx,y,z) for (x,y,z),dx in ((a,width),(a,-width),(b,-width),(b,width))]
    mesh(name,part,points,[(0,1,2,3)],[(mat,[(0,0),(1,0),(1,1),(0,1)])])

def stud(side):
    # A 9 mm pearl at the lobe, just in front of the swept side lock.
    center=Vector((side*.101,.042,1.594))
    points=[center+Vector(v)*.0045 for v in
            ((1,0,0),(0,1,0),(-1,0,0),(0,-1,0),(0,0,1),(0,0,-1))]
    tris=[tri for i in range(4) for tri in ((i,(i+1)%4,4),((i+1)%4,i,5))]
    mesh("Pearl stud",9,points,tris,[("CAB",[(0,0),(1,0),(.5,1)])]*8)

def ambient(role):
    coat,legs,hair={"pedestrian":("SAILOR","DENIM","BLACK"),
                    "docker":("WORKCOAT","DENIM","HELMET"),
                    "clerk":("SHIRT","BLACK","BLACK"),
                    "vendor":("FLORAL","BLACK","BLACK"),
                    "local":("FLORAL","DENIM","BLACK")}[role]
    width=.226 if role=="vendor" else .25 if role in ("local","clerk") else .285
    loft("Coat",0,coat,[(.83,0,0,width,.17),(1.02,0,0,width-.035,.147),
                        (1.41,0,0,width,.18),(1.51,0,0,.124,.12)],6,True)
    loft("Neck",9,"SKIN",[(1.45,0,0,.073,.071),(1.59,0,.008,.079,.077)],5)
    loft("Head",9,"HEAD",[(1.523,0,.037,.079,.093),(1.63,0,.014,.116,.126),
                          (1.737,0,.01,.118,.118)],6)
    if role in ("vendor","local"):
        bob(role=="vendor")
    else:
        loft("Hair",9,hair,[(1.705,0,0,.132,.145),(1.766,0,-.009,.135,.148),
             (1.822,0,-.01,.087,.109)],7,True)
    # Emboss the cloth at the boundaries where sleeves and collar meet.
    if role in ("clerk","docker","pedestrian"):
        loft("Raised collar",0,"TRIM",[(1.474,0,0,.154,.128),(1.525,0,0,.109,.094)],6)
    if role=="clerk":
        block("Tie",0,"TRIM",0,.175,1.296,.048,.022,.282)
    if role=="docker":
        block("Belt buckle",0,"TAPE",0,.174,.889,.092,.019,.061)
    if role=="vendor":
        loft("Apron skirt",0,"APRON",[(.656,0,0,.262,.197),(.878,0,0,.237,.174),
                 (1.043,0,0,.207,.153)],7,True)
    if role in ("docker","pedestrian"):
        loft("Brim",9,hair,[(1.712,0,.03,.159,.201),(1.75,0,.016,.166,.174)],6,True)
    if role=="vendor":
        # The bib sits over the floral dress. Tie ends hang clear of the skirt.
        trim("Apron bib",0,"APRON",(0,.178,1.008),(0,.189,1.343),.135)
        block("Apron knot",0,"CAB",.018,-.171,1.124,.07,.035,.055)
        for s in (-1,1):
            trim("Bib strap",0,"CAB",(.109*s,.19,1.338),(.116*s,.112,1.498),.018)
            trim("Tie end",0,"CAB",(.082*s,-.189,.935),(.016*s,-.184,1.129),.023)
            stud(s)
        block("Name badge",0,"CAB",.078,.192,1.302,.086,.009,.032)
    if role=="docker":
        block("Helmet centre rib",9,"HELMET",0,-.014,1.807,.038,.224,.047)
        loft("Reflective hat band",9,"CAB",[(1.749,0,-.004,.143,.155),
                (1.768,0,-.006,.143,.155)],7)
        for s in (-1,1):
            trim("Webbing",0,"TRIM",(s*.124,.163,.925),(s*.128,.194,1.39),.034)
            trim("Safety tape",0,"TAPE",(s*.124,.168,.928),(s*.128,.199,1.39),.018)
            trim("Yoke",0,"TAPE",(s*.128,.199,1.39),(s*.101,.115,1.481),.018)
        block("Radio clip",0,"BLACK",-.131,.202,1.289,.081,.031,.108)
        block("Antenna",0,"TRIM",-.151,.2,1.379,.013,.013,.085)
    if role=="clerk":
        block("Tie clip",0,"TAPE",0,.191,1.305,.062,.009,.014)
        block("Bridge",9,"TRIM",0,.151,1.66,.034,.009,.008)
        for s in (-1,1):
            for z in (1.633,1.681):
                block("Spectacle rim",9,"TRIM",.055*s,.144,z,.083,.009,.006)
            for x in (.016,.095):
                block("Spectacle end",9,"TRIM",x*s,.144,1.657,.005,.008,.049)
            block("Temple",9,"TRIM",.105*s,.07,1.676,.008,.146,.009)
        block("Case handle",10,"TRIM",-.31,.027,.823,.03,.147,.067)
        block("Leather tab",10,"TAPE",-.37,.01,.735,.014,.064,.043)
    if role=="local":
        loft("Skirt",0,coat,[(.61,0,0,.3,.217),(.90,0,0,.245,.16)],6,True)
    if role=="clerk":
        block("Briefcase",10,"CLOTH",-.31,.01,.691,.114,.38,.272)
    if role=="vendor":
        block("Tied apron",0,"TRIM",0,-.137,1.13,.43,.045,.064)
    for i,side in enumerate((-1,1)):
        x=side*.105
        loft("Thigh",i+1,legs,[(.455,x,.018,.076,.083),(.73,x,.008,.105,.113),(.894,x,0,.108,.118)],5)
        loft("Calf",i+3,legs,[(.105,x,0,.068,.075),(.32,x,-.014,.09,.096),(.505,x,.018,.078,.084)],5)
        loft("Boot",i+5,"SHOE",[(.009,x,.057,.095,.155),(.077,x,.064,.1,.156),(.146,x,.008,.079,.099)],6,True)
        sleeve=coat
        a=side*.278
        loft("Upper arm",i+7,sleeve,[(1.116,a*1.07,-.026,.07,.077),(1.368,a,0,.095,.099),
             (1.455,a*.81,.008,.057,.071)],5)
        fore="SKIN" if role in ("pedestrian","vendor","local") else sleeve
        loft("Forearm",i+10,fore,[(.884,a*1.08,.048,.053,.055),(1.091,a*1.08,0,.077,.079),(1.18,a*1.06,-.029,.072,.072)],5)
        loft("Hand",i+10,"SKIN",[(.758,a*1.06,.079,.035,.051),(.841,a*1.08,.069,.054,.061),(.91,a*1.08,.045,.045,.049)],5,True)

        if role in ("clerk","vendor","docker"):
            loft("Thumb",i+10,"SKIN",[(.795,.255*side,.114,.018,.018),
                 (.852,.261*side,.091,.023,.026)],4,True)

def distant():
    loft("Jersey",0,"JACKET",[(.842,0,0,.211,.141),(1.36,0,.012,.284,.171),(1.511,0,0,.149,.107)],4)
    loft("Face",9,"HEAD",[(1.494,0,.03,.089,.098),(1.731,0,.01,.127,.136)],4)
    loft("Cap",9,"BLACK",[(1.693,0,0,.133,.147),(1.806,0,0,.104,.105)],4,True)
    for i,sign in enumerate((-1,1)):
        x=sign*.105
        loft("Leg",1+i,"DENIM",[(.442,x,.019,.082,.091),(.898,x,.005,.116,.133)],4)
        loft("Shin",3+i,"DENIM",[(.092,x,0,.069,.079),(.508,x,.018,.083,.101)],4)
        loft("Shoe",5+i,"SHOE",[(.01,x,.052,.109,.172),(.134,x,.02,.083,.11)],4,True)
        loft("Arm",7+i,"JACKET",[(1.129,sign*.294,-.026,.076,.075),(1.43,sign*.245,0,.103,.094)],4)
        loft("Forearm",10+i,"JACKET",[(.84,sign*.286,.053,.061,.063),(1.186,sign*.294,-.03,.076,.075)],4)
        loft("Hand",10+i,"SKIN",[(.75,sign*.29,.084,.041,.055),(.893,sign*.29,.047,.062,.057)],4)

# Match the street rigs at the same joint locations. Bake these separately
# from the generic silhouette: an apron, bob, helmet and case read clearly
# even when the actor is only twenty pixels tall.
def street_lod(role):
    vendor=role=="vendor"
    bobbed=role in ("vendor","local")
    coat={"vendor":"FLORAL","local":"FLORAL","pedestrian":"SAILOR",
          "docker":"WORKCOAT","clerk":"SHIRT"}[role]
    legs="BLACK" if role in ("clerk","vendor") else "DENIM"
    width=.226 if vendor else .25 if role in ("clerk","local") else .285
    loft("Jersey",0,coat,[(.829,0,0,width,.17),(1.38,0,0,width,.178),
                           (1.505,0,0,.128,.115)],6)
    loft("Face",9,"HEAD",[(1.482,0,.032,.104,.114),(1.736,0,.010,.129,.139)],6)
    if bobbed:
        loft("Parting",9,"HAIR",[(1.703,0,0,.141,.153),(1.813,0,-.01,.116,.122)],6,True)
        # The lower locks clear the cheekbones. Leave the front open.
        ring=[(.124,.042),(.14,-.052),(.077,-.127),(-.077,-.127),(-.14,-.052),(-.124,.042)]
        pts=[(x,y,h) for h in (1.468 if vendor else 1.39,1.742) for x,y in ring]
        mesh("Bob",9,pts,[(i+1,i,i+6,i+7) for i in range(5)],
             [("HAIR",[((i+1)/5,0),(i/5,0),(i/5,1),((i+1)/5,1)]) for i in range(5)])
        loft("Skirt",0,"APRON" if vendor else coat,
             [(.655 if vendor else .61,0,0,.27,.205),(1.045,0,0,.241,.182)],6)
        if vendor:
            trim("Apron bib",0,"APRON",(0,.186,1.006),(0,.196,1.345),.135)
            for side in (-1,1):
                trim("Bib strap",0,"CAB",(.109*side,.196,1.339),(.116*side,.114,1.496),.017)
    else:
        cap="HELMET" if role=="docker" else "BLACK"
        loft("Cap",9,cap,[(1.70,0,.018,.151,.179),(1.821,0,0,.111,.114)],5,True)
        if role=="docker":
            for side in (-1,1):
                trim("Webbing",0,"TRIM",(.125*side,.189,.93),(.12*side,.148,1.47),.025)
        if role=="clerk":
            trim("Tie",0,"TRIM",(0,.193,1.15),(0,.16,1.48),.024)
            block("Briefcase",10,"CLOTH",-.31,.01,.691,.114,.38,.272)
    for i,side in enumerate((-1,1)):
        x=side*.105
        loft("Leg",1+i,legs,[(.441,x,.019,.087,.096),(.896,x,.005,.123,.136)],4)
        loft("Shin",3+i,legs,[(.092,x,0,.078,.084),(.508,x,.018,.091,.106)],4)
        loft("Shoe",5+i,"SHOE",[(.01,x,.052,.109,.172),(.134,x,.02,.083,.11)],4,True)
        loft("Arm",7+i,coat,[(1.116,side*.294,-.026,.084,.086),(1.434,side*.245,0,.113,.11)],4)
        sleeve="SKIN" if bobbed or role=="pedestrian" else coat
        loft("Forearm",10+i,sleeve,[(.834,side*.286,.053,.062,.069),(1.186,side*.294,-.03,.081,.08)],4)
        loft("Hand",10+i,"SKIN",[(.75,side*.29,.084,.045,.058),(.893,side*.29,.047,.066,.063)],4)

if "--street-lod" in sys.argv:
    bpy.context.preferences.filepaths.save_version=0
    for role in ("vendor","local","pedestrian","docker","clerk"):
        for obj in list(bpy.context.scene.objects):
            bpy.data.objects.remove(obj,do_unlink=True)
        street_lod(role)
        bpy.ops.wm.save_as_mainfile(filepath=str(root/"art"/(role+"Far.blend")),compress=True)
    sys.exit(0)

if "--refit-heads" in sys.argv:
    bpy.context.preferences.filepaths.save_version=0
    for role in ("courier","docker","pedestrian","clerk","wai","fung","casualty","local","vendor"):
        bpy.ops.wm.open_mainfile(filepath=str(root/"art"/(role+".blend")),load_ui=False)
        materials={m.name:m for m in bpy.data.materials}
        name="Jaw and cheekbones" if role=="courier" else "Head"
        old=bpy.context.scene.objects[name]
        low,high=(fn(v.co.z for v in old.data.vertices) for fn in (min,max))
        bpy.data.objects.remove(old,do_unlink=True)
        sculpt(name,low,high)
        if role=="courier":
            for side in ("Left ear","Right ear"):
                bpy.data.objects.remove(bpy.data.objects[side],do_unlink=True)
            for sign in (-1,1): pinna(sign)
        if role in ("local","vendor"):
            for obj in list(bpy.context.scene.objects):
                if obj.name.partition('.')[0] in ("Hair","Waves","Side lock","Bob cut","Brushed bob","Pearl stud"):
                    bpy.data.objects.remove(obj,do_unlink=True)
            bob(role=="vendor")
            if role=="vendor":
                for side in (-1,1): stud(side)
        bpy.ops.wm.save_as_mainfile(filepath=bpy.data.filepath)
    sys.exit(0)

if "--sets" in sys.argv:
    sys.path.insert(0, str(root/'tools'))
    from build_sets import build
    build(bpy,root,materials,loft,mesh,block)
    sys.exit(0)

if "--night" in sys.argv:
    sys.path.insert(0, str(root/'tools'))
    from build_night import build
    build(bpy,root,materials,ambient,loft,mesh,block)
    sys.exit(0)

if "--props" in sys.argv:
    # Grip pivots are at the palm. Props can be transferred between actors
    # without changing either character mesh or its animation hierarchy.
    materials["WAYBILL"]=bpy.data.materials.new("WAYBILL")
    bpy.context.preferences.filepaths.save_version=0
    for name in ("tea","stub","recorder","logbook"):
        for obj in list(bpy.context.scene.objects):
            bpy.data.objects.remove(obj,do_unlink=True)
        if name=="tea":
            loft("Milk tea",0,"CAB",[(-.06,0,0,.043,.043),(.077,0,0,.056,.056)],8,True)
            loft("Paper lid",0,"TRIM",[(.075,0,0,.062,.062),(.089,0,0,.06,.06)],8,True)
            loft("Tea sleeve",0,"TAPE",[(-.019,0,0,.05,.05),(.026,0,0,.055,.055)],8)
        if name=="stub":
            block("Ferry ticket",0,"CAB",0,0,0,.092,.177,.007)
            block("Punch strip",0,"TAPE",0,.044,.005,.091,.019,.004)
        if name=="recorder":
            block("Portable set",0,"TRIM",0,0,0,.248,.12,.094)
            block("Silver bezel",0,"CAB",.035,0,.05,.137,.092,.012)
            block("Tuner window",0,"BLACK",.035,.019,.059,.102,.027,.009)
            block("Pointer",0,"TAPE",.01,.018,.067,.007,.026,.008)
            loft("Volume",0,"BLACK",[(.042,-.075,0,.027,.027),(.07,-.075,0,.026,.026)],8,True)
        if name=="logbook":
            block("Cloth spine",0,"TRIM",0,0,0,.234,.286,.023)
            block("Carbon copy",0,"WAYBILL",0,0,.014,.213,.267,.009)
            block("Brass clip",0,"TAPE",0,.119,.025,.09,.026,.012)
        bpy.ops.wm.save_as_mainfile(filepath=str(root/"art"/(name+".blend")))
    sys.exit(0)

if "--ambient" in sys.argv:
    bpy.context.preferences.filepaths.save_version=0
    for role in (("vendor",) if "--vendor" in sys.argv else ("pedestrian","docker","clerk","vendor","local","distant")):
        for obj in list(bpy.context.scene.objects):
            bpy.data.objects.remove(obj,do_unlink=True)
        if role=="distant": distant()
        else: ambient(role)
        bpy.ops.wm.save_as_mainfile(filepath=str(root/"art"/(role+".blend")))
    sys.exit(0)

loft("Canvas bomber",0,"JACKET",[(.887,0,0,.207,.142),(.989,0,0,.228,.158),
    (1.15,0,.006,.217,.144),(1.367,0,.012,.267,.179),(1.462,0,0,.244,.139),
    (1.519,0,.003,.128,.103)],10)
loft("Belt",0,"TRIM",[(.865,0,0,.212,.147),(.913,0,0,.217,.153)],8)
loft("Waist",0,"DENIM",[(.787,0,.001,.197,.125),(.896,0,0,.21,.145)],8)
loft("Neck",9,"SKIN",[(1.466,0,0,.085,.083),(1.627,0,.011,.087,.09)])
loft("Ribbed collar",0,"TRIM",[(1.48,0,0,.128,.109),(1.554,0,-.016,.116,.098)],8)
loft("Jaw and cheekbones",9,"HEAD",[(1.549,0,.051,.071,.075),
    (1.597,0,.03,.102,.111),(1.69,0,.014,.123,.132),
    (1.764,0,.005,.116,.131),(1.798,0,.002,.075,.088)],8)
def short_cut():
    # Start at the nape. The taper sits behind the ears, rises at the
    # temples, then falls slightly over the forehead to one side.
    hairline=(1.614,1.617,1.649,1.695,1.688,1.754,1.766,1.744,1.696,1.695,1.645,1.617)
    count=6 if compact else 12
    points,faces,data=[],[],[]
    for k in range(3):
        for i in range(count):
            a=i*2*pi/count
            x,y=sin(a),-cos(a)
            if k==0:
                fore=max(0,y)
                point=((.126-.008*fore)*x, .002+(.134 if y>0 else .125)*y, hairline[i*12//count])
            elif k==1:
                point=(.133*x-.003,-.006+.15*y,1.765+.025*y-.009*x)
            else:
                point=(.094*x-.010,-.006+.111*y,1.817+.011*y-.008*x)
            points.append(point)
    for k in range(2):
        for i in range(count):
            j=(i+1)%count
            faces.append((k*count+i,k*count+j,(k+1)*count+j,(k+1)*count+i))
            # One cylindrical island with a single seam hidden at the nape.
            def flow(col,level):
                u=col/count
                return (u+.041*level*sin(pi*u),(.02,.53,.97)[level])
            data.append(('HAIR',[flow(i,k),flow(i+1,k),flow(i+1,k+1),flow(i,k+1)]))
    crown=len(points)
    points.append((-.018,-.017,1.835))
    for i in range(count):
        tri=(2*count+i,2*count+(i+1)%count,crown)
        faces.append(tri)
        data.append(('HAIR',[(.51+points[v][0]*4.15,.5+points[v][1]*3.91) for v in tri]))
    mesh("Swept crop",9,points,faces,data)

short_cut()

def courier_satchel():
    # The entire sling and both anchors are rigidly attached to the bomber
    # (bone 0). All dimensions are metres. X right, Y forward, Z up.
    # From the outboard end of the bag, round the left ribs, across the
    # chest, over the right shoulder and back to the inboard end.
    path = [
        ((-.236,-.189,1.059), (-1, 0, 0)),
        ((-.239,-.070,1.039), (-1,-.12,0)),
        ((-.232, .061,1.018), (-1, .22,0)),
        ((-.164, .132,1.030), (-.48,1,0)),
        ((-.089, .158,1.114), (-.29,1,0)),
        (( .017, .185,1.251), (0,1,0)),
        (( .094, .184,1.371), (.22,1,.21)),
        (( .145, .115,1.456), (.32,.85,.6)),
        (( .159, .045,1.500), (.17,.28,1)),
        (( .156,-.036,1.502), (.17,-.27,1)),
        (( .144,-.097,1.466), (.28,-.82,.65)),
        (( .110,-.142,1.399), (.28,-1,.29)),
        (( .083,-.163,1.350), (.18,-1,0)),
        (( .069,-.166,1.317), (.13,-1,0)),
        (( .027,-.159,1.203), (.04,-1,0)),
        (( .001,-.181,1.067), (0,-1,0)),
    ]
    # The small mesh has a triangular cross-section. Its visible front
    # edge and both attachment points still use the same pattern.
    if compact:
        path=[p for i,p in enumerate(path) if i not in (4,11)]
    slider_start=len(path)-4
    section=((1,0),(-1,0),(0,1)) if compact else ((1,0),(-1,0),(-1,1),(1,1))
    stride=len(section)
    centers = [Vector(p) for p,_ in path]
    distance = [0.]
    for a,b in zip(centers, centers[1:]):
        distance.append(distance[-1]+(b-a).length)
    points, faces, attrs = [], [], []
    for i,(pos, normal) in enumerate(path):
        tangent = (centers[min(i+1,len(path)-1)]-centers[max(0,i-1)]).normalized()
        across = tangent.cross(Vector(normal)).normalized()
        out = across.cross(tangent)
        slider = i in (slider_start,slider_start+1)
        width = .038 if slider else .031
        # Give the triangular underside room to turn at the hip without
        # cutting through the outer surface along the quad diagonal.
        depth = .015 if slider else (.017 if compact else .010)
        mid = centers[i] + out*(.004 if slider else 0.)
        for side, inset in section:
            points.append(tuple(mid+across*(side*width)-out*(inset*depth)))
        if not i:
            continue
        k = stride*(i-1)
        for j in range(stride):
            h = (j+1)%stride
            faces.append((k+j,k+stride+j,k+stride+h,k+h))
            # One unbroken island follows the length of the webbing. Both
            # edges are part of the same cross-section, never loose decals.
            u,v = (.08+.84*distance[q]/distance[-1] for q in (i-1,i))
            if i==slider_start+1 and j==0:
                attrs.append(('TAPE',[(.1,.18),(.1,.62),(.9,.62),(.9,.18)]))
            else:
                a,b = (.515,.893) if j==0 else (.635,.781)
                attrs.append(('TRIM',[(u,a),(v,a),(v,b),(u,b)]))
    faces += [tuple(range(stride)), tuple(range(len(points)-1,len(points)-stride-1,-1))]
    attrs += [('TRIM',[(0,0),(1,0),(1,1),(0,1)][:stride])]*2
    sling = mesh('Continuous shoulder sling',0,points,faces,attrs)

    # A single gusset profile outlines the rounded top, rolled flap, recessed
    # pouch and base. Keep the two painted fasteners at their true scale
    # across the fold; the side panels only sample the plain canvas.
    profile = [
        (-.121,1.065,.96), (-.150,1.101,1.), (-.242,1.101,1.),
        (-.277,1.076,.952),(-.286,.966,.448),(-.266,.958,.407),
        (-.261,.884,.084),(-.239,.862,.028),(-.155,.862,.028),(-.122,.891,.09)
    ]
    if compact:
        profile=[profile[i] for i in (0,1,2,3,6,8)]
    points,faces,attrs=[],[],[]
    for i,(y,z,v) in enumerate(profile):
        rx = .163 - (.013 if z>1.09 or z<.875 else 0.)
        for side in (-1,1):
            points.append((-.116+side*rx,y,z))
    for i,(_,_,v) in enumerate(profile):
        j=(i+1)%len(profile)
        faces.append((2*i,2*j,2*j+1,2*i+1))
        if 2<=i<=(3 if compact else 6):
            v2=profile[j][2]
            uv=[(.016,v),(.016,v2),(.984,v2),(.984,v)]
        else:
            uv=[(.19,.74),(.19,.93),(.83,.93),(.83,.74)]
        attrs.append(('CLOTH',uv))
    for side in (0,1):
        # The centre of the side wall is inside the visibility kernel of
        # this concave profile. Join it to the recess without crossing it.
        center=len(points)
        points.append((-.116+(.165 if side else -.165),-.192,.978))
        for i in range(len(profile)):
            j=(i+1)%len(profile)
            a,b=2*i+side,2*j+side
            tri=(center,a,b) if side else (center,b,a)
            faces.append(tri)
            attrs.append(('CLOTH',[(.5+(points[k][1]+.19)*1.65,.835+(points[k][2]-.98)*.94) for k in tri]))
    bag=mesh('Gusseted dispatch satchel',0,points,faces,attrs)
    return sling,bag

courier_satchel()
if not compact:
    block("Belt buckle",0,"TAPE",0,.149,.888,.08,.016,.052)
    mesh("Buckle inset",0,
         [(-.026,.158,.873),(-.026,.158,.903),(.026,.158,.903),(.026,.158,.873)],
         [(0,1,2,3)],[("TRIM",[(0,0),(0,1),(1,1),(1,0)])])
    block("Watch band",10,"TRIM",-.297,.051,.895,.124,.133,.045)
    block("Watch face",10,"CAB",-.362,.053,.895,.012,.053,.046)
for i,sign in enumerate((-1,1)):
    x=sign*.105
    side="Left " if i==0 else "Right "
    if not compact: pinna(sign)
    loft(side+"thigh",1+i,"DENIM",[(.46,x,.022,.080,.085),
        (.66,x,.01,.102,.122),(.9,x,0,.113,.139)])
    loft(side+"shin",3+i,"DENIM",[(.112,x,0,.068,.079),
        (.32,x,-.012,.092,.101),(.507,x,.018,.09,.103)],6)
    loft(side+"work boot",5+i,"SHOE",[(.012,x,.049,.105,.171),
        (.073,x,.052,.101,.17),(.155,x,.008,.086,.109)],8,True)
    a=sign*.266
    loft(side+"upper sleeve",7+i,"JACKET",[(1.135,a*1.12,-.03,.081,.087),
        (1.326,a*1.065,0,.096,.104),(1.427,a*.928,0,.091,.097),
        (1.473,a*.855,-.003,.072,.067)],6,True)
    loft(side+"lower sleeve",10+i,"JACKET",[(.879,a*1.12,.038,.063,.071),
        (1.025,a*1.157,.002,.085,.088),(1.189,a*1.11,-.03,.083,.085)],6,True)
    loft(side+"cuff",10+i,"TRIM",[(.874,a*1.12,.04,.064,.072),(.924,a*1.12,.031,.069,.075)])
    if not compact:
        loft(side+"thumb",10+i,"SKIN",[(.791,.253*sign,.119,.017,.021),
            (.853,.263*sign,.092,.024,.024)],4,True)
    loft(side+"hand",10+i,"SKIN",[(.748,a*1.10,.085,.044,.053),
        (.824,a*1.12,.069,.056,.07),(.893,a*1.12,.045,.05,.055)],6,True)
for screen in bpy.data.screens:
    for area in screen.areas:
        if area.type=="VIEW_3D":
            view=area.spaces.active
            view.shading.color_type="TEXTURE"
            view.region_3d.view_distance=3.1
            view.region_3d.view_location=(0,0,.93)
            view.region_3d.view_rotation=Vector((1.8,-4,1.2)).to_track_quat("Z","Y")
bpy.context.preferences.filepaths.save_version=0
bpy.ops.wm.save_as_mainfile(filepath=str(root/("art/courierLow.blend" if compact else "art/courier.blend")))
