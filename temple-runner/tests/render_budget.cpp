// SPDX-License-Identifier: MIT
// Native packet/geometry audit with the real public SDK encoder. The transport
// accepts packets locally; this does not replace the simulator raster checks.
#include "../renderer.hpp"
#include <pxa/game_upload.hpp>
#include <cassert>
#include <cstdio>
#include <cmath>
namespace pxa {
Result<void> Transport::close(uint64_t) noexcept {return {};}
Result<uint32_t> Transport::io(uint64_t,uint32_t,std::span<std::byte> bytes) noexcept {return uint32_t(bytes.size());}
}
using namespace relic;
int main(){
 pxa::Transport transport;pxa::game::RenderInfo info{};
 info.capabilities=0xffffffff;info.max_draw_bytes=49152;info.max_textures=48;info.max_texture_dimension=256;
 pxa::game::Renderer target(transport,1,info);pxa::game::DrawBuffer<49152> commands;
 Renderer scene;assert(scene.upload(target)&&scene.actor_textures);Save save;
 pxa::ui::CanvasCommands<4000> ui;pxa::ui::DisplayMetrics display;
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
