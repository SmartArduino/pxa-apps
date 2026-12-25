"""Build the road fleet and the matching far meshes in Blender background mode.

blender -b --factory-startup --python-exit-code 1 --python tools/build_fleet.py
"""

from dataclasses import dataclass
from math import cos, pi, sin
from pathlib import Path
import sys

import bpy
from mathutils import Matrix, Vector


sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
from build_coupe import MeshBuilder, UV_FULL


ART = Path(__file__).resolve().parents[1] / "art"
TAIL, NOSE = -2.005, 2.075
HINGE_X, HINGE_Y, HINGE_Z = .842, .720, .720
FRONT_AXLE, REAR_AXLE = 1.237, -1.238
FRONT_TRACK, REAR_TRACK = .7325, .730
WHEEL_HEIGHT = .3075

COLORS = {
    "STENCIL": (.8,.8,.8), "POST": (.3,.3,.3), "GOLD": (0.75, .39, .037), "TAXIDOOR": (.78, .43, .058), "VANDOOR": (.55, .52, .47),
    "TEAL": (.044, .133, .103), "TRUCKFRONT": (.48, .48, .42), "VANBACK": (.63, .60, .49),
    "TAILGATE": (.058, .143, .109), "BED": (.054, .055, .05), "BLUE": (.082, .168, .27),
    "CAB": (.65, .63, .53), "GLASS": (.042, .071, .081), "LAMP": (.80, .58, .17),
    "TRIM": (.055, .054, .051), "TYRE": (.032, .032, .030), "RIM": (.19, .195, .19),
    "NOSE": (.44, .42, .36), "REAR": (.43, .075, .039),
}


from atlas import cells
COLORS.update({k:(.31,.32,.35) for k,v in cells.items() if v[0]=="MOTOR"})


@dataclass(frozen=True)
class Vehicle:
    name: str
    paint: str
    door_paint: str
    nose: str
    tail: str
    back: float
    windscreen: float
    door_back: float
    roof_back: tuple
    roof_front: tuple
    door_top_back: float
    door_top_front: float
    belt: tuple


# Original period silhouettes. Keep the shared running gear for traffic,
# but set glazing, bonnet, boot and cab breakpoints per body style.
FLEET = (
    Vehicle("taxi", "GOLD", "TAXIDOOR", "NOSE", "REAR", -1.427, .817, -.208,
            (-.916, .694, 1.416), (.340, .681, 1.419), -.192, .248,
            ((TAIL,.794),(-1.865,.862),(-1.427,.891),(.817,.850),(1.850,.770),(NOSE,.705))),
    Vehicle("van", "VANDOOR", "VANDOOR", "TRUCKFRONT", "VANBACK", -1.953, 1.894, -.134,
            (-1.843,.760,1.873),(1.308,.710,1.844),-.142,.704,
            ((TAIL,.925),(-1.953,.980),(-1.865,.984),(1.894,1.021),(NOSE,.923))),
    Vehicle("pickup", "TEAL", "TEAL", "TRUCKFRONT", "TAILGATE", -.735, .824, -.735,
            (-.650,.700,1.542),(.405,.676,1.525),-.650,.322,
            ((TAIL,.870),(-1.865,.923),(-.735,.923),(.824,.905),(NOSE,.805))),
    Vehicle("hatch","IVORY","CITYDOOR","CITYNOSE","CITYBACK",-1.865,.866,-.217,
            (-1.412,.668,1.357),(.365,.641,1.373),-.166,.267,
            ((TAIL,.781),(-1.865,.867),(.866,.810),(NOSE,.654))),
    Vehicle("wagon","WAGONDOOR","WAGONDOOR","WAGONNOSE","WAGONBACK",-1.959,.866,-.218,
            (-1.526,.698,1.421),(.322,.652,1.407),-.185,.235,
            ((TAIL,.827),(-1.959,.864),(-1.865,.874),(.866,.845),(NOSE,.708))),
    Vehicle("shuttle","BUSSIDE","BUSSIDE","BUSNOSE","BUSBACK",-1.970,1.887,-.181,
            (-1.865,.771,2.070),(1.497,.760,2.070),-.182,.711,
            ((TAIL,1.03),(-1.970,1.111),(-1.865,1.111),(1.887,1.111),(NOSE,1.011))),
    Vehicle("lorry","IVORY","CITYDOOR","LORRYNOSE","LORRYBACK",-.134,1.944,-.134,
            (-.124,.765,1.948),(1.677,.756,1.935),-.124,.714,
            ((TAIL,.825),(-1.865,.883),(-.134,1.100),(1.944,1.117),(NOSE,.967))),
)

WIDTH = ((TAIL, .765), (-1.865, .845), (.720, HINGE_X), (1.850, .845), (NOSE, .760))
ROCKER = .218
WHEEL_OPENINGS = {
    REAR_AXLE: ((-.378, ROCKER), (-.302, .552), (0, .689), (.302, .552), (.378, ROCKER)),
    FRONT_AXLE: ((-.371, ROCKER), (-.346, .435), (-.231, .586), (0, .670),
                 (.231, .586), (.346, .435), (.371, ROCKER)),
}


def interp(stations, y):
    for (a, v), (b, w) in zip(stations, stations[1:]):
        if y <= b:
            return v + (w - v) * (y - a) / (b - a)
    return stations[-1][1]


