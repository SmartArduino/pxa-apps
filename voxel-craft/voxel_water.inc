// Persistent blocks hold sources. Flow is a derived field in resident columns,
// so crossing an ocean or damming a river never consumes save edit entries.
void World::reset_water() noexcept {
    wet_layers_.fill(0);
    for(auto& bank:water_work_)bank.fill(0);
    water_bank_=0;water_cursor_=water_columns;water_waiting_=false;
}
void World::wake_water(int cx,int cz,std::uint32_t layers) noexcept {
    layers&=(1u<<kWorldY)-1;
    if(!layers||!resident(cx,cz))return;
    water_work_[1-water_bank_][water_slot(cx,cz)]|=layers;
    water_waiting_=true;
}
void World::wake_neighbours(int x,int y,int z) noexcept {
    const int cx=x/kChunkSize,cz=z/kChunkSize;
    const unsigned bit=1u<<y,layer=bit|(bit<<1)|(bit>>1);
    wake_water(cx,cz,layer);
    if(x%kChunkSize==0)wake_water(cx-1,cz,layer);
    if(x%kChunkSize==kChunkSize-1)wake_water(cx+1,cz,layer);
    if(z%kChunkSize==0)wake_water(cx,cz-1,layer);
    if(z%kChunkSize==kChunkSize-1)wake_water(cx,cz+1,layer);
}
void World::load_finite_water() noexcept {
    reset_water();
    for(int cz=0;cz<kChunksZ;++cz)for(int cx=0;cx<kChunksX;++cx){
        unsigned sources=0;
        for(int y=0;y<kWorldY;++y)for(int z=0;z<kChunkSize;++z){
            auto* row=blocks_.data()+block_index(cx*kChunkSize,y,cz*kChunkSize+z);
            if(std::find(row,row+kChunkSize,kWater)!=row+kChunkSize){sources|=1u<<y;break;}
        }
        wake_water(cx,cz,sources|(sources>>1));
        wake_water(cx-1,cz,sources);wake_water(cx+1,cz,sources);
        wake_water(cx,cz-1,sources);wake_water(cx,cz+1,sources);
    }
}
unsigned World::flow_level(int x,int y,int z) const noexcept {
    // Caller has already checked residency, including the mesher's one-cell halo.
    const int slot=water_slot(x/kChunkSize,z/kChunkSize);
    if(!(wet_layers_[slot]&(1u<<y)))return 0;
    const unsigned offset=((slot*kWorldY+y)*water_area)+(z%kChunkSize)*kChunkSize+x%kChunkSize;
    return (water_levels_[offset/2]>>((offset&1)*4))&15;
}
unsigned World::water_strength(int x,int y,int z) const noexcept {
    if(!in_bounds(x,y,z))return 0;
    const auto block=read_cell(block_index(x,y,z));
    return block==kWater?9:block==kAir?flow_level(x,y,z):0;
}
float World::water_height(int x,int y,int z) const noexcept {
    return .125f*std::min(8u,water_strength(x,y,z));
}
unsigned World::advance_water(unsigned budget) noexcept {
    if(water_cursor_==water_columns){
        if(!water_waiting_)return 0;
        water_bank_=1-water_bank_;water_cursor_=0;water_waiting_=false;
    }
    unsigned done=0;
    while(done<budget && water_cursor_<water_columns){
        const int slot=water_cursor_;
        auto& pending=water_work_[water_bank_][slot];
        if(!pending){++water_cursor_;continue;}
        const int y=std::countr_zero(pending);
        const unsigned bit=1u<<y;
        pending&=~bit;
        if(!pending)++water_cursor_;
        const auto& col=columns_[slot];
        const int cx=streaming_?col.x-origin_x()/kChunkSize:slot%kChunksX;
        const int cz=streaming_?col.z-origin_z()/kChunkSize:slot/kChunksX;
        if(!resident(cx,cz))continue;
        ++done;
        const int x0=cx*kChunkSize,z0=cz*kChunkSize;
        const auto can_feed_side=[&](int x,int z){
            const auto strength=water_strength(x,y,z);
            if(!strength)return 0u;
            if(y>0 && !solid(x,y-1,z) && water_strength(x,y-1,z)!=9)return 0u;
            return std::min(8u,strength)-1;
        };
        std::array<std::uint8_t,water_area/2> next{};
        bool wet=false;
        for(int dz=0;dz<kChunkSize;++dz)for(int dx=0;dx<kChunkSize;++dx){
            const int x=x0+dx,z=z0+dz;
            if(read_cell(block_index(x,y,z))!=kAir)continue;
            const unsigned strength=water_strength(x,y+1,z)?8u:
                std::max({can_feed_side(x-1,z),can_feed_side(x+1,z),
                          can_feed_side(x,z-1),can_feed_side(x,z+1)});
            if(!strength)continue;
            const int lane=dz*kChunkSize+dx;
            next[lane/2]|=std::uint8_t(strength<<((lane&1)*4));
            wet=true;
        }
        auto* levels=water_levels_.data()+(slot*kWorldY+y)*(water_area/2);
        const bool was_wet=wet_layers_[slot]&bit;
        if(was_wet==wet && (!wet||std::memcmp(levels,next.data(),next.size())==0))continue;
        if(wet){std::memcpy(levels,next.data(),next.size());wet_layers_[slot]|=bit;}
        else wet_layers_[slot]&=~bit;
        // Opposite corners invalidate the shared edge faces and vertical mesh seam.
        mark_dirty(x0,y,z0);mark_dirty(x0+kChunkSize-1,y,z0+kChunkSize-1);
        wake_neighbours(x0,y,z0);wake_neighbours(x0+kChunkSize-1,y,z0+kChunkSize-1);
    }
    return done;
}
