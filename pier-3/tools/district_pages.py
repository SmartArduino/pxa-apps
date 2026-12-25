"""Pack the Blender district into a resident base and independently readable pages."""

from collections import Counter
from pathlib import Path
import re
import struct


def material_ids(header):
    body = re.search(r"enum Material[^\{]+\{(.*?)\};", header.read_text(), re.S)[1]
    result = {}
    value = 0
    for token in re.sub(r"//.*", "", body).split(","):
        name, sep, alias = token.strip().partition("=")
        if sep:
            value = result[alias.strip()]
        result[name.strip()] = value
        value += 1
    return result


def hash_page(data):
    value = 2166136261
    for byte in data:
        value = ((value ^ byte) * 16777619) & 0xffffffff
    return value


def reach(group):
    distance, lod = group[5], group[8]
    return 32 if 0 < lod < 255 else {29: 21, 91: 70}.get(distance, distance)


def sector(group):
    x, z, radius, _, _, distance, _, _, lod = group
    # Continuous road and water, long-range scenery, cranes and ferry.
    if distance >= 100 or lod == 255 or radius > 5000:
        return None
    return x // 5000, z // 5000, reach(group) > 40


def write_pages(root, out, points, faces, groups, fmt):
    materials = material_ids(root / "materials.hpp")
    pages = {None: []}
    for i, group in enumerate(groups):
        pages.setdefault(sector(group), []).append(i)
    assert len(pages) <= 256
    # Shared surfaces have stable resident IDs. Keep one copy even if the
    # same windows or road materials occur in dozens of different sectors.
    frequency = Counter()
    for batch in pages.values():
        frequency.update({faces[j][1:] for i in batch
                          for j in range(groups[i][3], sum(groups[i][3:5]))})
    shared = {}
    for i in pages[None]:
        start, count = groups[i][3:5]
        for face in faces[start:start + count]:
            shared.setdefault(face[1:], len(shared))
    for face in faces:
        if frequency[face[1:]] > 1:
            shared.setdefault(face[1:], len(shared))

    # A new light sample need not duplicate all four UVs, the normal and
    # material. Variants refer directly to a resident or same-page base.
    def basis(surface):
        return surface[:2] + surface[4:]
    common = {basis(surface): i for surface, i in shared.items()}
    blob = bytearray()
    directory = []
    first_point = 0
    extended = [None] * len(groups)
    for page, batch in enumerate(pages.values()):
        vertices, surfaces, polygons = {}, {}, []
        for i in batch:
            start, count = groups[i][3:5]
            extended[i] = (*groups[i], len(polygons), page, faces[start][-2])
            for face in faces[start:start + count]:
                indices = tuple(vertices.setdefault(v, len(vertices)) for v in face[0])
                surface = shared.get(face[1:])
                if surface is None:
                    surface = surfaces.setdefault(face[1:], len(shared) + len(surfaces))
                polygons.append((*indices, surface))
        assert len(shared) + len(surfaces) < 65536
        assert first_point + len(vertices) <= 65536
        if page == 0:
            assert not surfaces
            for v in vertices:
                print(fmt(points[v]) + ",", file=out)
            out.write("};\ninline constexpr DistrictFace districtFaces[] = {\n")
            for f in polygons:
                print(fmt((fmt(f[:4]), f[4])) + ",", file=out)
            out.write("};\ninline constexpr DistrictSurface districtSurfaces[] = {\n")
            for uv, normal, day, night, name, flags in shared:
                print(fmt((fmt(uv), fmt(normal), fmt(day), fmt(night), name, flags)) + ",", file=out)
            out.write("};\n")
        else:
            raw = bytearray()
            for v in vertices:
                raw.extend(struct.pack("<3h", *points[v]))
            local, variants, remap = {}, [], {}
            for record, old in surfaces.items():
                key = basis(record)
                base = common.get(key, local.get(key))
                if base is None:
                    base = local[key] = len(shared) + len(local)
                    remap[old] = base
                    uv, normal, day, night, name, flags = record
                    raw.extend(struct.pack("<8h3b4B4BBBx", *uv, *normal, *day, *night, materials[name], flags))
                else:
                    variants.append((old, base, record[2], record[3]))
            for j, (old, base, day, night) in enumerate(variants):
                remap[old] = len(shared) + len(local) + j
                raw.extend(struct.pack("<H8B", base, *day, *night))
            assert len(local)+len(variants)==len(surfaces)
            # Small pages use byte vertex indices on disk, expanded in place
            # on arrival. The renderer always sees aligned 16-bit indices.
            layout = "<4BH" if len(vertices) <= 256 else "<5H"
            for f in polygons:
                raw.extend(struct.pack(layout, *f[:4], remap.get(f[4], f[4])))
            assert len(raw) < 65536
            directory.append((len(blob), str(hash_page(raw)) + "u", first_point, len(vertices),
                              len(local), len(polygons), len(variants)))
            blob.extend(raw)
        first_point += len(vertices)
    # Resident bounds let the camera reject a group before touching its page.
    out.write("inline constexpr DistrictBounds districtBounds[] = {\n")
    for group in groups:
        start, count = group[3:5]
        axes = list(zip(*(points[k] for f in faces[start:start+count] for k in f[0])))
        print(fmt(tuple(op(a) for op in (min, max) for a in axes)) + ",", file=out)
    out.write("};\n")
    # One visibility byte represents eight faces. Bound full bytes within a
    # pavement group so a camera turn can discard hidden lanes before any
    # vertex transforms. Partial bytes stay with the ordinary face path.
    clusters=[]
    starts=[]
    for group in groups:
        starts.append(len(clusters))
        start,count,distance=group[3:6]
        if distance==145:
            for first in range((start+7)&~7,start+count-7,8):
                axes=list(zip(*(points[k] for f in faces[first:first+8] for k in f[0])))
                clusters.append(tuple(op(a) for op in (min,max) for a in axes))
    starts.append(len(clusters))
    assert len(clusters)<65536
    out.write("inline constexpr uint16_t pavementStarts[] = "+fmt(starts)+";\n")
    out.write("inline constexpr DistrictBounds pavementClusters[] = {\n")
    for bounds in clusters:
        print(fmt(bounds)+",",file=out)
    out.write("};\n")
    out.write("inline constexpr DistrictGroup districtGroups[] = {\n")
    for row in extended:
        print(fmt(row) + ",", file=out)
    out.write("};\ninline constexpr DistrictPage districtPages[] = {\n")
    for row in directory:
        print(fmt(row) + ",", file=out)
    out.write("};\n")
    print(f"inline constexpr unsigned districtFaceCount = {len(faces)};", file=out)
    print(f"inline constexpr unsigned districtFileBytes = {len(blob)};", file=out)
    for name in sorted(set(face[-2] for face in faces)):
        print(f"static_assert({name} == {materials[name]});", file=out)
    (root / "assets/district.bin").write_bytes(blob)
    print(f"District stream: {len(directory)} pages, {len(blob)} bytes, {len(shared)} shared surfaces")
