// SPDX-License-Identifier: MIT
#include <pxa/app.hpp>
#include <pxa/events.hpp>
#include <pxa/ui_display.hpp>
#include "../common/cpp/audio.hpp"
#include "core.hpp"
#include "renderer.hpp"
#include "player_pose.hpp"
#include <ctime>
#include "soundscape.hpp"
#include <algorithm>
#include <cstdio>
namespace {
using namespace relic;
struct TempleRunner {
 static constexpr pxa::game::LoopOptions loop_options{16667,16,4};
 pxa::Context* ctx=nullptr;
 pxa::ui::DisplayMetrics display;
 State state;Save progress;
 Renderer scene;
 arcade::AudioBank audio;
 Soundscape sounds;
 uint64_t audio_us=0,music_instance=0,music_retry_us=0;
 uint8_t warm_sound=0;
 std::optional<pxa::game::Renderer> target;
 pxa::game::DrawBuffer<49152> commands;
 pxa::input::Controller pad;
 std::optional<pxa::Asset> title_art,background_art,heading_art,action_art,controls_art,inscription_art,hd_art;
 std::array<std::optional<pxa::Asset>,9> panel_art;
 std::array<std::optional<pxa::Asset>,3> button_art;
 enum class TitleAspect {None,Square,Portrait,Landscape};
 struct TitleBackdrop {
  TitleAspect aspect=TitleAspect::None;
  int tier=0;
  bool operator==(const TitleBackdrop&)const=default;
 };
 TitleBackdrop title_backdrop;
 bool art_loading=false,base_art_ready=false,interface_ready=false;int art_state=-3,heading_variant=0,action_variant=-1;
 struct PointerHandler {
  TempleRunner* owner=nullptr;
  void operator()(const pxa::ui::CanvasPointer& p) const {if(owner)owner->pointer_event(p);}
 };
 pxa::ui::CanvasRef native_ui,hud_ui,hd_ui;
 pxa::ui::State<bool> hud_only{false};
 pxa::ui::State<bool> hud_overlay{false};
 bool hd_supported=false,hd_attempted=false,hd_failed=false;
 uint64_t hd_interval=100000;
 HudPriority hd_priority{};
 pxa::ui::CanvasCommands<4000> ui_commands,ui_previous;
 uint64_t ui_last_us=0;Mode ui_mode=Mode::Help;bool ui_has_previous=false;
 auto view(){
  using namespace pxa::ui;
  return Stack(
   When(hud_only,
    [this]{
     return Stack(When(hud_overlay,[this]{
      const auto band=scene.canvas_box({0,0,float(scene.width),hd_layout().hud_bottom()+2*scene.ui_scale()});
      return Overlay(Canvas(hd_ui).input_only().fill().fill_height()).frame(band);
     },[]{return Stack().frame({0,0,1,1});}),
      Canvas(hud_ui).input_only().on_pointer(PointerHandler{this}).fill().fill_height()).fill().fill_height();
    },
    [this]{return Overlay(Canvas(native_ui).input_only().on_pointer(PointerHandler{this})).fill().fill_height();}
   ).fill_height()
  ).fill().fill_height().background(0x00000000u);
 }
 uint64_t last_us=0,perf_us=0,frame_id=0,next_present_us=0;float accumulator=0;
 bool initializing=false,loaded=false,save_pending=false,dirty=false,gesture=false,moved=false,ready=false,music_requested=false;
 unsigned detail_retry_frames=0;
 unsigned pending_runner=runner_count,preview_retries=0;
 bool reported_submit_error=false,logo_submitted=false;
 float drag_start_yaw=0;bool rotating_runner=false,roster_view_dirty=false;
 UiPress press;
 uint8_t pointer=0;uint64_t rejected=0;
 pxa::Result<void> on_start(pxa::Context& c,std::span<const std::byte> config){
  ctx=&c;scene.display=&display;if(auto m=pxa::ui::decode_start_display(config))display=*m;
  if(auto features=pxa::ui::decode_start_ui_capabilities(config))
   hd_supported=features->supports(pxa::ui::UiFeature::sized_text);
  auto fullscreen=c.window().fullscreen(pxa::WindowBarMode::hidden,pxa::WindowBarMode::hidden);if(!fullscreen)return fullscreen;
  if(display.shape==2)hud_only.set(true);
  else audio.start(c,-3*256,{1200,0,256});
  return c.tasks().start(start_render());
 }
 pxa::Task<void> start_render(){
  if(display.shape==2){
   audio.context=ctx;
   (void)co_await audio.open(-3*256,{1200,0,256});
  }
  auto saved=co_await load();if(!saved)co_return std::unexpected(saved.error());
  auto renderer=co_await initialize();if(!renderer)co_return std::unexpected(renderer.error());
  auto art=co_await load_art();if(!art)co_return std::unexpected(art.error());
  interface_ready=true;ui_has_previous=false;draw();
  co_return pxa::Result<void>{};
 }
 int desired_art()const{
  if(state.mode==Mode::Running||death_sequence(state)||scene.compact_dialog(state.mode))return -4;
  if(state.mode==Mode::Journal||(state.mode==Mode::Roster&&scene.paged))return -1;
  if(state.mode==Mode::Title||state.mode==Mode::Roster)return -2;
  return state.mode==Mode::Paused?0:state.mode==Mode::Help?1:state.record?3:2;
 }
 bool wants_hd()const{return hd_supported&&!hd_failed&&display.shape!=2&&std::min(display.width,display.height)>=450;}
 UiLayout hd_layout()const{return scene.layout();}
 bool hd_play()const{return state.mode==Mode::Running&&wants_hd()&&hd_art.has_value();}
 TitleBackdrop desired_backdrop()const{
  if(ui_wide_title(scene.width,scene.height,display.shape==2))
   return {TitleAspect::Landscape,display.width<=320&&display.height<=180?0:display.width<=512&&display.height<=288?1:2};
  if(display.shape!=2&&display.height>display.width)
   return {TitleAspect::Portrait,display.width<=180&&display.height<=320?0:display.width<=288&&display.height<=512?1:2};
  return {TitleAspect::Square,0};
 }
 int desired_heading()const{return std::min(display.width,display.height)>600?96:48;}
 bool art_needs_sync()const{
  const int requested=desired_art();
  return art_state!=requested||(requested==-4&&wants_hd()&&!hd_attempted)||
         (art_state>=0&&heading_variant!=desired_heading())||
         (art_state==-2&&title_backdrop!=desired_backdrop());
 }
 pxa::Task<void> sync_art(){
  if(art_loading)co_return pxa::Result<void>{};art_loading=true;
  while(art_needs_sync()){
   const int requested=desired_art();art_state=requested;
   const auto backdrop=desired_backdrop();
   const int lettering=requested==-2?0:requested==0?1:requested>=2?2:-1;
   const bool retire_backdrop=requested!=-2||title_backdrop!=backdrop;
   const bool retire_lettering=lettering!=action_variant;
   if((requested==-2||requested==-1)&&ready&&target)sync_page(false);
   scene.heading_skins.fill(nullptr);heading_art.reset();
   if(retire_backdrop){
    scene.title_background=nullptr;background_art.reset();
    title_backdrop=requested==-2?backdrop:TitleBackdrop{};
   }
   if(requested!=-2){scene.title_logo=nullptr;title_art.reset();}
   if(retire_lettering){scene.action_lettering=nullptr;action_art.reset();action_variant=lettering;}
   if(requested!=-4){scene.hd_hud=nullptr;hd_art.reset();hd_attempted=false;}
   if(requested<2||scene.paged){scene.hud_lettering=nullptr;inscription_art.reset();}
   for(unsigned i=0;i<button_art.size();++i){
    if(requested==-4){scene.button_slices[i]=nullptr;button_art[i].reset();}
    else if(!button_art[i]){
     char path[40];snprintf(path,sizeof(path),"assets/ui/button-%u.pxr",i);
     auto tile=co_await ctx->assets().load(pxa::AssetKind::image,path);
     if(tile){button_art[i].emplace(std::move(*tile));scene.button_slices[i]=&*button_art[i];}
    }
   }
   if(requested!=desired_art())continue;
   if(requested==-4&&ready&&target)sync_page(true);
   if(requested==-4&&wants_hd()&&!hd_art){
    auto art=co_await ctx->assets().load(pxa::AssetKind::image,"assets/ui/hud-hd.pxr");
    if(art){
     hd_art.emplace(std::move(*art));scene.hd_hud=&*hd_art;
    }else{
     hd_failed=true;
     (void)ctx->log().write(pxa::LogLevel::warning,"RELIC HD HUD asset unavailable");
    }
    hd_attempted=true;
   }
   if(requested!=desired_art())continue;
   if(requested>=2&&!scene.paged&&!inscription_art){
    auto art=co_await ctx->assets().load(pxa::AssetKind::image,"assets/ui/hud-type.pxr");
    if(art){inscription_art.emplace(std::move(*art));scene.hud_lettering=&*inscription_art;}
   }
   if(requested!=desired_art())continue;
   if(lettering>=0&&!action_art){
    char path[40];snprintf(path,sizeof(path),"assets/ui/action-%d.pxr",lettering);
    auto art=co_await ctx->assets().load(pxa::AssetKind::image,path);
    if(art){action_art.emplace(std::move(*art));scene.action_lettering=&*action_art;}
   }
   if(requested!=desired_art())continue;
   // Keep the last complete Canvas visible until its replacement is ready.
   if(requested==-2){
    if(!title_art){auto art=co_await ctx->assets().load(pxa::AssetKind::image,"assets/ui/title-compact.pxr");
     if(art){title_art.emplace(std::move(*art));scene.title_logo=&*title_art;}
     else (void)ctx->log().write(pxa::LogLevel::warning,"RELIC title artwork fallback");}
    if(requested!=desired_art())continue;
    if(retire_backdrop){
     const char* name=backdrop.aspect==TitleAspect::Landscape?"landscape":backdrop.aspect==TitleAspect::Portrait?"background":"square";
     constexpr const char* suffixes[]={"","-medium","-large"};
     for(int tier=backdrop.tier;tier>=0&&backdrop==desired_backdrop()&&requested==desired_art();--tier){
      char path[64];snprintf(path,sizeof(path),"assets/ui/title-%s%s.pxr",name,suffixes[tier]);
      auto art=co_await ctx->assets().load(pxa::AssetKind::image,path);
      if(!art&&(tier==1||scene.paged)&&(art.error()==pxa::Error::quota_exceeded||art.error()==pxa::Error::resource_limit)&&requested==desired_art()){
       if(state.mode==Mode::Title){
        show_loading_logo();
        if(logo_submitted&&interface_ready&&native_ui.mounted()){
         ui_commands.reset();
         if(native_ui.present(ui_commands))ui_has_previous=false;
        }
       }else draw(true);
       art=co_await ctx->assets().load(pxa::AssetKind::image,path);
      }
      if(!art)continue;
      background_art.emplace(std::move(*art));scene.title_background=&*background_art;
      const auto& image=background_art->descriptor();
      char message[96];snprintf(message,sizeof(message),"RELIC title background=%ux%u tier=%d requested=%d",image.width,image.height,tier,backdrop.tier);
      (void)ctx->log().write(pxa::LogLevel::info,message);
      break;
     }
     if(!background_art&&backdrop==desired_backdrop()&&requested==desired_art()){
      if(scene.paged&&ready&&target&&!scene.sanctum_loaded)scene.upload_details(*target);
      (void)ctx->log().write(pxa::LogLevel::warning,"RELIC title background fallback");
     }
    }
   }else if(requested>=0){
    heading_variant=desired_heading();
    char path[64];snprintf(path,sizeof(path),"assets/ui/heading-%d-%d.pxr",heading_variant,requested);
    auto art=co_await ctx->assets().load(pxa::AssetKind::image,path);
    if(!art&&(art.error()==pxa::Error::quota_exceeded||art.error()==pxa::Error::resource_limit)&&requested==desired_art()){
     draw(true);
     art=co_await ctx->assets().load(pxa::AssetKind::image,path);
    }
    if(art){heading_art.emplace(std::move(*art));scene.heading_skins[requested]=&*heading_art;scene.heading_pixels=heading_variant;}
    else {char message[96];snprintf(message,sizeof(message),"RELIC heading font fallback error=%d path=%s",int(art.error()),path);(void)ctx->log().write(pxa::LogLevel::warning,message);}
   }
  }
  art_loading=false;ui_has_previous=false;draw();
  (void)ctx->log().write(pxa::LogLevel::info,"RELIC interface artwork ready");co_return pxa::Result<void>{};
 }
 pxa::Task<void> load_art(){
  for(unsigned i=0;i<9;i++){
   char path[40];snprintf(path,sizeof(path),"assets/ui/panel-%u.pxr",i);
   auto panel=co_await ctx->assets().load(pxa::AssetKind::image,path);
   if(panel){panel_art[i].emplace(std::move(*panel));scene.panel_slices[i]=&*panel_art[i];}
  }
  auto controls=co_await ctx->assets().load(pxa::AssetKind::image,"assets/ui/controls.pxr");
  if(controls){controls_art.emplace(std::move(*controls));scene.controls=&*controls_art;}
  base_art_ready=true;ui_has_previous=false;draw();
  co_return co_await sync_art();
 }
 pxa::Task<void> load(){
  std::array<std::byte,24> data{};auto r=co_await ctx->storage().get("progress",data);
  if(r&&(*r==20||*r==24)&&pxa::wire::get32(data.data())==0x524c4331){
   progress.best=pxa::wire::get32(data.data()+4);progress.coins=pxa::wire::get32(data.data()+8);progress.runs=pxa::wire::get32(data.data()+12);
   progress.quality=std::clamp(int(data[16]),0,1);progress.sound=std::clamp(int(data[17]),0,1);
  }
  if(r&&*r==24&&pxa::wire::get32(data.data())==progress.magic)scene.medal_bits=pxa::wire::get32(data.data()+20)&((1u<<medal_count)-1);
  restore_roster(progress,uint8_t(data[18]),uint8_t(data[19]));scene.runner_skin=progress.selected;sounds.runner=progress.selected;
  sounds.enable(progress.sound);
  loaded=(!r&&r.error()==pxa::Error::not_found)||(r&&(*r==20||*r==24)&&pxa::wire::get32(data.data())==0x524c4331);
  char message[100];snprintf(message,sizeof(message),"RELIC loaded best=%u coins=%u quality=%u sound=%u writable=%d",progress.best,progress.coins,progress.quality,progress.sound,loaded);(void)ctx->log().write(pxa::LogLevel::info,message);scene.quality=progress.quality;draw();co_return pxa::Result<void>{};}
 pxa::Task<void> save(){save_pending=true;dirty=false;std::array<std::byte,24> data{};
  pxa::wire::put32(data.data(),progress.magic);pxa::wire::put32(data.data()+4,progress.best);pxa::wire::put32(data.data()+8,progress.coins);pxa::wire::put32(data.data()+12,progress.runs);data[16]=std::byte(progress.quality);data[17]=std::byte(progress.sound);data[18]=std::byte(progress.unlocked);data[19]=std::byte(progress.selected);
  pxa::wire::put32(data.data()+20,scene.medal_bits);
  auto r=co_await ctx->storage().set("progress",data);if(!r)dirty=true;save_pending=false;
  (void)ctx->log().write(pxa::LogLevel::info,r?"RELIC saved":"RELIC save failed");co_return pxa::Result<void>{};}
 void checkpoint(){dirty=true;if(loaded&&!save_pending)(void)ctx->tasks().start(save());}
 pxa::Task<void> initialize(){initializing=true;ready=false;logo_submitted=false;hud_overlay.set(false);target.reset();
  const bool round=display.shape==2;
  const bool tall=display.height>display.width&&!round;
  const int preferred=ui_scene_divisor(display.width,display.height);
  int portrait_scales[4]{},num_scales=0;
  if(tall){
   for(int step=0;step<4;++step){
    const int n=(preferred-1+step)%4+1;
    if(display.width%n==0&&display.height%n==0)portrait_scales[num_scales++]=n;
   }
  }
  const int max_reduction=preferred==1?2:preferred==2?1:0;
  for(int attempt=0;attempt<(tall?num_scales+2:round?3:2*(max_reduction+1));attempt++){
   if(round&&scene.quality&&attempt==0)continue;
   // Keep explicit landscape targets at 1x, 2x or 4x the display fit.
   const int divisor=preferred<<(attempt%(max_reduction+1));
   pxa::game::RenderOptions o;
   o.width=uint16_t(std::max(1u,display.width/divisor));
   o.height=uint16_t(std::max(1u,display.height/divisor));
   if(tall){
    if(attempt<num_scales){
     o.width=o.height=0;o.scale=uint8_t(portrait_scales[attempt]);
    }else{
     o.width=display.width;o.height=display.height;
    }
   }else if(round){
    // The Watcher presents an arbitrary explicit size at 1:1. Negotiated 2x
    // maps a 206-square surface to all 412 display pixels on each axis.
    if(attempt<2){
     o.width=o.height=0;o.scale=2;
    }else{
     o.width=uint16_t(display.width);o.height=uint16_t(display.height);
    }
   }
   o.buffers=2;o.direct_scanout=true;o.max_draw_bytes=49152;
   o.scratch=(tall?attempt<=num_scales:round?attempt==0:attempt<=max_reduction)?pxa::game::Scratch::depth16:pxa::game::Scratch::none;
   // On a multicore Host the queued path can rasterize the previous frame
   // while the Guest projects the next one. Keep the borrowed path on a Host
   // whose memory budget cannot fit the command queue.
   o.borrow_commands=round;
   auto r=co_await ctx->game().create(o);
   if(r)target.emplace(std::move(*r));
   else{
    o.borrow_commands=!o.borrow_commands;auto fallback_target=co_await ctx->game().create(o);
    if(!fallback_target)continue;
    target.emplace(std::move(*fallback_target));
   }
   scene.width=o.width?o.width:target->info().render_width;
   scene.height=o.height?o.height:target->info().render_height;
   scene.depth=o.scratch==pxa::game::Scratch::depth16;
   scene.configure_layout();
   if(!scene.upload(*target,round)||(round&&attempt==0&&(!scene.textures||!scene.cast_palette||!scene.actor_textures))){target.reset();continue;}
   scene.direct_hud=target->supports(pxa::game::RenderCapability::sprite_batch);
   detail_retry_frames=0;
   if(state.mode==Mode::Running||state.mode==Mode::Paused||state.mode==Mode::Dead)sync_page(true);
   ready=true;ui_has_previous=false;break;
  }
  initializing=false;
  if(!ready){
   (void)ctx->log().write(pxa::LogLevel::error,"RELIC cannot allocate renderer or base atlases");
   co_return std::unexpected(pxa::Error::resource_limit);
  }
  if(!interface_ready)show_loading_logo();
  log_resources();last_us=0;draw();
  char b[160];snprintf(b,sizeof(b),"RELIC ready display=%ux%u render=%dx%d quality=%d depth=%d art=%d gallery=%d hud=%d skies=%d%d%d fx=%d stride=%d cast=%d guardian=%d",display.width,display.height,scene.width,scene.height,scene.quality,scene.depth,scene.rich_art,scene.gallery_loaded,scene.hud_skin_loaded,scene.scenery_palette&&scene.paving_loaded[0],scene.scenery_palette&&scene.paving_loaded[1],scene.scenery_palette&&scene.paving_loaded[2],scene.effects_loaded,scene.stride_skin==scene.runner_skin,scene.cast_palette,scene.guardian_texture);(void)ctx->log().write(pxa::LogLevel::info,b);
  co_return pxa::Result<void>{};
 }
 void stop_sounds(){if(audio.session)for(unsigned i=0;i<sounds.pending.size();i++)(void)audio.session->control_sound(pxa::SoundTrack(i),pxa::MusicAction::stop);}
 void stop_music(){music_requested=false;music_instance=0;if(audio.session)(void)audio.session->control_music(pxa::MusicAction::stop);}
 void toggle_sound(){
  progress.sound^=1;sounds.enable(progress.sound);
  if(!progress.sound){stop_sounds();stop_music();}
  else sounds.request(Cue::Confirm,audio_us);
  (void)ctx->log().write(pxa::LogLevel::info,progress.sound?"RELIC audio enabled=1":"RELIC audio enabled=0");
  checkpoint();draw();
 }
 Cue cached_feature=Cue::None;
 const pxa::Asset* prepare_sound(Cue cue){
  if(((cue>=Cue::ScoutStart&&cue<=Cue::Trip)||cue==Cue::Grab)&&cached_feature!=cue){
   if(cached_feature!=Cue::None)audio.release(uint8_t(cached_feature));
   cached_feature=cue;
  }
  return audio.prepare(uint8_t(cue),cue_info[unsigned(cue)].path);
 }
 void pump_sound(){
  if(!audio.session)return;
  for(unsigned track=0;track<sounds.pending.size();track++)if(auto pending=sounds.ready(track,audio_us)){
   const unsigned id=unsigned(pending->cue);
   if(auto asset=prepare_sound(pending->cue)){
    if(audio.session->sound_track(*asset,pxa::SoundTrack(track),false,pending->gain)){
     const bool first=!(sounds.played_mask&(1u<<id));sounds.accepted(track,audio_us);
     if(first){char message[72];snprintf(message,sizeof(message),"RELIC sound clip=%u track=%u",id,track);(void)ctx->log().write(pxa::LogLevel::info,message);}
    }
   }
  }
  if(!sounds.enabled)return;
  if(state.mode==Mode::Title&&cached_feature!=runner_voice(progress.selected,false)){
   prepare_sound(runner_voice(progress.selected,false));
  }
  if(state.hunt==Hunt::Approach||state.hunt==Hunt::Leap){
   // The warning has already been submitted above. Prepare its impact before
   // contact while there is time to read it from the SD card.
   prepare_sound(Cue::Grab);
  }
  // Give actual input first access to the single asynchronous asset loader.
  // Preload the next pitch while the runner approaches the following coin.
  if(state.mode==Mode::Running){
   const auto next=unsigned(coin_note(state.combo+1));
   audio.prepare(uint8_t(next),cue_info[next].path);
  }
  constexpr Cue warm_order[]={Cue::Coin,Cue::Coin2,Cue::Monster,Cue::Jump,Cue::Slide,Cue::Land,Cue::Magnet,Cue::Shield};
  if(state.mode==Mode::Running&&warm_sound<std::size(warm_order)){
   const auto id=unsigned(warm_order[warm_sound]);
   if(audio.prepare(id,cue_info[id].path))++warm_sound;
  }
 }
 static uint64_t clock_us(){
  timespec instant{};
  if(clock_gettime(CLOCK_MONOTONIC,&instant))return 0;
  return uint64_t(instant.tv_sec)*1000000+instant.tv_nsec/1000;
 }
 uint32_t timed_frames=0;uint64_t mesh_us=0,submit_us=0;
 void log_resources(uint64_t failed_frame=0){
  if(!target->supports(pxa::game::RenderCapability::region_upload))return;
  auto stats=target->diagnostics();if(!stats)return;
  char message[192];
  snprintf(message,sizeof(message),"RELIC gpu mask=%llx revision=%u uploaded=%llu failures=%u blocked=%u lighting=%d hud=%d icons=%d fx=%d props=%d stride=%d guardian=%d",
   (unsigned long long)stats->resident_textures,stats->binding_revision,(unsigned long long)stats->uploaded_bytes,stats->upload_failures,stats->would_block,
   scene.cast_theme,scene.hud_skin_loaded,scene.hud_icons_loaded,scene.effects_loaded,scene.prop_textures,scene.stride_skin==scene.runner_skin,scene.guardian_texture);
  (void)ctx->log().write(pxa::LogLevel::info,message);
  const auto& fault=stats->last_rejection;
  if(failed_frame&&failed_frame==stats->last_submit_id&&failed_frame==fault.frame_id){
   snprintf(message,sizeof(message),"RELIC rejected frame=%llu command=%u offset=%u opcode=%u slot=%u reason=%u",
    (unsigned long long)failed_frame,fault.command_index,fault.byte_offset,unsigned(fault.opcode),unsigned(fault.slot),unsigned(fault.reason));
   (void)ctx->log().write(pxa::LogLevel::warning,message);
  }
 }
 void sync_page(bool running){
  if(!scene.sync_page(*target,running))return;
  const bool scenery_missing=!scene.paving_loaded[0]||!scene.paving_loaded[1]||!scene.paving_loaded[2];
  detail_retry_frames=running&&(scenery_missing||!scene.hud_icons_loaded||!scene.guardian_texture||!scene.tree_textures||!scene.prop_textures||scene.stride_skin!=scene.runner_skin)?3:0;
  last_us=0;ui_has_previous=false;
 }
 bool submit_surface(pxa::game::Frame& frame,bool logo=false){
  const auto submission=frame.submit();
  if(submission){logo_submitted=logo;return true;}
  if(submission.error()==pxa::Error::would_block)return false;
  ++rejected;
  if(!reported_submit_error){
   reported_submit_error=true;
   log_resources(frame.pending_id());
   char message[108];snprintf(message,sizeof(message),"RELIC submit error=%d bytes=%u actor=%d props=%d hud=%d",int(submission.error()),unsigned(frame.bytes_used()),scene.actor_textures,scene.prop_textures,scene.hud_skin_loaded);
   (void)ctx->log().write(pxa::LogLevel::warning,message);
  }
  return false;
 }
 void show_loading_logo(){
  if(logo_submitted||!ready||!target||state.mode!=Mode::Title||!ctx->foreground())return;
  auto frame=target->frame(commands);
  scene.loading_logo(frame);
  submit_surface(frame,true);
 }
 void draw(bool release_previous=false){if(!interface_ready||!ready||initializing||!target||!ctx->foreground())return;
  const bool playing=state.mode==Mode::Running||death_sequence(state);
  scene.pressed=!playing&&gesture&&!press.dragged&&press.mode==state.mode?press.button:UiTarget::None;
  scene.native_menu=base_art_ready&&!playing&&!scene.compact_dialog(state.mode);
  const bool use_hd=hd_play();
  scene.hd_running=use_hd;
  const bool direct=use_hd||(scene.direct_hud&&(playing||(display.shape==2&&!scene.native_menu)));
  if(!direct&&!playing&&!release_previous&&desired_art()!=-1&&(art_needs_sync()||art_loading))return;
  hud_only.set(direct);
  hud_overlay.set(use_hd);
  if(scene.paged&&scene.textures&&playing&&!scene.run_assets)return;
  if(state.mode==Mode::Running&&wants_hd()&&(!hd_attempted||(use_hd&&!hd_ui.mounted())))return;
  auto& active_ui=use_hd?hd_ui:native_ui;
  if(!direct&&!active_ui.mounted())return;
  auto lighting=scene.sync_lighting(*target,state);
  if(!lighting)(void)ctx->log().write(pxa::LogLevel::warning,"RELIC lighting update unavailable");
  if(!lighting||*lighting)log_resources();
  ++frame_id;pxa::game::Frame f(*target,commands.bytes());
  const auto priority=use_hd?hud_priority(state):HudPriority{};
  const uint64_t ui_period=use_hd?hd_interval:125000;
  bool native_due=(use_hd||!direct)&&active_ui.mounted()&&(!ui_has_previous||state.mode!=ui_mode||
    (use_hd&&priority!=hd_priority)||(state.mode!=Mode::Roster&&last_us-ui_last_us>=ui_period));
  ui_commands.reset();scene.overlay=native_due?&ui_commands:nullptr;
  const bool sample=playing&&(frame_id%16==0);
  uint64_t started=sample?clock_us():0;
  scene.render(f,state,progress);
  uint64_t encoded=sample?clock_us():0;
  const bool covered=scene.covered_title(state);
  const bool reuse_title_surface=covered&&logo_submitted&&ui_has_previous&&ui_mode==Mode::Title;
  const bool submitted=reuse_title_surface||submit_surface(f,covered);
  if(state.mode==Mode::Roster)roster_view_dirty=!submitted;
  if(sample){mesh_us+=encoded-started;submit_us+=clock_us()-encoded;++timed_frames;}
  if(direct&&!use_hd){ui_has_previous=submitted&&state.mode!=Mode::Running;ui_mode=state.mode;}
  if(native_due){
   if(!ui_has_previous||!ui_commands.same_commands(ui_previous)){
    const uint64_t started=use_hd?clock_us():0;
    auto shown=active_ui.present(ui_commands);
    if(use_hd)hd_interval=std::clamp<uint64_t>((clock_us()-started)*8,100000,350000);
    if(shown){
     if(use_hd&&(!ui_has_previous||ui_mode!=Mode::Running)){
      char timing[96];snprintf(timing,sizeof(timing),"RELIC HD HUD active first_present_us=%llu",(unsigned long long)(clock_us()-started));
      (void)ctx->log().write(pxa::LogLevel::info,timing);
     }
     ui_previous=ui_commands;ui_has_previous=true;hd_priority=priority;
    }else if(use_hd&&(!ui_has_previous||ui_mode!=Mode::Running)&&(shown.error()==pxa::Error::resource_limit||shown.error()==pxa::Error::unsupported)){
     hd_failed=true;
     (void)ctx->log().write(pxa::LogLevel::warning,"RELIC HD HUD allocation unavailable");
    }
    else {
     if(covered)ui_has_previous=false;
     (void)ctx->log().write(pxa::LogLevel::warning,"RELIC native UI present deferred");
    }
   }else hd_priority=priority;
   ui_last_us=last_us;ui_mode=state.mode;
  }
  if(!submitted&&!playing)ui_has_previous=false;
 }
 void log_state(const char* event){char b[260];snprintf(b,sizeof(b),"RELIC %s mode=%d distance=%u lane=%d jump=%u slide=%u coins=%u turns=%d score=%u combo=%d rush=%u avoided=%u quests=%u rescue=%u reason=%s",event,int(state.mode),unsigned(state.distance),state.lane,unsigned(state.jump*100),unsigned(state.slide*100),state.coins,state.turns,state.score,state.combo,unsigned(state.rush*100),state.avoided,state.quests,state.rescues,state.reason);(void)ctx->log().write(pxa::LogLevel::info,b);}
 void act(Action a){auto old=state.mode;if(state.mode==Mode::Help){state.mode=Mode::Title;draw();return;}
  SoundSnapshot before(state);action(state,a);sounds.action(a,before,state,audio_us);
  if(old!=state.mode){last_us=0;accumulator=0;gesture=false;if(state.mode==Mode::Running&&(old==Mode::Title||old==Mode::Dead)&&a==Action::Confirm){progress.runs++;checkpoint();}}
  if(audio.session&&state.mode!=old){
   if(state.mode==Mode::Paused){stop_sounds();audio.pause();}
   else if(state.mode==Mode::Running&&progress.sound)audio.resume();
  }
  log_state("input");if(old!=Mode::Running||state.mode!=Mode::Running)draw();
 }
 void quality(){progress.quality^=1;scene.quality=progress.quality;checkpoint();sounds.request(Cue::Confirm,audio_us);log_state("quality");ui_has_previous=false;draw();}
 void bank_run(){progress.best=std::max(progress.best,state.score);progress.coins+=state.coins-state.banked_coins;state.banked_coins=state.coins;checkpoint();}
 void home(){
  const bool from_run=state.mode==Mode::Running||state.mode==Mode::Paused||state.mode==Mode::Dead;
  if(from_run)bank_run();
  stop_music();stop_sounds();sounds.clear();
  if(from_run){
   const auto intro=runner_voice(progress.selected,false);
   for(unsigned id=0;id<unsigned(Cue::None);++id)
    if(id!=unsigned(intro)&&id!=unsigned(Cue::Confirm))audio.release(uint8_t(id));
   if(cached_feature!=intro)cached_feature=Cue::None;
   warm_sound=0;
  }
  auto seed=state.seed;state=State{};state.seed=seed;gesture=false;last_us=0;draw();
 }
 void browse_runner(int dir){
  scene.confirm_unlock=false;gesture=false;
  const unsigned current=pending_runner<runner_count?pending_runner:scene.runner_skin;
  pending_runner=(int(current)+dir+int(runner_count))%runner_count;
  preview_retries=2;
 }
 void preview_runner(){
  if(pending_runner>=runner_count||!ready||!target||art_loading||!ctx->foreground())return;
  if(scene.set_runner_skin(*target,pending_runner)){
   sounds.request(Cue::Confirm,audio_us);ui_has_previous=false;roster_view_dirty=true;
  }else{
   if(preview_retries){--preview_retries;return;}
   log_resources();
   (void)ctx->log().write(pxa::LogLevel::warning,"RELIC preview unavailable");
  }
  pending_runner=runner_count;
 }
 void roster(){
  scene.confirm_unlock=false;
  scene.roster_yaw=Renderer::roster_front;state.mode=Mode::Roster;ui_has_previous=false;draw();
 }
 void close_roster(){
  pending_runner=runner_count;
  if(scene.runner_skin!=progress.selected&&(!target||!scene.set_runner_skin(*target,progress.selected)))return;
  if(scene.paged&&target)scene.upload_details(*target);
  home();
 }
 void collect_medals(){
  const uint32_t earned=earned_medals(state,progress)&~scene.medal_bits;
  if(!earned)return;
  scene.medal_bits|=earned;
  for(int i=medal_count-1;i>=0;--i)if(earned&(1u<<i)){state.medal=i;break;}
  state.medal_time=2.f;checkpoint();
 }
 void journal(){
  scene.journal_page=0;state.mode=Mode::Journal;collect_medals();ui_has_previous=false;draw();
 }
 void journal_page(int dir){
  gesture=false;sounds.request(Cue::Confirm,audio_us);
  scene.journal_page=(int(scene.journal_page)+dir+int(medal_count/3))%(medal_count/3);
  ui_has_previous=false;draw();
 }
 void equip_runner(){
  if(!loaded||pending_runner<runner_count)return;
  const unsigned id=scene.runner_skin;bool purchased=!(progress.unlocked&(1u<<id));
  if(purchased&&progress.coins<runners[id].price)return;
  if(purchased&&!scene.confirm_unlock){
   scene.confirm_unlock=true;ui_has_previous=false;sounds.request(Cue::Confirm,audio_us);draw();return;
  }
  scene.confirm_unlock=false;
  if(!select_runner(progress,id))return;
  sounds.runner=progress.selected;collect_medals();
  sounds.request(purchased?Cue::Reward:Cue::Confirm,audio_us);
  checkpoint();ui_has_previous=false;draw();
 }
 void tap(UiTarget button){
  switch(button){
   case UiTarget::Start:case UiTarget::Resume:case UiTarget::Retry:act(Action::Confirm);break;
   case UiTarget::Journal:journal();break;
   case UiTarget::Wardrobe:roster();break;
   case UiTarget::Help:state.mode=Mode::Help;draw();break;
   case UiTarget::Quality:quality();break;
   case UiTarget::Pause:act(Action::Pause);break;
   case UiTarget::Jump:act(Action::Jump);break;
   case UiTarget::Sound:toggle_sound();break;
   case UiTarget::Home:home();break;
   case UiTarget::Rescue:act(Action::Rescue);break;
   case UiTarget::Back:if(state.mode==Mode::Roster)close_roster();else home();break;
   case UiTarget::Previous:case UiTarget::Next:{
    const int direction=button==UiTarget::Next?1:-1;
    if(state.mode==Mode::Journal)journal_page(direction);else browse_runner(direction);
    break;
   }
   case UiTarget::Equip:equip_runner();break;
   case UiTarget::None:break;
  }
 }
 void pointer_event(const pxa::input::Pointer& p){if(!ready||!interface_ready||initializing||death_sequence(state)){gesture=false;return;}
  const int px=pxa::ui::canvas_to_surface_coordinate(p.x,display),py=pxa::ui::canvas_to_surface_coordinate(p.y,display);
  const auto viewport=state.mode==Mode::Running&&!hd_play()&&scene.direct_hud&&ui_wide_title(scene.width,scene.height,display.shape==2)
   ?ui_game_surface(display.width,display.height,scene.width,scene.height)
   :UiRect{0,0,float(display.width),float(display.height)};
  const int x=int((px-viewport.x)*scene.width/viewport.w),y=int((py-viewport.y)*scene.height/viewport.h);
  using P=pxa::input::PointerPhase;
  const auto layout=[&]{return scene.layout();};
  if(p.action()==P::down){
   if(gesture)return;
   const auto ui=layout();
   press={state.mode,ui.target(state.mode,x,y,state.rescues),x,y};
   gesture=true;pointer=p.pointer_id;moved=false;rotating_runner=false;
   if(state.mode!=Mode::Running&&press.button!=UiTarget::None)ui_has_previous=false;
   if(state.mode==Mode::Roster){
    rotating_runner=press.button==UiTarget::None&&y>=scene.height*.22f&&y<ui.equip.y;
    drag_start_yaw=scene.roster_yaw;
   }
   return;
  }
  if(!gesture||p.pointer_id!=pointer)return;
  const bool pressed=press.mode!=Mode::Running&&press.button!=UiTarget::None&&!press.dragged;
  if(p.action()==P::cancel||press.mode!=state.mode){
   gesture=false;
   if(pressed)ui_has_previous=false;
   if(scene.confirm_unlock){scene.confirm_unlock=false;ui_has_previous=false;draw();}
   return;
  }
  const int dx=x-press.start_x,dy=y-press.start_y;
  const int threshold=std::max(12,std::min(scene.width,scene.height)/12);
  press.track(dx,dy,state.mode==Mode::Running?threshold:std::max(5,int(10*scene.ui_scale())));
  if(pressed&&(press.dragged||p.action()==P::up))ui_has_previous=false;
  if(state.mode==Mode::Roster&&rotating_runner&&(moved||abs(dx)>=std::max(2,scene.width/80))){
   moved=true;
   float yaw=std::remainder(drag_start_yaw-dx*(2*motion::pi)/(.76f*scene.width),2*motion::pi);
   if(yaw!=scene.roster_yaw){scene.roster_yaw=yaw;roster_view_dirty=true;}
  }
  if(!moved&&press.button==UiTarget::Jump&&std::max(abs(dx),abs(dy))>=threshold&&std::max(abs(dx),abs(dy))*5>=std::min(abs(dx),abs(dy))*6){
   moved=true;act(abs(dx)>abs(dy)?(dx<0?Action::Left:Action::Right):(dy<0?Action::Jump:Action::Slide));
  }
  if(p.action()==P::up){
   gesture=false;
   if(moved)return;
   const auto ui=layout();
   tap(press.release(state.mode,ui.target(state.mode,x,y,state.rescues),dx,dy,ui.u));
  }
 }
 void on_controller(pxa::Context&,const pxa::input::ControllerState& p){using namespace pxa::input;if(!pad.update(p))return;if(!p.connected){gesture=false;if(state.mode==Mode::Running)act(Action::Pause);return;}
  if(state.mode==Mode::Title){if(pad.pressed(controller_up))journal();else if(pad.pressed(controller_y)||pad.pressed(controller_select))roster();else if(pad.pressed(controller_b)){state.mode=Mode::Help;draw();}else if(pad.pressed(controller_x))quality();else if(pad.pressed(controller_a)||pad.pressed(controller_start))act(Action::Confirm);return;}
  if(state.mode==Mode::Journal){
   if(pad.pressed(controller_left))journal_page(-1);else if(pad.pressed(controller_right))journal_page(1);
   else if(pad.pressed(controller_b))home();return;
  }
  if(state.mode==Mode::Roster){
   if(pad.pressed(controller_b))close_roster();
   else if(pad.pressed(controller_left))browse_runner(-1);
   else if(pad.pressed(controller_right))browse_runner(1);
   else if(pad.pressed(controller_up)||pad.pressed(controller_down)){
    float step=pad.pressed(controller_up)?motion::pi/6:-motion::pi/6;
    scene.roster_yaw=std::remainder(scene.roster_yaw+step,2*motion::pi);roster_view_dirty=true;
   }
   else if(pad.pressed(controller_a))equip_runner();
   return;
  }
  if(state.mode==Mode::Help){if(pad.pressed(controller_a)||pad.pressed(controller_b)||pad.pressed(controller_start))home();return;}
  if(state.mode==Mode::Paused){if(pad.pressed(controller_select)||pad.pressed(controller_b))home();else if(pad.pressed(controller_x))toggle_sound();else if(pad.pressed(controller_a)||pad.pressed(controller_start))act(Action::Confirm);return;}
  if(state.mode==Mode::Dead){if(death_sequence(state))return;if(pad.pressed(controller_select))home();else if(pad.pressed(controller_b)){if(!state.rescues)act(Action::Rescue);else home();}else if(pad.pressed(controller_a)||pad.pressed(controller_start))act(Action::Confirm);return;}
  if(pad.pressed(controller_start))act(Action::Pause);
  if(pad.pressed(controller_left))act(Action::Left);if(pad.pressed(controller_right))act(Action::Right);
  if(pad.pressed(controller_up)||pad.pressed(controller_a))act(state.mode==Mode::Dead?Action::Confirm:Action::Jump);
  if(pad.pressed(controller_down)||pad.pressed(controller_b))act(Action::Slide);
 }
 pxa::Result<bool> on_event(pxa::Context&,const pxa::Event& e){
  if(auto playback=pxa::decode_playback(e);playback&&audio.session&&playback->session==audio.session->handle()&&playback->instance==music_instance){
   if(playback->state==pxa::PlaybackState::ready)(void)ctx->log().write(pxa::LogLevel::info,"RELIC music ready");
   else {music_requested=false;music_instance=0;music_retry_us=audio_us+2000000;if(playback->state==pxa::PlaybackState::error)(void)ctx->log().write(pxa::LogLevel::warning,"RELIC music playback error");}
   return true;
  }
  if(e.is<pxa::ui::DisplayMetrics>()){if(auto m=pxa::ui::decode_display_metrics(e)){bool resize=m->width!=display.width||m->height!=display.height;display=*m;scene.configure_layout();gesture=false;ui_has_previous=false;if(resize&&interface_ready&&!initializing)(void)ctx->tasks().start(initialize());else draw();}return true;}
  return false;
 }
 void on_frame(pxa::Context&,const pxa::game::FrameTick& tick){
  if(!interface_ready){show_loading_logo();return;}
  if(detail_retry_frames&&ready&&target&&ctx->foreground()&&!--detail_retry_frames){
   scene.upload_details(*target);ui_has_previous=false;log_resources();
   char message[96];snprintf(message,sizeof(message),"RELIC warm art=%d hud=%d guardian=%d stride=%d trees=%d fx=%d props=%d",scene.rich_art,scene.hud_skin_loaded,scene.guardian_texture,scene.stride_skin==scene.runner_skin,scene.tree_textures,scene.effects_loaded,scene.prop_textures);
   (void)ctx->log().write(pxa::LogLevel::info,message);
  }
  uint64_t now=tick.timestamp_us;audio_us=now;
  float dt=last_us&&now>=last_us?std::min(.12f,float(now-last_us)*1e-6f):0;last_us=now;
  if(state.mode==Mode::Running&&wants_hd()&&(!hd_attempted||(hd_play()&&!hd_ui.mounted()))){
   if(base_art_ready&&!art_loading&&art_needs_sync())(void)ctx->tasks().start(sync_art());
   draw();return;
  }
  const bool music_ready=!scene.paged||((scene.run_assets||!scene.textures)&&!detail_retry_frames&&state.elapsed>=.45f);
  if(audio.session&&progress.sound&&state.mode==Mode::Running&&music_ready&&!music_requested&&now>=music_retry_us){
   auto music=audio.session->music("assets/temple.ogg",true,-9*256);
   if(music){music_instance=*music;music_requested=true;}else music_retry_us=now+2000000;
  }
  SoundSnapshot sound_before(state);
  if(state.mode!=Mode::Paused)scene.time+=dt;
  accumulator+=dt;Mode old=state.mode;auto old_feedback=state.feedback;float feedback_left=state.feedback_t;
  for(int i=0;i<8&&accumulator>=1.f/60;i++){update(state,1.f/60);accumulator-=1.f/60;}
  if(old==Mode::Running)collect_medals();
  sounds.frame(sound_before,state,now);
  if(sound_before.hunt==Hunt::Away&&state.hunt==Hunt::Approach)log_state("pursuit");
  if(sound_before.hunt==Hunt::Leap&&state.hunt==Hunt::Retreat)log_state("escaped");
  if(state.feedback_t>feedback_left||state.feedback!=old_feedback){if(state.feedback==Feedback::Rush)log_state("rush");else if(state.feedback==Feedback::Quest)log_state("quest");}
  if(old==Mode::Running&&state.mode==Mode::Dead){gesture=false;state.record=state.score>progress.best;bank_run();state.saved=true;stop_sounds();stop_music();log_state("dead");}
  pump_sound();
  if(base_art_ready&&!art_loading&&art_needs_sync())(void)ctx->tasks().start(sync_art());
  // Static menus retain their last frame. Retry until the native Canvas mounts;
  // explicit actions and asynchronous artwork loads request their own redraw.
  // Clock stays active for persistence, input and system lifecycle notifications.
  if(state.mode==Mode::Running){
   constexpr uint64_t period=33333;
   if(now>=next_present_us){
    // Keep the output clock's phase on fast Hosts and skip expired slots
    // on slow Hosts. Input and fixed-step simulation run on every tick.
    next_present_us=next_present_us?next_present_us+((now-next_present_us)/period+1)*period:now+period;
    draw();
   }
  }else if(state.mode==Mode::Roster){
   preview_runner();
   // A busy display may reject a borrowed frame. Keep the latest angle and
   // give touch events time to arrive before projecting the model again.
   if(!ui_has_previous||state.mode!=ui_mode||(roster_view_dirty&&now>=next_present_us)){
    next_present_us=now+(display.shape==2?50000:0);draw();
   }
  }else{
   next_present_us=0;
   if((state.mode==Mode::Dead&&state.death_t<1.4f)||!ui_has_previous||state.mode!=ui_mode)draw();
  }
  if(now-perf_us>=5000000&&target){perf_us=now;log_resources();if(timed_frames){
   char timing[120];snprintf(timing,sizeof(timing),"RELIC frame samples=%u build_us=%llu submit_us=%llu",timed_frames,(unsigned long long)(mesh_us/timed_frames),(unsigned long long)(submit_us/timed_frames));
   (void)ctx->log().write(pxa::LogLevel::info,timing);timed_frames=0;mesh_us=submit_us=0;
  }if(dirty&&loaded&&!save_pending)(void)ctx->tasks().start(save());if(auto t=target->telemetry()){char b[300];snprintf(b,sizeof(b),"RELIC perf submitted=%llu rendered=%llu visible=%llu raster_us=%llu queue_us=%llu present_us=%llu dropped=%llu rejected=%llu bytes=%u faces=%d peak=%d mode=%d distance=%u clipped=%u",(unsigned long long)t->submitted_frames,(unsigned long long)t->rendered_frames,(unsigned long long)t->visible_frames,(unsigned long long)t->host_raster_us,(unsigned long long)t->queue_wait_us,(unsigned long long)t->present_us,(unsigned long long)t->dropped_frames,(unsigned long long)rejected,t->last_draw_list_bytes,scene.count,scene.peak_faces,int(state.mode),unsigned(state.distance),scene.skipped);(void)ctx->log().write(pxa::LogLevel::info,b);}}
 }
 void on_background(pxa::Context&){if(state.mode==Mode::Running)state.mode=Mode::Paused;gesture=false;scene.confirm_unlock=false;ui_has_previous=false;pad.reset();last_us=0;accumulator=0;sounds.clear();stop_sounds();audio.pause();}
 void on_foreground(pxa::Context&){last_us=0;gesture=false;if(state.mode==Mode::Running&&progress.sound)audio.resume();(void)ctx->window().fullscreen(pxa::WindowBarMode::hidden,pxa::WindowBarMode::hidden);draw();}
};
}
PXA_APPLICATION(TempleRunner)
