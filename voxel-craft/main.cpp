// Voxel Craft - a first-person voxel sandbox on the PXA C++26 Guest SDK.
//
// Terrain uses clipped, perspective-correct quads and triangles sharing one
// depth buffer. Application input drives touch, controller, camera and HUD;
// simulation catch-up remains bounded independently of FPS.
#include <pxa/app.hpp>
#include <pxa/game3d.hpp>
#include <pxa/game_utils.hpp>
#include <pxa/game_pacing.hpp>
#include <pxa/game3d_camera.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#if VOXEL_PROFILE
#include <chrono>
#endif
#include <cstdio>
#include <cstring>
#include <optional>
#include <span>
#include <string>

#include "voxel_mesher.hpp"
#include "voxel_atmosphere.hpp"
#include "../common/voxel_benchmark.h"
#include "voxel_render.hpp"
#include "voxel_world.hpp"
#include "voxel_ui.hpp"
#include "voxel_save.hpp"
#include "voxel_font.hpp"
#include "voxel_mining.hpp"
#include "voxel_crafting.hpp"
#include "voxel_sound.hpp"
#include "voxel_item_draw.hpp"
#include "voxel_controller_look.hpp"
#include "voxel_pad.hpp"

#ifndef VOXEL_BENCH_DISTANCE
#define VOXEL_BENCH_DISTANCE 0
#endif
#ifndef VOXEL_CHEAP_PATHS
#define VOXEL_CHEAP_PATHS 0
#endif
#ifndef VOXEL_BENCH_CHEAP
#define VOXEL_BENCH_CHEAP 0
#endif
#ifndef VOXEL_BENCH_HUD
#define VOXEL_BENCH_HUD 0
#endif
#ifndef VOXEL_VALIDATE
#define VOXEL_VALIDATE 0
#endif
#ifndef VOXEL_PLAYTEST_SCENE
#define VOXEL_PLAYTEST_SCENE 0
#endif
#ifndef VOXEL_PLAYTEST_TOOLS
#define VOXEL_PLAYTEST_TOOLS 0
#endif
static_assert(!VOXEL_PLAYTEST_SCENE||VOXEL_VALIDATE);
static_assert(!VOXEL_PLAYTEST_TOOLS||VOXEL_PLAYTEST_SCENE);
#ifndef VOXEL_DRAW_BUDGET
#define VOXEL_DRAW_BUDGET 40000
#endif
static_assert(VOXEL_DRAW_BUDGET >= 40 && VOXEL_DRAW_BUDGET <= 44000);

namespace {

constexpr int kHudTexture = 45;    /* HUD atlas slot */
constexpr int kBlockTextures = 45; /* assets/b00.pxr .. assets/b44.pxr */
constexpr float kWalkSpeed = 4.4f;
constexpr float kFlySpeed = 7.5f;
constexpr float kGravity = 24.0f;
constexpr float kJumpSpeed = 7.6f;
constexpr float kPlayerHeight = 1.7f;
constexpr float kPlayerRadius = 0.30f;
constexpr float kEyeHeight = 1.55f;
constexpr float kReach = 5.5f;

struct VoxelCraft {
    // 10 Hz rendering needs six 16 ms simulation steps. The former four-step
    // budget discarded movement and gravity time on every slow frame.
    static constexpr pxa::game::LoopOptions loop_options{.maximum_updates=8};
    pxa::game::DrawBuffer<49152> commands;
    std::optional<pxa::game::Renderer> renderer;
    std::optional<pxa::game3d::Projector> projector;

    voxel::World world;
    voxel::Camera camera;
    float velocity_y = 0.0f;
    bool flying = false;
    bool on_ground = false;
    int hotbar = 0;
    voxel::MiningProgress digging;
    std::optional<pxa::Permission> audio_permission;
    std::optional<pxa::AudioSession> audio;

    [[gnu::noinline]] pxa::Task<void> initialize_audio(pxa::Context& context) {
        // Keep this child frame separate under O3 and borrow only the bytes
        // needed by this short request, within the SDK's existing fixed pool.
        std::array<std::byte,64> packet{};
        constexpr std::string_view scope="media";
        auto grant=co_await context.permissions().acquire("audio.playback",std::as_bytes(std::span{scope.data(),scope.size()}),packet);
        if(!grant){(void)context.log().write(pxa::LogLevel::warning,"Voxel audio permission unavailable");co_return pxa::Result<void>{};}
        audio_permission.emplace(std::move(*grant));
        auto opened=co_await context.audio().open(*audio_permission);
        if(opened){
            auto configured=co_await opened->graph(0);
            if(configured){audio.emplace(std::move(*opened));(void)context.log().write(pxa::LogLevel::info,"Voxel audio ready");}
            else{audio_permission.reset();(void)context.log().write(pxa::LogLevel::warning,"Voxel audio configuration failed");}
        }
        else{audio_permission.reset();(void)context.log().write(pxa::LogLevel::warning,"Voxel audio open failed");}
        co_return pxa::Result<void>{};
    }
    std::array<std::optional<pxa::Asset>,std::size(voxel::cues)> sound_assets;
    unsigned used_sound_tracks=0,reported_cues=0;
    static_assert(unsigned(voxel::Cue::count)<=32);
    voxel::Cue wanted_break=voxel::Cue::count,cached_break=voxel::Cue::count;
    bool fetching_break=false;
    using SoundPoint=pxa::game3d::Vec3;
    SoundPoint strike_point{},voice_point{};
    voxel::Cue pending_voice=voxel::Cue::count;
    bool loading_voice=false;
    float aim_audio_wait=0;
    std::uint8_t pending_strike=voxel::kAir;
    std::uint64_t first_contact_key=0;
    float step_distance=0,animal_call_in=5,water_tick=0,splash_wait=0;
    bool water_known=false,was_in_water=false;
    float shore_top=-1,shore_dx=0,shore_dz=0;

    [[gnu::noinline]] pxa::Task<void> load_sound_assets(pxa::Context& context){
        unsigned loaded=0;
        const auto regular=unsigned(voxel::Cue::break_leaves);
        for(unsigned n=0;n<=regular;++n){
            const unsigned i=n==regular?unsigned(voxel::Cue::hit_animal):n;
            if(!audio)break;
            auto clip=co_await context.assets().load(pxa::AssetKind::audio,voxel::cues[i].path);
            if(clip&&audio){sound_assets[i].emplace(std::move(*clip));++loaded;}
        }
        char message[48];
        std::snprintf(message,sizeof(message),"Voxel Foley loaded %u/%u",loaded,regular+1);
        (void)context.log().write(pxa::LogLevel::info,message);
        co_return pxa::Result<void>{};
    }
    pxa::Task<pxa::Asset> load_material_sound(voxel::Cue id){
        for(int attempt=0;attempt<4;++attempt){
            auto clip=co_await app_context->assets().load(pxa::AssetKind::audio,voxel::cues[unsigned(id)].path);
            if(clip)co_return std::move(*clip);
            if(clip.error()!=pxa::Error::would_block || attempt==3)co_return std::unexpected(clip.error());
            // Under cache pressure the Host reclaims an unpinned entry after
            // the request returns. Give it a service round before retrying.
            (void)co_await app_context->clock().yield();
        }
        co_return std::unexpected(pxa::Error::would_block);
    }
    pxa::Task<void> fetch_break(){
        while(audio && wanted_break!=voxel::Cue::count){
            const auto cue=wanted_break;
            if(cached_break!=cue){
                if(cached_break!=voxel::Cue::count){
                    sound_assets[unsigned(cached_break)].reset();
                    sound_assets[unsigned(voxel::hit_cue(cached_break))].reset();
                }
                cached_break=cue;
            }
            const auto hit=voxel::hit_cue(cue);
            for(const auto id:{hit,cue}){
                auto& slot=sound_assets[unsigned(id)];
                if(!slot){
                    auto clip=co_await load_material_sound(id);
                    if(!audio||wanted_break!=cue)break;
                    if(clip)slot.emplace(std::move(*clip));
                }
                if(id==hit && pending_strike!=voxel::kAir && voxel::break_cue(pending_strike)==cue){
                    const int loss=sound_loss(strike_point,12.f);
                    if(screen==voxel::Screen::game && loss>=0 && !play_cue(hit,loss))play_effect(pending_strike,0,loss);
                    pending_strike=voxel::kAir;
                }
            }
            if(cue==wanted_break)break;
        }
        fetching_break=false;
        co_return pxa::Result<void>{};
    }
    void prepare_break(std::uint8_t block) noexcept {
        if(!audio||!app_context||!settings.sound||!voxel::mining_seconds(block))return;
        const auto cue=voxel::break_cue(block);
        if(wanted_break!=cue && pending_strike!=voxel::kAir){
            const int loss=sound_loss(strike_point,12.f);
            if(loss>=0)play_effect(pending_strike,0,loss);
            pending_strike=voxel::kAir;
        }
        wanted_break=cue;
        if(fetching_break || (cached_break==wanted_break && sound_assets[unsigned(cached_break)] &&
                             sound_assets[unsigned(voxel::hit_cue(cached_break))]))return;
        fetching_break=true;
        if(!app_context->tasks().start(fetch_break()))fetching_break=false;
    }
    int sound_loss(SoundPoint point,float range) const noexcept {
        const float dx=point.x-camera.x,dy=point.y-camera.y-kEyeHeight,dz=point.z-camera.z;
        return voxel::distance_attenuation(dx*dx+dy*dy+dz*dz,range);
    }
    bool play_cue(voxel::Cue id,int attenuation=0) noexcept {
        const auto& clip=sound_assets[unsigned(id)];
        return clip && play_asset(id,*clip,attenuation);
    }
    bool play_asset(voxel::Cue id,const pxa::Asset& asset,int attenuation) noexcept {
        if(!audio||!settings.sound||attenuation<0)return false;
        const auto index=unsigned(id);
        const auto& spec=voxel::cues[index];
        if(audio->sound_track(asset,pxa::SoundTrack(spec.track),false,(spec.gain_db-attenuation)*256)){
            used_sound_tracks|=1u<<spec.track;
            if(app_context&&!(reported_cues&(1u<<index))){
                reported_cues|=1u<<index;
                (void)app_context->log().write(pxa::LogLevel::info,spec.path);
            }
            return true;
        }
        return false;
    }
    pxa::Task<void> play_hurt_voice(){
        // Short-lived handle: the mixer owns the playing sound. Coalesce
        // pending voices on this track while an asset read is in flight.
        while(audio && pending_voice!=voxel::Cue::count){
            const auto cue=pending_voice;
            auto clip=co_await load_material_sound(cue);
            if(cue!=pending_voice)continue;
            pending_voice=voxel::Cue::count;
            if(clip && screen==voxel::Screen::game)play_asset(cue,*clip,sound_loss(voice_point,16.f));
        }
        loading_voice=false;
        co_return pxa::Result<void>{};
    }
    void hurt_voice(const voxel::Creature& mob) noexcept {
        const SoundPoint position{mob.x,mob.y+.5f,mob.z};
        if(!audio||!app_context||!settings.sound||sound_loss(position,16.f)<0)return;
        voice_point=position;
        pending_voice=voxel::Cue(unsigned(voxel::Cue::hurt_grazer)+unsigned(mob.kind));
        if(loading_voice)return;
        loading_voice=true;
        if(!app_context->tasks().start(play_hurt_voice())){loading_voice=false;pending_voice=voxel::Cue::count;}
    }
    void strike_block(std::uint8_t block,const voxel::RayHit& hit) noexcept {
        strike_point={hit.x+.5f,hit.y+.5f,hit.z+.5f};
        const int loss=sound_loss(strike_point,12.f);
        if(loss<0)return;
        const auto cue=voxel::break_cue(block);
        if(play_cue(voxel::hit_cue(cue),loss))return;
        if(fetching_break && wanted_break==cue){pending_strike=block;return;}
        play_effect(block,0,loss);
    }
    void stop_cues() noexcept {
        pending_voice=voxel::Cue::count;
        pending_strike=voxel::kAir;
        if(audio)for(unsigned track=0;track<5;++track){
            if(used_sound_tracks&(1u<<track))(void)audio->control_sound(pxa::SoundTrack(track),pxa::MusicAction::stop);
        }
        used_sound_tracks=0;
    }

