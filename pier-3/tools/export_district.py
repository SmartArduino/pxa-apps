"""Read the editable district scene and write the PXA atlas mesh include.

blender -b --factory-startup --python-exit-code 1 --python tools/export_district.py
Append `-- --bind` to refresh any textures added under art/baked since the scene was built.
"""

from math import ceil, floor, hypot
from pathlib import Path
import re
import sys
sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[2]/"harbour3d"/"tools"))
import district_visibility, district_lighting
from atlas import cells, atlas_uv, shop_tiles, shop_uv
from district_pages import write_pages
from pavement import compact_paving
import bpy


ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "art" / "district.blend"
OUTPUT = ROOT / "generated" / "district.inc"


def fmt(values):
    return "{" + ",".join(map(str, values)) + "}"


def check_i16(values):
    assert all(-32768 <= value <= 32767 for value in values), values
    return values


def material_names():
    enum = re.search(r"enum Material[^\{]+\{(.*?)\bCOUNT\b", (ROOT / "materials.hpp").read_text(), re.S)
    return set(re.findall(r"\w+", enum[1]))


def bind_textures():
    for material in bpy.data.materials:
        filename = SOURCE.parent / "baked" / (material.name + ".png")
        if not filename.is_file() or not material.use_nodes:
            continue
        tree = material.node_tree
        texture = tree.nodes.get("District Tile") or tree.nodes.new("ShaderNodeTexImage")
        texture.name = "District Tile"
        texture.location = (-350, 260)
        texture.interpolation = "Closest"
        texture.image = bpy.data.images.load(str(filename), check_existing=True)
        texture.image.filepath = "//baked/" + filename.name
        tree.links.new(texture.outputs["Color"], tree.nodes["Principled BSDF"].inputs["Base Color"])
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_as_mainfile(filepath=str(SOURCE), compress=True)


def texture_coords(mesh, loops):
    values = [(mesh.uv_layers.active.data[i].uv.x, 1 - mesh.uv_layers.active.data[i].uv.y)
              for i in loops]
    # Rebase each repeated tile by whole periods to keep raster UVs in range.
    # The fractional phase survives, so neighboring walls and road cells join.
    base_u = floor(min(uv[0] for uv in values) + 0.000001)
    base_v = floor(min(uv[1] for uv in values) + 0.000001)
    return check_i16(tuple(round(q * 256) for u, v in values for q in (u - base_u, v - base_v)))


def face_light(mesh, index, count, prefix, default):
    values = []
    for i in range(count):
        attr = mesh.attributes.get(f"{prefix}_{i}")
        intensity = attr.data[index].value if attr else default
        values.append(intensity if 1 <= intensity <= 62 else default)
    if count == 3:
        values.append(values[-1])
    return values


