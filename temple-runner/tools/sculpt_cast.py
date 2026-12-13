"""Upgrade a v2 Blender file in place in memory; save a separate v3 source."""
import sys
from pathlib import Path

import bpy
from mathutils import Vector


def center(points, indices):
    return sum((points[index].co for index in indices), Vector()) / len(indices)


def reshape(points, indices, scale, offset=(0, 0, 0)):
    origin = center(points, indices)
    for index in indices:
        points[index].co = origin + (points[index].co - origin) * Vector(scale) + Vector(offset)


def explorer(mesh, image):
    if len(mesh.vertices) != 692 or len(mesh.polygons) != 629:
        raise ValueError('Expected Explorer v2 topology')
    original = bpy.data.images['scout-atlas.png']
    original.user_remap(image)
    bpy.data.images.remove(original)
    for key in mesh.shape_keys.key_blocks:
        points = key.data
        base = center(points, (517, 523, 525, 527, 518, 521))
        right = (points[542].co - points[544].co).normalized()
        up = (center(points, range(553, 559)) - base).normalized()
        forward = up.cross(right).normalized()
        up = right.cross(forward)
        for index in (*range(517, 567), *range(623, 644)):
            delta = points[index].co - base
            width = delta.dot(right)
            height = delta.dot(up)
            depth = delta.dot(forward)
            cap = index in range(553, 559) or index in range(641, 644)
            crown = index in range(547, 553) or index in range(638, 641)
            breadth = 1.35
            if cap:
                breadth = 2.68
                depth = depth * 1.91 - .011
                height += .007
            elif crown:
                breadth = 1.72
                depth *= 1.46
                height += .008
            elif index in (519, 522, 529, 531, 535, 537, 541, 543) or 626 <= index <= 637:
                breadth = 1.80
                depth *= 1.12
            else:
                depth *= 1.27
            if index in (630, 633):
                depth -= .012
            points[index].co = base + right * (width * breadth - (.022 if cap else 0)) + forward * depth + up * (height * 1.22)
        root = center(points, (559, 560, 563, 565))
        tail = (561, 562, 564, 566)
        tip = center(points, tail)
        length = .52 if key.name.startswith('Ranger') else .79 if key.name.startswith('Diver') else 1.46
        for index in range(559, 567):
            anchor = tip if index in tail else root
            points[index].co = root + (anchor - root) * length + (points[index].co - anchor) * 1.52 + up * .05
        for indices, waist in ((range(398, 414), .94), (range(414, 422), .96),
                               (range(422, 430), 1.04), (range(430, 438), 1.065)):
            delta = center(points, indices)
            for index in indices:
                points[index].co.x = delta.x + (points[index].co.x - delta.x) * waist
        for shoulder in (112, 294):
            for start in range(shoulder, shoulder + 24, 6):
                reshape(points, range(start, start + 6), (.90, .95, .92))
        reshape(points, range(494, 512), (1.22, 1.18, 1.26))
        scarf = center(points, (512, 513))
        for index in range(512, 517):
            offset = points[index].co - scarf
            points[index].co = scarf + offset * 1.15 + right * (.030 if index in (513, 514, 516) else -.020)
        points[516].co += up * .062
    horizontal = {3: .025, 27: .095, 38: .30, 50: .5, 62: .70, 73: .905, 97: .975}
    vertical = {3: .03, 25: .115, 37: .31, 47: .54, 68: .76, 97: .97}
    for poly in mesh.polygons:
        for loop in poly.loop_indices:
            coord = mesh.uv_layers.active.data[loop].uv
            column, row = coord.x * 4, (1 - coord.y) * 4
            if int(column) == 3 and int(row) == 3:
                across = horizontal[round((column - 3) * 100)]
                down = vertical[round((row - 3) * 100)]
                if poly.index in (560, 565, 569, 574):
                    coord.xy = ((1 + across) / 4, 1 - (2 + down) / 4)
                else:
                    coord.xy = ((3 + across) / 4, 1 - (3 + down) / 4)


