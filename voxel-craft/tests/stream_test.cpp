#include "../voxel_world.hpp"
#include <cassert>
#include <cstdio>
#include <vector>
#include <chrono>
using namespace voxel;
static World world;
static int resident_count(){
    int count=0;
    for(int z=0;z<kStreamChunks;++z)for(int x=0;x<kStreamChunks;++x)count+=world.resident(x,z);
    return count;
}
static std::uint8_t read(int x,int y,int z){return world.at(x-world.origin_x(),y,z-world.origin_z());}
static void write(int x,int y,int z,std::uint8_t id){world.set(x-world.origin_x(),y,z-world.origin_z(),id);}
static std::uint32_t fingerprint(int x,int z){
    std::uint32_t result=2166136261u;
    for(int zz=z-7;zz<=z+7;++zz)for(int xx=x-7;xx<=x+7;++xx)for(int y=0;y<kWorldY;++y)
        result=(result^read(xx,y,zz))*16777619u;
    return result;
}
int main(){
    constexpr int x=-230442117,z=517398743;
    constexpr auto seed=0x536807au;
    for(const bool rich:{false,true}){
        world.start_stream(seed,{},rich);world.focus(0,0,36,true);while(world.pump()){}
        std::array<int,kBlockCount> counts{};
        for(int z=-25;z<25;++z)for(int x=-25;x<25;++x)for(int y=0;y<kWorldY;++y)++counts[read(x,y,z)];
        for(auto id:{kCoalOre,kIronOre,kCopperOre,kFern,kMushroom})assert((counts[id]>0)==rich);
    }
    world.start_stream(seed);
    world.focus(x,z,36,true);
    assert(resident_count()==9);
    assert(world.pump(2)==2&&resident_count()==11);
    while(world.pump()){}
    const int max_resident=resident_count();
    const auto natural=fingerprint(x,z);
    const auto original=read(x,10,z);
    write(x,10,z,kBrick);
    assert(world.saved_blocks().size()==20&&read(x,10,z)==kBrick);
    world.focus(32,32,12,true);
    assert(resident_count()==9);
    while(world.pump()){}
    assert(resident_count()<max_resident&&fingerprint(32,32)!=natural);
    auto payload=world.saved_blocks();
    std::vector<std::byte> saved(payload.begin(),payload.end());
    assert(World::valid_changes(saved));
    world.start_stream(seed,saved);world.focus(x,z,12,true);
    assert(read(x,10,z)==kBrick);
    write(x,10,z,original);
    assert(world.saved_blocks().size()==8&&fingerprint(x,z)==natural);
    // Moving the ring must preserve overlapping columns. Check the signed boundary
    // and verify that the exact same neighbourhood is recovered from the other side.
    world.focus(-1,0,18,true);while(world.pump()){}
    // Exercise the high-bit plane independently in all eight packed cell lanes.
    std::array<std::uint8_t,8> originals;
    for(int lane=0;lane<8;++lane)originals[lane]=read(lane,10,0);
    for(int offset=0;offset<kBlockCount;++offset){
        for(int lane=0;lane<8;++lane)write(lane,10,0,(offset+lane)%kBlockCount);
        for(int lane=0;lane<8;++lane)assert(read(lane,10,0)==(offset+lane)%kBlockCount);
    }
    for(int lane=0;lane<8;++lane)write(lane,10,0,originals[lane]);
    assert(world.saved_blocks().size()==8);
    const auto seam=fingerprint(-1,0);
    world.focus(8,-8,18,true);while(world.pump()){}
    assert(fingerprint(-1,0)==seam);
    world.focus(1000000,1000000,18,true);
    world.focus(-1,0,18,true);
    assert(fingerprint(-1,0)==seam);
    auto start=std::chrono::steady_clock::now();
    unsigned generated=0;
    for(int i=0;i<500;++i){
        world.focus(i*kChunkSize,0,18);
        while(auto n=world.pump(2))generated+=n;
    }
    const auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    assert(world.saved_blocks().size()==8&&resident_count()<=kStreamChunks*kStreamChunks);
    world.focus(0,0,36,true);while(world.pump()){}
    int count=0;
    for(int xx=0;xx<20&&count<kEditLimit;++xx)for(int zz=0;zz<20&&count<kEditLimit;++zz)
        for(int yy=0;yy<kWorldY&&count<kEditLimit;++yy){write(xx,yy,zz,kBrick);++count;}
    assert(world.saved_blocks().size()==sizeof(TerrainChanges)&&World::valid_changes(world.saved_blocks()));
    auto can=[&](int xx,int yy,int zz){return world.can_edit(xx-world.origin_x(),yy,zz-world.origin_z());};
    assert(!can(23,22,23)&&can(0,0,0));
    write(23,22,23,kBrick);assert(read(23,22,23)!=kBrick);
    write(0,0,0,kBedrock);assert(can(23,22,23));write(23,22,23,kBrick);
    auto full=world.saved_blocks();
    saved.assign(full.begin(),full.end());
    assert(World::valid_changes(saved));
    saved.back()=std::byte{1};assert(!World::valid_changes(saved));
    assert(!World::valid_changes(full.first(7))&&!World::valid_changes(full.first(full.size()-1)));
    world.start_stream(seed);
    world.focus(0,0,24,true);while(world.pump()){}
    for(int i=-2;i<=9;++i)write(i,21,0,kBrick);
    write(-1,22,0,kWater);
    auto stored=world.saved_blocks();
    saved.assign(stored.begin(),stored.end());
    auto check_flow=[&]{
        while(world.pump()){}
        for(int i=0;i<500;++i)world.advance_water(12);
        assert(read(0,22,0)==kWater && read(7,22,0)==kAir);
        assert(world.saved_blocks().size()==saved.size());
    };
    check_flow();
    world.focus(30000,-30000,24,true);
    world.focus(0,0,24,true);check_flow();
    world.start_stream(seed,saved);world.focus(0,0,24,true);check_flow();
    write(-1,22,0,kAir);
    for(int i=0;i<500;++i)world.advance_water(12);
    assert(read(0,22,0)==kAir);
    world.start_stream(seed);world.focus(0,0,24,true);while(world.pump()){}
    write(-1,21,-1,kBrick);write(-1,23,-1,kSand);
    auto seed_edits=world.saved_blocks();saved.assign(seed_edits.begin(),seed_edits.end());
    for(int i=2;i<kEditLimit;++i){
        TerrainEdit filler{100000+i,0,22,kBrick,kAir,0};
        auto bytes=std::as_bytes(std::span{&filler,1});saved.insert(saved.end(),bytes.begin(),bytes.end());
    }
    assert(World::valid_changes(saved));world.start_stream(seed,saved);
    world.focus(100,120,16,true);world.focus(0,0,24,true);while(world.pump()){}
    for(int i=0;i<20;++i)world.advance_sand(1);
    assert(read(-1,22,-1)==kSand&&read(-1,23,-1)==kAir&&world.saved_blocks().size()==sizeof(TerrainChanges));
    world.focus(1000,-1000,16,true);world.focus(0,0,24,true);
    assert(read(-1,22,-1)==kSand&&read(-1,21,-1)==kBrick);
    std::printf("Streaming: %u generated columns for 500 crossings (%.0f us/column on host), %d max resident, 4096 edits, revisit/restore and cap OK\n",generated,elapsed*1000/generated,max_resident);
}