def center_origin(obj, pivot):
    obj.data.transform(Matrix.Translation(-Vector(pivot)))
    obj.location = pivot


def uv_region(a, b, c, d):
    return ((a, b), (c, b), (c, d), (a, d))


def mesh_face(mesh, name, points, outward, uv=UV_FULL, solid=False):
    if name == "VANDOOR" and solid:
        # Sample the shaded ivory strip, keeping the graphic on the door sill.
        bottom = min(v for _, v in uv)
        height = max(v for _, v in uv) - bottom
        uv = tuple((.11 + .74 * u, .414 + .032 * (v - bottom) / height) for u, v in uv)
    if name == "WAGONDOOR" and solid:
        uv = tuple((.06+.61*u,.26+.51*v) for u,v in uv)
    if name == "TEAL" and solid:
        # Keep a full texel across even the short tail and wheel-arch panels.
        start = min(u for u, _ in uv)
        span = max(u for u, _ in uv) - start
        uv = tuple((.43 + .14 * (u - start) / span, .82 + .14 * v) for u, v in uv)
    mesh.face(points, name, outward, uv)


def side_point(vehicle, y, side, z=None):
    return side * interp(WIDTH, y), y, interp(vehicle.belt, y) if z is None else z


def sill_height(y):
    for axle, profile in WHEEL_OPENINGS.items():
        offset = y - axle
        if profile[0][0] < offset < profile[-1][0]:
            return interp(profile, offset)
    return ROCKER


DOOR_SILL = .300
BED_INNER, BED_WIDTH = -1.894, .590


def quarter_sections(v):
    # Pair each roof post with its real position on the curved belt line.
    if v.back == v.door_back:
        return []
    if v.name == "taxi":
        return [(v.back,v.roof_back[0]),(-.936,-.661),(v.door_back,v.door_top_back)]
    if v.name == "wagon":
        return [(v.back, v.roof_back[0]), (-.936,-.957), (v.door_back,v.door_top_back)]
    count = {"shuttle": 3, "van": 2}.get(v.name, 1)
    def divide(a, b, i):
        return round(a + (b - a) * i / count, 6)
    # Reuse arch stations for the steel posts. Splitting a return again
    # would add extra triangles all the way down the inside of the well.
    def post(i):
        y = divide(v.back, v.door_back, i)
        if 0 < i < count:
            return min((round(REAR_AXLE + dx, 6) for dx, _ in WHEEL_OPENINGS[REAR_AXLE]),
                       key=lambda p: abs(y - p))
        return y
    return [(post(i), divide(v.roof_back[0], v.door_top_back, i)) for i in range(count + 1)]


def body_stations(v):
    stations = {y for y, _ in WIDTH + v.belt}
    stations.update(round(axle + offset, 6) for axle, arch in WHEEL_OPENINGS.items() for offset, _ in arch)
    stations.update((v.back, v.windscreen, v.door_back, HINGE_Y))
    stations.update(y for y, _ in quarter_sections(v))
    if v.name == "pickup":
        stations.add(BED_INNER)
    return sorted(stations)


def cap(mesh, vehicle, rear, front, material):
    if front <= rear:
        return
    positions = [y for y in body_stations(vehicle) if rear <= y <= front]
    for a, b in zip(positions, positions[1:]):
        points = (side_point(vehicle, a, -1), side_point(vehicle, a, 1),
                  side_point(vehicle, b, 1), side_point(vehicle, b, -1))
        uv = uv_region(0, (a - rear) / (front - rear), 1, (b - rear) / (front - rear))
        mesh_face(mesh, material, points, (0, 0, 1), uv, solid=True)


def glazed(mesh, boundary, outward, border=.043, pane="GLASS", sill=(), frame=None):
    """Weld the four seals to the inset pane without overlapping its surface."""
    a, b, c, d = map(Vector, boundary)

    def at(u, v):
        return tuple(a.lerp(b, u).lerp(d.lerp(c, u), v))

    # A post has a physical width, even on a tiny vent window. A broad
    # body-coloured rear sail and a narrow black B post read differently.
    left, right, lower, upper = (border,)*4 if isinstance(border,float) else border
    def rebate(u,v):
        # Sink the aperture into its frame, with a wider ledge at the sill.
        # Keep trim and glass welded even on a side door swung fully open.
        x,y,z = at(u,v)
        return x-outward[0]*(.020-.009*v), y-outward[1]*.008, z
    inside = (rebate(left,lower),rebate(1-right,lower),
              rebate(1-right,1-upper),rebate(left,1-upper))
    for i in range(4):
        n = (i + 1) % 4
        if i == 0 and sill:
            # Match every fender segment without cutting the pane or doubling
            # its edges. The inner side of this fan is one continuous edge.
            points = [boundary[0], *sill, boundary[1]]
            for p, q in zip(points, points[1:]):
                mesh.face((p, q, inside[0]), "TRIM", outward, UV_FULL[:3])
            mesh.face((boundary[1], inside[1], inside[0]), "TRIM", outward, UV_FULL[:3])
        else:
            mesh.face((boundary[i], boundary[n], inside[n], inside[i]), frame[i] if frame else "TRIM", outward)
    mesh.face(inside, pane, outward)
    return inside


# A short return wraps the rubber rub strip around the wing. The lip
# leads the grille, and the lower valance rolls back under the car.
BUMPER = (.316, .350, .421, .449)


