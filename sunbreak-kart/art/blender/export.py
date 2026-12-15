"""Bake the editable Blender scenes into the kart renderer's indexed mesh tables."""
import argparse
import math
from pathlib import Path
import sys

import bpy
import numpy as np
from mathutils import Vector

SAMPLES = 8
UNITS = 512
LIGHT = Vector((-.45, .25, .86)).normalized()


def srgb(linear):
    v = np.clip(linear, 0, 1)
    return np.where(v <= .0031308, 12.92 * v, 1.055 * v ** (1 / 2.4) - .055)


def rgb565(colors):
    r, g, b = np.moveaxis(np.rint(colors * 255).astype(np.uint16), -1, 0)
    return (r >> 3) << 11 | (g >> 2) << 5 | (b >> 3)


def bake_texture(image):
    w, h = image.size
    if image.source != 'FILE' or not image.packed_file or w % 32 or h % 32:
        raise ValueError(f'{image.name}: pack an RGB image with dimensions divisible by 32')
    pixels = np.empty(w * h * 4, dtype=np.float32)
    image.pixels.foreach_get(pixels)
    # Byte sRGB images expose encoded samples through Image.pixels. Filter in
    # linear light, then write the RGB565 lookup in display space, top row first.
    pixels = pixels.reshape(h, w, 4)[::-1]
    if np.min(pixels[:, :, 3]) < .999:
        raise ValueError(f'{image.name}: this mesh renderer needs an opaque texture')
    rgb = pixels[:, :, :3]
    if not image.is_float and image.colorspace_settings.name == 'sRGB':
        rgb = np.where(rgb <= .04045, rgb / 12.92, ((rgb + .055) / 1.055) ** 2.4)
    elif image.colorspace_settings.name != 'Linear Rec.709':
        raise ValueError(f'{image.name}: expected byte sRGB or linear Rec.709 pixels')
    small = rgb.reshape(32, h // 32, 32, w // 32, 3).mean(axis=(1, 3))
    return rgb565(srgb(small)).ravel().tolist()


def point(v):
    xyz = tuple(round(c * UNITS) for c in (v.x, v.z, v.y))
    if any(abs(c) > 32767 for c in xyz):
        raise ValueError(f'{tuple(v)} outside the local mesh coordinate range')
    return xyz


def brace(values):
    return '{' + ','.join(map(str, values)) + '}'


class Bake:
    def __init__(self):
        self.tiles = {}
        self.uv_sets = {}
        self.materials = {}
        self.tables = []
        self.largest_mesh = 0

    def material(self, mat, normal):
        output = mat.node_tree.get_output_node('ALL') if mat and mat.node_tree else None
        surface = output.inputs['Surface'].links if output else []
        if len(surface) != 1 or surface[0].from_node.type != 'BSDF_PRINCIPLED':
            raise ValueError(f'{mat}: expected a Principled surface')
        color = surface[0].from_node.inputs['Base Color']
        tile = 0
        if color.is_linked:
            node = color.links[0].from_node
            if node.type != 'TEX_IMAGE' or not node.image or node.inputs['Vector'].is_linked:
                raise ValueError(f'{mat.name}: connect the image directly and use the active UV layer')
            image = node.image
            if image.name not in self.tiles:
                self.tiles[image.name] = (len(self.tiles) + 1, bake_texture(image))
            tile = self.tiles[image.name][0]
        illumination = .72 + .28 * max(0, normal.dot(LIGHT))
        tint = int(rgb565(srgb(np.array(color.default_value[:3])) * illumination))
        team = round(illumination * 255) if mat.get('team_paint', False) else 0
        key = (tint, tile, team, int(not mat.use_backface_culling))
        index = self.materials.setdefault(key, len(self.materials))
        if index >= 256:
            raise ValueError('Mesh material table exceeds 256 entries')
        return index, tile

    def array(self, kind, name, rows, per_line=8):
        self.tables.append(f'static constexpr {kind} {name}[] = {{')
        self.tables.extend('    ' + ', '.join(rows[i:i+per_line]) + ',' for i in range(0, len(rows), per_line))
        self.tables.append('};')

    def mesh(self, scene, name):
        bpy.context.window.scene = scene
        group = bpy.data.collections[name]
        objects = sorted((o for o in group.all_objects if o.type == 'MESH'), key=lambda o: o.name)
        start, end = scene.frame_start, scene.frame_end
        if not objects or end <= start:
            raise ValueError(f'{name}: empty mesh or clip')
        poses, faces, topology = [], [], []
        for step in range(SAMPLES + 1):
            t = start + (end - start) * step / SAMPLES
            scene.frame_set(math.floor(t), subframe=t % 1)
            deps = bpy.context.evaluated_depsgraph_get()
            pose = []
            for j, source in enumerate(objects):
                obj = source.evaluated_get(deps)
                data = obj.data
                data.calc_loop_triangles()
                # Use first-frame triangulation throughout the clip. A deforming
                # quad may change Blender's preferred diagonal between frames.
                layout = (len(data.vertices), tuple(tuple(p.vertices) for p in data.polygons))
                if step == 0:
                    topology.append(layout)
                elif layout != topology[j]:
                    raise ValueError(f'{source.name}: animation changes mesh topology')
                coords = [obj.matrix_world @ v.co - group.instance_offset for v in data.vertices]
                base = len(pose)
                if step == 0:
                    for tri in data.loop_triangles:
                        order = list(tri.loops)
                        a, b, c = [coords[data.loops[k].vertex_index] for k in order]
                        n = (b-a).cross(c-a).normalized()
                        if obj.matrix_world.to_3x3().determinant() < 0:
                            n.negate()
                        else:
                            order.reverse()  # Blender Z-up to the game's Y-up swaps handedness.
                        mi, tile = self.material(obj.material_slots[tri.material_index].material, n)
                        ids = [base + data.loops[k].vertex_index for k in order]
                        uvs = []
                        for k in order:
                            if not tile:
                                uvs.append(0)
                                continue
                            if not data.uv_layers.active:
                                raise ValueError(f'{source.name}: missing UV layer')
                            u, v = data.uv_layers.active.data[k].uv
                            if not (-.00001 <= u <= 1.00001 and -.00001 <= v <= 1.00001):
                                raise ValueError(f'{source.name}: keep UVs within the texture')
                            uvs.append(round(31 * u) | (round(31 * (1-v)) << 5))
                        uv_id = self.uv_sets.setdefault(tuple(uvs), len(self.uv_sets))
                        if uv_id >= 256:
                            raise ValueError('More than 256 distinct triangle UV layouts')
                        faces.append((ids, uv_id, mi))
                pose.extend(point(v) for v in coords)
            poses.append(pose)
        if poses[0] != poses.pop():
            raise ValueError(f'{name}: first and last frames must coincide for a seamless loop')
        base = poses[0]
        if not base or len(base) > 1024 or len(faces) > 4096:
            raise ValueError(f'{name}: exceeds the game mesh budget')
        moving = [i for i in range(len(base)) if any(p[i] != base[i] for p in poses[1:])]
        moved = set(moving)
        order = moving + [i for i in range(len(base)) if i not in moved]
        remap = {old: new for new, old in enumerate(order)}
        self.array('MeshPoint', name+'Points', [brace(base[i]) for i in order])
        self.array('MeshFace', name+'Faces', [brace([brace([remap[i] for i in ids]), str(uv), str(m)])
                                               for ids, uv, m in faces], 3)
        if moving:
            self.array('MeshPoint', name+'Poses', [brace(p[i]) for p in poses for i in moving])
        fps = scene.render.fps / scene.render.fps_base
        rate = fps * SAMPLES / (end-start)
        self.tables.append(f'static constexpr BakedMesh {name} = {{{name}Points, {name}Faces, '
                           f'{name+"Poses" if moving else "nullptr"}, {len(base)}, {len(faces)}, '
                           f'{len(moving)}, {SAMPLES}, {rate:.8f}f}};')
        self.largest_mesh = max(self.largest_mesh, len(base))
        print(f'{name}: {len(base)} vertices, {len(faces)} triangles, {len(moving)} animated vertices')
        scene.frame_set(start)

    def layout(self, scene, names):
        bpy.context.window.scene = scene
        placements = []
        for obj in sorted(scene.objects, key=lambda o: o.name):
            if obj.instance_type != 'COLLECTION' or not obj.instance_collection:
                continue
            asset = obj.instance_collection.name
            if asset not in names:
                raise ValueError(f'Unsupported collection instance {asset}')
            position, rot, scale = obj.matrix_world.decompose()
            up = rot @ Vector((0, 0, 1))
            if (scale - Vector((1, 1, 1))).length > .0001 or (up - Vector((0, 0, 1))).length > .0001:
                raise ValueError(f'{obj.name}: placements support translation and yaw')
            forward = rot @ Vector((0, 1, 0))
            radius = max((child.matrix_world @ v.co - obj.instance_collection.instance_offset).length
                         for child in obj.instance_collection.all_objects if child.type == 'MESH'
                         for v in child.data.vertices) + .5
            coords = [position.x, position.z, position.y, forward.x, forward.y, radius, obj.get('phase_seconds', 0)]
            placements.append(brace(['&'+asset] + [f'{x:.6f}f' for x in coords]))
        if not placements:
            raise ValueError(f'{scene.name}: no scene instances')
        self.array('Placement', f'Course{scene["kart_course"]}Props', placements, 1)

    @staticmethod
    def routes(layouts, path):
        def number(value):
            return f'{value:.6f}f'
        routes = []
        for scene in layouts:
            markers = [o for o in scene.objects if o.get('kart_route')]
            height = list(scene.get('kart_height', ()))
            if len(markers) != 1 or markers[0].type != 'MESH' or len(height) != 3:
                raise ValueError(f'{scene.name}: expected waypoint mesh and three height parameters')
            marker = markers[0]
            waypoints = [marker.matrix_world @ vertex.co for vertex in marker.data.vertices]
            if len(waypoints) != 12:
                raise ValueError(f'{scene.name}: the route requires 12 waypoints')
            points = ', '.join(brace([number(p.x), number(p.y)]) for p in waypoints)
            routes.append(f'    {{{{{points}}}, {", ".join(map(number, height))}}},')
        path.write_text('// Generated from Coastal Circuit.blend by export.py.\n'
                        'static constexpr RouteDefinition route_definitions[] = {\n' +
                        '\n'.join(routes) + '\n};\n')

    def write(self, path):
        scenes = list(bpy.data.scenes)
        assets = sorted((s for s in scenes if 'kart_asset' in s), key=lambda s: s['kart_asset'])
        if not assets:
            raise ValueError('No kart_asset scenes')
        for s in assets:
            self.mesh(s, s['kart_asset'])
        layouts = sorted((s for s in scenes if 'kart_course' in s), key=lambda s:s['kart_course'])
        if len(layouts) < 2 or [s['kart_course'] for s in layouts] != list(range(len(layouts))):
            raise ValueError('Expected contiguous course IDs starting at zero')
        for s in layouts:
            self.layout(s, {a['kart_asset'] for a in assets})
        self.tables.append('static constexpr std::span<const Placement> course_placements[] = {' +
                           ', '.join(f'Course{s["kart_course"]}Props' for s in layouts) + '};')
        self.array('MeshUV', 'mesh_uv', [brace([brace(uv)]) for uv in self.uv_sets], 4)
        self.array('MeshMaterial', 'mesh_materials', [brace(k) for k in self.materials], 4)
        for tile, rgb in self.tiles.values():
            self.array('uint16_t', f'mesh_tile_{tile}', list(map(str, rgb)), 16)
        self.tables.append('static constexpr const uint16_t *mesh_tiles[] = {nullptr, ' +
                           ', '.join(f'mesh_tile_{i}' for i in range(1,len(self.tiles)+1)) + '};')
        self.tables.append(f'static constexpr int mesh_capacity = {self.largest_mesh};')
        path.write_text('// Generated from Coastal Circuit.blend by export.py.\n'+'\n'.join(self.tables)+'\n')
        self.routes(layouts, path.with_name('course_routes.inc'))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    Bake().write(parser.parse_args(sys.argv[sys.argv.index('--')+1:]).output)
