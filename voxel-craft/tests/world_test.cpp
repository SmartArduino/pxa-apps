#include "../voxel_world.hpp"
#include <array>
#include <cassert>
#include <cstdio>

using namespace voxel;
static World world;
static constexpr int N = kChunkSize;
static constexpr int directions[6][3] = {
    {0,1,0},{1,0,0},{0,0,-1},{0,-1,0},{-1,0,0},{0,0,1}};

// Expand merged faces and compare every cell with independent voxel adjacency.
static void check_chunk(int cx, int cy, int cz) {
    std::array<std::uint16_t, 6 * N * N * N> faces{};
    auto visit = [&](const MeshQuad& q) noexcept {
        assert(q.face < 6 && q.plane < N && q.width && q.height);
        assert(q.u + q.width <= N && q.v + q.height <= N && q.slot < 45);
        for (int v = q.v; v < q.v + q.height; ++v)
            for (int u = q.u; u < q.u + q.width; ++u) {
                auto& cell = faces[((q.face * N + q.plane) * N + v) * N + u];
                assert(cell == 0); cell = q.slot + 1 + (q.cutout ? 128 : 0) + (q.foliage ? 256 : 0);
            }
        return true;
    };
    assert(world.visit_chunk(cx, cy, cz, visit));
    for (int f = 0; f < 6; ++f) for (int p = 0; p < N; ++p)
        for (int v = 0; v < N; ++v) for (int u = 0; u < N; ++u) {
            int x=cx*N, y=cy*N, z=cz*N;
            if (f == 0 || f == 3) {y+=p; x+=u; z+=v;}
            else if (f == 1 || f == 4) {x+=p; z+=u; y+=v;}
            else {z+=p; x+=u; y+=v;}
            const auto id=world.at(x,y,z);
            const auto neighbor=world.at(x+directions[f][0],y+directions[f][1],z+directions[f][2]);
            const auto& info=block_info(id);
            const bool visible=id!=kAir && (info.solid || info.cutout) &&
                !block_info(neighbor).opaque && !(neighbor==id && (id==kWater || info.cutout));
            const unsigned expected=visible ? 1+info.texture[f==0?0:f==3?2:1]+(info.cutout?128:0)+(id==kLeaves?256:0) : 0;
            assert(faces[((f*N+p)*N+v)*N+u] == expected);
        }
}