def front_panel(vehicle, ends):
    def line(side, rear):
        y = max(vehicle.windscreen, 1.85) if rear else NOSE
        return [side_point(vehicle,y,side,z) for z in (ROCKER,*BUMPER,None)]
    for side in (-1,1):
        a,b=line(side,True),line(side,False)
        for i,mat in enumerate(("POST","TRIM","TRIM","CAB",vehicle.paint)):
            ends.face((a[i],b[i],b[i+1],a[i+1]),mat,(side,0,0))
    a,b=line(1,False),line(-1,False)
    for i,mat in enumerate(("TRIM","TRIM","TRIM","CAB",vehicle.nose)):
        ends.face((a[i],b[i],b[i+1],a[i+1]),mat,(0,1,0))


def body_shell(vehicle):
    body = MeshBuilder("01 Body shell")
    ends = MeshBuilder("02 Front and rear panels")
    stations = body_stations(vehicle)
    for y, Y in zip(stations, stations[1:]):
        if Y==NOSE:
            front_panel(vehicle,ends)
            continue
        center = (y + Y) / 2
        door = vehicle.door_back < center < HINGE_Y
        low, high = sill_height(y), sill_height(Y)
        for side in (-1, 1):
            a, b = side_point(vehicle, y, side, low), side_point(vehicle, Y, side, high)
            panel_z = DOOR_SILL
            c, d = (side_point(vehicle, Y, side, panel_z if door else None),
                    side_point(vehicle, y, side, panel_z if door else None))
            # The sill stays on the body when the door opens. Only the
            # recessed jambs and inner liner are black rubber.
            material = vehicle.paint
            def panel_uv(p):
                u = (p[1] - TAIL) / (NOSE - TAIL)
                return (u if side > 0 else 1 - u, (p[2] - ROCKER) / max(.75, max(z for _,z in vehicle.belt) - ROCKER))
            # A short rocker and split bumper meet tall fender faces. Cut the
            # vertical edge on their exact vertices, keeping the UV projection.
            def panel(points):
                mesh_face(body, material, points, (side, 0, 0),
                          tuple(panel_uv(p) for p in points), solid=True)

            for station in (y, Y) if not door else ():
                cuts = []
                if station == TAIL:
                    cuts.append(.408)
                elif station == max(vehicle.windscreen,1.85):
                    cuts.extend(BUMPER)
                elif station in (vehicle.door_back, HINGE_Y):
                    cuts.append(DOOR_SILL)
                    if vehicle.name == "van":
                        cuts.append(DOOR_SILL + .22 * (interp(vehicle.belt, station) - DOOR_SILL))
                for z in cuts:
                    point = side_point(vehicle, station, side, z)
                    panel((a, b, point))
                    if station == y:
                        a = point
                    else:
                        b = point
            panel((a, b, c, d))
            # Close the entire wheel well. Split at every sill station so
            # panels and returns share vertices, also beside the front door.
            if max(low,high) > ROCKER + .001:
                a, b = side_point(vehicle, y, side, low), side_point(vehicle, Y, side, high)
                ia, ib = (side*.590,y,low), (side*.590,Y,high)
                body.face((a,b,ib,ia), "TYRE", (0,0,-1))
                body.face((ia,ib,(side*.590,Y,.164),(side*.590,y,.164)), "TYRE", (side,0,0))
    if vehicle.name != "pickup":
        cap(body, vehicle, TAIL, vehicle.back, vehicle.paint)
    cap(body, vehicle, vehicle.windscreen, NOSE, vehicle.paint)
    floor_rear = max(vehicle.back, REAR_AXLE + WHEEL_OPENINGS[REAR_AXLE][-1][0] + .03)
    body.face(((-.828, floor_rear, .270), (.828, floor_rear, .270),
               (.828, HINGE_Y, .270), (-.828, HINGE_Y, .270)), "TRIM", (0, 0, 1))

    for y, direction, tile in ((TAIL, -1, vehicle.tail),):
        width = interp(WIDTH, y)
        top = interp(vehicle.belt, y)
        left, right = (width, -width) if direction > 0 else (-width, width)
        ends.face(((left, y, .218), (right, y, .218), (right, y, .408), (left, y, .408)), "TRIM", (0, direction, 0))
        if vehicle.name in ("van","lorry") and direction < 0:
            tile = "BLUE" if vehicle.name=="van" else "LORRYBACK"
        if vehicle.name == "pickup" and direction < 0:
            # Continue the two inner bed rails onto the tailgate's upper edge.
            l, r = (left, y, .408), (right, y, .408)
            u = (width - BED_WIDTH) / (2 * width)
            il, ir = (-BED_WIDTH, y, top), (BED_WIDTH, y, top)
            ends.face((l, il, (left, y, top)), tile, (0, -1, 0), ((0,0), (u,1), (0,1)))
            ends.face((l, r, ir, il), tile, (0, -1, 0), ((0,0), (1,0), (1-u,1), (u,1)))
            ends.face((r, (right, y, top), ir), tile, (0, -1, 0), ((1,0), (1,1), (1-u,1)))
        else:
            ends.face(((left, y, .408), (right, y, .408), (right, y, top), (left, y, top)), tile, (0, direction, 0))
    return body, ends