    void play_effect(std::uint8_t block,unsigned action,int loss=0)noexcept {
        if(loss<0)return;
        if(!audio||!settings.sound)return;
        voxel::ContactSound sound(block,action,next_random(),loss);
        std::array<std::int16_t,voxel::ContactSound::packet_samples> samples;
        pxa::Result<void> result;
        if(audio->format().sample_rate!=voxel::ContactSound::sample_rate||audio->format().channels!=1)
            result=audio->tone({.frequency_hz=220,.duration_ms=40,.gain_db_q8=std::int16_t((-24-loss)*256),.waveform=pxa::Waveform::triangle,.attack_ms=2,.release_ms=30});
        else while(sound.remaining()){
            const auto n=sound.render(samples);
            auto written=audio->write_pcm(std::as_writable_bytes(std::span{samples}.first(n)));
            if(!written||*written!=n*2){result=std::unexpected(written?pxa::Error::would_block:written.error());break;}
        }
#if VOXEL_VALIDATE
        // Keep validation traffic below the device's bounded log ring: one
        // hit sample per block is enough; always retain failures and actions.
        if(app_context&&(action!=0||digging.elapsed<.12f||!result)){char msg[96];std::snprintf(msg,sizeof(msg),"VOXEL-SOUND block=%u action=%u ok=%u error=%d",unsigned(block),action,unsigned(bool(result)),result?0:int(result.error()));(void)app_context->log().write(pxa::LogLevel::info,msg);}
#else
        (void)result;
#endif
    }
#if VOXEL_VALIDATE
    std::uint32_t edit_count = 0, last_edit = 0;
    void record_edit(int x, int y, int z, unsigned block, unsigned kind) noexcept {
        last_edit = unsigned(x) | (unsigned(y) << 6) | (unsigned(z) << 11) |
                    (block << 17) | (kind << 22);
        ++edit_count;
    }
#endif

    static constexpr int kMaxParticles = 64;
    pxa::game::RecyclingPool<voxel::Particle, kMaxParticles> particles;
    std::uint32_t rng = 0x2545f491u;

    std::uint32_t next_random() noexcept {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return rng;
    }

    float random_unit() noexcept {
        return static_cast<float>(next_random() & 0xffffu) / 65535.0f;
    }

    void emit_chips(float x,float y,float z,std::uint8_t block,int count,
                    float spread,int nx=0,int ny=0,int nz=0,voxel::ParticleKind kind=voxel::ParticleKind::chip) noexcept {
        if(!settings.effects)return;
        const auto face=ny>0?voxel::kFaceTop:ny<0?voxel::kFaceBottom:voxel::kFaceSide;
        const auto slot=voxel::block_info(block).texture[face];
        for(int i=0;i<count;++i){
            const float dx=random_unit()-.5f,dy=random_unit()-.5f,dz=random_unit()-.5f;
            auto& p=particles.acquire();
            p.x=x+dx*spread*(1-std::abs(nx));p.y=y+dy*spread*(1-std::abs(ny));p.z=z+dz*spread*(1-std::abs(nz));
            p.vx=dx*2.8f+nx*.95f;p.vy=1.3f+dy*2.f+ny*.75f;p.vz=dz*2.8f+nz*.95f;
            p.life=.26f+random_unit()*.28f;p.slot=slot;p.patch=std::uint8_t(next_random());p.kind=kind;
        }
    }

    void spawn_debris(int x,int y,int z,std::uint8_t block) noexcept {
        emit_chips(x+.5f,y+.5f,z+.5f,block,6+6*settings.quality,.88f);
        if(block==voxel::kIronOre||block==voxel::kCopperOre)
            emit_chips(x+.5f,y+.6f,z+.5f,block,2+settings.quality,.55f,0,1,0,voxel::ParticleKind::spark);
    }
    bool initializing = false;
    bool dense_leaves_available=false;
    bool sky_texture_available=false;
    std::uint32_t frames = 0;
    std::uint32_t last_faces = 0;
    std::uint32_t last_batches = 0;
    bool last_exhausted = false;
    bool submit_error_logged = false;
    std::uint32_t hud_window_us = 0;
    std::uint32_t fps_frames = 0;

    voxel::HudLayout hud;
    pxa::input::Controller controller;
    voxel::ControllerLookAxis controller_yaw,controller_pitch;
    voxel::PadMap pad_map=voxel::preset(voxel::PadLayout::xbox);
    unsigned pad_actions=0,chord_suppressed=0,stick_menu_dir=0,stick_quarantine=0;
    voxel::StickVector left_stick{},right_stick{};
    unsigned stick_presence=0;
    int bind_index=0;
    unsigned capture_keys=0;
    std::uint64_t capture_start=0;
    std::optional<voxel::PadMap> custom_pad;
    bool capture_invalid=false;
    char use_help[64]="R 操作",bag_help[72]="L/SELECT+A 背包";
    void refresh_pad_help() noexcept {
        char key[40];
        const auto bindings = voxel::gameplay_bindings(pad_map, stick_presence);
        voxel::binding_name(bindings.keys[unsigned(voxel::PadAction::use)],key);
        std::snprintf(use_help,sizeof(use_help),"%s 操作",key);
        voxel::binding_name(bindings.keys[unsigned(voxel::PadAction::bag)],key);
        std::snprintf(bag_help,sizeof(bag_help),"%s 背包",key);
    }
    std::uint32_t controller_blocked=0;
    std::uint64_t menu_repeat_us=0;
    float place_repeat_seconds=0;
    int menu_focus=-1;
    bool controller_navigation=false,controller_wait_release=false;
    bool touch_input=true;
#include "voxel_creatures.inc"
#include "voxel_session.inc"
#include "voxel_menu.inc"

#if VOXEL_PROFILE
    pxa::game::StageStatistics<6> stage_stats;
#endif

    /* ---- movement ------------------------------------------------------ */

    bool collides(float px, float py, float pz) const noexcept {
        const int x0 = static_cast<int>(std::floor(px - kPlayerRadius));
        const int x1 = static_cast<int>(std::floor(px + kPlayerRadius));
        const int y0 = static_cast<int>(std::floor(py));
        const int y1 = static_cast<int>(std::floor(py + kPlayerHeight));
        const int z0 = static_cast<int>(std::floor(pz - kPlayerRadius));
        const int z1 = static_cast<int>(std::floor(pz + kPlayerRadius));
        for (int x = x0; x <= x1; ++x)
            for (int y = y0; y <= y1; ++y)
                for (int z = z0; z <= z1; ++z)
                    if (world.solid(x, y, z)) return true;
        return false;
    }

    void move_axis(int axis, float amount) noexcept {
        if (amount == 0.0f) return;
        const float x = camera.x + (axis == 0 ? amount : 0.0f);
        const float y = camera.y + (axis == 1 ? amount : 0.0f);
        const float z = camera.z + (axis == 2 ? amount : 0.0f);
        if(axis!=1&&world.streaming()&&(!world.in_bounds(int(std::floor(x-kPlayerRadius)),0,int(std::floor(z-kPlayerRadius)))||
           !world.in_bounds(int(std::floor(x+kPlayerRadius)),0,int(std::floor(z+kPlayerRadius)))))return;
        if (!collides(x, y, z)) {
            camera.x = x;
            camera.y = y;
            camera.z = z;
        } else if (axis == 1) {
            velocity_y = 0.0f;
        }
    }

    void update_stream(bool warm=false) noexcept {
        if(!world.streaming())return;
        const int ox=world.origin_x(),oz=world.origin_z();
        world.focus(ox+int(std::floor(camera.x)),oz+int(std::floor(camera.z)),budget_max_distance,warm);
        const int dx=world.origin_x()-ox,dz=world.origin_z()-oz;
        if(dx||dz){
            camera.x-=dx;camera.z-=dz;
            digging.rebase(dx,dz);
            strike_point.x-=dx;strike_point.z-=dz;voice_point.x-=dx;voice_point.z-=dz;
            for(auto& mob:creatures)if(mob.active()||mob.loot||mob.flash>0){mob.x-=dx;mob.z-=dz;}
            for(auto& p:particles.items())if(p.life>0){p.x-=dx;p.z-=dz;}
        }
        world.pump(1);
    }

    void respawn() noexcept {
        shore_top=-1;
        if(world.streaming()){
            // Snap directly to spawn, including after death very far from home.
            world.focus(voxel::kWorldX/2,voxel::kWorldZ/2,budget_max_distance,true);
        }
        const int home_x=voxel::kWorldX/2-(world.streaming()?world.origin_x():0);
        const int home_z=voxel::kWorldZ/2-(world.streaming()?world.origin_z():0);
        int spot_x=home_x;
        int spot_z=home_z;
        if(world.streaming()){
            int best=-1000;
            for(int z=home_z-6;z<=home_z+6;++z)for(int x=home_x-6;x<=home_x+6;++x){
                if(!world.in_bounds(x,0,z))continue;
                const int ground=world.highest_block(x,z);
                const auto base=world.at(x,ground,z);
                if(base!=voxel::kGrass&&base!=voxel::kSand&&base!=voxel::kSnow)continue;
                if(world.at(x,ground+1,z)!=voxel::kAir||world.at(x,ground+2,z)!=voxel::kAir)continue;
                int clear=0;
                for(int step=1;step<=6;++step){
                    bool open=true;
                    for(int side=-1;side<=1;++side)
                        open&=world.in_bounds(x+side,0,z+step)&&!world.solid(x+side,ground+2,z+step);
                    if(!open)break;
                    ++clear;
                }
                int score=16*clear-std::abs(x-home_x)-std::abs(z-home_z);
                if(score>best){best=score;spot_x=x;spot_z=z;}
            }
        }else for (int radius = 0; radius < 12; ++radius) {
            bool found = false;
            for (int offset = -radius; offset <= radius && !found; offset += 2) {
                const int x=home_x+offset;
                const int z=home_z+(radius-std::abs(offset));
                if (!world.in_bounds(x, 2, z)) continue;
                const int ground = world.highest_block(x, z);
                const auto surface=world.at(x,ground,z);
                if(surface==voxel::kWood||surface==voxel::kLeaves||surface==voxel::kCactus||
                   ground+3>=voxel::kWorldY)continue;
                if (world.at(x, ground + 1, z) != voxel::kAir ||
                    world.at(x, ground + 2, z) != voxel::kAir)
                    continue;
                spot_x = x;
                spot_z = z;
                found = true;
            }
            if (found) break;
        }
        const int ground = world.highest_block(spot_x, spot_z);
        camera.x = static_cast<float>(spot_x) + 0.5f;
        camera.z = static_cast<float>(spot_z) + 0.5f;
        camera.y = static_cast<float>(world.streaming()?std::max(ground,voxel::kSeaLevel):ground) + 1.05f;
        camera.yaw = 0.0f;
        camera.pitch = 0.0f;
        velocity_y = 0.0f;
        flying = false;
    }

    void look(float yaw_delta, float pitch_delta) noexcept {
        camera.yaw += yaw_delta;
        camera.pitch = std::clamp(camera.pitch + pitch_delta, -1.35f, 1.35f);
        if (camera.yaw > 3.14159265f) camera.yaw -= 6.28318531f;
        if (camera.yaw < -3.14159265f) camera.yaw += 6.28318531f;
    }

    pxa::game3d::Vec3 action_direction(bool finger) const noexcept {
        pxa::game3d::Vec3 ray;
        if(!finger||!projector||!renderer){camera.forward(ray.x,ray.y,ray.z);return ray;}
        const auto basis=pxa::game3d::CameraBasis::from_pose({},camera.yaw,camera.pitch);
        const auto& info=renderer->info();
        const float u=(mine_x/hud.width-.5f)*info.render_width/projector->focal_length();
        const float v=(mine_y/hud.height-.5f)*info.render_height/projector->focal_length();
        const float inv=1.f/std::sqrt(1+u*u+v*v);
        auto component=[&](const auto& axis){return (axis.x*u+axis.y*v+axis.z)*inv;};
        return {component(basis.axes[0]),component(basis.axes[1]),component(basis.axes[2])};
    }
    bool finger_mining() const noexcept {
        return mining&&direct_mine;
    }
    voxel::RayHit target(pxa::game3d::Vec3 ray) const noexcept {
        return voxel::raycast(world,camera.x,camera.y+kEyeHeight,camera.z,ray.x,ray.y,ray.z,kReach);
    }
    voxel::RayHit target(bool finger=false) const noexcept {return target(action_direction(finger));}

    bool collect(std::uint8_t item) noexcept {
        const bool empty=!inventory.slots[hotbar].count;
        if(!inventory.add(item))return false;
        if(empty)for(int i=0;i<kQuickCount;++i)
            if(inventory.slots[i].block==item&&inventory.slots[i].count){hotbar=i;break;}
        return true;
    }

    bool hint(const char* message) noexcept {
        action_hint=message;action_hint_seconds=1.8f;return false;
    }

