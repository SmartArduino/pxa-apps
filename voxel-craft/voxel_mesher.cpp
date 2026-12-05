// Camera transform, face culling and per-texture triangle batching.
#include "voxel_mesher.hpp"
#include "voxel_items.hpp"
#include "voxel_survival.hpp"
#include "voxel_atmosphere.hpp"
#include "../common/voxel_benchmark.h"
#include <pxa/game3d_camera.hpp>
#if VOXEL_PROFILE
#include <pxa/profile_clock.hpp>
#include <cstring>
#endif
#include "voxel_draw_path.hpp"
#include "voxel_occlusion.hpp"
#include "voxel_projective.hpp"
#include "voxel_lod_colors.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <type_traits>

#ifndef VOXEL_FIXED_ATTRIBUTES
#define VOXEL_FIXED_ATTRIBUTES 1
#endif

namespace voxel {
namespace {

constexpr int kBatchVertices = 384;
std::array<pxa::game::Vertex, kBatchVertices> g_batch{};
std::size_t g_batch_count = 0;
struct BatchStyle {
    std::uint16_t color = 0;
    std::uint8_t slot = 0;
    // 1: solid, 2: affine, 4: cutout. All batches share the depth buffer.
    std::uint8_t flags = 0;
    bool operator==(const BatchStyle&) const = default;
};
BatchStyle g_batch_style{};

#if VOXEL_PROFILE
// This is in-process diagnostic staging, not a PXA packet. Keep its native
// header typed and copy it without alignment/aliasing assumptions.
struct PreparedHeader {
    std::uint8_t kind, flags, slot, reserved;
    std::uint16_t bytes, color, vertices, reserved2;
};
static_assert(sizeof(PreparedHeader) == 12);
#endif

/* Face order: +Y, +X, -Z, -Y, -X, +Z. The value selects a row of the
 * 16-level lit palette (row 0 is full brightness, row 15 is black). */
constexpr std::uint8_t kFaceLight[6] = {0, 3, 2, 6, 4, 2};

// All world tiles repeat every 16 texels. Giving the interpolator a local
// repeat origin limits the error from rounding large u/z or v/z values.
void center_repeated_uv(std::span<pxa::game::Vertex> vertices) noexcept {
    int left=vertices[0].u_q4,right=left,top=vertices[0].v_q4,bottom=top;
    for(const auto& vertex:vertices.subspan(1)){
        left=std::min(left,int(vertex.u_q4));right=std::max(right,int(vertex.u_q4));
        top=std::min(top,int(vertex.v_q4));bottom=std::max(bottom,int(vertex.v_q4));
    }
    const int u0=repeat_origin_q4(left,right),v0=repeat_origin_q4(top,bottom);
    for(auto& vertex:vertices){
        vertex.u_q4=std::int16_t(vertex.u_q4-u0);
        vertex.v_q4=std::int16_t(vertex.v_q4-v0);
    }
}

void flush_batch(pxa::game::Frame& frame, DrawStats& stats) noexcept {
    if (g_batch_count < 3) {
        g_batch_count = 0;
        return;
    }
    const auto vertices = std::span<const pxa::game::Vertex>{g_batch.data(), g_batch_count};
    if (g_batch_style.flags & 1) {
        frame.solid_triangles(vertices, {g_batch_style.color});
    } else {
        // Clipped polygons use triangles in the same depth buffer.
        frame.triangles({g_batch_style.slot}, vertices,
                       {.affine_uv = bool(g_batch_style.flags & 2),
                        .transparent_index0 = bool(g_batch_style.flags & 4),
                        .lit_palette = true});
    }
    ++stats.batches;
    g_batch_count = 0;
}

void push(pxa::game::Frame& frame, DrawStats& stats, BatchStyle style,
          std::span<const pxa::game::Vertex> vertices) noexcept {
    if (style != g_batch_style ||
        g_batch_count + vertices.size() > kBatchVertices)
        flush_batch(frame, stats);
    g_batch_style = style;
    for (const auto& vertex : vertices) {
        if (g_batch_count >= kBatchVertices) break;
        g_batch[g_batch_count++] = vertex;
    }
}

}  // namespace

void Camera::to_camera(float wx, float wy, float wz,
                       pxa::game3d::Vec3& out) const noexcept {
    out=pxa::game3d::CameraBasis::from_pose({x,y,z},yaw,pitch).to_view({wx,wy,wz});
}

void Camera::forward(float& dx, float& dy, float& dz) const noexcept {
    const float cp = std::cos(pitch);
    dx = std::sin(yaw) * cp;
    dy = -std::sin(pitch);
    dz = std::cos(yaw) * cp;
}

void Camera::right(float& dx, float& dz) const noexcept {
    dx = std::cos(yaw);
    dz = -std::sin(yaw);
}

// Greedy rectangles can meet in a T. Their independently rounded Q4 edges
// can miss a pixel center even with a half-open raster rule. Offset opaque
// coverage by two subpixel units after visibility testing, before subdivision.
template<std::size_t Extent>
static void seal_edges(std::span<pxa::game::Vertex,Extent> points,int width,int height,int quad_area=0) noexcept {
    struct Edge {float x,y,radius;};
    std::array<Edge,pxa::game3d::Projector::max_polygon_vertices> edges;
    float winding=float(quad_area);
    bool oblique=false;
    for(unsigned i=0;i<points.size();++i){
        const auto& a=points[i];const auto& b=points[i+1==points.size()?0:i+1];
        const int dx=b.x_q4-a.x_q4,dy=b.y_q4-a.y_q4;
        edges[i]={float(dy),float(-dx),float(std::abs(dx)+std::abs(dy))};
        if constexpr(Extent!=4)
            winding+=float(a.x_q4-points[0].x_q4)*dy-float(a.y_q4-points[0].y_q4)*dx;
        oblique|=dx!=0&&dy!=0;
    }
    if(!oblique||winding==0)return;
    auto prev=edges[points.size()-1];
    for(unsigned i=0;i<points.size();++i){
        auto next=edges[i];
        const float cross=prev.x*next.y-prev.y*next.x;
        if(cross!=0){
            // The offset is round(2*n/cross), clamped to four Q4 units.
            // Compare its four half-integer boundaries before dividing.
            const float quarter=std::fabs(cross)*.25f;
            const bool flip=(cross<0)!=(winding<0);
            const auto offset=[&](float n){
                const float a=std::fabs(n);
                const int magnitude=a<3*quarter?int(a>=quarter):2+int(a>=5*quarter)+int(a>=7*quarter);
                return ((n<0)!=flip)?-magnitude:magnitude;
            };
            const int dx=offset(prev.radius*next.y-next.radius*prev.y);
            const int dy=offset(prev.x*next.radius-next.x*prev.radius);
            auto& v=points[i];
            v.x_q4=std::clamp(v.x_q4+dx,0,width*16);
            v.y_q4=std::clamp(v.y_q4+dy,0,height*16);
        }
        prev=next;
    }
}

DrawStats draw_world(pxa::game::Frame& frame,
                     const pxa::game3d::Projector& projector,
                     const World& world, const Camera& camera,
                     const DrawBudget& budget) noexcept {
    DrawStats stats;
#if VOXEL_PROFILE
    const auto geometry_begin=pxa::profile_short_tick();
    std::size_t prepared_used=0;
    auto prepare=[&](BatchStyle style,std::span<const pxa::game::Vertex> vertices,unsigned kind) {
        // A clipped perimeter expands to quad records. Reserve their complete
        // wire size, plus padding, so encoding cannot overwrite unread IR.
        const auto encoded = kind == 5 ? 56 * (vertices.size() == 4 ? 1 : vertices.size()-2) : 0;
        const auto bytes=std::max(12+vertices.size_bytes(),encoded+4);
        if(bytes>budget.staging.size()-prepared_used ||
           frame.bytes_used()+prepared_used+bytes>budget.max_bytes) return false;
        auto* p=budget.staging.data()+prepared_used;
        const PreparedHeader header{static_cast<std::uint8_t>(kind),style.flags,style.slot,0,
            static_cast<std::uint16_t>(bytes),style.color,
            static_cast<std::uint16_t>(vertices.size()),0};
        std::memcpy(p,&header,sizeof(header));
        // Diagnostic vertices share the final command buffer. Their native
        // padding never escapes: Frame writes the wire's reserved byte as zero.
        std::memcpy(p+12,vertices.data(),vertices.size_bytes());
        prepared_used+=bytes;return true;
    };
#endif
    g_batch_count = 0;
    g_batch_style = {};

    auto submit=[&](BatchStyle style,std::span<const pxa::game::Vertex> vertices,bool painter){
        const auto count=vertices.size();
        const auto face_bytes=painter?56*(count==4?1:count-2):12+(count-2)*36;
        if(frame.bytes_used()+g_batch_count*12+12+face_bytes>budget.max_bytes)return false;
#if VOXEL_PROFILE
        if(!budget.staging.empty()&&painter)return prepare(style,vertices,5);
#endif
        if(painter){
            flush_batch(frame,stats);
            if(style.flags&1)frame.solid_depth_polygon(vertices,{style.color});
            else frame.textured_depth_polygon({style.slot},vertices,
                {.affine_uv=bool(style.flags&2),.transparent_index0=bool(style.flags&4)});
            stats.batches+=count==4?1:count-2;
            return true;
        }
        std::array<pxa::game::Vertex,24> fan;
        std::size_t used=0;
        for(std::size_t i=1;i+1<count;++i){
            const auto &a=vertices[0],&b=vertices[i],&c=vertices[i+1];
            const auto area=(b.x_q4-a.x_q4)*(c.y_q4-a.y_q4)-(b.y_q4-a.y_q4)*(c.x_q4-a.x_q4);
            if(!area)continue;
            fan[used++]=a;fan[used++]=b;fan[used++]=c;
        }
        const auto triangles=std::span{fan}.first(used);
        if(triangles.empty())return true;
#if VOXEL_PROFILE
        if(!budget.staging.empty())return prepare(style,triangles,3);
#endif
        push(frame,stats,style,triangles);
        return true;
    };

    const auto basis=pxa::game3d::CameraBasis::from_pose(
        {camera.x,camera.y,camera.z},camera.yaw,camera.pitch);
    const float max_distance = budget.max_distance;
    const float horizontal = static_cast<float>(budget.width) / (2 * budget.focal);
    const float vertical = static_cast<float>(budget.height) / (2 * budget.focal);
    const float inverse_focal_q4=1.f/(16.f*budget.focal);
    auto to_camera = [&](float wx,float wy,float wz) { return basis.to_view({wx,wy,wz}); };
    const auto& axes = basis.axes;
    std::array<std::array<pxa::game3d::Vec3,kChunkSize+1>,3> offsets;
    for(unsigned axis=0;axis<axes.size();++axis)
        for(int i=0;i<=kChunkSize;++i)
            offsets[axis][i]={axes[axis].x*i,axes[axis].y*i,axes[axis].z*i};
    // Support radii for the actual world-aligned box against each view plane.
    // Reuse these absolute axis terms for all the smaller face rectangles.
    struct Extents { float z, left, right, top, bottom; };
    std::array<Extents, 3> extent;
    for (int axis=0; axis<3; ++axis) {
        const auto a=axes[axis];
        extent[axis]={std::fabs(a.z),std::fabs(a.x+a.z*horizontal),
            std::fabs(a.x-a.z*horizontal),std::fabs(a.y+a.z*vertical),
            std::fabs(a.y-a.z*vertical)};
    }
    constexpr float half=kChunkSize*.5f;
    const auto& [ex,ey,ez]=extent;
    const Extents chunk_extent{half*(ex.z+ey.z+ez.z),half*(ex.left+ey.left+ez.left),
        half*(ex.right+ey.right+ez.right),half*(ex.top+ey.top+ez.top),
        half*(ex.bottom+ey.bottom+ez.bottom)};
    constexpr float guard=.001f; // Account for scalar rounding at shared planes.
    const auto outside=[&](pxa::game3d::Vec3 c,const Extents& e) {
        return c.z+e.z<.25f-guard || c.z-e.z>max_distance+guard ||
            -c.x-c.z*horizontal>e.left+guard || c.x-c.z*horizontal>e.right+guard ||
            -c.y-c.z*vertical>e.top+guard || c.y-c.z*vertical>e.bottom+guard;
    };
    const auto inside_chunk=[&](pxa::game3d::Vec3 c){
        return c.z-chunk_extent.z>.25f+guard && c.z+chunk_extent.z<max_distance-guard &&
            c.x+c.z*horizontal>chunk_extent.left+guard && c.z*horizontal-c.x>chunk_extent.right+guard &&
            c.y+c.z*vertical>chunk_extent.top+guard && c.z*vertical-c.y>chunk_extent.bottom+guard;
    };
    // Greedy faces have integer extents. Reuse their projected half-axis
    // radii for every rectangle of the same width or height this frame.
    std::array<std::array<Extents,kChunkSize+1>,3> radii;
    for(unsigned axis=0;axis<extent.size();++axis){
        const auto e=extent[axis];
        for(int n=1;n<=kChunkSize;++n){
            const float r=n*.5f;
            radii[axis][n]={r*e.z,r*e.left,r*e.right,r*e.top,r*e.bottom};
        }
    }

    /* Front-to-back chunks reduce overdraw. Every terrain primitive uses the
     * same depth buffer, including clipped faces and palette-lighting tiers. */
    struct ChunkRef {
        std::int16_t cx,cy,cz;
        bool inside;
        float distance;
    };
    constexpr int kMaxChunks = kStreamChunks * kChunksY * kStreamChunks;
    std::array<ChunkRef, kMaxChunks> chunks;
    int chunk_count = 0;
    auto chunk_range=[&](float eye,unsigned axis,int count){
        const auto& a=axes[axis];
        const float span=horizontal*std::fabs(a.x)+vertical*std::fabs(a.y);
        const auto bound=[&](float v){return std::clamp(int(v/kChunkSize),0,count-1);};
        const float low=a.z-span,high=a.z+span;
        return std::pair{bound(eye+std::min(low*.25f,low*max_distance)-guard),
                         bound(eye+std::max(high*.25f,high*max_distance)+guard)};
    };
    const auto [min_x,max_x]=chunk_range(camera.x,0,world.chunks_across());
    const auto [min_y,max_y]=chunk_range(camera.y,1,kChunksY);
    const auto [min_z,max_z]=chunk_range(camera.z,2,world.chunks_across());
    for (int cx = min_x; cx <= max_x; ++cx) {
        for (int cy = min_y; cy <= max_y; ++cy) {
            for (int cz = min_z; cz <= max_z; ++cz) {
                if(!world.resident(cx,cz))continue;
                const float center_x =
                    static_cast<float>(cx * kChunkSize) + kChunkSize * 0.5f;
                const float center_y =
                    static_cast<float>(cy * kChunkSize) + kChunkSize * 0.5f;
                const float center_z =
                    static_cast<float>(cz * kChunkSize) + kChunkSize * 0.5f;
                const auto center=to_camera(center_x,center_y,center_z);
                if(outside(center,chunk_extent))continue;
                // Sort by the closest possible depth rather than by radial
                // distance. Large foreground spans then reject farther pixels.
                chunks[chunk_count++]={std::int16_t(cx),std::int16_t(cy),
                    std::int16_t(cz),inside_chunk(center),center.z};
            }
        }
    }
    std::sort(chunks.begin(), chunks.begin() + chunk_count,
              [](const ChunkRef& a, const ChunkRef& b) {
                  return a.distance < b.distance;
              });

    using MeshVertex = std::conditional_t<VOXEL_FIXED_ATTRIBUTES,
        pxa::game3d::FixedMeshVertex, pxa::game3d::MeshVertex>;
    using Attribute = std::conditional_t<VOXEL_FIXED_ATTRIBUTES, std::int16_t, float>;
    using Light = std::conditional_t<VOXEL_FIXED_ATTRIBUTES, std::uint8_t, float>;
    OcclusionTiles occlusion(budget.width,budget.height);
    std::array<MeshVertex, 4> polygon{};
    std::array<pxa::game::Vertex, pxa::game3d::Projector::max_polygon_vertices> projected{};
    ProjectiveFace::Points patch_vertices;
    const auto atmosphere=budget.underwater?3u:sky_phase(budget.ambient_darkness);
    std::array<unsigned,6> face_light;
    for(unsigned face=0;face<face_light.size();++face)
        face_light[face]=VOXEL_BENCH_SCENE?0u:std::min(kLodLightRows-1,
            unsigned(budget.ambient_darkness)+(budget.lit_palette?kFaceLight[face]:0));
    for (int index = 0; index < chunk_count; ++index) {
        const auto& ref = chunks[index];
        const float base_x = static_cast<float>(ref.cx * kChunkSize);
        const float base_y = static_cast<float>(ref.cy * kChunkSize);
        const float base_z = static_cast<float>(ref.cz * kChunkSize);
        const auto chunk_origin=to_camera(base_x,base_y,base_z);
        auto draw_face=[&](const MeshQuad& quad) noexcept {
            // Cull before constructing any corners or UVs. About half the
            // cached faces face away, so their vertex work is entirely wasted.
            const unsigned face_plane = quad.plane +
                (quad.face == 0 || quad.face == 1 || quad.face == 5 ? 1 : 0);
            const bool plant=quad.slot==10||quad.slot==11||quad.slot==22;
            if(plant&&(quad.face==0||quad.face==3)){++stats.faces_culled;return true;}
            const float drop=quad.water_drop*.125f;
            const float surface=plant?quad.plane+.5f:float(face_plane)-(quad.face==0?drop:0.f);
            const bool front = quad.face == 0 ? camera.y > base_y + surface :
                               quad.face == 3 ? camera.y < base_y + surface :
                               quad.face == 1 ? camera.x > base_x + surface :
                               quad.face == 4 ? camera.x < base_x + surface :
                               quad.face == 2 ? camera.z < base_z + surface :
                                                camera.z > base_z + surface;
            if (!front) { ++stats.faces_culled; return true; }
            const bool horizontal_face = quad.face == 0 || quad.face == 3;
            const bool x_face = quad.face == 1 || quad.face == 4;
            const int ui=x_face?2:0,vi=horizontal_face?2:1;
            const auto ox=offsets[0][x_face?face_plane:quad.u];
            const auto oy=offsets[1][horizontal_face?face_plane:quad.v];
            const auto oz=offsets[2][horizontal_face?quad.v:x_face?quad.u:face_plane];
            pxa::game3d::Vec3 origin{chunk_origin.x+ox.x+oy.x+oz.x,
                chunk_origin.y+ox.y+oy.y+oz.y,chunk_origin.z+ox.z+oy.z+oz.z};
            if(plant){
                const auto axis=axes[x_face?0:2];const float shift=surface-face_plane;
                origin.x+=axis.x*shift;origin.y+=axis.y*shift;origin.z+=axis.z*shift;
            }
            const auto& du=offsets[ui][quad.width];
            auto dv=offsets[vi][quad.height];
            if(quad.water_drop){
                auto& vertex=horizontal_face?origin:dv;
                vertex.x-=axes[1].x*drop;vertex.y-=axes[1].y*drop;vertex.z-=axes[1].z*drop;
            }
            const float center_z=origin.z+(du.z+dv.z)*.5f;
            if(!ref.inside){
                const auto& u=radii[ui][quad.width];
                const auto& v=radii[vi][quad.height];
                if(outside({origin.x+(du.x+dv.x)*.5f,origin.y+(du.y+dv.y)*.5f,center_z},
                           {u.z+v.z,u.left+v.left,u.right+v.right,u.top+v.top,u.bottom+v.bottom})){
                    ++stats.faces_culled;return true;
                }
            }
            const auto light_row=face_light[quad.face];
            const auto fog=budget.underwater?1u+unsigned(center_z>max_distance*.4f)+unsigned(center_z>max_distance*.7f):
                budget.fog?fog_band(center_z,max_distance):0u;
            const auto light=static_cast<Light>(fog_palette_row(light_row,atmosphere,fog));
            constexpr int uv_scale = VOXEL_FIXED_ATTRIBUTES ? 256 : 16;
            const auto bottom_v = static_cast<Attribute>(quad.height * uv_scale);
            const auto right_u = static_cast<Attribute>(quad.width * uv_scale);
            const Attribute top_v = 0;
            polygon = {{
                {origin, 0, bottom_v, light},
                {{origin.x + du.x, origin.y + du.y, origin.z + du.z}, right_u, bottom_v, light},
                {{origin.x + du.x + dv.x, origin.y + du.y + dv.y, origin.z + du.z + dv.z}, right_u, top_v, light},
                {{origin.x + dv.x, origin.y + dv.y, origin.z + dv.z}, 0, top_v, light}}};
#if VOXEL_FIXED_ATTRIBUTES
            auto count = projector.project_polygon_fixed(polygon, projected);
#else
            auto count = projector.project_polygon(polygon, projected);
#endif
            if (!count || *count < 3) { ++stats.faces_culled; return true; }
            int quad_area=0;
            if (*count == 4) {
                // Projector bounds screen Q4 coordinates to [0,32752]. A
                // convex perimeter's doubled area fits int32, avoiding AOT
                // int64 multiplication while rejecting wire-rounded slivers.
                const auto& a=projected[0];
                auto area=[&](const auto& b,const auto& c) {
                    return (b.x_q4-a.x_q4)*(c.y_q4-a.y_q4)-
                           (b.y_q4-a.y_q4)*(c.x_q4-a.x_q4);
                };
                quad_area=area(projected[1],projected[2])+area(projected[2],projected[3]);
                if (quad_area==0) {
                    ++stats.faces_culled;return true;
                }
            }
            const bool dense=budget.dense_leaves&&quad.foliage;
            const bool cutout=quad.cutout&&!dense;
            const auto slot=std::uint8_t(dense?kDenseLeavesSlot:quad.slot);
            const auto perimeter=std::span{projected}.first(*count);
            if(budget.occlusion&&occlusion.hidden(perimeter,!cutout)){
                ++stats.occluded_faces;return true;
            }
            const unsigned axis=horizontal_face?1:x_face?0:2;
            const auto& normal=axes[axis];
            const bool constant_depth=normal.x==0&&normal.y==0;
            auto path=budget.cheap_paths&&(!cutout||!budget.exact_cutouts)
                ? pxa::game3d::choose_material_path(perimeter,
                      std::max(quad.width,quad.height)*16u,cutout,
                      {.solid_extent_q4=budget.solid_extent_q4})
                : DrawPath::perspective;
            if(budget.precise_depth&&constant_depth&&path==DrawPath::perspective)
                path=DrawPath::affine;
            if(budget.precise_depth && !cutout){
                if(*count==4)seal_edges(perimeter.first<4>(),budget.width,budget.height,quad_area);
                else seal_edges(perimeter,budget.width,budget.height);
            }
            if(budget.precise_depth)encode_scene_depth(perimeter);
            const std::uint16_t color=path==DrawPath::solid?
                blend565(kLodColors[quad.slot*kLodLightRows+light_row],kFogColors[atmosphere],
                         kFogWeights[fog],8):0;
            const BatchStyle style{static_cast<std::uint16_t>(path == DrawPath::solid ? color : 0), slot,
                static_cast<std::uint8_t>((path == DrawPath::solid ? 1 : 0) |
                                         (path == DrawPath::affine ? 2 : 0) |
                                         (cutout ? 4 : 0))};
            auto paint=[&](std::span<pxa::game::Vertex> piece,bool patch_affine=false){
                auto material=style;
                if(patch_affine)material.flags|=2;
                return submit(material,piece,budget.painter);
            };
            bool accepted=false;
            if(stats.faces_drawn<budget.max_faces){
                if(budget.precise_depth&&budget.painter&&path==DrawPath::perspective){
                    const float distance=horizontal_face?base_y+surface-camera.y:
                        x_face?base_x+surface-camera.x:base_z+surface-camera.z;
                    const float u_origin=(x_face?camera.z-base_z:camera.x-base_x)-quad.u;
                    const float v_origin=(horizontal_face?base_z-camera.z:base_y-camera.y)+quad.v+quad.height;
                    const ProjectiveFace face{normal,axes[ui],axes[vi],distance,u_origin,v_origin,inverse_focal_q4,
                        budget.width*8,budget.height*8,budget.cheap_paths&&(!cutout||!budget.exact_cutouts)};
                    auto used=frame.bytes_used()+g_batch_count*12+12;
#if VOXEL_PROFILE
                    used+=prepared_used;
#endif
                    const auto available=budget.max_bytes-std::min<std::size_t>(used,budget.max_bytes);
                    unsigned splits=5;
                    // Each cut adds at most two triangles to the original
                    // fan. Reserve the whole face so a full list cannot
                    // leave one half of a visible foreground face missing.
                    while(splits&&60*(*count-2+2*((1u<<splits)-1))>available)--splits;
                    accepted=face.draw(perimeter,std::uint8_t(light),splits,patch_vertices,paint);
                }else{
                    if(budget.precise_depth&&path!=DrawPath::solid)center_repeated_uv(perimeter);
                    accepted=paint(perimeter);
                }
            }
            if(!accepted){
                stats.exhausted=true;
                return false;
            }
            ++stats.faces_drawn;
            stats.solid_faces += path == DrawPath::solid;
            stats.affine_faces += path == DrawPath::affine;
            return true;
        };
        if(!world.visit_chunk(ref.cx,ref.cy,ref.cz,draw_face))break;
    }
#if VOXEL_PROFILE
    if(!budget.staging.empty()) {
        const auto encode_begin=pxa::profile_short_tick();
        stats.geometry_us=pxa::profile_short_us(geometry_begin,encode_begin);
        for(std::size_t offset=0;offset<prepared_used;) {
            const auto* p=budget.staging.data()+offset;
            PreparedHeader header;
            std::memcpy(&header,p,sizeof(header));
            const bool polygon=header.kind==5;
            const BatchStyle style{header.color,header.slot,header.flags};
            const auto vertices=header.vertices;
            const auto size=header.bytes;
            if(polygon) {
                // Read a record before Frame overwrites it. Encoded quads are
                // four bytes smaller; triangle batches only shrink on merging.
                std::array<pxa::game::Vertex,10> copied;
                std::memcpy(copied.data(),p+12,vertices*sizeof(pxa::game::Vertex));
                offset+=size;
                flush_batch(frame,stats);
                const auto perimeter=std::span{copied}.first(vertices);
                if(vertices==4) {
                    const std::array<pxa::game::Vertex,4> quad_vertices{
                        copied[0],copied[1],copied[2],copied[3]};
                    if(style.flags & 1) frame.solid_depth_quad(quad_vertices,{style.color},true);
                    else frame.textured_quad({style.slot},quad_vertices,
                        {.affine_uv=bool(style.flags & 2),.painter=true,
                         .transparent_index0=bool(style.flags & 4),.lit_palette=true});
                } else if(style.flags & 1) frame.solid_depth_polygon(perimeter,{style.color});
                else frame.textured_depth_polygon({style.slot},perimeter,{.affine_uv=bool(style.flags & 2),
                    .painter=true,.transparent_index0=bool(style.flags & 4),.lit_palette=true});
                stats.batches += vertices == 4 ? 1 : vertices - 2;
            } else {
                // Each source record is fully copied before a batch can flush,
                // so overlapping source/destination storage remains safe.
                std::array<pxa::game::Vertex,24> copied;
                std::memcpy(copied.data(),p+12,vertices*sizeof(pxa::game::Vertex));
                offset+=size;
                for(unsigned i=0;i<vertices;i+=3) {
                    const std::array<pxa::game::Vertex,3> triangle{copied[i],copied[i+1],copied[i+2]};
                    const auto& a=triangle[0];const auto& b=triangle[1];const auto& c=triangle[2];
                    const auto area=std::int64_t(b.x_q4-a.x_q4)*(c.y_q4-a.y_q4)-
                                    std::int64_t(b.y_q4-a.y_q4)*(c.x_q4-a.x_q4);
                    if(area) push(frame,stats,style,triangle);
                }
            }
        }
        flush_batch(frame,stats);
        stats.encode_us=pxa::profile_short_us(encode_begin,pxa::profile_short_tick());
        return stats;
    }
#endif
    flush_batch(frame, stats);
    return stats;
}

void draw_particles(pxa::game::Frame& frame,
                    const pxa::game3d::Projector& projector,
                    const Camera& camera,
                    std::span<const Particle> particles, bool precise_depth,std::size_t limit) noexcept {
    using namespace pxa::game3d;
    if(std::none_of(particles.begin(),particles.end(),[](const Particle& p){return p.life>0;}))return;
    const auto basis=CameraBasis::from_pose({camera.x,camera.y,camera.z},camera.yaw,camera.pitch);
    std::array<pxa::game::Vertex,Projector::max_polygon_vertices> projected;
    for(const auto& p:particles){
        if(p.life<=0)continue;
        const auto c=basis.to_view({p.x,p.y,p.z});
        if(c.z<.30f)continue;
        const float size=p.kind==ParticleKind::spark?.60f:1.f;
        const float half=size*(.042f+.014f*((p.patch>>4)&3))*std::min(1.f,p.life*9);
        const float u=4*(p.patch&3),v=4*((p.patch>>2)&3),light=(p.patch>>6)&3;
        const std::array<MeshVertex,4> quad{{
            {{c.x-half,c.y-half,c.z},u,v,light},{{c.x+half,c.y-half,c.z},u+3.9375f,v,light},
            {{c.x+half,c.y+half,c.z},u+3.9375f,v+3.9375f,light},{{c.x-half,c.y+half,c.z},u,v+3.9375f,light}}};
        auto count=projector.project_polygon(quad,projected);
        if(!count||*count<3)continue;
        if(frame.bytes_used()+56*(*count==4?1:*count-2)>limit)return;
        auto vertices=std::span{projected}.first(*count);
        if(precise_depth)encode_scene_depth(vertices);
        if(p.kind==ParticleKind::chip)
            frame.textured_depth_polygon({p.slot},vertices,{.affine_uv=true,.transparent_index0=true});
        else{
            const std::uint16_t color=p.kind==ParticleKind::drop?((p.patch&1)?0x859f:0x54de):
                                      (p.life>.18f?0xffad:0xfd03);
            frame.solid_depth_polygon(vertices,{color});
        }
    }
}

void draw_creatures(pxa::game::Frame& frame, const pxa::game3d::Projector& projector,
                    const Camera& eye, std::span<const Creature> creatures,
                    const DrawBudget& budget, std::size_t limit) noexcept {
    using namespace pxa::game3d;
    const auto basis=CameraBasis::from_pose({eye.x,eye.y,eye.z},eye.yaw,eye.pitch);
    constexpr int faces[6][4]={{2,3,7,6},{1,5,7,3},{0,1,3,2},
                                {0,4,5,1},{0,2,6,4},{4,6,7,5}};
    constexpr unsigned face_light[]={0,3,2,6,4,2};
    const float half_width=budget.width*.5f/projector.focal_length();
    const float half_height=budget.height*.5f/projector.focal_length();
    for(const auto& mob:creatures){
        if(!mob.active()&&!mob.loot&&mob.flash<=0)continue;
        const auto center=basis.to_view({mob.x,mob.y+.4f,mob.z});
        // All four body parts fit within one block of this center, in any orientation.
        const float far_edge=center.z+1.f;
        if(far_edge<=0||center.z>budget.max_distance+1.f||
           std::fabs(center.x)>half_width*far_edge+1.f||
           std::fabs(center.y)>half_height*far_edge+1.f)continue;
        if(mob.loot&&mob.flash<=0){
            // Only a full inventory leaves a loose item. Billboard the same
            // 16-pixel icon the player will see when they pick it up.
            if(frame.bytes_used()+112>limit)return;
            auto c=basis.to_view({mob.x,mob.y+.26f,mob.z});
            const unsigned tile=25+mob.loot-kStick;
            const float u=(tile%8)*16+.5f,v=(tile/8)*16+.5f;
            const float light=float(budget.underwater?fog_palette_row(2,3,1):budget.ambient_darkness);
            std::array<MeshVertex,4> item{{{{c.x-.16f,c.y-.16f,c.z},u,v,light},
                {{c.x+.16f,c.y-.16f,c.z},u+15,v,light},{{c.x+.16f,c.y+.16f,c.z},u+15,v+15,light},
                {{c.x-.16f,c.y+.16f,c.z},u,v+15,light}}};
            std::array<pxa::game::Vertex,Projector::max_polygon_vertices> projected;
            if(auto n=projector.project_polygon(item,projected);n&&*n>=3){
                auto vertices=std::span{projected}.first(*n);
                encode_scene_depth(vertices);
                frame.textured_depth_polygon({kSurvivalAtlas},vertices,{.affine_uv=true,.transparent_index0=true});
            }
            continue;
        }
        const auto boxes=creature_boxes(mob);
        const unsigned front=std::abs(mob.dx)>std::abs(mob.dz)?(mob.dx>0?1:4):(mob.dz>0?5:2);
        for(unsigned part=0;part<(center.z>12.f?2u:4u);++part){
            const auto& box=boxes[part];
            const bool face_visible[]={eye.y>box.hi.y,eye.x>box.hi.x,eye.z<box.lo.z,
                                      eye.y<box.lo.y,eye.x<box.lo.x,eye.z>box.hi.z};
            std::array<MeshVertex,8> corners;
            for(int i=0;i<8;++i)
                corners[i]={basis.to_view({i&1?box.hi.x:box.lo.x,
                    i&2?box.hi.y:box.lo.y,i&4?box.hi.z:box.lo.z}),0,0,0};
            for(unsigned i=0;i<6;++i)if(face_visible[i]){
                const auto& f=faces[i];
                std::array quad{corners[f[0]],corners[f[1]],corners[f[2]],corners[f[3]]};
                const bool horizontal=i==0||i==3;
                const unsigned skin=part>=2?4:horizontal?3:part==1?(i==front?2:1):0;
                const bool shorn=part==0&&mob.kind==CreatureKind::sheep&&mob.produce_wait>0;
                const unsigned tile=shorn?56u:unsigned(mob.kind)*5+skin;
                const float u0=(tile%8)*16+.5f,v0=(tile/8)*16+.5f;
                for(unsigned n=0;n<4;++n){
                    const int corner=f[n];
                    const bool u=i==1||i==4?bool(corner&4):bool(corner&1);
                    const bool v=i==0||i==3?bool(corner&4):!(corner&2);
                    quad[n].u=u0+(u?15:0);quad[n].v=v0+(v?15:0);
                    const auto light=std::min(12u,unsigned(budget.ambient_darkness)+face_light[i]);
                    quad[n].light=float(mob.flash>0?kHurtPaletteRow+light/4:budget.underwater?fog_palette_row(light,3,1u+unsigned(center.z>budget.max_distance*.4f)+unsigned(center.z>budget.max_distance*.7f)):light);
                }
                std::array<pxa::game::Vertex,Projector::max_polygon_vertices> projected;
                if(auto n=projector.project_polygon(quad,projected);n&&*n>=3){
                    if(frame.bytes_used()+56*(*n==4?1:*n-2)>limit)return;
                    encode_scene_depth(std::span{projected}.first(*n));
                    frame.textured_depth_polygon({kSurvivalAtlas},std::span{projected}.first(*n));
                }
            }
        }
    }
}

}  // namespace voxel
