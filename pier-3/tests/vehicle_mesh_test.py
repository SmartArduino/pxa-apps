"""Check the millimetre-packed road models actually consumed by the game.

Run with python3 tests/vehicle_mesh_test.py after tools/export_models.py.
"""
from collections import Counter, defaultdict
from pathlib import Path
import re


FLEET = ("taxi", "van", "pickup", "hatch", "wagon", "shuttle", "lorry")
MODELS = ("coupe", "coupeLow", "parkedCoupe", "sedan", *FLEET, *(n + "Far" for n in FLEET))
COACH = {name: f"COACH{i}" for i, name in enumerate(("coupe", *FLEET))}
COACH["coupeLow"] = COACH["coupe"]
DISTANT = {**{n+"Far": COACH[n] for n in FLEET}, "sedan": COACH["coupe"], "parkedCoupe": COACH["coupe"]}


def polygons(source, name):
    vertices = source.split(f" {name}Points[]={{\n")[1].split("};")[0]
    points = [tuple(map(int, row.strip("{},").split(","))) for row in vertices.splitlines()]
    faces = source.split(f" {name}Polys[]={{\n")[1].split("};")[0]
    for row in faces.splitlines():
        match = re.fullmatch(r"\{\{([^}]+)\},\{([^}]+)\},\{([^}]+)\},(\w+)\},", row)
        assert match, (name, row)
        indices, uv, normal, material = match.groups()
        ids = list(map(int, indices.split(",")))
        mask, ids[0] = divmod(ids[0], 4096)
        assert mask <= 15 and not (ids[2] == ids[3] and mask & 8)
        if ids[2] == ids[3]:
            ids.pop()
        points4 = [points[i] for i in ids]
        assert len({p[3] for p in points4}) == 1, (name, "mixed bones", row)
        corners = [p[:3] for p in points4]
        assert len(set(corners)) == len(ids)
        texels = list(map(int, uv.split(",")))
        coords = list(zip(texels[::2], texels[1::2]))[:len(ids)]
        if material == "MOTOR":
            tiles = {u // 64 + 4 * (v // 64) for u, v in coords}
            assert len(tiles) == 1 and 12 not in tiles, (name, "tram texture on car", row)
        lights = [p[4] if (mask >> i) & 1 else 0 for i, p in enumerate(points4)]
        yield points4[0][3], corners, material, tuple(map(int, normal.split(","))), coords, lights


import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "harbour3d" / "tools"))
from harbour.mesh_checks import outward

