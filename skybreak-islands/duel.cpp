#include "duel.hpp"

namespace sky {
namespace {

constexpr Vec arena{2048,0,2420};

Input steer_inside(Input input,const Craft& craft) {
    Vec from_center=craft.pos-arena;
    from_center.y=0;
    if (norm2(from_center)<1120.f*1120.f) return input;
    const float inward=std::atan2(-from_center.x,-from_center.z);
    const float error=std::remainder(inward-craft.yaw,2*pi);
    input.roll=false;
    input.turn=std::clamp(error*1.65f,-1.f,1.f);
    return input;
}

Craft interpolate(Craft craft,const Craft& to,float weight) {
    craft.pos+=(to.pos-craft.pos)*weight;
    craft.yaw+=std::remainder(to.yaw-craft.yaw,2*pi)*weight;
    craft.pitch=std::remainder(craft.pitch+std::remainder(to.pitch-craft.pitch,2*pi)*weight,2*pi);
    craft.bank+=std::remainder(to.bank-craft.bank,2*pi)*weight;
    craft.type=to.type;
    craft.damage=to.damage;
    craft.loop=to.loop;
    craft.aileron=to.aileron;
    craft.elevator=to.elevator;
    craft.rudder=to.rudder;
    return craft;
}

} // namespace

void DuelMatch::start(Airframe first,Airframe second,std::uint8_t missile) {
    elapsed=0;
    result=0;
    used_missile={missile,0};
    used_loop={};
    spawn_count={};
    fighters[0].player.type=first;
    fighters[1].player.type=second;
    for (unsigned i=0;i<fighters.size();++i) {
        fighters[i].reset(Phase::flight,Sortie::duel);
        spawn(i,true);
    }
}

void DuelMatch::spawn(unsigned index,bool first) {
    auto& g=fighters[index];
    const auto type=g.player.type;
    const float side=index==0 ? -1.f : 1.f;
    const float lateral=first ? 0.f : side*((spawn_count[index]&1) ? 82.f : -82.f);
    const Vec origin=arena+Vec{lateral,179.f+(first ? 0.f : 26.f),312.f*side};
    const Vec aim=first ? arena+Vec{0,179.f,0} : fighters[1-index].player.pos;
    const auto d=aim-origin;
    g.player={origin,std::atan2(d.x,d.z),0,0,0,type};
    g.hull=duel_health;
    g.rockets=2;
    g.speed=airframe(type).flight.cruise;
    g.energy=1;
    g.flight_path=g.yaw_rate=g.roll_rate=g.pitch_rate=g.side_slip=0;
    g.loop_remaining=g.loop_radius=0;
    g.shot_delay=g.missile_delay=0;
    g.invulnerable=first ? .30f : 1.35f;
    g.shots={};
    g.exhaust_heat=0;
    respawn[index]=0;
    ++spawn_count[index];
}

void DuelMatch::knock_out(unsigned index) {
    fighters[index].hull=0;
    fighters[index].player.loop=Loop::none;
    fighters[1-index].score=std::min(duel_goal,fighters[1-index].score+1);
    respawn[index]=1.40f;
}

void DuelMatch::step(const DuelControls& local,const DuelControls& remote,float dt) {
    if (result || local.paused || remote.paused || local.waiting || remote.waiting) return;
    elapsed+=dt;
    const DuelControls inputs[]{local,remote};
    for (unsigned i=0;i<fighters.size();++i) {
        auto& g=fighters[i];
        if (!g.hull) {
            used_missile[i]=inputs[i].missile;
            used_loop[i]=inputs[i].loop;
            respawn[i]-=dt;
            if (respawn[i]<=0) spawn(i,false);
            continue;
        }
        g.elapsed=elapsed;
        g.invulnerable-=dt;
        g.shot_delay-=dt;
        g.missile_delay-=dt;
        const auto flight=steer_inside(inputs[i].flight,g.player);
        g.boosted=flight.boost && g.energy>.03f;
        g.energy=saturate(g.energy+dt*(g.boosted ? -.33f : .21f));
        g.exhaust_heat=saturate(g.exhaust_heat+dt*(g.boosted ? 5.f : -1.85f));
        if (used_loop[i]!=inputs[i].loop) {
            used_loop[i]=inputs[i].loop;
            g.begin_loop(used_loop[i]&1u ? Loop::down : Loop::up);
        }
        g.fly(flight,airframe(g.player.type).flight,dt);
        if (g.player.pos.y<=g.world.ground(g.player.pos)+4.f) knock_out(i);
    }

    for (unsigned i=0;i<fighters.size();++i) {
        auto& g=fighters[i];
        const auto& other=fighters[1-i];
        g.enemies[0]={other.player,int(other.hull)};
        if (g.hull && inputs[i].flight.fire) g.shoot();
        if (used_missile[i]!=inputs[i].missile) {
            used_missile[i]=inputs[i].missile;
            if (g.hull) g.launch_missile();
        }
    }

    for (unsigned i=0;i<fighters.size();++i) {
        auto& g=fighters[i];
        auto& other=fighters[1-i];
        for (auto& shot:g.shots) {
            if (shot.life<=0) continue;
            shot.life-=dt;
            if (shot.missile && shot.target==0 && other.hull) {
                const Vec heading=unit(other.player.pos-shot.pos)*328.f;
                shot.velocity=unit(shot.velocity+(heading-shot.velocity)*(dt*7.f))*328.f;
            }
            shot.previous=shot.pos;
            shot.pos+=shot.velocity*dt;
            if (shot.pos.y<=g.world.ground(shot.pos)) { shot.life=0; continue; }
            if (!other.hull) continue;
            const Vec delta=shot.pos-shot.previous;
            const float t=saturate(dot(other.player.pos-shot.previous,delta)/std::max(1.f,norm2(delta)));
            const Vec impact=shot.previous+delta*t;
            const float radius=shot.missile ? 15.f : 9.f;
            if (norm2(impact-other.player.pos)>radius*radius) continue;
            shot.life=0;
            if (other.invulnerable>0) continue;
            const unsigned damage=shot.missile ? 2 : 1;
            other.invulnerable=.22f;
            if (other.hull<=damage) knock_out(1-i);
            else {
                other.hull-=damage;
                const auto front=attitude(other.player.yaw,other.player.pitch).front;
                other.mark_damage(other.player,impact,front*other.speed,other.hull==1);
            }
        }
    }
    const unsigned first=fighters[0].score,second=fighters[1].score;
    if (first>=duel_goal || second>=duel_goal || elapsed>=duel_seconds)
        result=first==second ? 3 : first>second ? 1 : 2;
}

DuelState DuelMatch::snapshot() const {
    DuelState state;
    state.result=result;
    state.seconds=unsigned(std::max(0.f,std::ceil(float(duel_seconds)-elapsed)));
    for (unsigned i=0;i<fighters.size();++i) {
        const auto& g=fighters[i];
        state.planes[i]={g.player,g.speed,g.energy,g.exhaust_heat,g.flight_path,std::uint8_t(g.hull),
                         std::uint8_t(g.rockets),std::uint8_t(g.score),spawn_count[i]};
        for (const auto& shot:g.shots) {
            if (shot.life<=0 || state.tracer_count==state.tracers.size()) continue;
            state.tracers[state.tracer_count++]={shot.pos,shot.velocity,i!=0,shot.missile};
        }
    }
    return state;
}

void show_duel(Game& g,const DuelState& state,unsigned local,float dt,bool snap) {
    const auto& own=state.planes[local];
    const auto& rival=state.planes[1-local];
    auto& target=g.enemies[0];
    const unsigned old_hull=g.hull;
    const int rival_hull=target.health;
    const Vec old_position=g.player.pos;
    const Vec old_rival=target.craft.pos;
    const float weight=saturate(dt*18.f);
    g.player=snap || own.spawn!=g.duel.local_spawn ? own.craft : interpolate(g.player,own.craft,weight);
    target.craft=snap || rival.spawn!=g.duel.opponent_spawn ? rival.craft : interpolate(target.craft,rival.craft,weight);
    g.speed=own.speed;
    g.energy=own.energy;
    g.exhaust_heat=own.heat;
    g.flight_path=own.flight_path;
    g.hull=own.hull;
    g.rockets=own.missiles;
    g.score=own.score;
    target.health=rival.hull;
    g.duel={rival.score,rival.hull,state.seconds,
            state.result==3 ? 3u : !state.result ? 0u : state.result==local+1 ? 1u : 2u,
            state.waiting,state.paused,own.spawn,rival.spawn,rival.missiles};

    for (auto& fx:g.effects) if (fx.age<fx.duration) fx.age+=dt;
    g.elapsed+=dt;
    g.damage_feedback=std::max(0.f,g.damage_feedback-dt);
    g.hit_feedback=std::max(0.f,g.hit_feedback-dt);
    if (!snap && own.hull<old_hull) {
        g.damage_feedback=.34f;
        g.emit(own.hull ? EffectKind::hit : EffectKind::explosion,old_position,own.hull ? .28f : 1.3f);
    }
    if (!snap && rival.hull<rival_hull) {
        g.hit_feedback=rival.hull ? .20f : .47f;
        g.emit(rival.hull ? EffectKind::hit : EffectKind::explosion,old_rival,rival.hull ? .28f : 1.3f);
    }
    for (unsigned i=0;i<g.shots.size();++i) {
        if (i>=state.tracer_count) { g.shots[i].life=0; continue; }
        const auto& bullet=state.tracers[i];
        g.shots[i]={bullet.pos,bullet.pos,bullet.velocity,.1f,unsigned(bullet.owner)!=local,bullet.missile};
    }
}

} // namespace sky
