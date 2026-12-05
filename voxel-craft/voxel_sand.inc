// A moving stack only wakes its own vertical column. Separate waves keep
// gravity independent of traversal order and bound the work of a cave-in.
void World::reset_sand() noexcept {
    for(auto& work:sand_work_)work.fill(0);
    sand_blocked_.fill(0);sand_waiting_=sand_full_=false;sand_bank_=0;sand_cursor_=sand_words;
}
void World::wake_sand(int x,int z) noexcept {
    const int index=water_slot(x/kChunkSize,z/kChunkSize)*water_area+(z%kChunkSize)*kChunkSize+x%kChunkSize;
    sand_work_[1-sand_bank_][index/32]|=1u<<(index%32);
    sand_waiting_=true;
}
void World::forget_sand(int slot) noexcept {
    const int first=slot*(water_area/32);
    for(auto& work:sand_work_)std::fill_n(work.begin()+first,water_area/32,0);
    std::fill_n(sand_blocked_.begin()+first,water_area/32,0);
}
int World::edit_cost(int x,int y,int z,std::uint8_t id)const noexcept {
    TerrainEdit key{origin_x()+x,origin_z()+z,std::uint8_t(y),id,0,0};
    auto end=changes_.edits.begin()+edit_count_;
    auto it=std::lower_bound(changes_.edits.begin(),end,key);
    return it==end || key<*it?1:it->original==id?-1:0;
}
unsigned World::advance_sand(unsigned budget) noexcept {
    if(sand_cursor_==sand_words){
        if(!sand_waiting_)return 0;
        sand_waiting_=false;sand_cursor_=0;sand_bank_=1-sand_bank_;
    }
    unsigned processed=0,moved=0;
    while(processed<budget && sand_cursor_<sand_words){
        const int word=sand_cursor_;
        auto& mask=sand_work_[sand_bank_][word];
        if(!mask){++sand_cursor_;continue;}
        const unsigned bit=std::countr_zero(mask);
        mask&=mask-1;if(!mask)++sand_cursor_;
        const int index=word*32+bit, slot=index/water_area, lane=index%water_area;
        const int cx=streaming_?columns_[slot].x-origin_x()/kChunkSize:slot%kChunksX;
        const int cz=streaming_?columns_[slot].z-origin_z()/kChunkSize:slot/kChunksX;
        if(!resident(cx,cz))continue;
        ++processed;
        const int x=cx*kChunkSize+lane%kChunkSize,z=cz*kChunkSize+lane/kChunkSize;
        for(int y=1;y<kWorldY;++y){
            if(read_cell(block_index(x,y,z))!=kSand||solid(x,y-1,z))continue;
            int below=y-1;
            // Traverse a water column without erasing the sources on the way.
            while(below>0 && at(x,below,z)==kWater && !solid(x,below-1,z))--below;
            // Shifting a contiguous pile changes only its two ends. This also
            // avoids transient journal entries for all the interior cells.
            while(y+1<kWorldY && read_cell(block_index(x,y+1,z))==kSand)++y;
            bool destination_first=false;
            if(streaming_ && edit_count_>kEditLimit-2){
                const int from=edit_cost(x,y,z,kAir),to=edit_cost(x,below,z,kSand);
                if(edit_count_+from+to>kEditLimit){
                    sand_blocked_[word]|=1u<<bit;sand_full_=true;break;
                }
                destination_first=to<from;
            }
            if(destination_first)set(x,below,z,kSand);
            set(x,y,z,kAir);
            if(!destination_first)set(x,below,z,kSand);
            ++moved;
        }
    }
    return moved;
}
