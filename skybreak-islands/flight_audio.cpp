#include "flight_audio.hpp"
#include <pxa/app.hpp>

namespace sky {
namespace {

struct Cue {
    const char* path;
    const char* log;
    unsigned track;
    int gain;
    float interval;
};

constexpr Cue cues[]{
    {"assets/audio/cannon.s16","Flight cue: cannon",0,-10,.115f},
    {"assets/audio/missile.s16","Flight cue: missile",1,-7,.20f},
    {"assets/audio/hit.s16","Flight cue: hit",2,-11,.13f},
    {"assets/audio/explosion.s16","Flight cue: explosion",3,-7,.25f},
    {"assets/audio/eject.s16","Flight cue: eject",4,-8,.18f},
    {"assets/audio/chute.s16","Flight cue: chute",4,-10,.18f},
    {"assets/audio/boost.s16","Flight cue: boost",5,-13,.30f},
    {"assets/audio/splash.s16","Flight cue: splash",2,-14,.15f},
    {"assets/audio/land.s16","Flight cue: land",2,-15,.15f},
};

constexpr const char* music_files[]{"assets/audio/hangar.ogg","assets/audio/sortie.ogg"};

} // namespace

void FlightAudio::log(std::string_view message) const {
    if (context) (void)context->log().write(pxa::LogLevel::info,message);
}

pxa::Task<void> FlightAudio::open(pxa::Context& ctx) {
    context=&ctx;
    auto grant=co_await ctx.permissions().acquire("audio.playback","media");
    if (grant) {
        auto opened=co_await ctx.audio().open(*grant);
        if (opened) {
            const auto graph=co_await opened->graph(0);
            if (graph) {
                permission.emplace(std::move(*grant));
                session.emplace(std::move(*opened));
                static_assert(std::size(cues)==unsigned(Clip::count));
                unsigned missing=0;
                for (unsigned i=0;i<clips.size();++i) {
                    auto clip=co_await ctx.assets().load(pxa::AssetKind::audio,cues[i].path);
                    if (clip) clips[i].emplace(std::move(*clip));
                    else ++missing;
                }
                log(missing ? "Flight audio ready with missing cues" : "Flight audio ready");
                co_return pxa::Result<void>{};
            }
        }
    }
    failed=true;
    log("Flight audio unavailable");
    co_return pxa::Result<void>{};
}

void FlightAudio::play(Clip clip,int quieter) {
    const auto index=unsigned(clip);
    const auto& cue=cues[index];
    if (!session || !clips[index] || paused || selection==AudioMode::mute ||
        clock<next_effect[cue.track]) return;
    if (session->sound_track(*clips[index],pxa::SoundTrack(cue.track),false,(cue.gain-quieter)*256)) {
        next_effect[cue.track]=clock+cue.interval;
        if (!(reported&(1u<<index))) {
            reported|=1u<<index;
            log(cue.log);
        }
    }
}

void FlightAudio::stop_effects() {
    if (session) for (unsigned i=0;i<next_effect.size();++i)
        (void)session->control_sound(pxa::SoundTrack(i),pxa::MusicAction::stop);
}

void FlightAudio::suspend() {
    if (!paused) stop_effects();
    paused=true;
    if (session && music_instance && !music_paused &&
        session->control_music(pxa::MusicAction::pause)) music_paused=true;
}

void FlightAudio::toggle() {
    selection=AudioMode((unsigned(selection)+1)%3);
    if (selection==AudioMode::mute) stop_effects();
    if (selection!=AudioMode::all) update_music(false,paused);
    log(selection==AudioMode::all ? "Flight audio: music and effects" :
        selection==AudioMode::effects ? "Flight audio: effects only" : "Flight audio: muted");
}

bool FlightAudio::event(const pxa::Event& event) {
    if (!session) return false;
    const auto result=pxa::decode_playback(event);
    if (!result || result->session!=session->handle()) return false;
    if (result->instance!=music_instance) return true;
    if (result->state==pxa::PlaybackState::ready) {
        log(music_track==0 ? "Flight music ready: hangar" : "Flight music ready: sortie");
    } else {
        music_instance=0;
        music_paused=false;
        if (result->state==pxa::PlaybackState::error) {
            music_retry=clock+3.f;
            log("Flight music decode failed");
        }
    }
    return true;
}

void FlightAudio::update_music(bool flying,bool pause) {
    if (!session) return;
    if (selection!=AudioMode::all) {
        if (music_instance && session->control_music(pxa::MusicAction::stop)) {
            music_instance=0;
            music_paused=false;
        }
        return;
    }
    if (pause) {
        if (music_instance && !music_paused && session->control_music(pxa::MusicAction::pause))
            music_paused=true;
        return;
    }
    const int wanted=flying ? 1 : 0;
    if (music_instance && wanted==music_track) {
        if (music_paused && session->control_music(pxa::MusicAction::resume)) music_paused=false;
        return;
    }
    if (clock<music_retry) return;
    auto playing=session->music(music_files[wanted],true,(flying ? -11 : -9)*256);
    if (playing) {
        music_instance=*playing;
        music_track=wanted;
        music_paused=false;
    } else music_retry=clock+1.f;
}

void FlightAudio::effects(const Game& game) {
    if (game.elapsed<last_elapsed || game.effect_serial<last_effect) last_effect=0;
    const unsigned count=std::min<unsigned>(game.effect_serial-last_effect,game.effects.size());
    const auto size=game.effects.size();
    for (unsigned i=0;i<count;++i) {
        const auto& effect=game.effects[(game.effect_next+size-count+i)%size];
        const auto distance=norm2(effect.pos-game.player.pos);
        switch (effect.kind) {
        case EffectKind::muzzle:
            if (distance<230.f*230.f) play(Clip::cannon,distance>45.f*45.f ? 8 : 0);
            break;
        case EffectKind::hit:
            if (distance<560.f*560.f) play(Clip::hit,distance>125.f*125.f ? 7 : 0);
            break;
        case EffectKind::explosion:
            if (distance<950.f*950.f) play(Clip::explosion,distance>280.f*280.f ? 7 : 0);
            break;
        case EffectKind::water_hit:
            if (distance<380.f*380.f) play(Clip::splash,distance>190.f*190.f ? 6 : 0);
            break;
        case EffectKind::land_hit:
            if (distance<380.f*380.f) play(Clip::land,distance>190.f*190.f ? 6 : 0);
            break;
        case EffectKind::ejection: play(Clip::eject); break;
        default: break;
        }
    }
    if (game.phase==Phase::parachute && phase!=game.phase) play(Clip::chute);
    if (game.phase!=Phase::flight) return;
    if (phase==Phase::flight && game.rockets<missiles) play(Clip::missile);
    if (game.exhaust_heat>.22f && !boost) play(Clip::boost);
    if (game.sortie!=Sortie::duel) return;
    const auto& other=game.enemies[0].craft;
    const auto rival_distance=norm2(other.pos-game.player.pos);
    if (phase==Phase::flight && game.duel.opponent_missiles<rival_missiles && rival_distance<490.f*490.f)
        play(Clip::missile,8);
    // Duel snapshots carry authoritative tracers. A tracer passing the muzzle
    // range triggers the same bounded cannon track without a second wire event.
    for (const auto& shot:game.shots) {
        if (shot.life<=0 || shot.missile) continue;
        if (shot.hostile && rival_distance>230.f*230.f) continue;
        const auto source=shot.hostile ? other.pos : game.player.pos;
        if (norm2(shot.pos-source)<66.f*66.f) play(Clip::cannon,shot.hostile ? 8 : 0);
    }
}

void FlightAudio::tick(const Game& game,bool pause,float dt) {
    clock+=dt;
    if (pause && !paused) stop_effects();
    paused=pause;
    update_music(game.phase!=Phase::title,pause);
    if (session && !paused && selection!=AudioMode::mute) effects(game);
    phase=game.phase;
    boost=game.exhaust_heat>.22f;
    missiles=game.rockets;
    rival_missiles=game.duel.opponent_missiles;
    last_effect=game.effect_serial;
    last_elapsed=game.elapsed;
}

} // namespace sky
