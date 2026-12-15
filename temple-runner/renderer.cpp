// SPDX-License-Identifier: MIT
#include "sky_data.hpp"
#include "renderer.hpp"
#include "guardian_data.hpp"
#include "track_geometry.hpp"
#include "player_animation.hpp"
#include "font_data.hpp"
#include "hud_type.hpp"
#include "hud_skin.hpp"
#include "material_data.hpp"
#ifndef RELIC_BAKE_STRIDE
#include "stride_data.hpp"
#endif
#include <pxa/game_upload.hpp>
#include <pxa/canvas_geometry.hpp>
#include <pxa/ui_geometry.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
namespace relic {
namespace {
constexpr int actor_material=40;
constexpr int foliage_material=34;
constexpr int river_material=37;
constexpr int sign_material=38,inlay_material=39;
constexpr int guardian_material=56;
constexpr uint8_t stride_slot=17;
constexpr uint8_t actor_texels[16]={208,209,210,211,212,213,214,215,216,217,218,219,220,221,222,223};
constexpr int fog_start=8,deck_start=fog_start+3*3*8;
constexpr int deck_rows=12,deck_lights=8,deck_albedos=28;
constexpr int stone_tiles[]={4,6,7,10};
constexpr unsigned stone_index(unsigned base,unsigned biome){
 if(base>=25)return 226+6*(base-25);
 if(base>=20)return 68+8*(base-20);
 return biome==1?240+(15*base+9)/19:16+2*((23*base+9)/19);
}
static_assert(std::size(scenery::normal_gain)==3*2*9);
constexpr float PI=3.14159265f;
constexpr float ring[9][8][2]={{{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f}},{{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f}},{{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f}},{{1.00000000f,0.00000000f},{-0.50000000f,0.86602540f},{-0.50000000f,-0.86602540f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f}},{{1.00000000f,0.00000000f},{0.00000000f,1.00000000f},{-1.00000000f,0.00000000f},{-0.00000000f,-1.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f}},{{1.00000000f,0.00000000f},{0.30901699f,0.95105652f},{-0.80901699f,0.58778525f},{-0.80901699f,-0.58778525f},{0.30901699f,-0.95105652f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f}},{{1.00000000f,0.00000000f},{0.50000000f,0.86602540f},{-0.50000000f,0.86602540f},{-1.00000000f,0.00000000f},{-0.50000000f,-0.86602540f},{0.50000000f,-0.86602540f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f}},{{1.00000000f,0.00000000f},{0.62348980f,0.78183148f},{-0.22252093f,0.97492791f},{-0.90096887f,0.43388374f},{-0.90096887f,-0.43388374f},{-0.22252093f,-0.97492791f},{0.62348980f,-0.78183148f},{0.00000000f,0.00000000f}},{{1.00000000f,0.00000000f},{0.70710678f,0.70710678f},{0.00000000f,1.00000000f},{-0.70710678f,0.70710678f},{-1.00000000f,0.00000000f},{-0.70710678f,-0.70710678f},{-0.00000000f,-1.00000000f},{0.70710678f,-0.70710678f}}};
// Dedicated smooth-light palette, outside the material atlas indices.
using materials::actor_colors;
constexpr V3 actor_ring12[12]={{1,0,0},{.8660254f,0,.5f},{.5f,0,.8660254f},{0,0,1},{-.5f,0,.8660254f},{-.8660254f,0,.5f},{-1,0,0},{-.8660254f,0,-.5f},{-.5f,0,-.8660254f},{0,0,-1},{.5f,0,-.8660254f},{.8660254f,0,-.5f}};
constexpr float ridge_y[3][11]={{0.36000000f,0.31949747f,0.32296910f,0.34738321f,0.35330489f,0.35539341f,0.38308702f,0.41022037f,0.39175264f,0.34494339f,0.32530029f},{0.34674606f,0.34131518f,0.37232507f,0.39132600f,0.39066246f,0.40469304f,0.43035473f,0.42203213f,0.37535777f,0.34465797f,0.35723324f},{0.36264757f,0.39421442f,0.42632144f,0.42867211f,0.42949762f,0.44775623f,0.44826090f,0.40766459f,0.36839069f,0.37532064f,0.40560126f}};
constexpr float gate_outer[][2]={{4.35f,3.2f},{4.35f,5.42f},{3.72f,5.42f},{3.72f,7.12f},
                                 {-3.72f,7.12f},{-3.72f,5.42f},{-4.35f,5.42f},{-4.35f,3.2f}};
constexpr float gate_inner[][2]={{3.07f,3.2f},{3.07f,4.90f},{2.62f,4.90f},{2.62f,5.70f},
                                 {-2.62f,5.70f},{-2.62f,4.90f},{-3.07f,4.90f},{-3.07f,3.2f}};
constexpr uint32_t GOLD=0xf4c66b, IVORY=0xf6efd7, INK=0x102c29, JADE=0x78d4ac;
uint16_t rgb(uint32_t c){return uint16_t(((c>>19)&31)<<11|((c>>10)&63)<<5|((c>>3)&31));}
uint32_t fog_color=0x728f7b;
uint32_t lit(uint32_t c,float l,float fog){
 int r=int(((c>>16)&255)*l),g=int(((c>>8)&255)*l),b=int((c&255)*l);
 return uint32_t(std::clamp(int(r*(1-fog)+((fog_color>>16)&255)*fog),0,255))<<16|uint32_t(std::clamp(int(g*(1-fog)+((fog_color>>8)&255)*fog),0,255))<<8|std::clamp(int(b*(1-fog)+(fog_color&255)*fog),0,255);
}
V3 sub(V3 a,V3 b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
V3 add(V3 a,V3 b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
V3 mul(V3 a,float f){return {a.x*f,a.y*f,a.z*f};}
V3 cross(V3 a,V3 b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
V3 norm(V3 a){float l=std::sqrt(a.x*a.x+a.y*a.y+a.z*a.z);return l>.0001f?mul(a,1/l):V3{1,0,0};}
struct Projected {
 V3 world;
 float distance;
 int16_t x,y;
 uint16_t depth;
 uint8_t outside,light;
};
inline void project(const Renderer& scene,Projected& point){
 const float dx=point.world.x-scene.camera_x,dy=point.world.y-scene.camera_height-scene.bob,dz=point.world.z-scene.camera_z;
 const float forward=dx*scene.view_sin+dz*scene.view_cos;
 point.distance=forward*scene.camera_pitch_cos-dy*scene.camera_pitch_sin;
 if(point.distance<=1.f){point.outside=16;return;}
 const float scale=scene.focal/point.distance,horizontal=(dx*scene.view_cos-dz*scene.view_sin)*scale;
 const float vertical=-(dy*scene.camera_pitch_cos+forward*scene.camera_pitch_sin)*scale;
 const float across=scene.width*.5f+horizontal+vertical*scene.roll,down=scene.screen_y+vertical-horizontal*scene.roll;
 point.outside=(across<0)|((across>scene.width)<<1)|((down<0)<<2)|((down>scene.height)<<3);
 point.x=int16_t(std::clamp(across,-1500.f,1500.f)*16);point.y=int16_t(std::clamp(down,-1500.f,1500.f)*16);
 point.depth=scene.depth?pxa::game::painter_depth_from_z(point.distance):0;
}
inline bool covers_sample(int first,int second,int third,int fourth){
 const int cell=(first+7)>>4;
 return ((second+7)>>4)!=cell||((third+7)>>4)!=cell||((fourth+7)>>4)!=cell;
}
bool on_bridge(const State& state,float across,float along){
 if(std::abs(across)>2.9f||along>state.next_turn+2.9f)return false;
 const int lane=across<-.9f?0:across>.9f?2:1;
 if(!(road_lanes(along)&(1u<<lane)))return false;
 for(unsigned index=0;index<state.count;++index){
  const auto& object=state.objects[index];
  if(object.kind!=Kind::Gap||std::abs(object.distance-along)>2*paving_length)continue;
  const float joint=track::gap_joint(object.distance);
  if(along>=track::gap_edge(joint,across,-1)&&along<=track::gap_edge(joint,across,1))return false;
 }
 return true;
}
uint32_t nextchar(const char*& p){uint32_t c=uint8_t(*p++);if(c<128)return c;int n=c<224?1:c<240?2:3;c&=n==1?31:n==2?15:7;while(n--&&*p)c=(c<<6)|(uint8_t(*p++)&63);return c;}
int glyph(uint32_t c){if(c>=32&&c<127)return int(c)-32;auto end=std::end(font::codes);auto it=std::lower_bound(std::begin(font::codes)+95,end,c);return it!=end&&*it==c?int(it-font::codes):0;}
float label_advance(const char* p){
 float advance=0;
 while(*p)advance+=font::advance[glyph(nextchar(p))];
 return advance;
}
}
namespace {
uint16_t staging[32778];
auto upload_buffer(){return std::as_writable_bytes(std::span{staging});}
void flatten_relief(std::span<std::byte> atlas,int slot){
 auto restore=[&](int left,int top,int size){
  for(int row=top;row<top+size;++row)for(int column=left;column<left+size;++column){
   auto& texel=atlas[row*256+column];
   const unsigned packed=std::to_integer<unsigned>(texel);
   texel=std::byte(packed>=253?202:stone_index((packed-1)%deck_albedos,0));
  }
 };
 if(slot==9){restore(128,0,64);return;}
 for(int tile:stone_tiles){
  restore(tile%4*64,tile/4*64,64);
  restore(tile%8*32,192+tile/8*32,32);
  restore(128+tile%8*16,224+tile/8*16,16);
 }
}
void draw_effect(pxa::game::Frame& frame,Renderer::Effect kind,pxa::game::Sprite sprite,uint16_t color,float hud_scale=1){
 const bool skill=kind>=Renderer::Effect::Ward;
 if(skill){
  static_assert(std::size(hud_skin::skills)==int(Renderer::Effect::Wake)-int(Renderer::Effect::Ward)+1);
  const auto& region=hud_skin::skills[int(kind)-int(Renderer::Effect::Ward)];
  sprite.source_x=uint16_t(region[0]*hud_scale);sprite.source_y=uint16_t(region[1]*hud_scale);
  sprite.source_width=uint16_t(region[2]*hud_scale);sprite.source_height=uint16_t(region[3]*hud_scale);
 }else{
  sprite.source_x=uint16_t(int(kind)*32);sprite.source_y=96;
  sprite.source_width=sprite.source_height=32;
 }
 pxa::game::SpriteOptions options;options.solid_color=true;options.texel_alpha=true;options.color={color};
 frame.sprites({uint8_t(skill?15:9)},{&sprite,1},options);
}
static bool upload_packed(pxa::game::Upload& u,uint8_t slot,uint16_t w,uint16_t h,std::span<const uint8_t> block,bool* effects=nullptr,bool halve=false,const uint8_t* remap=nullptr,bool flat_rock=false){
  if(effects&&(w!=256||h!=128))return false;
  auto scratch=upload_buffer();
  auto dest=std::span{scratch}.subspan(pxa::game::Upload::header_bytes,size_t(w)*h);
  size_t in=0,out=0;
  while(in<block.size()){
   unsigned token=block[in++];size_t len=(token&127)+(token<128?1:3);
   if(len>dest.size()-out)return false;
   if(token<128){
    if(len>block.size()-in)return false;
    std::memcpy(dest.data()+out,block.data()+in,len);in+=len;out+=len;
   }else{
    if(block.size()-in<2)return false;
    unsigned back=block[in]|(unsigned(block[in+1])<<8);in+=2;
    if(!back||back>out)return false;
    for(size_t i=0;i<len;++i,++out)dest[out]=dest[out-back];
   }
  }
  if(out!=dest.size())return false;
  if(flat_rock)flatten_relief(dest,slot);
  if(remap)for(auto& pixel:dest)pixel=std::byte(remap[std::to_integer<uint8_t>(pixel)]);
  if(slot==4&&dest.size()>=sizeof(actor_texels))std::memcpy(dest.data(),actor_texels,sizeof(actor_texels));
  if(halve){
   const int small_w=w/2,small_h=h/2;
   for(int y=0;y<small_h;++y)for(int x=0;x<small_w;++x)dest[y*small_w+x]=dest[(2*y)*w+2*x];
   if(slot>=5&&slot<=7){
    for(int row=0;row<32;++row)std::memcpy(dest.data()+(80+row)*128,dest.data()+(224+row)*256,128);
    for(int row=0;row<16;++row)std::memcpy(dest.data()+(112+row)*128,dest.data()+(224+row)*256+128,64);
    for(int row=0;row<8;++row)std::memcpy(dest.data()+(112+row)*128+64,dest.data()+(240+row)*256+128,32);
   }
   return bool(u.texture({slot},small_w,small_h,dest.first(small_w*small_h)));
  }
  if(effects){
   *effects=bool(u.texture({slot},w,h,dest));
   if(*effects)return true;
   return bool(u.texture({slot},256,96,dest.first(256*96)));
  }
  return bool(u.texture({slot},w,h,dest));
}
bool upload_world(pxa::game::Renderer& target,pxa::game::Upload& upload,bool relief){
 return target.supports(pxa::game::RenderCapability::painter_polygon)&&
        target.supports(pxa::game::RenderCapability::textured_quad)&&
        upload_packed(upload,2,256,256,materials::atlas,nullptr,false,nullptr,!relief);
}
}
bool Renderer::set_runner_skin(pxa::game::Renderer& target,unsigned id){
 if(id>=runner_count)return false;
 if(!textures){runner_skin=id;return true;}
 constexpr std::span<const uint8_t> skins[]={materials::actor_scout,materials::actor_ranger,materials::actor_diver};
 static_assert(std::size(skins)==runner_count);
 if(!skin_resident[id]){
  pxa::game::Upload upload(target,upload_buffer());
  if(!upload_packed(upload,skin_slots[id],128,128,skins[id],nullptr,false,cast_palette?nullptr:materials::cast_fallback))return false;
  skin_resident[id]=true;
 }
#ifndef RELIC_BAKE_STRIDE
 if(compact_view()&&(!paged||run_assets)&&id!=stride_skin){
  constexpr std::span<const uint8_t> loops[]={stride::scout,stride::ranger,stride::diver};
  static_assert(std::size(loops)==runner_count);
  pxa::game::Upload upload(target,upload_buffer());
  stride_skin=upload_packed(upload,stride_slot,256,128,loops[id],nullptr,false,cast_palette?nullptr:materials::cast_fallback)?id:runner_count;
 }
#endif
 runner_skin=id;actor_textures=true;return true;
}
static void cast_colors(std::span<uint16_t> colors,int biome){
 constexpr unsigned gains[Renderer::cast_rows][3]={{117,132,165},{163,174,200},{211,215,231},{256,256,256},{308,294,270}};
 constexpr unsigned tint[][3]={{256,256,256},{267,261,244},{289,237,213},{210,251,289}};
 for(unsigned row=0;row<Renderer::cast_rows;++row){
  auto gain=[&](unsigned channel){return (gains[row][channel]*tint[biome+1][channel]+128)>>8;};
  const unsigned red=gain(0),green=gain(1),blue=gain(2);
  for(unsigned index=0;index<256;++index){
   const unsigned color=materials::cast_colors[index];
   auto channel=[&](unsigned shift,unsigned mask,unsigned scale){return std::min(mask,(((color>>shift)&mask)*scale+128)>>8);};
   colors[row*256+index]=uint16_t(channel(11,31,red)<<11|channel(5,63,green)<<5|channel(0,31,blue));
  }
 }
}
pxa::Result<bool> Renderer::sync_lighting(pxa::game::Renderer& target,const State& state){
 const int next=state.mode==Mode::Running||state.mode==Mode::Paused||state.mode==Mode::Dead?biome_at(state.distance):-1;
 if(!cast_palette||!target.supports(pxa::game::RenderCapability::region_upload))return false;
 const bool retry=next==requested_theme;
 if(retry&&(!lighting_retry||--lighting_retry))return false;
 lighting_retry=0;
 requested_theme=next;
 if(next==cast_theme)return false;
 auto colors=std::span{staging}.subspan(pxa::game::Upload::header_bytes/2,cast_rows*256);
 cast_colors(colors,next);
 pxa::game::Upload upload(target,upload_buffer());
 auto result=upload.update_palette(cast_start,colors);
 if(!result){
  if(!retry&&result.error()==pxa::Error::would_block)lighting_retry=3;
  return std::unexpected(result.error());
 }
 cast_theme=next;
 return true;
}
bool Renderer::upload(pxa::game::Renderer& target,bool page_assets){
 paged=page_assets&&compact_view();run_assets=!paged;
 cast_theme=requested_theme=-1;lighting_retry=0;
 auto scratch=upload_buffer();
 constexpr unsigned levels=deck_start+3*deck_rows+1;
 constexpr unsigned art_rows=6;
 static_assert(levels+art_rows==cast_start);
 static_assert(sizeof(staging)>=pxa::game::Upload::header_bytes+(cast_start+cast_rows)*512);
 auto colors=std::span{staging}.subspan(pxa::game::Upload::header_bytes/2,(cast_start+cast_rows)*256);
 for(unsigned row=0;row<levels;++row){
  const bool haze=row>=fog_start&&row<deck_start;
  const bool deck=row>=deck_start&&row+1<levels;
  const unsigned bank=haze?row-fog_start:0,biome=deck?(row-deck_start)/deck_rows:bank/24;
  const int level=deck?int(row-deck_start)%deck_rows:0;
  const float daylight=level<deck_lights?float(level)/(deck_lights-1):.44f;
  constexpr float fog_shades[]={.56f,.83f,1.06f};
  const float shade=haze?fog_shades[bank/8%3]:row<8?.36f+row*.105f:1.f;
  const float amount=haze?(bank%8+1)*.113f:level>=deck_lights?(level-deck_lights+1)*.225f:0.f;
  const uint16_t mist=rgb(materials::mist[biome]);
  constexpr float shade_rgb[][3]={{.49f,.64f,.68f},{.64f,.49f,.49f},{.37f,.56f,.75f}};
  constexpr float sun_rgb[][3]={{1.39f,1.26f,.99f},{1.48f,1.18f,.83f},{.82f,1.24f,1.49f}};
  for(unsigned i=0;i<256;++i){
   uint16_t c=i>=208&&i<224?rgb(actor_colors[i-208]):materials::palette[i];
   float relief=1.f;
   if(deck&&i>0&&i<=9*deck_albedos){
    const unsigned normal=(i-1)/deck_albedos,base=(i-1)%deck_albedos;
    c=materials::palette[stone_index(base,biome)];
    const float response=scenery::normal_gain[biome*18+(base>=25?9:0)+normal]/128.f;
    relief=motion::mix(1.f,response,(.24f+.76f*daylight)*(base>=20&&base<25?.48f:1.f));
   }else if(deck&&i>=253){
    constexpr uint32_t jade[]={0x0f806a,0x21ddaa,0x81fff0};
    c=rgb(jade[i-253]);
   }
   auto channel=[&](int shift,int mask){
    const int index=shift==11?0:shift==5?1:2;
    const float gain=deck&&i<253?motion::mix(shade_rgb[biome][index],sun_rgb[biome][index],daylight):shade;
    float v=std::min(float(mask),float((c>>shift)&mask)*gain*relief);
    return int(.5f+v+amount*(((mist>>shift)&mask)-v));
   };
   colors[row*256+i]=uint16_t(channel(11,31)<<11|channel(5,63)<<5|channel(0,31));
  }
 }
 pxa::game::Upload u(target,scratch);text_alpha=target.supports(pxa::game::RenderCapability::sprite_texel_alpha);
 const uint16_t* palettes[]={scenery::interface_art_palette,scenery::day_palette,scenery::dusk_palette,scenery::night_palette,scenery::gallery_palette,hud_skin::palette};
 for(unsigned i=0;i<art_rows;++i)std::copy_n(palettes[i],256,colors.begin()+(levels+i)*256);
 cast_colors(colors.subspan(cast_start*256),-1);
 cast_palette=bool(u.palette(colors,cast_start+cast_rows));
 scenery_palette=cast_palette||bool(u.palette(colors.first(cast_start*256),cast_start));
 mist_palette=scenery_palette||bool(u.palette(colors.first(levels*256),levels));
 if((!mist_palette&&!u.palette(colors.first(8*256),8))||!upload_packed(u,0,256,256,font::atlas)||!upload_packed(u,1,128,156,font::title_atlas))return false;
 if constexpr(font::extra_height>0)if(!upload_packed(u,3,256,font::extra_height,font::atlas_extra))return false;
 textures=upload_world(target,u,mist_palette);
 const unsigned selected=runner_skin;
 uint8_t spare=13;
 stride_skin=runner_count;
 for(unsigned i=0;i<runner_count;++i){skin_slots[i]=i==selected?4:spare++;skin_resident[i]=false;}
 guardian_texture=hud_skin_loaded=hud_icons_loaded=rich_art=sanctum_loaded=gallery_loaded=false;
 actor_textures=false;
 if(textures&&compact_view())set_runner_skin(target,selected);
 for(unsigned index=0;index<3;++index)paving_loaded[index]=half_scenery[index]=false;
 tree_textures=effects_loaded=false;
 prop_textures=half_props=false;
 depth=depth&&target.supports(pxa::game::RenderCapability::painter_depth)&&target.supports(pxa::game::RenderCapability::lit_palette_depth);
 upload_details(target);
 if(depth&&!actor_textures&&!u.texture({4},16,1,std::as_bytes(std::span{actor_texels})))depth=false;
 return true;
}
bool Renderer::sync_page(pxa::game::Renderer& target,bool running){
 if(!paged||running==run_assets)return false;
 auto release=[](uint8_t slot){return pxa::game::BindingUpdate{pxa::AssetKind::texture,slot,0};};
 if(running){
  if((sanctum_loaded||gallery_loaded)&&target.replace_set(std::array{release(10),release(11)}))rich_art=sanctum_loaded=gallery_loaded=false;
 }else if(target.replace_set(std::array{release(5),release(6),release(7),release(8),release(9),release(12),release(15),release(16),release(stride_slot)})){
  prop_textures=half_props=tree_textures=effects_loaded=guardian_texture=false;stride_skin=runner_count;
  hud_skin_loaded=hud_icons_loaded=false;
  for(unsigned index=0;index<3;++index)paving_loaded[index]=half_scenery[index]=false;
 }
 run_assets=running;
 upload_details(target);
 return true;
}
void Renderer::upload_details(pxa::game::Renderer& target){
 pxa::game::Upload upload(target,upload_buffer());
 if(!textures&&paged&&run_assets)textures=upload_world(target,upload,mist_palette);
 if(!textures)return;
 const unsigned selected=runner_skin;
 if(paged){
  for(unsigned index=0;index<runner_count;++index){
   if(index==selected||!skin_resident[index]||skin_slots[index]==4)continue;
   if(target.replace_set(std::array{pxa::game::BindingUpdate{pxa::AssetKind::texture,skin_slots[index],0}}))skin_resident[index]=false;
  }
 }
 set_runner_skin(target,selected);
 auto artwork_atlas=[&](uint8_t slot,int width,int height,std::span<const uint8_t> data,float& scale){
  if(!scenery_palette)return false;
  scale=1;
  if(!compact_view()&&upload_packed(upload,slot,width,height,data))return true;
  scale=.5f;
  return upload_packed(upload,slot,width,height,data,nullptr,true);
 };
 if(!paged||run_assets){
  if(!hud_skin_loaded)hud_skin_loaded=artwork_atlas(15,256,256,hud_skin::atlas,hud_skin_scale);
  if(hud_skin_loaded&&!hud_icons_loaded)hud_icons_loaded=upload_packed(upload,16,144,96,hud_skin::icons);
  constexpr std::span<const uint8_t> themes[]={scenery::day,scenery::dusk,scenery::night};
  for(unsigned index=0;index<3;++index){
   if(!mist_palette||paving_loaded[index])continue;
   paving_loaded[index]=!compact_view()&&upload_packed(upload,5+index,256,256,themes[index]);
   half_scenery[index]=!paving_loaded[index]&&upload_packed(upload,5+index,256,256,themes[index],nullptr,true);
   paving_loaded[index]|=half_scenery[index];
  }
 }
 if(!paged||!run_assets){
  if(!sanctum_loaded){
   rich_art=artwork_atlas(10,256,256,scenery::interface_art,art_scale);
   sanctum_loaded=rich_art||upload_packed(upload,10,192,256,materials::sanctum);
  }
  if(!gallery_loaded)gallery_loaded=artwork_atlas(11,192,160,scenery::gallery,gallery_scale);
  if(paged)return;
 }
 if(!guardian_texture)guardian_texture=upload_packed(upload,12,64,64,materials::eclipse,nullptr,false,cast_palette?nullptr:materials::cast_fallback);
 if(!tree_textures){
  tree_textures=upload_packed(upload,9,256,128,materials::treetops,&effects_loaded,false,nullptr,!mist_palette);
  effects_loaded=effects_loaded&&text_alpha&&target.supports(pxa::game::RenderCapability::sprite_batch);
 }
 if(!prop_textures){
  prop_textures=!paged&&upload_packed(upload,8,256,128,materials::props);
  if(!prop_textures)prop_textures=half_props=upload_packed(upload,8,256,128,materials::props,nullptr,true);
 }
 if(actor_textures&&!compact_view()){
  for(unsigned i=0;i<runner_count;++i)if(i!=selected)set_runner_skin(target,i);
  runner_skin=selected;
 }
}
void Renderer::artwork(pxa::game::Frame& f,uint8_t slot,UiRect b,UiRect src,bool cutout){
 const float scale=slot==15?hud_skin_scale:slot==10&&rich_art?art_scale:slot==11?gallery_scale:slot==8&&half_props?.5f:1.f;
 src={src.x*scale,src.y*scale,src.w*scale,src.h*scale};
 if(slot==15){
  const float right=std::round(b.x+b.w),bottom=std::round(b.y+b.h);
  b.x=std::round(b.x);b.y=std::round(b.y);
  b.w=right-b.x;b.h=bottom-b.y;
  if(b.w<=0||b.h<=0)return;
 }else{
  src.w-=1;src.h-=1;
 }
 std::array<pxa::game::Vertex,4> vertices{};
 for(int i=0;i<4;++i){
  bool right=i==1||i==2,lower=i>=2;auto& v=vertices[i];
  v.x_q4=int16_t((b.x+(right?b.w:0))*16);v.y_q4=int16_t((b.y+(lower?b.h:0))*16);
  v.u_q4=int16_t((src.x+(right?src.w:0))*16);v.v_q4=int16_t((src.y+(lower?src.h:0))*16);
  v.light=slot>=15?122:slot==11?121:slot==10&&rich_art?117:mist_palette?116:7;
 }
 pxa::game::PolygonOptions opts;opts.painter=true;opts.affine_uv=true;opts.transparent_index0=cutout;
 f.textured_quad({slot},vertices,opts);
}
void Renderer::skybox(pxa::game::Frame& frame,float heading){
 constexpr float period=2.f*motion::pi/3.f;
 const float center=.445f+heading/period;
 const float span=std::clamp(2.f*std::atan(width*.5f/focal)/period,.47f,.98f);
 const float left=center-span*.5f,right=center+span*.5f;
 const float pitch=(camera_pitch_sin/camera_pitch_cos-.245f/.969523f)*focal;
 const float crest=-height*.04f-pitch,waterline=screen_y+.025f*focal-pitch;
 const int scale=half_scenery[theme]?2:1;
 for(int slice=int(std::floor(left));slice<right;++slice){
  std::array<pxa::game::Vertex,4> vertices{};
  for(int edge=0;edge<2;++edge){
   const float ray=edge?std::min(right,float(slice+1)):std::max(left,float(slice));
   const float column=width*((ray-left)/span);
   const float bank=-(column-width*.5f)*roll;
   auto& top=vertices[edge];auto& bottom=vertices[3-edge];
   top.x_q4=bottom.x_q4=int16_t(std::lround(column*16));
   top.y_q4=int16_t((crest+bank)*16);
   bottom.y_q4=int16_t((waterline+bank)*16);
   top.u_q4=bottom.u_q4=int16_t((ray-slice)*(256/scale-1)*16);
   bottom.v_q4=(160/scale-1)*16;
   top.light=bottom.light=118+theme;
  }
  pxa::game::PolygonOptions options;options.painter=true;options.affine_uv=true;
  frame.textured_quad({uint8_t(5+theme)},vertices,options);
 }
 const float offset=std::remainder(.55f-center,1.f)*width/span;
 const uint16_t size=uint16_t(std::max(4.f,focal*.38f));
 if(effects_loaded&&theme!=2&&std::abs(offset)<(width+size)*.5f){
  const float elevation=motion::mix(crest,waterline,.31f)-offset*roll;
  draw_effect(frame,Effect::Sun,{int16_t(width*.5f+offset-size*.5f),int16_t(elevation-size*.5f),size,size},rgb(0xffeda6));
 }
}
void Renderer::rect(pxa::game::Frame& f,float x,float y,float w,float h,uint32_t c){
 if(w<=0||h<=0)return;
 if(drawing_ui&&overlay&&display){
  float rx=float(display->width)/width,ry=float(display->height)/height;
  auto box=pxa::ui::surface_to_canvas_region({int(x*rx),int(y*ry),std::max(1,int(w*rx+.5f)),std::max(1,int(h*ry+.5f))},*display);
  overlay->rect(box.x,box.y,box.width,box.height,(c<<8)|255);return;
 }
 f.quad({int16_t(x*16),int16_t(y*16),int16_t((x+w)*16),int16_t(y*16),int16_t((x+w)*16),int16_t((y+h)*16),int16_t(x*16),int16_t((y+h)*16)},{rgb(c)});
}
void Renderer::text(pxa::game::Frame& f,const char* str,float x,float y,float scale,uint32_t c,bool center){
 if(drawing_ui&&overlay&&display){
  float rx=float(display->width)/width,ry=float(display->height)/height;
  // Size is expressed in physical display pixels. Never enlarge a 14 px
  // bitmap through the half-resolution 3D viewport on the 480x854 P4 panel.
  int font_px=std::clamp(int(14*scale*ry+.5f),display->width>=400?20:11,96);
  const char* p=str;float pixels=0;while(*p)pixels+=font::advance[glyph(nextchar(p))]*(font_px/14.f);
  int bw=std::max(1,int(pixels+4));float start=x*rx-(center?pixels*.5f:0);
  auto box=pxa::ui::surface_to_canvas_region({int(start),int(y*ry),bw,font_px+5},*display);
  overlay->text_sized(box,(c<<8)|255,str,uint16_t(font_px),center?1:0);return;
 }
 if(!strcmp(str,"遗迹疾奔")){
  float factor=scale*.5f;if(center)x-=56*factor;pxa::game::Sprite sprites[4];
  for(int i=0;i<4;i++){auto&g=sprites[i];g.x=int16_t(x+i*28*factor);g.y=int16_t(y);g.width=uint16_t(32*factor);g.height=uint16_t(36*factor);g.source_x=i*32;g.source_width=32;g.source_height=36;}
  pxa::game::SpriteOptions o;o.solid_color=true;o.texel_alpha=text_alpha;o.color={rgb(c)};f.sprites({1},sprites,o);return;
 }
 const char* p=str;float len=0;while(*p)len+=font::advance[glyph(nextchar(p))]*scale;if(center)x-=len/2;
 pxa::game::Sprite sprites[2][100];int counts[2]={};int n=0;p=str;
 while(*p&&n<100){int i=glyph(nextchar(p));auto &g=sprites[i/256][counts[i/256]++];n++;g.x=int16_t(x);g.y=int16_t(y);g.width=uint16_t(std::max(1,int(16*scale)));g.height=g.width;g.source_x=(i%16)*16;g.source_y=((i/16)%16)*16;g.source_width=g.source_height=16;x+=font::advance[i]*scale;}
 pxa::game::SpriteOptions o;o.solid_color=true;o.texel_alpha=text_alpha;o.color={rgb(c)};for(int page=0;page<2;page++)if(counts[page])f.sprites({uint8_t(page?3:0)},{sprites[page],size_t(counts[page])},o);
}
void Renderer::hud_text(pxa::game::Frame& frame,const char* value,UiRect box,float size,uint32_t color,int align){
 auto& label=hud_labels[hud_label_index++%std::size(hud_labels)];
 if(std::strcmp(label.text,value)||label.box.x!=box.x||label.box.y!=box.y||
    label.box.w!=box.w||label.box.h!=box.h||label.size!=size||label.alignment!=align){
  std::snprintf(label.text,sizeof(label.text),"%s",value);
  label.box=box;label.size=size;label.alignment=align;
  label.counts[0]=label.counts[1]=0;
  int ids[32],count=0;
  const char* p=label.text;
  bool ascii=true;
  while(*p&&count<32){int id=glyph(nextchar(p));ascii=ascii&&id<95;ids[count++]=id;}
  const bool round=display&&display->shape==2;
  label.small_ascii=round&&ascii&&size<12.f;
  const auto* bounds=label.small_ascii?font::small_bounds:font::bounds;
  const auto* advance=label.small_ascii?font::small_advance:font::advance;
  int ink_left=1024,ink_top=16,ink_right=0,ink_bottom=0,pen=0;
  for(int j=0;j<count;++j){
   auto id=ids[j];const auto& ink=bounds[id];
   if(ink[2]>ink[0]){
    ink_left=std::min(ink_left,pen+ink[0]);ink_right=std::max(ink_right,pen+ink[2]);
    ink_top=std::min(ink_top,int(ink[1]));ink_bottom=std::max(ink_bottom,int(ink[3]));
   }
   pen+=advance[id];
  }
  const int left=int(std::ceil(box.x)),top=int(std::ceil(box.y));
  const int right=int(std::floor(box.x+box.w)),bottom=int(std::floor(box.y+box.h));
  if(ink_right<=ink_left||ink_bottom<=ink_top||right<=left||bottom<=top)return;
  const float fit=std::min(float(right-left)/(ink_right-ink_left),float(bottom-top)/(ink_bottom-ink_top));
  float scale=size/(label.small_ascii?10.f:14.f);
  const float snapped=std::max(1.f,std::round(scale));
  if(round&&snapped<=fit&&std::abs(snapped-scale)<.32f)scale=snapped;
  scale=std::min(scale,fit);
  const float x=left+(right-left-(ink_right-ink_left)*scale)*align*.5f-ink_left*scale;
  const float y=top+(bottom-top-(ink_bottom-ink_top)*scale)*.5f-ink_top*scale;
  pen=0;
  for(int j=0;j<count;++j){
   int id=ids[j],page=id/256;const auto& ink=bounds[id];
   if(ink[2]>ink[0]){
    auto& g=label.glyphs[page][label.counts[page]++];
    g.x=std::clamp(int(std::lround(x+(pen+ink[0])*scale)),left,right-1);
    g.y=std::clamp(int(std::lround(y+ink[1]*scale)),top,bottom-1);
    g.width=std::clamp(int(std::lround(x+(pen+ink[2])*scale))-g.x,1,right-g.x);
    g.height=std::clamp(int(std::lround(y+ink[3]*scale))-g.y,1,bottom-g.y);
    g.source_x=(label.small_ascii?(id%10)*12:(id%16)*16)+ink[0];
    g.source_y=(label.small_ascii?36+(id/10)*12:((id/16)%16)*16)+ink[1];
    g.source_width=ink[2]-ink[0];g.source_height=ink[3]-ink[1];
   }
   pen+=advance[id];
  }
 }
 pxa::game::SpriteOptions opts;opts.solid_color=true;opts.texel_alpha=text_alpha;opts.color={rgb(color)};
 for(int page=0;page<2;++page)if(label.counts[page])
  frame.sprites({uint8_t(label.small_ascii?1:page?3:0)},{label.glyphs[page],label.counts[page]},opts);
}
void Renderer::text_box(pxa::game::Frame& f,const char* value,UiRect box,float pixels,uint32_t color,int align,bool shadow){
 if(box.w<=0||box.h<=0||!value||!*value)return;
 const float unit=ui_scale();
 const float font_scale=display?std::clamp(display->font_scale_q16/65536.f,.75f,2.f):1.f;
 const bool numerals=*value>='0'&&*value<='9';
 const bool native_round=!drawing_ui&&display&&display->shape==2;
 if(((running_ui&&!native_round&&(!numerals||pixels>=18))||pixels>=28)&&
    inscription(f,value,box,pixels*unit*font_scale,align))return;
 if(!drawing_ui){
  hud_text(f,value,box,pixels*unit*font_scale,color,align);return;
 }
 if(drawing_ui&&overlay&&display){
  const float rx=float(display->width)/width,ry=float(display->height)/height;
  const float advance=label_advance(value)/14.f;
  int size=8;
  // A small type scale bounds the Host font cache, including fitted numbers.
  for(float role:{28.f,24.f,20.f,18.f,16.f,14.f,12.f,10.f,8.f})if(role<=pixels+.01f){
   size=std::clamp(int(std::lround(role*unit*ry*font_scale)),8,128);
   if(advance*size<=box.w*rx-2&&size<=box.h*ry*.95f)break;
  }
  size=std::min({size,int((box.w*rx-2)/std::max(advance,1.f)),int(box.h*ry*.95f)});
  if(size<8)return;
  const auto clip=pxa::ui::surface_to_canvas_region({int(std::floor(box.x*rx)),int(std::floor(box.y*ry)),int(std::ceil(box.w*rx)),int(std::ceil(box.h*ry))},*display);
  // Noto's em is smaller than its line box. Center visible glyphs, keeping the
  // complete ascent/descent in a generously sized native text command.
  auto line=pxa::ui::surface_to_canvas_region({int(std::lround(box.x*rx)),int(std::lround(box.cy()*ry-size*.80f)),std::max(1,int(std::lround(box.w*rx))),int(std::ceil(size*1.55f))},*display);
  overlay->clip(clip);
  if(shadow){auto shade=line;const int offset=std::max(1,int(std::lround(unit*ry*.6f*65536/display->density_q16)));shade.y+=color==INK?-offset:offset;overlay->text_sized(shade,color==INK?0xffe4a0d0:0x041914ee,value,uint16_t(size),uint8_t(align));}
  overlay->text_sized(line,(color<<8)|255,value,uint16_t(size),uint8_t(align)).pop_clip();return;
 }

}
bool Renderer::inscription(pxa::game::Frame& f,const char* value,UiRect box,float size,int align){
 const bool canvas=drawing_ui&&overlay&&display;
 const bool hd=canvas&&hd_running&&hd_hud;
 if(canvas?(!hd&&!hud_lettering):!(hud_skin_loaded&&text_alpha))return false;
 using namespace hud_type;
 int glyphs[32],positions[32],count=0,advance=0;
 for(const char* p=value;*p;){
  if(count==int(std::size(glyphs)))return false;
  const auto code=nextchar(p);
  if(code==' '){advance+=cell_width/3;continue;}
  auto end=std::end(characters)-1;
  auto glyph=std::find(std::begin(characters),end,code);
  if(glyph==end||(hd&&glyph-characters>=11))return false;
  glyphs[count]=int(glyph-characters);
  positions[count++]=advance;
  advance+=code=='/'?15:code<128?20:cell_width;
 }
 if(!count)return false;
 const auto snapped=[](UiRect b){
  const int x=int(std::ceil(b.x)),y=int(std::ceil(b.y));
  return pxa::ui::CanvasRegion{x,y,int(std::floor(b.x+b.w))-x,int(std::floor(b.y+b.h))-y};
 };
 auto rect=snapped(box);
 if(canvas){
  const float rx=float(display->width)/width,ry=float(display->height)/height;
  const auto physical=snapped({box.x*rx,box.y*ry,box.w*rx,box.h*ry});
  rect=pxa::ui::surface_to_canvas_region({physical.x,physical.y,physical.width,physical.height},*display);
  size*=ry*65536.f/display->density_q16;
 }
 if(rect.width<=0||rect.height<=0)return false;
 const float span=positions[count-1]+cell_width;
 const float scale=std::min({rect.width/span,rect.height/float(cell_height),size/cell_height});
 const int w=int(std::lround(cell_width*scale)),h=int(std::lround(cell_height*scale));
 if(w<4||h<6)return false;
 const float start=rect.x+(rect.width-span*scale)*align*.5f;
 const int y=rect.y+(rect.height-h)/2;
 pxa::game::Sprite sprites[32];
 for(int i=0;i<count;++i){
  const int x=int(std::lround(start+positions[i]*scale)),glyph=glyphs[i];
  if(hd)hud_image({x,y,w,h},{float(glyph%6*32),float(146+glyph/6*48),32,48});
  else if(canvas)overlay->image_region({x,y,w,h},*hud_lettering,
   {glyph%columns*cell_width,glyph/columns*cell_height,cell_width,cell_height},pxa::ui::ImageFit::stretch);
  else sprites[i]={int16_t(x),int16_t(y),uint16_t(w),uint16_t(h),uint16_t(glyph%columns*cell_width*hud_skin_scale),
                   uint16_t(glyph/columns*cell_height*hud_skin_scale),uint16_t(cell_width*hud_skin_scale),
                   uint16_t(cell_height*hud_skin_scale)};
 }
 if(!canvas){
  pxa::game::SpriteOptions options;
  options.solid_color=true;options.texel_alpha=true;options.color={rgb(glyphs[0]<11?GOLD:IVORY)};
  f.sprites({15},{sprites,size_t(count)},options);
 }
 return true;
}
void Renderer::heading(pxa::game::Frame& f,const char* value,UiRect box){
 int row=!strcmp(value,"暂停旅程")?0:!strcmp(value,"操作指南")?1:!strcmp(value,"旅程结束")?2:!strcmp(value,"新纪录")?3:-1;
 if(drawing_ui&&overlay&&display&&row>=0&&heading_skins[row]){
  const float rx=float(display->width)/width,ry=float(display->height)/height;
  const float h=28*ui_scale();
  auto image=pxa::ui::surface_to_canvas_region({int(std::lround(box.x*rx)),int(std::lround((box.cy()-h*.5f)*ry)),int(std::lround(box.w*rx)),int(std::lround(h*ry))},*display);
  overlay->image(image,*heading_skins[row],pxa::ui::ImageFit::contain);return;
 }
 text_box(f,value,box,24,GOLD,1,true);
}
void Renderer::effect(Effect kind,V3 center,float span,float height_world,uint32_t color,uint8_t layer){
 if(!effects_loaded||count>=int(std::size(faces)))return;
 const float dx=center.x-camera_x,dz=center.z-camera_z,dy=center.y-camera_height-bob;
 const float forward=dx*view_sin+dz*view_cos;
 const float distance=forward*camera_pitch_cos-dy*camera_pitch_sin;
 if(distance<=1.f)return;
 const float scale=focal/distance,across=(dx*view_cos-dz*view_sin)*scale;
 const float up=-(dy*camera_pitch_cos+forward*camera_pitch_sin)*scale;
 const int wide=int(span*scale+.5f),high=int(height_world*scale+.5f);
 const int left=int(width*.5f+across+up*roll-wide*.5f),top=int(screen_y+up-across*roll-high*.5f);
 if(wide<2||high<2||left>=width||top>=height||left+wide<=0||top+high<=0)return;
 auto& out=faces[count++];
 out.xy={int16_t(left),int16_t(top),int16_t(wide),int16_t(high)};
 out.depth=distance-.08f;out.color=rgb(color);out.material=effect_material;out.palette=uint8_t(kind);out.layer=layer;
}
void Renderer::face(V3 a,V3 b,V3 c,V3 d,uint32_t color,float light,int material,const float (*mapped_uv)[2]){
 if(count>=int(std::size(faces))){skipped++;return;}
 V3 src[4]={a,b,c,d},clipped[8];
 float uv0[4][2]={{0,1},{1,1},{1,0},{0,0}},clipped_uv[8][2];
 if(mapped_uv)std::memcpy(uv0,mapped_uv,sizeof(uv0));
 int inside=0;
 for(auto& vertex:src){
  float dx=vertex.x-camera_x,dz=vertex.z-camera_z,dy=vertex.y-camera_height-bob;
  float cx=dx*view_cos-dz*view_sin,cz=dx*view_sin+dz*view_cos;
  vertex={cx,dy*camera_pitch_cos+cz*camera_pitch_sin,cz*camera_pitch_cos-dy*camera_pitch_sin};
  inside+=vertex.z>1.f;
 }
 if(!inside)return;
 int m=4;const V3* dst=src;const float (*uv1)[2]=uv0;
 if(inside!=4){
  m=0;dst=clipped;uv1=clipped_uv;
  for(int i=0;i<4;++i){
   int j=(i+1)%4;auto p=src[i],q=src[j];bool pin=p.z>1.f,qin=q.z>1.f;
   if(pin){clipped[m]=p;clipped_uv[m][0]=uv0[i][0];clipped_uv[m++][1]=uv0[i][1];}
   if(pin!=qin){
    float t=(1.f-p.z)/(q.z-p.z);clipped[m]=add(p,mul(sub(q,p),t));
    clipped_uv[m][0]=uv0[i][0]+t*(uv0[j][0]-uv0[i][0]);
    clipped_uv[m++][1]=uv0[i][1]+t*(uv0[j][1]-uv0[i][1]);
   }
  }
 }
 float xy[8][2];uint16_t camera_depth[8]{};float minx=1e6f,maxx=-1e6f,miny=1e6f,maxy=-1e6f;
 for(int i=0;i<m;i++){
  if(depth&&(mesh_layer==1||mesh_layer==2))camera_depth[i]=pxa::game::painter_depth_from_z(dst[i].z);
  float inv=focal/dst[i].z,xx=dst[i].x*inv,sy=-dst[i].y*inv;
  float sx=width*.5f+xx+sy*roll,sy2=screen_y+sy-xx*roll;
  xy[i][0]=std::clamp(sx,-1500.f,1500.f);xy[i][1]=std::clamp(sy2,-1500.f,1500.f);
  minx=std::min(minx,sx);maxx=std::max(maxx,sx);miny=std::min(miny,sy2);maxy=std::max(maxy,sy2);
 }
 if(maxx<0||minx>width||maxy<0||miny>height)return;
 bool actor=material>=actor_material;
 bool ornament=material>=30&&material<river_material;
 const bool river=material==river_material;
 const bool waymark=material==sign_material||material==inlay_material;
 const bool relief=mist_palette&&(material==18||std::ranges::find(stone_tiles,material)!=std::end(stone_tiles));
 bool road=material>=24&&material<30;
 bool tree_card=material>=16&&material<24;
 bool textured=textures&&material>=0&&(material==guardian_material?guardian_texture:actor?actor_textures:river?scenery_palette&&paving_loaded[theme]:ornament?prop_textures:road?paving_loaded[(material-24)/2]:tree_card?tree_textures:waymark||material<12||prop_textures);
 // Camera-space distance also works along the side road during a turn.
 const float distance=(src[0].z+src[1].z+src[2].z+src[3].z)*.25f;
 const float t=std::clamp((distance-12.f)/47.f,0.f,1.f);
 const float haze=.90f*t*t*(3.f-2.f*t);
 uint16_t col=textured?0:rgb(lit(color,light,haze));
 const bool emissive=(material>=12&&material<=14)||material==33||waymark;
 const int illumination=material==inlay_material?6:emissive?7:std::clamp(int(light*6)-(theme==2?1:0),0,7);
 const int band=int(haze*9.f+.5f);
 const int palette_row=actor?cast_light(illumination):river?118+theme:
                       relief?deck_start+theme*deck_rows+(band?deck_lights+(band-1)/2:std::clamp(int((light-.46f)*8),0,7)):
                       road?deck_start+(material-24)/2*deck_rows+(band?deck_lights+(band-1)/2:3):
                       mist_palette&&band?fog_start+(theme*3+illumination/3)*8+band-1:illumination;
 // Select the prefiltered tile from the projected footprint; clipping has
 // already interpolated its normalized UVs, even at the near plane.
 float footprint=std::min(maxx-minx,maxy-miny);
 if(material==7&&mapped_uv)footprint=maxy-miny;
 int tile_size=footprint<18?16:footprint<44?32:64;
 int tx=0,ty=0;
 int tile_height=tile_size;
 if(material>=0){
  if(material==guardian_material){tile_size=tile_height=64;}
  else if(actor){int tile=material-actor_material;tx=tile%4*32;ty=tile/4*32+1;tile_size=32;tile_height=31;}
  else if(waymark){tx=192+(material-sign_material)*32;ty=240;tile_size=32;tile_height=16;}
  else if(river){
   const int divisor=half_scenery[theme]?2:1;
   tx=192/divisor;ty=224/divisor;tile_size=64/divisor;tile_height=32/divisor;
  }
  else if(ornament){
   tile_size=tile_height=32;
   if(material>=foliage_material){tx=material==foliage_material?192:224;ty=material==foliage_material+2?96:64;}
   else{tx=(material-30)*32;ty=96;}
  }
  else if(road){
   const float span=std::max(.01f,std::abs(uv0[1][0]-uv0[0][0]));
   const float footprint=std::max((maxx-minx)/span,2.f*(maxy-miny));
   tile_size=footprint<46.f?32:footprint<94.f?64:128;
   tx=((material-24)%2)*tile_size;if(tile_size==32)tx+=128;ty=tile_size==128?160:224;
   tile_height=tile_size/2;
   if(half_scenery[(material-24)/2]){tx/=2;ty/=2;tile_size/=2;tile_height/=2;}
  }else if(material>=20){tx=128+(material-20)*32;ty=64;tile_size=tile_height=32;}
  else if(tree_card){tx=(material-16)*64;ty=0;tile_size=64;tile_height=material<18?96:64;}
  else if(material>=12){tx=(tile_size==16?128:0)+(material-12)*tile_size;ty=tile_size==64?0:64;}
  else if(tile_size==64){tx=material%4*64;ty=material/4*64;}
  else {tx=(tile_size==16?128:0)+material%8*tile_size;ty=(tile_size==16?224:192)+material/8*tile_size;}
  if(half_props&&(ornament||(material>=12&&material<16))){tx/=2;ty/=2;tile_size/=2;tile_height/=2;}
 }
 auto emit=[&](int i,int j,int k,int l){
  if(count>=int(std::size(faces))){++skipped;return;}
  Face& out=faces[count];int ids[]={i,j,k,l};
  for(int t=0;t<4;++t){
   int n=ids[t];
   out.xy[2*t]=int16_t(xy[n][0]*16);out.xy[2*t+1]=int16_t(xy[n][1]*16);
   if(mesh_layer==1||mesh_layer==2)out.depths[t]=camera_depth[n];
   if(textured){
    out.uv[2*t]=int16_t((tx+uv1[n][0]*(tile_size-1))*16);
    out.uv[2*t+1]=int16_t((ty+uv1[n][1]*(tile_height-1))*16);
   }
  }
  const auto& p=out.xy;
  int64_t area=int64_t(p[4]-p[0])*(p[7]-p[3])-int64_t(p[5]-p[1])*(p[6]-p[2]);
  if(std::abs(area)<5)return;
  out.depth=river?distance+200.f:material==inlay_material?distance-2.f:distance;
  out.color=col;out.layer=mesh_layer;out.material=textured?material:-1;
  out.light=uint8_t(palette_row);if(actor||road)out.shades.fill(out.light);++count;
 };
 if(m==4)emit(0,1,2,3);else for(int i=1;i+1<m;i++)emit(0,i,i+1,i+1);
}
void Renderer::box(float x,float y,float z,float w,float h,float dep,uint32_t c,int material){
 float l=x-w/2,r=x+w/2,b=y,t=y+h,n=z-dep/2,f=z+dep/2;
 if(camera_height+bob>t)face({l,t,n},{r,t,n},{r,t,f},{l,t,f},c,1.12f,material);
 if(camera_z<n)face({l,b,n},{r,b,n},{r,t,n},{l,t,n},c,.85f,material);
 else if(camera_z>f)face({r,b,f},{l,b,f},{l,t,f},{r,t,f},c,.82f,material);
 if(camera_x<l)face({l,b,f},{l,b,n},{l,t,n},{l,t,f},c,.68f,material);
 else if(camera_x>r)face({r,b,n},{r,b,f},{r,t,f},{r,t,n},c,.95f,material);
}
bool Renderer::visible_box(V3 center,V3 half) const{
 if(!object_culling)return true;
 for(const auto& p:view_planes){
  float distance=motion::dot(p.normal,center)+p.offset;
  float radius=motion::dot(p.absolute,add(half,{.05f,.05f,.05f}));
  if(distance+radius<-.02f)return false;
 }
 return true;
}
void Renderer::limb(V3 a,V3 b,float radius,uint32_t color,int sides,bool closed,int material){
 V3 dir=norm(sub(b,a)),u=norm(cross(dir,{0,0,1})),v=cross(dir,u);V3 front[10],back[10];
 for(int i=0;i<sides;i++){V3 off=mul(add(mul(u,ring[sides][i][0]),mul(v,ring[sides][i][1])),radius);front[i]=add(a,off);back[i]=add(b,off);}
 for(int i=0;i<sides;i++){int j=(i+1)%sides;V3 normal=mul(sub(front[i],a),1/radius);V3 center=mul(add(front[i],back[i]),.5f);V3 eye={camera_x,camera_height+bob,camera_z};if(normal.x*(eye.x-center.x)+normal.y*(eye.y-center.y)+normal.z*(eye.z-center.z)<-.1f)continue;
  face(front[i],front[j],back[j],back[i],color,.82f+.22f*normal.y-.14f*normal.x-.13f*normal.z,material);}
 if(closed){
  for(int end=0;end<2;end++){V3 n=mul(dir,end?1.f:-1.f),center=end?b:a,eye=sub({camera_x,camera_height+bob,camera_z},center);
   if(n.x*eye.x+n.y*eye.y+n.z*eye.z<0)continue;
   auto* points=end?back:front;
   for(int i=1;i+1<sides;i+=2){int k=std::min(i+2,sides-1);face(points[0],points[i],points[i+1],points[k],color,end?1.f:.85f);}
  }
 }else if(dir.y>0)for(int i=1;i+1<sides;i+=2){int k=std::min(i+2,sides-1);face(back[0],back[i],back[i+1],back[k],color,1.13f);}
}
void Renderer::monster(const State& s){
 const bool caught=s.mode==Mode::Dead&&s.failure==Failure::Caught;
 float lane=s.hunt_x,back=0,altitude=0,yaw=s.road_yaw;
 float spring=0,phase=std::fmod(s.elapsed*1.8f,1.f)*8;
 bool pounce=false;
 if(caught){
  float t=motion::smooth(0,.68f,s.death_t);
  back=-1.06f+t*.35f;lane+=t*.31f;altitude=.55f*(1-t);
  yaw-=t*.40f;spring=2+3*t;pounce=true;
 }else if(s.hunt==Hunt::Approach){
  float t=motion::smooth(0,hunt_warning,s.hunt_time);
  back=-3.3f+1.45f*t;lane+=1.30f*(1-t);yaw-=.33f*(1-t);
 }else if(s.hunt==Hunt::Leap){
  float t=std::clamp(s.hunt_time/hunt_contact,0.f,1.f);
  back=-1.85f+.79f*t;altitude=.55f*t;spring=2*t;pounce=true;
 }else if(s.hunt==Hunt::Retreat){
  float t=motion::smooth(0,hunt_retreat,s.hunt_time);
  back=-1.06f-2.7f*t;altitude=.55f*(1-t);spring=2+3*t;pounce=true;
 }else{
  float t=std::clamp(s.elapsed/2.25f,0.f,1.f);
  lane=s.lane_x-1.12f;back=-1.65f-2.9f*t;
 }
 const float cs=std::cos(yaw),sn=std::sin(yaw);
 const float dx=std::cos(s.road_yaw),dz=std::sin(s.road_yaw);
 const float x=dx*lane+dz*back,z=-dz*lane+dx*back;
 if(!visible_box({x,altitude+.9f,z},{1.9f,1.1f,2.f})){++culled_objects;return;}
 const float key=pounce?spring:phase;unsigned i=unsigned(key);
 const guardian::Point* a=pounce?guardian::Pounce[i]:guardian::Gallop[i];
 const guardian::Point* b=pounce?guardian::Pounce[std::min(5u,i+1)]:guardian::Gallop[(i+1)%8];
 const float t=key-i;
 if(on_bridge(s,x,travel+z))effect(Effect::Shadow,{x,.03f,z},1.65f,1.04f-altitude*.4f,0x0a1722);
 Projected points[std::size(guardian::Gallop[0])];
 for(unsigned k=0;k<std::size(points);++k){
  const float px=motion::mix(a[k].x,b[k].x,t)/1024,py=motion::mix(a[k].y,b[k].y,t)/1024,pz=motion::mix(a[k].z,b[k].z,t)/1024;
  points[k].world={x+px*cs+pz*sn,altitude+py,z+pz*cs-px*sn};
  project(*this,points[k]);
 }
 for(const auto& f:guardian::faces){
  const auto& first=points[f.ids[0]];const auto& second=points[f.ids[1]];
  const auto& third=points[f.ids[2]];const auto& fourth=points[f.ids[3]];
  if(first.outside&second.outside&third.outside&fourth.outside)continue;
  const V3 v=first.world,w=second.world,u=third.world,last=fourth.world;
  const V3 n=cross(sub(w,v),sub(u,v)),eye={camera_x-v.x,camera_height+bob-v.y,camera_z-v.z};
  if(!f.two_sided&&motion::dot(n,eye)<=0)continue;
  const bool clipped=(first.outside|second.outside|third.outside|fourth.outside)&16;
  if(!clipped){
   if(!covers_sample(first.y,second.y,third.y,fourth.y)||!covers_sample(first.x,second.x,third.x,fourth.x))continue;
   const int64_t area=int64_t(third.x-first.x)*(fourth.y-second.y)-int64_t(third.y-first.y)*(fourth.x-second.x);
   if(std::abs(area)<5)continue;
  }
  const float key_light=motion::dot(norm(n),{-.45f,.86f,-.23f});
  const float lighting=f.material==guardian::mask?1.17f:f.material==guardian::mantle?.96f+.24f*std::abs(key_light):.92f+.40f*key_light;
  const bool textured=guardian_texture&&guardian::textured[f.material];
  if(clipped){
   float uv[4][2];
   for(unsigned j=0;j<4;++j){uv[j][0]=f.uv[2*j]/63.f;uv[j][1]=f.uv[2*j+1]/63.f;}
   face(v,w,u,last,guardian::colors[f.material],lighting,textured?guardian_material:-1,uv);
   continue;
  }
  if(count>=int(std::size(faces))){++skipped;continue;}
  auto& out=faces[count++];out.layer=mesh_layer;
  out.xy={first.x,first.y,second.x,second.y,third.x,third.y,fourth.x,fourth.y};
  out.depths={first.depth,second.depth,third.depth,fourth.depth};
  if(!depth)out.depth=(first.distance+second.distance+third.distance+fourth.distance)*.25f;
  if(textured){
   out.material=guardian_material;out.light=cast_light(std::min(7,int(lighting*6)));out.shades.fill(out.light);
   for(unsigned index=0;index<8;++index)out.uv[index]=f.uv[index]*16;
  }else{out.material=-1;out.color=rgb(lit(guardian::colors[f.material],lighting,0));}
 }
 if(caught&&s.death_t<.48f){
  float t=s.death_t/.48f;
  for(int j=0;j<5;++j){
   V3 at={runner_x+ring[8][j][0]*(.25f+.60f*t),.15f+.31f*std::sin(t*PI),runner_z+ring[8][j][1]*(.32f+.56f*t)};
   float r=.08f*(1-t);
   face(add(at,{-r,0,0}),add(at,{0,r,0}),add(at,{r,0,0}),add(at,{0,-r,0}),0xd9b57b);
  }
 }
}
void Renderer::plaque(pxa::game::Frame& f,UiRect b){
 if(!rich_art){artwork(f,8,b,{128,96,96,32});return;}
 // One rotated atlas strip. Slice off the ends so the jade rivets stay round.
 const float cap=std::min(b.w*.24f,b.h*.35f);
 const float edges[]={b.x,b.x+cap,b.x+b.w-cap,b.x+b.w};
 constexpr float along[]={157,145,12,0};
 for(int part=0;part<3;++part){
  std::array<pxa::game::Vertex,4> v{};
  for(int j=0;j<4;++j){
   bool right=j==1||j==2,bottom=j>=2;
   v[j].x_q4=int16_t(edges[part+right]*16);v[j].y_q4=int16_t((b.y+bottom*b.h)*16);
   v[j].u_q4=int16_t((192+(bottom?39:0))*art_scale*16);v[j].v_q4=int16_t(along[part+right]*art_scale*16);v[j].light=117;
  }
  pxa::game::PolygonOptions opt;opt.painter=true;opt.affine_uv=true;
  f.textured_quad({10},v,opt);
 }
}
void Renderer::configure_layout(){
 if(!display||!display->width||!display->height)return;
 const float rx=float(display->width)/width,ry=float(display->height)/height;
 safe_x=std::max(float(display->safe.left),float(std::max(display->corners[0],display->corners[1]))*.45f)/rx;
 safe_y=ui_hud_top(display->width,safe_x*rx,display->safe.top)/ry;
 hud_margin=0;
 const auto boxes=layout();
 const auto band=pxa::ui::safe_span(*display,int(std::floor(boxes.hud_top*ry)),int(std::ceil(boxes.hud_bottom()*ry)),pxa::ui::GestureAvoidance::all);
 if(band.width>0)hud_margin=std::max(band.x,int(display->width)-band.x-band.width)/rx;
}
pxa::ui::CanvasRegion Renderer::canvas_box(UiRect box)const{
 const float rx=float(display->width)/width,ry=float(display->height)/height;
 return pxa::ui::surface_to_canvas_region({int(std::lround(box.x*rx)),int(std::lround(box.y*ry)),
            int(std::lround(box.w*rx)),int(std::lround(box.h*ry))},*display);
}
static pxa::ui::CanvasRegion source_box(UiRect src){return {int(src.x),int(src.y),int(src.w),int(src.h)};}
void Renderer::hud_image(pxa::ui::CanvasRegion box,UiRect src){
 if(box.width<=0||box.height<=0)return;
 overlay->image_region(box,*hd_hud,source_box(src),pxa::ui::ImageFit::stretch);
}
static UiRect hud_region(Renderer::HudPlate skin,bool hd){
 const auto& region=(hd?hud_skin::hd:hud_skin::compact)[int(skin)];
 return {float(region[0]),float(region[1]),float(region[2]),float(region[3])};
}
void Renderer::hud_plate(pxa::game::Frame& f,UiRect b,HudPlate skin){
 if(drawing_ui&&hd_running&&hd_hud){
  hud_image(canvas_box(b),hud_region(skin,true));
 }else if(!drawing_ui&&hud_skin_loaded){
  artwork(f,15,b,hud_region(skin,false),true);
 }else{
  panel(f,b.x,b.y,b.w,b.h,INK,0xa99161);
 }
}
void Renderer::hud_meter(pxa::game::Frame& f,UiRect b,float progress){
 if(drawing_ui&&hd_running&&hd_hud){
  const auto box=canvas_box(b);
  if(box.width>0&&box.height>0)overlay->meter(box,*hd_hud,source_box(hud_region(HudPlate::Empty,true)),
    source_box(hud_region(HudPlate::Filled,true)),uint32_t(std::lround(std::clamp(progress,0.f,1.f)*65536)));
  return;
 }
 if(drawing_ui||!hud_skin_loaded)return;
 artwork(f,15,b,hud_region(HudPlate::Empty,false),true);
 const float amount=std::clamp(progress,0.f,1.f);
 if(amount*b.w<1)return;
 // Reveal the filled rail from left to right, retaining the artwork's scale.
 b.w*=amount;
 auto source=hud_region(HudPlate::Filled,false);
 source.w=std::max(1.f/hud_skin_scale,source.w*amount);
 artwork(f,15,b,source,true);
}
void Renderer::icon(pxa::game::Frame& f,UiIcon value,UiRect b){
 b=b.square();
 int i=int(value);
 if(drawing_ui&&hd_running&&hd_hud){
  constexpr UiIcon icons[]={UiIcon::Trophy,UiIcon::Coin,UiIcon::Pause,UiIcon::Left,UiIcon::Right,
    UiIcon::Trail,UiIcon::Temple,UiIcon::Bend,UiIcon::Panther,UiIcon::Shield,UiIcon::Magnet,UiIcon::Rush,
    UiIcon::Jump,UiIcon::Slide,UiIcon::Check};
  const auto* item=std::find(std::begin(icons),std::end(icons),value);
  if(item!=std::end(icons)){
   const int index=int(item-icons);
   hud_image(canvas_box(b),{float(192+index%4*32),float(146+index/4*32),32,32});
   return;
  }
 }
 if(drawing_ui&&controls&&overlay&&display){
  const float rx=float(display->width)/width,ry=float(display->height)/height;
  auto dest=pxa::ui::surface_to_canvas_region({int(std::lround(b.x*rx)),int(std::lround(b.y*ry)),std::max(1,int(std::lround(b.w*rx))),std::max(1,int(std::lround(b.h*ry)))},*display);
  const int cell_w=controls->descriptor().width/6,cell_h=controls->descriptor().height/4;
  if(dest.width>0&&dest.height>0)overlay->image_region(dest,*controls,{i%6*cell_w,i/6*cell_h,cell_w,cell_h});
 }else if(drawing_ui&&overlay&&display&&(value==UiIcon::Left||value==UiIcon::Right||value==UiIcon::Back)){
  const float rx=float(display->width)/width,ry=float(display->height)/height;
  auto box=pxa::ui::surface_to_canvas_region({int(b.x*rx),int(b.y*ry),int(b.w*rx),int(b.h*ry)},*display);
  const int left=box.x+box.width/4,right=box.x+box.width*3/4,middle=box.y+box.height/2;
  const int tip=value==UiIcon::Right?right:left,tail=value==UiIcon::Right?left:right;
  const int stroke=std::max(1,box.height/7);
  overlay->line(tail,box.y+box.height/6,tip,middle,0xf8cd80ff,stroke)
          .line(tip,middle,tail,box.y+box.height*5/6,0xf8cd80ff,stroke);
  if(value==UiIcon::Back)overlay->line(tip,middle,box.x+box.width-1,middle,0xf8cd80ff,stroke);
 }else if(!drawing_ui&&hud_icons_loaded){
  artwork(f,16,b,{float((i%6)*24),float((i/6)*24),24,24},true);
 }else if(!drawing_ui&&rich_art){
  artwork(f,10,b,{float(192+(i%4)*16),float(160+(i/4)*16),16,16},true);
 }else{
  constexpr const char* fallback[]={"分","币","II","<",">","<","米","地","转","!","盾","磁","+",
                                   "图","人","?","画","音","关","返","重","上","下","+"};
  static_assert(std::size(fallback)==int(UiIcon::Check)+1);
  text_box(f,fallback[i],b,12,GOLD);
 }
}
void Renderer::panel(pxa::game::Frame& f,float x,float y,float w,float h,uint32_t fill,uint32_t border){
 float u=ui_scale();
 const bool primary=fill==0xdab66e||fill==0xe7bf70;
 const auto* skin=primary?button_skin:panel_skin;
 if(drawing_ui&&overlay&&display&&((primary&&std::all_of(button_slices.begin(),button_slices.end(),[](auto p){return p!=nullptr;}))||(!primary&&std::all_of(panel_slices.begin(),panel_slices.end(),[](auto p){return p!=nullptr;})))){
  const float rx=float(display->width)/width,ry=float(display->height)/height;
  auto box=pxa::ui::surface_to_canvas_region({int(x*rx),int(y*ry),std::max(1,int(w*rx)),std::max(1,int(h*ry))},*display);
  const int edge=std::max(2,pxa::ui::surface_to_canvas_length(std::max(1,int(24*u*ry)),*display));
  const int button_cap=primary?std::max(1,int(std::lround(float(box.height)*(button_slices[0]->descriptor().width-4)/(button_slices[0]->descriptor().height-4)))):0;
  const int corner=std::min({edge,box.width/2,std::max(1,int(std::lround(box.height*.28f)))});
  const int bx=primary?std::min(button_cap,box.width/2):corner,by=corner;
  const int dx[]={box.x,box.x+bx,box.x+box.width-bx,box.x+box.width};
  const int dy[]={box.y,primary?box.y+box.height:box.y+by,box.y+box.height-by,box.y+box.height};
  for(int row=0;row<(primary?1:3);row++)for(int col=0;col<3;col++){
   const int dw=dx[col+1]-dx[col],dh=dy[row+1]-dy[row];if(dw<=0||dh<=0)continue;
   const auto& tile=*(primary?button_slices[col]:panel_slices[row*3+col]);
   const int gx=std::max(2,int(std::lround(2.f*dw/(tile.descriptor().width-4))));
   const int gy=std::max(2,int(std::lround(2.f*dh/(tile.descriptor().height-4))));
   // Extend only when integer logical lengths lose a physical edge pixel.
   // Exact integer DPI needs no overlap or double alpha on the outer border.
   auto px=[&](int v){return int(int64_t(v)*display->density_q16/65536);};
   const int ex=col<2&&px(dx[col])+px(dw)<px(dx[col+1])?1:0;
   const int ey=!primary&&row<2&&px(dy[row])+px(dh)<px(dy[row+1])?1:0;
   overlay->clip({dx[col],dy[row],dw+ex,dh+ey}).image({dx[col]-gx,dy[row]-gy,dw+2*gx,dh+2*gy},tile,pxa::ui::ImageFit::stretch).pop_clip();
  }
  return;
 }
 if(drawing_ui&&overlay&&display&&skin){
  float rx=float(display->width)/width,ry=float(display->height)/height;
  auto box=pxa::ui::surface_to_canvas_region({int(x*rx),int(y*ry),std::max(1,int(w*rx)),std::max(1,int(h*ry))},*display);
  int corner=std::max(2,pxa::ui::surface_to_canvas_region({0,0,std::max(1,int(24*u*rx)),std::max(1,int(24*u*ry))},*display).width);
  corner=std::min(corner,std::min(box.width,box.height)/2);
  const int sw=skin->descriptor().width,sh=skin->descriptor().height;
  if(primary)corner=std::min(box.width/2,std::max(2,int(std::lround(box.height*64.f/sh))));
  const int inset=primary?64:24;
  const int sx[4]={0,inset,sw-inset,sw};
  const int sy[4]={0,primary?sh:24,sh-24,sh};
  const int dx[4]={box.x,box.x+corner,box.x+box.width-corner,box.x+box.width};
  const int dy[4]={box.y,primary?box.y+box.height:box.y+corner,box.y+box.height-corner,box.y+box.height};
  for(int row=0;row<(primary?1:3);row++)for(int col=0;col<3;col++){
   int dw=dx[col+1]-dx[col],dh=dy[row+1]-dy[row];if(dw<=0||dh<=0)continue;
   int iw=std::max(1,int(std::lround(float(sw)*dw/(sx[col+1]-sx[col]))));
   int ih=std::max(1,int(std::lround(float(sh)*dh/(sy[row+1]-sy[row]))));
   int ix=dx[col]-int(std::lround(float(sx[col])*dw/(sx[col+1]-sx[col])));
   int iy=dy[row]-int(std::lround(float(sy[row])*dh/(sy[row+1]-sy[row])));
   // Native Canvas has clipping and image transforms. Nine clipped image
   // transforms share one resident texture; no nine separate copies/assets.
   overlay->clip({dx[col],dy[row],dw+(col<2?1:0),dh+(row<2&&!primary?1:0)}).image({ix,iy,iw,ih},*skin,pxa::ui::ImageFit::stretch).pop_clip();
  }
  return;
 }
 if(!drawing_ui&&paged&&hud_skin_loaded&&display&&display->shape==2&&!running_ui){
  const auto src=hud_region(HudPlate::Quest,false);
  const float cap=std::min({std::round(12*u),std::floor(w/2),std::floor(h/2)});
  const float across[]={x,x+cap,x+w-cap,x+w},down[]={y,y+cap,y+h-cap,y+h};
  const float cols[]={0,10,src.w-10,src.w},rows[]={0,10,src.h-10,src.h};
  for(int row=0;row<3;++row)for(int col=0;col<3;++col){
   const UiRect tile{across[col],down[row],across[col+1]-across[col],down[row+1]-down[row]};
   if(tile.w>0&&tile.h>0)artwork(f,15,tile,{src.x+cols[col],src.y+rows[row],cols[col+1]-cols[col],rows[row+1]-rows[row]},true);
  }
  if(primary)rect(f,x+cap,y+h-3*u,w-2*cap,u,GOLD);
  return;
 }
 if(!drawing_ui&&(rich_art||prop_textures)){
  plaque(f,{x,y,w,h});
  if(primary)rect(f,x+7*u,y+h-2*u,w-14*u,u,GOLD);
  return;
 }
 rect(f,x,y+2*u,w,h,0x09221f);rect(f,x,y,w,h,border);rect(f,x+u,y+u,w-2*u,h-2*u,fill);
 rect(f,x+4*u,y+3*u,w-8*u,u,lit(border,.85f,0));
 for(int side: {-1,1}){float xx=side<0?x+3*u:x+w-10*u;rect(f,xx,y+3*u,7*u,u,GOLD);rect(f,side<0?xx:xx+6*u,y+3*u,u,5*u,GOLD);}
}
void Renderer::tree(float x,float z,int variant){
 const float h=4.45f+.43f*(variant%5);
 if(!visible_box({x,h*.5f-1.f,z},{5.3f,h*.5f+3.65f,4.5f})){++culled_objects;return;}
 const bool palm=variant%5<3;
 const float lean=x<0?1.f:-1.f;
 const V3 base{x,-2.35f,z},bend{x+lean*.38f,1.25f,z-.15f},crown{x+lean*.95f,h,z+.20f};
 // Only the width of the trunk follows the eye. Both bark strips share the
 // same bend and all canopy axes are fixed in the tree's local coordinates.
 const V3 to_eye{camera_z-z,0,x-camera_x};
 const V3 side=mul(to_eye,1.f/std::max(.01f,std::sqrt(to_eye.x*to_eye.x+to_eye.z*to_eye.z)));
 const float radius=palm?.32f:.46f;
 const V3 foot=mul(side,radius*1.25f),joint=mul(side,radius*.81f),neck=mul(side,radius*.52f);
 const int bark=palm?9:2;
 face(add(base,foot),sub(base,foot),sub(bend,joint),add(bend,joint),0x71563b,1.f,bark);
 face(add(bend,joint),sub(bend,joint),sub(crown,neck),add(crown,neck),0x795c40,1.04f,bark);
 for(int j=0;j<3;++j){
  const V3 axis=actor_ring12[(variant+2*j)%12];
  const float light=.91f+.07f*((j+variant)%3);
  // Each palm plane carries opposite arching fronds. Broadleaf clusters
  // overlap at different heights and depths around the same branch junction.
  const V3 center=palm?crown:add(crown,add(mul(actor_ring12[(variant+4*j)%12],j?.94f:.14f),
                                          {0,j?-.39f:.46f,0}));
  const float radius_x=palm?3.25f+.23f*((variant+j)%4):(j?2.14f:2.41f);
  const float up=palm?2.17f+.2f*j:2.02f;
  const float down=palm?.88f+.14f*((j+variant)%3):1.16f;
  const V3 span=mul(axis,radius_x);
  const V3 high=add(center,{0,up,0}),low=add(center,{0,-down,0});
  if(tree_textures){
   face(sub(low,span),add(low,span),add(high,span),sub(high,span),0x527a4c,light,palm?16:17);
  }else if(palm){
   for(float sign:{-1.f,1.f}){
    V3 reach=mul(span,sign),ridge=add(high,mul(reach,.49f)),tip=add(low,reach);
    face(center,ridge,tip,add(ridge,{0,-.52f,0}),0x528351,light);
   }
  }else{
   face(sub(center,span),high,add(center,span),low,0x568451,light);
  }
 }
}

void Renderer::cliff(int side,int index,float x,float z,int biome){
 // The shelf and its tree share the same fixed road coordinate. The narrow
 // inner sill opens into a sheer drop while the outer bank joins the valley.
 float top=-2.30f, bottom=-9.4f;
 float lip=x-side*1.15f,outer=side*18.f;
 float n=z-6.f,f=z+6.f,mid=z+.7f*(index%3-1);
 int pattern=(index+(side>0?2:0))%3;
 float previous=side*(7.9f+1.2f*((pattern+2)%3)-1.15f);
 float next=side*(7.9f+1.2f*((pattern+1)%3)-1.15f);
 V3 a{(previous+lip)*.5f,top,n},b{lip-side*.48f,top,mid},c{(next+lip)*.5f,top,f};
 uint32_t moss=biome==0?0x587d4f:biome==1?0x938352:0x455b60;
 uint32_t rock=biome==0?0x657369:biome==1?0xa38765:0x54616b;
 const int wall=z<29?(biome==1?4:18):-1,shelf=z<(quality?36:53)?(biome==0?19:biome==1?4:5):-1;
 // Adjacent shelves share their outer endpoints. A rising, uneven bank
 // gives the far tree line a slope while the inner cliff stays sheer.
 constexpr float ridge[]={2.1f,3.6f,2.7f,4.1f,1.7f};
 const int band=(index+(side>0?2:0))%5;
 V3 near_bank{outer,top+ridge[band],n},far_bank{outer,top+ridge[(band+1)%5],f};
 V3 shoulder{outer-side*.6f,top+.45f*(ridge[band]+ridge[(band+1)%5]),mid};
 V3 foot_a{a.x+side*.9f,bottom,n},foot_b{b.x+side*.4f,bottom,mid},foot_c{c.x+side*.9f,bottom,f};
 if(z>(quality?27.f:41.f)){
  face(a,c,far_bank,near_bank,moss,.88f,shelf);
  face(foot_a,foot_c,c,a,rock,.84f);
  return;
 }
 face(a,b,shoulder,near_bank,moss,1.03f,shelf);
 face(b,c,far_bank,shoulder,moss,.96f,shelf);
 face(foot_a,foot_b,b,a,rock,.78f,wall);
 face(foot_b,foot_c,c,b,rock,.96f,wall);
 if(z<47.f){
  float wx=(x-side*3.5f),w=1.15f+.27f*(index%3);
  face({wx-w,bottom,z},{wx+w,bottom,z+.15f},{wx+w*.53f,bottom,z+.30f},{wx-w*.69f,bottom,z+.21f},
       biome==2?0x39636a:biome==1?0x82968a:0x64988c);
 }
 if(index%4==1){
  // Twin waterfall ribbons and the foam at their base follow the cliff face.
  float xx=b.x-side*.10f;
  V3 tl{xx,top-.03f,mid-.56f},tr{xx,top-.03f,mid+.56f};
  V3 bl{xx-side*.32f,bottom,mid-.78f},br{xx-side*.32f,bottom,mid+.78f};
  face(bl,br,tr,tl,biome==2?0x598b96:0x83b8ae);
  face(bl,add(bl,{0,0,.30f}),add(tl,{0,0,.24f}),tl,0xb8dbcb);
  face(bl,br,add(br,{-side*.65f,0,.42f}),add(bl,{-side*.78f,0,-.4f}),0x98c8bb);
  if(!quality&&z<25.f){
   const V3 spray{xx-side*.64f,bottom+.23f,mid};
   effect(Effect::Glow,spray,3.1f,1.55f,0xb7f6e1,4);
   effect(Effect::Ripple,add(spray,{0,-.19f,0}),2.35f+.28f*std::sin(time*4.f+index),.53f,0xc2f5de,4);
  }
 }
}
void Renderer::wayside_card(float x,float bottom,float z,float half_width,float height,int material){
 // Upright around the same world-space base as the nearby 3D model.
 V3 base{x,bottom,z},top{x,bottom+height,z},side{view_cos*half_width,0,-view_sin*half_width};
 face(sub(base,side),add(base,side),add(top,side),sub(top,side),0x86917d,1.f,material);
}
void Renderer::idol(float x,float z,float s){
 if(!visible_box({x,1.5f*s,z},{1.05f*s,2.1f*s+.6f,s})){culled_objects++;return;}
 if(tree_textures&&z>(quality?10.f:20.f)){wayside_card(x,-.6f,z,1.35f*s,4.1f*s,22);return;}
 uint32_t stone=0x7d8972;
 if(z>20){
  box(x,-.6f,z,1.7f*s,.7f*s,1.5f*s,stone);box(x,.1f,z,1.15f*s,1.8f*s,.92f*s,stone);
  box(x,1.9f*s,z,1.45f*s,1.35f*s,1.05f*s,stone);box(x,3.25f*s,z,1.8f*s,.26f*s,1.35f*s,0xb3ad83);
  for(int side: {-1,1})face({x+side*.39f*s-.17f*s,2.6f*s,z-.535f*s},{x+side*.39f*s+.17f*s,2.6f*s,z-.535f*s},{x+side*.39f*s+.17f*s,2.77f*s,z-.535f*s},{x+side*.39f*s-.17f*s,2.77f*s,z-.535f*s},0x253a2d);
  return;
 }
 box(x,-.6f,z,1.7f*s,.7f*s,1.5f*s,stone,10);box(x,.1f,z,1.15f*s,1.8f*s,.92f*s,stone,6);
 box(x,1.88f*s,z+.10f*s,1.46f*s,1.40f*s,.94f*s,stone,6);
 box(x,3.28f*s,z,1.8f*s,.26f*s,1.38f*s,0xb3ad83,4);
 if(textures){
  constexpr float columns[]={-.73f,-.44f,.44f,.73f},depths[]={-.38f,-.68f,-.68f,-.38f};
  for(int strip=0;strip<3;++strip){
   const float left=columns[strip]/1.46f+.5f,right=columns[strip+1]/1.46f+.5f;
   const float uv[4][2]={{left,1},{right,1},{right,0},{left,0}};
   auto corner=[&](int edge,float level){return V3{x+columns[edge]*s,level*s,z+depths[edge]*s};};
   face(corner(strip,1.88f),corner(strip+1,1.88f),corner(strip+1,3.28f),corner(strip,3.28f),stone,strip==1?1.13f:.94f,7,uv);
  }
 }else{
  for(int side:{-1,1})box(x+side*.36f*s,2.62f*s,z-.40f*s,.34f*s,.14f*s,.12f*s,0x3dcca0);
  box(x,2.20f*s,z-.45f*s,.34f*s,.38f*s,.29f*s,0x474b3d);
 }
 face({x-.34f*s,.9f*s,z-.48f*s},{x+.34f*s,.9f*s,z-.48f*s},{x+.34f*s,1.58f*s,z-.48f*s},{x-.34f*s,1.58f*s,z-.48f*s},0x7da58e,1.f,3);
}
void Renderer::token(V3 center,float width,float height,float yaw,int material,uint32_t color){
 // Clip the texture to the relic silhouette and keep one continuous UV map
 // across the bevels. At a distance the bevel is below pixel size.
 auto point=[&](float u,float v){return V3{center.x+u*width,center.y-v*height,center.z+u*width*yaw};};
 if(center.z>(quality?7.f:15.f)){
  face(point(-1,1),point(1,1),point(1,-1),point(-1,-1),color,1.12f,material);return;
 }
 constexpr float rows[]={-1.f,-.54f,.50f,1.f};
 const float widths[]={.57f,1.f,material==13?.80f:1.f,material==13?.12f:.56f};
 for(int i=0;i<3;++i){
  float u=widths[i],v=widths[i+1],top=rows[i],bottom=rows[i+1];
  float uv[4][2]={{(.5f-.5f*v),(.5f+.5f*bottom)},{(.5f+.5f*v),(.5f+.5f*bottom)},
                  {(.5f+.5f*u),(.5f+.5f*top)},{(.5f-.5f*u),(.5f+.5f*top)}};
  face(point(-v,bottom),point(v,bottom),point(u,top),point(-u,top),color,1.12f,material,uv);
 }
}

void Renderer::paving(V3 a,V3 b,V3 c,V3 d,int row,const float uv[4][2],uint32_t stone){
 const float anchor=paving_origin+row*paving_length;
 const int biome=int(std::max(0.f,anchor)/400.f)%3;
 const unsigned pattern=uint32_t(row)*2654435761u;
 const int material=paving_loaded[biome]?24+biome*2+int(pattern>>31):biome==1?4:biome==2?5:0;
 const int before=count;
 face(a,b,c,d,stone,.99f,material,uv);
 if(!mist_palette||count!=before+1||faces[before].material<24||faces[before].depth>=22.f)return;
 auto& tile=faces[before];
 auto light_at=[&](V3 point){
  const float along=travel+point.z;
  const float brazier=std::abs(along-14.f-30.f*std::floor((along+1.f)/30.f));
  const float pool=std::max(0.f,1.f-brazier*.24f);
  if(quality)return uint8_t(deck_start+biome*deck_rows+(biome==2?2:3)+int(2.8f*pool));
  const float phase=(along+point.x*1.35f)*.064f;
  const float canopy=std::abs(phase-std::floor(phase)-.5f)*2.f;
  const float opening=motion::smooth(.18f,.83f,canopy);
  const float sun=biome==2?1.5f+opening*3.f:1.f+opening*8.f;
  const float distance=(point.x-camera_x)*view_sin+(point.z-camera_z)*view_cos;
  const float level=motion::mix(std::min(11.f,sun+pool*pool*7.f),biome==2?4.f:5.f,motion::smooth(11,20,distance));
  return uint8_t(deck_start+biome*deck_rows+int(level*((deck_lights-1)/11.f)+.5f));
 };
 if(quality&&a.z==b.z&&c.z==d.z){
  const auto near_light=light_at(a),far_light=light_at(c);
  tile.shades={near_light,near_light,far_light,far_light};
 }else tile.shades={light_at(a),light_at(b),light_at(c),light_at(d)};
}

void Renderer::broken_bridge(float center,uint32_t stone){
 // Each remaining block breaks at a different angle. Its front face meets
 // the top at exactly the same vertices, including when the camera passes it.
 using namespace track;
 for(int side:{-1,1}){
  const int row=int(std::lround((travel+center+side*paving_length*.5f-paving_origin)/paving_length));
  const float seam=row_edge(row+(side>0))-travel;
  for(int i=0;i<5;++i){
   const auto* lip=side<0?near_lip:far_lip;
   float x0=edges[i], x1=edges[i+1];
   V3 a={x0,.01f,seam-side*lip[i]},b={x1,.01f,seam-side*lip[i+1]};
   const float v=side<0?1.f:0.f,u0=(x0+2.9f)/5.8f,u1=(x1+2.9f)/5.8f;
   const float uv[4][2]={{u0,v},{u1,v},{u1,v+side*lip[i+1]/paving_length},{u0,v+side*lip[i]/paving_length}};
   paving({x0,.01f,seam},{x1,.01f,seam},b,a,row,uv,stone);
   {
    float bottom0=-.62f-.26f*(i%3),bottom1=-.62f-.26f*((i+1)%3);
    face(a,b,{x1,bottom1,b.z+side*.18f},{x0,bottom0,a.z+side*.18f},stone,.45f+.065f*(i%3));
   }
  }
 }
}

void Renderer::fallen_tree(float z){
 // A crooked tapered trunk with an exposed end and two snapped branches.
 // The bark bands follow the grain around the bends.
 const auto& axis=track::trunk;
 constexpr uint32_t bark[]={0x62412e,0x9a7046,0x88613d,0x65412b,0x493125,0x543727};
 constexpr float bark_light[]={.72f,1.07f,1.f,.84f,.64f,.57f};
 V3 section[4][6];
 for(int i=0;i<4;++i)for(int j=0;j<6;++j){
  section[i][j]={axis[i].x,axis[i].y+axis[i].radius*ring[6][j][1],z+axis[i].z+axis[i].radius*ring[6][j][0]};
 }
 for(int i=0;i<3;++i)for(int j=0;j<6;++j){
  int k=(j+1)%6;
  face(section[i][j],section[i][k],section[i+1][k],section[i+1][j],bark[j],bark_light[j],2);
 }
 for(int end:{0,3}){
  auto& v=section[end];
  face(v[0],v[1],v[2],v[3],0xb78a55);
  face(v[0],v[3],v[4],v[5],0xa87847);
 }
 limb({-1.66f,.52f,z-.31f},{-2.14f,1.02f,z-.06f},.13f,0x795435,5,true);
 limb({.73f,.43f,z+.19f},{1.03f,.73f,z-.20f},.10f,0x936c43,5,true);
}

void Renderer::runner(const State& s){
#include "player_model.inc"
}
void Renderer::update_view_planes(){
 // Conservative object bounds reject a whole prop before mesh construction.
 // These are the same five camera planes used by projection/near clipping,
 // including the roll and heading during a corner.

 V3 rx={view_cos,0,-view_sin},ry={view_sin*camera_pitch_sin,camera_pitch_cos,view_cos*camera_pitch_sin},rz={view_sin*camera_pitch_cos,-camera_pitch_sin,view_cos*camera_pitch_cos};
 V3 horizontal=sub(rx,mul(ry,roll)),vertical=sub(mul(ry,-1),mul(rx,roll));
 V3 normals[5]={rz,add(horizontal,mul(rz,width*.5f/focal)),add(mul(horizontal,-1),mul(rz,width*.5f/focal)),add(vertical,mul(rz,screen_y/focal)),add(mul(vertical,-1),mul(rz,(height-screen_y)/focal))};
 for(int i=0;i<5;i++){
  V3 n=normals[i];view_planes[i]={n,{std::abs(n.x),std::abs(n.y),std::abs(n.z)},-motion::dot(n,{camera_x,camera_height+bob,camera_z})-(i==0?1.f:0.f)};
 }
}

void Renderer::road_segment(const State& s,float begin,float end,int exit_direction){
 const bool pursuit=s.hunt!=Hunt::Away||(s.mode==Mode::Running&&s.elapsed<2.25f)||s.failure==Failure::Caught;
 const uint32_t stone=theme==1?0xbaa577:theme==2?0x6b8290:0x81958b;
 const float deck_start_at=travel+camera_z;
 float solid_until=deck_start_at;
 if(std::abs(camera_x)<2.8f&&deck_start_at>=begin+2.9f){
  const float limit=std::min(end,travel+80.f);
  for(int row=0;row<30&&solid_until<limit&&road_lanes(solid_until)==7;++row)solid_until+=paving_length;
  solid_until-=paving_length;
  for(int index=0;index<s.count;++index){
   const auto& object=s.objects[index];
   if(object.kind==Kind::Gap&&object.distance+2*paving_length>=deck_start_at)
    solid_until=std::min(solid_until,object.distance-2*paving_length);
  }
 }
 mesh_layer=4;
 if(scenery_palette&&paving_loaded[theme]&&travel>=begin&&travel<end){
  const bool bend=end-travel<26.f||travel-begin<12.f;
  bool exposed=bend||falling(s)||road_lanes(travel-4)!=7||road_lanes(travel+3)!=7||road_lanes(travel+10)!=7;
  for(unsigned index=0;!exposed&&index<s.count;++index){
   const auto& object=s.objects[index];
   exposed=object.kind==Kind::Gap&&std::abs(object.distance-travel)<10.f;
  }
  if(exposed){
   const float scroll=std::fmod(travel+.72f*s.elapsed,14.f);
   constexpr float water_y=-9.4f;
   const float extent=bend?17.f:9.f;
   const float eye=camera_height+bob;
   const float expansion=(eye-water_y)/(eye-.01f);
   const float hidden_until=camera_z+(solid_until-deck_start_at)*expansion;
   const float hidden_left=camera_x+(-2.84f-camera_x)*expansion;
   const float hidden_right=camera_x+(2.84f-camera_x)*expansion;
   for(int strip=0;strip<(quality?3:5);++strip){
    const float near=strip*14.f-scroll,far=near+14.f;
    if(far<1.f)continue;
    auto water=[&](float left,float right){
     if(left>=right)return;
     const float start=.5f+.5f*left/extent,stop=.5f+.5f*right/extent;
     const float uv[4][2]={{start,1},{stop,1},{stop,0},{start,0}};
     face({left,water_y,near},{right,water_y,near},{right,water_y,far},{left,water_y,far},materials::river[theme],1.05f,river_material,uv);
    };
    if(far<hidden_until&&near>=camera_z){
     water(-extent,hidden_left);
     water(hidden_right,extent);
    }else water(-extent,extent);
   }
  }
 }
 for(int side:{-1,1}){
  int start=std::max(0,int((travel-16.f)/12.f));
  for(int i=start;;++i){
   float anchor=7.f+12.f*i+(side>0?3.f:0.f),z=anchor-travel;
   if(z>(pursuit?42.f:86.f)||anchor>=end)break;
   if(anchor<begin)continue;
   float x=side*(7.9f+float((i+(side>0?2:0))%3)*1.2f);
   if(visible_box({x+side*2.f,-5.6f,z},{11.5f,7.8f,6.5f}))
    cliff(side,i,x,z,int(anchor/400)%3);
  }
 }
 int first_pier=std::max(0,int((travel-12.f)/25.6f));
 for(int i=first_pier;;++i){
  float anchor=6.f+i*25.6f,z=anchor-travel;
  if(z>(pursuit?42.f:78.f)||anchor>=end)break;
  if(anchor<begin||(anchor-1.f>=deck_start_at&&anchor+1.f<solid_until))continue;
  if(road_lanes(anchor)!=7||std::abs(anchor-end)<5||std::abs(anchor-begin)<5)continue;
  bool broken=false;
  for(int k=0;k<s.count;++k)if(s.objects[k].kind==Kind::Gap&&std::abs(s.objects[k].distance-anchor)<5)broken=true;
  if(broken)continue;
  box(0,-9.6f,z,3.25f,8.6f,1.30f,stone,10);
  box(0,-1.05f,z,5.5f,.69f,1.65f,stone,4);
 }
 mesh_layer=0;
 float gap_centers[std::size(s.objects)];
 int gaps=0;
 for(int j=0;j<s.count;++j){
  if(s.objects[j].kind==Kind::Gap)gap_centers[gaps++]=track::gap_joint(s.objects[j].distance)-travel;
 }
 auto missing_row=[&](float z){
  for(int j=0;j<gaps;++j)if(std::abs(z-gap_centers[j])<paving_length)return true;
  return false;
 };
 const float turnz=end-travel;
 const bool elbow=exit_direction&&turnz<75.f&&turnz>-12.f;
 const float tile=paving_length;
 const int first_row=int(std::floor((travel-8.f)/tile));
 for(int i=0;i<28;i++){
  const int row=first_row+i;
  const float anchor=paving_origin+row*tile,z=anchor-travel;
  const float raw_near=track::row_edge(row)-travel,raw_far=track::row_edge(row+1)-travel;
  const float near=std::max(raw_near,begin+2.9f-travel),far=std::min(raw_far,end+2.9f-travel);
  if(far<=near||missing_row(z))continue;
  const unsigned lanes=road_lanes(anchor);
  const float left=(lanes&1)?-2.9f:(lanes&2)?-.9f:.9f;
  const float right=(lanes&4)?2.9f:(lanes&2)?.9f:-.9f;
  const float u0=(left+2.9f)/5.8f,u1=(right+2.9f)/5.8f;
  // Two half rows limit affine distortion near the feet. The same road
  // coordinates select the same stones from the vanishing point onwards.
  const int segments=near>(quality?16.f:26.f)?1:2;
  for(int half=0;half<segments;++half){
   const float n=half?std::max(z,near):near,f=half||segments==1?far:std::min(z,far);
   if(n>=f)continue;
   const float v=(raw_far-n)/(raw_far-raw_near),vf=(raw_far-f)/(raw_far-raw_near);
   const float uv[4][2]={{u0,v},{u1,v},{u1,vf},{u0,vf}};
   paving({left,.01f,n},{right,.01f,n},{right,.01f,f},{left,.01f,f},row,uv,stone);
  }
  if(lanes!=7){
   for(float x:{left,right}){
    face({x,-.72f,near},{x,-.72f,far},{x,.01f,far},{x,.01f,near},stone,.65f,10);
    float inset=x==left?.065f:-.065f;
    face({x,.02f,near},{x+inset,.02f,near},{x+inset,.02f,far},{x,.02f,far},0xc0a46d);
   }
   if(road_lanes(travel+z+tile)==7){
    for(int lane=-1;lane<=1;++lane)if(!(lanes&(1u<<(lane+1)))){
     float a=lane==-1?-2.9f:lane*1.8f-.9f,b=lane==1?2.9f:lane*1.8f+.9f;
     face({a,-.72f,far},{b,-.72f,far},{b,.01f,far},{a,.01f,far},stone,.72f,10);
    }
   }
   continue;
  }
  if(camera_x < -2.9f)face({-2.9f,-.68f,near},{-2.9f,-.68f,far},{-2.9f,.01f,far},{-2.9f,.01f,near},stone,.65f,10);
  if(camera_x > 2.9f)face({2.9f,-.68f,far},{2.9f,-.68f,near},{2.9f,.01f,near},{2.9f,.01f,far},stone,.8f,10);

  if(z>(quality?27.f:43.f))continue;
  for(int side=-1;side<=1;side+=2){
   // Leave the opening clear on both arms of the intersection.
   const float curb_end=side==exit_direction?std::min(far,turnz-2.9f):far;
   if(curb_end<=near)continue;
   float rx=side*2.86f;
   const uint32_t coping=theme==1?0xac956e:theme==2?0x778482:0x99a183;
   face({rx-.08f,.15f,near},{rx+.08f,.15f,near},{rx+.08f,.15f,curb_end},{rx-.08f,.15f,curb_end},coping,row%3==0?.88f:1.f);
   if(z<12&&(missing_row(z-tile)||road_lanes(anchor-tile)!=7))face({rx-.08f,.02f,near},{rx+.08f,.02f,near},{rx+.08f,.15f,near},{rx-.08f,.15f,near},0xa29566);
   if(z<near||z>curb_end)continue;
   if(z<(pursuit?12.f:27.f)&&row%4==0&&track::clear_of_junction(anchor,begin,end,.32f)){
    const float x=side*3.f;
    box(x,-.05f,z,.45f,.65f,.5f,stone);
    if(z<9){
     const float bottom=.57f,top=.76f;
     V3 a{x-.30f,bottom,z-.32f},b{x+.30f,bottom,z-.32f},c{x+.30f,bottom,z+.32f},d{x-.30f,bottom,z+.32f};
     V3 ta{x-.23f,top,z-.25f},tb{x+.23f,top,z-.25f},tc{x+.23f,top,z+.25f},td{x-.23f,top,z+.25f};
     face(ta,tb,tc,td,0xbaaa83,1.14f,4);
     face(a,b,tb,ta,0xb6a27b,.95f,4);
     face(b,c,tc,tb,0x9a946e,.80f,4);
     face(d,a,ta,td,0x9a946e,.80f,4);
     face({x-.15f,.06f,z-.254f},{x+.15f,.06f,z-.254f},{x+.15f,.51f,z-.254f},{x-.15f,.51f,z-.254f},0x67ad90,1.14f,3);
    }else face({x-.275f,.72f,z-.3f},{x+.275f,.72f,z-.3f},{x+.275f,.72f,z+.3f},{x-.275f,.72f,z+.3f},0xb7b388,1.08f,4);
   }
  }
 }
 for(int j=0;j<gaps;++j){
  if(gap_centers[j]+travel>=begin&&gap_centers[j]+travel<end&&gap_centers[j]>-8&&gap_centers[j]<78)broken_bridge(gap_centers[j],stone);
 }
 if(elbow&&turnz>-6){
  const float signx=exit_direction*2.75f,signz=turnz-5.f;
  const float half=exit_direction*.86f;
  box(signx,.08f,signz,.18f,1.68f,.18f,0x655235,9);
  box(signx,1.32f,signz,.27f,.14f,.25f,0xc69243);
  if(textures){
   face({signx-half,1.46f,signz-.12f},{signx+half,1.46f,signz-.12f},
        {signx+half,2.32f,signz-.12f},{signx-half,2.32f,signz-.12f},0x165144,1.f,sign_material);
  }else{
   box(signx,1.46f,signz,1.72f,.86f,.14f,0x165144);
   face({signx-half*.46f,1.59f,signz-.1f},{signx+half*.57f,1.89f,signz-.1f},
        {signx-half*.46f,2.19f,signz-.1f},{signx-half*.46f,1.59f,signz-.1f},0xffdf89);
  }
  for(int mark=0;mark<3&&turnz<38.f;++mark){
   const float along=turnz-5.1f-mark*3.2f,across=exit_direction*(1.12f-.37f*mark);
   if(!on_bridge(s,across,travel+along))continue;
   const float span=exit_direction*.92f;
   if(textures){
    face({across-span,.035f,along-.86f},{across+span,.035f,along-.86f},
         {across+span,.035f,along+.86f},{across-span,.035f,along+.86f},0xffd774,1.f,inlay_material);
   }else{
    face({across-span,.035f,along-.57f},{across+span,.035f,along},
         {across-span,.035f,along+.57f},{across-span,.035f,along-.57f},0xffdf89,1.f,inlay_material);
   }
  }
 }
 if(elbow)box(0,.015f,turnz+2.84f,5.8f,.17f,.12f,0xb4a77c,10);
 mesh_layer=5;
 for(int side=-1;side<=1;side+=2){
  int first_tree=std::max(0,int(std::ceil((travel-7.f-10.f)/12.f)));
  for(int i=first_tree;;++i){
   float anchor=7.f+i*12.f+(side>0?3.f:0.f),z=anchor-travel;
   if(z>(pursuit?36.f:quality==0?64.f:54.f)||anchor>=end)break;
   if(anchor<begin||std::min(anchor-begin,end-anchor)<5.f)continue;
   float x=side*(7.9f+float((i+(side>0?2:0))%3)*1.2f);
   int biome=int(anchor/400)%3;
   if(prop_textures&&z<(quality?32.f:46.f)){
    const int cluster=(i*7+(side>0?3:0))%5;
    const float size=(biome==1?.76f:1.f)*(.75f+.12f*cluster);
    const float across=x-side*.72f;
    wayside_card(across,-2.44f,z-.68f,side*2.36f*size,2.75f*size,foliage_material+biome);
    if(!quality||z<17.f){
     const float height=biome==0?4.3f:3.1f;
     wayside_card(x+side*2.9f,-2.1f,z+3.95f,-side*4.1f,height+.24f*cluster,foliage_material+biome);
     if(tree_textures&&biome==0&&cluster!=2)
      wayside_card(x+side*5.5f,-1.8f,z-3.3f,side*(3.1f+.32f*cluster),3.45f+.47f*cluster,17);
    }
    if(!quality&&biome==0&&z<23.f&&i%4!=1){
     const float lip=side*(std::abs(x)-1.82f);
     face({lip,-5.6f,z-1.6f},{lip,-5.6f,z+1.6f},{lip,-2.23f,z+1.6f},{lip,-2.23f,z-1.6f},0x46704b,.91f,30);
    }
   }
   if(biome==2&&i%3!=0){
    if(tree_textures&&z>(quality?14.f:30.f)){wayside_card(x,-2.32f,z,1.3f,i%3==1?6.82f:5.52f,23);continue;}
    box(x,-2.32f,z,1.85f,.7f,1.8f,0x72857b,10);
    float h=i%3==1?4.2f:2.9f;
    limb({x,-1.65f,z},{x+.18f,h,z+.1f},.64f,0x758787,6,false,10);
    box(x+.18f,h,z+.1f,1.65f,.30f,1.6f,0x9b9d87,5);
   }else{
    tree(x,z,(i%12)+(side>0?3:9));
    if(biome==1&&i%3==1){
     box(x+side*2.8f,-2.3f,z,3.1f,1.1f,2.6f,0xb29b74,4);
     box(x+side*2.8f,-1.2f,z,2.3f,1.2f,1.9f,0x998265,4);
    }
   }
  }
  int first_brazier=std::max(0,int(std::ceil((travel-14.f-10.f)/30.f)));
  for(int i=first_brazier;;++i){
   float z=14.f+i*30.f-travel;
   if(z>47.f||14.f+i*30.f>=end-4.f)break;
   if(14.f+i*30.f<begin+4.f)continue;
   // Corbels carry the masonry lamps and the occasional wayside idol.
   if(!(road_lanes(14.f+i*30.f)&(side<0?1u:4u)))continue;
   float ledge=i%2?1.9f:1.f;
   box(side*(2.85f+ledge*.45f),-.68f,z,ledge,.7f,1.8f,stone,10);
   if(i%2==1)idol(side*4.0f,z,1.05f);
   if(pursuit&&z>25.f)continue;
   if(z<23.f){
    const float flame=std::sin(s.elapsed*14+i*2.7f+side);
    const float radius=1.83f+.17f*flame;
    const V3 source{side*3.4f,1.98f+.065f*flame,z-.23f};
    effect(Effect::Glow,source,radius,radius,theme==2?0x46dcff:0xff8c23,5);
    effect(Effect::Flame,source,.70f,1.04f+.14f*flame,theme==2?0x56eeff:0xff9a24,5);
    effect(Effect::Flame,add(source,{.025f,-.11f,-.04f}),.39f,.64f+.08f*flame,theme==2?0xd2ffff:0xfff6a4,5);
    if(!quality&&z<12.f){
     const float age=s.elapsed*1.58f-std::floor(s.elapsed*1.58f);
     effect(Effect::Spark,add(source,{side*.17f*age,.28f+.46f*age,0}),.16f,.24f,theme==2?0x8effff:0xffd171,5);
    }
   }
   if(!visible_box({side*3.4f,1.3f,z},{.5f,1.5f,.6f})){culled_objects++;continue;}
   if(tree_textures&&z>(pursuit?5.f:quality?9.f:24.f)){wayside_card(side*3.4f,.05f,z,.64f,2.38f,theme==2?21:20);continue;}
   box(side*3.4f,.05f,z,.35f,1.55f,.35f,0x545e47,10);box(side*3.4f,1.5f,z,.65f,.18f,.6f,0x8b7142,11);
   if(effects_loaded&&z<23.f)continue;
   float flicker=sinf(s.elapsed*14+i*2.7f+side)*.12f;limb({side*3.4f,1.65f,z},{side*3.4f+.08f,2.3f+flicker,z},.17f,theme==2?0x61cfe2:0xf3a748,5);
   if(z<20)limb({side*3.4f,1.65f,z-.05f},{side*3.4f-.04f,2.08f+flicker,z-.05f},.09f,0xffedaa,5);
  }
 }
 mesh_layer=0;
 // The stepped stone portal repeats along the route. Its opening clears
 // the playable lanes and sits outside the obstacle collision geometry.
 const float gatez=71-std::fmod(travel,96.f),gate_at=gatez+travel;
 if(track::clear_of_junction(gate_at,begin,end,.95f)&&visible_box({0,3.4f,gatez},{4.55f,3.95f,1.f})){
  for(int side: {-1,1}){box(side*3.65f,-.5f,gatez,1.25f,4.3f,1.4f,0x75877b,10);box(side*3.65f,-.1f,gatez,1.6f,.4f,1.7f,0xb3aa7f,4);}
  for(int side:{-1,1}){
   const float x=side*3.65f;
   face({x-.36f,1.24f,gatez-.72f},{x+.36f,1.24f,gatez-.72f},
        {x+.36f,2.05f,gatez-.72f},{x-.36f,2.05f,gatez-.72f},0x68a789,1.13f,7);
   if(prop_textures){
    const int biome=int((travel+gatez)/400.f)%3;
    const float cx=side*3.02f,top=5.59f,half=biome==0?.77f:.48f;
    const float sway=.10f*sinf(time*1.6f+side*1.4f+float(biome));
    face({cx-half+sway,top-2.06f,gatez-.93f},{cx+half+sway,top-2.06f,gatez-.93f},
         {cx+half,top,gatez-.80f},{cx-half,top,gatez-.80f},0x70946b,1.08f,30+biome);
   }
  }
  for(unsigned i=0;i+1<std::size(gate_outer);i++){
   V3 oa={gate_outer[i][0],gate_outer[i][1],gatez-.75f},ob={gate_outer[i+1][0],gate_outer[i+1][1],gatez-.75f};
   V3 ia={gate_inner[i][0],gate_inner[i][1],gatez-.75f},ib={gate_inner[i+1][0],gate_inner[i+1][1],gatez-.75f};
   face(oa,ob,ib,ia,0xb6a988,1.06f,theme==2?5:4);
   face(ia,ib,add(ib,{0,0,1.5f}),add(ia,{0,0,1.5f}),0x6e8379,.75f,10);
  }
  face({-.61f,5.92f,gatez-.78f},{.61f,5.92f,gatez-.78f},{.61f,7.00f,gatez-.78f},{-.61f,7.00f,gatez-.78f},0x70a98e,1.17f,7);
 }
 // An airborne seal follows the coin lane, but requires a deliberate jump.
 for(int slot=0;slot<seals_per_section;++slot){
  const float at=end-section_length+seal_offset(slot),z=at-travel;
  if(at<0||z<=0||z>47.f||!std::isfinite(at))continue;
  const float x=coin_lane(coin_index(at+.5f*coin_spacing))*1.65f;
  const V3 c{x,2.06f+.07f*std::sin(time*3.f+slot),z};
  const float w=.36f+.025f*std::cos(time*3.f+slot);
  if(effects_loaded&&z<19.f){
   effect(Effect::Glow,add(c,{0,0,.17f}),w*5,w*5,0x3affe2,0);
   const float phase=time*3.f+slot;
   effect(Effect::Spark,add(c,{w*std::cos(phase),w*std::sin(phase),-.07f}),.39f,.57f,0xfff2ac,0);
   if(z<12.f&&on_bridge(s,x,at)){
    effect(Effect::Glow,{x,.035f,z},1.55f,.49f,0x24f9de);
    if(!quality)effect(Effect::Ripple,{x,.05f,z},3.4f*w,1.12f*w,0x81ffed);
   }
  }
  if(prop_textures)face(add(c,{-w,-.38f,0}),add(c,{w,-.38f,0}),add(c,{w,.38f,0}),add(c,{-w,.38f,0}),0x58dcb2,1.12f,33);
  else face(add(c,{-w,0,0}),add(c,{0,.38f,0}),add(c,{w,0,0}),add(c,{0,-.38f,0}),0x5de4b6);
 }
 // Deterministic gold trails, culled at the same collection cursor used by the rules.
 int first=std::max(first_coin_index,coin_index(s.distance)-3);
 float coin_wave_s=sinf(time*4+first*.5f),coin_wave_c=cosf(time*4+first*.5f);
 float coin_spin_s=sinf(time*2.8f+first*.6f),coin_spin_c=cosf(time*2.8f+first*.6f);
 for(int i=first;i<first+(pursuit?18:quality==0?34:26);i++){float z=coin_distance(i)-s.distance,osc=coin_wave_s,spin=coin_spin_c;
  float ns=coin_wave_s*.87758256f+coin_wave_c*.47942554f;coin_wave_c=coin_wave_c*.87758256f-coin_wave_s*.47942554f;coin_wave_s=ns;
  ns=coin_spin_s*.82533561f+coin_spin_c*.56464247f;coin_spin_c=coin_spin_c*.82533561f-coin_spin_s*.56464247f;coin_spin_s=ns;
  if(coin_taken(s,i)||coin_distance(i)<begin||coin_distance(i)>=end)continue;float x=coin_lane(i)*1.65f;float y=coin_height(i)+osc*.08f;
  float w=.22f*(.27f+.73f*fabsf(spin));
  if(s.magnet>0||s.rush>0){
   float pull=std::clamp(1.f-std::abs(z)/7.f,0.f,1.f);
   x+=(runner_x-x)*pull*pull;y+=(s.jump+1.f-y)*pull*pull;
   if(z>.6f&&z<6.6f){
    const V3 tail{x+(x-runner_x)*.23f,y-.07f,z+.78f};
    face({x-.05f,y,z},{x+.05f,y,z},tail,tail,s.rush>0?0xffda71:0xff9d58,1.12f);
   }
  }
  if(z>.4f&&z<(quality?6.f:11.f))effect(Effect::Glow,{x,y,z+.16f},.67f+w,.94f,0xffad29,0);
  token({x,y,z},w,.23f,0,12,0xf8cc58);
  if(z>1.f&&z<16.f&&osc>.87f){
   const float r=(osc-.87f)*.58f;
   const V3 glint{x-w*.56f,y+.14f,z-.02f};
   if(effects_loaded)effect(Effect::Spark,glint,.17f+3*r,.22f+4*r,0xffffcf,0);
   else face(add(glint,{-r,0,0}),add(glint,{0,r*1.5f,0}),add(glint,{r,0,0}),add(glint,{0,-r*1.5f,0}),0xffe7a0);
  }
 }
 mesh_layer=2;
 for(int i=0;i<s.count;i++){const auto&o=s.objects[i];float z=o.distance-s.distance;if(z>85||o.collected||o.distance<begin||o.distance>=end)continue;float x=o.lane*1.65f;
  if(!visible_box({o.lane==2?0:x,1.f,z},{o.lane==2?3.1f:1.3f,2.3f,2.5f})){culled_objects++;continue;}
  if(z<14.f&&z>-3.f){
   if(o.kind==Kind::Rock)effect(Effect::Shadow,{x+.12f,.02f,z},2.27f,.91f,0x111d22);
   if(o.kind==Kind::Root)for(const auto& part:track::trunk)
    effect(Effect::Shadow,{part.x*.77f,.025f,z+part.z},2.15f,.53f,0x142026);
   if(o.kind==Kind::Gate)for(int side:{-1,1})effect(Effect::Shadow,{side*2.44f,.02f,z},1.2f,.48f,0x101c26);
  }
  if(o.kind==Kind::Rock){
   const float left=x-track::rock_half_width,right=x+track::rock_half_width;
   const float front=z-track::rock_half_depth,back=z+track::rock_half_depth;
   V3 low_left{left,0,front},low_right{right,0,front},high_left{left,.93f,front+.08f},high_right{right,.72f,front};
   V3 ridge_left{x-.41f,track::rock_height,z-.08f},ridge_right{x+.19f,1.12f,z-.19f};
   V3 rear_left{left,.74f,back},rear_right{right,.87f,back};
   face(low_left,low_right,high_right,high_left,0x766451,.87f,6);
   face(high_left,high_right,ridge_right,ridge_left,0xc3ad87,1.23f,6);
   face(ridge_left,ridge_right,rear_right,rear_left,0x96876b,1.04f,6);
   face(high_left,ridge_left,rear_left,rear_left,0x958661,1.09f,6);
   face(high_right,rear_right,ridge_right,ridge_right,0x645640,.68f,6);
   if(camera_x<left)face({left,0,back},low_left,high_left,rear_left,0x998561,1.03f,6);
   if(camera_x>right)face(low_right,{right,0,back},rear_right,high_right,0x534c3b,.67f,6);
   if(camera_z>back)face({right,0,back},{left,0,back},rear_left,rear_right,0x605848,.79f,6);
  }
  if(o.kind==Kind::Root)fallen_tree(z);
  if(o.kind==Kind::Gate){
   for(int side:{-1,1})box(side*2.5f,0,z,.4f,2.9f,.5f,0x68694f,10);
   // Texture the beam itself so its relief never competes with the surface depth.
   box(0,track::gate_under,z,5.4f,.74f,.6f,0x99794d,11);
   face({-2.7f,1.08f,z+.3f},{2.7f,1.08f,z+.3f},{2.7f,1.08f,z-.3f},{-2.7f,1.08f,z-.3f},0x917854,.75f,11);
   face({-.27f,1.17f,z-.335f},{.27f,1.17f,z-.335f},{.27f,1.71f,z-.335f},{-.27f,1.71f,z-.335f},0xd4b878,1.12f,15);
   box(0,1.82f,z,5.56f,.10f,.66f,0xb5945f);
  }
  if(o.kind==Kind::Magnet||o.kind==Kind::Shield){
   bool shield=o.kind==Kind::Shield;
   float y=1.2f+sinf(s.elapsed*3.4f)*.12f,w=.38f;
   float yaw=.32f*sinf(s.elapsed*2.5f);
   if(z<19.f){
    const uint32_t tint=shield?0x45ffe1:0xff7733;
    const float pulse=1.24f+.09f*std::sin(s.elapsed*4.2f);
    effect(Effect::Glow,{x,y,z},1.96f,1.96f,tint);
    effect(Effect::Shell,{x,y,z},pulse,pulse,tint);
    if(z<9.f&&on_bridge(s,x,o.distance))effect(Effect::Glow,{x,.04f,z},1.25f,.37f,tint);
   }
   token({x,y,z},w,w,yaw,shield?13:14,shield?0x75ccb9:0xd7a463);
   if(z>19.f)continue;
   float phase=s.elapsed*2.f;
   for(int j=0;j<3;++j,phase+=2.0944f){
    float px=x+.47f*cosf(phase),py=y+.43f*sinf(phase),r=.043f;
    if(effects_loaded)effect(Effect::Spark,{px,py,z-.1f},.17f,.27f,shield?0xb6fff7:0xffdb87);
    else face({px-r,py,z-.1f},{px,py+r,z-.1f},{px+r,py,z-.1f},{px,py-r,z-.1f},shield?0xa2e9cf:0xffdb87);
   }
  }
 }
 mesh_layer=0;
}

void Renderer::runner_effects(const State& state){
 if(state.mode!=Mode::Running&&state.mode!=Mode::Paused)return;
 const float clock=state.elapsed,waist=state.jump+.93f-.46f*state.pose_slide;
 auto local=[&](float across,float up,float forward){
  return V3{runner_x+across*view_cos+forward*view_sin,waist+up,runner_z-across*view_sin+forward*view_cos};
 };
 auto spark=[&](V3 point,float size,uint32_t color){
  if(effects_loaded){effect(Effect::Spark,point,size,size*1.4f,color);return;}
  const V3 side{view_cos*size*.21f,0,-view_sin*size*.21f},up{0,size*.36f,0};
  face(sub(point,side),add(point,up),add(point,side),sub(point,up),color);
 };
 mesh_layer=2;
 const bool ornate=effects_loaded&&hud_skin_loaded;
 if(state.shield>0){
  const float pulse=.06f*std::sin(clock*(state.shield<2?11.f:4.f));
  const float wide=2.23f+pulse,tall=2.65f-state.pose_slide*1.07f+pulse;
  effect(ornate?Effect::Ward:Effect::Shell,local(0,0,0),wide,tall,0x64ffeb);
  if(state.jump<.35f&&on_bridge(state,runner_x,travel+runner_z))
   effect(Effect::Glow,{runner_x,.04f,runner_z},wide,.53f,0x14eac8);
  const float phase=clock*1.9f,cosine=std::cos(phase),sine=std::sin(phase);
  auto orbit=[&](int index){
   const auto& ray=actor_ring12[index%12];
   const float across=ray.x*cosine-ray.z*sine,up=ray.x*sine+ray.z*cosine;
   return local(.415f*wide*across,.425f*tall*up,0);
  };
  for(int index=0;index<12;index+=3){
   const V3 head=orbit(index);
   if(!effects_loaded){
    const V3 bend=orbit(index+1),tail=orbit(index+2);
    face(head,bend,add(bend,{0,.044f,0}),add(head,{0,.08f,0}),0x99fff1);
    face(bend,tail,tail,add(bend,{0,.044f,0}),0x45d9d0);
   }else if(!quality)effect(Effect::Glow,head,.51f,.51f,0x3cfde6);
   spark(head,index%2?.36f:.46f,0xf5ffde);
  }
 }
 if(state.magnet>0&&state.rush<=0){
  const float span=1.55f+.09f*std::sin(clock*5.f),rise=.93f-.33f*state.pose_slide;
  if(ornate)effect(Effect::Flux,local(0,0,0),2*span,2*rise,0xff7846);
  for(int index=0;index<(quality?2:3);++index){
   const float phase=clock*1.2f+index*(quality?.5f:1.f/3),age=phase-std::floor(phase);
   const float angle=(age-.5f)*PI,along=std::sin(angle),outward=std::cos(angle);
   for(float side:{-1.f,1.f}){
    const float across=side*span*(.22f+.65f*outward),up=side*rise*.78f*along;
    const V3 head=local(across,up,0);
    if(!ornate){
     const V3 tail=local(across+side*.33f*along,up-side*.26f*outward,0);
     face(head,add(head,{0,.07f,0}),tail,tail,0xff8146);
    }else if(!quality)effect(Effect::Glow,head,.46f,.46f,0xff9142);
    spark(head,.21f+.23f*outward,0xffef97);
   }
  }
 }
 if(state.rush>0){
  const float beat=std::sin(clock*8.f),flare=motion::smooth(6.55f,7.f,state.rush);
  const float span=3.5f+.17f*beat+.55f*flare;
  effect(Effect::Glow,local(0,-.15f,.25f),span*.84f,2.4f,0xff7918);
  if(ornate){
   const float lift=2.1f+.33f*beat,center=-.05f+.08f*beat;
   effect(Effect::Wake,local(0,center,.1f),span,lift,0xffce56);
   for(float side:{-1.f,1.f})spark(local(side*.43f*span,center+.37f*lift,.1f),.37f+.09f*beat,0xfff7ab);
  }
  for(int index=0;index<(quality?4:8);++index){
   const float phase=clock*1.86f+index*.381f,age=phase-std::floor(phase);
   const float side=index&1?1.f:-1.f,across=side*(.39f+age*.68f+.11f*(index%3));
   const float rise=.15f-(index%4)*.13f-.42f*age;
   const V3 head=local(across,rise,-age*1.38f);
   const float size=.46f*(1-age);
   if(effects_loaded){
    effect(Effect::Flare,head,size*.6f,size*1.9f,0xff9138);
   }else{
    const V3 tail=local(across+side*.25f,rise-.19f,-.65f-age*1.5f);
    const V3 edge{view_cos*size*.13f,0,-view_sin*size*.13f};
    face(sub(head,edge),add(head,edge),tail,tail,index%3?0xffdc65:0xff8834);
   }
   spark(head,size,0xfff9bc);
  }
 }
 const float pickup_age=(state.distance-(state.next_coin-coin_spacing))/state.speed;
 if((state.recent_coins&1)&&pickup_age>=0&&pickup_age<.24f){
  const float age=pickup_age/.24f;
  for(int index=0;index<4;++index){
   const V3 ray=actor_ring12[index*3+1];
   spark(local(ray.x*(.43f+.39f*age),ray.z*.32f+.55f*age,-.35f),.37f*(1-age),index&1?0xfff9bd:0xffbc44);
  }
 }
 const bool seal=state.feedback==Feedback::Seal||state.feedback==Feedback::SealSet;
 const bool release=state.feedback==Feedback::Shield||state.feedback==Feedback::Rescue;
 const float duration=state.feedback==Feedback::SealSet?2.f:state.feedback==Feedback::Rescue?1.6f:1.15f;
 const bool burst=(seal||release)&&state.feedback_t>duration-.52f;
 const bool ignite=!burst&&state.rush>6.55f;
 const float age=burst?(duration-state.feedback_t)/.52f:ignite?(7.f-state.rush)/.45f:(12.f-std::max(state.shield,state.magnet))/.45f;
 if(age>=0&&age<1){
  const uint32_t tint=ignite||(burst&&seal)?0xffdf70:(burst||state.shield>=state.magnet)?0x72fff3:0xff9656;
  const float radius=.36f+.97f*age;
  effect(Effect::Ripple,local(0,.14f,0),radius*2.1f,radius*1.92f,tint);
  for(int index=0;index<12;index+=quality?2:1){
   const auto& ray=actor_ring12[index];
   spark(local(ray.x*radius,ray.z*radius+.24f,-.28f),.42f*(1-age),tint);
  }
 }
 mesh_layer=0;
}

void Renderer::loading_logo(pxa::game::Frame& frame){
 drawing_ui=false;
 frame.clear({rgb(0x041b19)});
 const int center_x=width/2,center_y=height/2;
 const int unit=std::clamp(std::min(width,height)/200,1,2);
 if(sanctum_loaded&&(!rich_art||art_scale==1||!direct_hud)){
  const int half_height=std::min({32,width/6,height/4});
  artwork(frame,10,{float(center_x-3*half_height),float(center_y-half_height),float(6*half_height),float(2*half_height)},{0,192,192,64},true);
 }else{
  text(frame,"遗迹疾奔",center_x,center_y-24,2,GOLD,true);
  text(frame,"R E L I C   R U N",center_x,center_y+12,1,IVORY,true);
 }
 const int baseline=center_y+std::min(height/3,32+12*unit);
 auto diamond=[&](int offset,int radius,uint32_t color){
  const auto middle=int16_t((center_x+offset*unit)*16),level=int16_t(baseline*16);
  const int extent=radius*unit*16;
  frame.quad({middle,int16_t(level-extent),int16_t(middle+extent),level,middle,int16_t(level+extent),int16_t(middle-extent),level},{rgb(color)});
 };
 for(int side:{-1,1}){
  rect(frame,center_x+(side<0?-42:13)*unit,baseline,29*unit,1,0x84633a);
  diamond(side*9,2,0xc28c42);
 }
 diamond(0,4,GOLD);diamond(0,2,0x2ca780);
}
void Renderer::render(pxa::game::Frame& f,const State& s,const Save& save){
 hud_label_index=0;drawing_ui=false;count=0;mesh_layer=0;theme=biome_at(s.distance);roll=s.turn_lean*.038f;
 const bool captured=s.mode==Mode::Dead&&s.failure==Failure::Caught;
 const float orbit=captured?.84f*motion::smooth(0,.65f,s.death_t):0;
 view_cos=cosf(s.road_yaw+orbit);view_sin=sinf(s.road_yaw+orbit);
 // Orbit the runner, keeping the character in frame through the ninety-degree bend.
 const float portrait=std::clamp((float(height)/width-1.f)*1.4f,0.f,1.f);
 const float drop=falling(s)?std::max(0.f,s.death_t-(s.failure==Failure::MissedTurn?.32f:0.f)):0.f;
 const float follow_drop=motion::smooth(0,.9f,drop);
 const float camera_back=5.45f-1.10f*portrait-follow_drop*2.0f;
 camera_pitch_sin=.245f;camera_pitch_cos=.969523f;
 if(follow_drop>0){
  const float pitch=.2475f+follow_drop*.52f;camera_pitch_sin=std::sin(pitch);camera_pitch_cos=std::cos(pitch);
 }
 camera_height=3.50f+.72f*portrait-follow_drop*1.45f;
 float follow_lane=s.camera_lane*.48f+s.turn_lean*.08f;
 camera_x=view_cos*follow_lane-view_sin*camera_back;
 camera_z=-view_sin*follow_lane-view_cos*camera_back;
 float drift=falling(s)?(s.failure==Failure::MissedTurn?std::min(4.1f,s.speed*s.death_t):std::min(.83f,1.1f*s.death_t)):0.f;
 if(s.mode==Mode::Dead&&s.failure==Failure::Trip)drift=1.38f*motion::smooth(.08f,.72f,s.death_t);
 runner_x=view_cos*s.lane_x+view_sin*drift;
 runner_z=-view_sin*s.lane_x+view_cos*drift;
 if(captured){
  runner_x=cosf(s.road_yaw)*s.lane_x;runner_z=-sinf(s.road_yaw)*s.lane_x;
  camera_x+=(cosf(s.road_yaw)-view_cos)*follow_lane;
  camera_z+=(view_sin-sinf(s.road_yaw))*follow_lane;
  roll+=.026f*std::sin(s.death_t*43.f)*std::max(0.f,1-s.death_t/.26f);
 }
 focal=std::min(width,height)*(.96f+.22f*portrait);screen_y=height*(.34f+.17f*portrait);
 bob=.14f*s.jump-.09f*s.pose_slide;
 culled_objects=0;update_view_planes();
 fog_color=materials::mist[theme];
 travel=s.distance;
 uint32_t sky=theme==1?0xd5a47f:theme==2?0x1b3545:0xa8bda0;
 uint32_t river=materials::river[theme];
 if(covered_title(s)){
  loading_logo(f);
 }else if(s.mode==Mode::Title&&sanctum_loaded){
  const float scale=192.f/std::max(width,height),sw=width*scale,sh=height*scale;
  f.clear({rgb(0x031b19)});
  artwork(f,10,{0,0,float(width),float(height)},{(192-sw)/2,(192-sh)/2,sw,sh});
  if(!title_logo){
   const auto layout=this->layout();
   if(!layout.wide_title){
    const auto b=layout.title_logo;
    const float h=std::min(b.h,63*layout.u),w=3*h;
    if(h>0)artwork(f,10,{b.cx()-w*.5f,b.cy()-h*.5f,w,h},{0,192,192,64},true);
   }
  }
 }else{
 f.clear({rgb(s.mode==Mode::Roster?0x1b312d:river)});
 if(s.mode==Mode::Roster){
  if(gallery_loaded){
   // Keep the dais centered under the model in both portrait and landscape.
   artwork(f,11,{0,0,float(width),float(height)},gallery_crop(width,height));
  }else{
   const float stage=std::min(float(width),1.35f*height);
   auto disc=[&](float level,float radius,uint32_t color){
    for(unsigned band=0;band<4;++band){
     const auto point=[&](unsigned vertex,unsigned axis){
      const float center=axis?height*level:width*.5f;
      return int16_t(16*(center+stage*radius*ring[8][vertex%8][axis]*(axis?.115f:1.f)));
     };
     const unsigned start=band*2;
     f.quad({int16_t(width*8),int16_t(height*level*16),point(start,0),point(start,1),point(start+1,0),point(start+1,1),point(start+2,0),point(start+2,1)},{rgb(color)});
    }
   };
   rect(f,0,height*.68f,width,height*.32f,0x112621);
   disc(.744f,.41f,0x433e2a);disc(.717f,.41f,0xbd9654);disc(.717f,.38f,0x706440);disc(.705f,.17f,0x373724);
  }
  view_cos=1;view_sin=0;camera_x=0;camera_z=-2.85f;camera_height=1.48f;
  runner_x=runner_z=bob=roll=0;focal=std::min(.74f*height,1.28f*width);screen_y=height*.512f;
  runner(s);
 }else{
 if(scenery_palette&&paving_loaded[theme])skybox(f,s.heading*motion::pi*.5f+s.road_yaw+orbit);
 else {
 for(int i=0;i<8;i++){uint32_t c=lit(sky,.78f+i*.025f,0);rect(f,0,i*height*.07f,width,height*.072f,c);}
 if(theme!=2){float sx=width*.77f,sy=height*.17f,r=height*.055f;
  for(int i=0;i<8;i++){int j=(i+1)%8;
   f.quad({int16_t(sx*16),int16_t(sy*16),int16_t((sx+ring[8][i][0]*r)*16),int16_t((sy+ring[8][i][1]*r)*16),int16_t((sx+ring[8][j][0]*r)*16),int16_t((sy+ring[8][j][1]*r)*16),int16_t(sx*16),int16_t(sy*16)}, {rgb(theme==1?0xffdf9e:0xe2dfb0)});
  }
 }
 // Broad layered ridges give the skyline depth without repeated triangular peaks.
 for(int layer=0;layer<3;layer++)for(int i=0;i<10;i++){
  float x0=i*width/10.f,x1=(i+1)*width/10.f;
  uint32_t c=theme==2?(layer==0?0x314c5b:layer==1?0x294650:0x233f49):(layer==0?0x91ac95:layer==1?0x698f77:0x416e59);
  f.quad({int16_t(x0*16),int16_t(height*ridge_y[layer][i]*16),int16_t(x1*16),int16_t(height*ridge_y[layer][i+1]*16),int16_t(x1*16),int16_t(height*.56f*16),int16_t(x0*16),int16_t(height*.56f*16)},{rgb(lit(c,1.f,.60f))});
 }
 }
 if(falling(s)&&drop>.04f&&drop<.88f){
  // Pebbles dislodged at the lip keep a depth cue as the camera pitches down.
  for(int i=0;i<4;++i){
   float age=std::max(0.f,drop-.04f*i),side=(i&1)?1.f:-1.f;
   float x=runner_x+side*(.2f+.65f*age),y=.08f+.45f*age-6.0f*age*age;
   float z=runner_z+.15f*i,r=.055f+.008f*i;
   face({x-r,y,z},{x,y+r,z+.02f},{x+r,y-.025f,z},{x,y-r,z-.05f},i%2?0x958969:0xb7a486);
  }
 }
 runner(s);
 if((s.mode==Mode::Running&&(s.elapsed<2.25f||s.hunt!=Hunt::Away))||
    (s.mode==Mode::Paused&&s.hunt!=Hunt::Away)||(s.mode==Mode::Dead&&s.failure==Failure::Caught)){
  mesh_layer=2;monster(s);
 }
 // Draw both arms using the same scenery, clipped to their track intervals.
 // Changing heading at the apex changes coordinates, not the road or its props.
 const float cx=camera_x,cz=camera_z,cs=view_cos,sn=view_sin,px=runner_x,pz=runner_z;
 auto view_on_arm=[&](int direction,float junction){
  const float j=junction-travel;
  camera_x=direction*(j-cz);camera_z=j+direction*cx;
  runner_x=direction*(j-pz);runner_z=j+direction*px;
  view_cos=direction*sn;view_sin=-direction*cs;update_view_planes();
 };
 auto restore_view=[&]{
  camera_x=cx;camera_z=cz;view_cos=cs;view_sin=sn;runner_x=px;runner_z=pz;update_view_planes();
 };
 const float start=s.next_turn-section_length;
 if(s.previous_turn&&travel-start<28.f){
  view_on_arm(-s.previous_turn,start);
  road_segment(s,start-section_length,start,s.previous_turn);
  restore_view();
 }
 road_segment(s,s.previous_turn?start:-10000.f,s.next_turn,s.turn_direction);
 if(s.next_turn-travel<86.f){
  view_on_arm(s.turn_direction,s.next_turn);
  road_segment(s,s.next_turn,s.next_turn+section_length,0);
  restore_view();
 }
 mesh_layer=0;
 runner_effects(s);
 if(effects_loaded&&(!quality||!compact_view())){
  const int first=int(travel*.5f);
  constexpr uint32_t motes[]={0xffe58a,0xff9a43,0x84f6ff};
  for(int index=quality?first+(3-first%3)%3:first;index<first+10;index+=quality?3:1){
   const float depth=index*2.f-travel;
   const float phase=time*1.7f+float(index%37)*2.4f;
   const float pulse=std::sin(phase),span=(.20f+.061f*pulse)*motion::smooth(18,11,depth)*motion::smooth(-2,2,depth);
   const float side=index%2?1.f:-1.f;
   const V3 point={side*(2.35f+.43f*(index%4)+.26f*std::cos(phase)),.72f+.44f*(index%5)+.24f*pulse,depth};
   effect(Effect::Flare,point,span,span,motes[theme],5);
  }
 }
 }
 peak_faces=std::max(peak_faces,count);
 // Sort compact indices, not the full vertex/UV payload. Depth-tested
 // actor/hazard faces need no painter sorting at all.
 const auto packet_cost=[&](const Face& item){
  if(item.material==effect_material)return 28u;
  if(depth&&(item.layer==1||item.layer==2))return 60u;
  return item.material>=0?56u:24u;
 };
 constexpr unsigned pass_for_layer[]={1,3,3,2,0,1};
 int sizes[4]{};
 size_t estimate=f.bytes_used()+2048;
 for(int index=0;index<count;++index){
  ++sizes[pass_for_layer[faces[index].layer]];
  estimate+=packet_cost(faces[index]);
 }
 const int terrain_end=sizes[0],world_end=terrain_end+sizes[1],shadow_end=world_end+sizes[2];
 int offsets[]={0,terrain_end,world_end,shadow_end};
 for(int index=0;index<count;++index)draw_order[offsets[pass_for_layer[faces[index].layer]]++]=uint16_t(index);
 auto farther=[&](uint16_t a,uint16_t b){return faces[a].depth>faces[b].depth;};
 std::sort(draw_order,draw_order+terrain_end,farther);
 std::sort(draw_order+terrain_end,draw_order+world_end,farther);
 if(!depth)std::sort(draw_order+shadow_end,draw_order+count,farther);
 // Preserve the HUD and gameplay geometry on unusually dense turns.
 // The painter pass already orders optional scenery from far to near.
 // Paving is drawn before the character. Average-Z painter order can place
 // a foreground ground tile over the feet even though the feet are above it.
 // The small character/obstacle pass shares real per-pixel camera depth.
 for(int i=0;i<count;i++){
  const auto &face=faces[draw_order[i]];int pass=i<world_end?0:i<shadow_end?1:2;
  if(face.layer==5&&estimate>pxa::game::limits::draw_list_bytes){
   estimate-=packet_cost(face);
   continue;
  }
  if(face.material==effect_material){
   draw_effect(f,Effect(face.palette),{face.xy[0],face.xy[1],uint16_t(face.xy[2]),uint16_t(face.xy[3])},face.color,hud_skin_scale);
   continue;
  }
  if(face.material==stride_material){
   std::array<pxa::game::Vertex,4> card{};
   for(int corner=0;corner<4;++corner){
    card[corner]={face.xy[corner*2],face.xy[corner*2+1],face.uv[corner*2],face.uv[corner*2+1],face.light,face.depths[corner]};
   }
   pxa::game::PolygonOptions options;options.painter=options.affine_uv=options.transparent_index0=true;
   if(depth)f.textured_depth_polygon({stride_slot},card,options);
   else f.textured_quad({stride_slot},card,options);
   continue;
  }
  if(depth&&pass==2){
   std::array<pxa::game::Vertex,4> v{};
   for(int j=0;j<4;j++){auto&q=v[j];q.x_q4=face.xy[j*2];q.y_q4=face.xy[j*2+1];q.depth_q8=face.depths[j];
    if(face.material==-2){q.u_q4=int16_t((face.palette-208)*16);q.light=face.shades[j];}
    else if(face.material>=0){q.u_q4=face.uv[j*2];q.v_q4=face.uv[j*2+1];q.light=face.material>=actor_material?face.shades[j]:face.light;}}
   if(face.material>=0||face.material==-2){pxa::game::PolygonOptions opts;opts.affine_uv=true;opts.lit_palette=true;
    f.textured_depth_polygon({uint8_t(face.material==guardian_material?12:face.material==-2?4:face.material>=actor_material?skin_slots[runner_skin]:face.material>=12?8:2)},v,opts);
   }else f.solid_depth_polygon(v,{face.color});
   continue;
  }
  if(face.material==-2){
   float light=.36f+.105f*(face.shades[0]+face.shades[1]+face.shades[2]+face.shades[3])*.25f;
   f.quad(face.xy,{rgb(lit(actor_colors[face.palette-208],light,0))});continue;
  }
  if(face.material<0){f.quad(face.xy,{face.color});continue;}
  const bool deck=face.material>=24&&face.material<30;
  std::array<pxa::game::Vertex,4> v{};for(int j=0;j<4;j++){v[j].x_q4=face.xy[j*2];v[j].y_q4=face.xy[j*2+1];v[j].u_q4=face.uv[j*2];v[j].v_q4=face.uv[j*2+1];v[j].light=deck?face.shades[j]:face.light;v[j].depth_q8=0;}
  pxa::game::PolygonOptions opts;opts.painter=true;opts.affine_uv=true;
  opts.transparent_index0=face.material==8||face.material==16||face.material==17||(face.material>=20&&face.material<24)||(face.material>=30&&face.material<river_material)||face.material==sign_material||face.material==inlay_material;
  const int slot=face.material==guardian_material?12:face.material>=actor_material?skin_slots[runner_skin]:
                 face.material>=sign_material?2:face.material==river_material?5+theme:face.material>=30?8:
                 deck?5+(face.material-24)/2:face.material>=16?9:face.material>=12?8:2;
  f.textured_quad({uint8_t(slot)},v,opts);
 }
 }

#include "game_ui.inc"
}
}