    void jump() noexcept {
        if(!flying&&on_ground){velocity_y=kJumpSpeed;on_ground=false;}
    }

    bool mine(const voxel::RayHit& hit) noexcept {
        if (!hit.hit) return false;
        const std::uint8_t removed = world.at(hit.x, hit.y, hit.z),tool=selected_block();
        const auto drop=survival.enabled()&&removed==voxel::kBush?std::uint8_t(voxel::kBerry):removed==voxel::kCoalOre?std::uint8_t(voxel::kCoal):removed;
        if(voxel::mining_seconds(removed)==0)return false;
        if(survival.enabled()&&!voxel::can_harvest(removed,tool))return hint(removed==voxel::kIronOre?"需要石镐":"需要镐");
        if(!world.can_edit(hit.x,hit.y,hit.z))return hint("方块修改已满");
        if(!collect(drop))return false;
        world.set(hit.x, hit.y, hit.z, voxel::kAir);
        const int loss=sound_loss({hit.x+.5f,hit.y+.5f,hit.z+.5f},12.f);
        if(loss>=0 && !play_cue(voxel::break_cue(removed),loss))play_effect(removed,1,loss);
        action_hint_seconds=0;dirty_save=true;
#if VOXEL_VALIDATE
        record_edit(hit.x, hit.y, hit.z, removed, 1);
        if(app_context){char msg[96];std::snprintf(msg,sizeof(msg),"VOXEL-MINED block=%u tool=%u elapsed_ms=%u",unsigned(removed),unsigned(tool),unsigned(digging.elapsed*1000));(void)app_context->log().write(pxa::LogLevel::info,msg);}
#endif
        spawn_debris(hit.x, hit.y, hit.z, removed);
        if(voxel::tool_life(tool))inventory.damage(hotbar);
        return true;
    }

    bool place(bool finger=false) noexcept {
        const auto stack=inventory.slots[hotbar];
        if(!stack.count||stack.block==voxel::kAir)return hint("空手 先挖掘方块");
        const auto block=stack.block;
        if(survival.enabled()&&voxel::nutrition(block)){
            if(survival.hunger==voxel::kVitalsMax)return hint("饱食度已满");
            auto bag=inventory;
            if(!bag.consume(hotbar))return false;
            if((block==voxel::kSoup||block==voxel::kBerryBowl)&&!bag.add(voxel::kBowl))return hint("背包已满");
            survival.eat(voxel::nutrition(block));inventory=bag;dirty_save=true;action_hint_seconds=0;
            play_cue(voxel::Cue::crunch);
            return true;
        }
        if(block>=voxel::kBlockCount||!voxel::valid_item(block))return hint("请选择方块");
        const voxel::RayHit hit = target(finger);
        if (!hit.hit) return hint("准星未指向方块");
        const int x = hit.x + hit.nx;
        const int y = hit.y + hit.ny;
        const int z = hit.z + hit.nz;
        if (!world.in_bounds(x, y, z)) return hint("此处无法放置");
        // Leaves and glass are real blocks; placing cannot delete them for free.
        const auto displaced=world.at(x,y,z);
        if (displaced!=voxel::kAir && displaced!=voxel::kWater) return hint("此处无法放置");
        const float fx = static_cast<float>(x);
        const float fy = static_cast<float>(y);
        const float fz = static_cast<float>(z);
        const bool overlaps = fx + 1.0f > camera.x - kPlayerRadius &&
                              fx < camera.x + kPlayerRadius &&
                              fz + 1.0f > camera.z - kPlayerRadius &&
                              fz < camera.z + kPlayerRadius &&
                              fy + 1.0f > camera.y &&
                              fy < camera.y + kPlayerHeight;
        if (overlaps) return hint("此处无法放置");
        if(!world.can_edit(x,y,z))return hint("方块修改已满");
        if(!inventory.consume(hotbar))return hint("空手 先挖掘方块");
        world.set(x, y, z, block);digging.reset();
        action_hint_seconds=0;
        dirty_save=true;
#if VOXEL_VALIDATE
        record_edit(x, y, z, block, 2);
#endif
        emit_chips(x+.5f+hit.nx*.52f,y+.5f+hit.ny*.52f,z+.5f+hit.nz*.52f,block,2,.35f,hit.nx,hit.ny,hit.nz);play_effect(block,2,sound_loss({x+.5f,y+.5f,z+.5f},12.f));
        return true;
    }

    void cycle_hotbar(int delta) noexcept {
        hotbar = (hotbar + delta + kQuickCount) % kQuickCount;
        action_hint_seconds=0;ui_dirty=true;
    }

    std::uint8_t selected_block() const noexcept {
        return inventory.slots[hotbar % kQuickCount].block;
    }

    /* ---- application input -------------------------------------------- */

    // The lower-left stick and swipe-to-look each own a touch until release.
    bool stick_active = false;
    int stick_pointer = -1;
    float stick_origin_x = 0.0f;
    float stick_origin_y = 0.0f;
    int stick_draw_x=0,stick_draw_y=0;
    float move_right = 0.0f;
    float move_forward = 0.0f;
    bool look_active = false,look_dragged=false,touch_sprinting=false;
    float mine_x=0,mine_y=0;
    std::uint64_t last_jump_tap=0;
    bool action_visible(int index) const noexcept {
        if(index==2)return true;
        if(index==4)return flying;
        if(index==3)return false; // Jump also ascends in flight.
        return !settings.tap_blocks;
    }
    int look_pointer = -1;
    int mine_pointer = -1, up_pointer = -1, down_pointer = -1, place_pointer = -1;
    float look_last_x = 0.0f;
    float look_last_y = 0.0f;
    std::uint64_t last_draw_tick_us = 0;
    bool mining = false;
    static constexpr std::uint64_t kHoldUs=300000;
    std::uint64_t mine_down_us=0,mine_sample_us=0;
    bool direct_mine=false,creature_gesture=false;
    bool up_held = false;
    bool down_held = false;

    void on_pointer(pxa::Context&,const pxa::input::Pointer& pointer)noexcept {on_pointer(pointer);}

    voxel::Rect action_rect(int index) const noexcept {
        return controls.action(index,settings.tap_blocks);
    }
    void button_center(int index, float& cx, float& cy) const noexcept {
        const auto rect=action_rect(index);
        cx=static_cast<float>(rect.cx());
        cy=static_cast<float>(rect.cy());
    }

    void on_pointer(const pxa::ui::CanvasPointer& input) noexcept {
        auto pointer=input;
        pointer.x=pxa::ui::canvas_to_surface_coordinate(input.x,display);
        pointer.y=pxa::ui::canvas_to_surface_coordinate(input.y,display);
        using namespace pxa::ui;using enum voxel::Screen;
        if(pointer.phase==pointer_phase_down){touch_input=true;controller_navigation=false;ui_dirty=true;}
        if(screen!=game){
            if(busy||initializing)return;
            if(pointer.phase==pointer_phase_down&&ui_pointer<0){
                for(unsigned i=0;i<menu_hit_count;++i)if(menu_hits[i].rect.contains(pointer.x,pointer.y)){ui_pointer=pointer.pointer_id;ui_pressed=menu_focus=int(i);ui_dirty=true;break;}
            }else if(pointer.phase==pointer_phase_move&&pointer.pointer_id==ui_pointer&&menu_focus>=0&&unsigned(menu_focus)<menu_hit_count){
                const int active=menu_hits[menu_focus].rect.contains(pointer.x,pointer.y)?menu_focus:-1;
                if(active!=ui_pressed){ui_pressed=active;ui_dirty=true;}
            }else if(pointer.pointer_id==ui_pointer&&(pointer.phase==pointer_phase_up||pointer.phase==pointer_phase_cancel)){
                int pressed=ui_pressed;ui_pointer=ui_pressed=-1;ui_dirty=true;
                if(pointer.phase==pointer_phase_up&&pressed>=0&&unsigned(pressed)<menu_hit_count&&menu_hits[pressed].rect.contains(pointer.x,pointer.y)){auto hit=menu_hits[pressed];menu_action(hit.action,hit.argument);}
            }return;
        }
        if(busy)return;
        if(pointer.phase==pointer_phase_down){
            if(controls.menu.contains(pointer.x,pointer.y)){show(pause);return;}
            if(controls.bag.contains(pointer.x,pointer.y)){show(inventory);return;}
            for(int i=0;i<(flying?5:3);++i)if(action_visible(i)&&action_rect(i).contains(pointer.x,pointer.y)){
                if(i==0){
                    begin_mining(pointer.pointer_id,pointer.timestamp_us);
                }else if(i==1&&place_pointer<0){
                    place_pointer=pointer.pointer_id;
                    (void)place();place_repeat_seconds=.35f;
                }
                else if(i==2&&up_pointer<0&&swim_pointer<0){
                    const auto now=pointer.timestamp_us;
                    const bool twice=last_jump_tap&&now>last_jump_tap&&now-last_jump_tap<=310000;
                    if(!survival.enabled()&&twice){
                        settings.flight=flying=!flying;velocity_y=0;dirty_save=true;
                        last_jump_tap=0;
                    }else last_jump_tap=now;
                    if(flying){up_pointer=pointer.pointer_id;up_held=true;}
                    else{jump();swim_pointer=pointer.pointer_id;swim_held=true;}
                }
                else if(i==3&&up_pointer<0){up_pointer=pointer.pointer_id;up_held=true;}
                else if(i==4&&down_pointer<0){down_pointer=pointer.pointer_id;down_held=true;}
                return;
            }
            if(controls.hotbar.contains(pointer.x,pointer.y)){
                int rel=pointer.x-controls.hotbar.x;int slot=rel/(controls.slot+controls.gap);
                if(slot<kQuickCount&&rel%(controls.slot+controls.gap)<controls.slot){hotbar=slot;dirty_save=true;}return;
            }
            const bool in_stick=controls.movement_zone(settings.tap_blocks).contains(pointer.x,pointer.y);
            if(in_stick&&!stick_active){
                const auto center=controls.stick_center(pointer.x,pointer.y,settings.tap_blocks);
                stick_draw_x=center.first;stick_draw_y=center.second;
                stick_pointer=pointer.pointer_id;stick_active=true;stick_origin_x=float(pointer.x);stick_origin_y=float(pointer.y);move_right=move_forward=0;
            }else if(!in_stick){
                // A stationary action finger can keep digging while a new finger turns.
                const bool owns_view=!look_active||(finger_mining()&&mine_pointer==look_pointer);
                if(owns_view){
                    look_pointer=pointer.pointer_id;look_active=true;look_dragged=false;
                    look_last_x=float(pointer.x);look_last_y=float(pointer.y);
                }
                if(settings.tap_blocks&&!mining){
                    mine_x=float(pointer.x);mine_y=float(pointer.y);
                    begin_mining(pointer.pointer_id,pointer.timestamp_us,true);
                }
            }return;
        }
        if(pointer.phase==pointer_phase_move){
            if(stick_active&&pointer.pointer_id==stick_pointer){
                float x=(float(pointer.x)-stick_origin_x)/controls.stick_radius,y=(stick_origin_y-float(pointer.y))/controls.stick_radius;
                float length=std::sqrt(x*x+y*y);
                touch_sprinting=y>(touch_sprinting?.98f:1.18f)&&std::abs(x)<y*.75f;
                ui_dirty=true;
                if(length<.10f)move_right=move_forward=0;
                else{float gain=(std::min(length,1.f)-.10f)/(.90f*length);move_right=x*gain;move_forward=y*gain;}
            }else if((look_active&&pointer.pointer_id==look_pointer)||
                     (finger_mining()&&pointer.pointer_id==mine_pointer)){
                float dx=float(pointer.x)-look_last_x,dy=float(pointer.y)-look_last_y;
                if(finger_mining()&&pointer.pointer_id==mine_pointer){
                    dx=float(pointer.x)-mine_x;dy=float(pointer.y)-mine_y;
                    const float slop=touch_slop(pointer.timestamp_us);
                    if(dx*dx+dy*dy<=slop*slop)return;
                    finish_mining(false);
                    if(pointer.pointer_id!=look_pointer)return;
                }else if(settings.tap_blocks&&!look_dragged){
                    const float slop=std::max(3.f,5.f*controls.scale);
                    if(dx*dx+dy*dy<=slop*slop)return;
                }
                look_dragged=true;
                look_last_x=float(pointer.x);look_last_y=float(pointer.y);
                const float sensitivity[]={.65f,1.f,1.5f};
                float gain=sensitivity[settings.sensitivity]/std::max(.5f,controls.scale);
                look(dx*.006f*gain,dy*.005f*gain*(settings.invert_y?-1.f:1.f));dirty_save=true;
            }
            if(pointer.pointer_id==place_pointer&&!controls.actions[1].contains(pointer.x,pointer.y)){
                place_pointer=-1;place_repeat_seconds=0;
            }
            return;
        }
        if(pointer.phase==pointer_phase_up||pointer.phase==pointer_phase_cancel){
            ui_dirty=true;
            if(pointer.pointer_id==mine_pointer&&finger_mining()){
                const float dx=pointer.x-mine_x,dy=pointer.y-mine_y,slop=touch_slop(pointer.timestamp_us);
                finish_mining(pointer.phase==pointer_phase_up&&dx*dx+dy*dy<=slop*slop,true,pointer.timestamp_us);
            }
            if(pointer.pointer_id==place_pointer){place_pointer=-1;place_repeat_seconds=0;}
            if(pointer.pointer_id==mine_pointer){
                finish_mining(pointer.phase==pointer_phase_up&&controls.actions[0].contains(pointer.x,pointer.y),false,pointer.timestamp_us);
            }
            if(pointer.pointer_id==swim_pointer){swim_pointer=-1;swim_held=false;}
            if(pointer.pointer_id==up_pointer){up_held=false;up_pointer=-1;}
            if(pointer.pointer_id==down_pointer){down_held=false;down_pointer=-1;}
            if(pointer.pointer_id==stick_pointer){stick_active=touch_sprinting=false;stick_pointer=-1;move_right=move_forward=0;}
            if(pointer.pointer_id==look_pointer){
                look_active=finger_mining();look_pointer=look_active?mine_pointer:-1;
                look_last_x=mine_x;look_last_y=mine_y;look_dragged=false;
            }
        }
    }

#include "voxel_controller.inc"