def check(source, name):
    edges = defaultdict(list)
    side = defaultdict(lambda: defaultdict(set))
    screen = defaultdict(set)
    posts = {5: set(), 6: set()}
    badges = set()
    ys = []
    profile = {"parkedCoupe":"coupe", "sedan":"coupe", "coupeLow":"coupe"}.get(name, name.removesuffix("Far"))
    tyres = Counter()
    count = 0
    for part, corners, material, normal, coords, lights in polygons(source, name):
        count += 1
        ys.extend(p[1] for p in corners)
        if name == "taxi" and material == "COACH1" and part in (5,6) and min(v for _,v in coords)>159:
            # From outside the left and right doors, the same sign must be
            # readable left to right and upright under the handle.
            for i, (point, (u, v)) in enumerate(zip(corners, coords)):
                for q, (a,b) in zip(corners[:i], coords[:i]):
                    if abs(point[1]-q[1])>100:
                        assert (point[1]-q[1])*(u-a)*normal[0]>0, ("mirror", part)
                    if abs(point[2]-q[2])>100:
                        assert (point[2]-q[2])*(v-b)<0, ("upside down", part)
            badges.add(part)
        if material == "TYRE" and 1 <= part <= 4:
            tyres[part] += 1
        # Coupe glass is on its own page. The other windscreens use
        # tile 15 (with wipers) in the MOTOR atlas.
        u, v = coords[0]
        if name in COACH and part == 0 and normal[1] > 30 and (
                material == "GLASS" or material == "MOTOR" and u // 64 + 4*(v // 64) == 15):
            for p, light in zip(corners, lights):
                screen[p].add(light)
        if material.startswith("COACH"):
            assert material == COACH.get(name, DISTANT.get(name)), (name, material)
            for p, uv, light in zip(corners, coords, lights):
                # The top projection starts at v=47.5/72. The two side
                # strips finish at v=43.5/72 and must cross the hinges.
                if uv[1] < 159:
                    side[p][part].add((uv, light))
        if name in FLEET and part == 0 and abs(normal[0]) > 115 and all(
                218 <= z <= 300 and abs(x) > 800 and -.6 <= y/1000 <= .72 for x,y,z in corners):
            assert material == COACH[name], (name, "black sill under painted door")
        for i, p in enumerate(corners):
            a, b = corners[i-2], corners[i-1]
            assert outward(a, b, p, normal), (name, "fold or collapsed triangle", a, b, p)
            if part in (0, 5, 6):
                edges[tuple(sorted((b, p)))].append((part, material, b < p))
    assert count and edges
    if name=="taxi":
        assert badges=={5,6}
    dims=Path(__file__).resolve().parents[1]/"vehicle_size.inc"
    sizes={n.lower():(-int(rear),int(front)) for n,front,rear in
           re.findall(r"ROAD_BODY\((\w+),\s*(\d+),\s*(\d+)\)",dims.read_text())}
    assert (min(ys),max(ys))==sizes[profile], (name,min(ys),max(ys))
    contacts = [0, 0]
    for (a, b), uses in edges.items():
        if len(uses) == 2:
            assert uses[0][2] != uses[1][2], (name, "reversed winding", a, b)
        parts = {u[0] for u in uses}
        for door in (5, 6):
            if 0 in parts and door in parts:
                contacts[door - 5] += 1
                posts[door].update(p for p in (a, b) if p[1] > 0)
        if len(uses) > 1 or max(a[2], b[2]) <= 280:
            continue
        # Only concealed mounting surfaces may end inside another solid:
        # inner sill liners, roof rack feet, spoiler, roof sign and cargo box.
        if name.startswith("coupe") and uses[0][1] == "TYRE" and abs(a[0]) == abs(b[0]) == 640:
            continue
        if a[2] == b[2] and a[2] >= 1400 and max(abs(a[0]), abs(b[0])) <= 728:
            continue
        if name in ("vanFar", "lorryFar") and a[2] == b[2] and abs(a[0]) == abs(b[0]) == 828:
            continue
        raise AssertionError((name, "unpaired exterior edge", a, b, uses))
    if name in FLEET or name.startswith("coupe"):
        # Each pillar now has a shared bend above the belt. The coupe's
        # shoulder and the van's paint band add further paired edges.
        expected = {"van": 10, "coupe": 12, "coupeLow": 10}.get(name, 8)
        assert contacts == [expected, expected], (name, contacts)
    if name in COACH and name != "coupeLow":
        assert tyres == {1:16, 2:16, 3:16, 4:16}, (name, tyres)
    if name in COACH:
        # A shared crown should project beyond both side edges of the
        # screen. Each vertex must retain one smooth normal across the fan.
        centres = [p for p in screen if p[0] == 0]
        assert len(centres) == 1, (name, "windscreen centre", centres)
        _, cy, cz = centres[0]
        ribs = [p for p in screen if 0 < cz - p[2] < 30]
        assert len(ribs) == 2 and ribs[0][0] == -ribs[1][0], (name, ribs)
        assert all(15 <= cy - y <= 50 for x,y,z in ribs), (name, "flat glass", ribs)
        assert all(len(n) == 1 and 0 not in n for n in screen.values()), (name, screen)
        for door in (5, 6):
            # Measure the outward curve against the line joining sill and
            # roof. A split without displacement would pass the seam count.
            rail = sorted(posts[door], key=lambda p: p[2])
            mid = min(range(len(rail)), key=lambda i: abs(rail[i][2] - cz))
            assert 0 < mid < len(rail)-1, (name, door, rail)
            a, b, c = rail[mid-1:mid+2]
            t = (b[2]-a[2]) / (c[2]-a[2])
            bow = abs(b[0]) - abs(a[0] + (c[0]-a[0])*t)
            # Commercial uprights should be almost straight. On saloons
            # an exaggerated bow produces a visible elbow at half height.
            lo,hi = (3,8) if profile in ("van","shuttle","lorry") else (9,19)
            assert lo <= bow <= hi, (name, door, "pillar bow in mm", bow)
            assert a[1] >= b[1]-4 >= c[1]-8, (name, "reversing post", rail)
            shared = [p for p, uses in side.items() if 0 in uses and door in uses]
            assert len(shared) >= 4, (name, door, shared)
            for p in shared:
                assert len(side[p][0] | side[p][door]) == 1, (name, door, p, side[p])
                if p[2] < 700:
                    assert next(iter(side[p][door]))[1], (name, door, p, "flat door seam")
    else:
        assert {p[0] > 0 for p in side} == {False, True}, (name, "missing distant body paint")
    return count, sum(contacts)


if __name__ == "__main__":
    source = (Path(__file__).resolve().parents[1] / "generated/models.inc").read_text()
    results = [check(source, name) for name in MODELS]
    print(len(results), "meshes,", sum(x for x, _ in results), "polygons,",
          sum(y for _, y in results), "matched door seams, no exposed gaps")
