// SPDX-License-Identifier: MIT
// Interpolate the Blender poses once per shared vertex. Mesh topology and atlas
// coordinates are immutable, including while a jump blends into a slide.
const auto pose=animation::playback(s,time,runner_skin);
const float yaw=s.mode==Mode::Roster?roster_yaw:pose.yaw;
const float cy=std::cos(yaw),sy=std::sin(yaw);
mesh_layer=3;
// The contact core recedes inside a lighter footprint as the feet leave the bridge.
const float airborne=std::clamp(s.jump/1.65f,0.f,1.f);
const uint32_t shadow_edge[]={0x76806a,0x827055,0x566773};
const uint32_t shadow_core[]={0x505b47,0x685a42,0x424e5a};
const bool supported=s.mode!=Mode::Roster&&!falling(s)&&on_bridge(s,runner_x,travel+runner_z);
if(supported&&effects_loaded){
 const float stretch=1.f+s.pose_slide*.67f;
 effect(Effect::Shadow,{runner_x,.03f,runner_z},1.37f-airborne*.44f,(.58f-airborne*.24f)*stretch,0x0b1822);
 if(!quality&&airborne<.5f)effect(Effect::Glow,{runner_x+.28f,.034f,runner_z+.18f},2.12f,.89f*stretch,0x243936);
 if(s.landing>0)effect(Effect::Ripple,{runner_x,.045f,runner_z},1.94f-6*s.landing,.72f-2*s.landing,0xdcc492);
}
for(int band=0;band<2&&supported&&!effects_loaded;band++){
 const float radius=band?.28f-.12f*airborne:.40f-.06f*airborne;
 const float stretch=1.02f+s.pose_slide*.92f;
 V3 edge[8];
 for(int i=0;i<8;i++){
  const float x=ring[8][i][0]*radius,z=ring[8][i][1]*radius*stretch;
  edge[i]={runner_x+x*cy+z*sy,.026f,runner_z+z*cy-x*sy};
 }
 for(int i=1;i<7;i+=2)face(edge[0],edge[i],edge[i+1],edge[i+2],band?shadow_core[theme]:shadow_edge[theme],1.f);
}
if(s.mode==Mode::Running&&s.pose_slide>.3f){
 // Low dust and heel trails follow the slide, without full-screen particles.
 for(int i=0;i<(quality?2:4);i++){float t=fmodf(s.slide_age*2.5f+i*.29f,1.f),side=i&1?1.f:-1.f;
  float x=runner_x+side*(.24f+t*.23f),z=runner_z-.3f-t*1.5f,y=.04f+t*.13f,r=.04f+t*.065f;
  face({x-r,y,z},{x,y+r,z},{x+r,y,z},{x,y-r,z},theme==2?0x7c9392:0xadab89,.8f);
 }
}