def export_object(obj, tiles, ids, faces, groups, depsgraph, covers, charts):
    if obj.type != "MESH" or obj.hide_render:
        return
    evaluated = obj.evaluated_get(depsgraph)
    mesh = evaluated.to_mesh(preserve_all_data_layers=True, depsgraph=depsgraph)
    if not mesh.polygons:
        evaluated.to_mesh_clear()
        return
    assert mesh.uv_layers.active is not None, obj.name
    normal_matrix = evaluated.matrix_world.to_3x3().inverted().transposed()
    flags = mesh.attributes.get("flags")
    first = len(faces)
    coords = set()
    # Detail groups use a reduced face set at intermediate distance. Keep
    # signs, glass, caps and the largest surfaces even on delicate objects.
    optional = int(obj.get("range_m",91)) in range(15,56) and len(mesh.polygons)>=8 and not obj.name.startswith(("Pier number","Ferry","Shore crane","Western terminus tram","Tram underframe"))
    cutoff = min(.25, max(p.area for p in mesh.polygons)*.2) if optional else 0
    # A proxy is baked from the Blender walls, excluding pavement, awnings,
    # chimneys and the thin roof trim. It shares a group with its detailed mesh.
    shell = (obj.name.startswith(("Foundry ", "Outer block ")) or
             (obj.name.startswith("Block ") and obj.name.endswith(" shell")))
    # Quay foundations must survive as long as the warehouse proxies they carry.
    landmark = obj.name.startswith(("Ferry", "Shore crane ", "West transfer crane ", "Pier number",
                                    "Island ridge", "Kowloon waterfront", "Breakbulk apron",
                                    "Quay fenders", "Hill seawall", "Quay "))
    walls = []
    transformed = [evaluated.matrix_world @ vertex.co for vertex in mesh.vertices]
    for polygon in mesh.polygons:
        count = len(polygon.vertices)
        assert count in (3, 4) and polygon.area > .000001, (obj.name, polygon.index)
        loops = list(polygon.loop_indices)
        indices = []
        for vertex_index in polygon.vertices:
            vertex = transformed[vertex_index]
            point = check_i16(tuple(round(c * 200) for c in (vertex.x, vertex.z, vertex.y)))
            indices.append(ids.setdefault(point, len(ids)))
            coords.add(point)
        assert len(set(indices)) == count, (obj.name, polygon.index)
        if count == 3:
            indices.append(indices[-1])
            loops.append(loops[-1])
        tile = mesh.materials[polygon.material_index].name
        assert tile in tiles or tile in cells or tile in shop_tiles, (obj.name, tile)
        material = mesh.materials[polygon.material_index]
        node = material.node_tree.nodes.get("District Tile") if material.node_tree else None
        expected = SOURCE.parent / "baked" / (tile + ".png")
        assert node and node.image and node.image.size[0] and expected.is_file(), (obj.name, tile, "missing texture")
        assert Path(bpy.path.abspath(node.image.filepath)).resolve()==expected.resolve(), (obj.name,tile,"wrong binding")
        unit = (normal_matrix @ polygon.normal).normalized()
        normal = tuple(round(n * 127) for n in (unit.x, unit.z, unit.y))
        # Export the plan of rain shelters independently of the visible LOD
        # and streaming cache. These canopies are rectangular in plan.
        if abs(unit.z) > .65 and (tile in {"CANOPY", "GREENAWNING", "REDCANVAS"} or
                (tile == "IRON" and obj.name == "Ice house arcade") or
                (tile == "CEM" and obj.name.startswith("Tong lau "))):
            verts = [transformed[j] for j in polygon.vertices]
            x, z, h = zip(*verts)
            if max(x)-min(x) > .35 and max(z)-min(z) > .35 and max(h) > 2:
                covers.add(check_i16(tuple(round(c*200) for c in
                                        (min(x),min(h),min(z),max(x),max(h),max(z)))))
        flag = flags.data[polygon.index].value if flags else 0
        if shell and abs(unit.z)<.1 and not flag & 16 and polygon.area>1 and tile not in {"RUST","LAMP","TAPE"}:
            walls.extend(transformed[j] for j in polygon.vertices)
        if tile in {"NEON","NEON2","NOTICE","NUM","STORE","PANEL","WAYBILL","TEAWINDOW","REPAIRSHOP","DIAL","BREAKER","CALENDAR"} and abs(unit.z)<.1:
            # Readable surfaces are separate one-sided faces. Increasing U must
            # point to screen right when viewing the front of this polygon.
            uv=texture_coords(mesh,loops)[::2]
            positions=[transformed[mesh.loops[loop].vertex_index] for loop in loops]
            shift=sum(uv)/len(uv)
            right=sum((u-shift)*(point.y*unit.x-point.x*unit.y)
                      for u,point in zip(uv,positions))
            assert right>0 and not flag&1, (obj.name,tile,"mirrored or double-sided text")
        assert flag in range(32), (obj.name, flag)
        uv = texture_coords(mesh, loops)
        chart = charts.get(obj.name)
        floor_chart = chart and tile == chart[0] and normal[1] == 127
        if floor_chart:
            flag |= 128
            uv = district_lighting.chart_uv(chart, [transformed[j] for j in polygon.vertices])
            tile = "QUARTER" if tile == "TERRAZZO" else "FRONTAGE"
        elif tile in shop_tiles:
            flag |= 128
            layer = mesh.uv_layers.active.data
            uv = tuple(c for j in loops for c in shop_uv(tile, layer[j].uv.x, 1-layer[j].uv.y))
            tile = "QUARTER" if shop_tiles.index(tile)<5 else "FRONTAGE"
        elif tile in cells:
            packed=[atlas_uv(tile,mesh.uv_layers.active.data[j].uv.x,1-mesh.uv_layers.active.data[j].uv.y) for j in loops]
            scale=3072 if cells[tile][0]=="FRONTAGE" else 256
            uv=tuple(round(c*scale) for pair in packed for c in pair)
            tile=cells[tile][0]
        area=sum(uv[i]*uv[(i+3)%8]-uv[i+1]*uv[(i+2)%8] for i in range(0,8,2))
        assert area, (obj.name,polygon.index,tile,uv)
        day=face_light(mesh,polygon.index,count,"day",21)
        night=face_light(mesh,polygon.index,count,"night",10)
        if floor_chart:
            # The chart replaces both the old per-tile hot spots and corner AO.
            day, night = [23]*4, [21]*4
        if flag&8:
            for j in range(4):
                for values, key in ((day,"east"),(night,"noon")):
                    attr=mesh.attributes[f"{key}_{min(j,count-1)}"]
                    shade=attr.data[polygon.index].value
                    assert 0<=shade<=3
                    values[j] |= shade<<6
        if optional and polygon.area < cutoff and tile not in {"PANEL","NUM","NEON","LAMP"} and not flag&8:
            flag |= 64
        if landmark and polygon.area >= (.65 if obj.name=="Ferry" else .35):
            flag |= 32
        faces.append((tuple(indices), uv, normal, tuple(day), tuple(night), tile, flag))
    # Store fascia panels ahead of vents, pipes and railings in the same
    # batch. Mesh order in Blender must not decide which lettering survives
    # a crowded frame. Stable ordering preserves equal-priority neighbours.
    if optional:
        def rank(face):
            tile, flags = face[-2:]
            if tile in {"PANEL", "NUM", "NEON"} or flags & 4:
                return 0
            return 2 if flags & 64 else 1
        faces[first:] = sorted(faces[first:], key=rank)
    x = round((min(point[0] for point in coords) + max(point[0] for point in coords)) / 2)
    z = round((min(point[2] for point in coords) + max(point[2] for point in coords)) / 2)
    r = ceil(max(hypot(vx - x, vz - z) for vx, _, vz in coords))
    distance, lighting, stages = (int(obj.get(name, default)) for name, default in
                                   (("range_m", 91), ("lighting", 3), ("stages", 7)))
    assert distance in range(1, 256) and lighting in (1, 2, 3, 7, 11) and stages in range(1, 8), obj.name
    # Upper nibble indexes a walk-in storefront. The low bits retain
    # the original day/night and generator flags on the wire.
    shop = int(obj.get("shop", 0))
    assert 0 <= shop < 16
    lighting |= shop << 4
    if obj.name.startswith("Inside"): stages |= (int(obj.name[6])+1)<<3
    if obj.name.startswith("LooseCargo"): stages |= (int(obj.name[10:])+3)<<3
    lod = 0
    if walls:
        x0,y0,h0=(round(200*min(v[i] for v in walls)) for i in range(3))
        x1,y1,h1=(round(200*max(v[i] for v in walls)) for i in range(3))
        if x1>x0 and y1>y0 and h1>h0:
            tile = "BRICK" if obj.name.startswith("Foundry") else "WALL"
            if obj.name.startswith("Outer"):
                tile="WINDOWS" if x>0 else "CEM"
            proxies.append((x0,y0,x1,y1,h0,h1,tile))
            lod = len(proxies)
            assert lod < 255
    if landmark:
        lod=255
    # The shop street is fully paved even at the far end of the block.
    # Collapse Blender's edge splits here so that it fits alongside both shops.
    if obj.name in {"Pavement -25 +00", "Pavement -25 +25", "Pavement -25 -25"}:
        faces[first:] = compact_paving(list(ids), faces[first:])
    groups.append((x, z, r, first, len(faces) - first, distance, lighting, stages,lod))
    evaluated.to_mesh_clear()


