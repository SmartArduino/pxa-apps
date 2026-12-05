// Streaming coordinates are integral in storage and chunk-local in physics/rendering.
namespace {
int floor_cell(int v,int scale) noexcept {
    int q=v/scale;
    return q-(v%scale<0);
}
int wrap_slot(int v,int size) noexcept {
    const int r=v%size;
    return r<0?r+size:r;
}
float terrain_noise(int x,int z,int scale,std::uint32_t seed) noexcept {
    const int gx=floor_cell(x,scale), gz=floor_cell(z,scale);
    const float u=smooth(float(x-gx*scale)/scale), v=smooth(float(z-gz*scale)/scale);
    const float a=hash_unit(gx,gz,seed), b=hash_unit(gx+1,gz,seed);
    const float c=hash_unit(gx,gz+1,seed), d=hash_unit(gx+1,gz+1,seed);
    const float lo=a+(b-a)*u, hi=c+(d-c)*u;
    return lo+(hi-lo)*v;
}
int terrain_height(int x,int z,std::uint32_t seed) noexcept {
    return 3+int(12*terrain_noise(x,z,32,seed)+4*terrain_noise(x,z,8,seed^0x8df0131u));
}
constexpr int column_stride=kChunkSize*kChunkSize*kWorldY;
constexpr int cell_offset(int x,int y,int z) noexcept {
    return (y*kChunkSize+z)*kChunkSize+x;
}
}

bool World::valid_changes(std::span<const std::byte> bytes) noexcept {
    if(bytes.size()<8||bytes.size()>sizeof(TerrainChanges)||(bytes.size()-8)%sizeof(TerrainEdit))return false;
    std::int32_t origin[2];
    std::memcpy(origin,bytes.data(),8);
    for(int n:origin)if(n < -kOriginLimit || n > kOriginLimit || n%8)return false;
    TerrainEdit previous{};
    for(std::size_t off=8;off<bytes.size();off+=sizeof(TerrainEdit)){
        TerrainEdit e;
        std::memcpy(&e,bytes.data()+off,sizeof(e));
        if(e.x < -kOriginLimit || e.x >= kOriginLimit+kStreamSide ||
           e.z < -kOriginLimit || e.z >= kOriginLimit+kStreamSide ||
           e.y>=kWorldY || e.block>=kBlockCount || e.original>=kBlockCount ||
           e.block==e.original || e.reserved || (off>8 && !(previous<e)))return false;
        previous=e;
    }
    return true;
}

