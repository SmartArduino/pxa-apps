#include "../renderer.hpp"
#include "../player_animation.hpp"
#include <pxa/raster.h>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {
constexpr int sampling=3, width=32*sampling, height=64*sampling;
pxa_raster_target_t target{};
pxa_raster_resources_t resources{};
std::vector<uint8_t> slots[48];
std::vector<uint16_t> palette;
uint16_t pixels[height][width],depths[height][width];
}

namespace pxa {
Result<void> Transport::close(uint64_t) noexcept{return {};}
Result<uint32_t> Transport::io(uint64_t,uint32_t command,std::span<std::byte> bytes) noexcept {
 auto data=reinterpret_cast<uint8_t*>(bytes.data());
 if(command==0x100){
  pxa_raster_upload_view_t view{};
  assert(!pxa_raster_decode_upload(data,bytes.size(),&view));
  if(view.kind==2){
   auto& slot=slots[view.slot];slot.assign(view.payload,view.payload+view.payload_bytes);
   resources.textures[view.slot]={slot.data(),view.width,view.height};
  }else{
   palette.resize(view.payload_bytes/2);std::memcpy(palette.data(),view.payload,view.payload_bytes);
   resources.palette=palette.data();resources.palette_light_levels=view.height;
  }
 }else if(command==0x101){
  pxa_raster_draw_list_view_t list{};pxa_raster_telemetry_t telemetry{};
  assert(!pxa_raster_validate_draw_list(data,bytes.size(),&target,&resources,&list));
  pxa_raster_execute_draw_list(data,&list,&target,&resources,&telemetry);
 }
 return uint32_t(bytes.size());
}
}

static uint8_t texel(int left,int top){
 int samples=0,red=0,green=0,blue=0;
 for(int row=top;row<top+sampling;++row)for(int col=left;col<left+sampling;++col){
  const auto pixel=pixels[row][col];if(pixel==0xf81f)continue;
  red+=pixel>>11;green+=(pixel>>5)&63;blue+=pixel&31;++samples;
 }
 if(samples<4)return 0;
 int best=INT32_MAX;uint8_t index=0;
 for(int ink=1;ink<256;++ink){
  const auto color=palette[(relic::Renderer::cast_start+3)*256+ink];
  const int dr=red-samples*(color>>11),dg=green-samples*((color>>5)&63),db=blue-samples*(color&31);
  const int error=4*dr*dr+dg*dg+4*db*db;
  if(error<best){best=error;index=uint8_t(ink);}
 }
 return index;
}

int main(){
 static_assert(relic::explorer::Run.count==16&&relic::explorer::RangerRun.count==16&&relic::explorer::DiverRun.count==16);
 pxa::Transport bus;pxa::game::RenderInfo info{};
 resources.capabilities=info.capabilities=0xffffffff;info.max_draw_bytes=49152;info.max_textures=48;info.max_texture_dimension=256;
 pxa::game::Renderer host(bus,1,info);pxa::game::DrawBuffer<49152> commands;
 target.pixels=&pixels[0][0];target.depth_pixels=&depths[0][0];target.height=height;
 target.stride_pixels=target.depth_stride_pixels=target.width=width;
 relic::Renderer scene;scene.width=width;scene.height=height;scene.focal=relic::animation::stride_focal*sampling;
 scene.camera_z=-5.45f;scene.runner_z=0;scene.screen_y=relic::animation::stride_top*sampling;
 assert(scene.upload(host)&&scene.actor_textures&&scene.depth&&scene.cast_palette);
 for(unsigned skin=0;skin<relic::runner_count;++skin){
  assert(scene.set_runner_skin(host,skin));
  uint8_t atlas[128][256]{};
  for(int key=0;key<16;++key){
   relic::State state{};state.mode=relic::Mode::Running;
   state.elapsed=key*2*relic::motion::pi/(16*7.2f*relic::animation::cadence[skin]);
   scene.count=0;scene.runner(state);
   pxa::game::Frame frame(host,commands.bytes());frame.clear({0xf81f});
   for(int index=0;index<scene.count;++index){
    const auto& face=scene.faces[index];if(face.layer!=1)continue;
    std::array<pxa::game::Vertex,4> vertices{};
    for(int corner=0;corner<4;++corner){
     vertices[corner]={face.xy[corner*2],face.xy[corner*2+1],face.uv[corner*2],face.uv[corner*2+1],face.shades[corner],face.depths[corner]};
    }
    pxa::game::PolygonOptions options;options.affine_uv=options.lit_palette=true;
    frame.textured_depth_polygon({scene.skin_slots[skin]},vertices,options);
   }
   assert(frame.submit());
   unsigned coverage=0;
   for(int row=0;row<64;++row)for(int col=0;col<32;++col){
    const auto ink=texel(col*sampling,row*sampling);
    assert(!ink||(col>0&&col<31&&row>0&&row<63));
    coverage+=ink!=0;
    atlas[key/8*64+row][key%8*32+col]=ink;
   }
   assert(coverage>300);
  }
  assert(std::fwrite(atlas,1,sizeof(atlas),stdout)==sizeof(atlas));
 }
}
