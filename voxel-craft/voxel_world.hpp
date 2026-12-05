// Voxel world: block table, terrain generation and ray casting.
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <cstddef>
#include <algorithm>
#include <bit>
#include <cstring>

namespace voxel {

constexpr int kWorldX = 64;
constexpr int kWorldY = 24;
constexpr int kWorldZ = 64;
constexpr int kSeaLevel = 7;

inline constexpr std::uint8_t kSurvivalAtlas=23;

enum BlockId : std::uint8_t {
    kAir = 0,
    kGrass,
    kDirt,
    kStone,
    kSand,
    kWood,
    kLeaves,
    kWater,
    kPlank,
    kBrick,
    kGlass,
    kCobble,
    kTable,
    kSnow,
    kGravel,
    kCactus,
    kBush,
    kFlower,
    kWool,
    kBedrock,
    kCoalOre,kCopperOre,kIronOre,kFurnace,kCopperBlock,kFern,kMushroom,
    kBlockCount
};

/* Face kinds of the shared 16x16 block texture set. */
enum FaceKind : int { kFaceTop = 0, kFaceSide = 1, kFaceBottom = 2 };

struct BlockInfo {
    const char* name;
    /* Asset slot indices (b00..b44) for top, side and bottom faces. */
    std::uint8_t texture[3];
    bool solid;   /* blocks movement */
    bool opaque;  /* hides the neighbouring face */
    bool cutout;  /* texture index 0 stays transparent (leaves, glass, plants) */
};

const BlockInfo& block_info(std::uint8_t id) noexcept;

/* Slots used by the hotbar, in cycle order. */
extern const std::uint8_t kHotbarBlocks[];
extern const int kHotbarCount;

#ifndef VOXEL_CHUNK_SIZE
#define VOXEL_CHUNK_SIZE 8
#endif
#ifndef VOXEL_CHUNK_QUADS
#define VOXEL_CHUNK_QUADS 192
#endif
constexpr int kChunkSize = VOXEL_CHUNK_SIZE;
static_assert(kChunkSize == 8 || kChunkSize == 16);
/* Cache chunk-local faces in one word for eight-block chunks. All fields
 * retain their full range, including merged extents equal to the chunk size.
 * This is private Guest storage, never an ABI or save-file representation.
 * Sixteen-block chunks keep two words; no cache entries are removed. */
struct MeshQuad {
    std::uint32_t face : 3 = 0; /* 0 +Y, 1 +X, 2 -Z, 3 -Y, 4 -X, 5 +Z */
    std::uint32_t plane : (kChunkSize == 8 ? 4 : 5) = 0;
    std::uint32_t u : (kChunkSize == 8 ? 3 : 4) = 0;
    std::uint32_t v : (kChunkSize == 8 ? 3 : 4) = 0;
    std::uint32_t width : (kChunkSize == 8 ? 4 : 5) = 1;
    std::uint32_t height : (kChunkSize == 8 ? 4 : 5) = 1;
    std::uint32_t slot : 6 = 0;
    std::uint32_t cutout : 1 = 0;
    std::uint32_t foliage : 1 = 0;
    std::uint32_t water_drop : 3 = 0; // Eighths below the upper cell edge.
};
static_assert(sizeof(MeshQuad) == (kChunkSize == 8 ? 4 : 8));
constexpr int kChunksX = (kWorldX + kChunkSize - 1) / kChunkSize;
constexpr int kChunksY = (kWorldY + kChunkSize - 1) / kChunkSize;
constexpr int kChunksZ = (kWorldZ + kChunkSize - 1) / kChunkSize;
/* Retain eight-block chunks for culling and bounded projected rectangles.
 * 192 entries cover all 32 regression seeds (maximum 173), using half the
 * former cache storage. Exceptional edited chunks stream overflow pages. */
constexpr int kMaxQuadsPerChunk = VOXEL_CHUNK_QUADS;

struct ChunkMesh {
    std::array<MeshQuad, kMaxQuadsPerChunk> quads{};
    std::uint64_t spill_begin = 0;
    std::uint16_t spill_count = 0;
    std::uint16_t count = 0;
    bool built = false;
    bool overflow = false;
};

// v5 stores absolute block coordinates. The guest and its file format are little endian.
struct TerrainEdit {
    std::int32_t x, z;
    std::uint8_t y, block, original, reserved;
    bool operator<(const TerrainEdit& other) const noexcept {
        if(x!=other.x)return x<other.x;
        if(z!=other.z)return z<other.z;
        return y<other.y;
    }
};
constexpr int kEditLimit=4096, kStreamSide=96, kStreamChunks=kStreamSide/kChunkSize;
constexpr int kOriginLimit=1'000'000'000;
struct TerrainChanges {
    std::int32_t origin_x=0, origin_z=0;
    std::array<TerrainEdit,kEditLimit> edits{};
};
static_assert(std::endian::native==std::endian::little && sizeof(TerrainEdit)==12 &&
              offsetof(TerrainChanges,edits)==8);
constexpr std::size_t kLegacyBytes=kWorldX*kWorldY*kWorldZ;

class World {
public:
    void start_stream(std::uint32_t seed, std::span<const std::byte> saved={},bool rich=true) noexcept;
    static bool valid_changes(std::span<const std::byte> bytes) noexcept;
    void focus(int global_x,int global_z,float distance,bool warm=false) noexcept;
    unsigned pump(unsigned budget=1) noexcept;
    int origin_x() const noexcept {return changes_.origin_x;}
    int origin_z() const noexcept {return changes_.origin_z;}
    bool rich_terrain() const noexcept {return rich_terrain_;}
    bool streaming() const noexcept {return streaming_;}
    int chunks_across() const noexcept {return streaming_?kStreamChunks:kChunksX;}
    bool resident(int cx,int cz) const noexcept;
    bool can_edit(int x,int y,int z) const noexcept;
    void generate(std::uint32_t seed) noexcept;
    std::span<const std::byte> saved_blocks() const noexcept {
        if(streaming_)return std::as_bytes(std::span{&changes_,1}).first(8+edit_count_*sizeof(TerrainEdit));
        return std::as_bytes(std::span{blocks_}).first(kLegacyBytes);
    }
    // Loading is paused: reuse disposable mesh storage for transactional input.
    // Until finish_load(), callers must not build/read meshes or mutate blocks.
    std::span<std::byte> load_staging() noexcept {
        static_assert(sizeof(meshes_) >= kLegacyBytes);
        return std::as_writable_bytes(std::span{meshes_}).first(kLegacyBytes);
    }
    void finish_load(bool commit) noexcept {
        if (commit) {
            ++revision_;
            auto bytes=std::as_bytes(std::span{meshes_}).first(kLegacyBytes);
            streaming_=false;
            std::memcpy(blocks_.data(),bytes.data(),bytes.size());
            load_finite_water();
            reset_sand();
            for(int y=1;y<kWorldY;++y)for(int z=0;z<kWorldZ;++z)for(int x=0;x<kWorldX;++x)
                if(blocks_[block_index(x,y,z)]==kSand && !solid(x,y-1,z))wake_sand(x,z);
        }
        for(auto& mesh:meshes_){mesh.count=0;mesh.built=false;mesh.overflow=false;}
    }


