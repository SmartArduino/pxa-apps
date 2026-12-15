// SPDX-License-Identifier: MIT
// Compare actual public SDK draw packets with/without conservative object
// rejection. Any visible prop incorrectly culled changes the encoded image.
#include "../renderer.hpp"
#include <pxa/game_upload.hpp>
#include <cassert>
#include <cstdio>
#include <cstring>
namespace pxa {
static bool limit_art=false;
static bool block_world=false;
static unsigned palette_limit=128;
static unsigned prop_limit=32768;
static void check_scenery_atlas(std::span<const std::byte> data){
 const int edge=data.size()==65536?256:128,scale=256/edge;
 assert(data.size()==size_t(edge*edge));
 for(int row=0;row<160/scale;++row)assert(data[row*edge]==data[(row+1)*edge-1]);
 for(int column=192/scale;column<edge;++column){
  const auto first=data[224/scale*edge+column];
  assert(first>=std::byte{239}&&first==data[(edge-1)*edge+column]);
 }
 for(int size=128/scale;size>=32/scale;size/=2){
  const int left=size==32/scale?128/scale:0;
  const int start=size==128/scale?160/scale:224/scale;
  for(int column=0;column<size;++column){
   const auto first=data[start*edge+left+column];
   assert(first!=std::byte{});
   for(int variant:{0,1})for(int row:{start,start+size/2-1})
    assert(first==data[row*edge+left+variant*size+column]);
  }
 }
}
Result<void> Transport::close(uint64_t) noexcept{return {};}
Result<uint32_t> Transport::io(uint64_t,uint32_t command,std::span<std::byte> bytes)noexcept{
 if(block_world&&command==0x100&&bytes[8]==std::byte{2}&&bytes[9]==std::byte{2})
  return std::unexpected(Error::resource_limit);
 if(command==0x100&&bytes.size()>palette_limit*512+game::Upload::header_bytes&&bytes[8]==std::byte{3})
  return std::unexpected(Error::resource_limit);
 if(command==0x100&&bytes[8]==std::byte{2}&&bytes[9]==std::byte{4}){
  for(unsigned index=0;index<16;++index)assert(bytes[game::Upload::header_bytes+index]==std::byte(208+index));
 }
 if(command==0x100&&bytes[8]==std::byte{2}&&bytes[9]>=std::byte{5}&&bytes[9]<=std::byte{7})
  check_scenery_atlas(bytes.subspan(game::Upload::header_bytes));
 if(limit_art&&command==0x100&&bytes[8]==std::byte{2}){
  const unsigned slot=std::to_integer<unsigned>(bytes[9]);
  if(prop_limit<32768&&(slot==9||slot==10||slot==15||(slot==8&&bytes.size()>prop_limit+game::Upload::header_bytes)))
   return std::unexpected(Error::resource_limit);
  if((slot>=5&&slot<=7&&bytes.size()>32768+game::Upload::header_bytes)||slot==17)
   return std::unexpected(Error::resource_limit);
 }
 return uint32_t(bytes.size());
}
}
using namespace relic;
static void check_baked_scene(pxa::game::Renderer& target){
 Renderer scene;pxa::game::DrawBuffer<49152> buffer;Save save;
 scene.width=scene.height=206;scene.quality=1;scene.direct_hud=true;
 pxa::block_world=true;
 assert(scene.upload(target,true)&&scene.paged&&!scene.textures);
 assert(scene.sync_page(target,true)&&scene.run_assets&&!scene.textures);
 pxa::block_world=false;
 scene.upload_details(target);
 assert(scene.textures&&scene.actor_textures&&scene.paving_loaded[0]&&scene.effects_loaded);
 assert(scene.sync_page(target,false)&&!scene.run_assets);
 assert(scene.upload(target)&&scene.effects_loaded&&scene.cast_palette);
 State state;start(state,42);state.distance=52;state.elapsed=6;state.count=0;
 auto render=[&]{
  pxa::game::Frame packet(target,buffer.bytes());scene.render(packet,state,save);
  assert(!scene.skipped&&packet.submit());
  for(int index=0;index<scene.count;++index){
   const auto& face=scene.faces[index];
   if(face.material<40)continue;
   auto valid=[&](unsigned level){return scene.cast_palette?level>=Renderer::cast_start&&level<Renderer::cast_start+Renderer::cast_rows:level<8;};
   assert(valid(face.light));
   if(face.material!=Renderer::stride_material)for(auto shade:face.shades)assert(valid(shade));
  }
 };
 auto count=[&](int material,int effect=-1){
  return std::count_if(scene.faces,scene.faces+scene.count,[&](const Face& face){
   return face.material==material&&(effect<0||face.palette==effect);
  });
 };
 for(unsigned skin=0;skin<runner_count;++skin){
  assert(scene.set_runner_skin(target,skin)&&scene.stride_skin==skin);
  for(bool depth:{false,true}){
   scene.depth=depth;render();assert(count(Renderer::stride_material)==1);
   assert(count(Renderer::effect_material,int(Renderer::Effect::Shadow))==1);
   state.jump_t=.44f;state.jump=1.6f;render();assert(!count(Renderer::stride_material));
   state.jump_t=state.jump=0;
  }
 }
 state.shield=2;state.count=1;state.objects[0]={52,2,Kind::Gap,false};render();
 assert(!count(Renderer::effect_material,int(Renderer::Effect::Shadow)));
 auto effects=[&](Renderer::Effect kind){return count(Renderer::effect_material,int(kind));};
 using enum Renderer::Effect;
 assert(effects(Ward)==1&&!effects(Shell));
 state.magnet=4;render();assert(effects(Ward)==1&&effects(Flux)==1&&!effects(Wake));
 state.rush=7;render();assert(effects(Ward)==1&&!effects(Flux)&&effects(Wake)==1&&effects(Ripple));
 scene.hud_skin_loaded=false;render();assert(effects(Shell)==1&&!effects(Ward)&&!effects(Wake));
 scene.effects_loaded=false;render();assert(!count(Renderer::effect_material));
 scene.hud_skin_loaded=scene.effects_loaded=true;
 state.shield=state.magnet=state.rush=0;state.count=0;scene.quality=0;render();
 assert(!effects(Ward)&&!effects(Flux)&&!effects(Wake)&&!count(Renderer::stride_material));
 pxa::limit_art=true;scene.quality=1;assert(scene.upload(target));
 assert(scene.stride_skin==runner_count);render();assert(!count(Renderer::stride_material));
 for(unsigned budget:{8192u,0u}){
  pxa::prop_limit=budget;
  assert(scene.upload(target)&&!scene.hud_skin_loaded&&!scene.rich_art);
  assert(!scene.sanctum_loaded);
  auto title=target.frame(buffer);
  scene.render(title,State{},save);
  assert(title.submit()&&title.bytes_used()>32+8&&scene.count>0);
  assert(!scene.tree_textures&&!scene.effects_loaded);
  assert(scene.prop_textures==bool(budget)&&scene.half_props==bool(budget));
  for(bool depth:{false,true}){
   scene.depth=depth;
   pxa::game::Frame packet(target,buffer.bytes());scene.render(packet,state,save);
   assert(packet.submit());
   bool used_props=false;
   for(size_t offset=32;offset<packet.bytes_used();){
    const auto* record=buffer.bytes().data()+offset;
    const auto size=pxa::wire::get16(record+2);
    assert(size>=8&&offset+size<=packet.bytes_used());
    if(record[0]==std::byte{3}&&record[4]==std::byte{8}){
     used_props=true;
     for(int corner=0;corner<4;++corner){
      assert(pxa::wire::get16(record+12+corner*12)<128*16);
      assert(pxa::wire::get16(record+14+corner*12)<64*16);
     }
    }
    offset+=size;
   }
   assert(used_props==bool(budget));
  }
 }
 pxa::prop_limit=32768;
 scene.upload_details(target);
 assert(scene.tree_textures&&scene.effects_loaded&&scene.prop_textures&&!scene.half_props);
 scene.width=512;scene.height=300;scene.quality=0;assert(scene.upload(target));
 pxa::limit_art=false;
 for(int theme=0;theme<3;++theme){
  state.distance=52+400*theme;state.next_turn=state.distance+120;render();
  assert(scene.paving_loaded[theme]&&scene.half_scenery[theme]);
  assert(count(34+theme)>0);
  bool gradient=false;
  for(int index=0;index<scene.count;++index){
   const auto& face=scene.faces[index];if(face.material<24||face.material>=30)continue;
   for(auto coord:face.uv)assert(coord>=0&&coord<=127*16);
   const int bank=80+12*((face.material-24)/2);
   for(auto shade:face.shades){
    assert(shade>=bank&&shade<bank+12);
    if(shade!=face.shades[0])gradient=true;
   }
  }
  assert(gradient);
 }
 state.distance=167;state.next_turn=180;
 for(int direction:{-1,1}){
  state.turn_direction=direction;render();
  assert(count(38)==1&&count(39)>0&&count(7)>0);
  for(int index=0;index<scene.count;++index){
   const auto& face=scene.faces[index];
   if(face.material==7)assert(face.light>=80&&face.light<92);
   if(face.material!=38&&face.material!=39)continue;
   assert((face.xy[2]-face.xy[0])*direction>0);
   assert(face.uv[0]==(192+32*(face.material-38))*16);
   assert(face.uv[2]-face.uv[0]==31*16&&face.uv[1]==255*16&&face.uv[5]==240*16);
  }
 }
 state.distance=56;state.count=1;state.objects[0]={61,2,Kind::Gap,false};render();
 assert(count(37)>0);
 for(int index=0;index<scene.count;++index){
  const auto& face=scene.faces[index];if(face.material!=37)continue;
  assert(face.light==118);
  for(auto coord:face.uv)assert(coord>=96*16&&coord<=127*16);
 }
 state.count=0;
 pxa::palette_limit=123;
 state.hunt=Hunt::Leap;state.hunt_time=.12f;
 assert(scene.upload(target)&&scene.scenery_palette&&!scene.cast_palette&&scene.guardian_texture&&scene.actor_textures);
 render();
 assert(count(56)>0);
 pxa::palette_limit=117;
 assert(scene.upload(target)&&scene.mist_palette&&!scene.scenery_palette&&!scene.cast_palette);
 render();
 pxa::palette_limit=8;
 assert(scene.upload(target)&&!scene.mist_palette&&!scene.cast_palette);
 render();
 for(int theme=0;theme<3;++theme)assert(!scene.paving_loaded[theme]&&!count(24+theme*2)&&!count(25+theme*2));
 pxa::palette_limit=128;
}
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
 pxa::game::Renderer probe(transport,2,info);
 check_baked_scene(probe);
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
   if(sample%5==3){s.objects[0].kind=Kind::Shield;s.objects[1].kind=Kind::Magnet;}
   reference.quality=culled.quality=quality;reference.depth=culled.depth=depth;reference.time=culled.time=s.elapsed;
   ui_a.reset();ui_b.reset();pxa::game::Frame fa(target_a,a.bytes()),fb(target_b,b.bytes());
   reference.render(fa,s,save);culled.render(fb,s,save);assert(fa.submit()&&fb.submit());
   if(fa.bytes_used()!=fb.bytes_used()||std::memcmp(a.bytes().data(),b.bytes().data(),fa.bytes_used())){
    for(size_t byte=0;byte<std::min(fa.bytes_used(),fb.bytes_used());++byte)if(a.bytes()[byte]!=b.bytes()[byte]){
     fprintf(stderr,"First differing byte %zu: %u vs %u\n",byte,unsigned(a.bytes()[byte]),unsigned(b.bytes()[byte]));break;
    }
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
 // The repeating portal lands at 359 m, one metre before the second
 // junction. The inside pillar would be in a lane of the outgoing arm.
 reference.width=480;reference.height=854;reference.quality=0;reference.depth=true;
 auto draws_portal=[&](const State& s){
  ui_a.reset();pxa::game::Frame packet(target_a,a.bytes());
  reference.render(packet,s,save);assert(packet.submit());
  const int center=reference.width*8;
  return std::any_of(reference.faces,reference.faces+reference.count,[&](const Face& f){
   // Only the portal's high jade keystone spans the middle of the viewport.
   return f.layer==0&&f.material==7&&f.xy[0]<center&&f.xy[2]>center&&f.xy[5]<reference.height*6;
  });
 };
 for(int direction:{-1,1}){
  State s;start(s,42);s.distance=346;s.elapsed=40;s.turn_direction=direction;
  s.next_turn=380;assert(draws_portal(s));
  s.next_turn=360;assert(!draws_portal(s));
  s.distance=361;s.next_turn=540;s.previous_turn=direction;s.road_yaw=-direction*motion::pi*.5f;
  assert(!draws_portal(s));
 }
 check_tree_approach(reference);
 assert(rejected>0);printf("Visibility passed: %u identical draw packets; %u whole props rejected before mesh construction; tree approach continuous\n",samples,rejected);
}
