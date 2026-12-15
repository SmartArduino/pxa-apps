// Meshes are in kart-local right/up/forward coordinates, quantized to 1/512 m.
struct MeshPoint {
    int16_t x, y, z;
};
struct MeshFace {
    uint16_t vertex[3];
    uint8_t uv, material;
};
struct MeshUV {
    uint16_t corner[3];
};
struct MeshMaterial {
    uint16_t color;
    uint8_t tile, team_light, two_sided;
};
struct BakedMesh {
    const MeshPoint *points;
    const MeshFace *faces;
    const MeshPoint *poses;
    int vertex_count, face_count, moving, samples;
    float samples_per_second;
};
struct Placement {
    const BakedMesh *mesh;
    float x, y, z, fx, fz, radius, phase;
};
namespace baked {
#include "kart_meshes.inc"
}

struct ProjectedPoint {
    P camera;
    Screen screen;
    unsigned outside;
};
ProjectedPoint mesh_vertices[baked::mesh_capacity];

void draw_authored_mesh(const Model &model, const BakedMesh &mesh, float seconds, unsigned body = 0,
                        float movement = 1.f) {
    // Combine the model and camera bases once. Shared positions and reciprocal
    // depths are transformed once even at a UV seam or material boundary.
    auto camera_point = [&](float x, float y, float z) {
        Vertex v = view.camera(model.p(x, y, z), 0, 0);
        return P{v.x, v.y, v.z};
    };
    P origin = camera_point(0, 0, 0);
    auto basis = [&](P p) {
        return P{(p.x - origin.x) / 512.f, (p.y - origin.y) / 512.f, (p.z - origin.z) / 512.f};
    };
    P x_axis = basis(camera_point(1, 0, 0)), y_axis = basis(camera_point(0, 1, 0)),
      z_axis = basis(camera_point(0, 0, 1));
    float phase = seconds * mesh.samples_per_second;
    int first = int(phase) % mesh.samples, next = (first + 1) % mesh.samples;
    float blend = phase - int(phase);
    for (int i = 0; i < mesh.vertex_count; ++i) {
        const auto &base = mesh.points[i];
        float x = base.x, y = base.y, z = base.z;
        if (i < mesh.moving) {
            const auto &a = mesh.poses[first * mesh.moving + i], &b = mesh.poses[next * mesh.moving + i];
            x += movement * ((a.x - base.x) + blend * (b.x - a.x));
            y += movement * ((a.y - base.y) + blend * (b.y - a.y));
            z += movement * ((a.z - base.z) + blend * (b.z - a.z));
        }
        auto &v = mesh_vertices[i];
        v.camera = {origin.x + x * x_axis.x + y * y_axis.x + z * z_axis.x,
                    origin.y + x * x_axis.y + y * y_axis.y + z * z_axis.y,
                    origin.z + x * x_axis.z + y * y_axis.z + z * z_axis.z};
        v.outside = 16;
        if (v.camera.z >= near_plane) {
            v.screen = projected({v.camera.x, v.camera.y, v.camera.z, 0, 0});
            v.outside = screen_outside(v.screen);
        }
    }
    for (int i = 0; i < mesh.face_count; ++i) {
        const auto &face = mesh.faces[i];
        const auto &a = mesh_vertices[face.vertex[0]], &b = mesh_vertices[face.vertex[1]],
                   &c = mesh_vertices[face.vertex[2]];
        if (a.outside & b.outside & c.outside)
            continue;
        const MeshMaterial &mat = baked::mesh_materials[face.material];
        Paint paint{mat.color, baked::mesh_tiles[mat.tile]};
        bool clipped = (a.outside | b.outside | c.outside) & 16;
        if (!mat.two_sided) {
            if (clipped) {
                P normal = cross(difference(b.camera, a.camera), difference(c.camera, a.camera));
                if (dot(normal, a.camera) >= 0)
                    continue;
            } else if ((b.screen.x - a.screen.x) * (c.screen.y - a.screen.y) <=
                       (b.screen.y - a.screen.y) * (c.screen.x - a.screen.x)) {
                continue;
            }
        }
        if (body && mat.team_light)
            paint = {shade(body, mat.team_light / 255.f)};
        if (clipped) {
            Vertex polygon[3];
            for (int j = 0; j < 3; ++j) {
                P p = mesh_vertices[face.vertex[j]].camera;
                polygon[j] = {p.x, p.y, p.z, float(baked::mesh_uv[face.uv].corner[j] & 31),
                              float(baked::mesh_uv[face.uv].corner[j] >> 5)};
            }
            clipped_face(polygon, 3, paint);
        } else if (paint.tile) {
            Screen tri[3] = {a.screen, b.screen, c.screen};
            for (int j = 0; j < 3; ++j) {
                tri[j].u = (baked::mesh_uv[face.uv].corner[j] & 31) * tri[j].q;
                tri[j].v = (baked::mesh_uv[face.uv].corner[j] >> 5) * tri[j].q;
            }
            triangle(tri[0], tri[1], tri[2], paint);
        } else {
            triangle(a.screen, b.screen, c.screen, paint);
        }
    }
}

void draw_placements(std::span<const Placement> placements, float seconds) {
    for (const auto &p : placements) {
        P centre{p.x, p.y, p.z};
        if (view.visible(centre, p.radius, p.radius > 10 ? 125.f : 85.f))
            draw_authored_mesh(Model(centre, {p.fx, p.fz}), *p.mesh, seconds + p.phase);
    }
}
