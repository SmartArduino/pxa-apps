// Blocking is shared by the renderer and simulation. A manual skip samples
// the same exit marks as the last frame of an uninterrupted take.
namespace blocking {
constexpr float pi = detail::pi;
struct Point { float x,y,z; };
#include "blocking.inc"
using Take = Blocking<Point>;
} // namespace blocking

inline void World::dispatchCoach() {
    if (coachIndex(depot()) != -2)
        return;
    // If the first bus is out on a job or wrecked, dispatch a relief bus.
    // Never move the current car or erase a wreck in the player's sight.
    for (int i = fleetCount-1; i>=2; --i) {
        if (occupied[i] || traffic[i].wreck || traffic[i].fire || at(traffic[i].pos, 36))
            continue;
        for (float z : {18.7f,24.2f,13.4f}) {
            Vec p{23.4f,z};
            bool free = detail::distanceSq(p,car.pos)>21;
            for (auto &other : traffic)
                free &= detail::distanceSq(p,other.pos)>21;
            if (!free)
                continue;
            traffic[i] = {p,0,0};
            fleet[i] = CarType::Shuttle;
            trafficImpact[i] = {};
            return;
        }
    }
}
inline void World::leaveScene(shift::Night shot) {
    using namespace shift;
    shot.picking = false;
    shot.line = shot.beat().last;
    shot.time = shot.duration();
    blocking::Take take(*this,shot);
    const auto old = shot.node;
    if (old == Stretcher)
        stretcherTime = 0;
    if (old == Shift || old == Last) {
        int id=coachIndex(true);
        if (id >= 0) {
            std::swap(car,traffic[id]);
            std::swap(model,fleet[id]);
            std::swap(carImpact,trafficImpact[id]);
        }
        if (id != -2) {
            if (id >= 0 || !driving) lamps = Lamps::Auto;
            driving=true;
            player=car;
            speed=frontSteer=0;
            for (auto &wheel: wheelRoll)
                wheel=car.gait;
        }
    }
    // The street can retain several people across consecutive reverse shots.
    // A person with another line at this same location stays for that take.
    blocking::Take next(*this);
    if (!story.showing) {
        lastScene=old;
        thought=5.4f;
    }
    if (shot.underway() || old==Launch || old==Upper || old==Light || old==Cabin ||
        old==Knock || old==Lamp || old==Follow || old==Match || old==Key)
        return;
    for (bool second : {false,true}) {
        Role role = second ? take.right : take.left;
        Actor a = take.actor(second);
        if (old==Twin && take.cutaway) {
            // The final reverse angle looks at the duplicate bus, not the actors.
            shot.line=q01_07;
            a=blocking::Take(*this, shot).actor(second);
            shot.line=q01_08;
        }
        if (role==rYuan) {
            if (!driving && samePlace(a.pos,3.25f) && footFree(a.pos)) {
                player=a;
                player.stride=0;
            }
            continue;
        }
        if (old==WalkKin && role==rKin && story.node==Escort) {
            follower=a;
            continue;
        }
        if ((story.showing && (role==next.left || role==next.right)) ||
            (old==Order && !second) || (old==Soup && !second) || !detail::terrainFree(a.pos,.15f))
            continue;
        Extra *slot = nullptr;
        for (auto &e : castAway) {
            if (e.active && e.role==role) { slot=&e; break; }
            if (!slot || (slot->active && (!e.active || e.age>slot->age))) slot=&e;
        }
        if (!slot)
            continue;
        // A separate short leg around the front of the minibus avoids its
        // swept door. Indoors the path runs along the clear serving aisle.
        Vec dest=take.local(second ? 5.9f : -5.9f,-.88f).pos, via=dest;
        if (old==Shift || old==Last) {
            via={25.28f,21.57f};
            dest={19.42f,21.0f};
        } else if (old==Fare || old==Horn) {
            float side=old==Fare ? -1.f : 1.f;
            auto p=take.cabinPoint(side*2.89f,0,-3.72f);
            via={p.x,p.z};
            dest={-58.3f,27.8f};
        } else if (detail::shopAt(a.pos)==0) {
            via={-25.11f,15.01f};
            dest=role==rTong ? Vec{-27.51f,18.54f} : Vec{-22.f,14.31f};
            if(role==rTong) via={-27.51f,16.27f};
            else via={-24.13f,14.29f};
        } else if (old==Twin || old==Umbrella) {
            via={-21.42f,14.28f};
            dest={-25.94f,14.28f};
        } else if (shot.beat().set==Deck) {
            via={18.1f,102.5f};
            dest={7.4f,102.5f};
        } else if (shot.beat().set==Quay) {
            via={second ? -13.22f : -18.54f, a.pos.z-1.57f};
            dest={via.x,41.84f};
        } else if (old==Escort) {
            dest=via={-41.04f,27.f};
        } else if (old==Roof) {
            dest=via={-36.4f,46.42f};
        } else if (shot.beat().set==Office) {
            dest=via={second ? 14.64f : 7.45f,-36.96f};
        }
        *slot={a,via,dest,role,old,0,true,false};
    }
}
inline int World::nearbyExtra() const {
    if (driving || bike.riding || move!=Move::Walk || talk!=Conversation::None || story.showing)
        return -1;
    int found=-1;
    float best=1.68f*1.68f;
    for (int i=0;i<int(std::size(castAway));++i) {
        const auto &e=castAway[i];
        if (!e.active)
            continue;
        float d=detail::distanceSq(player.pos,e.actor.pos);
        if (d<best && samePlace(e.actor.pos,1.68f)) { best=d; found=i; }
    }
    return found;
}
inline void World::walkOff(float dt) {
    chat=std::max(0.f,chat-dt);
    thought=std::max(0.f,thought-dt);
    if (stretcherTime>=0)
        stretcherTime+=dt;
    for (int i=0;i<int(std::size(castAway));++i) {
        auto &e=castAway[i];
        if(!e.active) continue;
        auto &a=e.actor;
        e.age+=dt;
        a.stride=0;
        if (!at(a.pos,25) && e.age>3) { e.active=false; continue; }
        bool talking=chat>0 && i==contactExtra;
        if(talking && (!at(a.pos,3.3f) || driving || bike.riding)) {
            chat=0;
            talking=false;
        }
        if(!e.turning && detail::distanceSq(a.pos,e.via)<.046f)
            e.turning=true;
        Vec target=talking ? player.pos : e.turning ? e.goal : e.via;
        float d=std::sqrt(detail::distanceSq(a.pos,target));
        if(d<.11f || (!talking && e.age<.31f)) continue;
        float desired=std::atan2(target.x-a.pos.x,target.z-a.pos.z);
        a.yaw+=std::clamp(detail::wrapAngle(desired-a.yaw),-dt*4,dt*4);
        if(talking || std::abs(detail::wrapAngle(desired-a.yaw))>.78f) continue;
        const float step=std::min(d,1.23f*dt);
        for(float delta : {0.f,.64f,-.64f,1.36f,-1.36f}) {
            Vec test=detail::offset(a.pos,desired+delta,step);
            if (!footFree(test) || std::abs(floorHeight(a.pos)-floorHeight(test))>.26f ||
                (!driving && at(test,.53f) && detail::distanceSq(test,player.pos) <
                                              detail::distanceSq(a.pos,player.pos)))
                continue;
            a.pos=test;
            a.gait+=step*4.87f;
            a.stride=.79f*detail::easeRange(.1f,.49f,d);
            break;
        }
    }
}
