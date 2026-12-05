// Camera basis and the voxel face mesher that feeds the GameRender 3D path.
#pragma once

#include <algorithm>
#include <pxa/game.hpp>
#include <pxa/game3d.hpp>

#include "voxel_world.hpp"

namespace voxel {

struct Camera {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float yaw = 0.0f;   /* radians, 0 looks towards +Z */
    float pitch = 0.0f; /* radians, positive looks down */

    bool operator==(const Camera&) const = default;

    void to_camera(float wx, float wy, float wz,
                   pxa::game3d::Vec3& out) const noexcept;
    void forward(float& dx, float& dy, float& dz) const noexcept;
    void right(float& dx, float& dz) const noexcept;
};

inline constexpr std::uint8_t kDenseLeavesSlot=47;

struct DrawBudget {
    /* Viewport description so painter quads can be projected here. */
    std::int32_t width = 296;
    std::int32_t height = 240;
    float focal = 168.0f;
    float max_distance = 30.0f;
    std::uint32_t max_faces = 1500;
    /* Stop feeding the draw list before the host's per-frame budget is used
     * up; the guest command buffer is capped in RenderOptions. */
    std::uint32_t max_bytes = 44000;
    /* Quality tier: use unshaded palette colors when disabled. */
    bool lit_palette = true;
    /* Use the scanline depth kernel, including clipped convex perimeters. */
    bool painter = true;
    bool cheap_paths = true;
    bool occlusion = true;
    bool exact_cutouts = true;
    bool dense_leaves=false;
    bool fog=false,underwater=false;
    bool precise_depth=false;
    std::uint16_t solid_extent_q4 = 64;
    std::uint8_t ambient_darkness = 0;
#if VOXEL_PROFILE
    std::span<std::byte> staging;
#endif
};

// Give the Host's integer reciprocal-depth span steps seven times as
// many units. Every 3D pass uses the same encoding. The .25 near plane
// converts to 9, keeping its reciprocal inside the 16-bit depth buffer.
inline void encode_scene_depth(std::span<pxa::game::Vertex> vertices) noexcept {
    for(auto& vertex:vertices)vertex.depth_q8=std::uint16_t(
        std::max(9u,(unsigned(vertex.depth_q8)+3u)/7u));
}

struct DrawStats {
    std::uint32_t faces_drawn = 0;
    std::uint32_t faces_culled = 0;
    std::uint32_t occluded_faces = 0;
    std::uint32_t batches = 0;
    std::uint32_t affine_faces = 0;
    std::uint32_t solid_faces = 0;
    bool exhausted = false;
#if VOXEL_PROFILE
    std::uint32_t encode_us = 0;
    std::uint32_t geometry_us = 0;
#endif
};

enum class ParticleKind : std::uint8_t { chip,drop,spark };

/* Short-lived block debris: camera-facing chips cut from the source block texture. */
struct Particle {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    float vz = 0.0f;
    float life = 0.0f;
    std::uint8_t slot=0,patch=0;
    ParticleKind kind=ParticleKind::chip;
};

void draw_particles(pxa::game::Frame& frame,
                    const pxa::game3d::Projector& projector,
                    const Camera& camera,
                    std::span<const Particle> particles, bool precise_depth=false, std::size_t limit=SIZE_MAX) noexcept;

DrawStats draw_world(pxa::game::Frame& frame,
                     const pxa::game3d::Projector& projector,
                     const World& world, const Camera& camera,
                     const DrawBudget& budget) noexcept;

}  // namespace voxel
