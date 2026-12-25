// World member functions. Bicycles share the street collision probes with
// pedestrians, but have a separate rear axle, speed, steering and gear ratio.
struct Roadster {
    Actor frame{{-17.55f, 15.25f}, 0, 0};
    float speed = 0, steer = 0, crank = 0, bank = 0;
    // One stride per two backwards steps. Only accepted travel moves the feet.
    static constexpr float stride = .72f;
    float walkBack = 0, stepPhase = 0;
    bool riding = false, fast = false;
    harbour3d::BicycleHop hop;
    bool canHop() const { return speed>=1.15f && walkBack==0; }
} bike;
bool bikeHere() const {
    return !driving && !bike.riding && move == Move::Walk && player.stumble <= 0 && strike <= 0 &&
           !job && gate < 0 && at(bike.frame.pos, 1.62f) && footFree(bike.frame.pos);
}
bool bikeAction() {
    if (bike.riding) {
        if (bike.hop.active() || std::abs(bike.speed) > .86f)
            return true;
        for (float offset : {1.57f, -1.57f, 3.14f, 0.f}) {
            Vec dest = detail::offset(player.pos, player.yaw + offset,
                                      std::abs(offset) == 1.57f ? .68f : 1.22f);
            if (!footFree(dest))
                continue;
            player.pos = dest;
            bike.riding = bike.fast = false;
            bike.bank = bike.steer = bike.speed = 0;
            break;
        }
        return true;
    }
    if (!bikeHere())
        return false;
    bike.hop={};
    bike.walkBack = bike.stepPhase = 0;
    bike.riding = true;
    player = {bike.frame.pos, bike.frame.yaw, 0};
    return true;
}
void pedal(Input in, float dt) {
    using namespace detail;
    bike.hop.step(dt);
    const bool flying=bike.hop.active();
    const float axis = in.steering ? in.steering : float(in.right) - float(in.left);
    const float target = axis * (.57f - .033f * std::abs(bike.speed));
    bike.steer = approach(bike.steer, target, 2.45f * dt);
    // Walk the bicycle backwards at a crawl to get away from a wall.
    const bool backing = !flying && in.down && !in.brake && !in.up && bike.speed <= .02f;
    // Brake first, slide off the saddle and get the shoes down before
    // pushing. Keep the feet down until any residual reverse speed is gone.
    const bool reversing = bike.speed < 0;
    bike.walkBack = approach(bike.walkBack, (backing || reversing) ? 1.f : 0.f, dt * 5.5f);
    if (bike.walkBack == 0)
        bike.stepPhase = 0;
    const bool brake = in.brake || in.down || reversing;
    if (!flying) {
        float pitch = terrainAtAxle(.54f) - terrainAtAxle(-.51f);
        bike.speed = approach(bike.speed,
                              backing ? -.88f * easeRange(.72f, 1.f, bike.walkBack)
                              : brake ? 0.f
                              : in.up ? (bike.fast ? 9.5f : 6.1f)
                                      : 0.f,
                              dt * (backing ? 3.6f
                                    : brake   ? 10.f
                                    : in.up ? 3.6f
                                            : 1.26f));
        if (!brake && bike.speed > 0)
            bike.speed = std::clamp(bike.speed - 8.5f * pitch * dt, 0.f, 11.8f);
    }
    const float ds = bike.speed * dt, curvature = flying ? 0.f : std::tan(bike.steer) / 1.05f;
    const float turn = ds * curvature;
    auto balance = [&] {
        bike.bank = harbour3d::BicycleLean{}.step(bike.bank, bike.speed, curvature, dt);
    };
    if (ds == 0) {
        balance();
        return;
    }
    const float yaw = wrapAngle(player.yaw + turn);
    Vec rear = offset(player.pos, player.yaw, -.51f);
    rear = offset(rear, player.yaw + turn * .5f, ds);
    const Vec dest = offset(rear, yaw, .51f);
    for (float axle : {.54f, 0.f, -.51f}) {
        Vec p = offset(dest, yaw, axle);
        auto hit = footContact(p);
        // Only low steps may be cleared. A rider can never phase through
        // a wall, a pedestrian, an occupied vehicle or the shoreline.
        if (hit || floorHeight(p) - terrain(p.x, p.z) > .13f + bike.hop.lift()) {
            if (!hit)
                hit = {ImpactKind::Solid, -1, p};
            Vec dir = offset({}, yaw, 1);
            if (bike.speed > 1 && registerImpact(playerImpact, hit, bike.speed / 10, dir)) {
                if (hit.kind == ImpactKind::Pedestrian)
                    trip(people[hit.index], dir, .42f);
                if (bike.speed > 4.f) hurt(int((bike.speed-3.f)*4.f));
            }
            bike.speed = 0;
            balance();
            return;
        }
    }
    balance();
    player.pos = bike.frame.pos = dest;
    player.yaw = bike.frame.yaw = yaw;
    bike.frame.gait = wrapAngle(bike.frame.gait + ds / .336f);
    if (ds < 0) {
        bike.stepPhase -= ds / Roadster::stride;
        if (bike.stepPhase >= 1)
            bike.stepPhase -= 1;
    } else if (!flying && in.up && !brake && bike.walkBack == 0)
        bike.crank = wrapAngle(bike.crank + ds / .82f);
}
float terrainAtAxle(float d) const {
    auto p = detail::offset(bike.frame.pos, bike.frame.yaw, d);
    return terrain(p.x, p.z);
}