    std::uint8_t at(int x, int y, int z) const noexcept;
    void set(int x, int y, int z, std::uint8_t id) noexcept;

    bool in_bounds(int x, int y, int z) const noexcept {
        if(streaming_)return unsigned(y)<kWorldY && unsigned(x)<kStreamSide &&
            unsigned(z)<kStreamSide && resident(x/kChunkSize,z/kChunkSize);
        return x >= 0 && x < kWorldX && y >= 0 && y < kWorldY && z >= 0 &&
               z < kWorldZ;
    }
    unsigned advance_sand(unsigned budget=16) noexcept;
    unsigned advance_water(unsigned layer_budget=6) noexcept;
    float water_height(int x,int y,int z) const noexcept;

    bool solid(int x, int y, int z) const noexcept;
    bool opaque(int x, int y, int z) const noexcept;
    int highest_block(int x, int z) const noexcept;

    /* Chunk mesh cache: rebuilt lazily after edits. */
    const ChunkMesh& chunk_mesh(int cx, int cy, int cz) const noexcept;
    using QuadVisitor = bool (*)(void*, const MeshQuad&) noexcept;
    // Visit in meshing order, including the optional tail in the shared cache.
    // Returning false from the visitor stops traversal at the frame budget.
    template<class Visitor>
    bool visit_chunk(int cx, int cy, int cz, Visitor& visitor) const noexcept {
        if (unsigned(cy)>=kChunksY || !resident(cx,cz)) return false;
        const auto& mesh = chunk_mesh(cx, cy, cz);
        if (mesh.overflow && !mesh.spill_count)
            return generate_quads(cx, cy, cz, &visitor,
                [](void* context, const MeshQuad& quad) noexcept {
                    return (*static_cast<Visitor*>(context))(quad);
                });
        for (std::uint16_t i = 0; i < mesh.count; ++i)
            if (!visitor(mesh.quads[i])) return false;
        if(mesh.spill_count){
            const auto start=std::size_t(mesh.spill_begin)%spill_.size();
            const auto first=std::min<std::size_t>(mesh.spill_count,spill_.size()-start);
            for(const auto& quad:std::span{spill_}.subspan(start,first))
                if(!visitor(quad))return false;
            for(const auto& quad:std::span{spill_}.first(mesh.spill_count-first))
                if(!visitor(quad))return false;
        }
        return true;
    }
    void mark_dirty(int x, int y, int z) noexcept;
    unsigned revision() const noexcept { return revision_; }

private:
    void build_chunk(ChunkMesh& mesh, int cx, int cy, int cz) const noexcept;
    bool generate_quads(int cx, int cy, int cz, void*, QuadVisitor) const noexcept;

