// SPDX-License-Identifier: MIT
// Compare actual public SDK draw packets with/without conservative object
// rejection. Any visible prop incorrectly culled changes the encoded image.
#include "../renderer.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
namespace pxa {
Result<void> Transport::close(uint64_t) noexcept{return {};}
Result<uint32_t> Transport::io(uint64_t,uint32_t,std::span<std::byte>b)noexcept{return uint32_t(b.size());}
}
using namespace relic;
// Follow the same tree through the former sprite and frond-count cutoffs.
// Vertices use 1/16-pixel units. At these distances a 2 mm advance is
// subpixel even in the larger viewport.
static void check_tree_approach(Renderer& scene){
 scene.object_culling=false;
 for(int quality:{0,1})for(bool atlas:{true,false})for(float yaw:{0.f,.18f}){
  scene.quality=quality;scene.tree_textures=atlas;
  scene.width=quality?240:480;scene.height=quality?427:854;
  scene.focal=.98f*scene.width;scene.screen_y=.48f*scene.height;
  scene.view_cos=std::cos(yaw);scene.view_sin=std::sin(yaw);
  scene.camera_x=-4.65f*scene.view_sin;scene.camera_z=-4.65f*scene.view_cos;
  scene.roll=yaw*.1f;scene.mesh_layer=0;
  for(float x:{-5.f,5.f})for(int variant:{4,9})for(float z:{18.f,25.f,26.f}){
   scene.count=0;scene.tree(x,z+.001f,variant);
   std::array<Face,64> before;
   const int count=scene.count;
   assert(count>0&&count<=int(before.size()));
   std::copy_n(scene.faces,count,before.begin());
   scene.count=0;scene.tree(x,z-.001f,variant);
   assert(scene.count==count);
   for(int i=0;i<count;++i){
    assert(scene.faces[i].material==before[i].material);
    for(int j=0;j<8;++j)assert(std::abs(scene.faces[i].xy[j]-before[i].xy[j])<=16);
   }
  }
 }
}
int main(){
 pxa::Transport transport;pxa::game::RenderInfo info{};
 info.capabilities=0xffffffff;info.max_draw_bytes=49152;info.max_textures=48;info.max_texture_dimension=256;
 pxa::game::Renderer target_a(transport,1,info),target_b(transport,1,info);
 pxa::game::DrawBuffer<49152> a,b;Renderer reference,culled;
 assert(reference.upload(target_a)&&culled.upload(target_b));reference.object_culling=false;
 pxa::ui::CanvasCommands<4000> ui_a,ui_b;pxa::ui::DisplayMetrics display;Save save;
 reference.display=culled.display=&display;reference.overlay=&ui_a;culled.overlay=&ui_b;
 unsigned samples=0,rejected=0;
 for(auto size:{std::pair{296,240},std::pair{240,427},std::pair{120,213}}){
  reference.width=culled.width=size.first;reference.height=culled.height=size.second;
  display.width=size.first==296?296:480;display.height=size.second==240?240:854;
  for(int depth=0;depth<2;depth++)for(int quality=0;quality<2;quality++)for(int sample=0;sample<160;sample++){
   State s;start(s,42);s.heading=(sample/4)%4;s.distance=sample*7.37f;s.elapsed=4+s.distance/9;
   s.lane=sample%3-1;s.lane_x=s.lane*1.65f;s.next_turn=s.distance+80;
   if(sample%4==0){s.slide=.5f;s.pose_slide=1;}
   if(sample%4==1){s.jump_t=.45f;s.jump=1.6f;}
   if(sample%4==2){s.turns=1;s.turn_fx=sample&4?-.6f:.6f;s.turn_lean=s.turn_fx;s.road_yaw=-s.turn_fx*1.4f;s.next_turn=s.distance+175;}
   if(sample%4==3){s.next_turn=s.distance+9;s.queued_turn=s.turn_direction=sample&4?-1:1;s.turn_lean=s.turn_direction*.12f;s.road_yaw=s.turn_direction*.7f;}
   s.count=4;s.objects[0]={s.distance+4,-1,Kind::Rock,false};s.objects[1]={s.distance+20,2,Kind::Root,false};s.objects[2]={s.distance+37,2,Kind::Gate,false};s.objects[3]={s.distance+55,2,Kind::Gap,false};
   if(sample==0){s.count=0;s.elapsed=.5f;}
   reference.quality=culled.quality=quality;reference.depth=culled.depth=depth;reference.time=culled.time=s.elapsed;
   ui_a.reset();ui_b.reset();pxa::game::Frame fa(target_a,a.bytes()),fb(target_b,b.bytes());
   reference.render(fa,s,save);culled.render(fb,s,save);assert(fa.submit()&&fb.submit());
   if(fa.bytes_used()!=fb.bytes_used()||std::memcmp(a.bytes().data(),b.bytes().data(),fa.bytes_used())){
    fprintf(stderr,"Visibility mismatch: %dx%d depth=%d quality=%d distance=%.2f sizes=%u/%u faces=%d/%d rejected=%u\n",size.first,size.second,depth,quality,s.distance,unsigned(fa.bytes_used()),unsigned(fb.bytes_used()),reference.count,culled.count,culled.culled_objects);return 1;
   }
   assert(!reference.skipped&&!culled.skipped);rejected+=culled.culled_objects;samples++;
  }
 }
 // Passing a gate changes only its gameplay bookkeeping. The beam must
 // retain its textured faces all the way from the distance cutoff to the camera.
 for(bool use_depth:{false,true})for(float dz:{38.f,24.1f,23.9f,.5f,-.8f,-2.f}){
  State s;start(s,42);s.distance=103;s.elapsed=12;
  s.count=1;s.objects[0]={s.distance+dz,2,Kind::Gate,false};
  reference.width=culled.width=480;reference.height=culled.height=854;
  reference.depth=culled.depth=use_depth;reference.quality=culled.quality=0;
  ui_a.reset();ui_b.reset();
  pxa::game::Frame fa(target_a,a.bytes()),fb(target_b,b.bytes());
  reference.render(fa,s,save);s.objects[0].passed=true;culled.render(fb,s,save);
  assert(fa.submit()&&fb.submit()&&fa.bytes_used()==fb.bytes_used());
  assert(!std::memcmp(a.bytes().data(),b.bytes().data(),fa.bytes_used()));
  // The top rear edge is the last part of this straight-on beam to leave
  // the bottom of the portrait viewport as the runner passes underneath.
  const float dy=1.82f-culled.camera_height-culled.bob;
  const float dz_back=dz+.30f-culled.camera_z;
  const float camera_depth=dz_back*culled.camera_pitch_cos-dy*culled.camera_pitch_sin;
  const float top_y=culled.screen_y-culled.focal*(dy*culled.camera_pitch_cos+dz_back*culled.camera_pitch_sin)/camera_depth;
  const auto beam=std::find_if(culled.faces,culled.faces+culled.count,
    [](const Face& f){return f.layer==2&&f.material==11;});
  assert((beam!=culled.faces+culled.count)==(top_y<culled.height));
  if(beam!=culled.faces+culled.count){
   if(dz<5.f)assert(beam->light<8);
   if(dz>35.f)assert(beam->light>=8);
  }
 }
 // Track a full row and a narrow row through the former 24/36 m cutoffs.
 // Track the near right corner shared by both the split and whole-row meshes.
 for(int row:{25,80})for(int quality:{0,1})for(bool atlas:{true,false}){
  int material=-1;
  reference.quality=quality;reference.paving_loaded[0]=atlas;
  const float anchor=paving_origin+row*paving_length;
  for(float dz:{36.01f,35.99f,24.01f,23.99f,12.f}){
   State s;start(s,42);s.distance=anchor-dz;s.elapsed=9;s.next_turn=s.distance+120;
   ui_a.reset();pxa::game::Frame packet(target_a,a.bytes());reference.render(packet,s,save);
   const float right=(road_lanes(anchor)&4)?2.9f:.9f;
   const float dy=.01f-reference.camera_height-reference.bob,dz_cam=dz-paving_length*.5f-reference.camera_z;
   const float scale=reference.focal/(dz_cam*reference.camera_pitch_cos-dy*reference.camera_pitch_sin);
   const float x=reference.width*.5f+right*scale;
   const float y=reference.screen_y-(dy*reference.camera_pitch_cos+dz_cam*reference.camera_pitch_sin)*scale;
   auto end=reference.faces+reference.count;
   auto tile=std::find_if(reference.faces,end,[&](const Face& f){
    return f.layer==0&&(atlas?f.material>=24:f.material==0)&&
           std::abs(f.xy[2]-x*16.f)<1.5f&&std::abs(f.xy[3]-y*16.f)<1.5f;
   });
   assert(tile!=end);
   if(material<0)material=tile->material;
   assert(material==tile->material&&packet.submit());
  }
 }
 // At the apex the same world can be described in the incoming or outgoing
 // coordinate frame. Both descriptions must project the same paving and trees.
 for(int direction:{-1,1})for(int quality:{0,1}){
  State s;start(s,42);s.distance=s.next_turn=180.f;s.elapsed=20;
  s.road_yaw=.67f*direction;s.turn_lean=.5f*direction;s.turn_direction=direction;
  reference.tree_textures=culled.tree_textures=true;
  reference.paving_loaded[0]=culled.paving_loaded[0]=true;
  reference.quality=culled.quality=quality;reference.width=culled.width=quality?240:480;
  reference.height=culled.height=quality?427:854;
  ui_a.reset();ui_b.reset();
  pxa::game::Frame fa(target_a,a.bytes()),fb(target_b,b.bytes());
  reference.render(fa,s,save);
  s.next_turn+=section_length;s.previous_turn=direction;s.turn_fx=float(direction);
  s.road_yaw-=direction*motion::pi*.5f;s.heading=(4+direction)%4;s.turns=1;
  culled.render(fb,s,save);assert(fa.submit()&&fb.submit());
  auto scenery=[](const Face& f){return f.layer==0&&(f.material==16||f.material==17||(f.material>=24&&f.material<30));};
  int before=0,after=0;
  for(int j=0;j<culled.count;++j)after+=scenery(culled.faces[j]);
  for(int i=0;i<reference.count;++i){
   const auto& face=reference.faces[i];if(!scenery(face))continue;
   ++before;
   auto same=[&](const Face& other){
    if(other.material!=face.material||other.uv!=face.uv)return false;
    for(int j=0;j<8;++j)if(std::abs(other.xy[j]-face.xy[j])>1)return false;
    return true;
   };
   assert(std::any_of(culled.faces,culled.faces+culled.count,same));
  }
  assert(before==after&&before>10);
 }
 check_tree_approach(reference);
 assert(rejected>0);printf("Visibility passed: %u identical draw packets; %u whole props rejected before mesh construction; tree approach continuous\n",samples,rejected);
}
