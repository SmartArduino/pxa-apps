"""Street furniture, upstairs rooms and staircases. X east, Y north, Z above grade."""
from math import cos,sin,pi


def tree(group, x, z, h):
    # Stop the wood inside the first ring. Even on the steepest grade the
    # bole must not pierce a side of the crown or the flat upper cap.
    group.box("WOOD",x-.145,z-.145,0,.29,.29,h*.51,(15,8))
    rings=[]
    for radius,level in ((.68,.43),(1.59,.69),(.85,.95)):
        rings.append([(x+radius*cos(i*pi/3),z+radius*sin(i*pi/3),h*level) for i in range(6)])
    for low,high in zip(rings,rings[1:]):
        for i in range(6):
            k=(i+1)%6
            # The camera discards inward faces before depth testing. Preserve
            # each UV corner when correcting winding on both tapered bands.
            a = (i+.5)*pi/3
            group.polygon("LEAVES",(high[i],high[k],low[k],low[i]),
                          (23+i%3,12),(-7,-5), normal=(cos(a),sin(a),0))
    for i in range(1,5):
        group.polygon("LEAVES",(rings[-1][0],rings[-1][i],rings[-1][i+1]),(26,12))
        group.polygon("LEAVES",(rings[0][0],rings[0][i+1],rings[0][i]),(10,6))


def streetscape(city):
    # The printed face replaces the sheet metal on the outward side of the case.
    for x,z,side in [(-21.74,19.55,1),(-8.98,15.05,-1)]:
        m=city.group("02 Buildings","Vending machine "+str(side),25)
        m.box("IRON",min(x,x-side*.59),z,0,.59,.93,1.87,(13,12),
              skins={"east" if side==1 else "west":("SODA",(32,38))})
        m.finish()
    for i,(x,z,r) in enumerate([(-35,27.2,4.5),(39.85,29.78,5.1),(61.35,29.8,4.7)]):
        park=city.group("07 Hillside","Park trees "+str(i),39)
        tree(park,x,z,r)
        park.finish()
    for i,(x,z,w) in enumerate([(-39,27,4),(39,27.25,8)]):
        park=city.group("07 Hillside","Planter "+str(i),32)
        park.box("GRANITE",x,z,0,w,.75,.47,(21,12))
        for j in range(w//2):
            park.box("LEAVES",x+.08+j*2,z+.05,.47,1.9,.65,.46,(22,11))
        park.finish()
    park=city.group("07 Hillside","Seating",30)
    park.box("WOOD",-31.3,27,.38,1.8,.64,.13,(23,12),True)
    park.box("WOOD",-31.3,27,.51,1.8,.1,.48,(21,10))
    for x in (-31.16,-29.81):
        park.box("IRON",x,27.08,0,.16,.5,.39,(12,7))
    park.box("GRANITE",53,28.1,0,1,1,.78,(23,12))
    park.box("WOOD",53.43,28.53,.78,.14,.14,1.823,(23,12))
    park.floor("PARASOL",52.1,27.2,54.9,30,2.62,(22,14),(0,0,1,1),flags=1)
    park.finish()
    for i,(x,z,h) in enumerate([(54,48,0),(60.1,49,0),(54,48,2.41)]):
        cargo=city.group("05 Port","East freight stack "+str(i),52)
        cargo.box("RUST" if i%2==0 else "SHUTBLUE",x,z,h,6,2.4,2.4,(20,13),
                  skins={"west":("CONTAINER",(25,14))})
        cargo.finish()
    # Concrete face beneath the east quay. Sea level stays at its original datum.
    q=city.group("05 Port","Hill seawall",78)
    for x,X,a,b in [(28,36,0,1.6),(36,56,1.6,1.6),(56,75,1.6,1.6)]:
        q.polygon("CEM",((x,56,a),(X,56,b),(X,56,-.6),(x,56,-.6)),(19,12),flags=1,
                  uv=((0,0),((X-x)/4,0),((X-x)/4,1),(0,1)))
    q.finish()


def loft(city,i,bounds):
    west,south,edge,north,toe,a,b,rise=bounds
    room=city.group("03 Interiors",f"Inside{i} stair hall",21)
    # The stairs replace the low solid wall at the open landing.
    for z,Z in [(south,a),(b,north)]:
        if Z-z>.01:
            room.wall("JADE" if i else "LIMEWALL",edge,z,edge,Z,0,rise,(22,17),(1,1))
            room.wall("IRON",edge,z,edge,Z,rise+.72,rise+.81,(21,15),(1,1),flags=1)
            for j in range(4):
                p=z+(Z-z-.055)*j/3
                room.box("IRON",edge-.065,p,rise,.065,.055,.72,(16,13))
    room.floor("CARPET" if i else "PARQUET",west,south,edge,north,rise,(24,21),(0,0,1,1))
    count=16
    for j in range(count):
        x=toe+(edge-toe)*j/count
        X=toe+(edge-toe)*(j+1)/count
        y=rise*(j+1)/count
        room.floor("PARQUET" if i else "STEPS",X,a,x,b,y,(26,19),(0,0,1,1))
        room.wall("CAUTION" if j in (0,15) else "WOOD",x,a,x,b,y-rise/count,y,(18,16),(1,1))
    openZ=b if i else a
    room.polygon("PLASTER",((toe,openZ,0),(edge,openZ,0),(edge,openZ,rise)),
                 (16,12),flags=1)
    for y in (0,.77):
        room.polygon("IRON",((toe,openZ,y+.12),(edge,openZ,rise+y+.12),
                            (edge,openZ,rise+y),(toe,openZ,y)),(17,14),flags=1)
    for j in range(5):
        x=toe+(edge-toe)*j/4
        room.box("IRON",x-.035,openZ-.035,rise*j/4,.07,.07,.82,(20,13))
    # Ground-floor lockers, panels, painted walls, clocks and illuminated glass.
    if i:
        room.box("BOOTH",12,-35.45,0,2.5,.85,.92,(26,19),skins={"top":("WOOD",(29,24))})
        room.wall("REPAIRSHOP",11.53,-34.455,14.93,-34.455,.94,3.07,(26,25),(1,1))
        room.box("IRON",7.45,-35.31,rise,.67,.81,1.78,(12,11),skins={"east":("ARCADE",(33,42))})
        room.wall("POSTERS",5.44,-40.3,5.44,-37.76,rise+.3,rise+2.45,(24,22),(1,1))
        room.wall("BAR",5.44,-37.7,5.44,-34.51,rise+.15,rise+2.5,(26,27),(1,1))
    else:
        room.box("CRATE",-29.8,49.43,0,2, .92,1.2,(20,16))
        room.box("CRATE",-29.8,49.43,1.2,1,.92,.95,(23,16))
        room.box("WOOD",-40.85,41.05,rise,2.2,.71,.87,(22,16))
        room.wall("BOARD",-38.6,40.58,-40.94,40.58,rise+1.0,rise+2.28,(29,26),(1,1))
        room.wall("BLINDS",-42.43,43.35,-42.43,47.91,rise+.69,rise+2.51,(25,17),(1,1))
    room.wall("SWITCH",edge+.04,(-40 if i else 46.75),edge+.04,(-39.2 if i else 47.55),1.02,1.96,(26,22),(1,1))
    room.finish()
