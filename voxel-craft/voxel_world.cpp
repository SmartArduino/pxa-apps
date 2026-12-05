// Block table, value-noise terrain generation and voxel ray casting.
#include "voxel_world.hpp"
#include "../common/voxel_benchmark.h"

#include <bit>
#include <cmath>
#include <cstring>

namespace voxel {
namespace {

/* b00..b44 are ordered as (block - 1) * 3 + face for blocks 1..15. */
constexpr std::uint8_t slot(int block, int face) noexcept {
    return static_cast<std::uint8_t>((block - 1) * 3 + face);
}


constexpr BlockInfo kBlocks[kBlockCount] = {
    {"air", {0, 0, 0}, false, false, false},
    {"grass", {0,1,3}, true, true, false},
    {"dirt", {3,3,3}, true, true, false},
    {"stone", {6,6,6}, true, true, false},
    {"sand", {9,9,9}, true, true, false},
    // Both cut ends share the same log-ring tile. Slot 14 carries the sky ramp.
    {"wood", {slot(5, 0), slot(5, 1), slot(5, 0)}, true, true, false},
    {"leaves", {slot(6, 0), slot(6, 1), slot(6, 2)}, true, false, true},
    {"water", {slot(7, 0), slot(7, 1), slot(7, 2)}, false, false, true},
    {"plank", {21,21,21}, true, true, false},
    {"brick", {slot(9, 0), slot(9, 1), slot(9, 2)}, true, true, false},
    {"glass", {slot(10, 0), slot(10, 1), slot(10, 2)}, true, false, true},
    {"cobble", {slot(11, 0), slot(11, 1), slot(11, 2)}, true, true, false},
    {"table", {slot(12, 0), slot(12, 1), slot(12, 2)}, true, true, false},
    {"snow", {slot(13, 0), slot(13, 1), slot(13, 2)}, true, true, false},
    {"gravel", {slot(14, 0), slot(14, 1), slot(14, 2)}, true, true, false},
    {"cactus", {slot(15, 0), slot(15, 1), slot(15, 2)}, true, true, false},
    {"bush", {slot(6, 0), slot(6, 1), slot(6, 2)}, false, false, true},
    {"flower", {22,22,22}, false, false, true},
    {"wool", {slot(13, 0), slot(13, 1), slot(13, 2)}, true, true, false},
    {"bedrock", {6,6,6}, true, true, false},
    {"coal ore", {2,2,2}, true,true,false},
    {"copper ore", {4,4,4}, true,true,false},
    {"iron ore", {5,5,5}, true,true,false},
    {"furnace", {30,7,30}, true,true,false},
    {"copper block", {8,8,8}, true,true,false},
    {"fern", {10,10,10}, false,false,true},
    {"mushroom", {11,11,11}, false,false,true},
};

std::uint32_t hash_u32(std::uint32_t value) noexcept {
    value ^= value >> 16;
    value *= 0x7feb352dU;
    value ^= value >> 15;
    value *= 0x846ca68bU;
    value ^= value >> 16;
    return value;
}

float hash_unit(int x, int z, std::uint32_t seed) noexcept {
    const std::uint32_t h = hash_u32(static_cast<std::uint32_t>(x) * 0x1000193U ^
                                     static_cast<std::uint32_t>(z) * 0x9e3779b9U ^
                                     seed);
    return static_cast<float>(h & 0xffffU) / 65535.0f;
}

float smooth(float t) noexcept { return t * t * (3.0f - 2.0f * t); }

/* Bilinear value noise in [0, 1]. */
float value_noise(float x, float z, std::uint32_t seed) noexcept {
    const int x0 = static_cast<int>(std::floor(x));
    const int z0 = static_cast<int>(std::floor(z));
    const float tx = smooth(x - static_cast<float>(x0));
    const float tz = smooth(z - static_cast<float>(z0));
    const float a = hash_unit(x0, z0, seed);
    const float b = hash_unit(x0 + 1, z0, seed);
    const float c = hash_unit(x0, z0 + 1, seed);
    const float d = hash_unit(x0 + 1, z0 + 1, seed);
    const float top = a + (b - a) * tx;
    const float bottom = c + (d - c) * tx;
    return top + (bottom - top) * tz;
}

bool likely_tree(int x, int z, std::uint32_t seed,float threshold=.94f) noexcept {
    return hash_unit(x * 7 + 3, z * 13 + 5, seed ^ 0x5bf03635U) > threshold;
}

}  // namespace

const BlockInfo& block_info(std::uint8_t id) noexcept {
    return kBlocks[id < kBlockCount ? id : 0];
}

const std::uint8_t kHotbarBlocks[] = {
    kGrass, kDirt, kStone, kSand, kWood, kLeaves, kPlank, kBrick, kGlass,
    kCobble,
};
const int kHotbarCount = static_cast<int>(sizeof(kHotbarBlocks) /
                                          sizeof(kHotbarBlocks[0]));

#include "voxel_stream.inc"
#include "voxel_water.inc"
#include "voxel_sand.inc"

// Terrain creation runs once. Keep startup code compact instead of consuming
// another 64 KiB ESP instruction-map page for an infrequently used function.
[[gnu::cold]] void World::generate(std::uint32_t seed) noexcept {
    ++revision_;
    streaming_=false;remaining_=0;reset_water();reset_sand();
    std::fill_n(blocks_.begin(),kLegacyBytes,kAir);
    for (auto& mesh : meshes_) { mesh.built = false; mesh.overflow = false; mesh.count = 0; }
#if VOXEL_BENCH_SCENE
    for (int y=0; y<kWorldY; ++y) for (int z=0; z<kWorldZ; ++z)
        for (int x=0; x<kWorldX; ++x)
            blocks_[static_cast<std::size_t>((y*kWorldZ+z)*kWorldX+x)] = voxel_benchmark_block(x,y,z);
    (void)seed;
    return;
#endif
    building_=true;
    for (int x = 0; x < kWorldX; ++x) {
        for (int z = 0; z < kWorldZ; ++z) {
            const float fx = static_cast<float>(x);
            const float fz = static_cast<float>(z);
            const float hills = value_noise(fx * 0.075f, fz * 0.075f, seed);
            const float detail = value_noise(fx * 0.21f, fz * 0.21f, seed + 991U);
            const float biome = value_noise(fx * 0.035f, fz * 0.035f, seed + 77U);
            int height = 6 + static_cast<int>(hills * 7.0f + detail * 2.0f);
            if (height < 4) height = 4;
            if (height > kWorldY - 6) height = kWorldY - 6;

            const bool desert = biome < 0.36f;
            const bool snowy = biome > 0.72f;
            std::uint8_t surface = kGrass;
            std::uint8_t filler = kDirt;
            if (desert) {
                surface = kSand;
                filler = kSand;
            } else if (snowy) {
                surface = kSnow;
            } else if (height <= kSeaLevel + 1) {
                surface = kSand;
            }

            for (int y = 0; y <= height; ++y) {
                std::uint8_t id = kStone;
                if (y == 0)
                    id = kBedrock;
                else if (y == height)
                    id = surface;
                else if (y >= height - 3)
                    id = filler;
                else if (y > height - 6 && hash_unit(x + y, z - y, seed) >
                                              0.82f)
                    id = kGravel;
                set(x, y, z, id);
            }
            for (int y = height + 1; y <= kSeaLevel; ++y) set(x, y, z, kWater);
        }
    }

    // Finish all terrain before vegetation: a later column must not overwrite
    // a crown that crossed into it. Recover the ground height from its surface
    // material so this pass needs no extra height map or world-sized storage.
    for (int x = 0; x < kWorldX; ++x) {
        for (int z = 0; z < kWorldZ; ++z) {
            int height = 0;
            for (int y = kWorldY - 1; y >= 0; --y) {
                const auto id = at(x, y, z);
                if (id == kGrass || id == kSnow || id == kSand) {
                    height = y;
                    break;
                }
            }
            const float biome = value_noise(static_cast<float>(x) * 0.035f,
                                            static_cast<float>(z) * 0.035f,
                                            seed + 77U);
            const bool desert = biome < 0.36f;
            const bool snowy = biome > 0.72f;

            const bool tree_site=!desert&&!snowy&&height>kSeaLevel&&likely_tree(x,z,seed,.962f)&&
                x>2&&x<kWorldX-3&&z>2&&z<kWorldZ-3;
            bool nearby_trunk=false;
            if(tree_site){
                for(int dz=-2;dz<=2&&!nearby_trunk;++dz)for(int dx=-2;dx<=2;++dx){
                    if((!dx&&!dz)||std::abs(dx)+std::abs(dz)>2)continue;
                    for(int y=height-1;y<=height+3;++y)
                        nearby_trunk|=at(x+dx,y,z+dz)==kWood;
                }
            }
            if(tree_site&&!nearby_trunk){
                const auto shape=hash_u32(seed^(unsigned(x)*733u+unsigned(z)*1871u));
                const bool tall=(shape&3u)==0;
                const int trunk=(tall?6:4)+int((shape>>2)&1u);
                const int top=std::min(height+trunk,kWorldY-3);
                for(int y=height+1;y<=top;++y)set(x,y,z,kWood);
                for(int layer=-1;layer<=2;++layer){
                    const int radius=tall?(layer<=0?1:layer==1?2:1):(layer<=0?2:layer==1?1:0);
                    const int lean_x=layer>=1?int((shape>>4)&1u)-int((shape>>3)&1u):0;
                    for(int dx=-radius;dx<=radius;++dx)for(int dz=-radius;dz<=radius;++dz){
                        // Keep the floor of the crown walkable and vary its
                        // corners with the tree's seed and the layer height.
                        const bool corner=radius&&std::abs(dx)==radius&&std::abs(dz)==radius;
                        if(corner&&hash_unit(x+dx+layer*7,z+dz,shape)<.80f)continue;
                        const int lx=x+dx+lean_x,ly=top+layer,lz=z+dz;
                        if(at(lx,ly,lz)==kAir)set(lx,ly,lz,kLeaves);
                    }
                }
                if(at(x,top+1,z)==kAir)set(x,top+1,z,kLeaves);
            }
            if (desert && height > kSeaLevel && likely_tree(x, z, seed ^ 0x33U) &&
                x > 1 && x < kWorldX - 2 && z > 1 && z < kWorldZ - 2) {
                const int trunk = 2 + static_cast<int>(hash_unit(x, z, seed) * 2.0f);
                for (int y = height + 1; y <= height + trunk; ++y)
                    set(x, y, z, kCactus);
            }
            if (!desert && !snowy && height > kSeaLevel &&
                at(x, height, z) == kGrass) {
                const float scatter = hash_unit(x * 3 + 1, z * 5 + 2, seed ^ 0x99U);
                if (scatter > 0.93f && in_bounds(x, height + 1, z) &&
                    at(x, height + 1, z) == kAir)
                    set(x, height + 1, z,
                        scatter > 0.965f ? kFlower : kBush);
            }
        }
    }
    building_=false;
}

std::uint8_t World::at(int x, int y, int z) const noexcept {
    if (!in_bounds(x, y, z)) return kAir;
    const auto raw=read_cell(block_index(x,y,z));
    return raw==kAir && flow_level(x,y,z)?std::uint8_t(kWater):raw;
}

void World::set(int x, int y, int z, std::uint8_t id) noexcept {
    if (!in_bounds(x,y,z)||id>=kBlockCount) return;
    const auto index=block_index(x,y,z);
    const auto old=read_cell(index);
    if(old==id)return;
    if(streaming_){
        columns_[column_slot(x/kChunkSize,z/kChunkSize)].edited_layers|=1u<<y;
        TerrainEdit key{origin_x()+x,origin_z()+z,std::uint8_t(y),id,old,0};
        auto end=changes_.edits.begin()+edit_count_;
        auto it=std::lower_bound(changes_.edits.begin(),end,key);
        if(it!=end&&!(key<*it)){
            if(it->original==id){std::move(it+1,end,it);--edit_count_;
                if(sand_full_){
                    for(int i=0;i<sand_words;++i){sand_work_[1-sand_bank_][i]|=sand_blocked_[i];sand_blocked_[i]=0;}
                    sand_waiting_=true;sand_full_=false;
                }}
            else it->block=id;
        }else{
            if(edit_count_==kEditLimit)return;
            std::move_backward(it,end,end+1);*it=key;++edit_count_;
        }
    }
    write_cell(index,id);
    if(!building_ && (id==kSand || (y+1<kWorldY && read_cell(block_index(x,y+1,z))==kSand)))wake_sand(x,z);
    if(!building_ && (old==kWater || id==kWater || flow_level(x,y,z) ||
       water_strength(x,y+1,z)||water_strength(x,y-1,z)||water_strength(x-1,y,z)||
       water_strength(x+1,y,z)||water_strength(x,y,z-1)||water_strength(x,y,z+1)))
        wake_neighbours(x,y,z);
    mark_dirty(x, y, z);
}

void World::mark_dirty(int x, int y, int z) noexcept {
    ++revision_;
    const int cx = x / kChunkSize;
    const int cy = y / kChunkSize;
    const int cz = z / kChunkSize;
    auto invalidate=[&](int nx,int ny,int nz){
        if(unsigned(ny)<kChunksY&&resident(nx,nz))meshes_[mesh_slot(nx,ny,nz)].built=false;
    };
    invalidate(cx,cy,cz);
    if(x%kChunkSize==0)invalidate(cx-1,cy,cz);
    if(x%kChunkSize==kChunkSize-1)invalidate(cx+1,cy,cz);
    if(y%kChunkSize==0)invalidate(cx,cy-1,cz);
    if(y%kChunkSize==kChunkSize-1)invalidate(cx,cy+1,cz);
    if(z%kChunkSize==0)invalidate(cx,cy,cz-1);
    if(z%kChunkSize==kChunkSize-1)invalidate(cx,cy,cz+1);
}

/* Greedy meshing: one rectangle per run of coplanar, same-material faces.
 * The mask holds slot + 1 so that 0 means "no face". */
void World::build_chunk(ChunkMesh& mesh, int cx, int cy, int cz) const noexcept {
    mesh.count = 0;
    mesh.overflow = false;
    mesh.spill_begin=spill_end_;
    mesh.spill_count=0;
    auto cache=[&](const MeshQuad& quad) noexcept {
        if(mesh.count<mesh.quads.size())mesh.quads[mesh.count++]=quad;
        else{
            mesh.overflow=true;
            if(mesh.spill_count<spill_.size()){
                auto index=std::size_t(mesh.spill_begin)+mesh.spill_count;
                spill_[index%spill_.size()]=quad;
                ++mesh.spill_count;
            }else mesh.spill_count=spill_.size()+1;
        }
        return true;
    };
    generate_quads(cx,cy,cz,&cache,[](void* context,const MeshQuad& quad) noexcept {
        return (*static_cast<decltype(cache)*>(context))(quad);
    });
    spill_end_+=std::min<std::size_t>(mesh.spill_count,spill_.size());
    if(mesh.spill_count>spill_.size())mesh.spill_count=0;
    mesh.built = true;
}

bool World::generate_quads(int cx, int cy, int cz, void* context,
                           QuadVisitor emit) const noexcept {
    const int base_x = cx * kChunkSize;
    const int base_y = cy * kChunkSize;
    const int base_z = cz * kChunkSize;
    std::array<std::uint16_t, kChunkSize * kChunkSize> mask{};
    // One compact tile supplies all six mask sweeps, including neighbour tests.
    // Copy maximal x-runs from resident columns so each voxel is fetched only once.
    constexpr int side=kChunkSize+2;
    std::array<std::uint8_t,side*side*side> tile{};
    // One machine word holds an entire row and both of its neighbours.
    constexpr unsigned interior=((1u<<kChunkSize)-1)<<1;
    std::array<unsigned,side*side> occupied,opaque;
    bool has_blocks=false,all_opaque=true;
    for(int y=0;y<side;++y)for(int z=0;z<side;++z){
        const int wy=base_y+y-1,wz=base_z+z-1;
        auto* row=tile.data()+(y*side+z)*side;
        unsigned filled=0,blocking=0;
        for(int x=0;x<side;){
            const int wx=base_x+x-1;
            const int run=x==0||x==side-1?1:kChunkSize;
            if(in_bounds(wx,wy,wz)){
                read_run(block_index(wx,wy,wz),row+x,run);
                const auto wet=wet_layers_[water_slot(wx/kChunkSize,wz/kChunkSize)]&(1u<<wy);
                for(int i=0;i<run;++i){
                    if(wet && row[x+i]==kAir && flow_level(wx+i,wy,wz))row[x+i]=kWater;
                    const auto id=row[x+i];
                    filled|=unsigned(id!=kAir)<<(x+i);
                    blocking|=unsigned(block_info(id).opaque)<<(x+i);
                }
            }
            x+=run;
        }
        occupied[y*side+z]=filled;
        opaque[y*side+z]=blocking;
        all_opaque&=blocking==((1u<<side)-1);
        if(y>0&&y<side-1&&z>0&&z<side-1)has_blocks|=bool(filled&interior);
    }
    if(!has_blocks||all_opaque)return true;
    constexpr int neighbor_offset[]={side*side,1,-side,-side*side,-1,side};
    for (int face = 0; face < 6; ++face) {
        /* plane axis: the face normal; u/v are the two in-plane axes. */
        const int axis = face == 0 || face == 3   ? 1
                         : face == 1 || face == 4 ? 0
                                                  : 2;
        const bool positive=face==0||face==1||face==5;
        // Transpose only exposed X faces. Y/Z faces already have their U
        // coordinates along the bits of an X row. Transparent neighbours
        // remain candidates for the material and water rules below.
        std::array<unsigned,kChunkSize*kChunkSize> candidates{};
        for(int y=0;y<kChunkSize;++y)for(int z=0;z<kChunkSize;++z){
            const int row=(y+1)*side+z+1;
            const unsigned neighbors=axis==0?(positive?opaque[row]>>1:opaque[row]<<1):
                opaque[row+(positive?1:-1)*(axis==1?side:1)];
            unsigned exposed=(occupied[row]&interior&~neighbors)>>1;
            if(axis!=0)candidates[axis==1?y*kChunkSize+z:z*kChunkSize+y]=exposed;
            else while(exposed){
                const int x=std::countr_zero(exposed);
                candidates[x*kChunkSize+y]|=1u<<z;
                exposed&=exposed-1;
            }
        }
        // Within one normal, facing positive planes are nearer at larger
        // coordinates. Emit them first so depth can reject the back spans.
        for (int level = 0; level < kChunkSize; ++level) {
            const int plane=positive?kChunkSize-1-level:level;
            bool any=false;
            for (int v = 0; v < kChunkSize; ++v) {
                for(unsigned bits=candidates[plane*kChunkSize+v];bits;bits&=bits-1){
                    const int u=std::countr_zero(bits);
                    const int x=axis==0?plane:u,y=axis==1?plane:v,z=axis==0?u:axis==1?v:plane;
                    const int i=((y+1)*side+z+1)*side+x+1;
                    const auto id=tile[i];
                    const auto adjacent=tile[i+neighbor_offset[face]];
                    const auto& info=block_info(id);
                    unsigned drop=0;
                    if(id==kWater){
                        const int lx=base_x+x,ly=base_y+y,lz=base_z+z;
                        const auto strength=flow_level(lx,ly,lz);
                        if(strength && strength<8)drop=8-strength;
                        if(adjacent==kWater){
                            if(face==0||face==3)continue;
                            const auto next=flow_level(lx+(face==1)-(face==4),ly,lz+(face==5)-(face==2));
                            if(!next||next>=8||8-next<=drop)continue;
                        }
                    }else if(adjacent==id&&info.cutout)continue;
                    const int slot = info.texture[face == 0   ? kFaceTop
                                                  : face == 3 ? kFaceBottom
                                                              : kFaceSide];
                    mask[v * kChunkSize + u] =
                        static_cast<std::uint16_t>(1 + slot +
                                                   (info.cutout ? 128 : 0) + (id==kLeaves ? 256 : 0) + ((face!=3?drop:0)<<9));
                    any=true;
                }
            }
            // The greedy pass clears every consumed entry, including isolated
            // cells, so the zeroed mask is ready for the next plane.
            if(!any)continue;
            for (int v = 0; v < kChunkSize; ++v) {
                for (int u = 0; u < kChunkSize;) {
                    const std::uint16_t value = mask[v * kChunkSize + u];
                    if (value == 0) {
                        ++u;
                        continue;
                    }
                    // Perspective-correct projection allows a full chunk to
                    // merge without stretching its repeated texture.
                    constexpr int kMaxMerge = kChunkSize;
                    int width = 1;
                    while (u + width < kChunkSize && width < kMaxMerge &&
                           mask[v * kChunkSize + u + width] == value)
                        ++width;
                    int height = 1;
                    while (v + height < kChunkSize && height < kMaxMerge) {
                        bool row = true;
                        for (int k = 0; k < width; ++k) {
                            if (mask[(v + height) * kChunkSize + u + k] != value) {
                                row = false;
                                break;
                            }
                        }
                        if (!row) break;
                        ++height;
                    }
                    {
                        MeshQuad quad;
                        quad.face = static_cast<std::uint8_t>(face);
                        quad.plane = static_cast<std::uint8_t>(plane);
                        quad.u = static_cast<std::uint8_t>(u);
                        quad.v = static_cast<std::uint8_t>(v);
                        quad.width = static_cast<std::uint8_t>(width);
                        quad.height = static_cast<std::uint8_t>(height);
                        quad.slot = static_cast<std::uint8_t>((value - 1) & 0x3f);
                        quad.cutout = (value & 128) != 0;
                        quad.foliage = (value & 256) != 0;
                        quad.water_drop = value>>9;
                        if (!emit(context, quad)) return false;
                    }
                    for (int dv = 0; dv < height; ++dv)
                        for (int du = 0; du < width; ++du)
                            mask[(v + dv) * kChunkSize + u + du] = 0;
                    u += width;
                }
            }
        }
    }
    return true;
}

const ChunkMesh& World::chunk_mesh(int cx, int cy, int cz) const noexcept {
    static const ChunkMesh empty{};
    if(unsigned(cy)>=kChunksY || !resident(cx,cz))return empty;
    const auto index=mesh_slot(cx,cy,cz);
    auto& mesh=meshes_[index];
    const std::pair tag{streaming_?origin_x()/kChunkSize+cx:cx,streaming_?origin_z()/kChunkSize+cz:cz};
    if(!mesh.built || mesh_tags_[index]!=tag ||
       (mesh.spill_count && spill_end_-mesh.spill_begin>spill_.size())){
        build_chunk(mesh,cx,cy,cz);mesh_tags_[index]=tag;
    }
    return mesh;
}

bool World::solid(int x, int y, int z) const noexcept {
    return block_info(at(x, y, z)).solid;
}

bool World::opaque(int x, int y, int z) const noexcept {
    return block_info(at(x, y, z)).opaque;
}

int World::highest_block(int x, int z) const noexcept {
    if(!in_bounds(x,0,z))return 0;
    const auto base=block_index(x,0,z);
    const int stride=streaming_?kChunkSize*kChunkSize:kWorldX*kWorldZ;
    for(int y=kWorldY-1;y>0;--y)
        if(block_info(read_cell(base+y*stride)).solid)return y;
    return 0;
}

RayHit raycast(const World& world, float ox, float oy, float oz, float dx,
               float dy, float dz, float max_distance) noexcept {
    RayHit hit;
    const float length = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (length <= 0.0001f) return hit;
    dx /= length;
    dy /= length;
    dz /= length;

    int x = static_cast<int>(std::floor(ox));
    int y = static_cast<int>(std::floor(oy));
    int z = static_cast<int>(std::floor(oz));
    const int step_x = dx > 0 ? 1 : (dx < 0 ? -1 : 0);
    const int step_y = dy > 0 ? 1 : (dy < 0 ? -1 : 0);
    const int step_z = dz > 0 ? 1 : (dz < 0 ? -1 : 0);
    const float inf = 1.0e30f;
    const float t_delta_x = step_x ? std::fabs(1.0f / dx) : inf;
    const float t_delta_y = step_y ? std::fabs(1.0f / dy) : inf;
    const float t_delta_z = step_z ? std::fabs(1.0f / dz) : inf;
    float t_max_x = step_x ? (step_x > 0 ? (std::floor(ox) + 1.0f - ox)
                                         : (ox - std::floor(ox)))
                           : inf;
    t_max_x = step_x ? t_max_x * t_delta_x : inf;
    float t_max_y = step_y ? (step_y > 0 ? (std::floor(oy) + 1.0f - oy)
                                         : (oy - std::floor(oy)))
                           : inf;
    t_max_y = step_y ? t_max_y * t_delta_y : inf;
    float t_max_z = step_z ? (step_z > 0 ? (std::floor(oz) + 1.0f - oz)
                                         : (oz - std::floor(oz)))
                           : inf;
    t_max_z = step_z ? t_max_z * t_delta_z : inf;

    int normal_x = 0;
    int normal_y = 0;
    int normal_z = 0;
    float travelled = 0.0f;
    for (int guard = 0; guard < 512; ++guard) {
        const std::uint8_t id = world.at(x, y, z);
        // Selection is independent of collision. Ground vegetation must be
        // selectable even though a player can walk through it. Water remains
        // pass-through until the game has a bucket/tool interaction.
        if (world.in_bounds(x, y, z) && id != kAir && id != kWater) {
            hit.hit = true;
            hit.x = x;
            hit.y = y;
            hit.z = z;
            hit.nx = normal_x;
            hit.ny = normal_y;
            hit.nz = normal_z;
            hit.distance = travelled;
            return hit;
        }
        if (t_max_x < t_max_y && t_max_x < t_max_z) {
            travelled = t_max_x;
            t_max_x += t_delta_x;
            x += step_x;
            normal_x = -step_x;
            normal_y = 0;
            normal_z = 0;
        } else if (t_max_y < t_max_z) {
            travelled = t_max_y;
            t_max_y += t_delta_y;
            y += step_y;
            normal_x = 0;
            normal_y = -step_y;
            normal_z = 0;
        } else {
            travelled = t_max_z;
            t_max_z += t_delta_z;
            z += step_z;
            normal_x = 0;
            normal_y = 0;
            normal_z = -step_z;
        }
        if (travelled > max_distance) break;
    }
    return hit;
}

}  // namespace voxel