def armor(points, side, start):
    spine, ridge, rim = [], [], []
    for ring, width, sweep, rise in ((32, .464, .047, .083), (24, .49, .083, .134),
                                     (16, .395, .113, .18), (8, .239, .104, .058)):
        peak = points[ring + 2].co.copy()
        spine.append(peak + Vector((0, 0, rise)))
        edge = points[ring + (1 if side == 1 else 3)].co.copy()
        edge.x = width * side
        edge.y += sweep
        edge.z += rise - .018
        ridge.append(edge)
        rim.append(edge + Vector((side * .021, -.038, -.101)))
    for band in range(3):
        for strip, (inner, outer) in enumerate(((spine, ridge), (ridge, rim))):
            corners = (inner[band], outer[band], outer[band + 1], inner[band + 1])
            for corner, position in enumerate(corners):
                points[start + 8 * band + 4 * strip + corner].co = position


def muzzle(points):
    origin = center(points, range(64, 72))
    for start, width, depth, height, level in ((64, .389, -.035, .338, .012),
                                               (72, .322, .124, .293, -.004),
                                               (80, .167, .286, .109, -.128)):
        for corner, (across, rise) in enumerate(((1, 0), (.77, .73), (0, 1), (-.77, .73),
                                                 (-1, 0), (-.77, -.73), (0, -1), (.77, -.73))):
            points[start + corner].co = origin + Vector((across * width, depth, level + rise * height))
    for index in range(88, 106):
        points[index].co.y -= .06
    for index, (across, level) in enumerate(((-.102, -.101), (0, -.182), (.102, -.101), (0, -.071))):
        points[492 + index].co = origin + Vector((across, .298, level))
    for side, offset in ((-1, 0), (1, 175)):
        facets = ((.37, -.145, .039), (.351, .053, -.006), (.308, .068, .145), (.336, -.091, .203),
                  (.375, -.145, .033), (.358, .050, -.012), (.376, -.121, -.032),
                  (.337, -.11, .202), (.315, .066, .148), (.282, .043, .204),
                  (.38, -.134, .024), (.353, .059, -.033), (.324, -.165, -.188),
                  (.099, .29, -.196), (.184, .244, -.155), (.143, .266, -.356))
        for index, (across, depth, level) in enumerate(facets):
            points[121 + offset + index].co = origin + Vector((across * side, depth, level))


