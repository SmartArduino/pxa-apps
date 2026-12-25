"""Blender blocking props and cast. Run build_courier.py -- --night."""
from math import sin, cos, pi

def build(bpy, root, materials, ambient, loft, mesh, block):
    for key in ('HARBOURCOAT', 'RACER', 'KITBAG', 'HATCHPLATE', 'CAUTION', 'LAMP',
                'BULKHEAD', 'WOOD', 'IRON', 'TILEGREEN', 'CAB', 'DECK', 'GOLD', 'WAYBILL'):
        if key not in materials:
            materials[key] = bpy.data.materials.new(key)
    bpy.context.preferences.filepaths.save_version = 0
    def save(name):
        bpy.ops.wm.save_as_mainfile(filepath=str(root/'art'/(name+'.blend')))
        for obj in list(bpy.context.scene.objects):
            bpy.data.objects.remove(obj, do_unlink=True)

    for name in ('fung','wai'):
        ambient('clerk' if name=='fung' else 'pedestrian')
        for o in list(bpy.context.scene.objects):
            if o.name.startswith(('Briefcase','Case handle','Leather tab','Tie','Brim')):
                bpy.data.objects.remove(o,do_unlink=True)
                continue
            if o.name.startswith(('Upper arm','Forearm','Coat')):
                m=o.data
                for i,material in enumerate(m.materials):
                    if material.name in ('SAILOR','SHIRT'):
                        m.materials[i]=materials['RACER' if name=='wai' else 'HARBOURCOAT']
                # Only the front receives the central zipper and both pockets.
                for face in m.polygons:
                    for k in face.loop_indices:
                        uv=m.uv_layers.active.data[k].uv
                        p=m.vertices[m.loops[k].vertex_index].co
                        if o.name.startswith('Coat') and face.normal.y>.1:
                            uv.x=max(.015,min(.985,.5-p.x*1.8))
                            uv.y=max(.015,min(.985,(p.z-.83)/.68))
                        else:
                            uv.x=.02+.16*uv.x
        if name=='fung':
            loft('Side part',9,'BLACK',[(1.685,-.065,.075,.077,.044),
                 (1.741,-.039,.062,.108,.081),(1.81,.013,.004,.11,.113)],6,True)
            block('Pencil',0,'TAPE',.115,.171,1.354,.012,.014,.08)
            block('Watch',11,'TRIM',.312,.052,.917,.121,.115,.046)
            block('Watch crystal',11,'CAB',.371,.055,.918,.012,.046,.042)
        else:
            for i in (-1,1):
                loft('Sideburn',9,'BLACK',[(1.581,.111*i,.024,.013,.012),
                     (1.742,.115*i,.03,.018,.051)],5)
            loft('Cord',0,'TAPE',[(1.472,0,.004,.15,.129),(1.486,0,.004,.15,.128)],8)
            block('Lace',10,'RACER',-.31,.05,.917,.116,.116,.04)
        save(name)
    # Umbrella pivot coincides with the wrist. Double-sided eight-panel canopy.
    loft('Stem',0,'CAB',[(-.035,0,0,.011,.011),(.974,0,0,.011,.011)],4)
    loft('Grip',0,'WOOD',[(-.073,0,0,.022,.022),(.074,0,0,.022,.022)],5,True)
    points=[(0,0,.956)]
    for radius,z in ((.344,.89),(.659,.765)):
        points.extend((radius*cos(i*pi/5),radius*sin(i*pi/5),z) for i in range(10))
    faces=[]; data=[]
    for i in range(10):
        j=(i+1)%10
        for ids in [(0,1+i,1+j),(1+i,11+i,11+j,1+j)]:
            for f in (ids,ids[::-1]):
                faces.append(f)
                data.append(('BLACK' if i%2 else 'DENIM',[(.5+points[k][0]*.74,.5+points[k][1]*.74) for k in f]))
    mesh('Gores',0,points,faces,data)
    save('umbrella')
    block('Rice box',0,'CAB',0,0,0,.26,.182,.074)
    block('Lid',0,'WAYBILL',0,0,.041,.271,.191,.018)
    block('Rubber band',0,'GOLD',0,0,.054,.012,.19,.008)
    save('meal')
    # Six individually rigged bags; the rail and the bags are separate from the sliding hatch.
    block('Steel beam',0,'IRON',0,0,2.12,4.65,.081,.119)
    for i in range(6):
        x=(i-2.5)*.56
        block('Lanyard',i+1,'TRIM',x,0,1.94,.054,.053,.36)
        block('Oilskin bag',i+1,'KITBAG',x,0,1.48,.428,.23,.62,.025)
        block('Seam',i+1,'TRIM',x,0,1.185,.43,.246,.048)
    for x in (-2.28,2.28):
        block('Support',0,'IRON',x,0,1.04,.116,.14,2.1)
    save('bags')
    for x in (-1.67,1.67):
        block('Ribbed bulkhead',0,'BULKHEAD',x,0,1.1,1.7,.165,2.2)
    block('Vent',1,'HATCHPLATE',0,-.1,1.056,1.64,.13,2.11)
    block('Sliding bolt',1,'TAPE',.535,-.196,1.08,.34,.064,.05)
    for x in (-1.92,-1.29):
        block('Yellow rails',0,'GOLD',x,-.39,1.23,.069,.068,2.46)
    for i in range(8):
        block('Rung',0,'TAPE',-1.605,-.39,.158+i*.296,.636,.064,.051)
    block('Warning',0,'CAUTION',0,-.18,2.19,1.86,.175,.155)
    block('Lamp',0,'LAMP',.02,-.21,2.397,.64,.18,.21)
    save('hatchway')
    block('Cabinet',0,'TILEGREEN',0,0,.464,2.04,.61,.928)
    block('Formica',0,'WOOD',0,0,.962,2.11,.69,.082)
    for x in (-.8,.8):
        block('Edge rail',0,'CAB',x,0,1.012,.016,.653,.018)
    save('counter')
    block('Worn cushion',0,'RACER',0,0,.425,.454,.454,.094)
    for x in (-.169,.169):
        for y in (-.169,.169):
            block('Leg',0,'IRON',x,y,.196,.038,.038,.392)
    save('stool')
    block('Platform',0,'IRON',0,0,.212,1.51,.85,.13)
    for i in (-1,1):
        for j in (-1,1):
            loft('Caster',0,'TRIM',[(.01,.64*i,.36*j,.087,.077),(.156,.64*i,.36*j,.087,.077)],5,True)
        block('Frame',0,'GOLD',.708*i,0,.627,.054,.86,.86)
    block('Crate',0,'HATCHPLATE',0,0,.633,1.36,.793,.74)
    for i in (-1,1):
        block('Strap',0,'CAUTION',.49*i,0,.636,.091,.81,.76)
    save('dolly')
    block('Stretcher frame',0,'IRON',0,0,.591,1.911,.511,.068)
    block('Mattress',0,'CAB',0,0,.671,1.88,.501,.103)
    block('Folded blanket',0,'HARBOURCOAT',.196,0,.799,1.348,.522,.195)
    for i in (-1,1):
        block('Handles',0,'GOLD',0,.28*i,.67,2.177,.051,.051)
        for j in (-1,1):
            block('Stand',0,'IRON',i*.65,.194*j,.31,.045,.045,.58)
    save('stretcher')
