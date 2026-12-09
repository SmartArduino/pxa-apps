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
for(int band=0;band<2&&s.mode!=Mode::Roster&&!falling(s);band++){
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
struct Projected {
 V3 world;
 float distance;
 int16_t x,y;
 uint16_t depth;
 uint8_t outside,light;
};
Projected projected[explorer::vertex_count];
uint8_t lights[std::size(explorer::normals)];
const float lx=-1.25f*cy+1.3f*sy,lz=-1.25f*sy-1.3f*cy;
for(unsigned i=0;i<std::size(lights);i++){
 const auto& n=explorer::normals[i];
 lights[i]=uint8_t(std::clamp(int(4.9f+(n[0]*lx+n[1]*1.4f+n[2]*lz)/127.f),0,7));
}
auto light_at=[&](animation::Sample sample,unsigned i){
 return motion::mix(lights[sample.first[i].normal],lights[sample.second[i].normal],sample.fraction);
};
const float fall_time=falling(s)?std::clamp(s.death_t-(s.failure==Failure::MissedTurn?.32f:0.f),0.f,1.2f):0.f;
const float elevation=(s.mode==Mode::Dead?s.jump*(1-motion::smooth(0,.36f,s.death_t)):s.jump)-7.4f*fall_time*fall_time;
float gap_center=0;bool full_gap=false;
if(fall_time>0)for(unsigned j=0;j<s.count;++j){
 const auto& obstacle=s.objects[j];
 if(obstacle.kind==Kind::Gap&&std::abs(s.distance-obstacle.distance)<2*paving_length){
  gap_center=track::gap_joint(obstacle.distance);full_gap=true;break;
 }
}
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
 float dx=v.world.x-camera_x,dy=v.world.y-camera_height-bob,dz=v.world.z-camera_z;
 float forward=dx*view_sin+dz*view_cos;
 v.distance=forward*camera_pitch_cos-dy*camera_pitch_sin;
 if(v.distance<=1){v.outside=16;continue;}
 float scale=focal/v.distance,horizontal=(dx*view_cos-dz*view_sin)*scale;
 float vertical=-(dy*camera_pitch_cos+forward*camera_pitch_sin)*scale;
 float x=width*.5f+horizontal+vertical*roll,y=screen_y+vertical-horizontal*roll;
 v.outside=(x<0)|((x>width)<<1)|((y<0)<<2)|((y>height)<<3);
 v.x=int16_t(std::clamp(x,-1500.f,1500.f)*16);v.y=int16_t(std::clamp(y,-1500.f,1500.f)*16);
 v.depth=pxa::game::painter_depth_from_z(v.distance);
 // Terrain is painted first. Hide the submerged mesh behind the near lip.
 if(fall_time>0&&v.world.y<0){
  float t=camera_height/(camera_height-v.world.y);
  float x=camera_x+(v.world.x-camera_x)*t,z=travel+camera_z+(v.world.z-camera_z)*t;
  int lane=x<-.9f?-1:x>.9f?1:0;
  bool deck=std::abs(x)<2.9f&&z<s.next_turn+2.9f&&(road_lanes(z)&(1u<<(lane+1)));
  if(deck&&(!full_gap||z<track::gap_edge(gap_center,x,-1)||z>track::gap_edge(gap_center,x,1)))v.outside|=32;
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
if(s.shield>0||s.rush>0)for(int i=0;i<8;i++){
 float a=i*PI/4+time*.7f,b=a+.28f,r=.73f;
 float x=runner_x,y=s.jump+.96f,z=runner_z-.67f;
 uint32_t c=s.rush>0?0xffd487:0x83edca;
 face({x+cosf(a)*r,y+sinf(a)*r,z},{x+cosf(b)*r,y+sinf(b)*r,z},{x+cosf(b)*(r+.025f),y+sinf(b)*(r+.025f),z},{x+cosf(a)*(r+.025f),y+sinf(a)*(r+.025f),z},c,1.2f);
}

mesh_layer=0;
