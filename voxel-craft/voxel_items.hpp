#pragma once
#include "voxel_world.hpp"

namespace voxel {
enum ItemId : std::uint8_t {
    kStick=32,kWoodPickaxe,kWoodAxe,kWoodShovel,kStonePickaxe,kStoneAxe,kStoneShovel,kBerry,kMeat,
    kCoal,kCopperIngot,kIronIngot,kCookedMeat,kCopperPickaxe,kCopperAxe,kCopperShovel,
    kIronPickaxe,kIronAxe,kIronShovel,kShears,kEgg,kFriedEgg,kBowl,kSoup,kBerryBowl,kItemEnd
};
enum class Tool : std::uint8_t { hand,pickaxe,axe,shovel,shears };
inline constexpr Tool tool_kind(std::uint8_t item)noexcept {
    if(item>=kWoodPickaxe&&item<=kStoneShovel)return Tool(1+(item-kWoodPickaxe)%3);
    if(item>=kCopperPickaxe&&item<=kIronShovel)return Tool(1+(item-kCopperPickaxe)%3);
    return item==kShears?Tool::shears:Tool::hand;
}
inline constexpr unsigned tool_speed(std::uint8_t item)noexcept {
    if(tool_kind(item)==Tool::hand)return 1;
    if(item>=kIronPickaxe)return 7;
    if(item>=kCopperPickaxe)return 5;
    return item>=kStonePickaxe?4:2;
}
inline constexpr std::uint8_t tool_life(std::uint8_t item)noexcept {
    if(tool_kind(item)==Tool::hand)return 0;
    if(item>=kIronPickaxe)return 240;
    if(item>=kCopperPickaxe)return 180;
    return item>=kStonePickaxe?132:60;
}
inline constexpr unsigned stack_limit(std::uint8_t item)noexcept {return tool_life(item)?1:64;}
inline constexpr bool valid_item(std::uint8_t item)noexcept {
    return (item>kAir&&item<kBlockCount&&item!=kBedrock&&item!=kWater)||(item>=kStick&&item<kItemEnd);
}
inline constexpr unsigned nutrition(std::uint8_t item) noexcept {
    return item==kBerry?3:item==kMeat?5:item==kCookedMeat?8:item==kFriedEgg?4:item==kSoup?6:item==kBerryBowl?7:0;
}
inline constexpr const char* item_name(std::uint8_t item)noexcept {
    switch(item){
    case kEgg:return "蛋";case kFriedEgg:return "煎蛋";case kBowl:return "木碗";case kSoup:return "菇汤";case kBerryBowl:return "浆果碗";
    case kSand:return "沙";case kGlass:return "玻璃";case kWool:return "羊毛";
    case kWood:return "原木";case kPlank:return "木板";case kTable:return "工作台";case kStone:return "石块";
    case kCoalOre:return "煤矿";case kIronOre:return "铁矿";case kCopperOre:return "铜矿";
    case kFurnace:return "熔炉";case kCopperBlock:return "铜块";case kFern:return "蕨";case kMushroom:return "蘑菇";
    case kBerry:return "浆果";case kMeat:return "肉";case kCookedMeat:return "熟肉";
    case kCoal:return "煤";case kCopperIngot:return "铜锭";case kIronIngot:return "铁锭";case kShears:return "剪刀";
    case kStick:return "木棍";
    case kWoodPickaxe:return "木镐";case kWoodAxe:return "木斧";case kWoodShovel:return "木铲";
    case kStonePickaxe:return "石镐";case kStoneAxe:return "石斧";case kStoneShovel:return "石铲";
    case kCopperPickaxe:return "铜镐";case kCopperAxe:return "铜斧";case kCopperShovel:return "铜铲";
    case kIronPickaxe:return "铁镐";case kIronAxe:return "铁斧";case kIronShovel:return "铁铲";
    default:return "";
    }
}
inline constexpr Tool preferred_tool(std::uint8_t block)noexcept {
    switch(block){
    case kStone:case kCobble:case kBrick:case kGlass:case kCoalOre:case kIronOre:case kCopperOre:
    case kCopperBlock:case kFurnace:return Tool::pickaxe;
    case kWood:case kPlank:case kTable:case kCactus:return Tool::axe;
    case kGrass:case kDirt:case kSand:case kSnow:case kGravel:return Tool::shovel;
    case kLeaves:case kWool:return Tool::shears;
    default:return Tool::hand;
    }
}
inline constexpr bool can_harvest(std::uint8_t block,std::uint8_t item)noexcept {
    if(block!=kCoalOre&&block!=kCopperOre&&block!=kIronOre)return true;
    return tool_kind(item)==Tool::pickaxe&&(block!=kIronOre||tool_speed(item)>=4);
}
} // namespace voxel