def guardian(mesh, image):
    if len(mesh.vertices) != 496 or len(mesh.polygons) != 357:
        raise ValueError('Expected Guardian v2 topology')
    for name in ('mantle', 'mask'):
        mesh.materials.append(bpy.data.materials.new(name))
    colors = (0x233655, 0x131933, 0x474267, 0x0cb19a, 0xe99c3c, 0xffcd58, 0xffe8b9, 0x090d21,
              0xfff2a6, 0x22b79a, 0x303b72)
    tiles = {'pelt': (0, 0), 'mantle': (1, 0), 'jade': (0, 1), 'mask': (1, 1)}
    for material, color in zip(mesh.materials, colors, strict=True):
        material.diffuse_color = (*[(color >> shift & 255) / 255 for shift in (16, 8, 0)], 1)
        if material.name in tiles:
            material.use_nodes = True
            nodes = material.node_tree.nodes
            texture = nodes.new('ShaderNodeTexImage')
            texture.image = image
            texture.location = (-520, 260)
            material.node_tree.links.new(texture.outputs['Color'], nodes.get('Principled BSDF').inputs['Base Color'])
    for key in mesh.shape_keys.key_blocks:
        points = key.data
        muzzle(points)
        for ring, width, height in ((0, 1.08, 1), (8, 1.06, 1.06), (16, .95, 1),
                                    (24, 1.09, 1.05), (32, 1.10, 1.04), (40, 1.09, 1.05)):
            reshape(points, range(ring, ring + 8), (width, 1, height))
        for side, offset in ((-1, 0), (1, 175)):
            armor(points, side, 137 + offset)
            base = points[106 + offset].co.copy()
            for index in range(106 + offset, 121 + offset):
                delta = points[index].co - base
                points[index].co = base + Vector((delta.x * 1.22, delta.y * 1.34, delta.z * 1.33))
            for start in (173 + offset, 227 + offset):
                for band, bulk in enumerate((1.09, 1.12, 1.29, 1.43, 1.26)):
                    ring = start + band * 6
                    reshape(points, range(ring, ring + 6), (bulk, bulk, 1))
                reshape(points, range(start + 30, start + 54), (1.33, 1.21, 1))
            for band in range(3):
                start = 161 + offset + 4 * band
                origin = points[8 + (0 if side == 1 else 4)].co.copy()
                for corner, (along, height) in enumerate(((-.10, -.07), (.055, .19), (.144, .13), (.06, .087))):
                    points[start + corner].co = origin + Vector((side * (.013 - .012 * band), along + band * .143, height))
        for ring, width in ((456, .92), (462, .85), (468, .83), (474, .94), (480, 1.55), (486, .82)):
            reshape(points, range(ring, ring + 6), (width, 1, width))
    for poly in mesh.polygons:
        first = min(poly.vertices)
        local = first - 175 if 281 <= first < 456 else first
        if 64 <= first < 88:
            poly.material_index = mesh.materials.find('mask')
        elif local == 121:
            poly.material_index = mesh.materials.find('jade')
        elif 137 <= local < 161:
            poly.material_index = mesh.materials.find('mantle' if (local - 137) % 8 == 0 else 'jade')
        elif 161 <= local < 173 or 480 <= first < 486 or local in (106, 118) or 191 <= local < 197 or 245 <= local < 251:
            poly.material_index = mesh.materials.find('jade')
        elif 486 <= first < 492:
            poly.material_index = mesh.materials.find('amber')
        name = mesh.materials[poly.material_index].name
        if name not in tiles:
            continue
        column, row = tiles[name]
        for loop in poly.loop_indices:
            coord = mesh.uv_layers.active.data[loop].uv
            horizontal, vertical = coord.x, 1 - coord.y
            if name == 'mantle':
                corner = mesh.loops[loop].vertex_index - first
                horizontal = .5 if corner in (0, 3) else int(first >= 312)
                vertical = ((local - 137) // 8 + int(corner >= 2)) / 3
            elif 137 <= local < 161:
                corner = mesh.loops[loop].vertex_index - first
                horizontal = ((local - 137) // 8 + int(corner >= 2)) / 3
                vertical = .50 if corner in (1, 2) else .05
            elif 191 <= local < 197 or 245 <= local < 251:
                horizontal, vertical = round(vertical * 6) % 2, .08 if horizontal < .9 else .49
            elif name == 'pelt' and len(set(poly.vertices)) == 4 and max(poly.vertices) - first < 8:
                horizontal = .1 + horizontal * .31
                vertical = .44 + vertical * .32
            elif name == 'mask':
                point = mesh.shape_keys.key_blocks[0].data[mesh.loops[loop].vertex_index].co
                horizontal = max(0, min(1, .5 - point.x / .71))
                vertical = max(0, min(1, (1.548 - point.z) / .594))
            coord.xy = ((column + .035 + horizontal * .93) / 2, 1 - (row + .035 + vertical * .93) / 2)


output, texture_path = sys.argv[sys.argv.index('--') + 1:]
obj = next(item for item in bpy.context.scene.objects if item.type == 'MESH')
image = bpy.data.images.load(str(Path(texture_path).resolve()))
image.pack()
image.filepath = '//' + image.name
{'Explorer': explorer, 'Guardian': guardian}[obj.name](obj.data, image)
for vertex, source in zip(obj.data.vertices, obj.data.shape_keys.key_blocks[0].data):
    vertex.co = source.co
obj.data.update()
bpy.context.preferences.filepaths.save_version = 0
bpy.ops.wm.save_as_mainfile(filepath=str(Path(output).resolve()), compress=True, relative_remap=False)
