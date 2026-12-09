// SPDX-License-Identifier: MIT
#include "sky_data.hpp"
#include "renderer.hpp"
#include "guardian_data.hpp"
#include "track_geometry.hpp"
#include "player_animation.hpp"
#include "font_data.hpp"
#include "material_data.hpp"
#include <pxa/game_upload.hpp>
#include <pxa/canvas_geometry.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
namespace relic {
namespace {
constexpr int actor_material=40;
constexpr int guardian_material=56;
constexpr float PI=3.14159265f;
constexpr float ring[9][8][2]={{{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f}},{{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f}},{{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f}},{{1.00000000f,0.00000000f},{-0.50000000f,0.86602540f},{-0.50000000f,-0.86602540f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f}},{{1.00000000f,0.00000000f},{0.00000000f,1.00000000f},{-1.00000000f,0.00000000f},{-0.00000000f,-1.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f}},{{1.00000000f,0.00000000f},{0.30901699f,0.95105652f},{-0.80901699f,0.58778525f},{-0.80901699f,-0.58778525f},{0.30901699f,-0.95105652f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f}},{{1.00000000f,0.00000000f},{0.50000000f,0.86602540f},{-0.50000000f,0.86602540f},{-1.00000000f,0.00000000f},{-0.50000000f,-0.86602540f},{0.50000000f,-0.86602540f},{0.00000000f,0.00000000f},{0.00000000f,0.00000000f}},{{1.00000000f,0.00000000f},{0.62348980f,0.78183148f},{-0.22252093f,0.97492791f},{-0.90096887f,0.43388374f},{-0.90096887f,-0.43388374f},{-0.22252093f,-0.97492791f},{0.62348980f,-0.78183148f},{0.00000000f,0.00000000f}},{{1.00000000f,0.00000000f},{0.70710678f,0.70710678f},{0.00000000f,1.00000000f},{-0.70710678f,0.70710678f},{-1.00000000f,0.00000000f},{-0.70710678f,-0.70710678f},{-0.00000000f,-1.00000000f},{0.70710678f,-0.70710678f}}};
// Dedicated smooth-light palette, outside the material atlas indices.
using materials::actor_colors;
constexpr V3 actor_ring12[12]={{1,0,0},{.8660254f,0,.5f},{.5f,0,.8660254f},{0,0,1},{-.5f,0,.8660254f},{-.8660254f,0,.5f},{-1,0,0},{-.8660254f,0,-.5f},{-.5f,0,-.8660254f},{0,0,-1},{.5f,0,-.8660254f},{.8660254f,0,-.5f}};
constexpr float ridge_y[3][11]={{0.36000000f,0.31949747f,0.32296910f,0.34738321f,0.35330489f,0.35539341f,0.38308702f,0.41022037f,0.39175264f,0.34494339f,0.32530029f},{0.34674606f,0.34131518f,0.37232507f,0.39132600f,0.39066246f,0.40469304f,0.43035473f,0.42203213f,0.37535777f,0.34465797f,0.35723324f},{0.36264757f,0.39421442f,0.42632144f,0.42867211f,0.42949762f,0.44775623f,0.44826090f,0.40766459f,0.36839069f,0.37532064f,0.40560126f}};
constexpr float arch_ring[7][2]={{1,0},{.8660254f,.5f},{.5f,.8660254f},{0,1},{-.5f,.8660254f},{-.8660254f,.5f},{-1,0}};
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
uint32_t nextchar(const char*& p){uint32_t c=uint8_t(*p++);if(c<128)return c;int n=c<224?1:c<240?2:3;c&=n==1?31:n==2?15:7;while(n--&&*p)c=(c<<6)|(uint8_t(*p++)&63);return c;}
int glyph(uint32_t c){if(c>=32&&c<127)return int(c)-32;auto end=std::end(font::codes);auto it=std::lower_bound(std::begin(font::codes)+95,end,c);return it!=end&&*it==c?int(it-font::codes):0;}
}
namespace {
uint16_t staging[32778];
auto upload_buffer(){return std::as_writable_bytes(std::span{staging});}
static bool upload_packed(pxa::game::Upload& u,uint8_t slot,uint16_t w,uint16_t h,std::span<const uint8_t> block,uint16_t padded_height=0,bool halve=false){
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
  if(halve){
   const int small_w=w/2,small_h=h/2;
   for(int y=0;y<small_h;++y)for(int x=0;x<small_w;++x)dest[y*small_w+x]=dest[(2*y)*w+2*x];
   return bool(u.texture({slot},small_w,small_h,dest.first(small_w*small_h)));
  }
  if(padded_height>h){
   // The Host has an unrolled sampler for power-of-two atlases. UVs stay
   // inside the original artwork. Small Hosts can still bind the tight atlas.
   auto padded=std::span{scratch}.subspan(pxa::game::Upload::header_bytes,size_t(w)*padded_height);
   std::memset(padded.data()+out,0,padded.size()-out);
   if(u.texture({slot},w,padded_height,padded))return true;
  }
  return bool(u.texture({slot},w,h,dest));
}
}
bool Renderer::set_runner_skin(pxa::game::Renderer& target,unsigned id){
 if(id>=runner_count)return false;
 if(!textures){runner_skin=id;return true;}
 constexpr std::span<const uint8_t> skins[]={materials::actor_scout,materials::actor_ranger,materials::actor_diver};
 static_assert(std::size(skins)==runner_count);
 // Slot 4 always holds the equipped skin at renderer creation. Allocate the
 // other two before loading the scene art; switching then only changes a slot.
 if(!skin_resident[id]){
  pxa::game::Upload upload(target,upload_buffer());
  if(!upload_packed(upload,skin_slots[id],128,128,skins[id]))return false;
  skin_resident[id]=true;
 }
 runner_skin=id;actor_textures=true;return true;
}
bool Renderer::upload(pxa::game::Renderer& target){
 auto scratch=upload_buffer();
 constexpr unsigned levels=8+3*4*9+1;
 constexpr unsigned art_rows=5;
 auto colors=std::span{staging}.subspan(pxa::game::Upload::header_bytes/2,(levels+art_rows)*256);
 for(unsigned row=0;row<levels;++row){
  const bool haze=row>=8&&row+1<levels;
  const unsigned bank=haze?row-8:0;
  const float shade=haze?.36f+((bank/9%4)*2+.5f)*.105f:row<8?.36f+row*.105f:1.f;
  const float amount=haze?(bank%9+1)*.10f:0.f;
  const uint16_t mist=rgb(materials::mist[bank/36]);
  for(unsigned i=0;i<256;++i){
   const uint16_t c=i>=208&&i<224?rgb(actor_colors[i-208]):materials::palette[i];
   auto channel=[&](int shift,int mask){
    float v=std::min(float(mask),float((c>>shift)&mask)*shade);
    return int(v+amount*(((mist>>shift)&mask)-v));
   };
   colors[row*256+i]=uint16_t(channel(11,31)<<11|channel(5,63)<<5|channel(0,31));
  }
 }
 pxa::game::Upload u(target,scratch);text_alpha=target.supports(pxa::game::RenderCapability::sprite_texel_alpha);
 textures=target.supports(pxa::game::RenderCapability::painter_polygon)&&target.supports(pxa::game::RenderCapability::textured_quad);
 const uint16_t* palettes[]={scenery::interface_art_palette,scenery::day_palette,scenery::dusk_palette,scenery::night_palette,scenery::gallery_palette};
 for(unsigned i=0;i<art_rows;++i)std::copy_n(palettes[i],256,colors.begin()+(levels+i)*256);
 scenery_palette=bool(u.palette(colors,levels+art_rows));
 mist_palette=scenery_palette||bool(u.palette(colors.first(levels*256),levels));
 if((!mist_palette&&!u.palette(colors.first(8*256),8))||!upload_packed(u,0,256,256,font::atlas)||!upload_packed(u,1,128,156,font::title_atlas))return false;
 tree_textures=textures&&upload_packed(u,9,256,96,materials::treetops,128);
 prop_textures=textures&&upload_packed(u,8,256,128,materials::props);
 if(textures&&!upload_packed(u,2,256,256,materials::atlas))textures=false;
 depth=depth&&target.supports(pxa::game::RenderCapability::painter_depth)&&target.supports(pxa::game::RenderCapability::lit_palette_depth);
 const uint8_t actor_texels[16]={208,209,210,211,212,213,214,215,216,217,218,219,220,221,222,223};
 const unsigned selected=runner_skin;
 uint8_t spare=13;
 for(unsigned i=0;i<runner_count;++i){skin_slots[i]=i==selected?4:spare++;skin_resident[i]=false;}
 actor_textures=textures&&set_runner_skin(target,selected);
 if(actor_textures){
  for(unsigned i=0;i<runner_count;++i)if(i!=selected)set_runner_skin(target,i);
  runner_skin=selected;
 }
 guardian_texture=textures&&upload_packed(u,12,64,64,guardian::atlas);
 if(depth&&!actor_textures&&!u.texture({4},16,1,std::as_bytes(std::span{actor_texels})))depth=false;
 if constexpr(font::extra_height>0)if(!upload_packed(u,3,256,font::extra_height,font::atlas_extra))return false;
 constexpr std::span<const uint8_t> themes[]={scenery::day,scenery::dusk,scenery::night};
 for(unsigned i=0;i<3;++i)paving_loaded[i]=textures&&upload_packed(u,5+i,256,256,themes[i]);
 rich_art=textures&&scenery_palette&&upload_packed(u,10,256,256,scenery::interface_art);
 art_scale=1;
 if(!rich_art&&textures&&scenery_palette){
  rich_art=upload_packed(u,10,256,256,scenery::interface_art,0,true);art_scale=.5f;
 }
 sanctum_loaded=rich_art||(textures&&upload_packed(u,10,192,256,materials::sanctum));
 gallery_loaded=textures&&scenery_palette&&upload_packed(u,11,192,160,scenery::gallery);
 gallery_scale=1;
 if(!gallery_loaded&&textures&&scenery_palette){
  gallery_loaded=upload_packed(u,11,192,160,scenery::gallery,0,true);gallery_scale=.5f;
 }
 return true;
}
void Renderer::artwork(pxa::game::Frame& f,uint8_t slot,UiRect b,UiRect src,bool cutout){
 const float scale=slot==10&&rich_art?art_scale:slot==11?gallery_scale:1.f;
 src={src.x*scale,src.y*scale,src.w*scale,src.h*scale};
 std::array<pxa::game::Vertex,4> vertices{};
 for(int i=0;i<4;++i){
  bool right=i==1||i==2,lower=i>=2;auto& v=vertices[i];
  v.x_q4=int16_t((b.x+(right?b.w:0))*16);v.y_q4=int16_t((b.y+(lower?b.h:0))*16);
  v.u_q4=int16_t((src.x+(right?src.w-1:0))*16);v.v_q4=int16_t((src.y+(lower?src.h-1:0))*16);
  v.light=slot==11?121:slot==10&&rich_art?117:mist_palette?116:7;
 }
 pxa::game::PolygonOptions opts;opts.painter=true;opts.affine_uv=true;opts.transparent_index0=cutout;
 f.textured_quad({slot},vertices,opts);
}
// Draw the visible side faces of a distant cube before the road. Split at
// each cube corner so filtering never reads the adjacent face in the atlas.
void Renderer::skybox(pxa::game::Frame& frame,float heading){
 constexpr float quarter=motion::pi*.5f;
 const float half_fov=std::atan(width*.5f/focal);
 const float left=heading-half_fov, right=heading+half_fov;
 const int first=int(std::floor(left/quarter+.5f));
 const int last=int(std::floor(right/quarter+.5f));
 for(int side=first;side<=last;++side){
  const int face=(side%4+4)%4;
  const float axis=side*quarter;
  float begin=std::max(left,axis-quarter*.5f),end=std::min(right,axis+quarter*.5f);
  if(end<=begin)continue;
  std::array<pxa::game::Vertex,4> vertices{};
  for(int edge=0;edge<2;++edge){
   float ray=edge?end:begin;
   float x=width*.5f+focal*std::tan(ray-heading);
   float bank=-(x-width*.5f)*roll-(camera_pitch_sin/camera_pitch_cos-.245f/.969523f)*focal;
   float across=(1+std::clamp(std::tan(ray-axis),-1.f,1.f))*.5f;
   int16_t u=int16_t((face%2*128+127.f*across)*16);
   auto& top=vertices[edge];auto& bottom=vertices[3-edge];
   top.x_q4=bottom.x_q4=int16_t(std::lround(x*16));
   top.y_q4=int16_t((-height*.07f+bank)*16);
   bottom.y_q4=int16_t((screen_y-focal*.10f+bank)*16);
   top.u_q4=bottom.u_q4=u;
   top.v_q4=int16_t((face/2*80)*16);
   bottom.v_q4=top.v_q4+79*16;
   top.light=bottom.light=118+theme;
  }
  pxa::game::PolygonOptions options;options.painter=true;options.affine_uv=true;
  frame.textured_quad({uint8_t(5+theme)},vertices,options);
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
 if(!drawing_ui){
  float font_scale=display?std::clamp(display->font_scale_q16/65536.f,.75f,2.f):1.f;
  hud_text(f,value,box,pixels*unit*font_scale,color,align);return;
 }
 if(drawing_ui&&overlay&&display){
  const float rx=float(display->width)/width,ry=float(display->height)/height;
  const float font_scale=std::clamp(display->font_scale_q16/65536.f,.75f,2.f);
  float advance=0;const char* at=value;while(*at)advance+=font::advance[glyph(nextchar(at))]/14.f;
  int size=8;
  // A small type scale bounds the Host font cache, including fitted numbers.
  for(float role:{28.f,24.f,20.f,18.f,16.f,14.f,12.f,10.f,8.f})if(role<=pixels+.01f){
   size=std::clamp(int(std::lround(role*unit*ry*font_scale)),8,128);
   if(advance*size<=box.w*rx-2&&size<=box.h*ry*.95f)break;
  }
  size=std::max(1,std::min({size,int((box.w*rx-2)/std::max(advance,1.f)),int(box.h*ry*.95f)}));
  const auto clip=pxa::ui::surface_to_canvas_region({int(std::floor(box.x*rx)),int(std::floor(box.y*ry)),int(std::ceil(box.w*rx)),int(std::ceil(box.h*ry))},*display);
  // Noto's em is smaller than its line box. Center visible glyphs, keeping the
  // complete ascent/descent in a generously sized native text command.
  auto line=pxa::ui::surface_to_canvas_region({int(std::lround(box.x*rx)),int(std::lround(box.cy()*ry-size*.80f)),std::max(1,int(std::lround(box.w*rx))),int(std::ceil(size*1.55f))},*display);
  overlay->clip(clip);
  if(shadow){auto shade=line;const int offset=std::max(1,int(std::lround(unit*ry*.6f*65536/display->density_q16)));shade.y+=color==INK?-offset:offset;overlay->text_sized(shade,color==INK?0xffe4a0d0:0x041914ee,value,uint16_t(size),uint8_t(align));}
  overlay->text_sized(line,(color<<8)|255,value,uint16_t(size),uint8_t(align)).pop_clip();return;
 }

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
void Renderer::rule(pxa::game::Frame& f,UiRect box,uint32_t color){
 const float u=ui_scale(),cy=box.cy();
 rect(f,box.x,cy,box.w*.5f-8*u,u,color);rect(f,box.cx()+8*u,cy,box.w*.5f-8*u,u,color);
 rect(f,box.cx()-3*u,cy-2*u,6*u,5*u,color);rect(f,box.cx()-u,cy-u,2*u,3*u,JADE);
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
 bool ornament=material>=30&&!actor;
 bool road=material>=24&&material<30;
 bool tree_card=material>=16&&material<24;
 bool textured=textures&&material>=0&&(material==guardian_material?guardian_texture:actor?actor_textures:ornament?prop_textures:road?paving_loaded[(material-24)/2]:tree_card?tree_textures:material<12||prop_textures);
 // Camera-space distance also works along the side road during a turn.
 const float distance=(src[0].z+src[1].z+src[2].z+src[3].z)*.25f;
 const float t=std::clamp((distance-18.f)/45.f,0.f,1.f);
 const float haze=.90f*t*t*(3.f-2.f*t);
 uint16_t col=textured?0:rgb(lit(color,light,haze));
 const int illumination=std::clamp(int(light*6)-(theme==2?2:0),0,7);
 const int band=int(haze*10.f+.5f);
 const int palette_row=mist_palette&&band?8+(theme*4+illumination/2)*9+band-1:illumination;
 // Select the prefiltered tile from the projected footprint; clipping has
 // already interpolated its normalized UVs, even at the near plane.
 float footprint=std::min(maxx-minx,maxy-miny);
 int tile_size=footprint<18?16:footprint<44?32:64;
 int tx=0,ty=0;
 int tile_height=tile_size;
 if(material>=0){
  if(material==guardian_material){tile_size=tile_height=64;}
  else if(actor){int tile=material-actor_material;tx=tile%4*32;ty=tile/4*32+1;tile_size=32;tile_height=31;}
  else if(ornament){tx=(material-30)*32;ty=96;tile_size=tile_height=32;}
  else if(road){
   const float span=std::max(.01f,std::abs(uv0[1][0]-uv0[0][0]));
   const float footprint=std::max((maxx-minx)/span,2.f*(maxy-miny));
   tile_size=footprint<46.f?32:footprint<94.f?64:128;
   tx=((material-24)%2)*tile_size;if(tile_size==32)tx+=128;ty=tile_size==128?160:224;
   tile_height=tile_size/2;
  }else if(material>=20){tx=128+(material-20)*32;ty=64;tile_size=tile_height=32;}
  else if(tree_card){tx=(material-16)*64;ty=0;tile_size=64;tile_height=material<18?96:64;}
  else if(material>=12){tx=(tile_size==16?128:0)+(material-12)*tile_size;ty=tile_size==64?0:64;}
  else if(tile_size==64){tx=material%4*64;ty=material/4*64;}
  else {tx=(tile_size==16?128:0)+material%8*tile_size;ty=(tile_size==16?224:192)+material/8*tile_size;}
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
  out.depth=distance;out.color=col;out.layer=mesh_layer;out.material=textured?material:-1;
  out.light=uint8_t(palette_row);if(actor)out.shades.fill(out.light);++count;
 };
 if(m==4)emit(0,1,2,3);else for(int i=1;i+1<m;i++)emit(0,i,i+1,i+1);
}
void Renderer::box(float x,float y,float z,float w,float h,float dep,uint32_t c,int material){
 float l=x-w/2,r=x+w/2,b=y,t=y+h,n=z-dep/2,f=z+dep/2;
 face({l,t,n},{r,t,n},{r,t,f},{l,t,f},c,1.12f,material);
 if(camera_z<=z)face({l,b,n},{r,b,n},{r,t,n},{l,t,n},c,.85f,material);
 else face({r,b,f},{l,b,f},{l,t,f},{r,t,f},c,.82f,material);
 if(x>camera_x)face({l,b,f},{l,b,n},{l,t,n},{l,t,f},c,.68f,material);
 else face({r,b,n},{r,b,f},{r,t,f},{r,t,n},c,.95f,material);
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
void Renderer::orb(V3 c,V3 radii,int color,int sides){
 V3 points[3][8],normals[3][8];const float ys[3]={-.82f,0,.82f},rs[3]={.57f,1,.57f};
 for(int j=0;j<3;j++)for(int i=0;i<sides;i++){
  float x=ring[sides][i][0],z=ring[sides][i][1];points[j][i]=add(c,{radii.x*x*rs[j],radii.y*ys[j],radii.z*z*rs[j]});
  normals[j][i]=norm({x*rs[j]/radii.x,ys[j]/radii.y,z*rs[j]/radii.z});
 }
 auto emit=[&](V3 a,V3 b,V3 d,V3 e,V3 na,V3 nb,V3 nd,V3 ne){
  V3 mid=mul(add(add(a,b),add(d,e)),.25f),outward=add(add(na,nb),add(nd,ne)),eye=sub({camera_x,camera_height+bob,camera_z},mid);
  V3 n=add(cross(sub(b,a),sub(d,a)),cross(sub(d,a),sub(e,a)));if(n.x*outward.x+n.y*outward.y+n.z*outward.z<0)n=mul(n,-1);
  if(n.x*eye.x+n.y*eye.y+n.z*eye.z<0)return;int before=count;
  face(a,b,d,e,actor_colors[color],.9f);
  if(count==before+1&&textures){auto& f=faces[before];f.material=-2;f.palette=208+color;
   auto light=[](V3 n){return uint8_t(std::clamp(int(4.9f+1.4f*n.y-1.25f*n.x-1.3f*n.z),0,7));};f.shades={light(na),light(nb),light(nd),light(ne)};}
 };
 for(int j=0;j<2;j++)for(int i=0;i<sides;i++){int k=(i+1)%sides;emit(points[j][i],points[j][k],points[j+1][k],points[j+1][i],normals[j][i],normals[j][k],normals[j+1][k],normals[j+1][i]);}
 for(int j: {0,2}){V3 n={0,j?1.f:-1.f,0};for(int i=1;i+1<sides;i+=2){int k=std::min(i+2,sides-1);emit(points[j][0],points[j][i],points[j][i+1],points[j][k],n,n,n,n);}}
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
 V3 points[std::size(guardian::Gallop[0])];
 for(unsigned k=0;k<std::size(points);++k){
  const float px=motion::mix(a[k].x,b[k].x,t)/1024,py=motion::mix(a[k].y,b[k].y,t)/1024,pz=motion::mix(a[k].z,b[k].z,t)/1024;
  points[k]={x+px*cs+pz*sn,altitude+py,z+pz*cs-px*sn};
 }
 for(const auto& f:guardian::faces){
  const V3 v=points[f.ids[0]],w=points[f.ids[1]],u=points[f.ids[2]],last=points[f.ids[3]];
  const V3 n=cross(sub(w,v),sub(u,v)),eye={camera_x-v.x,camera_height+bob-v.y,camera_z-v.z};
  if(!f.two_sided&&motion::dot(n,eye)<=0)continue;
  const float lighting=.96f+.22f*motion::dot(norm(n),{-.45f,.86f,-.23f});
  if(f.material==0){
   float uv[4][2];
   for(unsigned j=0;j<4;++j){uv[j][0]=f.uv[2*j]/63.f;uv[j][1]=f.uv[2*j+1]/63.f;}
   face(v,w,u,last,guardian::colors[0],lighting,guardian_material,uv);
  }else face(v,w,u,last,guardian::colors[f.material],lighting);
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
void Renderer::icon(pxa::game::Frame& f,UiIcon value,UiRect b){
 int i=int(value);
 if(drawing_ui&&controls&&overlay&&display){
  const float rx=float(display->width)/width,ry=float(display->height)/height;
  auto dest=pxa::ui::surface_to_canvas_region({int(std::lround(b.x*rx)),int(std::lround(b.y*ry)),std::max(1,int(std::lround(b.w*rx))),std::max(1,int(std::lround(b.h*ry)))},*display);
  overlay->clip(dest).image({dest.x-i*dest.width,dest.y,6*dest.width,dest.height},*controls,pxa::ui::ImageFit::stretch).pop_clip();
 }else if(drawing_ui&&overlay&&display&&(value==UiIcon::Left||value==UiIcon::Right||value==UiIcon::Back)){
  const float rx=float(display->width)/width,ry=float(display->height)/height;
  auto box=pxa::ui::surface_to_canvas_region({int(b.x*rx),int(b.y*ry),int(b.w*rx),int(b.h*ry)},*display);
  const int left=box.x+box.width/4,right=box.x+box.width*3/4,middle=box.y+box.height/2;
  const int tip=value==UiIcon::Right?right:left,tail=value==UiIcon::Right?left:right;
  const int stroke=std::max(1,box.height/7);
  overlay->line(tail,box.y+box.height/6,tip,middle,0xf8cd80ff,stroke)
          .line(tip,middle,tail,box.y+box.height*5/6,0xf8cd80ff,stroke);
  if(value==UiIcon::Back)overlay->line(tip,middle,box.x+box.width-1,middle,0xf8cd80ff,stroke);
 }else if(!drawing_ui&&rich_art){
  artwork(f,10,b,{float(192+(i%2)*32),float(160+(i/2)*32),32,32},true);
 }else{
  constexpr const char* fallback[]={"最佳","币","II","<",">","<"};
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
  const int bx=std::min(primary?box.height:edge,box.width/2),by=std::min(edge,box.height/2);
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
 if(!visible_box({x,h*.5f-1.f,z},{5.3f,h*.5f+2.7f,4.5f})){++culled_objects;return;}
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
  const float radius_x=palm?3.25f+.23f*((variant+j)%4):(j?1.73f:1.92f);
  const float up=palm?1.52f+.18f*j:1.64f;
  const float down=palm?.62f+.14f*((j+variant)%3):.81f;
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
 int wall=z<29&&biome!=1?18:-1,shelf=z<23&&biome==0?19:-1;
 // Adjacent shelves share their outer endpoints. A rising, uneven bank
 // gives the far tree line a slope while the inner cliff stays sheer.
 constexpr float ridge[]={2.1f,3.6f,2.7f,4.1f,1.7f};
 const int band=(index+(side>0?2:0))%5;
 V3 near_bank{outer,top+ridge[band],n},far_bank{outer,top+ridge[(band+1)%5],f};
 V3 shoulder{outer-side*.6f,top+.45f*(ridge[band]+ridge[(band+1)%5]),mid};
 face(a,b,shoulder,near_bank,moss,1.03f,shelf);
 face(b,c,far_bank,shoulder,moss,.96f,shelf);
 V3 foot_a{a.x+side*.9f,bottom,n},foot_b{b.x+side*.4f,bottom,mid},foot_c{c.x+side*.9f,bottom,f};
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
 }
}
void Renderer::wayside_card(float x,float bottom,float z,float half_width,float height,int material){
 // Upright around the same world-space base as the nearby 3D model.
 V3 base{x,bottom,z},top{x,bottom+height,z},side{view_cos*half_width,0,-view_sin*half_width};
 face(sub(base,side),add(base,side),add(top,side),sub(top,side),0x86917d,1.f,material);
}
void Renderer::idol(float x,float z,float s){
 if(!visible_box({x,1.5f*s,z},{1.05f*s,2.1f*s+.6f,s})){culled_objects++;return;}
 if(quality&&tree_textures&&z>12){wayside_card(x,-.6f,z,1.35f*s,4.1f*s,22);return;}
 uint32_t stone=0x7d8972;
 if(z>20){
  box(x,-.6f,z,1.7f*s,.7f*s,1.5f*s,stone);box(x,.1f,z,1.15f*s,1.8f*s,.92f*s,stone);
  box(x,1.9f*s,z,1.45f*s,1.35f*s,1.05f*s,stone);box(x,3.25f*s,z,1.8f*s,.26f*s,1.35f*s,0xb3ad83);
  for(int side: {-1,1})face({x+side*.39f*s-.17f*s,2.6f*s,z-.535f*s},{x+side*.39f*s+.17f*s,2.6f*s,z-.535f*s},{x+side*.39f*s+.17f*s,2.77f*s,z-.535f*s},{x+side*.39f*s-.17f*s,2.77f*s,z-.535f*s},0x253a2d);
  return;
 }
 box(x,-.6f,z,1.7f*s,.7f*s,1.5f*s,stone);box(x,.1f,z,1.15f*s,1.8f*s,.92f*s,stone);
 orb({x,2.60f*s,z},{.71f*s,.76f*s,.57f*s},12,6);
 for(int side: {-1,1})box(x+side*.54f*s,3.05f*s,z,.27f*s,.42f*s,.34f*s,0x748a80);
 box(x,3.25f*s,z,1.8f*s,.26f*s,1.35f*s,0xb3ad83);
 box(x-.39f*s,2.62f*s,z-.56f*s,.35f*s,.15f*s,.12f*s,0x253a2d);
 box(x+.39f*s,2.62f*s,z-.56f*s,.35f*s,.15f*s,.12f*s,0x253a2d);
 box(x,2.22f*s,z-.65f*s,.3f*s,.4f*s,.3f*s,0xa5a17f);
 box(x,2.02f*s,z-.56f*s,.7f*s,.12f*s,.14f*s,0x394a3b);
 face({x-.34f*s,.9f*s,z-.48f*s},{x+.34f*s,.9f*s,z-.48f*s},{x+.34f*s,1.58f*s,z-.48f*s},{x-.34f*s,1.58f*s,z-.48f*s},0x7da58e,1.f,3);
}
void Renderer::token(V3 center,float width,float height,float yaw,int material,uint32_t color){
 // Clip the texture to the relic silhouette and keep one continuous UV map
 // across the bevels. At a distance the bevel is below pixel size.
 auto point=[&](float u,float v){return V3{center.x+u*width,center.y-v*height,center.z+u*width*yaw};};
 if(center.z>15.f){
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
 float mapped[4][2];
 for(int i=0;i<4;++i){
  mapped[i][0]=pattern&(1u<<29)?1.f-uv[i][0]:uv[i][0];
  mapped[i][1]=uv[i][1];
 }
 face(a,b,c,d,stone,.99f,material,mapped);
}

void Renderer::broken_bridge(float center,uint32_t stone){
 // Each remaining block breaks at a different angle. Its front face meets
 // the top at exactly the same vertices, including when the camera passes it.
 using namespace track;
 for(int side:{-1,1}){
  float seam=center+side*paving_length;
  for(int i=0;i<5;++i){
   const auto* lip=side<0?near_lip:far_lip;
   float x0=edges[i], x1=edges[i+1];
   V3 a={x0,0,seam-side*lip[i]},b={x1,0,seam-side*lip[i+1]};
   const int row=int(std::lround((travel+center+side*paving_length*.5f-paving_origin)/paving_length));
   const float v=side<0?1.f:0.f,u0=(x0+2.9f)/5.8f,u1=(x1+2.9f)/5.8f;
   const float uv[4][2]={{u0,v},{u1,v},{u1,v+side*lip[i+1]/paving_length},{u0,v+side*lip[i]/paving_length}};
   paving({x0,0,seam},{x1,0,seam},b,a,row,uv,stone);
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
 mesh_layer=4;
 // The buffer clear is the river surface; only banks, ripples and piers
 // need geometry. There is no fullscreen water polygon behind the bridge.
 for(int side:{-1,1}){
  int start=std::max(0,int((travel-16.f)/12.f));
  for(int i=start;;++i){
   float anchor=7.f+12.f*i+(side>0?3.f:0.f),z=anchor-travel;
   if(z>(pursuit?52.f:86.f)||anchor>=end)break;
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
  if(anchor<begin)continue;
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
  const float raw_near=z-tile*.5f,raw_far=z+tile*.5f;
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
   const float v=(raw_far-n)/tile,vf=(raw_far-f)/tile;
   const float uv[4][2]={{u0,v},{u1,v},{u1,vf},{u0,vf}};
   paving({left,.01f,n},{right,.01f,n},{right,.01f,f},{left,.01f,f},row,uv,stone);
  }
  if(lanes!=7){
   for(float x:{left,right}){
    face({x,-.72f,near},{x,-.72f,far},{x,0,far},{x,0,near},stone,.65f,10);
    float inset=x==left?.065f:-.065f;
    face({x,.02f,near},{x+inset,.02f,near},{x+inset,.02f,far},{x,.02f,far},0xc0a46d);
   }
   if(road_lanes(travel+z+tile)==7){
    for(int lane=-1;lane<=1;++lane)if(!(lanes&(1u<<(lane+1)))){
     float a=lane==-1?-2.9f:lane*1.8f-.9f,b=lane==1?2.9f:lane*1.8f+.9f;
     face({a,-.72f,far},{b,-.72f,far},{b,0,far},{a,0,far},stone,.72f,10);
    }
   }
   continue;
  }
  if(camera_x < -2.9f)face({-2.9f,-.68f,near},{-2.9f,-.68f,far},{-2.9f,-.03f,far},{-2.9f,-.03f,near},stone,.65f);
  if(camera_x > 2.9f)face({2.9f,-.68f,far},{2.9f,-.68f,near},{2.9f,-.03f,near},{2.9f,-.03f,far},stone,.8f);

  for(int side=-1;side<=1;side+=2){
   // Leave the opening clear on both arms of the intersection.
   const float curb_end=side==exit_direction?std::min(far,turnz-2.9f):far;
   if(curb_end<=near)continue;
   float rx=side*2.86f;
   const uint32_t coping=theme==1?0xac956e:theme==2?0x778482:0x99a183;
   face({rx-.08f,.15f,near},{rx+.08f,.15f,near},{rx+.08f,.15f,curb_end},{rx-.08f,.15f,curb_end},coping,row%3==0?.88f:1.f);
   if(z<12&&(missing_row(z-tile)||road_lanes(anchor-tile)!=7))face({rx-.08f,.02f,near},{rx+.08f,.02f,near},{rx+.08f,.15f,near},{rx-.08f,.15f,near},0xa29566);
   if(z<near||z>curb_end)continue;
   if(z<(pursuit?12.f:27.f)&&row%4==0){box(side*3.f,-.05f,z,.45f,.65f,.5f,stone);if(z<9)box(side*3.f,.6f,z,.55f,.12f,.6f,0xb7b388);else{float xx=side*3.f;face({xx-.275f,.72f,z-.3f},{xx+.275f,.72f,z-.3f},{xx+.275f,.72f,z+.3f},{xx-.275f,.72f,z+.3f},0xb7b388);}}
  }
 }
 for(int j=0;j<gaps;++j){
  if(gap_centers[j]+travel>=begin&&gap_centers[j]+travel<end&&gap_centers[j]>-8&&gap_centers[j]<78)broken_bridge(gap_centers[j],stone);
 }
 if(elbow&&turnz>-6){
  // Painted approach stones point down the open arm before the exit is visible.
  for(int n=0;n<3;++n){
   float z=turnz-8.f-n*3.2f;
   float x=exit_direction*(1.5f-.34f*n),dx=exit_direction*.30f;
   face({x-dx,.032f,z-.39f},{x+dx,.032f,z},{x-dx,.032f,z+.39f},{x-dx*.44f,.032f,z},theme==2?0x89c1af:0xdfb85f);
  }
 float signx=exit_direction*2.8f;
  box(signx,.45f,turnz-5,.1f,1.7f,.1f,0x655235);box(signx,1.6f,turnz-5,1.15f,.7f,.14f,0xbca36c);
  float dx=exit_direction*.32f;face({signx-dx,1.8f,turnz-5.08f},{signx+dx,1.95f,turnz-5.08f},{signx-dx,2.12f,turnz-5.08f},{signx-dx,1.8f,turnz-5.08f},0x264f45);
 }
 if(elbow){
  // Close the outer edge of the square. Its paving belongs to the incoming
  // arm, and the outgoing arm starts flush at its side.
  box(0,.015f,turnz+2.84f,5.8f,.17f,.12f,0xb4a77c);
  if(turnz<24)for(int mark=0;mark<2;mark++){
   float z=turnz-5-mark*3.f,dx=exit_direction*.65f;
   face({-dx,.035f,z-.45f},{dx,.035f,z},{-dx,.035f,z+.45f},{-dx*.65f,.035f,z},0xdcbf73,1.1f);
  }
 }
 for(int side=-1;side<=1;side+=2){
  int first_tree=std::max(0,int(std::ceil((travel-7.f-10.f)/12.f)));
  for(int i=first_tree;;++i){
   float anchor=7.f+i*12.f+(side>0?3.f:0.f),z=anchor-travel;
   if(z>(pursuit?42.f:quality==0?64.f:54.f)||anchor>=end)break;
   if(anchor<begin||std::min(anchor-begin,end-anchor)<5.f)continue;
   float x=side*(7.9f+float((i+(side>0?2:0))%3)*1.2f);
   int biome=int(anchor/400)%3;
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
   if(!visible_box({side*3.4f,1.3f,z},{.5f,1.5f,.6f})){culled_objects++;continue;}
   if(pursuit&&z>25.f)continue;
   if(tree_textures&&z>(pursuit?5.f:quality?9.f:24.f)){wayside_card(side*3.4f,.05f,z,.64f,2.38f,theme==2?21:20);continue;}
   // Braziers are geometric flames with a flickering amber core.
   box(side*3.4f,.05f,z,.35f,1.55f,.35f,0x545e47);box(side*3.4f,1.5f,z,.65f,.18f,.6f,0x8b7142);
   float flicker=sinf(time*14+z)*.12f;limb({side*3.4f,1.65f,z},{side*3.4f+.08f,2.3f+flicker,z},.17f,theme==2?0x61cfe2:0xf3a748,5);
   if(z<20)limb({side*3.4f,1.65f,z-.05f},{side*3.4f-.04f,2.08f+flicker,z-.05f},.09f,0xffedaa,5);
  }
 }
 // Monumental gate. Repeated every 96 m, with stepped lintel and jade keystone.
 float gatez=71-fmodf(travel,96.f);
 if(gatez+travel>=begin&&gatez+travel<end&&visible_box({0,3.4f,gatez},{4.55f,3.95f,1.f})){
  for(int side: {-1,1}){box(side*3.65f,-.5f,gatez,1.25f,4.3f,1.4f,0x75877b,10);box(side*3.65f,-.1f,gatez,1.6f,.4f,1.7f,0xb3aa7f,4);}
  for(int side:{-1,1}){
   const float x=side*3.65f;
   face({x-.36f,1.24f,gatez-.72f},{x+.36f,1.24f,gatez-.72f},
        {x+.36f,2.05f,gatez-.72f},{x-.36f,2.05f,gatez-.72f},0x598374,1.04f,3);
   if(prop_textures){
    const int biome=int((travel+gatez)/400.f)%3;
    const float cx=side*3.02f,top=5.59f,half=biome==0?.77f:.48f;
    const float sway=.10f*sinf(time*1.6f+side*1.4f+float(biome));
    face({cx-half+sway,top-2.06f,gatez-.93f},{cx+half+sway,top-2.06f,gatez-.93f},
         {cx+half,top,gatez-.80f},{cx-half,top,gatez-.80f},0x70946b,1.08f,30+biome);
   }
  }
  for(int i=0;i<6;i++){
   V3 oa={arch_ring[i][0]*4.15f,3.2f+arch_ring[i][1]*4.15f,gatez-.75f},ob={arch_ring[i+1][0]*4.15f,3.2f+arch_ring[i+1][1]*4.15f,gatez-.75f};
   V3 ia={arch_ring[i][0]*3.35f,3.2f+arch_ring[i][1]*3.35f,gatez-.75f},ib={arch_ring[i+1][0]*3.35f,3.2f+arch_ring[i+1][1]*3.35f,gatez-.75f};
   face(oa,ob,ib,ia,(i&1)?0xb2ae89:0x96a18a,.92f,theme==1?4:theme==2?5:0);face(ia,ib,add(ib,{0,0,1.5f}),add(ia,{0,0,1.5f}),0x6e8379,.75f);
  }
  face({-.42f,6.35f,gatez-.78f},{.42f,6.35f,gatez-.78f},{.42f,7.19f,gatez-.78f},{-.42f,7.19f,gatez-.78f},0x70a98e,1,3);
 }
 // An airborne seal follows the coin lane, but requires a deliberate jump.
 for(int slot=0;slot<seals_per_section;++slot){
  const float at=end-section_length+seal_offset(slot),z=at-travel;
  if(at<0||z<=0||z>47.f||!std::isfinite(at))continue;
  const float x=coin_lane(coin_index(at+.5f*coin_spacing))*1.65f;
  const V3 c{x,2.06f+.07f*std::sin(time*3.f+slot),z};
  const float w=.36f+.025f*std::cos(time*3.f+slot);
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
  }
  token({x,y,z},w,.23f,0,12,0xf8cc58);
  if(z>1.f&&z<16.f&&osc>.87f){
   const float r=(osc-.87f)*.58f;
   const V3 glint{x-w*.56f,y+.14f,z-.02f};
   face(add(glint,{-r,0,0}),add(glint,{0,r*1.5f,0}),add(glint,{r,0,0}),add(glint,{0,-r*1.5f,0}),0xffe7a0);
  }
 }
 mesh_layer=2;
 for(int i=0;i<s.count;i++){const auto&o=s.objects[i];float z=o.distance-s.distance;if(z>85||o.collected||o.distance<begin||o.distance>=end)continue;float x=o.lane*1.65f;
  if(!visible_box({o.lane==2?0:x,1.f,z},{o.lane==2?3.1f:.85f,2.3f,2.5f})){culled_objects++;continue;}
  if(o.kind==Kind::Rock){box(x,0,z,2*track::rock_half_width,.95f,2*track::rock_half_depth,0x7d7660);box(x-.12f,.95f,z,.8f,.25f,.8f,0x99937a);face({x-.55f,.1f,z-.57f},{x+.55f,.1f,z-.57f},{x+.55f,.88f,z-.57f},{x-.55f,.88f,z-.57f},0x787b65,.8f,0);}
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
   float y=1.2f+sinf(time*3.4f)*.12f,w=.38f;
   float yaw=.32f*sinf(time*2.5f);
   token({x,y,z},w,w,yaw,shield?13:14,shield?0x75ccb9:0xd7a463);
   float phase=time*2.f;
   for(int j=0;j<3;++j,phase+=2.0944f){
    float px=x+.47f*cosf(phase),py=y+.43f*sinf(phase),r=.043f;
    face({px-r,py,z-.1f},{px,py+r,z-.1f},{px+r,py,z-.1f},{px,py-r,z-.1f},shield?0xa2e9cf:0xffdb87);
   }
  }
 }
 mesh_layer=0;
}

void Renderer::render(pxa::game::Frame& f,const State& s,const Save& save){
 hud_label_index=0;drawing_ui=false;count=0;mesh_layer=0;theme=int(s.distance/400)%3;roll=s.turn_lean*.038f;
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
 f.clear({rgb(s.mode==Mode::Roster?0x1b312d:river)});
 if(s.mode==Mode::Title&&sanctum_loaded&&!(title_background&&overlay&&display)){
  // Cover the viewport and preserve the circular architecture.
  const float scale=192.f/std::max(width,height),sw=width*scale,sh=height*scale;
  artwork(f,10,{0,0,float(width),float(height)},{(192-sw)/2,(192-sh)/2,sw,sh});
  if(!title_logo){float ui=ui_scale();artwork(f,10,{width*.5f-94*ui,height*.115f,188*ui,63*ui},{0,192,192,64},true);}
 }else if(!(s.mode==Mode::Title&&title_background&&overlay&&display)){
 if(s.mode==Mode::Roster){
  if(gallery_loaded){
   // Keep the dais centered under the model in both portrait and landscape.
   const float sw=std::min(192.f,192.f*width/height);
   artwork(f,11,{0,0,float(width),float(height)},{(192-sw)*.5f,0,sw,160});
  }
  view_cos=1;view_sin=0;camera_x=0;camera_z=-2.85f;camera_height=1.48f;
  runner_x=runner_z=bob=roll=0;focal=std::min(.74f*height,1.28f*width);screen_y=height*.512f;
  runner(s);
 }else{
 if(scenery_palette&&paving_loaded[theme])skybox(f,s.heading*motion::pi*.5f+s.road_yaw);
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
 if(s.shield>0&&s.mode==Mode::Running){
  // Broken arcs orbit at hip level. Depth occludes their far side.
  mesh_layer=2;
  for(int i=0;i<(quality?3:5);++i){
   float a=time*2+i*motion::pi*2/(quality?3:5),b=a+.48f;
   float y=s.jump+.76f-.4f*s.pose_slide;
   V3 p={runner_x+.53f*cosf(a),y,runner_z+.42f*sinf(a)};
   V3 q={runner_x+.53f*cosf(b),y+.04f,runner_z+.42f*sinf(b)};
   face(p,q,add(q,{0,.055f,0}),add(p,{0,.055f,0}),0x8ce4cd,1.12f);
  }
  mesh_layer=0;
 }
 // The collection cursor is also the clock for the most recent pickup.
 const float pickup_age=(s.distance-(s.next_coin-coin_spacing))/s.speed;
 if(s.mode==Mode::Running&&(s.recent_coins&1)&&pickup_age>=0&&pickup_age<.24f){
  const float t=pickup_age/.24f;
  for(int i=0;i<4;++i){
   const V3 ray=actor_ring12[i*3+1];
   const float dx=ray.x*(.23f+.39f*t),r=.073f*(1.f-t);
   V3 spark{runner_x+view_cos*dx,s.jump+.9f+ray.z*.24f+.52f*t,runner_z-view_sin*dx-.48f};
   V3 side{view_cos*r,0,-view_sin*r};
   face(sub(spark,side),add(spark,{0,r*1.65f,0}),add(spark,side),add(spark,{0,-r*1.65f,0}),i&1?0xffefb4:0xf6bd57);
  }
 }
 if(s.rush>0&&s.mode==Mode::Running){
  for(int i=0;i<(quality?4:7);i++){float t=fmodf(time*1.7f+i*.19f,1.f);
   const V3 ray=actor_ring12[(i*5)%12];
   float x=runner_x+ray.x*(.25f+t*.65f),y=s.jump+.35f+t*1.1f,z=runner_z-.2f-t*1.2f;float r=.025f+(1-t)*.035f;
   face({x-r,y,z},{x,y+r,z},{x+r,y,z},{x,y-r,z},0xffd98d,1.2f);
  }
 }
 if(quality==0)for(int i=0;i<6;i++){float z=8+i*5-fmodf(travel,5.f),x=(i%2?1:-1)*(3.8f+(i%3)*.4f),y=1.1f+.3f*sinf(time*1.5f+i);
  face({x-.025f,y,z},{x,y+.05f,z},{x+.025f,y,z},{x,y-.05f,z},theme==2?0x80dce0:0xd6d990,1.2f);
 }
 }
 peak_faces=std::max(peak_faces,count);
 // Sort compact indices, not the full vertex/UV payload. Depth-tested
 // actor/hazard faces need no painter sorting at all.
 int ordered=0,world_end=0,shadow_end=0;
 // The river and banks are below the bridge for their entire length.
 for(int i=0;i<count;i++)if(faces[i].layer==4)draw_order[ordered++]=uint16_t(i);
 int terrain_end=ordered;
 for(int i=0;i<count;i++)if(faces[i].layer==0)draw_order[ordered++]=uint16_t(i);
 world_end=ordered;
 for(int i=0;i<count;i++)if(faces[i].layer==3)draw_order[ordered++]=uint16_t(i);
 shadow_end=ordered;
 for(int i=0;i<count;i++)if(faces[i].layer==1||faces[i].layer==2)draw_order[ordered++]=uint16_t(i);
 auto farther=[&](uint16_t a,uint16_t b){return faces[a].depth>faces[b].depth;};
 std::sort(draw_order,draw_order+terrain_end,farther);
 std::sort(draw_order+terrain_end,draw_order+world_end,farther);
 if(!depth)std::sort(draw_order+shadow_end,draw_order+count,farther);
 // Paving is drawn before the character. Average-Z painter order can place
 // a foreground ground tile over the feet even though the feet are above it.
 // The small character/obstacle pass shares real per-pixel camera depth.
 for(int i=0;i<count;i++){
  const auto &face=faces[draw_order[i]];int pass=i<world_end?0:i<shadow_end?1:2;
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
  std::array<pxa::game::Vertex,4> v{};for(int j=0;j<4;j++){v[j].x_q4=face.xy[j*2];v[j].y_q4=face.xy[j*2+1];v[j].u_q4=face.uv[j*2];v[j].v_q4=face.uv[j*2+1];v[j].light=face.light;v[j].depth_q8=0;}
  pxa::game::PolygonOptions opts;opts.painter=true;opts.affine_uv=true;opts.transparent_index0=face.material==8||face.material==16||face.material==17||(face.material>=20&&face.material<24)||(face.material>=30&&face.material<actor_material);f.textured_quad({uint8_t(face.material==guardian_material?12:face.material>=actor_material?skin_slots[runner_skin]:face.material>=30?8:face.material>=24?5+(face.material-24)/2:face.material>=16?9:face.material>=12?8:2)},v,opts);
 }
 }

#include "game_ui.inc"
}
}
