// SPDX-License-Identifier: MIT
// Native packet/geometry audit with the real public SDK encoder. The transport
// accepts packets locally; this does not replace the simulator raster checks.
#include "../renderer.hpp"
#include "../hud_skin.hpp"
#include <pxa/game_upload.hpp>
#include <cassert>
#include <cstdio>
#include <cmath>
namespace {
unsigned palette_patches=0,release_sets=0;
bool deny_patch=false,block_patch=false,deny_release=false,deny_gallery=false;
std::array<std::byte,2560> last_cast{},neutral_cast{};
std::array<std::byte,128*128> compact_hud{};
}
namespace pxa {
Result<void> Transport::close(uint64_t) noexcept {return {};}
Result<uint32_t> Transport::io(uint64_t,uint32_t operation,std::span<std::byte> bytes) noexcept {
 if(operation==0x100&&bytes[8]==std::byte{2}&&bytes[9]==std::byte{15}&&
    bytes.size()==game::Upload::header_bytes+compact_hud.size()){
  std::copy_n(bytes.begin()+game::Upload::header_bytes,compact_hud.size(),compact_hud.begin());
 }
 if(operation==0x100&&deny_gallery&&bytes[9]==std::byte{11})return std::unexpected(Error::resource_limit);
 if(operation==0x100&&bytes.size()==65556&&bytes[8]==std::byte{3})std::copy_n(bytes.end()-neutral_cast.size(),neutral_cast.size(),neutral_cast.begin());
 if(operation==0x100&&bytes[8]==std::byte{5}){
  ++palette_patches;
  assert(bytes.size()==2580&&bytes[9]==std::byte{}&&bytes[10]==std::byte{}&&bytes[11]==std::byte{123});
  assert(wire::get16(bytes.data()+12)==256&&wire::get16(bytes.data()+14)==5);
  if(deny_patch)return std::unexpected(Error::resource_limit);
  if(block_patch)return std::unexpected(Error::would_block);
  std::copy_n(bytes.begin()+20,last_cast.size(),last_cast.begin());
 }
 if(operation==0x103){
  ++release_sets;
  assert(bytes.size()==4+12u*wire::get16(bytes.data()));
  for(size_t offset=4;offset<bytes.size();offset+=12)assert(!wire::get64(bytes.data()+offset+4));
  if(deny_release)return std::unexpected(Error::unsupported);
 }
 return uint32_t(bytes.size());
}
}
using namespace relic;
int main(){
 pxa::Transport transport;pxa::game::RenderInfo info{};
 info.capabilities=0xffffffff;info.max_draw_bytes=49152;info.max_textures=48;info.max_texture_dimension=256;
 pxa::game::Renderer target(transport,1,info);pxa::game::DrawBuffer<49152> commands;
 Renderer scene;assert(scene.upload(target)&&scene.actor_textures);Save save;
 State lighting;assert(!*scene.sync_lighting(target,lighting));
 start(lighting,1);
 auto legacy_info=info;legacy_info.capabilities&=~pxa::game::capability_bit(pxa::game::RenderCapability::region_upload);
 pxa::game::Renderer legacy(transport,2,legacy_info);
 assert(!*scene.sync_lighting(legacy,lighting)&&!palette_patches);
 assert(*scene.sync_lighting(target,lighting)&&last_cast!=neutral_cast);
 const auto daylight=last_cast;
 lighting.distance=399.99f;assert(!*scene.sync_lighting(target,lighting)&&palette_patches==1);
 lighting.distance=400;assert(*scene.sync_lighting(target,lighting)&&daylight!=last_cast);
 const auto dusk=last_cast;
 lighting.distance=800;assert(*scene.sync_lighting(target,lighting)&&dusk!=last_cast&&daylight!=last_cast);
 lighting.mode=Mode::Paused;assert(!*scene.sync_lighting(target,lighting)&&palette_patches==3);
 lighting.mode=Mode::Title;assert(*scene.sync_lighting(target,lighting)&&last_cast==neutral_cast);
 lighting.mode=Mode::Running;deny_patch=true;
 assert(!scene.sync_lighting(target,lighting)&&scene.cast_theme==-1);
 assert(!*scene.sync_lighting(target,lighting)&&palette_patches==5);
 deny_patch=false;
 lighting.distance=0;block_patch=true;
 assert(!scene.sync_lighting(target,lighting)&&palette_patches==6);
 for(int delay=0;delay<2;++delay)assert(!*scene.sync_lighting(target,lighting)&&palette_patches==6);
 block_patch=false;
 assert(*scene.sync_lighting(target,lighting)&&last_cast==daylight&&palette_patches==7);
 lighting.distance=400;block_patch=true;
 assert(!scene.sync_lighting(target,lighting));
 lighting.distance=0;
 for(int delay=0;delay<5;++delay)assert(!*scene.sync_lighting(target,lighting)&&palette_patches==8);
 lighting.distance=800;
 assert(!scene.sync_lighting(target,lighting));
 for(int delay=0;delay<6;++delay)(void)scene.sync_lighting(target,lighting);
 assert(palette_patches==10&&last_cast==daylight);
 block_patch=false;
 deny_gallery=true;
 assert(scene.upload(target,true)&&!scene.gallery_loaded);
 {
  State roster;roster.mode=Mode::Roster;
  pxa::game::Frame packet(target,commands.bytes());scene.render(packet,roster,save);
  assert(packet.submit());
  unsigned flats=0;
  for(size_t offset=32;offset<packet.bytes_used();){
   const auto* record=commands.bytes().data()+offset;
   const auto size=pxa::wire::get16(record+2);
   assert(size>=8&&offset+size<=packet.bytes_used());
   assert(record[0]!=std::byte{3}||record[4]!=std::byte{11});
   if(record[0]==std::byte{2})++flats;
   offset+=size;
  }
  assert(flats>=17);
 }
 deny_gallery=false;
 assert(scene.upload(target,true)&&scene.sanctum_loaded&&scene.gallery_loaded&&!scene.hud_icons_loaded&&!scene.tree_textures&&!scene.paving_loaded[0]);
 assert(scene.set_runner_skin(target,1)&&scene.set_runner_skin(target,2));
 assert(scene.sync_page(target,true)&&!scene.gallery_loaded&&scene.stride_skin==2&&scene.effects_loaded&&scene.prop_textures);
 assert(scene.hud_icons_loaded&&scene.hud_skin_loaded&&scene.paving_loaded[0]&&scene.paving_loaded[1]&&scene.paving_loaded[2]);
 assert(!scene.skin_resident[1]&&scene.skin_resident[0]&&scene.skin_resident[2]);
 assert(!scene.sync_page(target,true)&&release_sets==2);
 {
  pxa::ui::DisplayMetrics screen{};screen.shape=2;screen.width=screen.height=412;
  screen.font_scale_q16=65536;
  scene.display=&screen;scene.width=scene.height=206;scene.configure_layout();
  scene.direct_hud=true;
  assert(scene.hud_skin_scale==.5f);
  for(const auto& [left,top,wide,high]:hud_skin::skills){
   unsigned bright=0;
   for(int row=0;row<high;row+=2)for(int col=0;col<wide;col+=2){
    const auto alpha=std::to_integer<unsigned>(compact_hud[(top+row)/2*128+(left+col)/2]);
    if(row==0||col==0||row==high-2||col==wide-2)assert(alpha<16);
    if(std::abs(col-wide/2)<=2&&std::abs(row-high/2)<=2)assert(!alpha);
    bright+=alpha>=128;
   }
   assert(bright>24);
  }
  const auto layout=scene.layout();
  const UiRect plates[]={layout.hud_stats,layout.hud_quest,layout.pause.inset(2*scene.ui_scale(),2*scene.ui_scale()),
                         layout.hud_notice,layout.hud_notice,layout.hud_status};
  for(unsigned index=0;index<std::size(plates);++index){
   const auto box=plates[index];
   pxa::game::Frame packet(target,commands.bytes());
   scene.hud_plate(packet,box,Renderer::HudPlate(index));
   assert(packet.submit()&&packet.bytes_used()==32+56);
   const auto* first=commands.bytes().data()+32+8;
   const auto* opposite=first+2*12;
   const auto [left,top,wide,high]=hud_skin::compact[index];
   assert(pxa::wire::get16(first)==16*std::round(box.x)&&pxa::wire::get16(first+2)==16*std::round(box.y));
   assert(pxa::wire::get16(opposite)==16*std::round(box.x+box.w)&&pxa::wire::get16(opposite+2)==16*std::round(box.y+box.h));
   assert(pxa::wire::get16(first+4)==left*8&&pxa::wire::get16(first+6)==top*8);
   assert(pxa::wire::get16(opposite+4)==(left+wide)*8&&pxa::wire::get16(opposite+6)==(top+high)*8);
   const auto bronze=[&](int col,int row){
    const auto texel=std::to_integer<uint8_t>(compact_hud[(top/2+row)*128+left/2+col]);
    return texel&&(hud_skin::palette[texel]>>11)>=12;
   };
   for(int col=wide/8;col<wide*3/8;++col)assert(bronze(col,0)&&bronze(col,high/2-1));
   for(int row=high/8;row<high*3/8;++row)assert(bronze(0,row)&&bronze(wide/2-1,row));
  }
  assert(!scene.compact_dialog(Mode::Title)&&!scene.compact_dialog(Mode::Roster));
  const auto assert_native=[&](const char* value){
   assert(scene.hud_label_index<=std::size(scene.hud_labels));
   for(unsigned slot=0;slot<scene.hud_label_index;++slot){
    const auto& label=scene.hud_labels[slot];
    if(std::strcmp(label.text,value))continue;
    assert(label.counts[0]+label.counts[1]>0);
    for(int page=0;page<2;++page)for(unsigned index=0;index<label.counts[page];++index){
     const auto& sprite=label.glyphs[page][index];
     assert(sprite.width==sprite.source_width&&sprite.height==sprite.source_height);
    }
    return;
   }
   assert(false);
  };
  for(bool danger:{false,true}){
   State run;start(run,42);Save fresh{};
   if(danger){run.hunt=Hunt::Approach;run.magnet=4;run.shield=2;}
   pxa::game::Frame packet(target,commands.bytes());scene.render(packet,run,fresh);
   assert(packet.submit());
   assert_native(danger?"快躲开":"轻点跳跃");
   assert_native("0/25");
  }
  for(auto mode:{Mode::Paused,Mode::Dead}){
   State dialog;start(dialog,42);dialog.mode=mode;dialog.death_t=3;dialog.failure=Failure::Caught;
   assert(scene.compact_dialog(mode));
   pxa::game::Frame packet(target,commands.bytes());scene.render(packet,dialog,save);
   assert(packet.submit()&&scene.hud_label_index>=5&&!scene.drawing_ui);
   if(mode==Mode::Dead)assert_native("被守陵豹抓住");
   else assert_native("返回主菜单");
  }
  screen.shape=0;assert(!scene.compact_dialog(Mode::Paused));
  screen.shape=2;scene.direct_hud=false;assert(!scene.compact_dialog(Mode::Dead));
  scene.display=nullptr;scene.width=296;scene.height=240;scene.safe_x=scene.safe_y=scene.hud_margin=0;
 }
 assert(scene.sync_page(target,false)&&scene.gallery_loaded&&!scene.tree_textures&&!scene.hud_skin_loaded&&!scene.hud_icons_loaded);
 assert(scene.sanctum_loaded&&scene.gallery_loaded);
 assert(!scene.paving_loaded[0]&&!scene.paving_loaded[1]&&!scene.paving_loaded[2]);
 deny_release=true;assert(scene.sync_page(target,true)&&scene.gallery_loaded&&scene.effects_loaded);
 deny_release=false;scene.runner_skin=0;assert(scene.upload(target));
 pxa::ui::CanvasCommands<4000> ui;pxa::ui::DisplayMetrics display;
 {
  pxa::Asset background(transport,3,{.kind=pxa::AssetKind::image,.width=256,.height=256});
  for(const auto [wide,high]:{std::pair{206,206},std::pair{480,854},std::pair{854,480}}){
   scene.width=wide;scene.height=high;display.width=wide;display.height=high;scene.display=&display;
   scene.configure_layout();scene.native_menu=true;scene.title_background=&background;
   assert(scene.upload(target,wide==206)&&scene.rich_art);
   scene.direct_hud=true;
   std::array<std::byte,1024> loading_commands{};
   size_t loading_size=0;
   for(int stage=0;stage<3;++stage){
    ui.reset();scene.overlay=stage==2?&ui:nullptr;
    auto packet=target.frame(commands);
    if(stage==0)scene.loading_logo(packet);else scene.render(packet,State{},save);
    assert(packet.submit()&&packet.bytes_used()>40&&packet.bytes_used()<1024);
    const auto body=commands.bytes().subspan(32,packet.bytes_used()-32);
    if(stage==0){
     loading_size=body.size();
     std::copy(body.begin(),body.end(),loading_commands.begin());
    }else assert(body.size()==loading_size&&std::equal(body.begin(),body.end(),loading_commands.begin()));
    const auto* mark=commands.bytes().data()+40;
    if(wide==206){
     assert(mark[0]==std::byte{5}&&mark[4]==std::byte{1}&&pxa::wire::get16(mark+8)==4);
    }else{
     assert(mark[0]==std::byte{3}&&mark[4]==std::byte{10});
     assert(pxa::wire::get16(mark+14)==192*16);
     assert(pxa::wire::get16(mark+8)==(wide/2-96)*16&&pxa::wire::get16(mark+10)==(high/2-32)*16);
     assert(pxa::wire::get16(mark+32)==(wide/2+96)*16&&pxa::wire::get16(mark+34)==(high/2+32)*16);
    }
    assert(stage!=2||ui.bytes_used()>0);
   }
   scene.sanctum_loaded=scene.rich_art=false;
   auto fallback=target.frame(commands);
   scene.loading_logo(fallback);
   assert(fallback.submit()&&commands.bytes()[40]==std::byte{5}&&commands.bytes()[44]==std::byte{1});
  }
  scene.overlay=nullptr;scene.title_background=nullptr;scene.native_menu=false;scene.direct_hud=false;
  scene.width=296;scene.height=240;display={};
  assert(scene.upload(target));
 }
 display.width=592;display.height=480;display.system_gestures.right=90;
 scene.display=&display;scene.configure_layout();const auto safe=scene.layout();
 assert(safe.pause.x+safe.pause.w<=scene.width-45&&safe.target(Mode::Running,safe.pause.cx(),safe.pause.cy(),0)==UiTarget::Pause);
 display={};scene.safe_x=scene.safe_y=scene.hud_margin=0;
 // Fit to the ink on all four edges, even after snapping small round-screen digits.
 scene.display=&display;display.shape=2;
 for(const char* text:{"4294967295","操作指南","4/55","返回主菜单"}){
  for(int align=0;align<3;++align)for(float font_size:{9.f,14.f,24.f}){
   const UiRect box{13.25f,7.75f,43.5f,9.5f};
   pxa::game::Frame packet(target,commands.bytes());scene.hud_label_index=0;
   scene.hud_text(packet,text,box,font_size,0xffffff,align);
   const auto& label=scene.hud_labels[0];
   assert(label.counts[0]+label.counts[1]>0);
   for(int page=0;page<2;++page)for(unsigned i=0;i<label.counts[page];++i){
    const auto& g=label.glyphs[page][i];
    assert(g.x>=box.x&&g.y>=box.y&&g.x+g.width<=box.x+box.w&&g.y+g.height<=box.y+box.h);
   }
  }
 }
 display.shape=0;
 unsigned peak_bytes=0,peak_faces=0,frames=0;
 for(auto dimensions: {std::pair{206,206},std::pair{296,240},std::pair{320,240},std::pair{240,240},std::pair{240,427},std::pair{480,854},std::pair{854,480}}){
  scene.width=dimensions.first;scene.height=dimensions.second;
  display.width=scene.width==240?480:scene.width;display.height=scene.height==427?854:scene.height;scene.display=&display;scene.overlay=&ui;
  for(int depth=0;depth<2;depth++)for(int quality=0;quality<2;quality++)for(unsigned seed=1;seed<=4;seed++){
   State s;start(s,seed);scene.runner_skin=seed%runner_count;scene.quality=quality;scene.depth=depth;scene.direct_hud=seed%2==0;scene.tree_textures=seed!=3;
   // A successful pilot never sees the full tackle and camera orbit.
   State caught;start(caught,seed);
   while(caught.mode==Mode::Running&&caught.distance<50)update(caught,1.f/60);
   assert(caught.failure==Failure::Caught&&caught.mode==Mode::Dead);
   for(int frame=0;frame<45;++frame){
    scene.time=caught.elapsed+caught.death_t;ui.reset();
    pxa::game::Frame packet(target,commands.bytes());scene.render(packet,caught,save);
    for(int index=0;index<scene.count;++index){
     const auto& face=scene.faces[index];
     if(face.layer!=2||face.material==Renderer::effect_material)continue;
     const auto& coords=face.xy;
     assert(int64_t(coords[4]-coords[0])*(coords[7]-coords[3])!=int64_t(coords[5]-coords[1])*(coords[6]-coords[2]));
    }
    if(scene.skipped||!packet.submit()){
     fprintf(stderr,"Tackle overflow: viewport=%dx%d depth=%d quality=%d seed=%u time=%g faces=%d bytes=%zu\n",scene.width,scene.height,depth,quality,seed,caught.death_t,scene.count,packet.bytes_used());
     return 1;
    }
    peak_bytes=std::max(peak_bytes,unsigned(packet.bytes_used()));peak_faces=std::max(peak_faces,unsigned(scene.count));frames++;
    update(caught,1.f/30);
   }
   for(int frame=0;frame<12000;frame++){
    if(s.hunt==Hunt::Approach&&s.hunt_time>.93f&&s.slide<=0)action(s,Action::Slide);
    if(s.next_turn-s.distance<12&&s.queued_turn!=s.turn_direction)action(s,s.turn_direction<0?Action::Left:Action::Right);
    if(s.next_turn-s.distance>=30){int wanted=route_lane(s.distance,coin_lane(coin_index(s.next_coin)));if(s.lane!=wanted)action(s,wanted<s.lane?Action::Left:Action::Right);}
    for(int i=0;i<s.count;i++){auto&o=s.objects[i];float left=o.distance-s.distance;if(o.passed||left<0||left>s.speed*.3f)continue;
     if(o.kind==Kind::Gate&&s.slide<=0)action(s,Action::Slide);
     if((o.kind==Kind::Rock||o.kind==Kind::Root||o.kind==Kind::Gap)&&s.jump_t<=0)action(s,Action::Jump);
    }
    update(s,1.f/60);assert(s.mode==Mode::Running);
    if(frame%16)continue;
    State snapshot=s;
    if(seed==4&&frame&&frame%64==0){
     snapshot.shield=11.9f;snapshot.magnet=11.8f;snapshot.rush=6;
     snapshot.feedback=Feedback::SealSet;snapshot.feedback_t=1.88f;
    }
    scene.time=s.elapsed;ui.reset();pxa::game::Frame packet(target,commands.bytes());scene.render(packet,snapshot,save);
    // Before the first power-up, layer one contains only the runner mesh.
    if(frame==0){
     unsigned surfaces=0;
     for(int i=0;i<scene.count;i++){
      const auto& face=scene.faces[i];if(face.layer!=1)continue;
      if(face.material==Renderer::stride_material){
       assert(scene.quality&&scene.compact_view()&&scene.stride_skin==scene.runner_skin);
       surfaces++;continue;
      }
      assert(face.material>=40&&face.material<56);surfaces++;
      const int tile=face.material-40;
      for(int v=0;v<4;v++){
       assert(face.uv[v*2]/512==tile%4);
       assert(face.uv[v*2+1]/512==tile/4);
      }
     }
     assert(surfaces>0);
    }
    if(scene.skipped)fprintf(stderr,"Overflow: depth=%d quality=%d seed=%u distance=%g faces=%d skipped=%u\n",depth,quality,seed,s.distance,scene.count,scene.skipped);assert(scene.skipped==0);auto submitted=packet.submit();
    if(!submitted)fprintf(stderr,"Packet failure: viewport=%dx%d depth=%d quality=%d seed=%u distance=%g faces=%d bytes=%zu error=%d\n",scene.width,scene.height,depth,quality,seed,s.distance,scene.count,packet.bytes_used(),int(submitted.error()));
    assert(submitted);assert(scene.direct_hud?scene.hud_label_index>0:ui.bytes_used()>0);
    peak_bytes=std::max(peak_bytes,unsigned(packet.bytes_used()));peak_faces=std::max(peak_faces,unsigned(scene.count));frames++;
   }
  }
 }
 printf("Render budget passed: %u sampled frames, 7 viewports, 2 qualities, depth/fallback, 4 seeds; peak %u/%zu faces, %u/49152 packet bytes\n",frames,peak_faces,std::size(scene.faces),peak_bytes);
}
