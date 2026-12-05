#pragma once
#include "voxel_inventory.hpp"
#include <string_view>

namespace voxel {
// The station preview and the actual craft share these same occupied cells.
struct Recipe {
    std::uint8_t material,output,count,width;
    std::string_view pattern;
    int height()const noexcept {return int(pattern.size())/width;}
    std::uint8_t cell(int x,int y,bool mirror=false)const noexcept {
        if(x>=width||y>=height())return kAir;
        const auto c=pattern[y*width+(mirror?width-1-x:x)];
        return c=='A'?material:c=='s'?std::uint8_t(kStick):c=='b'?std::uint8_t(kBowl):std::uint8_t(kAir);
    }
    bool matches(std::uint8_t expected,std::uint8_t actual)const noexcept {
        return expected==actual||(expected==kStone&&actual==kCobble);
    }
    ItemStack product()const noexcept {return {output,count,tool_life(output)};}
};
inline constexpr Recipe recipes[]={
    {kWood,kPlank,4,1,"A"},{kPlank,kStick,4,1,"AA"},{kPlank,kTable,1,2,"AAAA"},
    {kStone,kFurnace,1,3,"AAAA.AAAA"},
    {kPlank,kWoodPickaxe,1,3,"AAA.s..s."},{kPlank,kWoodAxe,1,2,"AAAs.s"},{kPlank,kWoodShovel,1,1,"Ass"},
    {kStone,kStonePickaxe,1,3,"AAA.s..s."},{kStone,kStoneAxe,1,2,"AAAs.s"},{kStone,kStoneShovel,1,1,"Ass"},
    {kCopperIngot,kCopperPickaxe,1,3,"AAA.s..s."},{kCopperIngot,kCopperAxe,1,2,"AAAs.s"},{kCopperIngot,kCopperShovel,1,1,"Ass"},
    {kIronIngot,kIronPickaxe,1,3,"AAA.s..s."},{kIronIngot,kIronAxe,1,2,"AAAs.s"},{kIronIngot,kIronShovel,1,1,"Ass"},
    {kIronIngot,kShears,1,2,"A..A"},{kCopperIngot,kCopperBlock,1,2,"AAAA"},{kCopperBlock,kCopperIngot,4,1,"A"},
    {kPlank,kBowl,4,3,"A.A.A."},{kMushroom,kSoup,1,1,"Ab"},{kBerry,kBerryBowl,1,2,"AA.b"}
};
inline constexpr std::array<std::uint8_t,5> smelting_inputs{kCopperOre,kIronOre,kSand,kMeat,kEgg};
inline constexpr std::uint8_t smelted(std::uint8_t feed)noexcept {
    switch(feed){case kCopperOre:return kCopperIngot;case kIronOre:return kIronIngot;
    case kEgg:return kFriedEgg;case kMeat:return kCookedMeat;case kSand:return kGlass;default:return kAir;}
}
inline constexpr bool is_fuel(std::uint8_t id)noexcept {return id==kCoal||id==kWood||id==kPlank;}
// One ingredient per cell, reserved from a real stack. Reservations never
// copy items: closing a menu or cancelling a recipe needs no return buffer.
struct CraftingGrid {
    std::array<std::int8_t,9> sources{-1,-1,-1,-1,-1,-1,-1,-1,-1};
    void clear() noexcept { sources.fill(-1); }
    unsigned reserved(int slot) const noexcept {
        unsigned n=0;for(auto source:sources)n+=source==slot;return n;
    }
    unsigned available(const Inventory& bag,int slot) const noexcept {
        if(slot<0||slot>=kInventorySlots)return 0;
        const unsigned count=bag.slots[slot].count,n=reserved(slot);
        return count>=n?count-n:0;
    }
    ItemStack ingredient(const Inventory& bag,int cell) const noexcept {
        if(cell<0||cell>=9)return {};
        const int slot=sources[cell];
        return slot>=0&&slot<kInventorySlots&&bag.slots[slot].count>=reserved(slot)
            ?ItemStack{bag.slots[slot].block,1,bag.slots[slot].wear}:ItemStack{};
    }
    bool put(const Inventory& bag,int cell,int slot) noexcept {
        if(cell<0||cell>=9||!available(bag,slot))return false;
        sources[cell]=std::int8_t(slot);return true;
    }
    // Normalize the occupied bounding rectangle so a 2x2 recipe may sit at
    // any corner of a 3x3 table. Empty interior cells still matter.
    ItemStack result(const Inventory& bag,int side) const noexcept {
        if(side!=2&&side!=3)return {};
        int x0=side,y0=side,x1=-1,y1=-1,occupied=0;
        for(int y=0;y<side;++y)for(int x=0;x<side;++x){
            const int at=y*3+x;if(sources[at]<0)continue;
            if(!ingredient(bag,at).count)return {};
            x0=std::min(x0,x);y0=std::min(y0,y);x1=std::max(x1,x);y1=std::max(y1,y);++occupied;
        }
        for(int y=0;y<3;++y)for(int x=0;x<3;++x)
            if((y>=side||x>=side)&&sources[y*3+x]>=0)return {};
        if(!occupied)return {};
        for(const auto& recipe:recipes){
            if(recipe.width!=x1-x0+1||recipe.height()!=y1-y0+1)continue;
            bool normal=true,mirror=true;
            for(int y=0;y<recipe.height();++y)for(int x=0;x<recipe.width;++x){
                const auto b=ingredient(bag,(y0+y)*3+x0+x).block;
                normal&=recipe.matches(recipe.cell(x,y),b);
                mirror&=recipe.matches(recipe.cell(x,y,true),b);
            }
            if(normal||mirror)return recipe.product();
        }
        return {};
    }
    ItemStack smelt_result(const Inventory& bag) const noexcept {
        for(int cell=0;cell<9;++cell)if(cell!=0&&cell!=3&&sources[cell]>=0)return {};
        if(!is_fuel(ingredient(bag,3).block))return {};
        const auto output=smelted(ingredient(bag,0).block);
        return output?ItemStack{output,1}:ItemStack{};
    }
    bool reserve_recipe(const Inventory& bag,int index,bool furnace) noexcept {
        if(index<0||index>=int(furnace?smelting_inputs.size():std::size(recipes)))return false;
        CraftingGrid next;
        for(int cell=0;cell<9;++cell){
            const bool fuel=furnace&&cell==3;
            const auto required=furnace?(cell==0?smelting_inputs[index]:std::uint8_t(kAir)):
                                          recipes[index].cell(cell%3,cell/3);
            if(!fuel&&required==kAir)continue;
            int slot=0;
            for(;slot<kInventorySlots;++slot){
                const auto id=bag.slots[slot].block;
                if((fuel?is_fuel(id):id==required||(required==kStone&&id==kCobble))&&next.put(bag,cell,slot))break;
            }
            if(slot==kInventorySlots)return false;
        }
        *this=next;return true;
    }
    bool take_result(Inventory& bag,int side) noexcept {return commit(bag,result(bag,side));}
    bool take_smelt(Inventory& bag) noexcept {return commit(bag,smelt_result(bag));}
private:
    bool commit(Inventory& bag,ItemStack output) noexcept {
        if(!output.count)return false;
        auto updated=bag;
        for(auto source:sources)if(source>=0&&!updated.consume(source))return false;
        if(!updated.add(output.block,output.count))return false;
        for(auto& source:sources)
            if(source>=0&&updated.slots[source].block!=bag.slots[source].block)source=-1;
        bag=updated;
        // Leave the shape for another craft only while every reservation is
        // still backed by its stack. Output admission is transactional.
        for(int slot=0;slot<kInventorySlots;++slot)
            if(bag.slots[slot].count<reserved(slot))
                for(auto& source:sources)if(source==slot)source=-1;
        return true;
    }
};
static_assert(sizeof(CraftingGrid)==9);
} // namespace voxel