def cap_paint(v):
    return "CAB" if v.name == "taxi" else "POST"


def cabin(mesh, vehicle):
    ry, rx, rz = vehicle.roof_back
    fy, fx, fz = vehicle.roof_front
    def rail(y, side):
        t = (y - ry) / (fy - ry)
        return side * (rx + (fx - rx) * t), y, rz + (fz - rz) * t

    sections = quarter_sections(vehicle)
    stations = body_stations(vehicle)
    roof_edges = sorted({ry, fy, vehicle.door_top_back, vehicle.door_top_front, *(r for _, r in sections)})
    for a, b in zip(roof_edges, roof_edges[1:]):
        uv = uv_region(0, (a - ry) / (fy - ry), 1, (b - ry) / (fy - ry))
        def crown(y,s):
            x,_,z=rail(y,s)
            return (x-.056*s, y, z+.036)
        color = cap_paint(vehicle)
        mesh_face(mesh, color, (crown(a,-1), crown(a,1), crown(b,1), crown(b,-1)),
                  (0,0,1), uv, solid=True)
        for side in (-1,1):
            mesh.face((rail(a,side),rail(b,side),crown(b,side),crown(a,side)),color,(side,0,1))
    for y, direction in ((ry,-1),(fy,1)):
        mesh.face((rail(y,-1),rail(y,1),crown(y,1),crown(y,-1)),color,(0,direction,1))

    front = vehicle.windscreen
    glazed(mesh, (side_point(vehicle, front, 1), side_point(vehicle, front, -1),
                  rail(fy, -1), rail(fy, 1)), (0, 1, 0),(.036,.036,.047,.058),pane="WIPERS")
    rear = vehicle.back
    rear_panel = (side_point(vehicle, rear, -1), side_point(vehicle, rear, 1), rail(ry, 1), rail(ry, -1))
    if vehicle.name == "lorry":
        mesh_face(mesh, "VANBACK", rear_panel, (0, -1, 0))
    else:
        corners = [(x, rear, interp(vehicle.belt, rear)) for x in (-BED_WIDTH, BED_WIDTH)]
        glazed(mesh, rear_panel, (0, -1, 0), sill=corners if vehicle.name == "pickup" else ())
    for side in (-1, 1):
        def fixed_pane(y0, y1, top0, top1, first=False, ahead=False):
            boundary = (side_point(vehicle, y0, side), side_point(vehicle, y1, side),
                        rail(top1, side), rail(top0, side))
            sill = [side_point(vehicle, y, side) for y in stations if y0 < y < y1]
            tall=vehicle.name in ("van","lorry","shuttle")
            if ahead and not tall:
                # The short metal sail between door and front screen doubles
                # as the mirror mount. No pinched sliver of dark vent glass.
                for foot in sill:
                    mesh.face((boundary[0],foot,boundary[3]),color,(side,0,0),UV_FULL[:3])
                    boundary=(foot,*boundary[1:])
                mesh.face(boundary,color,(side,0,0))
                return
            strip = {"taxi":.368,"hatch":.132,"wagon":.170,"van":.112}.get(vehicle.name,.078)
            post=.028 if vehicle.name=="taxi" else .043
            inset = (strip if first else post, .085 if ahead else post,
                     .052 if tall else .062, .094 if tall else .075)
            frame=("TRIM", color if ahead else "TRIM","TRIM",color if first else "TRIM")
            glazed(mesh, boundary,(side,0,0),inset,sill=sill,frame=frame)
        for i, ((y0,r0),(y1,r1)) in enumerate(zip(sections,sections[1:])):
            fixed_pane(y0,y1,r0,r1,first=i==0)
        if front > HINGE_Y:
            fixed_pane(HINGE_Y,front,vehicle.door_top_front,fy,ahead=True)
    return rail


