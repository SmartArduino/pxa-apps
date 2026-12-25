#pragma once
#include "projection.hpp"
#include "rig.hpp"
#include "uv.hpp"
#include <array>
#include <span>

namespace harbour3d {
// Camera space has positive forward Z and positive screen Y down.
// eye and world positions use X right, Y up, Z forward (metres).
struct Camera {
    P eye;
    float s, c, sp, cp;
    Camera(P pos, float yaw, float pitch)
        : eye(pos), s(std::sin(yaw)), c(std::cos(yaw)), sp(std::sin(pitch)), cp(std::cos(pitch)) {}
    P transform(P p) const {
        float x = p.x - eye.x, y = p.y - eye.y, z = p.z - eye.z, d = x * s + z * c;
        return {x * c - z * s, -y * cp - d * sp, d * cp - y * sp};
    }
};

// Draw a convex face through the same clipper and depth mapping as the
// batched mesh path. Both output paths share one depth buffer.
struct Scene : Projection {
    pxa::game::Frame &frame;
    Camera camera;
    Scene(pxa::game::Frame &f, int width, int height, float verticalFov, Camera view)
        : Projection(width, height, verticalFov), frame(f), camera(view) {}
    template <class Emit>
    bool polygon(std::span<const P> vertices, std::span<const Corner> uv, Emit emit) const {
        const auto n = vertices.size();
        if (n < 3 || n > 4 || (!uv.empty() && uv.size() != n))
            return false;
        Screen pts[4], *refs[4];
        Corner attr[4]{};
        for (size_t i = 0; i < n; i++) {
            pts[i] = screen(camera.transform(vertices[i]), i);
            refs[i] = pts + i;
            if (!uv.empty())
                attr[i] = uv[i];
        }
        Wire out[10];
        auto count = encode(out, refs, attr, int(n));
        if (count < 3)
            return false;
        packDepth(out, count);
        emit(std::span<const Wire>{out, count});
        return true;
    }
    bool solid(std::span<const P> vertices, uint16_t rgb565) const {
        return polygon(vertices, {}, [&](auto wire) { frame.solid_depth_polygon(wire, {rgb565}); });
    }
    bool textured(std::span<const P> vertices, std::span<const Corner> uv,
                  pxa::game::AtlasBinding texture, pxa::game::PolygonOptions options = {}) const {
        if (uv.empty())
            return false;
        return polygon(vertices, uv, [&](auto wire) {
            options.affine_uv = shallowUV(wire.data(), wire.size());
            frame.textured_depth_polygon(texture, wire, options);
        });
    }
};

// Fixed simulation intervals with bounded catch-up after a suspended app.
// Return the fraction left over for interpolating the two last poses.
template <unsigned Hertz = 60, unsigned MaxSteps = 6> struct Clock {
    static_assert(Hertz > 0 && MaxSteps > 0);
    uint64_t remainder = 0;
    template <class Update> float tick(uint64_t elapsedUs, Update update) {
        remainder += std::min<uint64_t>(elapsedUs, 1000000ull * MaxSteps / Hertz) * Hertz;
        while (remainder >= 1000000) {
            update(1.f / Hertz);
            remainder -= 1000000;
        }
        return float(remainder) * .000001f;
    }
};
} // namespace harbour3d