    static float text_width(std::string_view text,float scale)noexcept {
        int width=0;
        for(std::size_t at=0;at<text.size();)width+=voxel::font_next(text,at)<128?8:12;
        return width*scale;
    }

    void draw_text(pxa::game::Frame& frame,std::string_view message,float x,float y,
                   float scale,float sx,float sy,std::uint16_t color=0xffff)const noexcept {
        // Fixed small batches use 16 bytes per glyph; INDEX8 is interpreted
        // as grayscale coverage, blended against the actual background.
        std::array<pxa::game::Sprite,8> batch{};unsigned count=0;std::uint8_t slot=46;
        auto flush=[&]{if(count){frame.sprites({slot},std::span{batch}.first(count),{.transparent_index0=true,.solid_color=true,.texel_alpha=true,.color={color}});count=0;}};
        const int cell=font_size;
        for(std::size_t at=0;at<message.size();){auto c=voxel::font_next(message,at);auto index=voxel::font_index(c);
            if(index>=0&&c!=' '){
                unsigned columns=voxel::kFontColumns,top=0;
                const bool extra=cell==18&&index>=voxel::kLargeFontPageGlyphs;
                const std::uint8_t next=extra?kHudTexture:46;
                if(next!=slot){flush();slot=next;}
                if(extra){index-=voxel::kLargeFontPageGlyphs;columns=voxel::kHudFontColumns;top=voxel::kHudFontTop;}
                batch[count++]={
                    .x=std::int16_t(std::lround((x-(c<128?2*scale:0))*sx/16)),.y=std::int16_t(std::lround(y*sy/16)),
                    .width=std::uint16_t(std::max(1l,std::lround(12*scale*sx/16))),.height=std::uint16_t(std::max(1l,std::lround(12*scale*sy/16))),
                    .source_x=std::uint16_t((index%columns)*cell),.source_y=std::uint16_t(top+(index/columns)*cell),
                    .source_width=std::uint16_t(cell),.source_height=std::uint16_t(cell)};
                if(count==batch.size())flush();
            }x+=(c<128?8:12)*scale;
        }flush();
    }

    void draw_hud(pxa::game::Frame& frame, std::uint16_t width,
                  std::uint16_t height) const noexcept {
        const float scale_x =
            static_cast<float>(width) / static_cast<float>(hud.width) * 16.0f;
        const float scale_y =
            static_cast<float>(height) / static_cast<float>(hud.height) * 16.0f;
        auto qx = [scale_x](float logical) {
            return static_cast<std::int16_t>(std::lround(logical * scale_x));
        };
        auto qy = [scale_y](float logical) {
            return static_cast<std::int16_t>(std::lround(logical * scale_y));
        };
        auto rect = [&](float x0, float y0, float x1, float y1,
                        pxa::game::Color565 color) {
            const auto left=qx(x0),top=qy(y0),right=qx(x1),bottom=qy(y1);
            if(left<right&&top<bottom)
                frame.quad({left,top,right,top,right,bottom,left,bottom},color);
        };
        constexpr pxa::game::Color565 kPanel{0x1124};
        constexpr pxa::game::Color565 kIcon{0xef7d};
        constexpr pxa::game::Color565 kSelect{0xef08};
        // All touch controls and item counts share one indexed sprite batch.
        std::array<pxa::game::Sprite,40> sprites;
        unsigned sprite_count=0;
        const auto sprite=[&](float x,float y,float w,float h,int u,int v,int sw,int sh){
            const auto left=std::int16_t(std::lround(x*scale_x/16));
            const auto top=std::int16_t(std::lround(y*scale_y/16));
            const auto right=std::int16_t(std::lround((x+w)*scale_x/16));
            const auto bottom=std::int16_t(std::lround((y+h)*scale_y/16));
            if(right<=left||bottom<=top)return;
            sprites[sprite_count++]={left,top,std::uint16_t(right-left),std::uint16_t(bottom-top),
                std::uint16_t(u),std::uint16_t(v),std::uint16_t(sw),std::uint16_t(sh)};
        };

        const float bar_left=hud.hotbar_x,bar_top=hud.hotbar_y;
        const float bar_width=(VOXEL_BENCH_SCENE?8:kQuickCount)*(hud.slot+hud.slot_gap);
        rect(bar_left-2,bar_top-2,bar_left+bar_width,bar_top+hud.slot+2,{0x08e2});
        for (int index = 0; index < (VOXEL_BENCH_SCENE?8:kQuickCount); ++index) {
            const float slot = static_cast<float>(hud.slot);
            const float x0 = static_cast<float>(hud.hotbar_x) +
                             static_cast<float>(index) * (slot + hud.slot_gap);
            const float y0 = static_cast<float>(hud.hotbar_y);
            rect(x0,y0,x0+slot,y0+slot,kPanel);
            rect(x0,y0,x0+slot,y0+1,{0x3288});
            const std::uint8_t block = inventory.slots[index].block;
            if(block!=voxel::kAir){
            if(!VOXEL_BENCH_SCENE&&block>=voxel::kStick)voxel::draw_tool_icon(frame,block,x0+2,y0+2,slot-4,slot-4);
            else{
            const std::uint8_t texture = voxel::block_info(block).texture[1];
            const std::array<pxa::game::Vertex, 4> icon{{
                {.x_q4 = qx(x0 + 2.0f), .y_q4 = qy(y0 + 2.0f), .u_q4 = 0,
                 .v_q4 = 0, .light = 0, .depth_q8 = 1},
                {.x_q4 = qx(x0 + slot - 2.0f), .y_q4 = qy(y0 + 2.0f),
                 .u_q4 = 256, .v_q4 = 0, .light = 0, .depth_q8 = 1},
                {.x_q4 = qx(x0 + slot - 2.0f), .y_q4 = qy(y0 + slot - 2.0f),
                 .u_q4 = 256, .v_q4 = 256, .light = 0, .depth_q8 = 1},
                {.x_q4 = qx(x0 + 2.0f), .y_q4 = qy(y0 + slot - 2.0f),
                 .u_q4 = 0, .v_q4 = 256, .light = 0, .depth_q8 = 1}}};
            pxa::game::PolygonOptions icon_options;
            icon_options.affine_uv = true;
            icon_options.painter = true;
            icon_options.transparent_index0 = true;
            frame.textured_quad(pxa::game::AtlasBinding{texture}, icon,
                                icon_options);
            }
            }
            if (index == hotbar) {
                rect(x0, y0, x0 + slot, y0 + 1.6f, kSelect);
                rect(x0, y0 + slot - 1.6f, x0 + slot, y0 + slot, kSelect);
                rect(x0, y0, x0 + 1.6f, y0 + slot, kSelect);
                rect(x0 + slot - 1.6f, y0, x0 + slot, y0 + slot, kSelect);
            }
            /* Only the inventory's real count is drawn. */
            const float digit_w = slot * 0.28f;
            const float digit_h = digit_w * 6.0f / 4.0f;
            const unsigned count=inventory.slots[index].count;
            if(count>=10)
                sprite(x0+slot-digit_w*2.4f,y0+slot-digit_h-1,digit_w,digit_h,
                       16+4*(count/10),20,4,5);
            if(count>1)
                sprite(x0+slot-digit_w*1.1f,y0+slot-digit_h-1,digit_w,digit_h,
                       16+4*(count%10),20,4,5);
            if(const auto wear=inventory.slots[index].wear){
                const float used=(slot-4)*wear/voxel::tool_life(block);
                rect(x0+2,y0+slot-3,x0+slot-2,y0+slot-2,kPanel);
                rect(x0+2,y0+slot-3,x0+2+used,y0+slot-2,{0x87e0});
            }
        }

        if(survival.enabled()){
            const float y=controls.hotbar.y-15*controls.scale;
            const float h=4*controls.scale,w=52*controls.scale;
            const auto [left,right]=controls.horizontal(int(y)-1,int(2*h)+4);
            // Keep the gauges between the thumb controls even on 320 px screens.
            // Reserve the bubble row when dry so the health bar stays in place.
            const float x=(left+right-100*controls.scale)*.5f;
            rect(x-1,y-1,x+w+1,y+2*h+3,kPanel);
            rect(x,y,x+w*survival.health/voxel::kVitalsMax,y+h,{0xf986});
            rect(x,y+h+1,x+w*survival.hunger/voxel::kVitalsMax,y+2*h+1,{0xf5a2});
            if(survival.submerged_ms){
                const unsigned air=survival.air_segments();
                const float size=8*controls.scale;
                for(int i=0;i<5;++i){
                    const int level=std::clamp(int(air)-2*i,0,2);
                    const int tile=air<=2&&(level||air==0)?level+3:level;
                    sprite(x+w+(4+9*i)*controls.scale,y,size,size,72+8*tile,0,7,7);
                }
            }
        }
        if((touch_input||!controller.connected())&&!VOXEL_BENCH_SCENE){
            const float radius=controls.stick_radius*.82f;
            const float x=stick_active?stick_draw_x:controls.stick_home_x;
            const float y=stick_active?stick_draw_y:controls.stick_home_y;
            sprite(x-radius,y-radius,2*radius,2*radius,96,64,32,32);
            const float knob=radius*.39f;
            const float kx=x+move_right*radius*.55f,ky=y-move_forward*radius*.55f;
            sprite(kx-knob,ky-knob,2*knob,2*knob,0,96,32,32);
        }

        if(controller.connected()&&!touch_input){
            using namespace pxa::input;
            const bool aiming=chord_suppressed!=0;
            const float x=controls.display.safe.left+5*controls.scale;
            const float y=controls.display.safe.top+6*controls.scale;
            const float text_scale=controls.text_scale*.8f;
            const std::string_view help=use_help,actions=bag_help;
            const float line=12*text_scale;
            const float w=std::max(text_width(help,text_scale),text_width(actions,text_scale))+6*controls.scale;
            const float h=2*line+4*controls.scale;
            rect(x,y,x+w,y+h,kPanel);
            if(aiming)rect(x,y+h-1.5f,x+w,y+h,kSelect);
            draw_text(frame,help,x+3*controls.scale,y+2*controls.scale,text_scale,scale_x,scale_y);
            draw_text(frame,actions,x+3*controls.scale,y+2*controls.scale+line,text_scale,scale_x,scale_y);
        }
        if(action_hint_seconds>0){
            const float y=controls.hotbar.y-(survival.enabled()?35:18)*controls.scale;
            const auto [left,right]=controls.horizontal(int(y),int(16*controls.scale));
            float scale=controls.text_scale*.85f;
            const float available=std::max(1.f,float(right-left)-12*controls.scale);
            const float wanted=text_width(action_hint,scale);
            if(wanted>available)scale*=available/wanted;
            const float w=text_width(action_hint,scale)+8*controls.scale,h=12*scale+4*controls.scale;
            const float x=(left+right-w)*.5f;
            rect(x,y,x+w,y+h,kPanel);
            draw_text(frame,action_hint,x+4*controls.scale,y+2*controls.scale,scale,scale_x,scale_y);
        }

        for (int index = 0; index < (flying?5:3); ++index) {
            if(!action_visible(index)||(controller.connected()&&!touch_input))continue;
            float cx = 0.0f;
            float cy = 0.0f;
            button_center(index, cx, cy);
            const float radius = action_rect(index).w*.5f;
            const bool active = (index == 0 && mining) || (index == 1 && place_pointer>=0) || (index==2&&(swim_held||up_held)) || (index == 4 && down_held);
            if(active)rect(cx-radius*.38f,cy+radius-1,cx+radius*.38f,cy+radius+2,kSelect);
            const auto button=action_rect(index);
            const int inset=active?std::max(1,int(controls.scale)):0;
            sprite(button.x+inset,button.y+inset,button.w-2*inset,button.h-2*inset,(index%4)*32,32+(index/4)*32,32,32);
        }
        const auto menu=controls.menu,bag=controls.bag;
        sprite(menu.x,menu.y,menu.w,menu.h,32,64,32,32);
        sprite(bag.x,bag.y,bag.w,bag.h,64,64,32,32);
        frame.sprites({kHudTexture},std::span{sprites}.first(sprite_count));

        const bool direct=settings.tap_blocks&&(touch_input||!controller.connected());
        const float x=direct?mine_x:hud.width*.5f,y=direct?mine_y:hud.height*.5f;
        if(direct&&(!finger_mining()||!mine_long_pressed))return;
        const float arm=std::clamp(6*controls.scale,5.f,12.f);
        rect(x-arm,y-.7f,x+arm,y+.7f,kIcon);
        rect(x-.7f,y-arm,x+.7f,y+arm,kIcon);
        if(mining&&digging.key){
            const float bar_y=y+18*controls.scale,w=44*controls.scale,h=4*controls.scale;
            rect(x-w/2-1,bar_y-1,x+w/2+1,bar_y+h+1,kPanel);
            rect(x-w/2,bar_y,x-w/2+w*digging.progress(),bar_y+h,kSelect);
        }
    }