def door_mesh(vehicle, rail, side):
    door = MeshBuilder("Left door" if side < 0 else "Right door")
    rear = vehicle.door_back
    # Keep distinct hinge weights but share every closed contour vertex.
    # A physical offset here leaves a bright slit on the far side of the car.
    exterior = (side_point(vehicle, rear, side, DOOR_SILL),
                side_point(vehicle, HINGE_Y, side, DOOR_SILL),
                side_point(vehicle, HINGE_Y, side), side_point(vehicle, rear, side))
    door_uv = UV_FULL if side > 0 else ((1, 0), (0, 0), (0, 1), (1, 1))
    if vehicle.name == "taxi":
        # Replace the centre of the skin with the lettering island. Each
        # edge is shared, including in an open door. No overlapping decal.
        a,b,c,d=map(Vector,exterior)
        def hit(u,v): return tuple(a.lerp(b,u).lerp(d.lerp(c,u),v))
        panel=[hit(.287,.333),hit(.707,.333),hit(.707,.778),hit(.287,.778)]
        for i in range(4):
            j=(i+1)%4
            door.face((exterior[i],exterior[j],panel[j],panel[i]),vehicle.door_paint,(side,0,0))
        u,v=(20.6,40.4) if side>0 else (40.4,20.6)
        door.face(panel,"STENCIL",(side,0,0),uv_region(u/72,9.6/72,v/72,25.2/72))
    elif vehicle.name == "van":
        a, b, c, d = map(Vector, exterior)
        split = tuple(a.lerp(d, .22)), tuple(b.lerp(c, .22))
        stripe_uv = tuple((.1 + .8 * u, .043 + .151 * v) for u, v in door_uv)
        mesh_face(door, vehicle.door_paint, (exterior[0], exterior[1], split[1], split[0]),
                  (side, 0, 0), stripe_uv)
        mesh_face(door, vehicle.door_paint, (split[0], split[1], exterior[2], exterior[3]),
                  (side, 0, 0), door_uv, solid=True)
    else:
        mesh_face(door, vehicle.door_paint, exterior, (side, 0, 0), door_uv)
    interior = tuple((x - side * .026, y, z) for x, y, z in exterior)
    door.face(interior, "TRIM", (-side, 0, 0))
    for i, n, normal in ((0, 1, (0, 0, -1)), (1, 2, (0, 1, 0)), (2, 3, (0, 0, 1)), (3, 0, (0, -1, 0))):
        if vehicle.name == "van" and i in (1, 3):
            p = split[1 if i == 1 else 0]
            door.face((exterior[i], p, interior[i]), "TRIM", normal, UV_FULL[:3])
            door.face((p, exterior[n], interior[n], interior[i]), "TRIM", normal)
        else:
            door.face((exterior[i], exterior[n], interior[n], interior[i]), "TRIM", normal)

    # The renderer already shades both sides of an open door. A second
    # offset pane would protrude through the gasket at grazing angles.
    glazed(door, (exterior[3], exterior[2], rail(vehicle.door_top_front, side),
                  rail(vehicle.door_top_back, side)), (side, 0, 0), (.044,.051,.060,.072))

    # A tapered, closed mirror pod. It rotates with the door, showing
    # a silver face towards the driver and dark housing from the street.
    if vehicle.name not in ("taxi","van","lorry","shuttle"):
        mirror(door,side,HINGE_Y-.149,exterior[2][2]+.045)
    return door


def mirror(mesh, side, y, z, tall=False, chrome=False):
    length, height = (.212,.213) if tall else (.191,.096)
    inner, outer = .790,.790+length
    if chrome: inner,outer,height=.788,.942,.079
    base=[(side*inner,y-.047,z), (side*outer,y-.074,z+.013),
          (side*(outer-.018),y+.021,z+.021), (side*inner,y+.057,z)]
    high=[(x-side*.009,Y-.021,Z+height) for x,Y,Z in base]
    for i, n in enumerate(((0,-1,0),(side,0,0),(0,1,0),(-side,0,0))):
        j=(i+1)%4
        mesh.face((base[i],base[j],high[j],high[i]),"CAB" if chrome or i==0 else "TRIM",n)
    mesh.face(base,"TRIM",(0,0,-1))
    mesh.face(high,"CAB" if chrome else "TRIM",(0,0,1))


def taxi_sign(mesh):
    z = 1.449
    base = ((-.267, -.183, z), (.267, -.183, z), (.267, .021, z), (-.267, .021, z))
    top = ((-.229, -.161, z + .132), (.229, -.161, z + .132),
           (.229, .001, z + .132), (-.229, .001, z + .132))
    for i, normal in enumerate(((0, -1, 0), (1, 0, 0), (0, 1, 0), (-1, 0, 0))):
        j = (i + 1) % 4
        mesh.face((base[i],base[j],top[j],top[i]),"STENCIL",normal,
                  uv_region(19.6/72,.6/72,41.4/72,8.6/72) if i in (0,2) else
                  uv_region(19.6/72,.6/72,21.4/72,8.6/72))
    mesh.face(top,"STENCIL",(0,0,1),uv_region(19.6/72,.6/72,21.4/72,8.6/72))


def cargo_box(mesh):
    y, Y = -2.002, -.154
    w, W, floor, crown, rim = (.841,.817,.803,2.344,2.274)
    for side in (-1, 1):
        uv = UV_FULL if side > 0 else ((1, 0), (0, 0), (0, 1), (1, 1))
        mesh_face(mesh, "LORRYSIDE", ((side * w, y, floor), (side * w, Y, floor),
                                    (side * w, Y, rim), (side * w, y, rim)), (side, 0, 0), uv, solid=True)
        mesh.face(((side * w, y, rim), (side * w, Y, rim), (side * W, Y, crown), (side * W, y, crown)), "CAB", (side, 0, 1))
    mesh.face(((-w, y, floor), (w, y, floor), (w, Y, floor), (-w, Y, floor)), "TRIM", (0, 0, -1))
    mesh_face(mesh, "VANDOOR", ((-W, y, crown), (W, y, crown), (W, Y, crown), (-W, Y, crown)), (0, 0, 1), solid=True)
    mesh.face(((-w, y, floor), (w, y, floor), (w, y, rim), (-w, y, rim)), "LORRYBACK", (0, -1, 0))
    mesh.face(((-w, y, rim), (w, y, rim), (W, y, crown), (-W, y, crown)), "CAB", (0, -1, 0))
    mesh.face(((-w, Y, floor), (w, Y, floor), (w, Y, rim), (-w, Y, rim)), "CAB", (0, 1, 0))
    mesh.face(((-w, Y, rim), (w, Y, rim), (W, Y, crown), (-W, Y, crown)), "CAB", (0, 1, 0))