void World::start_stream(std::uint32_t seed,std::span<const std::byte> saved,bool rich) noexcept {
    reset_water();reset_sand();
    rich_terrain_=rich;
    streaming_=true;seed_=seed;edit_count_=0;
    changes_.origin_x=changes_.origin_z=0;
    if(!saved.empty()&&valid_changes(saved)){
        std::memcpy(&changes_,saved.data(),saved.size());
        edit_count_=int((saved.size()-8)/sizeof(TerrainEdit));
    }
    for(auto& c:columns_)c.ready=false;
    for(auto& m:meshes_)m.built=false;
    radius_=-1;remaining_=0;++revision_;
}
int World::column_slot(int cx,int cz) const noexcept {
    // The local indices are in [0,kStreamChunks), so each sum wraps at most once.
    int sx=cx+ring_x_,sz=cz+ring_z_;
    if(sx>=kStreamChunks)sx-=kStreamChunks;
    if(sz>=kStreamChunks)sz-=kStreamChunks;
    return sz*kStreamChunks+sx;
}
bool World::resident(int cx,int cz) const noexcept {
    if(!streaming_)return unsigned(cx)<kChunksX && unsigned(cz)<kChunksZ;
    return unsigned(cx)<kStreamChunks && unsigned(cz)<kStreamChunks && columns_[column_slot(cx,cz)].ready;
}
int World::mesh_slot(int cx,int cy,int cz) const noexcept {
    if(streaming_){
        cx=(origin_x()/kChunkSize+cx)&(kChunksX-1);
        cz=(origin_z()/kChunkSize+cz)&(kChunksZ-1);
    }
    return (cy*kChunksZ+cz)*kChunksX+cx;
}
void World::dirty_column(int cx,int cz) noexcept {
    if(!resident(cx,cz))return;
    for(int y=0;y<kChunksY;++y)meshes_[mesh_slot(cx,y,cz)].built=false;
}
void World::focus(int x,int z,float distance,bool warm) noexcept {
    if(!streaming_)return;
    const int gx=floor_cell(x,kChunkSize), gz=floor_cell(z,kChunkSize);
    const int radius=std::clamp(int(std::ceil(distance/kChunkSize))+1,1,kStreamChunks/2);
    if(gx!=focus_x_ || gz!=focus_z_ || radius!=radius_){
        focus_x_=gx;focus_z_=gz;radius_=radius;
        const int ox=std::clamp(gx-kStreamChunks/2,-kOriginLimit/kChunkSize,kOriginLimit/kChunkSize);
        const int oz=std::clamp(gz-kStreamChunks/2,-kOriginLimit/kChunkSize,kOriginLimit/kChunkSize);
        changes_.origin_x=ox*kChunkSize;changes_.origin_z=oz*kChunkSize;
        ring_x_=wrap_slot(ox,kStreamChunks);ring_z_=wrap_slot(oz,kStreamChunks);
        for(auto& c:columns_){
            if(!c.ready)continue;
            const int cx=c.x-ox,cz=c.z-oz;
            if(unsigned(cx)<kStreamChunks&&unsigned(cz)<kStreamChunks&&
               std::abs(c.x-gx)<=radius&&std::abs(c.z-gz)<=radius)continue;
            const auto slot=int(&c-columns_.data());
            const auto layers=wet_layers_[slot]|c.edited_layers;
            wet_layers_[slot]=water_work_[0][slot]=water_work_[1][slot]=0;
            forget_sand(slot);
            c.ready=false;
            if(layers){
                wake_water(cx-1,cz,layers);wake_water(cx+1,cz,layers);
                wake_water(cx,cz-1,layers);wake_water(cx,cz+1,layers);
            }
            dirty_column(cx-1,cz);dirty_column(cx+1,cz);dirty_column(cx,cz-1);dirty_column(cx,cz+1);
        }
        remaining_=0;
        for(int cz=0;cz<kStreamChunks;++cz)for(int cx=0;cx<kStreamChunks;++cx){
            int dx=ox+cx-gx,dz=oz+cz-gz;
            if(std::abs(dx)>radius||std::abs(dz)>radius||resident(cx,cz))continue;
            pending_[remaining_++]={std::uint8_t(cx),std::uint8_t(cz),std::uint16_t(dx*dx+dz*dz)};
        }
        std::sort(pending_.begin(),pending_.begin()+remaining_,[](Pending a,Pending b){return a.distance>b.distance;});
        ++revision_;
    }
    if(warm)while(remaining_&&pending_[remaining_-1].distance<=2)pump(1);
}
unsigned World::pump(unsigned budget) noexcept {
    unsigned built=0;
    while(remaining_&&built<budget){
        auto cell=pending_[--remaining_];
        generate_column(cell.x,cell.z);
        dirty_column(cell.x,cell.z);
        dirty_column(cell.x+1,cell.z);dirty_column(cell.x-1,cell.z);
        dirty_column(cell.x,cell.z+1);dirty_column(cell.x,cell.z-1);
        ++built;
    }
    if(built)++revision_;
    return built;
}
void World::generate_column(int cx,int cz) noexcept {
    const int sx=origin_x()+cx*kChunkSize,sz=origin_z()+cz*kChunkSize;
    const int slot=column_slot(cx,cz);
    std::array<std::uint8_t,column_stride> blocks;
    // A four-block vein cell shares one hash across its entire volume.
    constexpr int vein_size=4;
    std::uint32_t veins[kChunkSize/vein_size][kChunkSize/vein_size][kWorldY/vein_size];
    if(rich_terrain_){
        for(int z=0;z<kChunkSize/vein_size;++z)for(int x=0;x<kChunkSize/vein_size;++x){
            const auto column=unsigned(sx/vein_size+x)*0x27d4eb2du^unsigned(sz/vein_size+z)*0x165667b1u^seed_;
            for(int y=0;y<kWorldY/vein_size;++y)veins[z][x][y]=hash_u32(column^(unsigned(y)*0x9e3779b9u));
        }
    }

    for(int z=0;z<kChunkSize;++z)for(int x=0;x<kChunkSize;++x){
        const int wx=sx+x,wz=sz+z,h=terrain_height(wx,wz,seed_);
        const bool beach=h<=kSeaLevel+1;
        const auto plant=hash_unit(wx,wz,seed_^0xa78bccu);
        for(int y=0;y<kWorldY;++y){
            BlockId b=kAir;
            if(y==0)b=kBedrock;
            else if(y<h-2)b=kStone;
            else if(y<h)b=beach?kSand:kDirt;
            else if(y==h)b=beach?kSand:h>=16?kSnow:kGrass;
            else if(y<=kSeaLevel)b=kWater;
            else if(y==h+1&&!beach&&h<16&&plant>.962f)b=plant>.992f?kFlower:kBush;
            else if(beach&&h>kSeaLevel&&y<=h+2&&plant>.988f)b=kCactus;
            if(rich_terrain_){
                const auto vein=veins[z/vein_size][x/vein_size][y/vein_size];
                if(b==kStone&&(vein&7)<4){
                    const int radius=std::abs((wx&3)-int((vein>>4)&3))+std::abs((wz&3)-int((vein>>6)&3))+std::abs((y&3)-int((vein>>8)&3));
                    if(radius<=2)b=(vein&7)==0&&y<=9?kIronOre:(vein&7)==1&&y<=14?kCopperOre:kCoalOre;
                }
                if(b==kBush)b=plant<.972f?kFern:plant>.986f?kMushroom:kBush;
            }
            blocks[cell_offset(x,y,z)]=b;
        }
    }
    // Sample tree anchors in the halo as well. Every column computes the same canopy
    // on either side of its edge, irrespective of which neighbour was loaded first.
    constexpr int grid=8;
    for(int tz=floor_cell(sz-2,grid);tz<=floor_cell(sz+kChunkSize+1,grid);++tz)
        for(int tx=floor_cell(sx-2,grid);tx<=floor_cell(sx+kChunkSize+1,grid);++tx){
            const auto bits=hash_u32(unsigned(tx)*0x9e3779b9u^unsigned(tz)*0x85ebca6bu^seed_);
            if((bits&3)==0)continue;
            const int ax=tx*grid+2+int((bits>>2)&3),az=tz*grid+2+int((bits>>4)&3);
            const int h=terrain_height(ax,az,seed_);
            if(h<=kSeaLevel+1||h>=16)continue;
            const int crown=h+4+int((bits>>6)&1);
            for(int y=crown-2;y<=crown+1;++y){
                const int r=y<crown?2:1;
                for(int z=std::max(sz,az-r);z<std::min(sz+kChunkSize,az+r+1);++z)
                    for(int x=std::max(sx,ax-r);x<std::min(sx+kChunkSize,ax+r+1);++x){
                        if(std::abs(x-ax)==r&&std::abs(z-az)==r&&
                           (y==crown+1||((bits>>(8+(x>ax)+2*(z>az)))&1)))continue;
                        auto& cell=blocks[cell_offset(x-sx,y,z-sz)];
                        if(cell==kAir||cell==kFlower||cell==kBush||cell==kFern||cell==kMushroom)cell=kLeaves;
                    }
            }
            if(unsigned(ax-sx)<kChunkSize&&unsigned(az-sz)<kChunkSize)
                for(int y=h+1;y<=crown;++y)blocks[cell_offset(ax-sx,y,az-sz)]=kWood;
        }
    std::uint32_t edited_layers=0;
    auto end=changes_.edits.begin()+edit_count_;
    for(int x=sx;edit_count_&&x<sx+kChunkSize;++x){
        auto it=std::lower_bound(changes_.edits.begin(),end,TerrainEdit{x,sz,0,0,0,0});
        for(;it!=end&&it->x==x&&it->z<sz+kChunkSize;++it){
            blocks[cell_offset(x-sx,it->y,it->z-sz)]=it->block;
            edited_layers|=1u<<it->y;
            wake_sand(it->x-origin_x(),it->z-origin_z());
        }
    }
    auto* dst=blocks_.data()+slot*(column_stride/8*5);
    for(int offset=0;offset<column_stride;offset+=8,dst+=5){
        unsigned high=0;
        for(int j=0;j<8;j+=2){
            const auto lo=blocks[offset+j],hi=blocks[offset+j+1];
            dst[j/2]=(lo&15)|(hi<<4);
            high|=((lo>>4)|((hi>>4)<<1))<<j;
        }
        dst[4]=std::uint8_t(high);
    }
    columns_[slot]={sx/kChunkSize,sz/kChunkSize,true,edited_layers};
    const auto changed=edited_layers|(edited_layers>>1)|(edited_layers<<1);
    wake_water(cx,cz,changed);
    constexpr int adjacent[][2]={{1,0},{-1,0},{0,1},{0,-1}};
    for(auto& d:adjacent){
        const int nx=cx+d[0],nz=cz+d[1];
        if(!resident(nx,nz))continue;
        const int neighbour=column_slot(nx,nz);
        const auto levels=wet_layers_[neighbour]|columns_[neighbour].edited_layers;
        // A newly resident ocean can supply an earlier loaded excavation.
        wake_water(nx,nz,changed|levels);
        wake_water(cx,cz,levels);
    }
}
std::size_t World::block_index(int x,int y,int z) const noexcept {
    if(!streaming_)return (y*kWorldZ+z)*kWorldX+x;
    return column_slot(x/kChunkSize,z/kChunkSize)*column_stride+
        cell_offset(x%kChunkSize,y,z%kChunkSize);
}
std::uint8_t World::read_cell(std::size_t index) const noexcept {
    if(!streaming_)return blocks_[index];
    const auto* group=blocks_.data()+(index/8)*5;
    const unsigned lane=index%8;
    return ((group[lane/2]>>(4*(lane&1)))&15)|(((group[4]>>lane)&1)<<4);
}
void World::write_cell(std::size_t index,std::uint8_t id) noexcept {
    if(!streaming_){blocks_[index]=id;return;}
    auto* group=blocks_.data()+(index/8)*5;
    const unsigned lane=index%8,shift=4*(lane&1);
    group[lane/2]=(group[lane/2]&~(15u<<shift))|((id&15)<<shift);
    group[4]=(group[4]&~(1u<<lane))|((id>>4)<<lane);
}
void World::read_run(std::size_t index,std::uint8_t* out,int count) const noexcept {
    if(!streaming_){std::memcpy(out,blocks_.data()+index,count);return;}
    if(count==1){*out=read_cell(index);return;}
    // Interior mesh rows start at a chunk edge and comprise whole groups of eight.
    const auto* group=blocks_.data()+(index/8)*5;
    for(int i=0;i<count;i+=8,group+=5){
        const unsigned high=group[4];
        for(int j=0;j<8;j+=2){
            const unsigned pair=group[j/2],bits=high>>j;
            out[i+j]=(pair&15)|((bits&1)<<4);
            out[i+j+1]=(pair>>4)|((bits&2)<<3);
        }
    }
}
bool World::can_edit(int x,int y,int z) const noexcept {
    if(!in_bounds(x,y,z))return false;
    if(!streaming_||edit_count_<kEditLimit)return true;
    TerrainEdit key{origin_x()+x,origin_z()+z,std::uint8_t(y),0,0,0};
    auto end=changes_.edits.begin()+edit_count_;
    auto it=std::lower_bound(changes_.edits.begin(),end,key);
    return it!=end&&!(key<*it);
}
