#pragma once
#include <string_view>
#include <cstdint>
namespace voxel {
inline constexpr int kFontColumns=14;
inline constexpr std::u32string_view kFontCharacters=U"VOXEL CRAFT0123456789SBYboxwitch+/失败保存成功空间不足档损坏或读取正在物品熔炼中完背包已满关新游戏加载设置选择模式沙盒生返回菜单继续标题画质手柄飞行开视角灵敏度低高反转上下触摸操作点按方块准星键自动跳跃音效恢复默认八定左移右看杆布局摇与映射最多两个请重试一后松长消流畅均衡精细d格距面特修改u限s有世界槽位未更覆盖放弃确此炉工台合原料燃产配向蛋煎木碗菇汤浆果玻璃羊毛板石煤矿铁铜蕨蘑肉熟锭剪刀棍镐斧铲需要先挖掘饱食指处无法前进退抬头浮连暂停";
inline constexpr int kLargeFontPageGlyphs=kFontColumns*(256/18);
inline constexpr int kHudFontTop=176,kHudFontColumns=216/18;
inline int select_font_size(float scale)noexcept {return scale>=1.5f?18:scale>=1.25f?14:10;}
inline int font_index(char32_t c)noexcept {auto p=kFontCharacters.find(c);return p==kFontCharacters.npos?-1:int(p);}
inline char32_t font_next(std::string_view s,std::size_t& at)noexcept {
    auto first=static_cast<unsigned char>(s[at++]);if(first<128)return first;
    unsigned n=first<224?1:first<240?2:3;char32_t c=first&((1u<<(6-n))-1);
    while(n--&&at<s.size())c=(c<<6)|(static_cast<unsigned char>(s[at++])&63);return c;
}
} // namespace voxel