def pickup_bed(mesh, vehicle):
    # Leave room for the rear tires beneath the interior bed side panels.
    ya, yb, width, bottom = BED_INNER, vehicle.back, BED_WIDTH, .551
    mesh.face(((-width, ya, bottom), (width, ya, bottom), (width, yb, bottom), (-width, yb, bottom)),
              "BED", (0, 0, 1))
    for side in (-1, 1):
        positions = [y for y in body_stations(vehicle) if TAIL <= y <= yb]
        rim = [(side * width, y, interp(vehicle.belt, y)) for y in positions if y >= ya]
        p, q = (side * width, ya, bottom), (side * width, yb, bottom)
        mesh.face((p, q, rim[-1]), "BED", (-side, 0, 0), UV_FULL[:3])
        for a, b in zip(rim, rim[1:]):
            u = (a[1] - ya) / (yb - ya)
            v = (b[1] - ya) / (yb - ya)
            mesh.face((p, b, a), "BED", (-side, 0, 0), ((0,0), (v,1), (u,1)))
        for y, Y in zip(positions, positions[1:]):
            lower, upper = interp(vehicle.belt, y), interp(vehicle.belt, Y)
            mesh_face(mesh, vehicle.paint, (side_point(vehicle, y, side), side_point(vehicle, Y, side),
                                            (side * width, Y, upper), (side * width, y, lower)), (0, 0, 1), solid=True)
    a, b = interp(vehicle.belt, ya), interp(vehicle.belt, yb)
    mesh.face(((-width, ya, bottom), (width, ya, bottom), (width, ya, a), (-width, ya, a)), "BED", (0, 1, 0))
    mesh.face(((-width, yb, bottom), (width, yb, bottom), (width, yb, b), (-width, yb, b)), "BED", (0, -1, 0))
    mesh_face(mesh, vehicle.paint, ((-width, TAIL, interp(vehicle.belt, TAIL)), (width, TAIL, interp(vehicle.belt, TAIL)),
                                    (width, ya, a), (-width, ya, a)), (0, 0, 1), solid=True)


def wheel_mesh(side, front, steel):
    name = ("Front" if front else "Rear") + (" left wheel" if side < 0 else " right wheel")
    wheel = MeshBuilder(name)
    half_track, axle = (FRONT_TRACK, FRONT_AXLE) if front else (REAR_TRACK, REAR_AXLE)
    radius = WHEEL_HEIGHT
    from build_coupe import cap
    count=16
    profile = [(cos(2*pi*i/count),sin(2*pi*i/count)) for i in range(count)]
    inner = [(side*(half_track-.096),axle+radius*u,WHEEL_HEIGHT+radius*v) for u,v in profile]
    outer = [(side*(half_track+.096),axle+radius*u,WHEEL_HEIGHT+radius*v) for u,v in profile]
    for i in range(count):
        j=(i+1)%count
        normal=(0,profile[i][0]+profile[j][0],profile[i][1]+profile[j][1])
        wheel.face((inner[i],inner[j],outer[j],outer[i]),"TYRE",normal,uv_region(i/count,0,(i+1)/count,1))
    cap(wheel,inner[0][0],axle,radius,"TYRE",-side)
    cap(wheel,outer[0][0],axle,radius,"STEELHUB" if steel else "RIM",side)
    return wheel, (side * half_track, axle, WHEEL_HEIGHT)


def materials():
    palette = {}
    for name, color in COLORS.items():
        material = bpy.data.materials.new(name)
        palette[name] = material
        material.diffuse_color = (*color, 1)
        material.use_nodes = True
        tree = material.node_tree
        shader = tree.nodes["Principled BSDF"]
        shader.inputs["Base Color"].default_value = (*color, 1)
        shader.inputs["Roughness"].default_value = .34 if name == "GLASS" else .57
        image = ART / "baked" / f"{name}.png"
        if image.is_file():
            texture = tree.nodes.new("ShaderNodeTexImage")
            texture.name = "Fleet Surface"
            texture.location = (-340, 280)
            texture.image = bpy.data.images.load(str(image), check_existing=True)
            texture.image.filepath = "//baked/" + image.name
            texture.interpolation = "Closest"
            tree.links.new(texture.outputs["Color"], shader.inputs["Base Color"])
    return palette


def verify(vehicle, objects):
    coordinates = [obj.matrix_world @ v.co for obj in objects for v in obj.data.vertices]
    from coachwork import sizes
    tail,nose=sizes[vehicle.name]
    assert abs(min(v.y for v in coordinates) - tail) < .001 and abs(max(v.y for v in coordinates) - nose) < .001
    assert abs(min(v.z for v in coordinates)) < .001 and max(abs(v.x) for v in coordinates) <= 1.04
    tris = faces = 0
    for obj in objects:
        part = obj.get("part", 0)
        if 1 <= part <= 4:
            side = -1 if part in (1, 3) else 1
            axle, track = (FRONT_AXLE, FRONT_TRACK) if part < 3 else (REAR_AXLE, REAR_TRACK)
            assert (obj.location - Vector((side * track, axle, WHEEL_HEIGHT))).length < .00001
        elif part in (5, 6):
            side = -1 if part == 5 else 1
            assert (obj.location - Vector((side * HINGE_X, HINGE_Y, HINGE_Z))).length < .00001
        mesh = obj.data
        mesh.calc_loop_triangles()
        tris += len(mesh.loop_triangles)
        faces += len(mesh.polygons)
        for p in mesh.polygons:
            assert len(p.vertices) in (3, 4) and p.area > .000001, (obj.name, p.index)
            corners = [mesh.vertices[i].co for i in p.vertices]
            for i, a in enumerate(corners):
                b, c = corners[i - 2], corners[i - 1]
                assert (c - b).cross(a - c).dot(p.normal) > .000001, (obj.name, p.index)
            uv = [mesh.uv_layers.active.data[i].uv for i in p.loop_indices]
            assert all(0 <= value <= 1 for vector in uv for value in vector)
            packed = [(round(u * 255), round(v * 255)) for u, v in uv]
            assert sum(a * d - b * c for (a, b), (c, d) in zip(packed, packed[1:] + packed[:1])), (obj.name, p.index)
    # Four enclosed wheel wells add up to 64 triangles on the near mesh.
    assert 220 <= tris <= 700, (vehicle.name, faces, tris)
    print(f"{vehicle.name}: {len(objects)} meshes, {faces} faces, {tris} triangles")


