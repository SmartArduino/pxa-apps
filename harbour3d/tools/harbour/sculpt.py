"""Create an editable high mesh by subdividing and displacing in metric space."""
import bmesh
import bpy


def sculpt(low, relief, cuts=7, smooth_limit=0.):
    """relief(world_position, world_normal) returns a signed distance in metres.
    UV interpolation is for inspection only. Transfer always uses the low UVs.
    """
    if cuts < 1 or smooth_limit < 0:
        raise ValueError("expected at least one cut and a nonnegative smoothing limit")
    world = low.matrix_world
    inv = world.inverted()
    normals = world.to_3x3().inverted().transposed()
    bm = bmesh.new()
    try:
        bm.from_mesh(low.data)
        # Use the same interpolated cage direction on either side of a seam.
        bm.normal_update()
        channel = bm.verts.layers.float_vector.new("cage_direction")
        for v in bm.verts:
            v[channel] = (normals @ v.normal).normalized()
        bmesh.ops.triangulate(bm, faces=list(bm.faces))
        bmesh.ops.subdivide_edges(bm, edges=list(bm.edges), cuts=cuts, use_grid_fill=True)
        # Relax crease lines before adding the relief. Return to the original
        # normal ray and bound the offset so an open hem cannot shrink away.
        original = {v: world @ v.co for v in bm.verts}
        if smooth_limit:
            interior = [v for v in bm.verts if not v.is_boundary]
            for _ in range(4):
                bmesh.ops.smooth_vert(bm, verts=interior, factor=.55,
                                      use_axis_x=True, use_axis_y=True, use_axis_z=True)
        for v in bm.verts:
            p, n = original[v], v[channel].normalized()
            shift = max(-smooth_limit, min(smooth_limit, (world @ v.co - p).dot(n)))
            v.co = inv @ (p + n * (shift + relief(p, n)))
        bm.verts.layers.float_vector.remove(channel)
        bm.normal_update()
        for f in bm.faces:
            f.smooth = True
        mesh = bpy.data.meshes.new(low.name + "_high")
        for mat in low.data.materials:
            mesh.materials.append(mat)
        bm.to_mesh(mesh)
    finally:
        bm.free()
    if "strip" in mesh.attributes:
        mesh.attributes.remove(mesh.attributes["strip"])
    mesh.update()
    obj = bpy.data.objects.new(low.name + "_high", mesh)
    obj.matrix_world = world
    obj["part"] = low.get("part", 0)
    bpy.context.collection.objects.link(obj)
    return obj