mesh_layer=1;
const float lamp=std::max(0.f,1.f-std::abs(std::remainder(travel-14.f,30.f))*.22f);
if(quality&&compact_view()&&stride_skin==runner_skin&&(s.mode==Mode::Running||s.mode==Mode::Paused)&&
   !pose.weight&&!pose.recovery_weight&&!pose.offset_weight&&!s.jump_t&&!s.pose_slide&&
   std::abs(s.road_yaw)<.001f&&std::abs(s.turn_lean)<.001f&&s.hunt!=Hunt::Leap&&s.hunt!=Hunt::Retreat){
 if(count>=int(std::size(faces))){++skipped;mesh_layer=0;return;}
 const float phase=animation::stride_phase(s,runner_skin);
 const int cell=int((phase-std::floor(phase))*16+.5f)%16;
 const float scale=focal/animation::stride_focal;
 const float center=width*.5f+(runner_x-camera_x)*focal/5.9f;
 const int16_t left=int16_t((center-16*scale)*16),right=int16_t((center+16*scale)*16);
 const int16_t top=int16_t((screen_y-animation::stride_top*scale)*16),bottom=int16_t(top+64*scale*16);
 auto& card=faces[count++];card.material=stride_material;card.layer=1;card.depth=5.9f;
 card.xy={left,top,right,top,right,bottom,left,bottom};
 card.depths.fill(depth?pxa::game::painter_depth_from_z(card.depth):0);
 card.light=cast_light(lamp>.48f||s.rush>0?7:6);
 for(int corner=0;corner<4;++corner){
  card.uv[corner*2]=int16_t((cell%8*32+(corner==1||corner==2?31:0))*16);
  card.uv[corner*2+1]=int16_t((cell/8*64+(corner>=2?63:0))*16);
 }
 mesh_layer=0;return;
}
Projected projected[explorer::vertex_count];
uint8_t lights[std::size(explorer::normals)];
const float ambient=s.mode==Mode::Roster?5.35f:5.05f+lamp*.86f+(s.rush>0?.75f:0.f);
const float key_x=theme==1?1.55f:-1.55f;
const float lx=key_x*cy+1.46f*sy,lz=key_x*sy-1.46f*cy;
for(unsigned i=0;i<std::size(lights);i++){
 const auto& n=explorer::normals[i];
 lights[i]=uint8_t(std::clamp(int(ambient+(n[0]*lx+n[1]*1.85f+n[2]*lz)/127.f),0,7));
}
auto light_at=[&](animation::Sample sample,unsigned i){
 return motion::mix(lights[sample.first[i].normal],lights[sample.second[i].normal],sample.fraction);
};
const float fall_time=falling(s)?std::clamp(s.death_t-(s.failure==Failure::MissedTurn?.32f:0.f),0.f,1.2f):0.f;
const float elevation=(s.mode==Mode::Dead?s.jump*(1-motion::smooth(0,.36f,s.death_t)):s.jump)-7.4f*fall_time*fall_time;
for(unsigned i=0;i<explorer::vertex_count;i++){
 const bool standing=s.mode==Mode::Roster;
 auto p=standing?motion::mul(animation::position(pose.stride.first[i]),1.f/explorer::units):animation::local_point(pose,i);
 if(runner_skin==1){p.x*=1.12f;p.y*=1.035f;}
 else if(runner_skin==2){p.x*=.95f;p.y*=.98f;}
 auto& v=projected[i];v.world={runner_x+p.x*cy+p.z*sy,elevation+p.y,runner_z+p.z*cy-p.x*sy};
 float light=standing?lights[pose.stride.first[i].normal]:light_at(pose.stride,i);
 if(pose.recovery_weight>0)light=motion::mix(light,light_at(pose.recovery,i),pose.recovery_weight);
 if(pose.weight>0)light=motion::mix(light,light_at(pose.action,i),pose.weight);
 if(pose.offset_weight>0)light+=(light_at(pose.offset,i)-lights[pose.reference[i].normal])*pose.offset_weight;
 v.light=uint8_t(std::clamp(int(light+.5f),0,7));
 if(actor_textures)v.light=cast_light(v.light);
 project(*this,v);
 // Terrain is painted first. Hide the submerged mesh behind the near lip.
 if(fall_time>0&&v.world.y<0){
  float t=camera_height/(camera_height-v.world.y);
  float x=camera_x+(v.world.x-camera_x)*t,z=travel+camera_z+(v.world.z-camera_z)*t;
  if(on_bridge(s,x,z))v.outside|=32;
 }
}
for(const auto& surface:explorer::faces){
 const auto& a=projected[surface.ids[0]];const auto& b=projected[surface.ids[1]];
 const auto& c=projected[surface.ids[2]];const auto& d=projected[surface.ids[3]];
 if(a.outside&b.outside&c.outside&d.outside)continue;
 if((a.outside|b.outside|c.outside|d.outside)&16){
  float uv[4][2];
  for(unsigned j=0;j<4;j++){
   uv[j][0]=(surface.uv[2*j]/16.f-(surface.tile%4)*32)/31.f;
   uv[j][1]=(surface.uv[2*j+1]/16.f-(surface.tile/4)*32-1)/30.f;
  }
  face(a.world,b.world,c.world,d.world,actor_colors[surface.tile],.95f,actor_textures?actor_material+surface.tile:-1,uv);
  continue;
 }
 const int64_t area=int64_t(c.x-a.x)*(d.y-b.y)-int64_t(c.y-a.y)*(d.x-b.x);
 if((surface.two_sided?std::abs(area):area)<5)continue;
 if(!covers_sample(a.y,b.y,c.y,d.y)||!covers_sample(a.x,b.x,c.x,d.x))continue;
 if(count>=int(std::size(faces))){++skipped;continue;}
 auto& out=faces[count++];
 out.xy={a.x,a.y,b.x,b.y,c.x,c.y,d.x,d.y};out.depths={a.depth,b.depth,c.depth,d.depth};
 out.shades={a.light,b.light,c.light,d.light};out.light=(a.light+b.light+c.light+d.light+2)/4;
 out.layer=mesh_layer;out.palette=uint8_t(208+surface.tile);
 if(!depth)out.depth=(a.distance+b.distance+c.distance+d.distance)*.25f;
 if(actor_textures){out.material=int8_t(actor_material+surface.tile);std::memcpy(out.uv.data(),surface.uv,sizeof(surface.uv));}
 else if(textures)out.material=-2;
 else{out.material=-1;out.color=rgb(lit(actor_colors[surface.tile],.36f+out.light*.105f,0));}
}

mesh_layer=0;