    void draw_mining_cracks(pxa::game::Frame& frame,const voxel::Camera& eye,const voxel::RayHit& h,bool precise_depth=false)noexcept {
        if(!mining||!digging.key||digging.progress()<=0)return;
        if(!h.hit||(!h.nx&&!h.ny&&!h.nz)||voxel::block_info(world.at(h.x,h.y,h.z)).cutout)return;
        const auto key=voxel::MiningProgress::target_key(h,world.at(h.x,h.y,h.z),selected_block());
        if(key!=digging.key)return;
        const auto basis=pxa::game3d::CameraBasis::from_pose({eye.x,eye.y,eye.z},eye.yaw,eye.pitch);
        using namespace pxa::game3d;
        const int stage=std::min(9,int(digging.progress()*10));
        const int radius=std::min(8,stage+2);
        const float low=(8-radius)/16.f,high=(8+radius)/16.f;
        const float tile_x=129+(stage%4)*18,tile_y=1+(stage/4)*18;
        // At most three front-facing, exposed surfaces. Early stages shade only
        // the small rectangle occupied by the fracture around the centre.
        const int normals[]={eye.x<h.x?-1:int(eye.x>h.x+1),
                             eye.y<h.y?-1:int(eye.y>h.y+1),
                             eye.z<h.z?-1:int(eye.z>h.z+1)};
        for(int axis=0;axis<3;++axis){
            const int n=normals[axis];
            if(!n||world.opaque(h.x+(axis==0?n:0),h.y+(axis==1?n:0),h.z+(axis==2?n:0)))continue;
            std::array<MeshVertex,4> face;
            for(int i=0;i<4;++i){
                const float u=i==1||i==2?high:low,v=i>=2?high:low;
                const float plane=float(n>0)+n*.002f;
                const Vec3 point{h.x+(axis==0?plane:u),h.y+(axis==1?plane:1-v),
                                 h.z+(axis==0?u:axis==1?v:plane)};
                face[i]={basis.to_view(point),tile_x+u*15.9375f,tile_y+v*15.9375f,0};
            }
            std::array<pxa::game::Vertex,Projector::max_polygon_vertices> projected;
            auto count=projector->project_polygon(face,projected);
            if(!count||*count<3)continue;
            auto vertices=std::span{projected}.first(*count);
            if(precise_depth)voxel::encode_scene_depth(vertices);
            for(auto& vertex:vertices){
                if(precise_depth){
                    if(vertex.depth_q8>9)--vertex.depth_q8;
                }else{
                    const auto reciprocal=524288u/vertex.depth_q8;
                    vertex.depth_q8=std::uint16_t(std::max(1u,524288u/(reciprocal+2u)));
                }
            }
            frame.textured_depth_polygon({kHudTexture},vertices,{.transparent_index0=true});
        }
    }

    /* ---- lifecycle ----------------------------------------------------- */

    pxa::Task<void> initialize(pxa::Context& context) {
#if VOXEL_VALIDATE
        (void)context.log().write(pxa::LogLevel::info,"VOXEL-INIT window");
#endif
        if(!bootstrapped){
            auto window=co_await context.window().snapshot(true);
            if(!window&&window.error()==pxa::Error::unsupported)
                window=co_await context.window().snapshot();
            if(!window){initializing=false;co_return std::unexpected(window.error());}
            on_window_changed(*window);
            // The second snapshot follows the orientation request on the
            // Window service. A newer event may already have updated metrics.
            if(orientation_requested){
                if(auto rotated=co_await context.window().snapshot(true))on_window_changed(*rotated);
            }
            if constexpr(!VOXEL_BENCH_SCENE&&!VOXEL_BENCH_DISTANCE){
                if(!audio_permission&&!audio){
                    (void)co_await initialize_audio(context);
                    if(audio)(void)co_await load_sound_assets(context);
                }
            }
        }
        const auto width=window_metrics.pixel_width,height=window_metrics.pixel_height;
        if(!width||!height||width>2047||height>2047){
            initializing=false;
            co_return std::unexpected(pxa::Error::invalid_argument);
        }
        // Release the old depth buffer before allocating another native-size
        // surface. The world and session survive orientation changes.
        renderer.reset();
        projector.reset();
        pxa::game::RenderOptions options;
        options.width = width;
        options.height = height;
        options.scratch = pxa::game::Scratch::depth16;
        // All visible content, including the HUD, is drawn into this surface.
        // The input-only UI tree still lets the Host fall back for overlays.
        options.direct_scanout = true;
        // Consume commands during submit; only Host-owned pixels survive the
        // call. This removes the queued command copies on both supported Hosts.
        options.borrow_commands = true;
        options.max_draw_bytes=commands.capacity();
        auto created=co_await context.game().create(options);
        if(!created){initializing=false;co_return std::unexpected(created.error());}
        if(width!=window_metrics.pixel_width||height!=window_metrics.pixel_height){
            initializing=false;
            co_return pxa::Result<void>{};
        }
        const auto render_info = created->info();
        const float fov=std::min(1.15f,2*std::atan(float(render_info.render_height)/render_info.render_width));
        auto projection = pxa::game3d::Projector::create(
            render_info.render_width, render_info.render_height,
            VOXEL_BENCH_SCENE ? VOXEL_BENCH_FOV : fov, 0.25f,
            VOXEL_BENCH_SCENE ? VOXEL_BENCH_FAR : 64.0f);
        if (!projection) {
            initializing = false;
            co_return std::unexpected(projection.error());
        }

        /* "assets/bNN.pxr": 'b' sits at 7, the two digits at 8 and 9. */
        char path[] = "assets/b00.pxr";
        for (int index = 0; index < kBlockTextures; ++index) {
            if(index==voxel::kSkyTextureSlot)continue;
            path[8] = static_cast<char>('0' + index / 10);
            path[9] = static_cast<char>('0' + index % 10);
            auto loaded =
                co_await context.assets().load(pxa::AssetKind::texture, path);
            if (!loaded) {
                char message[64];
                const int written = std::snprintf(
                    message, sizeof(message), "texture %d failed err=%d", index,
                    static_cast<int>(loaded.error()));
                if (written > 0 && written < static_cast<int>(sizeof(message)))
                    (void)context.log().write(
                        pxa::LogLevel::error,
                        std::string_view(message,
                                         static_cast<std::size_t>(written)));
                initializing = false;
                co_return std::unexpected(loaded.error());
            }
            auto bound = created->bind_asset(*loaded, {static_cast<std::uint8_t>(index)});
            if (!bound) { initializing = false; co_return std::unexpected(bound.error()); }
            // The renderer owns its reference; release each temporary load
            // handle before requesting the next texture.

        }
        {
            auto hud_asset =
                co_await context.assets().load(pxa::AssetKind::texture,
                                               "assets/hud.pxr");
            if (!hud_asset) {
                (void)context.log().write(pxa::LogLevel::error,
                                          "hud atlas load failed");
                initializing = false;
                co_return std::unexpected(hud_asset.error());
            }
            auto bound = created->bind_asset(*hud_asset, {kHudTexture});
            if (!bound) { initializing = false; co_return std::unexpected(bound.error()); }
        }
        auto loaded_palette = co_await context.assets().load(
            pxa::AssetKind::palette,
            (VOXEL_BENCH_SCENE||VOXEL_BENCH_DISTANCE)?"assets/palette-lit.pxr":"assets/palette-world.pxr");
        if (!loaded_palette) {
            initializing = false;
            co_return std::unexpected(loaded_palette.error());
        }
        auto bound = created->bind_asset(*loaded_palette);
        if (!bound) {
            initializing = false;
            co_return std::unexpected(bound.error());
        }
        if constexpr(!VOXEL_BENCH_SCENE&&!VOXEL_BENCH_DISTANCE){
            font_size=voxel::select_font_size(controls.text_scale);
            char font_path[40];std::snprintf(font_path,sizeof(font_path),"assets/menu-font-%d.pxr",font_size);
            auto font=co_await context.assets().load(pxa::AssetKind::texture,font_path);
            if(!font){initializing=false;co_return std::unexpected(font.error());}
            auto bound_font=created->bind_asset(*font,{46});
            if(!bound_font){initializing=false;co_return std::unexpected(bound_font.error());}
        }
        dense_leaves_available=false;
        sky_texture_available=false;
        if constexpr(!VOXEL_BENCH_SCENE&&!VOXEL_BENCH_DISTANCE){
            auto sky=co_await context.assets().load(pxa::AssetKind::texture,"assets/sky-ramp.pxr");
            if(sky)sky_texture_available=bool(created->bind_asset(*sky,{voxel::kSkyTextureSlot}));
            if(render_info.max_textures>voxel::kDenseLeavesSlot){
                auto leaves=co_await context.assets().load(pxa::AssetKind::texture,"assets/leaves-dense.pxr");
                if(leaves)dense_leaves_available=bool(created->bind_asset(*leaves,{voxel::kDenseLeavesSlot}));
            }
        }
        renderer.emplace(std::move(*created));
        projector.emplace(*projection);
        {
            const auto caps = renderer->capabilities();
            constexpr std::uint32_t kPainterNeeds =
                (1u << 1) | (1u << 5) | (1u << 7) | (1u << 8) | (1u << 15);
            char message[128];
            const int written = std::snprintf(
                message, sizeof(message),
                "gfx caps=0x%08x painter_needs=0x%08x missing=0x%08x",
                static_cast<unsigned>(caps),
                static_cast<unsigned>(kPainterNeeds),
                static_cast<unsigned>(kPainterNeeds & ~caps));
            if (written > 0 && written < static_cast<int>(sizeof(message)))
                (void)context.log().write(
                    pxa::LogLevel::info,
                    std::string_view(message,
                                     static_cast<std::size_t>(written)));
        }
        {
            const auto& info = renderer->info();
            char message[128];
            const int written = std::snprintf(
                message, sizeof(message),
                "gfx render=%ux%u scale=%u max_draw=%u tex=%u",
                static_cast<unsigned>(info.render_width),
                static_cast<unsigned>(info.render_height),
                static_cast<unsigned>(info.render_scale),
                static_cast<unsigned>(info.max_draw_bytes),
                static_cast<unsigned>(info.max_textures));
            if (written > 0 && written < static_cast<int>(sizeof(message)))
                (void)context.log().write(
                    pxa::LogLevel::info,
                    std::string_view(message,
                                     static_cast<std::size_t>(written)));
        }

        if(!bootstrapped){
            if constexpr (VOXEL_BENCH_SCENE||VOXEL_BENCH_DISTANCE){world.generate(0x5ae1u);respawn();session_ready=true;}
            else {if(!catalog_ready)(void)co_await read_catalog();auto now=co_await context.clock().now();if(now)rng^=std::uint32_t(*now);}
            if constexpr(VOXEL_BENCH_SCENE||VOXEL_BENCH_DISTANCE){
                constexpr std::uint8_t blocks[]={1,2,3,4,5,6,8,12};
                for(unsigned i=0;i<std::size(blocks);++i)inventory.slots[i]={blocks[i],64};
            }

#if VOXEL_BENCH_SCENE
            camera.x=VOXEL_BENCH_X; camera.y=VOXEL_BENCH_EYE_Y-kEyeHeight;
            camera.z=VOXEL_BENCH_Z; camera.yaw=VOXEL_BENCH_YAW; camera.pitch=VOXEL_BENCH_PITCH;
            budget_max_distance=VOXEL_BENCH_FAR;
#endif
            bootstrapped=true;
        }
        initializing = false;
        ui_dirty = true;
        // A modal grant or Window attachment may replace the system's active
        // window. Apply immersion once the actual game Surface is attached.
        (void)context.window().fullscreen(pxa::WindowBarMode::hidden);
        (void)context.log().write(pxa::LogLevel::info, "Voxel Craft ready");
        co_return pxa::Result<void>{};
    }