proxies=[]

def main():
    bpy.ops.wm.open_mainfile(filepath=str(SOURCE), load_ui=False)
    if "--bind" in sys.argv:
        bind_textures()
    depsgraph = bpy.context.evaluated_depsgraph_get()
    tiles = material_names()
    ids, faces, groups = {}, [], []
    with OUTPUT.with_name("rooms.inc").open("w") as out:
        charts = district_lighting.bake(bpy.context.scene.objects, out)
    # Keep overlays and props before terrain. This preserves their command budget
    # when the renderer has to stop accepting geometry late in a frame.
    def order(obj):
        terrain = obj.name.startswith(("Pavement ", "Water "))
        return terrain, obj.name.startswith("Water "), obj.name

    # Visibility priority belongs to the actual Blender mesh. Neither
    # material choice nor a change of streaming range should hide a floor.
    supports = {"Ferry pier", "Quay foundation", "Barge work deck", "Barge boarding ramp",
                "Barge east pier", "Barge companionway", "Bing sutt room", "Roast kitchen room",
                "Barge shell", "Western market facade"}
    floors = []
    covers = set()
    for obj in sorted(bpy.context.scene.objects, key=order):
        before = len(groups)
        export_object(obj, tiles, ids, faces, groups, depsgraph, covers, charts)
        if len(groups) > before and obj.name in supports:
            floors.append(before)
            supports.remove(obj.name)
    assert not supports, supports
    assert ids and 0 < len(faces) < 65536 and len(ids) < 65536
    assert sum(group[4] for group in groups) == len(faces)
    print(f"District: {len(groups)} groups, {len(ids)} positions, {len(faces)} faces")

    with OUTPUT.with_name("visibility.inc").open("w") as out:
        district_visibility.bake(list(ids), faces, groups, proxies, floors, out)
    with OUTPUT.open("w") as out:
        out.write("""// Generated from art/district.blend by tools/export_district.py.
// XYZ in 5 mm units, FRONTAGE UV in Q4 texels, remaining UV in Q8 texture repeats with origin at the upper left.
// Group lighting: bit 0 day, bit 1 night, bit 2 yard stock, bit 3 installed, bits 4..7 shop portal (one-based). Stages: low 3 bits select World::stage, high bits identify rooms (1..2) or cargo (3+).
// Face flags: bit 0 double-sided, bit 1 scrolling water, bit 2 hanging sign, bit 3 solar samples in day/night high bits, bit 4 mounted decal, bit 5 landmark, bit 6 near detail, bit 7 resident room page (Q4 chart or detail UV).
inline constexpr DistrictPoint districtPoints[] = {
""")
        write_pages(ROOT, out, list(ids), faces, groups, fmt)
        out.write("inline constexpr bool districtSupport(unsigned group) {\n    switch (group) {\n")
        out.write("    " + " ".join(f"case {i}:" for i in floors) + " return true;\n")
        out.write("    default: return false;\n    }\n}\n")
        out.write("inline constexpr DistrictLod districtLods[] = {\n")
        for proxy in proxies:
            print(fmt(proxy)+",",file=out)
        out.write("};\ninline constexpr DistrictBounds rainCovers[] = {\n")
        for cover in sorted(covers):
            print(fmt(cover)+",",file=out)
        print("Weather shelters:",len(covers))
        print("Distant building proxies:", len(proxies))
        out.write("};\n")


if __name__ == "__main__":
    main()