int main() {
    MeshQuad limits;
    limits.face=5;limits.plane=N-1;limits.u=N-1;limits.v=N-1;
    limits.width=N;limits.height=N;limits.slot=44;limits.cutout=1;
    const auto copied=limits;
    assert(copied.face==5&&copied.plane==N-1&&copied.u==N-1&&copied.v==N-1);
    assert(copied.width==N&&copied.height==N&&copied.slot==44&&copied.cutout==1);
    for (int block=1; block<=15; ++block)
        for (int face=0; face<3; ++face){
            const int tile=block==kWood&&face==kFaceBottom?kFaceTop:face;
            constexpr unsigned slots[]={0,1,3,3,3,3,6,6,6,9,9,9,12,13,12,15,16,17,18,19,20,21,21,21};
            const int old=(block-1)*3+tile;
            assert(block_info(block).texture[face] == (old<24?slots[old]:unsigned(old)));
        }
    unsigned trees=0, tall_trees=0, short_trees=0, overflows=0, max_quads=0;
    for (unsigned i=0; i<32; ++i) {
        world.generate(i==0 ? 0x5ae1 : i*7919);
        for (int x=0; x<kWorldX; ++x) for (int z=0; z<kWorldZ; ++z)
            for (int y=1; y<kWorldY; ++y) {
                if (world.at(x,y,z)!=kWood || world.at(x,y-1,z)==kWood) continue;
                ++trees;
                const auto ground=world.at(x,y-1,z);
                assert(ground==kGrass || ground==kSand); // Grassland or beach, never a bush.
                int top=y;
                while (world.at(x,top+1,z)==kWood) ++top;
                tall_trees+=top-y>=5;
                short_trees+=top-y==3;
                assert(world.at(x,top+1,z)==kLeaves || world.at(x,top+1,z)==kWood);
            }
        for (int cx=0; cx<kChunksX; ++cx) for (int cy=0; cy<kChunksY; ++cy)
            for (int cz=0; cz<kChunksZ; ++cz) {
                overflows += world.chunk_mesh(cx,cy,cz).overflow;
                unsigned quads=0;
                auto count=[&](const MeshQuad&) noexcept {++quads; return true;};
                assert(world.visit_chunk(cx,cy,cz,count));
                if (quads>max_quads) max_quads=quads;
                check_chunk(cx,cy,cz);
            }
    }
    assert(tall_trees&&short_trees);
    // User edits can exceed the fixed cache. Every face still has to be visited.
    for (int x=0; x<N*2; ++x) for (int y=0; y<N*2; ++y) for (int z=0; z<N*2; ++z)
        world.set(x,y,z, x<N && y<N && z<N && ((x+y+z)&1) ? kStone : kAir);
    assert(world.chunk_mesh(0,0,0).overflow);
    check_chunk(0,0,0);
    const auto& cached=world.chunk_mesh(0,0,0);
    unsigned streamed=0;
    auto count_all=[&](const MeshQuad&) noexcept {++streamed; return true;};
    assert(world.visit_chunk(0,0,0,count_all));
    assert(streamed>kMaxQuadsPerChunk&&cached.built&&cached.overflow);
    check_chunk(0,0,0);
    unsigned count=0;
    auto bounded=[&](const MeshQuad&) noexcept {return ++count < 7;};
    assert(!world.visit_chunk(0,0,0,bounded) && count==7);
    world.set(0,0,0,kGrass);
    check_chunk(0,0,0); // Dirty overflow cache rebuild after editing.
    // Two dense chunks wrap and evict shared tail records. Different materials
    // make reading another chunk's geometry observable in the adjacency oracle.
    for(int x=0;x<2*N;++x)for(int y=0;y<N;++y)for(int z=0;z<N;++z)
        world.set(x,y,z,(x+y+z)&1?(x<N?kBrick:kSand):kAir);
    for(int cx:{0,1,0,1}){
        check_chunk(cx,0,0);
        const auto& dense=world.chunk_mesh(cx,0,0);
        if constexpr(N==8&&kMaxQuadsPerChunk==192){
            assert(dense.spill_count>1024);
            const auto begin=dense.spill_begin;
            unsigned seen=0;
            auto stop_in_tail=[&](const MeshQuad&) noexcept {return ++seen<kMaxQuadsPerChunk+2;};
            assert(!world.visit_chunk(cx,0,0,stop_in_tail)&&seen==kMaxQuadsPerChunk+2);
            assert(world.chunk_mesh(cx,0,0).spill_begin==begin);
        }
    }
    // Adjacent unlike cutouts can expose both sides of every internal boundary,
    // exceeding the entire shared cache. The streaming fallback stays complete.
    for(int x=0;x<N;++x)for(int y=0;y<N;++y)for(int z=0;z<N;++z)
        world.set(x,y,z,(x+y+z)&1?kGlass:kLeaves);
    check_chunk(0,0,0);
    if constexpr(N==8&&kMaxQuadsPerChunk==192)
        assert(world.chunk_mesh(0,0,0).overflow&&!world.chunk_mesh(0,0,0).spill_count);
    check_chunk(1,0,0);
    for (const auto& xyz : std::array<std::array<int,3>,7>{{
        {N-1,7,7},{N,7,7},{7,N-1,7},{7,N,7},
        {7,7,N-1},{7,7,N},{7,kWorldY-1,7}}}) {
        world.set(xyz[0],xyz[1],xyz[2],kWood);
        for (int cx=0;cx<2;++cx) for (int cy=0;cy<kChunksY;++cy)
            for (int cz=0;cz<2;++cz) check_chunk(cx,cy,cz);
    }
    // Non-colliding vegetation in front of dirt is a selectable block. The
    // DDA must return its cell/entry normal in both horizontal and down rays.
    for (int y=0;y<4;++y) for (int z=40;z<45;++z)
        world.set(40,y,z,kAir);
    world.set(40,0,42,kDirt);
    for (auto plant:{kLeaves,kBush,kFlower}) {
        world.set(40,1,42,plant);
        auto h=raycast(world,40.5f,3.f,42.5f,0,-1,0,5.5f);
        assert(h.hit&&h.y==1&&h.ny==1&&world.at(h.x,h.y,h.z)==plant);
        h=raycast(world,40.5f,1.5f,40.5f,0,0,1,5.5f);
        assert(h.hit&&h.z==42&&h.nz==-1);
        assert(plant==kLeaves||!world.solid(40,1,42));
    }
    world.set(40,1,42,kWater);
    auto through_water=raycast(world,40.5f,3.f,42.5f,0,-1,0,5.5f);
    assert(through_water.hit&&through_water.y==0);
    assert(!raycast(world,-2.f,40.f,-2.f,0,0,1,5.5f).hit);
    auto sandbox=world.load_staging();
    std::fill(sandbox.begin(),sandbox.end(),std::byte{});
    std::fill_n(sandbox.begin(),kWorldX*kWorldZ,std::byte{kStone});
    world.finish_load(true);
    world.set(15,4,16,kWater);
    auto settle=[] { for(int i=0;i<300;++i)world.advance_water(12); };
    settle();
    assert(world.at(15,3,16)==kWater && world.at(16,3,16)==kAir);
    assert(world.water_height(15,1,16)==1.f);
    for(int n=1;n<=7;++n)assert(world.water_height(15+n,1,16)==(8-n)*.125f);
    assert(world.at(23,1,16)==kAir && world.at(21,1,18)==kAir);
    assert(world.saved_blocks()[(1*kWorldZ+16)*kWorldX+16]==std::byte{kAir});
    bool surface=false;
    auto check_water=[&](const MeshQuad& q) noexcept {
        if(q.face==0 && q.plane==1 && q.water_drop==1)surface=true;
        return true;
    };
    world.visit_chunk(16/kChunkSize,0,16/kChunkSize,check_water);assert(surface);
    assert(world.advance_water()==0);
    world.set(15,4,16,kStone);settle();
    assert(world.at(15,3,16)==kAir && world.at(16,1,16)==kAir);
    assert(world.advance_water()==0);
    world.set(30,6,30,kStone);
    for(int y=7;y<10;++y)world.set(30,y,30,kSand);
    for(int i=0;i<4;++i)world.advance_sand();
    assert(world.at(30,9,30)==kSand);
    world.set(30,6,30,kAir);world.advance_sand();
    assert(world.at(30,6,30)==kSand&&world.at(30,9,30)==kAir);
    // Resume a finite save taken in the middle of a fall.
    auto midway=world.saved_blocks();auto load=world.load_staging();
    std::memcpy(load.data(),midway.data(),midway.size());world.finish_load(true);
    world.set(30,1,30,kWater);world.set(30,2,30,kWater);world.set(30,3,30,kWater);
    for(int i=0;i<36;++i)world.advance_sand(1);
    for(int y=1;y<=3;++y)assert(world.at(30,y,30)==kSand);
    assert(world.at(30,4,30)==kAir&&world.advance_sand()==0);
    world.set(31,6,30,kSand);
    world.set(31,1,30,kWater);world.set(31,2,30,kWater);world.set(31,3,30,kWater);
    for(int i=0;i<20;++i)world.advance_sand();
    assert(world.at(31,1,30)==kSand && world.at(31,2,30)==kWater && world.at(31,3,30)==kWater);
    std::printf("World bytes=%zu, chunks=%d, max terrain quads=%u; ", sizeof(World), kChunksX*kChunksY*kChunksZ, max_quads);
    std::printf("World: 32 seeds, %u rooted trees, %u terrain cache overflows; overflow coverage OK\n",trees,overflows);
}