    std::uint32_t fps_window_frames = 0, fps_window_us = 0;
    float budget_max_distance = 18.f;
    std::uint32_t host_raster_us = 0;

    void reset_view_budget() noexcept {
        const float starting_distance=window_metrics.pixel_width>=700?16.f:18.f;
        budget_max_distance=settings.auto_distance?std::min(starting_distance,settings.max_distance()):settings.max_distance();
        fps_window_frames=fps_window_us=0;
        last_draw_tick_us=0;
    }

    void update_view_distance(std::uint32_t delta_us, bool exhausted) noexcept {
        fps_window_us+=delta_us;
        ++fps_window_frames;
        if(fps_window_us<1000000u)return;
        const unsigned pace=fps_window_us/fps_window_frames;
        const unsigned target_us=settings.quality==0?30000u:settings.quality==1?38000u:46000u;
        if(exhausted||host_raster_us>target_us||pace>target_us+18000u)
            budget_max_distance=std::max(12.f,budget_max_distance-2.f);
        else if(host_raster_us+7000u<target_us&&pace<target_us)
            budget_max_distance=std::min(settings.max_distance(),budget_max_distance+1.f);
        fps_window_frames=fps_window_us=0;
    }

    struct FrameState {
        voxel::Camera camera;
        unsigned world_revision=0,mining_progress=0;
        unsigned darkness=0,health=0,hunger=0,air=0;
        bool has_hint=false,controller=false,aiming=false,underwater=false,hit_flash=false;
        bool operator==(const FrameState&)const = default;
    } last_state;

    void draw_sky(pxa::game::Frame& frame,int width,int height,
                                 unsigned dark) const noexcept {
        const auto phase=voxel::sky_phase(dark);
        const pxa::game::Color565 horizon{voxel::kFogColors[phase]};
        if(!settings.effects){frame.clear(horizon);return;}
        const auto rect=[&](int x0,int y0,int x1,int y1,std::uint16_t color){
            if(x0>=x1||y0>=y1)return;
            auto q=[](int x){return std::int16_t(x*16);};
            frame.quad({q(x0),q(y0),q(x1),q(y0),q(x1),q(y1),q(x0),q(y1)},{color});
        };
        const float focal=projector->focal_length();
        const int horizon_y=int(height*.5f-std::tan(camera.pitch)*focal);
        const int sky_height=std::clamp(horizon_y,0,height);
        if(sky_texture_available){
            const int length=std::max(1,int(focal*.72f));
            const int start=horizon_y-length;
            const int top=std::clamp(start,0,sky_height);
            // Let the accelerated full-width clear cover the larger solid band.
            // At the zenith this avoids painting the entire surface twice.
            if(top>height-sky_height){
                frame.clear({voxel::kZenithColors[phase]});
                rect(0,sky_height,width,height,horizon.value);
            }else{
                frame.clear(horizon);
                rect(0,0,width,top,voxel::kZenithColors[phase]);
            }
            if(top<sky_height){
                constexpr int uv_height=256*16;
                const auto v=[&](int y){return std::int16_t((y-start)*uv_height/length);};
                const auto light=std::uint8_t(voxel::kSkyPaletteRow+phase);
                const auto right=std::int16_t(width*16);
                const auto y0=std::int16_t(top*16),y1=std::int16_t(sky_height*16);
                const auto v0=v(top),v1=v(sky_height);
                const std::array<pxa::game::Vertex,4> gradient{{
                    {0,y0,0,v0,light,0},{right,y0,right,v0,light,0},
                    {right,y1,right,v1,light,0},{0,y1,0,v1,light,0}}};
                frame.textured_quad({voxel::kSkyTextureSlot},gradient,{.affine_uv=true,.painter=true});
            }
        }else{
            frame.clear(horizon);
            // Sample by elevation above the horizon. Looking up reveals
            // more of the gradient without stretching it over the viewport.
            const int ramp_step=std::max(1,int(float(voxel::kSkyRampSteps*1024)/(focal*.72f)));
            auto sky_color=[&](int y){
                const int level=std::clamp(((horizon_y-y)*ramp_step)>>10,0,int(voxel::kSkyRampSteps));
                return voxel::kSkyRamp[phase][level];
            };
            int top=0;
            auto previous=sky_color(0);
            for(int y=1;y<sky_height;++y){
                const auto next=sky_color(y);
                if(next==previous)continue;
                if(previous!=horizon.value)rect(0,top,width,y,previous);
                top=y;previous=next;
            }
            if(previous!=horizon.value)rect(0,top,width,sky_height,previous);
        }
        // Both bodies follow an arc. CameraBasis already returns screen-down Y.
        const bool moon=survival.night();
        constexpr float half_day=voxel::kDaySeconds*.5f;
        const float progress=(survival.time-(moon?half_day:0.f))/half_day;
        const float bearing=(moon?2.55f:0.f)+(progress-.5f)*2.1f;
        const float elevation=.38f*std::sin(progress*3.14159265f);
        const auto basis=pxa::game3d::CameraBasis::from_pose({},camera.yaw,camera.pitch);
        const auto body=basis.to_view({std::sin(bearing),elevation,std::cos(bearing)});
        if(body.z>.10f){
            const int x=int(width*.5f+body.x/body.z*focal);
            const int radius=std::clamp(int(focal*(moon?.023f:.030f)),4,28);
            const int y=int(height*.5f+body.y/body.z*focal);
            auto disk=[&](int left,int top,int right,int bottom,std::uint16_t color){
                rect(std::clamp(left,0,width),std::clamp(top,0,height),
                     std::clamp(right,0,width),std::clamp(bottom,0,height),color);
            };
            disk(x-radius,y-radius,x+radius,y+radius,moon?0xdebf:0xffd0);
            if(moon){
                disk(x-radius/2,y-radius/2,x,y,0xb55a);
                disk(x+1,y+radius/4,x+radius*3/4,y+radius*3/4,0xc63c);
            }else disk(x-radius/2,y-radius/2,x+radius/2,y+radius/2,0xfffb);
        }
        if(horizon_y>=0)draw_clouds(frame,basis,phase);
    }

    void draw_clouds(pxa::game::Frame& frame,const pxa::game3d::CameraBasis& sky,
                     unsigned phase) const noexcept {
        struct Patch { float x,z,w,d; };
        constexpr Patch patches[]={
            {-15,24,13,3},{-12,27,15,4},{-8,31,7,3},
            {12,17,10,3},{10,20,15,4},{17,24,8,2},
            {-31,0,9,5},{-34,5,13,3},{-25,-5,12,5},
            {23,-28,11,3},{17,-25,14,4},{22,-21,7,3},
            {0,-17,10,3},{3,-14,12,3},{5,-11,5,2}};
        constexpr std::uint16_t colors[]={0xf7ff,0xd61f,0x5b35};
        auto projection=*projector;
        (void)projection.clip_range(.25f,64.f);
        const unsigned stride=settings.quality==0?3:1;
        for(unsigned index=0;index<std::size(patches);index+=stride){
            const auto patch=patches[index];
            const auto drift=[&](float position,int origin,float center){
                if(!world.streaming())return center-(position-32)*.08f;
                const float offset=(float(origin%800)+position-32)*.08f;
                return std::remainder(center-offset,64.f);
            };
            const float x=drift(camera.x,world.origin_x(),patch.x),z=drift(camera.z,world.origin_z(),patch.z);
            const float w=patch.w,d=patch.d,y=5.5f;
            const std::array<pxa::game3d::MeshVertex,4> cloud{{
                {sky.to_view({x,y,z}),0,0,0},{sky.to_view({x+w,y,z}),0,0,0},
                {sky.to_view({x+w,y,z+d}),0,0,0},{sky.to_view({x,y,z+d}),0,0,0}}};
            std::array<pxa::game::Vertex,pxa::game3d::Projector::max_polygon_vertices> vertices;
            auto count=projection.project_polygon(cloud,vertices);
            if(!count||*count<3)continue;
            const auto& a=vertices[0];
            const auto area=[&](const auto& b,const auto& c){
                return (b.x_q4-a.x_q4)*(c.y_q4-a.y_q4)-(b.y_q4-a.y_q4)*(c.x_q4-a.x_q4);
            };
            for(std::size_t i=1;i+1<*count;++i){
                const auto& b=vertices[i];const auto& c=vertices[i+1];
                const int turn=area(b,c);
                if(!turn)continue;
                const auto* d=&c;
                if(i+2<*count){
                    const auto& next=vertices[i+2];
                    const int next_turn=area(c,next);
                    if(next_turn&&(next_turn>0)==(turn>0)){d=&next;++i;}
                }
                frame.quad({a.x_q4,a.y_q4,b.x_q4,b.y_q4,c.x_q4,c.y_q4,d->x_q4,d->y_q4},{colors[phase]});
            }
        }
    }

    void on_foreground(pxa::Context& context) {
        app_context=&context;ui_dirty=true;
        {
            const auto requested = context.window().fullscreen(pxa::WindowBarMode::hidden);
            if (!requested)
                (void)context.log().write(pxa::LogLevel::warning,
                                          "fullscreen request failed");
        }
        request_layout_orientation();
        if(!surface_matches_window()&&!initializing)start_surface(context);
    }

    void start_surface(pxa::Context& context) {
        initializing=true;
        if(auto started=context.tasks().start(initialize(context));!started){
            initializing=false;
            (void)context.log().write(pxa::LogLevel::error,"Voxel surface task failed");
        }
    }

    void on_background(pxa::Context&) {
        stop_cues();
        if(smelt_duration){smelt_duration=0;ui_status="";}
        orientation_requested=false;surface_retry_at=0;
        controller.reset();controller_wait_release=true;
        cancel_controls();ui_dirty=true;
        hud_window_us = fps_frames = fps_window_us = fps_window_frames = 0;
    }