def cuboid(mesh,material,x,y,z,w,d,h):
    for j in range(4):
        k=(j+1)%4
        xy=[(x-w/2,y-d/2),(x+w/2,y-d/2),(x+w/2,y+d/2),(x-w/2,y+d/2)]
        mesh.face([(*xy[j],z),(*xy[k],z),(*xy[k],z+h),(*xy[j],z+h)],material,((0,-1,0),(1,0,0),(0,1,0),(-1,0,0))[j])
    mesh.face([(*a,z+h) for a in xy],material,(0,0,1))
    mesh.face([(*a,z) for a in xy],material,(0,0,-1))


def far_model(v):
    """One convex body, independent wheel disks and the real roof profile.
    Preserve overhang and load height, without hinges, mirrors or seat trim."""
    bpy.ops.wm.read_factory_settings(use_empty=True)
    palette=materials()
    mesh=MeshBuilder(v.name+" traffic shell")
    def ring(y0,y1,w,z):
        return [(-w,y0,z),(w,y0,z),(w,y1,z),(-w,y1,z)]
    def sides(a,b,tiles):
        for i in range(4):
            j=(i+1)%4
            mat=tiles[i]
            if mat:
                mesh_face(mesh,mat,[a[i],a[j],b[j],b[i]],((0,-1,0),(1,0,0),(0,1,0),(-1,0,0))[i],solid=mat==v.paint and mat!="BUSSIDE")
    h=interp(v.belt,.1)
    bottom, waist=ring(TAIL,NOSE,.838,.243),ring(TAIL,NOSE,.838,h)
    sides(bottom,waist,(v.tail,None,v.nose,None))
    # Carry a single side UV across the three panels. End the bonnet and
    # boot exactly at the glass instead of intersecting a full waist plate.
    for a,b in ((TAIL,v.back),(v.back,v.windscreen),(v.windscreen,NOSE)):
        top = ring(a,b,.838,h)
        low = ring(a,b,.838,.243)
        u0,u1 = (a-TAIL)/(NOSE-TAIL),(b-TAIL)/(NOSE-TAIL)
        for i,j,side in ((1,2,1),(3,0,-1)):
            uv = uv_region(u0,0,u1,1) if side == 1 else uv_region(1-u1,0,1-u0,1)
            mesh_face(mesh,v.paint,(low[i],low[j],top[j],top[i]),(side,0,0),uv,solid=v.paint!="BUSSIDE")
        if a != v.back:
            mat = "BED" if v.name == "pickup" and a == TAIL else v.paint
            mesh_face(mesh,mat,top,(0,0,1),solid=True)
    ry,rx,rz=v.roof_back
    fy,fx,fz=v.roof_front
    roof=ring(ry,fy,(rx+fx)*.5,rz+.036)
    glassbase=ring(v.back,v.windscreen,.838,h)
    sides(glassbase,roof,("GLASS",None,"WIPERS",None))
    for i,j,side in ((1,2,1),(0,3,-1)):
        left=.093 if v.name=="taxi" else .042
        color=cap_paint(v)
        glazed(mesh,(glassbase[i],glassbase[j],roof[j],roof[i]),(side,0,0),
               (left,.051,.042,.075),frame=("TRIM",color,"TRIM",color))
    mesh_face(mesh,cap_paint(v),roof,(0,0,1),solid=True)
    if v.name=="lorry":
        crown=2.344
        upper=ring(TAIL,-.154,.828,crown)
        skin="LORRYSIDE" if v.name=="lorry" else "IVORY"
        sides(ring(TAIL,-.154,.828,h),upper,(v.tail,skin,skin,skin))
        mesh.face(upper,skin,(0,0,1))
    if v.name=="taxi": taxi_sign(mesh)
    if v.name=="shuttle": cuboid(mesh,"POST",0,-.184,2.089,1.455,3.332,.129)
    shell=mesh.object(palette)
    import coachwork
    coachwork.finish([shell],v.name,(v.paint,),max(z for y,z in v.belt),distant=True)
    for part,(side,axle) in enumerate(((-1,FRONT_AXLE),(1,FRONT_AXLE),(-1,REAR_AXLE),(1,REAR_AXLE)),1):
        wheel=MeshBuilder("Hub "+str(part))
        ring6=[(cos(i*pi/3),sin(i*pi/3)) for i in range(6)]
        outer=[(side*.848,axle+WHEEL_HEIGHT*a,WHEEL_HEIGHT*(1+b)) for a,b in ring6]
        inner=[(side*.618,y,z) for _,y,z in outer]
        for i in (3,4,5):
            j=(i+1)%6
            wheel.face((outer[i],outer[j],inner[j],inner[i]),"TYRE",(0,0,-1))
        for idx in ((0,1,2,3),(3,4,5,0)):
            wheel.face([outer[j] for j in idx],"RIM",(side,0,0),[(.5+.48*ring6[j][0],.5+.48*ring6[j][1]) for j in idx])
        wheel.object(palette)["part"]=part
    bpy.context.preferences.filepaths.save_version=0
    bpy.ops.wm.save_as_mainfile(filepath=str(ART/(v.name+"Far.blend")),relative_remap=False,compress=True)