    std::uint8_t read_cell(std::size_t index) const noexcept;
    void read_run(std::size_t index,std::uint8_t* row,int count) const noexcept;
    void write_cell(std::size_t index,std::uint8_t id) noexcept;
    int column_slot(int cx,int cz) const noexcept;
    int mesh_slot(int cx,int cy,int cz) const noexcept;
    void dirty_column(int cx,int cz) noexcept;
    std::size_t block_index(int x,int y,int z) const noexcept;
    void generate_column(int cx,int cz) noexcept;
    static constexpr int water_area=kChunkSize*kChunkSize;
    static constexpr int water_columns=kStreamChunks*kStreamChunks;
    // Transient strengths share a nibble. A layer mask skips dry mesh rows
    // and lets recycled columns discard their levels without clearing pages.
    std::array<std::uint8_t,water_columns*kWorldY*water_area/2> water_levels_{};
    static constexpr int sand_words=kStreamSide*kStreamSide/32;
    using SandMask=std::array<std::uint32_t,sand_words>;
    std::array<SandMask,2> sand_work_{};
    SandMask sand_blocked_{};
    int sand_bank_=0,sand_cursor_=sand_words;
    bool sand_waiting_=false,sand_full_=false;
    void reset_sand() noexcept;
    void wake_sand(int x,int z) noexcept;
    void forget_sand(int slot) noexcept;
    int edit_cost(int x,int y,int z,std::uint8_t id)const noexcept;
    std::array<std::uint32_t,water_columns> wet_layers_{};
    std::array<std::array<std::uint32_t,water_columns>,2> water_work_{};
    int water_bank_=0,water_cursor_=water_columns;
    bool water_waiting_=false,building_=false;
    void reset_water() noexcept;
    void load_finite_water() noexcept;
    void wake_water(int cx,int cz,std::uint32_t layers) noexcept;
    void wake_neighbours(int x,int y,int z) noexcept;
    unsigned flow_level(int x,int y,int z) const noexcept;
    unsigned water_strength(int x,int y,int z) const noexcept;
    int water_slot(int cx,int cz) const noexcept {
        return streaming_?column_slot(cx,cz):cz*kChunksX+cx;
    }
    bool streaming_=false,rich_terrain_=true;
    int edit_count_=0, focus_x_=-1,focus_z_=-1,radius_=-1,ring_x_=0,ring_z_=0;
    std::uint32_t seed_=0;
    TerrainChanges changes_{};
    struct Column {int x=0,z=0;bool ready=false;std::uint32_t edited_layers=0;};
    std::array<Column,kStreamChunks*kStreamChunks> columns_{};
    struct Pending {std::uint8_t x,z;std::uint16_t distance;};
    std::array<Pending,kStreamChunks*kStreamChunks> pending_{};
    int remaining_=0;
    mutable std::array<std::pair<int,int>,kChunksX*kChunksY*kChunksZ> mesh_tags_{};
    unsigned revision_ = 0;
    // Eight adjacent cells share four nibble bytes and one high-bit mask.
    // The same backing array accepts a complete uncompressed legacy map.
    static constexpr auto kPackedBytes=kStreamSide*kWorldY*kStreamSide*5/8;
    static_assert(kPackedBytes>=kLegacyBytes && kBlockCount<=32);
    std::array<std::uint8_t,kPackedBytes> blocks_{};
    mutable std::array<ChunkMesh, kChunksX * kChunksY * kChunksZ> meshes_{};
    // Forests and edited chunks share spare faces. No per-chunk allocation.
    mutable std::array<MeshQuad,2048> spill_{};
    mutable std::uint64_t spill_end_=0;
};

struct RayHit {
    bool hit = false;
    int x = 0;
    int y = 0;
    int z = 0;
    int nx = 0;
    int ny = 0;
    int nz = 0;
    float distance = 0.0f;
};

/* Voxel DDA: select non-air/non-water cells independently of collision. */
RayHit raycast(const World& world, float ox, float oy, float oz, float dx,
               float dy, float dz, float max_distance) noexcept;

}  // namespace voxel