    void on_update(pxa::Context&, std::uint32_t delta_us) {
        // Measurement builds hold the spawn camera and view distance fixed.
        if constexpr (VOXEL_BENCH_DISTANCE > 0 || VOXEL_BENCH_SCENE) {
#if VOXEL_PROFILE
            if (frames >= 120) stage_stats.record(5,0);
#endif
            return;
        }
        if (!renderer||initializing||screen!=voxel::Screen::game||busy) return;
#if VOXEL_PROFILE
        const auto update_start=std::chrono::steady_clock::now();
#endif
        const float dt =
            std::min(static_cast<float>(delta_us) / 1000000.0f, 0.05f);
        action_hint_seconds=std::max(0.f,action_hint_seconds-dt);
        using P=voxel::PadAction;
        auto held=[&](P a){return bool(pad_actions&voxel::action_bit(a));};
        if(place_repeat_seconds>0){
            if(place_pointer<0&&!held(P::place))place_repeat_seconds=0;
            else if((place_repeat_seconds-=dt)<=0){(void)place();place_repeat_seconds+=.18f;}
        }
        const bool fly_up=flying&&held(P::jump),fly_down=fly_up&&held(P::back);
        auto move=(stick_quarantine&1)?voxel::StickVector{}:left_stick;
        auto aim=(stick_quarantine&2)?voxel::StickVector{}:right_stick;
        using S=voxel::StickMode;
        switch(pad_map.sticks){
        case S::dual:break;
        case S::swap:std::swap(move,aim);break;
        case S::move:aim={};break;
        case S::look:aim=move;move={};break;
        case S::off:move=aim={};break;
        }
        const bool swap_digital=!stick_presence&&(pad_map.sticks==S::swap||pad_map.sticks==S::look);
        const int horizontal=int(held(P::right))-int(held(P::left));
        const int vertical=int(held(P::back))-int(held(P::forward));
        const int face_x=int(held(P::look_right))-int(held(P::look_left));
        const int face_y=int(held(P::look_down))-int(held(P::look_up));
        const float forward=move_forward-move.y-(swap_digital?face_y:vertical-int(fly_down));
        const float right=move_right+move.x+(swap_digital?face_x:horizontal);
        constexpr float sensitivities[]={.65f,1.f,1.5f};
        const float gain=sensitivities[settings.sensitivity];
        const int yaw=swap_digital?horizontal:face_x,pitch=swap_digital?vertical:face_y;
        // Equal angular gain on both stick axes preserves the direction of a diagonal.
        const float stick_turn = 2.f * gain * dt;
        const float turn=controller_yaw.step(yaw,dt,2.f*gain)+aim.x*stick_turn;
        const float tilt=controller_pitch.step(pitch,dt,1.4f*gain)+aim.y*stick_turn;
        if(turn||tilt){look(turn,tilt*(settings.invert_y?-1.f:1.f));dirty_save=true;}
        update_stream();
        if(audio&&settings.sound&&!mining&&(aim_audio_wait-=dt)<=0){
            aim_audio_wait=.24f;
            const auto hit=target();
            if(hit.hit)prepare_break(world.at(hit.x,hit.y,hit.z));
        }
        water_tick+=std::min(.15f,float(delta_us)*1.e-6f);
        if(water_tick>=.09f){water_tick-=.09f;if(world.advance_sand())dirty_save=true;world.advance_water();}
        splash_wait=std::max(0.f,splash_wait-dt);
        const float old_x=camera.x,old_y=camera.y,old_z=camera.z;
        const bool swimming=!flying&&water_at(camera.x,camera.y+.45f,camera.z);
        const float speed=flying?kFlySpeed:swimming?kWalkSpeed*.58f:kWalkSpeed*(touch_sprinting?1.3f:1.f);
        const float rx = std::cos(camera.yaw);
        const float rz = -std::sin(camera.yaw);
        // Ground movement follows yaw independently of look pitch. Preserve
        // analog stick magnitude; normalize only an overlong diagonal.
        float wish_x = -rz * forward + rx * right;
        float wish_z = rx * forward + rz * right;
        const float length_squared = wish_x * wish_x + wish_z * wish_z;
        if (length_squared > 1.0f) {
            const float inverse_length = 1.0f / std::sqrt(length_squared);
            wish_x *= inverse_length;
            wish_z *= inverse_length;
        }
        move_axis(0, wish_x * speed * dt);
        move_axis(2, wish_z * speed * dt);
        // Only probe extra collision cells after walking is actually blocked.
        // One-block clearance and current headroom prevent jumps into walls
        // or low ceilings. Flying and airborne movement never auto-jump.
        const bool rise=swim_held||held(P::jump);
        const float dive=std::clamp(forward,0.f,1.f)*std::sin(camera.pitch);
        const bool auto_swim=settings.auto_jump && length_squared>.04f && dive<.32f;
        const float surface=swimming?swim_surface():0.f;
        if(shore_top>=0 && (flying || (!rise&&!auto_swim) || wish_x*shore_dx+wish_z*shore_dz<=.05f))
            shore_top=-1;
        if(!flying && shore_top<0 && ((swimming&&(rise||auto_swim))||(!swimming&&settings.auto_jump&&on_ground)) &&
           length_squared>.04f&&
           std::fabs(camera.x-old_x)+std::fabs(camera.z-old_z)+.0001f<
               (std::fabs(wish_x)+std::fabs(wish_z))*speed*dt){
            const float length=std::sqrt(wish_x*wish_x+wish_z*wish_z);
            const float px=camera.x+wish_x/length*.5f,pz=camera.z+wish_z/length*.5f;
            if(swimming){
                const int bx=int(std::floor(px)),bz=int(std::floor(pz));
                if(surface-camera.y<=kEyeHeight+.18f){
                    for(int bank=int(std::floor(camera.y))+1;bank<=int(std::floor(surface+1.001f));++bank){
                        if(!world.solid(bx,bank-1,bz)||collides(px,bank+.015f,pz)||
                           collides(camera.x,bank+.015f,camera.z))continue;
                        shore_top=bank+.015f;shore_dx=wish_x/length;shore_dz=wish_z/length;
                        break;
                    }
                }
            }else if(collides(px,camera.y,pz)&&!collides(px,camera.y+1.05f,pz)&&
                     !collides(camera.x,camera.y+1.05f,camera.z)){
                velocity_y=kJumpSpeed;on_ground=false;
            }
        }
        for (auto& particle : particles.items()) {
            if (particle.life <= 0.0f) continue;
            particle.life -= dt;
            particle.vy -= 9.0f * dt;
            particle.x += particle.vx * dt;
            particle.y += particle.vy * dt;
            particle.z += particle.vz * dt;
        }
        if (flying) {
            velocity_y = 0.0f;
            const bool rise=up_held||(fly_up&&!fly_down),descend=down_held||fly_down;
            if(rise!=descend)move_axis(1,(rise?1.f:-1.f)*kFlySpeed*dt);
        } else if(shore_top>=0){
            const float before=camera.y;
            move_axis(1,std::min(shore_top-camera.y,5.4f*dt));
            velocity_y=0;on_ground=false;
            if(camera.y>=shore_top-.001f){shore_top=-1;velocity_y=1.2f;}
            else if(camera.y==before)shore_top=-1;
        } else if(swimming){
            const bool head_wet=water_at(camera.x,camera.y+kEyeHeight,camera.z);
            // Forward swimming with auto-jump keeps the eyes just above the
            // waterline. Looking down deliberately still lets the player dive.
            const float float_speed=std::clamp((surface+.20f-camera.y-kEyeHeight)*3.5f,-1.3f,2.9f);
            const float target_speed=rise?3.45f:auto_swim?float_speed:
                (head_wet||dive>.15f)?-.55f-2.6f*dive:-.30f;
            velocity_y=std::clamp(velocity_y,-3.7f,3.7f);
            velocity_y+=(target_speed-velocity_y)*std::min(1.f,dt*7.f);
            move_axis(1,velocity_y*dt);
            on_ground=false;
        } else {
            const bool airborne=!on_ground;
            const float landing_speed=-velocity_y;
            velocity_y -= kGravity * dt;
            if (velocity_y < -30.0f) velocity_y = -30.0f;
            move_axis(1, velocity_y * dt);
            on_ground = collides(camera.x, camera.y - 0.06f, camera.z);
            if(on_ground){
                if(airborne&&landing_speed>4.5f&&(settings.effects||(audio&&settings.sound))){
                    const auto ground=world.at(int(std::floor(camera.x)),int(std::floor(camera.y-.08f)),int(std::floor(camera.z)));
                    if(ground!=voxel::kAir&&ground!=voxel::kWater){
                        emit_chips(camera.x,camera.y+.08f,camera.z,ground,2+settings.quality,.55f,0,1,0);
                        play_cue(voxel::step_cue(ground));
                        step_distance=0;
                    }
                }
                if(landing_speed>12.f)survival.damage(unsigned((landing_speed-10.f)*.55f));
                if(velocity_y<0)velocity_y=0;
            }
        }
        if(!flying&&swimming&&water_known&&!was_in_water&&splash_wait==0){
            splash_wait=.7f;
            play_cue(voxel::Cue::splash);
            emit_chips(camera.x,camera.y+1.05f,camera.z,voxel::kWater,4+2*settings.quality,1.4f,0,1,0,voxel::ParticleKind::drop);
        }
        was_in_water=swimming;water_known=true;
        if(audio&&settings.sound&&!flying&&!swimming&&on_ground){
            const float dx=camera.x-old_x,dz=camera.z-old_z;
            step_distance+=std::sqrt(dx*dx+dz*dz);
            if(step_distance>=1.65f){
                step_distance-=1.65f;
                play_cue(voxel::step_cue(world.at(int(std::floor(camera.x)),int(std::floor(camera.y-.08f)),int(std::floor(camera.z)))));
            }
        }else step_distance=0;
        if(camera.x!=old_x||camera.y!=old_y||camera.z!=old_z)dirty_save=true;
        if(camera.y < -6) {
            if(survival.enabled())survival.health=0;
            else respawn();
        }
        if constexpr(!VOXEL_PLAYTEST_SCENE){
            const auto health=survival.health,hunger=survival.hunger;
            if(survival.enabled()){
                const auto previous=survival.submerged_ms;
                survival.breathe((std::min(delta_us,50000u)+500)/1000,
                                water_at(camera.x,camera.y+kEyeHeight,camera.z));
                if(previous!=survival.submerged_ms)dirty_save=true;
            }
            survival.advance(dt,length_squared>.04f);
            update_creatures(dt);
            if(survival.health!=health||survival.hunger!=hunger)dirty_save=true;
            if(!survival.health){
                survival.health=survival.hunger=voxel::kVitalsMax;
                survival.hurt=2;survival.metabolism=survival.recovery=0;survival.submerged_ms=0;
                respawn();cancel_controls();reset_creatures();
                hint("已重生");
                dirty_save=true;
            }
        }
#if VOXEL_PROFILE
        if (frames >= 120) stage_stats.record(5,static_cast<std::uint32_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now()-update_start).count()));
#endif
    }


    // Contact time uses the input and frame clocks. The physics loop can discard
    // elapsed time under load and can run several steps before a single picture.
    voxel::RayHit sample_mining(std::uint64_t now) noexcept {
        if(!mining||!now)return {};
        if(!mine_down_us)mine_down_us=mine_sample_us=now;
        if(now<=mine_sample_us)return {};
        const auto previous=mine_sample_us;
        mine_sample_us=now;
        if(now-mine_down_us<kHoldUs)return {};
        mine_long_pressed=true;
        const auto ray=action_direction(finger_mining());
        const auto hit=target(ray);
        if(auto* mob=aimed_creature(hit,ray)){
            creature_gesture=true;digging.reset();attack(*mob);return {};
        }
        if(creature_gesture)return {};
        const auto block=hit.hit?world.at(hit.x,hit.y,hit.z):voxel::kAir;
        const auto tool=selected_block();
        if(survival.enabled()&&!voxel::can_harvest(block,tool)){
            digging.reset();
            if(action_hint_seconds<.3f)hint(block==voxel::kIronOre?"需要石镐":"需要镐");
            return {};
        }
        prepare_break(block);
        const auto threshold=mine_down_us+kHoldUs;
        // An interval spent on a previous target cannot finish the next block.
        const bool same_target=hit.hit&&digging.key==voxel::MiningProgress::target_key(hit,block,tool);
        const auto elapsed=previous<=threshold||same_target?now-std::max(previous,threshold):0;
        const bool done=digging.advance(hit,block,float(elapsed)*1.e-6f,tool);
        if(done){
            if(mine(hit))digging.reset();
        }else if(digging.key){
            const auto stage=std::uint8_t(1+digging.elapsed/.25f);
            if(stage!=digging.stage){
                if(first_contact_key!=digging.key || stage!=1)strike_block(block,hit);
                first_contact_key=0;
                digging.stage=stage;
                if(settings.effects)emit_chips(camera.x+ray.x*hit.distance+hit.nx*.025f,
                    camera.y+kEyeHeight+ray.y*hit.distance+hit.ny*.025f,
                    camera.z+ray.z*hit.distance+hit.nz*.025f,block,1+settings.quality,.13f,hit.nx,hit.ny,hit.nz);
            }
        }
        return hit;
    }

    void on_frame(pxa::Context& context, pxa::game::FrameTick tick) {
        if(initializing)return;
        if(!surface_matches_window()){
            if(app_context&&tick.timestamp_us>=surface_retry_at){
                surface_retry_at=tick.timestamp_us+750000;
                start_surface(context);
            }
            return;
        }
        if(!projector)return;
        if(screen!=voxel::Screen::game){
            repeat_menu_direction(tick.timestamp_us);
            if(screen==voxel::Screen::furnace)tick_furnace(tick.timestamp_us);
            if(ui_dirty)draw_menu(*renderer);
            return;
        }
        const auto mining_hit=busy?voxel::RayHit{}:sample_mining(tick.timestamp_us);
        const float far=budget_max_distance;
        const bool underwater=water_at(camera.x,camera.y+kEyeHeight,camera.z);
        const FrameState state{camera,world.revision(),unsigned(100*digging.progress()),
            settings.effects?survival.darkness():0,survival.health,survival.hunger,
            survival.submerged_ms?survival.air_segments():11u,
            action_hint_seconds>0,controller.connected(),
            chord_suppressed!=0,underwater,std::any_of(creatures.begin(),creatures.end(),[](const auto& m){return m.flash>0;})};
        const auto since=tick.timestamp_us>=last_draw_tick_us?tick.timestamp_us-last_draw_tick_us:0;
        const bool camera_changed=camera!=last_state.camera;
        const bool active=std::any_of(particles.items().begin(),particles.items().end(),
                                     [](const auto& p){return p.life>0;});
        const bool creatures_near=std::any_of(creatures.begin(),creatures.end(),[&](const auto& m){
            return m.active()&&std::fabs(m.x-camera.x)<far&&std::fabs(m.z-camera.z)<far;
        });
        if constexpr(!VOXEL_BENCH_SCENE&&!VOXEL_BENCH_DISTANCE){
            // The last surface remains visible. Sleeping on an unchanged
            // camera avoids repeating a full native-resolution raster pass.
            if(last_draw_tick_us&&tick.timestamp_us&&state==last_state&&!ui_dirty&&!active&&
               since<(creatures_near?100000u:500000u))return;
        }
        const auto pipeline=renderer->telemetry();
        if(pipeline&&!pxa::game::can_build_frame(*pipeline,1))return;
        if(pipeline)host_raster_us=pipeline->last_host_raster_us;
        if(last_draw_tick_us&&since)tick.frame_delta_us=std::uint32_t(std::min(since,std::uint64_t(UINT32_MAX)));
        const auto width = renderer->info().render_width;
        const auto height = renderer->info().render_height;
        if (width < 32 || height < 32) return;
        voxel::DrawBudget budget;
        budget.max_distance = VOXEL_BENCH_DISTANCE > 0
                                  ? VOXEL_BENCH_DISTANCE : budget_max_distance;
        budget.underwater=underwater;
        if(underwater)budget.max_distance=std::min(budget.max_distance,settings.effects?16.f:20.f);
        budget.lit_palette=true;
        budget.dense_leaves=settings.quality==0&&dense_leaves_available;
        budget.fog=settings.effects&&!VOXEL_BENCH_SCENE&&!VOXEL_BENCH_DISTANCE;
        budget.precise_depth=!VOXEL_BENCH_SCENE&&!VOXEL_BENCH_DISTANCE;
        budget.ambient_darkness=std::uint8_t(underwater&&settings.effects?
            std::max(3u,state.darkness):state.darkness);
        budget.max_faces = 1600;
        budget.max_bytes = VOXEL_DRAW_BUDGET; /* leave room for the HUD in the list */
        budget.width = static_cast<std::int32_t>(width);
        budget.height = static_cast<std::int32_t>(height);
        budget.focal = projector->focal_length();
        (void)projector->clip_range(0.25f, budget.max_distance);
        if constexpr(VOXEL_BENCH_SCENE||VOXEL_BENCH_DISTANCE)
            budget.cheap_paths=VOXEL_CHEAP_PATHS&&(!VOXEL_BENCH_SCENE||VOXEL_BENCH_CHEAP);
        else{
            budget.cheap_paths=settings.quality<2;
            budget.solid_extent_q4=settings.quality==0?96:32;
        }
#if VOXEL_PROFILE
        const auto build_start = std::chrono::steady_clock::now();
#endif
        auto eye_camera = camera;
        eye_camera.y += kEyeHeight;
        auto frame = renderer->frame(commands);
        if constexpr(VOXEL_BENCH_SCENE||VOXEL_BENCH_DISTANCE)frame.clear({0x867d});
        else if(underwater)frame.clear({voxel::kFogColors[3]});
        else draw_sky(frame,width,height,state.darkness);
#if VOXEL_PROFILE
        budget.staging=commands.bytes().subspan(frame.bytes_used());
#endif
        const auto stats = voxel::draw_world(frame, *projector, world, eye_camera, budget);
#if VOXEL_PROFILE
        const auto geometry_end=std::chrono::steady_clock::now();
#endif
        if constexpr(!VOXEL_BENCH_SCENE&&!VOXEL_BENCH_DISTANCE){
            const auto after_effects=commands.capacity()-4500u; // Reserve HUD and text records.
            voxel::draw_creatures(frame,*projector,eye_camera,creatures,budget,
                after_effects-1500u);
            draw_mining_cracks(frame,eye_camera,mining_hit,budget.precise_depth);
            voxel::draw_particles(frame,*projector,eye_camera,particles.items(),budget.precise_depth,after_effects);
        }
        if constexpr (!VOXEL_BENCH_SCENE || VOXEL_BENCH_HUD) draw_hud(frame, width, height);
        const auto used = frame.bytes_used();
#if VOXEL_PROFILE
        const auto build_us = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - build_start).count();
