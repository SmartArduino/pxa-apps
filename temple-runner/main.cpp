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
 std::optional<pxa::Asset> title_art,background_art,heading_art,controls_art;
 std::array<std::optional<pxa::Asset>,9> panel_art;
 std::array<std::optional<pxa::Asset>,3> button_art;
 bool art_loading=false,base_art_ready=false,interface_ready=false;int art_state=-3,heading_variant=0;
 struct PointerHandler {
  TempleRunner* owner=nullptr;
  void operator()(const pxa::ui::CanvasPointer& p) const {if(owner)owner->pointer_event(p);}
 };
 pxa::ui::CanvasRef native_ui,hud_ui;
 pxa::ui::State<bool> hud_only{false};
 pxa::ui::CanvasCommands<4000> ui_commands,ui_previous;
 uint64_t ui_last_us=0;Mode ui_mode=Mode::Help;bool ui_has_previous=false;
 auto view(){
  using namespace pxa::ui;
  return Stack(
   When(hud_only,
    [this]{
     return Canvas(hud_ui).input_only().on_pointer(PointerHandler{this}).fill().fill_height();
    },
    [this]{return Overlay(Canvas(native_ui).input_only().on_pointer(PointerHandler{this})).fill().fill_height();}
   ).fill_height()
  ).fill().fill_height().background(0x00000000u);
 }
 uint64_t sampled_frames=0,sampled_raster_us=0;
 int fast_scale_step=0;
 uint64_t last_us=0,perf_us=0,frame_id=0,next_present_us=0;float accumulator=0;
 bool initializing=false,loaded=false,save_pending=false,dirty=false,gesture=false,moved=false,ready=false,music_requested=false;
 float drag_start_yaw=0;bool rotating_runner=false,roster_view_dirty=false;
 RosterButton pressed_roster=RosterButton::None;
 uint8_t pointer=0;int sx=0,sy=0,focus=0;uint64_t rejected=0;
 pxa::Result<void> on_start(pxa::Context& c,std::span<const std::byte> config){
  ctx=&c;if(auto m=pxa::ui::decode_start_display(config))display=*m;
  auto fullscreen=c.window().fullscreen(pxa::WindowBarMode::hidden,pxa::WindowBarMode::hidden);if(!fullscreen)return fullscreen;
  audio.start(c,-3*256,{1200,0,256});
  return c.tasks().start(start_render());
 }
 pxa::Task<void> start_render(){
  auto saved=co_await load();if(!saved)co_return std::unexpected(saved.error());
  auto renderer=co_await initialize();if(!renderer)co_return std::unexpected(renderer.error());
  auto art=co_await load_art();if(!art)co_return std::unexpected(art.error());
  interface_ready=true;ui_has_previous=false;draw();
  co_return pxa::Result<void>{};
 }
 int desired_art()const{if(scene.direct_hud&&(state.mode==Mode::Running||death_sequence(state)))return -4;return (state.mode==Mode::Title||state.mode==Mode::Roster)?-2:(state.mode==Mode::Running||state.mode==Mode::Journal||death_sequence(state))?-1:state.mode==Mode::Paused?0:state.mode==Mode::Help?1:state.record?3:2;}
 pxa::Task<void> sync_art(){
  if(art_loading)co_return pxa::Result<void>{};art_loading=true;
  while(art_state!=desired_art()||(art_state>=0&&heading_variant!=(std::min(display.width,display.height)>600?96:48))){
   const int requested=desired_art();art_state=requested;
   scene.heading_skins.fill(nullptr);heading_art.reset();
   // Direct gameplay uses the atlas. The menu button strips alone pin 42 KiB
   // in the same Host cache that supplies short sounds.
   for(unsigned i=0;i<button_art.size();++i){
    if(requested==-4){scene.button_slices[i]=nullptr;button_art[i].reset();}
    else if(!button_art[i]){
     char path[40];snprintf(path,sizeof(path),"assets/ui/button-%u.pxr",i);
     auto tile=co_await ctx->assets().load(pxa::AssetKind::image,path);
     if(tile){button_art[i].emplace(std::move(*tile));scene.button_slices[i]=&*button_art[i];}
    }
   }
   if(requested!=desired_art())continue;
   // Keep the last complete Canvas visible until its replacement is ready.
   if(requested==-2){
    if(!title_art){auto art=co_await ctx->assets().load(pxa::AssetKind::image,std::min(display.width,display.height)<=480?"assets/ui/title-compact.pxr":"assets/ui/title-logo.pxr");
     if(art){title_art.emplace(std::move(*art));scene.title_logo=&*title_art;}
     else (void)ctx->log().write(pxa::LogLevel::warning,"RELIC title artwork fallback");}
    if(requested!=desired_art())continue;
    if(display.height>display.width&&!background_art){auto art=co_await ctx->assets().load(pxa::AssetKind::image,"assets/ui/title-background.pxr");
     if(art){background_art.emplace(std::move(*art));scene.title_background=&*background_art;}
     else (void)ctx->log().write(pxa::LogLevel::warning,"RELIC title background fallback");}
   }else{
    // Title and menu typography never occupy the bounded image cache together.
    scene.title_logo=nullptr;scene.title_background=nullptr;title_art.reset();background_art.reset();
    if(requested>=0){
     heading_variant=std::min(display.width,display.height)>600?96:48;
     char path[64];snprintf(path,sizeof(path),"assets/ui/heading-%d-%d.pxr",heading_variant,requested);
     auto art=co_await ctx->assets().load(pxa::AssetKind::image,path);
     if(art){heading_art.emplace(std::move(*art));scene.heading_skins[requested]=&*heading_art;scene.heading_pixels=heading_variant;}
     else {char message[96];snprintf(message,sizeof(message),"RELIC heading font fallback error=%d path=%s",int(art.error()),path);(void)ctx->log().write(pxa::LogLevel::warning,message);}
    }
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
 pxa::Task<void> initialize(){initializing=true;ready=false;target.reset();sampled_frames=sampled_raster_us=0;
  float short_side=std::max(1,int(std::min(display.width,display.height)));
  float long_side=std::max(1,int(std::max(display.width,display.height)));
  float scale=std::min({1.f,(progress.quality?240.f:480.f)/short_side,
                            (progress.quality?427.f:854.f)/long_side});
  if(progress.quality)scale*=1.f-.25f*fast_scale_step;
  const bool round=display.shape==2;
  const bool tall=display.height>display.width&&!round;
  int portrait_scales[4]{},num_scales=0;
  if(tall){
   const int preferred=std::clamp(int(std::lround(1.f/scale)),1,4);
   for(int step=0;step<4;++step){
    const int n=(preferred-1+step)%4+1;
    if(display.width%n==0&&display.height%n==0)portrait_scales[num_scales++]=n;
   }
  }
  const int native_attempt=!progress.quality?1:0;
  for(int attempt=0;attempt<(tall?num_scales+2:round?3+native_attempt:5);attempt++){
   // Retain depth while reducing the framebuffer to fit smaller Hosts.
   constexpr float fallback_scales[]={1.f,.75f,.5f,.5f,.375f};
   float fallback=fallback_scales[std::min(attempt,4)];
   pxa::game::RenderOptions o;
   o.width=uint16_t(std::max(1L,std::lround(display.width*scale*fallback)));
   o.height=uint16_t(std::max(1L,std::lround(display.height*scale*fallback)));
   if(tall){
    if(attempt<num_scales){
     o.width=o.height=0;o.scale=uint8_t(portrait_scales[attempt]);
    }else{
     o.width=display.width;o.height=display.height;
    }
   }else if(round){
    // The Watcher presents an arbitrary explicit size at 1:1. Negotiated 2x
    // maps a 206-square surface to all 412 display pixels on each axis.
    if(attempt<2+native_attempt){
     o.width=o.height=0;o.scale=attempt<native_attempt?1:2;
    }else{
     o.width=uint16_t(display.width);o.height=uint16_t(display.height);
    }
   }
   o.buffers=2;o.direct_scanout=true;o.max_draw_bytes=49152;
   o.scratch=(tall?attempt<=num_scales:round?attempt<1+native_attempt:attempt<3)?pxa::game::Scratch::depth16:pxa::game::Scratch::none;
   // On a multicore Host the queued path can rasterize the previous frame
   // while the Guest projects the next one. Keep the borrowed path on a Host
   // whose memory budget cannot fit the command queue.
   o.borrow_commands=round||!progress.quality;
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
   if(!scene.upload(*target)){target.reset();continue;}
   scene.direct_hud=target->supports(pxa::game::RenderCapability::sprite_batch);
   ready=true;ui_has_previous=false;break;
  }
  initializing=false;
  if(!ready)co_return std::unexpected(pxa::Error::resource_limit);
  last_us=0;draw();
  char b[120];snprintf(b,sizeof(b),"RELIC ready display=%ux%u render=%dx%d quality=%d depth=%d art=%d gallery=%d skies=%d%d%d",display.width,display.height,scene.width,scene.height,scene.quality,scene.depth,scene.rich_art,scene.gallery_loaded,scene.scenery_palette&&scene.paving_loaded[0],scene.scenery_palette&&scene.paving_loaded[1],scene.scenery_palette&&scene.paving_loaded[2]);(void)ctx->log().write(pxa::LogLevel::info,b);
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
 void draw(){if(!interface_ready||!ready||initializing||!target||!ctx->foreground())return;scene.safe_x=std::max(float(display.safe.left),float(std::max(display.corners[0],display.corners[1]))*.45f)*scene.width/display.width;scene.safe_y=ui_hud_top(display.width,scene.safe_x*display.width/scene.width,display.safe.top)*scene.height/display.height;
  const bool playing=state.mode==Mode::Running||death_sequence(state);
  scene.native_menu=base_art_ready&&!playing;
  const bool direct=scene.direct_hud&&(playing||(display.shape==2&&!scene.native_menu));
  hud_only.set(direct);
  auto& active_ui=native_ui;
  const int menu_art=desired_art();
  if(!direct&&!playing&&(!active_ui.mounted()||(menu_art!=-1&&(art_state!=menu_art||art_loading))))return;
  ++frame_id;pxa::game::Frame f(*target,commands.bytes());
  bool native_due=!direct&&active_ui.mounted()&&(!ui_has_previous||state.mode!=ui_mode||(state.mode!=Mode::Roster&&last_us-ui_last_us>=125000));
  ui_commands.reset();scene.overlay=native_due?&ui_commands:nullptr;scene.display=&display;
  const bool sample=direct&&(frame_id%16==0);
  uint64_t started=sample?clock_us():0;
  scene.render(f,state,progress);
  uint64_t encoded=sample?clock_us():0;
  const bool submitted=bool(f.submit());if(!submitted)rejected++;
  if(state.mode==Mode::Roster)roster_view_dirty=!submitted;
  if(sample){mesh_us+=encoded-started;submit_us+=clock_us()-encoded;++timed_frames;}
  if(direct){ui_has_previous=submitted&&state.mode!=Mode::Running;ui_mode=state.mode;}
  if(native_due){
   if(!ui_has_previous||!ui_commands.same_commands(ui_previous)){
    auto shown=active_ui.present(ui_commands);
    if(shown){ui_previous=ui_commands;ui_has_previous=true;}
    else (void)ctx->log().write(pxa::LogLevel::warning,"RELIC native UI present deferred");
   }
   ui_last_us=last_us;ui_mode=state.mode;
  }
 }
 void log_state(const char* event){char b[260];snprintf(b,sizeof(b),"RELIC %s mode=%d distance=%u lane=%d jump=%u slide=%u coins=%u turns=%d score=%u combo=%d rush=%u avoided=%u quests=%u rescue=%u reason=%s",event,int(state.mode),unsigned(state.distance),state.lane,unsigned(state.jump*100),unsigned(state.slide*100),state.coins,state.turns,state.score,state.combo,unsigned(state.rush*100),state.avoided,state.quests,state.rescues,state.reason);(void)ctx->log().write(pxa::LogLevel::info,b);}
 void act(Action a){auto old=state.mode;if(state.mode==Mode::Help){state.mode=Mode::Title;draw();return;}
  SoundSnapshot before(state);action(state,a);sounds.action(a,before,state,audio_us);
  if(old!=state.mode){last_us=0;accumulator=0;focus=0;if(state.mode==Mode::Running&&(old==Mode::Title||old==Mode::Dead)&&a==Action::Confirm){progress.runs++;checkpoint();}}
  if(audio.session&&state.mode!=old){
   if(state.mode==Mode::Paused){stop_sounds();audio.pause();}
   else if(state.mode==Mode::Running&&progress.sound)audio.resume();
  }
  log_state("input");if(old!=Mode::Running||state.mode!=Mode::Running)draw();
 }
 void quality(){fast_scale_step=0;progress.quality^=1;scene.quality=progress.quality;checkpoint();sounds.request(Cue::Confirm,audio_us);log_state("quality");if(!initializing)(void)ctx->tasks().start(initialize());}
 void bank_run(){progress.best=std::max(progress.best,state.score);progress.coins+=state.coins-state.banked_coins;state.banked_coins=state.coins;checkpoint();}
 void home(){if(state.mode==Mode::Running||state.mode==Mode::Paused||state.mode==Mode::Dead)bank_run();stop_music();stop_sounds();sounds.clear();auto seed=state.seed;state=State{};state.seed=seed;gesture=false;last_us=0;draw();}
 void browse_runner(int dir){
  const unsigned id=(int(scene.runner_skin)+dir+int(runner_count))%runner_count;
  if(target&&scene.set_runner_skin(*target,id)){sounds.request(Cue::Confirm,audio_us);ui_has_previous=false;roster_view_dirty=true;}
 }
 void roster(){
  scene.roster_yaw=Renderer::roster_front;state.mode=Mode::Roster;ui_has_previous=false;draw();
 }
 void close_roster(){
  if(scene.runner_skin!=progress.selected&&(!target||!scene.set_runner_skin(*target,progress.selected)))return;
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
  scene.journal_page=(int(scene.journal_page)+dir+int(medal_count/3))%(medal_count/3);
  ui_has_previous=false;draw();
 }
 void equip_runner(){
  if(!loaded)return;
  const unsigned id=scene.runner_skin;bool purchased=!(progress.unlocked&(1u<<id));
  if(!select_runner(progress,id))return;
  sounds.runner=progress.selected;collect_medals();
  sounds.request(purchased?Cue::Reward:Cue::Confirm,audio_us);
  checkpoint();ui_has_previous=false;draw();
 }
 void tap(int x,int y){if(death_sequence(state))return;const UiLayout ui(scene.width,scene.height,scene.ui_scale(),scene.safe_x,scene.safe_y,display.shape==2);
  if(state.mode==Mode::Title){if(ui.journal.contains(x,y))journal();else if(ui.wardrobe.contains(x,y))roster();else if(ui.help.contains(x,y)){state.mode=Mode::Help;draw();}else if(ui.quality.contains(x,y))quality();else if(ui.start.contains(x,y))act(Action::Confirm);}
  else if(state.mode==Mode::Journal){
   if(ui.journal_prev.contains(x,y))journal_page(-1);
   else if(ui.journal_next.contains(x,y))journal_page(1);
   else if(ui.journal_back.contains(x,y))home();
  }else if(state.mode==Mode::Help)home();
  else if(state.mode==Mode::Running){if(ui.pause.contains(x,y))act(Action::Pause);else act(Action::Jump);}
  else if(state.mode==Mode::Paused){if(ui.home.contains(x,y))home();else if(ui.sound.contains(x,y))toggle_sound();else if(ui.resume.contains(x,y))act(Action::Confirm);}
  else if(ui.rescue.contains(x,y)){if(!state.rescues)act(Action::Rescue);else home();}else if(ui.retry.contains(x,y))act(Action::Confirm);
 }
 void pointer_event(const pxa::input::Pointer& p){if(!ready)return;
  int x=pxa::ui::canvas_to_surface_coordinate(p.x,display)*scene.width/display.width,y=pxa::ui::canvas_to_surface_coordinate(p.y,display)*scene.height/display.height;
  using P=pxa::input::PointerPhase;
  if(p.action()==P::down){
   if(gesture)return;
   gesture=true;pointer=p.pointer_id;sx=x;sy=y;moved=false;rotating_runner=false;pressed_roster=RosterButton::None;
   if(state.mode==Mode::Roster){
    UiLayout ui(scene.width,scene.height,scene.ui_scale(),scene.safe_x,scene.safe_y,display.shape==2);
    pressed_roster=ui.roster_button(x,y);
    rotating_runner=pressed_roster==RosterButton::None&&y>=scene.height*.22f&&y<ui.equip.y;
    drag_start_yaw=scene.roster_yaw;
   }
  }
  if(!gesture||p.pointer_id!=pointer)return;
  if(p.action()==P::cancel){gesture=false;return;}
  int dx=x-sx,dy=y-sy;int threshold=std::max(12,std::min(scene.width,scene.height)/12);
  if(state.mode==Mode::Roster&&rotating_runner&&(moved||abs(dx)>=std::max(2,scene.width/80))){
   moved=true;
   float yaw=std::remainder(drag_start_yaw-dx*(2*motion::pi)/(.76f*scene.width),2*motion::pi);
   if(yaw!=scene.roster_yaw){scene.roster_yaw=yaw;roster_view_dirty=true;}
  }
  if((p.action()==P::move||p.action()==P::up)&&!moved&&state.mode==Mode::Running&&std::max(abs(dx),abs(dy))>=threshold&&std::max(abs(dx),abs(dy))*5>=std::min(abs(dx),abs(dy))*6){
   moved=true;act(abs(dx)>abs(dy)?(dx<0?Action::Left:Action::Right):(dy<0?Action::Jump:Action::Slide));
  }
  if(p.action()==P::up&&state.mode==Mode::Roster){
   gesture=false;
   if(pressed_roster==RosterButton::None||moved)return;
   const UiLayout ui(scene.width,scene.height,scene.ui_scale(),scene.safe_x,scene.safe_y,display.shape==2);
   const auto released=ui.roster_button(x,y);
   // Navigation tolerates a small slip off its edge. Unlocking still needs a
   // release inside the same button, even if the finger started very close.
   const bool slipped=released==RosterButton::None&&pressed_roster!=RosterButton::Equip&&
                      std::max(abs(dx),abs(dy))<=8*ui.u;
   if(released!=pressed_roster&&!slipped)return;
   switch(pressed_roster){
    case RosterButton::Previous:browse_runner(-1);break;
    case RosterButton::Next:browse_runner(1);break;
    case RosterButton::Back:close_roster();break;
    case RosterButton::Equip:equip_runner();break;
    default:break;
   }
   return;
  }
  if(p.action()==P::up){gesture=false;if(!moved&&(state.mode!=Mode::Running||std::max(abs(dx),abs(dy))<threshold))tap(x,y);}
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
  if(state.mode==Mode::Dead){if(death_sequence(state))return;if(pad.pressed(controller_b)){if(!state.rescues)act(Action::Rescue);else home();}else if(pad.pressed(controller_a)||pad.pressed(controller_start))act(Action::Confirm);return;}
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
  if(e.is<pxa::ui::DisplayMetrics>()){if(auto m=pxa::ui::decode_display_metrics(e)){bool resize=m->width!=display.width||m->height!=display.height;display=*m;ui_has_previous=false;if(resize&&!initializing){fast_scale_step=0;(void)ctx->tasks().start(initialize());}else draw();}return true;}
  return false;
 }
 void sample_render_cost(const pxa::game::Telemetry& t){
  if(!progress.quality||display.shape==2||state.mode!=Mode::Running){sampled_frames=0;return;}
  bool running_sample=sampled_frames&&t.rendered_frames>sampled_frames;
  auto frames=t.rendered_frames-sampled_frames;
  bool slow=running_sample&&frames>=20&&t.host_raster_us-sampled_raster_us>frames*33000;
  sampled_frames=t.rendered_frames;sampled_raster_us=t.host_raster_us;
  if(slow&&fast_scale_step<2&&std::min(scene.width,scene.height)>128&&!initializing){
   ++fast_scale_step;
   (void)ctx->tasks().start(initialize());
  }
 }
 void on_frame(pxa::Context&,const pxa::game::FrameTick& tick){
  uint64_t now=tick.timestamp_us;audio_us=now;
  float dt=last_us&&now>=last_us?std::min(.12f,float(now-last_us)*1e-6f):0;last_us=now;
  if(audio.session&&progress.sound&&state.mode==Mode::Running&&!music_requested&&now>=music_retry_us){
   auto music=audio.session->music("assets/temple.ogg",true,-9*256);
   if(music){music_instance=*music;music_requested=true;}else music_retry_us=now+2000000;
  }
  SoundSnapshot sound_before(state);
  scene.time+=dt;accumulator+=dt;Mode old=state.mode;auto old_feedback=state.feedback;float feedback_left=state.feedback_t;
  for(int i=0;i<8&&accumulator>=1.f/60;i++){update(state,1.f/60);accumulator-=1.f/60;}
  if(old==Mode::Running)collect_medals();
  sounds.frame(sound_before,state,now);
  if(sound_before.hunt==Hunt::Away&&state.hunt==Hunt::Approach)log_state("pursuit");
  if(sound_before.hunt==Hunt::Leap&&state.hunt==Hunt::Retreat)log_state("escaped");
  if(state.feedback_t>feedback_left||state.feedback!=old_feedback){if(state.feedback==Feedback::Rush)log_state("rush");else if(state.feedback==Feedback::Quest)log_state("quest");}
  if(old==Mode::Running&&state.mode==Mode::Dead){state.record=state.score>progress.best;bank_run();state.saved=true;stop_sounds();stop_music();log_state("dead");}
  pump_sound();
  if(base_art_ready&&!art_loading&&(art_state!=desired_art()||(art_state>=0&&heading_variant!=(std::min(display.width,display.height)>600?96:48))))(void)ctx->tasks().start(sync_art());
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
   // A busy display may reject a borrowed frame. Keep the latest angle and
   // give touch events time to arrive before projecting the model again.
   if(!ui_has_previous||state.mode!=ui_mode||(roster_view_dirty&&now>=next_present_us)){
    next_present_us=now+(display.shape==2?50000:0);draw();
   }
  }else{
   next_present_us=0;
   if((state.mode==Mode::Dead&&state.death_t<1.4f)||!ui_has_previous||state.mode!=ui_mode)draw();
  }
  if(now-perf_us>=5000000&&target){perf_us=now;if(timed_frames){
   char timing[120];snprintf(timing,sizeof(timing),"RELIC frame samples=%u build_us=%llu submit_us=%llu",timed_frames,(unsigned long long)(mesh_us/timed_frames),(unsigned long long)(submit_us/timed_frames));
   (void)ctx->log().write(pxa::LogLevel::info,timing);timed_frames=0;mesh_us=submit_us=0;
  }if(dirty&&loaded&&!save_pending)(void)ctx->tasks().start(save());if(auto t=target->telemetry()){char b[300];snprintf(b,sizeof(b),"RELIC perf submitted=%llu rendered=%llu visible=%llu raster_us=%llu queue_us=%llu present_us=%llu dropped=%llu rejected=%llu bytes=%u faces=%d peak=%d mode=%d distance=%u clipped=%u",(unsigned long long)t->submitted_frames,(unsigned long long)t->rendered_frames,(unsigned long long)t->visible_frames,(unsigned long long)t->host_raster_us,(unsigned long long)t->queue_wait_us,(unsigned long long)t->present_us,(unsigned long long)t->dropped_frames,(unsigned long long)rejected,t->last_draw_list_bytes,scene.count,scene.peak_faces,int(state.mode),unsigned(state.distance),scene.skipped);(void)ctx->log().write(pxa::LogLevel::info,b);sample_render_cost(*t);}}
 }
 void on_background(pxa::Context&){if(state.mode==Mode::Running)state.mode=Mode::Paused;gesture=false;pad.reset();last_us=0;accumulator=0;sounds.clear();stop_sounds();audio.pause();}
 void on_foreground(pxa::Context&){last_us=0;gesture=false;if(state.mode==Mode::Running&&progress.sound)audio.resume();(void)ctx->window().fullscreen(pxa::WindowBarMode::hidden,pxa::WindowBarMode::hidden);draw();}
};
}
PXA_APPLICATION(TempleRunner)
