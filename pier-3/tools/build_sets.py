"""Stage geometry in metres. Build via build_courier.py -- --sets.
X is stage right, Y recedes from camera. Z=0 is always the actors' deck.
Open flats, floor cut-outs and practical lights are real editable meshes.
"""
from math import sin, cos, pi, dist

SETS = ('teaRoom','tenement','dispatch','sickBay','repairBay','hawker','backLane',
        'quayside','launchDeck','hold','roofline','radioShop','coldRoom',
        'payphone','receiver','keychain','toyCab','recordDeck','weddingRing','soupBowl',
        'relayBox','lampPost','riceCart','stampPad','fender','towHook','luggage','reelTape','slippers','busStreet','redCord','turnstile','casualty','workSlip','portRadio','dockLadder','medicCase','fishTub','foodCarrier','harbour',
        'wetUmbrella','cassetteDeck','busSign','wardStool','wheelDeck','benchGuest','signalShirt','mooring','torch','pile','driverCab','carLiner','busLiner')

def build(bpy, root, materials, loft, mesh, block):
    bpy.context.preferences.filepaths.save_version = 0
    for file in sorted((root/'art/baked').glob('*.png')):
        if file.stem not in materials:
            materials[file.stem] = bpy.data.materials.new(file.stem)
    built=[]
    def finish(name):
        assert name in SETS and name not in built
        built.append(name)
        bpy.ops.wm.save_as_mainfile(filepath=str(root/'art'/(name+'.blend')))
        for obj in list(bpy.context.scene.objects):
            bpy.data.objects.remove(obj,do_unlink=True)

    # Painted faces use their authored aspect. On beams and boards derive
    # texel density from the metre dimensions of each face, including ends.
    linear={'IRON','WOOD','TRIM','STRIPE','PIERSTONE','TREADPLATE','RAINROAD',
            'COUNTERTOP','RIVETS','BEDCOVER','TEACHIPS','RUST','PAVERS','SLABS',
            'RACER','TAPE','CAB','GOLD','GRATE','WAKE','WIND','PLASTER'}
    def coords(mat,corners):
        a,b=dist(corners[0],corners[1]),dist(corners[1],corners[2])
        u=v=1.
        if mat in linear:
            u,v=max(.04,a/max(a,b)),max(.04,b/max(a,b))
        return [((1+du*u)*.5,(1+dv*v)*.5) for du,dv in ((-1,-1),(1,-1),(1,1),(-1,1))]
    def quad(name,mat,corners,joint=0):
        mesh(name,joint,corners,[(0,1,2,3)],[(mat,coords(mat,corners))])
    def front(name,mat,x,y,z,w,h,joint=0):
        quad(name,mat,[(x-w/2,y,z),(x+w/2,y,z),(x+w/2,y,z+h),(x-w/2,y,z+h)],joint)
    def deck(name,mat,x0,x1,y0,y1,h=0,joint=0):
        quad(name,mat,[(x0,y0,h),(x1,y0,h),(x1,y1,h),(x0,y1,h)],joint)
    def box(name,mat,x,y,z,w,d,h,joint=0,*,front_skin=None,top_skin=None):
        points=[(x+i*w/2,y+j*d/2,z+k*h/2)
                for k in (-1,1) for i,j in ((-1,-1),(1,-1),(1,1),(-1,1))]
        faces=[(0,3,2,1),(4,5,6,7)]+[(i,(i+1)%4,(i+1)%4+4,i+4) for i in range(4)]
        data=[]
        for idx,face in enumerate(faces):
            # A door or a canvas bag has one readable front. Hardware and
            # narrow side faces use the surround rather than a second print.
            edge={'IRONGATE':'IRON','MEDBAG':'TRIM','LOUVRES':'WOOD','WHEELDOOR':'IRON',
                  'HATCHPLATE':'IRON','KITBAG':'TRIM','FREEZER':'IRON','CRATE':'WOOD'}
            face_mat=mat if idx==2 else edge.get(mat,mat)
            if idx==2 and front_skin: face_mat=front_skin
            if idx==1 and top_skin: face_mat=top_skin
            data.append((face_mat,coords(face_mat,[points[j] for j in face])))
        mesh(name,joint,points,faces,data)
    def strip(name,mat,x,y,z,w,h,d=.09,joint=0):
        # Projecting sill, rail or a shelf with matching front and top.
        front(name,mat,x,y,z,w,h,joint)
        deck(name+' top',mat,x-w/2,x+w/2,y,y+d,z+h,joint)
    def room(wall,floor,depth=2.22,ceiling=3.22):
        for i in range(-2,3):
            x=i*1.8
            front('Wall bay',wall,x,depth,0,1.8,ceiling)
            for j in range(4):
                lo,hi=depth+(j-4)*1.8,depth+(j-3)*1.8
                deck('Flooring',floor,x-.9,x+.9,lo,hi)
        for s in (-1,1):
            x=s*3.72
            a,b=(-4,depth) if s==-1 else (depth,-4)
            for j in range(3):
                c,e=a+(b-a)*j/3,a+(b-a)*(j+1)/3
                quad('Return wall',wall,[(x,c,0),(x,e,0),(x,e,ceiling),(x,c,ceiling)])
        quad('Plaster ceiling','PLASTER',[(-4,depth,ceiling),(4,depth,ceiling),(4,-4,ceiling),(-4,-4,ceiling)])
        strip('Skirting','TRIM',0,depth-.055,0,7.5,.14,.05)
        for x in (-1.69,1.69):
            box('Fluorescent housing','TRIM',x,.9,ceiling-.22,1.34,.21,.12)
            box('Tube','LAMP',x,.83,ceiling-.299,1.2,.108,.055)
    def cabinet(x,y,z,w,h,mat,frame='WOOD',d=.31):
        box('Cabinet carcass',frame,x,y+d*.5,z+h*.5,w,d,h,front_skin=mat)
    def window(x,y,z,w,h):
        for i in (-1,1):
            front('Frosted glass','REEDGLASS',x+i*w*.25,y,z,w*.5-.048,h)
        for i in (-1,0,1):front('Mullion','TRIM',x+i*w*.5,y,z,.048,h)
        strip('Sill','WOOD',x,y-.094,z-.056,w+.18,.056)
    def worktop(mat='FORMICA'):
        cabinet(0,1.04,0,2.6,.89,'LOUVRES')
        box('Worktop',mat,0,1.31,.924,2.77,.72,.068)
    def wallfan(x):
        cabinet(x,2.015,1.745,.683,.676,'FAN','IRON',.156)
        front('Flex','BLACK',x,2.14,.46,.016,1.29)
    def harbour():
        # The first chapter and both night sets share one world-space
        # shoreline. A single sweep of the camera can see across two bays.
        def radial(angle,r,h):
            a=angle*pi/180
            return (sin(a)*r,cos(a)*r,h)
        def bank(name,mat,steps,r,base,heights):
            for i in range(steps):
                a,b=(i-.5)*360/steps,(i+.5)*360/steps
                quad(name,mat,[radial(a,r,base),radial(b,r,base),
                               radial(b,r,heights[(i+1)%steps]),radial(a,r,heights[i])])
        # The ridge continues behind the low gaps between neighbourhoods.
        crest=(11,14,15,13,9,7,9,13,17,16,18,15,11,12,9,7,5,6,10,12,11,14,17,15,
               11,8,5,7,9,10,8,5,6,11,14,13,11,15,17,16,11,9,12,14,13,10,8,9)
        bank('Mountain ridge','RIDGE',48,101,-2,crest)
        bank('Sea wall','SEAWALL',24,48,-.96,[.69]*24)
        def building(angle,r,w,h,mat,facing):
            # Front and two reveals meet at the same vertices. Upper and
            # lower storeys on a tower use independent complete window rows.
            x,y,_=radial(angle,r,0)
            a=facing*pi/180
            def p(u,d,z):
                return (x+cos(a)*u+sin(a)*d,y-sin(a)*u+cos(a)*d,z)
            depth=.58*w
            levels=2 if h>1.48*w else 1
            for i in range(levels):
                low=.16+i*h/levels
                high=.16+(i+1)*h/levels
                a0,b0=-w*.5,w*.5
                quad('Wharf facade',mat,[p(a0,0,low),p(b0,0,low),p(b0,0,high),p(a0,0,high)])
                for side in (-1,1):
                    start,end=(depth,0) if side<0 else (0,depth)
                    edge=side*.5*w
                    corners=[p(edge,start,low),p(edge,end,low),p(edge,end,high),p(edge,start,high)]
                    # Keep the storey heights. Crop the elevation on the
                    # narrow side instead of squeezing all its window bays.
                    lo,hi=(1-depth/w,1) if side<0 else (0,depth/w)
                    mesh('Tower return',0,corners,[(0,1,2,3)],[(mat,[(lo,0),(hi,0),(hi,1),(lo,1)])])
        # Bearing, distance, frontage, height and facade. Rotate by block,
        # not by individual building. The south quay stays industrial.
        blocks=(
            (-91,60,8,6,0),(-83,55,6,8,3),(-77,67,6,12,1),(-70,60,8,6,0),
            (-65,66,6,8,3),(-61,56,7,5,1),(-55,69,8,15,2),(-51,57,6,7,3),
            (-43,54,6,5,0),(-37,65,7,10,1),(-31,58,7,8,0),(-28,76,7,16,2),
            (-22,59,6,6,3),(-16,53,6,4,0),(-9,65,7,8,0),(-4,71,6,13,1),
            (2,58,6,8,3),(7,66,6,10,0),(13,64,8,7,2),(18,54,5,5,3),
            (26,59,6,5,0),(30,74,8,12,2),(34,62,6,8,1),(41,58,7,6,0),
            (47,62,6,10,3),(51,73,7,15,2),(56,57,6,8,1),(62,66,8,10,0),
            (70,58,7,6,3),(74,69,6,12,1),(79,61,6,8,2),(86,54,7,5,0),
            (96,59,7,8,3),(108,56,8,5,0),(125,57,10,4,4),(141,61,9,6,0),
            (171,55,10,6,3),(-169,66,9,6,1),(-144,59,9,5,0),
            (-118,56,10,5,4),(-103,55,7,6,1))
        skins=('ESTATE','RIBBON','CURTAINWALL','GALLERY','GODOWN')
        for bearing,r,w,h,skin in blocks:
            building(bearing,r,w,h,skins[skin],round((bearing-6)/28)*28+6)
        for i,angle in enumerate((-72,-48,-19,1,21,39,58,78,114,-129)):
            building(angle,50.8,7.7+i%3,2.42+i%3*.38,'GODOWN',angle+8)
        # Shared ring vertices eliminate hairline gaps on the water. Use
        # narrower depth bands in the foreground where the angle is steep.
        for i in range(12):
            a,b=(i-.5)*30,(i+.5)*30
            for near,far in ((.1,8),(8,18),(18,52)):
                quad('Channel','HARBOURWATER',
                     [radial(a,near,-.55),radial(b,near,-.55),
                      radial(b,far,-.55),radial(a,far,-.55)])
        finish('harbour')
    harbour()
    def barrier(y):
        for h in (.41,.96):
            strip('Rail','IRON',0,y,h,9,.051,.063)
        for x in (-4,-2,0,2,4):
            front('Stanchion','GOLD',x,y-.038,0,.081,1.03)
    def sideShops(half):
        for side in (-1,1):
            x=half*side
            for j in (-1,0,1):
                a,b=(j*2.69-1.345,j*2.69+1.345)
                if side>0:a,b=b,a
                quad('Side shop','REPAIRSHOP' if j==0 else 'TEAWINDOW',
                     [(x,a,0),(x,b,0),(x,b,2.72),(x,a,2.72)])
                quad('Tenement','ACWINDOW',[(x,a,2.72),(x,b,2.72),(x,b,6.58),(x,a,6.58)])
    def wharf():
        for i in range(-2,3):
            for j in range(4):deck('Concrete','PIERSTONE',i*2-1,i*2+1,-4.8+2*j,-2.8+2*j)
        strip('Pier edging','STRIPE',0,3.02,0,10,.155,.18)
        barrier(2.69)
        for x in (-2.34,2.46):
            box('Bollard','IRON',x,1.67,.234,.265,.31,.468)
            box('Head','GOLD',x,1.67,.5,.473,.35,.064)
    def deskFan():
        # Rotor turns around a vertical spindle above the actors' eyeline.
        box('Suspension','IRON',0,.73,2.944,.053,.054,.56)
        box('Boss','TRIM',0,.73,2.633,.212,.213,.15)
        for k in range(3):
            a=k*pi*2/3
            corners=[(u*cos(a)-v*sin(a),.73+u*sin(a)+v*cos(a),2.61)
                     for u,v in ((.085,-.07),(.08,.05),(.81,.101),(.85,-.05))]
            quad('Fan blade','WOOD',corners,1)
    room('GLAZE','TEACHIPS')
    # The district owns both windows and the walk-through cafe door.
    # Keep the cupboard inside the takeaway bay on either side of a cut.
    cabinet(-.55,1.756,1.18,1.63,1.35,'CROCKERY')
    cabinet(.994,1.84,1.23,1.28,1.13,'DOCKETS')
    worktop('COUNTERTOP')
    for x in (-2.36,2.36):
        box('Bench','RACER',x,1.54,.436,1.39,.51,.187)
        box('Upholstered back','RACER',x,1.838,.697,1.4,.173,.722)
        box('Table leg','IRON',x,.7,.398,.167,.17,.79)
        box('Dining table','FORMICA',x,.7,.804,1.135,.712,.061)
    deskFan()
    finish('teaRoom')

    room('LIMEWALL','PAVERS')
    window(0,2.15,1.14,1.89,1.14)
    cabinet(-1.91,1.67,0,1.58,2.36,'LOUVRES')
    cabinet(2.06,2.01,0,1.69,2.34,'REEDGLASS','WOOD',.16)
    box('Latch','GOLD',1.487,1.945,1.09,.159,.086,.048)
    worktop('COUNTERTOP')
    wallfan(-2.96)
    front('Calendar','DOCKETS',1.09,2.113,1.45,.407,.567)
    deskFan()
    finish('tenement')

    room('PLASTER','SLABS')
    for x in (-2.5,-1.11):
        cabinet(x,1.71,0,1.373,2.51,'BINDERS','TEAL')
    window(1.43,2.14,1.17,2.75,1.34)
    cabinet(.56,1.91,1.23,1.52,1.09,'DOCKETS','TRIM',.12)
    worktop('COUNTERTOP')
    cabinet(-.62,1.063,.96,.82,.46,'SWITCHBOARD','TRIM')
    wallfan(3)
    finish('dispatch')

    room('GLAZE','SLABS')
    for x in (-2.44,2.44):
        front('Privacy screen','CURTAIN',x,1.57,.14,1.94,2.48)
        box('Curtain rod','IRON',x,1.57,2.65,2.04,.041,.047)
    cabinet(0,1.83,1.26,1.86,1.203,'FIRSTAID','CAB')
    box('Bed frame','IRON',0,1.34,.495,2.146,.826,.079)
    box('Bedding','CAB',0,1.34,.637,2.03,.78,.2)
    box('Sheet','BEDCOVER',-.23,1.34,.766,1.48,.814,.079)
    box('Pillow','CAB',.72,1.35,.803,.44,.627,.12)
    for i in (-1,1):box('Bed end','TEAL',i*1.066,1.34,.488,.045,.85,.969)
    box('IV pole','IRON',-1.232,.92,1.06,.031,.03,2.12)
    box('Bottle','CAB',-1.16,.92,1.87,.12,.109,.296)
    finish('sickBay')

    for i in range(-3,4):
        for j in range(5):deck('Parking apron','RAINROAD',i*2-1,i*2+1,-4.4+j*2,-2.4+j*2)
        front('Garage','RIVETS',i*2,5.6,3.42,2,.88)
        front('Shutter','ROLLER',i*2,5.6,0,2,3.23)
        front('Lintel','STRIPE',i*2,5.6,3.23,2,.19)
        deck('Bay line','TAPE',i*2-.05,i*2+.05,-2,4.6,.013)
        front('I-beam','IRON',i*2-.976,5.4,0,.124,4.36)
    for x in (-3.4,0,3.4):
        box('Worklight','LAMP',x,4.67,3.411,1.39,.171,.103)
        front('Window','REEDGLASS',x,5.43,3.55,2.37,.581)
    cabinet(-2.68,3.04,.72,1.43,1.49,'TOOLS','IRON')
    cabinet(2.76,3.35,.86,1.44,1.62,'DOCKETS','TRIM')
    for side in [-1,1]:
        x=6.94*side
        for j in [-1,0,1]:
            a,b=j*3.6-1.8,j*3.6+1.8
            if side>0:a,b=b,a
            quad('Return workshop','RIVETS',[(x,a,0),(x,b,0),(x,b,4.3),(x,a,4.3)])
    finish('repairBay')

    for i in range(-2,3):
        x=2*i
        for j in range(4):deck('Street pavers','PAVERS',x-1,x+1,-4+j*1.84,-2.16+j*1.84)
        front('Wet market','TEAWINDOW' if i%2 else 'SEAFOOD',x,3.36,0,2,3.42)
        front('Signboard','GREENAWNING' if i%2 else 'AWNINGSTRIPE',x,2.14,2.12,2,.54)
        box('Bulb','LAMP',x,1.65,2.195,.151,.154,.167)
    for x in (-2.84,-1.38,1.38,2.84):
        box('Display','CRATE',x,1.38,.394,1.36,.729,.78,top_skin='PRODUCE')
        front('Price card','DOCKETS',x,1.009,.405,.36,.27)
    cabinet(0,1.035,0,1.32,.914,'STEAMER','IRON')
    box('Zinc counter','IRON',0,1.3,.936,1.45,.709,.049)
    sideShops(4.93)
    for x in (-3.9,3.9):
        box('Canopy pole','IRON',x,2.19,1.162,.063,.084,2.324)
    quad('Awning soffit','AWNINGSTRIPE',[(-5,3.36,3.21),(5,3.36,3.21),(5,2.15,2.62),(-5,2.15,2.62)])
    finish('hawker')

    for i in range(-3,4):
        x=1.67*i
        for j in range(4):deck('Alley','SLABS',x-.835,x+.835,-4+j*1.7025,-2.2975+j*1.7025)
        front('Housing','WALKUP' if i%2 else 'ACWINDOW',x,2.81,1.9,1.67,3.35)
        front('Plaster','LIMEWALL',x,2.81,0,1.67,1.9)
        front('Downpipe','RUST',x-.69,2.64,0,.09,4.8)
    sideShops(5.76)
    cabinet(.12,2.67,0,1.62,2.46,'BLACK','TRIM',.104)
    box('Door jamb','WOOD',-.675,2.49,1.23,.051,.141,2.46)
    box('Door jamb','WOOD',.915,2.49,1.23,.051,.141,2.46)
    box('Sliding door','IRONGATE',.12,2.535,1.23,1.54,.085,2.46,1)
    box('Latch','GOLD',.786,2.446,1.12,.057,.115,.243,1)
    front('Bills','POSTERS',-1.47,2.7,.87,1.12,1.31)
    front('Linen','LAUNDRY',1.96,1.91,2.08,1.749,1.16)
    box('Door light','LAMP',.14,2.32,2.54,.604,.194,.126)
    finish('backLane')
    wharf()
    front('Cargo launch','HULL',-.59,6.22,-.29,6.73,1.036)
    front('Wheelhouse','FERRYCAB',-1.86,6.25,.735,2.84,1.187)
    strip('Cab roof','CAB',-1.86,6.154,1.917,3.14,.15,.3)
    front('Mast','IRON',-2.22,6.18,2.02,.067,1.06)
    box('Navigation lamp','LAMP',-2.22,6.18,3.13,.137,.142,.16)
    finish('quayside')

    # Open ports are cut through both skins. Keep the starboard helm's
    # sightline clear from the console to the raised stem.
    plan=[(.64,1.62),(1.94,1.62),(1.94,2.61),(1.36,3.20),
          (-1.36,3.20),(-1.94,2.61),(-1.94,1.62),(-.64,1.62)]
    for j,(a,b) in enumerate(zip(plan,plan[1:])):
        x,y=a
        X,Y=b
        for low,high,mat in ((0,.39,'TEAL'),(.39,1.04,'IVORY'),(2.26,2.48,'IVORY')):
            pts=[(x,y,low),(X,Y,low),(X,Y,high),(x,y,high)]
            quad('Cabin plating',mat,pts)
            quad('Inside lining','WOOD',pts[::-1])
        for z in (1.04,2.21):
            pts=[(x,y,z),(X,Y,z),(X,Y,z+.05),(x,y,z+.05)]
            quad('Window seal','TRIM',pts)
            quad('Inner seal','TRIM',pts[::-1])
    for x,y in plan[2:6]+[(0,3.2)]:
        box('Window post','IVORY',x,y,1.65,.082,.082,1.24)
    box('Door header','IVORY',0,1.669,2.355,1.28,.098,.25)
    for side in (-1,1):
        box('Door guide','TRIM',.653*side,1.583,1.115,.058,.074,2.23)
        box('Canopy upright','IRON',1.89*side,-.46,1.24,.076,.076,2.48)
        box('Corner post','IVORY',1.925*side,1.615,1.24,.078,.078,2.48)
    box('Sliding cabin door','TEAL',0,1.456,1.118,1.34,.091,2.236,1,front_skin='WHEELDOOR')
    box('Brass pull','GOLD',-.53,1.37,1.033,.065,.092,.345,1)
    box('Slide track','TRIM',.67,1.477,2.269,2.74,.16,.068)
    box('Chart ledge','WOOD',-.477,2.945,.94,1.686,.42,.115)
    box('Canopy','TEAL',0,1.455,2.552,4.23,3.93,.144)
    box('Roof cap','IVORY',0,1.455,2.651,4.27,3.97,.054)
    box('Cabin light','LAMP',0,.82,2.431,.538,.197,.098)
    box('Mast shoe','TRIM',0,2.07,2.775,.36,.34,.194)
    box('Signal mast','IVORY',0,2.07,3.212,.087,.087,.86)
    box('Yardarm','TRIM',0,2.07,3.324,1.33,.072,.065)
    box('Masthead light','LAMP',0,2.07,3.709,.144,.144,.135)
    for side in (-1,1):
        box('Navigation light','TEAL' if side>0 else 'PAINT',side*1.88,2.71,2.768,.21,.25,.18)
    # Life ring with four rope bands, mounted proud of the port bulkhead.
    for i in range(16):
        a,b=i*pi/8,(i+1)*pi/8
        mat='IVORY' if i%4==0 else 'PAINT'
        def rim(r,t,y):
            return (-1.297+r*cos(t),y,.605+r*sin(t))
        quad('Life ring',mat,[rim(r,t,1.462) for r,t in ((.222,a),(.348,a),(.348,b),(.222,b))])
        quad('Life ring edge',mat,[rim(.348,t,y) for t,y in ((a,1.462),(a,1.573),(b,1.573),(b,1.462))][::-1])
    finish('launchDeck')

    # Aft-facing camera on the rescue launch. The helm, pilot, handrail
    # and service panels are all measured from the same deck origin.
    for i in (-1,0,1):
        for j in range(3):
            deck('Wet deck','TREADPLATE',i*1.72-.86,i*1.72+.86,-2.96+1.52*j,-1.44+1.52*j)
    # Planked launch with flared bow, rub strake, a real solid transom and
    # boarding gates on both sides. Workboat and ferry are separate vessels.
    outline=[(-2.58,-2.96),(2.58,-2.96),(2.58,1.60),(2.32,3.20),
             (1.61,4.46),(.16,5.72),(-.16,5.72),(-1.61,4.46),(-2.32,3.20),(-2.58,1.60)]
    def keel(a,b,h):
        scale=1+min(0,h+.32)*.19
        return (a*scale,b*scale,h)
    for (x,y),(X,Y) in zip(outline,outline[1:]+outline[:1]):
        for lo,hi,mat in ((-1.18,-.32,'TEAL'),(-.32,-.19,'TRIM'),(-.19,0,'IVORY')):
            quad('Launch shell',mat,[keel(x,y,lo),keel(X,Y,lo),keel(X,Y,hi),keel(x,y,hi)])
        if min(y,Y)>=1.60:
            def gun(a,b,k):
                return (a*k,b*k+2.65*(1-k),.62+.075*(b-1.6))
            a,b,c,d=gun(x,y,1),gun(X,Y,1),gun(X,Y,.946),gun(x,y,.946)
            quad('Bow sheer','HULL',[(x,y,0),(X,Y,0),b,a])
            quad('Bow cap','TEAL',[a,b,c,d])
            quad('Bow lining','TEAL',[(c[0],c[1],0),(d[0],d[1],0),d,c])
    deck('Foredeck','TREADPLATE',-1.61,1.61,1.60,4.46)
    quad('Stem deck','TREADPLATE',[(-1.61,4.46,0),(1.61,4.46,0),(.16,5.72,0),(-.16,5.72,0)])
    for side in (-1,1):
        pts=[(side*x,y,0) for x,y in ((1.61,1.60),(2.58,1.60),(2.32,3.20),(1.61,4.46))]
        quad('Fore shoulder','TREADPLATE',pts if side>0 else pts[::-1])
    box('Fore locker','TEAL',0,4.18,.245,1.58,.95,.49)
    box('Fore hatch','IVORY',0,4.18,.516,1.63,.99,.052)
    box('Mooring bit','IRON',0,4.99,.423,.135,.147,.845)
    box('Cleat','TRIM',0,4.99,.894,.544,.16,.098)
    box('Seat locker','TEAL',0,-2.576,.202,4.34,.474,.404)
    box('Stern bench','WOOD',0,-2.576,.447,4.42,.495,.086)
    box('Transom','HULL',0,-2.886,.287,5.12,.125,.574)
    box('Aft gunwale','TAPE',0,-2.886,.594,5.17,.158,.061)
    for x in (-1.81,1.81):
        box('Stern post','IRON',x,-2.86,.763,.095,.102,.411)
        box('Running light','LAMP',x,-2.86,1.003,.139,.141,.081)
    for side in (-1,1):
        for start,end in ((-2.82,-.875),(.875,1.6)):
            box('Bulwark','TEAL',2.49*side,(start+end)/2,.315,.12,end-start,.627)
            box('Grab rail','IRON',2.49*side,(start+end)/2,.64,.155,end-start,.044)
        for station in (-2.18,1.265):
            box('Rubbing pad','TRIM',2.596*side,station,.048,.168,.33,.716)
            box('Fender strap','TAPE',2.596*side,station,.252,.175,.339,.069)
    # The console sits against the inside of the forward sill. The
    # column extends aft toward the helmsman at (0.90, 2.08).
    box('Helm pedestal','RIVETS',.90,2.838,.409,.59,.36,.818)
    box('Instrument case','TRIM',.90,2.856,.949,.815,.39,.262,front_skin='SWITCHBOARD')
    box('Steering column','IRON',.90,2.73,1.116,.128,.136,.163)
    box('Axle','TRIM',.90,2.614,1.115,.094,.18,.083)
    def handwheel(cx,cz,y0,y1,r,R,segments,grip,wall):
        # Three planes across the grip, giving the visible circumference
        # more segments at the same triangle count as a rectangular hoop.
        profile=[(r,y0),(R,y0),((r+R)*.5,y1)]
        for j in range(segments):
            a,b=2*pi*j/segments,2*pi*(j+1)/segments
            for k in range(3):
                def at(i,u):
                    radius,y=profile[i%3]
                    return (cx+radius*cos(u),y,cz+radius*sin(u))
                pts=[at(k,a),at(k+1,a),at(k+1,b),at(k,b)]
                quad('Wheel rim' if not k else 'Outer rim',grip if not k else wall,pts,1)
    handwheel(.90,1.115,2.526,2.555,.212,.243,16,'WOOD','WOOD')
    for j in (-1,1):
        box('Wheel spoke','IRON',.90+.118*j,2.54,1.115,.218,.021,.024,1)
    box('Lower spoke','IRON',.90,2.54,1.001,.025,.023,.222,1)
    box('Boss','GOLD',.90,2.535,1.115,.08,.053,.081,1)
    finish('wheelDeck')
    # Far seated pose, measured from the wet deck. Knees bend over the
    # locker, boots meet the deck, and the head retains its own pivot.
    loft('Jersey',0,'JACKET',[(.49,0,0,.23,.165),(1.03,0,.07,.30,.18),
                              (1.155,0,.08,.15,.105)],4)
    loft('Face',9,'HEAD',[(1.134,0,.11,.10,.115),(1.392,0,.11,.134,.138)],4)
    loft('Cap',9,'BLACK',[(1.349,0,.095,.138,.15),(1.455,0,.1,.105,.109)],4,True)
    box('Lap','DENIM',0,.223,.566,.388,.487,.152)
    for side in (-1,1):
        x=side*.117
        loft('Shin',0,'DENIM',[(.062,x,.451,.085,.095),(.59,x,.409,.111,.123)],4)
        box('Boot','SHOE',x,.509,.059,.154,.247,.118)
        loft('Sleeve',7+(side>0),'JACKET',[(.633,side*.232,.325,.075,.084),
                                  (1.091,side*.218,.057,.096,.107)],4)
        box('Hand','SKIN',side*.232,.337,.615,.112,.128,.129,7+(side>0))
    finish('benchGuest')
    # Held by one shoulder. A crease across the waist lets the wet hem
    # trail the hand. Both sides are visible as the cloth changes direction.
    for name,joint,points in (
            ('Shoulders',0,[(0,0,0),(.43,0,-.024),(.412,.035,-.298),(.032,.035,-.298)]),
            ('Sleeve left',0,[(0,0,0),(.02,.025,-.188),(-.108,0,-.264),(-.19,0,-.138)]),
            ('Sleeve right',0,[(.43,0,-.024),(.608,0,-.151),(.54,0,-.287),(.417,.025,-.196)]),
            ('Hem',1,[(.032,.035,-.298),(.412,.035,-.298),(.47,-.036,-.66),(.006,-.036,-.614)])):
        quad(name,'IVORY',points,joint)
        quad(name+' reverse','IVORY',points[::-1],joint)
    finish('signalShirt')
    for i in range(12):
        a,b=i*pi/6,(i+1)*pi/6
        quad('Hawser','GOLD',[(r*cos(u),.71*r*sin(u),.024) for r,u in
                              ((.275,a),(.318,a),(.318,b),(.275,b))])
    box('Bollard','TRIM',-.42,.14,.164,.168,.16,.326)
    box('Cap','TAPE',-.42,.14,.344,.322,.19,.062)
    finish('mooring')
    box('Torch grip','TRIM',0,0,0,.06,.212,.062)
    box('Torch head','IRON',0,.102,0,.093,.068,.087)
    box('Glass','LAMP',0,.141,0,.08,.012,.071)
    finish('torch')
    box('Timber pile','WOOD',0,0,.63,.37,.368,2.77)
    box('Tide stain','RUST',0,0,.18,.385,.38,.318)
    box('Marker','STRIPE',0,0,1.791,.379,.377,.184)
    finish('pile')
    # A true opening in the lower deck. The ladder lies against the far
    # bulkhead and each foot has a separate tread on the way to the sill.
    left,right,near,far=.125,1.335,-.281,1.026
    for x0,x1,y0,y1 in ((-5,left,-4,2.62),(right,5,-4,2.62),
                         (left,right,-4,near),(left,right,far,2.62)):
        # Continue the square deck grid up to the cut-out. Only the
        # narrow grating in front and behind uses a different pitch.
        split=(3 if x1==left else 2) if x1-x0>2 else 1
        rows=4 if y1-y0>5 else 2
        if split>1:
            y0=y1-rows*(x1-x0)/split
        for i in range(split):
            for j in range(rows):
                u,v=(x1-x0)/split,(y1-y0)/rows
                deck('Non-slip plating','TREADPLATE' if split>1 else 'GRATE',
                     x0+i*u,x0+(i+1)*u,y0+j*v,y0+(j+1)*v)
    deck('Hold sole','RIVETS',left,right,near,far,-1.82)
    front('Hold lining','RIVETS',.73,far,-1.82,1.21,1.82)
    for s,x in ((1,left),(-1,right)):
        a,b=(near,far) if s==1 else (far,near)
        quad('Recess', 'RIVETS',[(x,a,-1.82),(x,b,-1.82),(x,b,0),(x,a,0)])
        strip('Coaming','STRIPE',x-.045*s,near,.006,.089,.034,far-near)
    for y in (near-.064,far):strip('Coaming','STRIPE',.73,y,.006,1.39,.039,.064)
    for k in range(5):
        # climbing faces stage left, the last step comes up flush at x=.125
        x=.23+.196*k
        box('Tread','GOLD',x,.35,-.035-.239*k,.195,.925,.068,front_skin='STRIPE')
    # The handrail is fitted to the underside of the cover. Closed, it
    # lies in the well. It rises clear of the ladder as the lid opens.
    for y in (.409,):
        for x in (.22,1.24):box('Rail upright','TAPE',x,y,-.08,.049,.046,.259,1)
        box('Guard rail','GOLD',.73,y,-.213,1.069,.049,.059,1)
    # Raised lid rotates about the back edge. Its underside is visible too.
    box('Hinged cover','RIVETS',.73,.373,.074,1.204,1.306,.061,1)
    box('Handle','GOLD',.311,.027,.128,.298,.053,.059,1)
    for j in range(-3,4):
        x=1.51*j
        front('Plating','RIVETS',x,2.62,0,1.51,3.56)
        front('Rib','IRON',x-.718,2.552,0,.087,3.56)
        strip('Lower rub rail','STRIPE',x,2.493,.186,1.51,.13)
    cabinet(-1.44,2.139,.86,1.043,1.233,'SWITCHBOARD','IRON')
    for x in (-1.06,1.1):
        box('Supply pipe','IRON',x,2.41,1.48,.066,.086,2.96)
        for z in (.43,1.64,2.61):box('Collar','GOLD',x,2.41,z,.087,.098,.041)
    box('Bulkhead door','WHEELDOOR',-.13,2.493,1.155,1.384,.137,2.31)
    front('Emergency notice','DOCKETS',1.821,2.529,1.25,.58,.705)
    for x in (-2.73,2.78):
        box('Vent','HATCHPLATE',x,2.49,1.22,.876,.2,1.8)
    box('Work light','LAMP',.47,2.242,2.518,1.18,.24,.124)
    strip('Header','STRIPE',0,2.316,2.68,5.55,.17,.273)
    for side in (-1,1):
        x=side*3.74
        a,b=(-4,2.62) if side<0 else (2.62,-4)
        for i in range(4):
            y,z=a+(b-a)*i/4,a+(b-a)*(i+1)/4
            quad('Return bulkhead','RIVETS',[(x,y,0),(x,z,0),(x,z,3.56),(x,y,3.56)])
        box('Drainpipe','IRON',side*3.53,1.77,1.72,.156,.169,3.44)
    quad('Deck overhead','RIVETS',[(-4,2.62,3.56),(4,2.62,3.56),(4,-4,3.56),(-4,-4,3.56)])
    finish('hold')

    # A parapet, not the bollards and steel handrail of the ferry pier.
    for i in range(-2,3):
        for j in range(4):
            deck('Roof tiles','SLABS',i*2-1,i*2+1,-4.8+2*j,-2.8+2*j)
    box('Parapet','PLASTER',0,3.08,.442,10,.205,.884)
    box('Coping','PIERSTONE',0,3.08,.924,10,.25,.083)
    for i in range(-3,4):front('Walk-up','WALKUP' if i%2 else 'ACWINDOW',i*2.2,6.8,-1.74,2.2,4.1)
    front('Shirts','LAUNDRY',-1.52,1.69,1.64,2.38,1.12,1)
    box('Laundry pole','IRON',-2.85,1.69,1.405,.056,.06,2.81)
    finish('roofline')
    room('PLASTER','SLABS')
    for x in (-2.64,-.87,.88,2.63):
        cabinet(x,1.73,.05,1.67,2.38,'TOOLS' if x<0 else 'GENSET','WOOD')
    worktop()
    cabinet(.44,1.14,.96,.842,.624,'TUNER','TRIM')
    finish('radioShop')
    room('RIVETS','TREADPLATE')
    for x in (-1.61,0,1.61):
        cabinet(x,1.926,0,1.57,2.51,'FREEZER' if x else 'HATCHPLATE','IRON',.2)
    cabinet(-.75,1.505,.874,.572,.884,'SWITCHBOARD','TEAL',.31)
    strip('Hazard','STRIPE',0,1.852,2.55,5.92,.16)
    finish('coldRoom')

    box('Phone body','TEAL',0,0,.097,.236,.165,.194,front_skin='DIAL')
    for x in (-.077,.077):box('Cradle','TRIM',x,0,.213,.048,.063,.046)
    finish('payphone')
    box('Handset','TRIM',0,0,0,.052,.227,.048)
    for y in (-.107,.107):box('Bakelite earpiece','BLACK',0,y,-.018,.066,.062,.075)
    finish('receiver')
    box('Tag','FORMICA',0,0,.022,.074,.115,.026)
    for i in (-1,1):box('Door key','GOLD',.021*i,.083,0,.017,.11,.013)
    finish('keychain')
    box('Taxi','RACER',0,0,.044,.218,.092,.067)
    box('Cab','WIND',.015,0,.102,.107,.086,.052)
    for x in (-.068,.068):
        for y in (-.049,.049):box('Wheel','TRIM',x,y,.025,.038,.015,.047,1)
    finish('toyCab')
    box('Player','WOOD',0,0,.086,.703,.45,.172)
    loft('Vinyl',1,'BLACK',[(.172,0,0,.197,.197),(.193,0,0,.197,.197)],10,True)
    deck('Label','FORMICA',-.06,.06,-.06,.06,.195,1)
    box('Pickup','IRON',.198,-.035,.23,.025,.32,.019)
    finish('recordDeck')
    for i in range(12):
        a,b=i*pi/6,(i+1)*pi/6
        p=[(r*cos(u),0,r*sin(u)) for r,u in ((.225,a),(.346,a),(.346,b),(.225,b))]
        quad('Lifebuoy','CAB' if i%3==0 else 'RACER',p)
    box('Wedding sash','FORMICA',0,-.043,-.32,.126,.035,.329)
    finish('weddingRing')
    loft('Soup bowl',0,'CAB',[(0,0,0,.076,.076),(.127,0,0,.152,.152)],8,True)
    deck('Soup','GOLD',-.09,.09,-.09,.09,.129)
    finish('soupBowl')
    cabinet(0,-.18,0,.627,.821,'FUSEBOARD','IRON')
    box('Breaker','GOLD',.112,-.247,.337,.105,.116,.228,1)
    finish('relayBox')
    box('Tripod','GOLD',0,0,.712,.057,.067,1.424)
    box('Lamp frame','TRIM',0,0,1.544,.533,.284,.332,front_skin='LAMP')
    finish('lampPost')
    box('Ice chest','FREEZER',0,0,.422,1.361,.805,.844,top_skin='SEAFOOD')
    finish('riceCart')
    box('Receipt','CAB',0,0,.011,.314,.233,.022,top_skin='DAMPFORM')
    box('Ink pad','RACER',-.087,0,.035,.112,.118,.026)
    box('Seal','WOOD',.066,0,.055,.09,.087,.066,1)
    loft('Seal handle',1,'RACER',[(.083,.066,0,.021,.021),(.155,.066,0,.043,.043)],7,True)
    finish('stampPad')
    for x in (-.29,.29): box('Battens','WOOD',x,0,.327,.079,.74,.654)
    box('Packing case','CRATE',0,0,.324,.655,.686,.648)
    finish('fender')
    box('Crossbar','IRON',0,0,.66,1.415,.19,.14)
    for i in (-1,1):box('Towing arm','STRIPE',i*.59,-.226,.43,.144,.709,.14)
    finish('towHook')
    box('Duffel','KITBAG',0,0,.236,.751,.413,.472)
    for i in (-1,1):box('Webbing','TRIM',.216*i,0,.242,.032,.43,.484)
    finish('luggage')
    box('Cassette','TRIM',0,0,.024,.217,.148,.048)
    deck('Label','WAYBILL',-.095,.095,-.063,.063,.049)
    for x in (-.04,.04):box('Hub','CAB',x,0,.05,.031,.031,.012)
    finish('reelTape')
    for s in (-1,1):
        box('Sandal sole','TRIM',s*.054,0,0,.093,.22,.026)
        box('Rubber strap','TEAL',s*.054,.031,.026,.099,.052,.046)
    finish('slippers')
    # The fake 371 passes the hanging repair sign. The next block turns
    # east at a staggered junction so its flats never read as a flat wall.
    for j in range(6):
        y=-3.8+j*2.9
        for side in (-1,1):
            k=(2*j+(1 if side>0 else 0))
            a,b=(y,y+2.9) if side<0 else (y+2.9,y)
            x=side*3.76
            shop=('TEAWINDOW','REPAIRSHOP','HERBS','ROLLER','ROAST','TAILOR')[k%6]
            wall=('PINKFLAT','WALKUP','MINTFLAT','ACWINDOW','DRYING','TENEMENT')[k%6]
            quad('Shop',shop,[(x,a,0),(x,b,0),(x,b,2.74),(x,a,2.74)])
            quad('Flats',wall,[(x,a,2.74),(x,b,2.74),(x,b,6.48),(x,a,6.48)])
            deck('Pavement','PAVERS',min(x,side*2.86),max(x,side*2.86),y,y+2.9,.125)
            cx=side*2.86
            quad('Kerb','PIERSTONE',[(cx,a,0),(cx,b,0),(cx,b,.125),(cx,a,.125)])
            deck('Carriageway','RAINROAD',min(0,cx),max(0,cx),y,y+2.9)
            deck('Yellow lines','GOLD',side*2.71-.046,side*2.71+.046,y,y+2.9,.014)
            if j in (2,4):
                bx=side*3.13
                quad('Canvas','AWNINGSTRIPE',[(bx,a,2.42),(bx,b,2.42),(x,b,2.75),(x,a,2.75)])
                quad('Valance','REDCANVAS',[(bx,a,2.23),(bx,b,2.23),(bx,b,2.42),(bx,a,2.42)])
        deck('Dashes','CAB',-.051,.051,y,y+1.58,.016)
    for j in range(4):
        for i in (-1,0,1):
            deck('Junction','RAINROAD',3.8*i-1.9,3.8*i+1.9,13.6+j*3.8,17.4+j*3.8)
    for i in range(6):
        deck('Crossing','CAB',-2.63+i*.94,-2.14+i*.94,11.07,12.62,.019)
    for side in (-1,1):
        box('Lamp standard','IRON',side*2.96,3.16,1.9,.081,.094,3.8)
        box('Sodium lamp','LAMP',side*2.96,3.16,3.82,.381,.444,.155)
        front('Corner shop','HERBS' if side>0 else 'REPAIRSHOP',side*5.56,17.61,0,5.72,3.31)
        for j in range(2):
            front('Corner flats','GALLERY' if side>0 else 'ESTATE',side*5.56,17.61,3.31+j*4.45,5.72,4.45)
        x=side*2.7
        a,b=(17.61,23.22) if side<0 else (23.22,17.61)
        for j in range(2):
            z=j*6.105
            quad('Corner return','RIBBON',[(x,a,z),(x,b,z),(x,b,z+6.105),(x,a,z+6.105)])
    for x,y,h,skin in ((-3.7,26.1,6,'GODOWN'),(2.36,28.4,7.5,'CURTAINWALL')):
        for j in range(2):front('Distant flats',skin,x,y,j*h,6.3,h)
    finish('busStreet')
    # A readable, two-sided light box suspended from a pair of red wires.
    for z in (2.47,3.52):
        box('Red cable','RACER',-.68,0,z,1.46,.04,.042)
    box('Enamel case','RACER',0,0,2.99,.705,.172,1.48)
    for side in (-1,1):
        x=.303*side
        corners=[(x,side*.09,2.34),(-x,side*.09,2.34),(-x,side*.09,3.64),(x,side*.09,3.64)]
        mesh('Repair sign',0,corners,[(0,1,2,3)],[('NEON',[(.261,.515),(.489,.515),(.489,.987),(.261,.987)])])
    finish('busSign')
    # Folded canopy with ferrule. Origin is the top of the handgrip.
    loft('Ferrule',0,'IRON',[(-.904,0,0,.007,.007),(-.737,0,0,.012,.012)],5,True)
    loft('Folded canopy',0,'DENIM',[(-.798,0,0,.018,.018),(-.455,0,0,.045,.045),
                                    (-.177,0,0,.064,.064)],8,True)
    loft('Tie',0,'BLACK',[(-.346,0,0,.057,.057),(-.315,0,0,.057,.057)],8,True)
    box('Grip','WOOD',0,0,-.053,.04,.04,.248)
    box('Crook','WOOD',0,.043,.076,.041,.116,.034)
    box('Hook','WOOD',0,.093,.046,.041,.031,.07)
    finish('wetUmbrella')
    # Tape transport on the dispatch counter. Pivots and the two spools
    # lie on the vertical cassette face, not on the lid of the player.
    box('Cassette case','TRIM',0,0,.123,.484,.237,.246,front_skin='TAPEUNIT')
    for i,x in enumerate((-.073,.073)):
        box('Spool','CAB',x,-.126,.161,.05,.007,.012,i+1)
        box('Hub','IRON',x,-.131,.161,.018,.006,.017,i+1)
    box('Play','TAPE',.058,-.045,.254,.044,.086,.018,3)
    box('Record','RACER',.119,-.045,.254,.044,.086,.018)
    finish('cassetteDeck')
    box('Seat','BEDCOVER',0,0,.435,.476,.447,.074)
    for x in (-.193,.193):
        for y in (-.174,.174):box('Leg','IRON',x,y,.202,.035,.035,.404)
    finish('wardStool')
    for j in range(6):
        a,b=j*pi/3,(j+1)*pi/3
        quad('Red rope','RACER',[(r*cos(u),0,r*sin(u)) for r,u in ((.05,a),(.073,a),(.073,b),(.05,b))])
    box('Tail','RACER',.013,0,-.09,.026,.021,.145)
    finish('redCord')
    box('Passenger gate','TEAL',0,0,.528,.74,.252,1.056,front_skin='DOCKETS')
    box('Coin slot','TRIM',0,0,1.076,.644,.186,.044)
    finish('turnstile')
    # Kei on the wheeled stretcher. His head stays on the pillow as the
    # shoulder end of the blanket rises a few millimetres with each breath.
    loft('Head',9,'HEAD',[(1.523,0,.037,.079,.093),(1.737,0,.01,.118,.118)],6)
    loft('Hair',9,'HAIR',[(1.705,0,0,.132,.145),(1.766,0,-.009,.135,.148),(1.817,0,-.01,.087,.109)],7,True)
    loft('Neck',9,'SKIN',[(1.426,0,0,.071,.071),(1.59,0,.008,.079,.077)],5)
    for obj in list(bpy.context.scene.objects):
        for vertex in obj.data.vertices:
            x,y,z=vertex.co
            vertex.co=(.951-z,-x,.915+y)
        obj['part']=0
        obj.data.update()
    box('Pillow','CAB',-.714,0,.761,.421,.434,.079)
    loft('Rescue blanket',1,'HARBOURCOAT',[(.756,-.21,0,.343,.239),(.924,-.22,0,.348,.243),
         (1.013,-.252,0,.254,.16)],8,True)
    # Elbow stays planted on the blanket. The hand and the paper share
    # the same pivot through the lift and release on the quay.
    box('Sleeve','HARBOURCOAT',-.312,-.105,1.034,.113,.228,.083,2)
    box('Cuff','STRIPE',-.312,-.015,1.034,.119,.056,.089,2)
    box('Fingers','SKIN',-.312,.062,1.034,.093,.121,.062,2)
    for side in (-1,1):
        for end in (-1,1):
            box('Castor','TRIM',.65*end,.194*side,.051,.118,.074,.102)
        box('Push bar','IRON',1.056,.28*side,.805,.041,.042,.295)
    box('Grip','TRIM',1.056,0,.951,.051,.617,.054)
    finish('casualty')
    # The same paper is passed between actors and the stretcher.
    box('Paper edge','CAB',0,0,0,.175,.219,.008,top_skin='DAMPFORM')
    finish('workSlip')
    box('Portable radio','TRIM',0,0,0,.28,.101,.223,front_skin='TAPEDECK')
    box('Aerial','IRON',-.11,0,.211,.012,.013,.2)
    box('Knob','IRON',.086,0,.126,.054,.05,.032)
    finish('portRadio')
    for side in (-1,1):
        box('Ladder stile','GOLD',.348*side,0,1.503,.061,.072,3.006)
        for z in (.29,2.65):box('Clamp','IRON',.348*side,.064,z,.105,.16,.072)
    for i in range(10):
        box('Rung','TAPE',0,0,.153+.293*i,.693,.069,.045)
    finish('dockLadder')
    box('Medic case','MEDBAG',0,0,.184,.468,.256,.368)
    box('Grip','TRIM',0,0,.39,.208,.053,.058)
    finish('medicCase')
    loft('Red tub',0,'RACER',[(0,0,0,.226,.226),(.497,0,0,.299,.299)],10,True)
    loft('Metal rim',0,'IRON',[(.478,0,0,.305,.305),(.501,0,0,.305,.305)],10,True)
    deck('Catch','SEAFOOD',-.197,.197,-.197,.197,.504)
    finish('fishTub')
    box('Takeaway box','CAB',0,0,0,.262,.178,.075)
    box('Wax lid','CAB',0,0,.044,.27,.19,.021)
    box('Rubber band','RACER',.064,0,.057,.009,.19,.009)
    deck('Kitchen slip','DAMPFORM',-.082,.04,-.072,.073,.059)
    finish('foodCarrier')
    # Right-hand drive. Local Y follows the vehicle. The instrument hood is
    # a solid with a printed front face, independent of the moving needle.
    box('Glovebox','TRIM',-.536,.929,.804,.636,.31,.416)
    box('Glovebox latch','IRON',-.516,.764,.866,.11,.024,.022)
    box('Centre stack','TRIM',-.028,.886,.814,.38,.297,.34,front_skin='STEREO')
    box('Fascia','TRIM',.51,.956,.777,.696,.361,.376)
    box('Padded crash rail','TYRE',0,1.086,1.012,1.72,.592,.065)
    box('Instrument hood','TRIM',.392,.868,1.014,.493,.25,.209,front_skin='DASH')
    box('Steering column','TRIM',.392,.623,.897,.102,.332,.109)
    box('Indicator stalk','IRON',.556,.551,.916,.253,.018,.021)
    box('Indicator tip','TRIM',.687,.551,.916,.047,.031,.033)
    box('Speed pointer','LAMP',.519,.738,1.032,.009,.006,.069,3)
    handwheel(.392,.93,.436,.47,.168,.198,24,'TYRE','TRIM')
    box('Wheel spoke','IRON',.392,.454,.93,.347,.022,.039,1)
    box('Wheel stem','TRIM',.392,.452,.834,.039,.027,.167,1)
    box('Horn pad','TYRE',.392,.427,.93,.149,.052,.103,1)
    box('Horn bar','IRON',.392,.398,.932,.063,.008,.012,1)
    for side in (-1,1):
        j=2 if side>0 else 0
        x=.392*side
        box('Seat pan','TRIM',x,.118,.564,.49,.472,.141,j,top_skin='DENIM')
        box('Seat back','TRIM',x,-.149,.923,.474,.129,.68,j,front_skin='DENIM')
        box('Head restraint','TRIM',x,-.153,1.388,.296,.129,.216,j)
        box('Seat runner','IRON',x,.1,.434,.282,.534,.103)
    box('Seat release','IRON',.644,.111,.548,.054,.18,.031,2)
    box('Gear lever','IRON',.02,.362,.665,.035,.034,.387)
    box('Gear knob','TRIM',.02,.36,.855,.072,.07,.073)
    finish('driverCab')
    # Interior-facing surfaces around a real aperture. Nothing is drawn over
    # the glazing, so the street, rain and traffic are visible at world depth.
    for tall in (False,True):
        h=2.041 if tall else 1.624
        y=1.38 if tall else .619
        z=1.633 if tall else .975
        deck('Footwell','CARPET',-.88,.88,-1.9,1.67,.346)
        quad('Headliner','KHAKI',[(-.792,y,h),(.792,y,h),(.792,-1.84,h),(-.792,-1.84,h)])
        box('Windscreen base','TYRE',0,(1.32+z)*.5,1.021,1.8,abs(z-1.32)+.11,.057)
        box('Windscreen top','TRIM',0,y,h-.029,1.517,.131,.094)
        box('Visor','TYRE',.362,y-.115,h-.054,.608,.113,.069)
        box('Mirror arm','IRON',0,y-.12,h-.109,.031,.043,.15)
        box('Dimming mirror','TRIM',0,y-.156,h-.187,.297,.048,.088,front_skin='IRON')
        for k in (-1,1):
            # The inboard edge of the pillar is the edge of the windscreen.
            pts=[(k*x,d,v) for x,d,v in ((.831,z,.991),(.896,z,.991),(.79,y,h),(.719,y,h))]
            quad('A post','TRIM',pts if k>0 else pts[::-1])
            pts=[(k*x,d,v) for x,d,v in ((.831,z,.991),(.719,y,h),(.737,y-.061,h),(.84,z-.074,.991))]
            quad('Pillar return','TYRE',pts if k>0 else pts[::-1])
        # Rear wall, inner arches and window reveals meet at the same seams.
        # The short door section follows the hinge, the fixed quarter does not.
        rear=-1.84
        sill=1.13 if tall else 1.015
        top=h-(.22 if tall else .135)
        w=.792
        for k in (-1,1):
            def sidewall(name,mat,a,b,low,high,joint=0):
                pts=[(k*w,a,low),(k*w,a,high),(k*w,b,high),(k*w,b,low)]
                quad(name,mat,pts if k>0 else pts[::-1],joint)
            hinge=.72
            sep=-.434
            part=5 if k<0 else 6
            sidewall('Inner quarter','TEAL' if tall else 'TRIM',rear,sep,.346,sill)
            sidewall('Door card','TRIM',sep,hinge,.346,sill,part)
            if z>hinge: sidewall('Kick panel','TRIM',hinge,z,.346,sill)
            sidewall('Cant rail','IRON',rear,y,top,h)
            sidewall('Rear jamb','TRIM',rear,-1.66,sill,top)
            sidewall('B pillar','TRIM',sep-.095,sep,sill,top)
            sidewall('Door sash','IRON',sep,sep+.047,sill,top,part)
            sidewall('Division bar','TRIM',hinge-.053,hinge,sill,top,part)
            sidewall('Window divider','TRIM',-1.14,-1.078,sill,top)
            box('Window ledge','TYRE',k*.764,(rear+sep)*.5,sill-.021,.068,sep-rear,.061)
            box('Door sill','TYRE',k*.764,(hinge+sep)*.5,sill-.021,.068,hinge-sep,.061,part)
            box('Door pull','IRON',k*.733,.251,.881,.056,.234,.031,part)
            box('Armrest','TYRE',k*.731,-.058,.747,.069,.475,.084,part)
            box('Window channel','TRIM',k*.757,(y+rear)*.5,h-.025,.083,y-rear,.096)
            # Only the frame of the quarter light is opaque from the driver's seat.
            if tall:
                sidewall('Quarter seal','TYRE',hinge,z,sill-.01,sill+.034)
                sidewall('Quarter header','TRIM',hinge,y,top-.035,top)
            if tall:
                box('Grab pole','TAPE',k*.661,-.576,1.218,.037,.039,1.569)
                box('Pole foot','TRIM',k*.661,-.576,.501,.069,.063,.21)
                box('Grab bar','TAPE',k*.59,-1.088,1.879,.032,1.402,.032)
            box('Wheel arch','TRIM',k*.632,-1.267,.539,.317,.953,.383)
            box('Seat cushion','DENIM',k*.36,-1.168,.697,.65,.571,.131)
            box('Bench back','TRIM',k*.36,-1.504,1.025,.65,.127,.721,
                front_skin='DENIM')
            box('Seat cap','TEAL',k*.36,-1.497,1.398,.671,.142,.068)
        def backwall(name,mat,a,b,l,u):
            quad(name,mat,[(b,rear,l),(a,rear,l),(a,rear,u),(b,rear,u)])
        backwall('Rear bulkhead','TEAL',-w,w,.346,sill)
        backwall('Rear header','IRON',-w,w,top,h)
        for a,b in ((-w,-.586),(-.027,.027),(.586,w)):
            backwall('Tailgate frame','TRIM',a,b,sill,top)
        for a,b in ((-.586,-.027),(.027,.586)):
            backwall('Heated rear glass','GLASS',a,b,sill,top)
        box('Ceiling rib','IRON',0,-.608,h-.032,1.486,.051,.063)
        box('Dome surround','TRIM',0,-.906,h-.042,.42,.219,.072)
        box('Dome light','LAMP',0,-.907,h-.091,.37,.147,.032)
        front('Toe board','TRIM',0,z-.043,.346,1.68,.659)
        finish('busLiner' if tall else 'carLiner')
    assert set(built)==set(SETS)