#endif
#if VOXEL_PROFILE
        const auto submit_start=std::chrono::steady_clock::now();
#endif
        const auto submitted = frame.submit();
#if VOXEL_PROFILE
        const auto submit_end=std::chrono::steady_clock::now();
        auto micros=[](auto duration) { return static_cast<std::uint32_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(duration).count()); };
        // Initial mesh building belongs to launch measurements. Steady phase
        // statistics start after 120 completed frames, as the device capture.
        if (frames >= 120) {
            stage_stats.record(0,micros(submit_end-build_start));
            stage_stats.record(3,micros(submit_start-geometry_end));
            stage_stats.record(4,micros(submit_end-submit_start));
            stage_stats.record(1,stats.geometry_us);
            stage_stats.record(2,stats.encode_us);
        }
#endif
        if (!submitted) {
            if (!submit_error_logged) {
                submit_error_logged = true;
                char message[96];
                const int written = std::snprintf(
                    message, sizeof(message), "submit failed err=%d bytes=%u",
                    static_cast<int>(submitted.error()),
                    static_cast<unsigned>(used));
                if (written > 0 && written < static_cast<int>(sizeof(message)))
                    (void)context.log().write(
                        pxa::LogLevel::error,
                        std::string_view(message,
                                         static_cast<std::size_t>(written)));
            }
            return;
        }
        ++frames;
        last_draw_tick_us=tick.timestamp_us;
        last_state=state;
        ui_dirty=false;
        if constexpr(!VOXEL_BENCH_DISTANCE&&!VOXEL_BENCH_SCENE)
            if(settings.auto_distance&&(camera_changed||stats.exhausted))
                update_view_distance(std::min(tick.frame_delta_us,100000u),stats.exhausted);
        last_faces = stats.faces_drawn;
        last_batches = stats.batches;
        last_exhausted = stats.exhausted;
        hud_window_us += tick.frame_delta_us;
        ++fps_frames;
        if (hud_window_us >= 1000000u) {
            char message[160];
            const int written = std::snprintf(
                message, sizeof(message), "VOXEL-CPP fps10=%u faces=%u batches=%u view=%u q=%u raster_us=%u affine=%u solid=%u"
#if VOXEL_PROFILE
                " guest_us=%u"
#endif
                ,
                static_cast<unsigned>(std::uint64_t(fps_frames) * 10000000u / hud_window_us),
                static_cast<unsigned>(last_faces),
                static_cast<unsigned>(last_batches),
                static_cast<unsigned>(budget.max_distance),
                static_cast<unsigned>(settings.quality),
                static_cast<unsigned>(host_raster_us),
                static_cast<unsigned>(stats.affine_faces),
                static_cast<unsigned>(stats.solid_faces)
#if VOXEL_PROFILE
                ,static_cast<unsigned>(build_us)
#endif
                );
            if (written > 0 && written < static_cast<int>(sizeof(message)))
                (void)context.log().write(
                    pxa::LogLevel::info,
                    std::string_view(message,
                                     static_cast<std::size_t>(written)));
#if VOXEL_VALIDATE
            const auto hit = target();
            const int state_written = std::snprintf(message, sizeof(message),
                "VOXEL-STATE xq8=%d yq8=%d zq8=%d yawq10=%d pitchq10=%d fly=%u ground=%u hit=%u bx=%d by=%d bz=%d block=%u",
                int(camera.x * 256), int(camera.y * 256), int(camera.z * 256),
                int(camera.yaw * 1024), int(camera.pitch * 1024),
                unsigned(flying), unsigned(on_ground), unsigned(hit.hit),
                hit.x, hit.y, hit.z, unsigned(hit.hit ? world.at(hit.x, hit.y, hit.z) : 0));
            if (state_written > 0 && state_written < static_cast<int>(sizeof(message)))
                (void)context.log().write(pxa::LogLevel::info,
                    std::string_view(message, static_cast<std::size_t>(state_written)));
            const int edit_written = std::snprintf(message, sizeof(message),
                "VOXEL-EDIT count=%u packed=%u budget=%u exhausted=%u bytes=%u",
                unsigned(edit_count), unsigned(last_edit), unsigned(budget.max_bytes),
                unsigned(stats.exhausted), unsigned(frame.bytes_used()));
            if (edit_written > 0 && edit_written < static_cast<int>(sizeof(message)))
                (void)context.log().write(pxa::LogLevel::info,
                    std::string_view(message, static_cast<std::size_t>(edit_written)));
            const int inventory_written=std::snprintf(message,sizeof(message),
                "VOXEL-BAG bush=%u leaves=%u dirt=%u wood=%u plank=%u stone=%u table=%u selected=%u count=%u progress=%u hash=%u",
                inventory.count(voxel::kBush),inventory.count(voxel::kLeaves),inventory.count(voxel::kDirt),inventory.count(voxel::kWood),inventory.count(voxel::kPlank),inventory.count(voxel::kStone),inventory.count(voxel::kTable),unsigned(hotbar),unsigned(inventory.slots[hotbar].count),unsigned(digging.progress()*1000),unsigned(voxel::checksum(std::as_bytes(std::span{inventory.slots}))));
            if(inventory_written>0&&inventory_written<int(sizeof(message)))(void)context.log().write(pxa::LogLevel::info,std::string_view(message,inventory_written));
            const int tools_written=std::snprintf(message,sizeof(message),"VOXEL-TOOLS stick=%u wpick=%u waxe=%u wshovel=%u spick=%u saxe=%u sshovel=%u item=%u wear=%u",inventory.count(voxel::kStick),inventory.count(voxel::kWoodPickaxe),inventory.count(voxel::kWoodAxe),inventory.count(voxel::kWoodShovel),inventory.count(voxel::kStonePickaxe),inventory.count(voxel::kStoneAxe),inventory.count(voxel::kStoneShovel),unsigned(selected_block()),unsigned(inventory.slots[hotbar].wear));
            if(tools_written>0&&tools_written<int(sizeof(message)))(void)context.log().write(pxa::LogLevel::info,std::string_view(message,tools_written));
#endif
#if VOXEL_PROFILE
            if (auto pipeline=renderer->telemetry()) {
                const int pipeline_written=std::snprintf(message,sizeof(message),
                    "VOXEL-PIPE sub=%llu render=%llu visible=%llu drop=%llu queue_us=%llu present_us=%llu host_us=%u",
                    static_cast<unsigned long long>(pipeline->submitted_frames),
                    static_cast<unsigned long long>(pipeline->rendered_frames),
                    static_cast<unsigned long long>(pipeline->visible_frames),
                    static_cast<unsigned long long>(pipeline->dropped_frames),
                    static_cast<unsigned long long>(pipeline->queue_wait_us),
                    static_cast<unsigned long long>(pipeline->present_us),pipeline->last_host_raster_us);
                if (pipeline_written>0 && pipeline_written<int(sizeof(message)))
                    (void)context.log().write(pxa::LogLevel::info,
                        std::string_view(message,static_cast<std::size_t>(pipeline_written)));
            }
            const int stage_written=std::snprintf(message,sizeof(message),
                "VOXEL-STAGES total_us=%u geometry_us=%u encode_us=%u hud_us=%u submit_us=%u update_us=%u samples=%u",
                stage_stats.stages[0].mean_us(),stage_stats.stages[1].mean_us(),
                stage_stats.stages[2].mean_us(),stage_stats.stages[3].mean_us(),
                stage_stats.stages[4].mean_us(),stage_stats.stages[5].mean_us(),stage_stats.stages[1].samples);
            if (stage_written>0 && stage_written<int(sizeof(message)))
                (void)context.log().write(pxa::LogLevel::info,
                    std::string_view(message,static_cast<std::size_t>(stage_written)));
#endif
            fps_frames = 0;
            hud_window_us = 0;
        }
    }
};

}  // namespace

PXA_GAME(VoxelCraft)