def build(vehicle):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    palette = materials()
    shell, panels = body_shell(vehicle)
    greenhouse = MeshBuilder("03 Cabin and fixed glass")
    rail = cabin(greenhouse, vehicle)
    fittings = MeshBuilder("04 Fleet equipment")
    if vehicle.name == "taxi":
        taxi_sign(fittings)
        for side in (-1,1):
            # The taxi has a small metal stalk rooted in the fender. The
            # holder leans outward and carries a separate chrome housing.
            y=1.493
            foot=[(side*x,Y,.776) for x,Y in ((.711,y-.031),(.754,y-.031),(.754,y+.036),(.711,y+.036))]
            cap=[(x+side*.094,Y-.041,.923) for x,Y,_ in foot]
            for i,n in enumerate(((0,-1,0),(side,0,0),(0,1,0),(-side,0,0))):
                j=(i+1)%4
                fittings.face((foot[i],foot[j],cap[j],cap[i]),"TRIM",n)
            fittings.face(foot,"TRIM",(0,0,-1))
            fittings.face(cap,"TRIM",(0,0,1))
            mirror(fittings,side,y-.043,.909,chrome=True)
    elif vehicle.name=="lorry":
        cargo_box(fittings)
    elif vehicle.name=="pickup":
        pickup_bed(fittings, vehicle)
    elif vehicle.name=="wagon":
        for side in (-1,1):
            x=.525*side
            for y in (-1.41,-.084):
                cuboid(fittings,"TRIM",x,y,1.440,.038,.064,.065)
            cuboid(fittings,"CAB",x,-.751,1.504,.043,1.46,.033)
    elif vehicle.name=="hatch":
        cuboid(fittings,"TRIM",0,-1.442,1.378,1.307,.186,.044)
        cuboid(fittings,"REAR",0,-1.538,1.384,.41,.026,.033)
    elif vehicle.name=="shuttle":
        cuboid(fittings,"POST",0,-.184,2.089,1.455,3.332,.129)
        cuboid(fittings,"IVORY",0,1.18,2.158,.959,.269,.196)
        cuboid(fittings,"LAMP",0,1.322,2.177,.883,.022,.131)
    if vehicle.name in ("van","lorry","shuttle"):
        for side in (-1,1):
            mirror(fittings,side,vehicle.windscreen-.212,interp(vehicle.belt,vehicle.windscreen)+.076,True)
    def curve(frame):
        # A box van and the tall minibus use appreciably straighter glass.
        frame.bow_windows(max(z for _,z in vehicle.belt), vehicle.roof_front[2],
                          .5*(vehicle.windscreen+vehicle.roof_front[0]),
                          .5*(vehicle.back+vehicle.roof_back[0]),
                          radius=.005 if vehicle.name in ("van","lorry","shuttle") else .012)
    curve(greenhouse)
    objects = [mesh.object(palette) for mesh in (shell, panels, greenhouse, fittings)]
    for part, side in ((5, -1), (6, 1)):
        frame=door_mesh(vehicle, rail, side)
        curve(frame)
        door = frame.object(palette)
        door["part"] = part
        center_origin(door, (side * HINGE_X, HINGE_Y, HINGE_Z))
        objects.append(door)
    for part, (front, side) in enumerate(((True, -1), (True, 1), (False, -1), (False, 1)), 1):
        mesh, pivot = wheel_mesh(side,front,vehicle.name in ("shuttle","lorry","pickup","van"))
        wheel = mesh.object(palette)
        wheel["part"] = part
        center_origin(wheel, pivot)
        objects.append(wheel)
    bpy.context.view_layer.update()
    import coachwork
    coachwork.finish(objects,vehicle.name,(vehicle.paint,vehicle.door_paint),max(z for y,z in vehicle.belt))
    verify(vehicle, objects)
    for screen in bpy.data.screens:
        for area in screen.areas:
            if area.type == "VIEW_3D":
                view = area.spaces.active
                view.shading.color_type = "MATERIAL"
                view.region_3d.view_distance = 6.6
                view.region_3d.view_location = (0, 0, .83)
                view.region_3d.view_rotation = Vector((4.1, -6.3, 2.95)).to_track_quat("Z", "Y")
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_as_mainfile(filepath=str(ART / f"{vehicle.name}.blend"), relative_remap=False, compress=True)


if __name__ == "__main__":
    for model in FLEET:
        build(model)
        if "--near-only" not in sys.argv: far_model(model)