// A stolen cargo seal. Only the reward is durable, like other street jobs.
// Changing the selected route abandons the case, including the fleeing suspect.
enum Trail { Idle, Search, Sneak, Chase, Fight, Return };
static constexpr Actor clerk{{-112, 55}, 1.45f, 0};
static constexpr Vec clue{-129.38f, 78}, seal{-116.9f, 77.5f};
static constexpr Vec escape[] = {{-110, 67}, {-110, 32}, {-80, 32}};
struct Case {
    Trail phase = Idle;
    Actor runner{{-110, 76}, 0, 0};
    int waypoint = 0, blows = 0, wounds = 0;
    float line = 0, watch = 0, seen = 0, cooldown = 0, windup = 0, dazed = 0, limit = 0;
    bool quiet = false;
} trail;
float caseThanks = 0;
bool inCase() const {
    return navigation == PaperTrail && trail.phase != Idle;
}
Vec trailGoal() const {
    switch (trail.phase) {
    case Search:
        return clue;
    case Sneak:
        return seal;
    case Chase:
    case Fight:
        return trail.runner.pos;
    default:
        return clerk.pos;
    }
}
bool trailHere() const {
    return !driving && !bike.riding && move == Move::Walk && freeRoam() && player.stumble <= 0 &&
           trail.phase != Chase && trail.phase != Fight && at(trailGoal(), 1.84f);
}
void escapeNow(bool quiet) {
    trail.phase = Chase;
    trail.line = 2.5f;
    trail.quiet = quiet;
    trail.limit = 35;
    trail.cooldown = quiet ? 1.8f : .12f;
}
void investigate() {
    trail.line = 4.4f;
    if (trail.phase == Idle) {
        caseThanks = 0;
        navigation = PaperTrail;
        trail.phase = Search;
        bulletin = 0;
    } else if (trail.phase == Search) {
        ++pickups;
        trail.phase = Sneak;
    } else if (trail.phase == Sneak) {
        ++pickups;
        escapeNow(true);
    } else if (trail.phase == Return) {
        reward(trail.quiet ? 125 : 90);
        caseThanks = 3.5f;
        navigation = Story;
        trail = {};
    }
}
bool trailSight() const {
    using namespace detail;
    Vec start = trail.runner.pos;
    Vec dir = unitVector(start, player.pos, {});
    float range = std::sqrt(distanceSq(start, player.pos));
    for (float i = .28f; i < range; i += .32f) {
        Vec p = translate(start, dir, i);
        if (!terrainFree(p, .08f) || cargoContact(p, .08f) || !clearOfCar(p, .05f, car, model))
            return false;
    }
    return true;
}
void caseTick(Input in, float dt) {
    using namespace detail;
    caseThanks = std::max(0.f, caseThanks - dt);
    if (trail.phase == Idle)
        return;
    trail.line = std::max(0.f, trail.line - dt);
    if (navigation != PaperTrail || job || gate >= 0) {
        trail = {};
        return;
    }
    auto &a = trail.runner;
    const float range = distanceSq(player.pos, a.pos);
    if (trail.phase == Sneak) {
        trail.watch += dt;
        // Face down the aisle while walking. At either end the watchman
        // turns through a half-circle before walking back.
        float phase = std::fmod(trail.watch, 10.f);
        float leg = std::fmod(phase, 5.f);
        float turn = easeRange(3.5f, 5.f, leg);
        a.yaw = (phase < 5.f ? 0 : pi) + pi * turn;
        float travel = std::min(leg, 3.5f);
        a.pos.z = phase < 5.f ? 76 + travel : 79.5f - travel;
        animateWalk(a, leg < 3.5f ? dt : 0, leg < 3.5f ? .76f : 0.f, 0, dt);
        const auto dir = unitVector(a.pos, player.pos, {});
        bool loud = bike.riding || driving || (in.sprint && (in.up || in.down)) || strike > 0 ||
                    move != Move::Walk;
        bool facing = dir.x * std::sin(a.yaw) + dir.z * std::cos(a.yaw) > .57f;
        bool alert = range < (loud ? 81.f : 4.f) || (facing && range < 144.f);
        trail.seen = std::clamp(trail.seen + (alert && trailSight() ? (loud ? 1.5f : .78f) : -.52f) * dt,
                                0.f, 1.f);
        if (trail.seen >= 1)
            escapeNow(false);
        return;
    }
    if (trail.phase == Return) {
        a.stumble = std::max(0.f, a.stumble - dt);
        return;
    }
    if (trail.phase != Chase && trail.phase != Fight)
        return;
    trail.cooldown = std::max(0.f, trail.cooldown - dt);
    trail.dazed = std::max(0.f, trail.dazed - dt);
    a.stumble = trail.dazed;
    if (trail.phase == Chase) {
        trail.limit -= dt;
        if (range < 2.1f * 2.1f && !driving && !bike.riding && trailSight()) {
            trail.phase = Fight;
            trail.cooldown = .84f;
            a.stride = 0;
        } else if (trail.cooldown <= 0) {
            Vec stop = escape[trail.waypoint];
            float dist = std::sqrt(distanceSq(a.pos, stop));
            float ds = std::min(dist, dt * (trail.quiet ? 3.12f : 3.65f));
            a.yaw = std::atan2(stop.x - a.pos.x, stop.z - a.pos.z);
            auto q = offset(a.pos, a.yaw, ds);
            if (clearOfCar(q, .35f, car, model) && terrainFree(q, .32f) && !cargoContact(q, .32f)) {
                a.pos = q;
                animateWalk(a, ds, 1.26f, 0, dt);
                if (dist <= ds && ++trail.waypoint == int(std::size(escape)))
                    trail.limit = 0;
            } else
                a.stride = 0; // A parked vehicle can cut off the escape.
        }
    } else if (range > 16 || bike.riding || driving) {
        trail.phase = Chase;
        trail.windup = 0;
    } else if (trail.dazed <= 0) {
        a.yaw = std::atan2(player.pos.x - a.pos.x, player.pos.z - a.pos.z);
        if (trail.windup > 0) {
            float before = trail.windup;
            trail.windup = std::max(0.f, before - dt);
            if (before > .30f && trail.windup <= .30f && range < 1.45f * 1.45f && lift < .32f &&
                trailSight()) {
                ++hits;
                ++trail.wounds;
                hurt(18);
                trip(player, offset({}, a.yaw, 1), .38f);
            }
        } else if (range > 1.18f * 1.18f) {
            Vec q = offset(a.pos, a.yaw, dt * 1.95f);
            if (terrainFree(q, .34f) && !cargoContact(q, .34f) && clearOfCar(q, .34f, car, model))
                a.pos = q;
            animateWalk(a, dt * 1.95f, .86f, 0, dt);
        } else if (trail.cooldown <= 0) {
            a.stride = 0;
            trail.windup = .69f;
            trail.cooldown = 1.64f;
        }
    }
    if (trail.wounds >= 3 || trail.limit <= 0) {
        trail = {};
        reward(0);
        failure = Failure::Lost;
    }
}
bool hitRunner(Vec forward) {
    if (!inCase() || (trail.phase != Chase && trail.phase != Fight) || trail.dazed > 0)
        return false;
    Vec p = trail.runner.pos, dir = detail::unitVector(player.pos, p, forward);
    if (!at(p, 1.53f) || dir.x * forward.x + dir.z * forward.z < .45f || !trailSight())
        return false;
    ++hits;
    trail.dazed = .37f;
    trail.windup = 0;
    trail.runner.stumbleDirection = forward;
    trail.runner.stride = 0;
    if (++trail.blows == 3) {
        ++pickups;
        trail.phase = Return;
        trail.line = 3.5f;
        trail.runner.stumble = .72f;
    }
    return true;
}
