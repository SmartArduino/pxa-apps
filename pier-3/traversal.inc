float supplyTime[std::size(roofLadders)]{};
void roofSupplies(float dt) {
    for (float &time:supplyTime) time=std::max(0.f,time-dt);
    if (roofIndex<0 || move!=Move::Walk || supplyTime[roofIndex]>0 ||
        !at(roofLadders[roofIndex].supply(),.82f) || life.health<=0) return;
    if (roofIndex==0) {
        if (life.health==100) return;
        life.heal(45);
    } else {
        if (life.armor==50) return;
        life.armor=50;
    }
    supplyTime[roofIndex]=120;
    ++pickups;
}
bool landingReserved() const {
    return move==Move::Vault || move==Move::RoofDrop || roofDescending();
}
unsigned roofLookouts = 0;
bool roofLookoutHere() const {
    return roofIndex >= 0 && move == Move::Walk && player.stumble <= 0 &&
           !(roofLookouts & (1u << roofIndex)) && at(roofLadders[roofIndex].lookout(), 1.05f);
}

int roofSupport() const { return roofIndex; }
int roofLadderActive() const { return move == Move::RoofLadder ? roofLadder : -1; }
bool roofDescending() const { return roofLadderActive() >= 0 && roofIndex >= 0; }

int roofLadderHint() const {
    if (driving || bike.riding || move != Move::Walk || player.stumble > 0 || strike > 0)
        return -1;
    for (int i = 0; i < int(std::size(roofLadders)); ++i) {
        const auto &ladder = roofLadders[i];
        if (roofIndex >= 0) {
            if (roofIndex == i && at(ladder.top(), .90f) && footFree(ladder.bottom()))
                return i;
        } else if (player.pos.z >= ladder.wall.z + detail::footRadius && at(ladder.bottom(), .85f) &&
                   std::cos(player.yaw - ladder.yaw) > .68f && groundApproach(ladder.bottom())) {
            return i;
        }
    }
    return -1;
}

bool canVault() const {
    Vec dest{};
    float face = 0;
    return chooseVault(dest, face) != nullptr;
}

private:
int roofIndex = -1, roofLadder = -1;
const detail::VaultBarrier *vaultBarrier = nullptr;

static Vec traverseMix(Vec a, Vec b, float t) {
    return {a.x + (b.x - a.x) * t, a.z + (b.z - a.z) * t};
}

bool groundApproach(Vec dest, const detail::VaultBarrier *crossing = nullptr) const {
    const int samples = std::max(1, int(std::ceil(std::sqrt(detail::distanceSq(player.pos, dest)) / .10f)));
    for (int j = 1; j <= samples; ++j)
        if (footContact(traverseMix(player.pos, dest, float(j) / samples), -1, crossing))
            return false;
    return true;
}

const detail::VaultBarrier *chooseVault(Vec &dest, float &face) const {
    if (driving || bike.riding || move != Move::Walk || roofIndex >= 0 ||
        player.stumble > 0 || strike > 0)
        return nullptr;
    for (const auto &barrier : detail::vaultBarriers) {
        const auto b = barrier.box;
        const float near = barrier.alongX ? b.z0 : b.x0;
        const float far = barrier.alongX ? b.z1 : b.x1;
        const float origin = barrier.alongX ? player.pos.z : player.pos.x;
        const float side = origin < (near + far) * .5f ? 1.f : -1.f;
        const float gap = side > 0 ? near - origin : origin - far;
        const float heading = barrier.alongX ? std::cos(player.yaw) : std::sin(player.yaw);
        const float lateral = barrier.alongX ? player.pos.x : player.pos.z;
        if (gap < 0 || gap > 1.12f || side * heading < .64f ||
            lateral < (barrier.alongX ? b.x0 : b.z0) + .24f ||
            lateral > (barrier.alongX ? b.x1 : b.z1) - .24f)
            continue;
        const float beyond = (side > 0 ? far : near) + side * .68f;
        dest = barrier.alongX ? Vec{lateral, beyond} : Vec{beyond, lateral};
        face = barrier.alongX ? (side > 0 ? 0.f : detail::pi) : side * detail::pi * .5f;
        if (groundApproach(dest, &barrier) && footFree(dest))
            return &barrier;
    }
    return nullptr;
}

void advanceVault(Input in, float dt) {
    using detail::easeRange;
    const float t = std::min(1.f, phase + dt / .84f);
    const Vec pos = traverseMix(launch, landing, easeRange(.25f, .79f, t));
    // Keep collision active for everything except the one obstacle under this arc.
    if (footContact(pos, -1, vaultBarrier))
        return;
    const float distance = std::sqrt(detail::distanceSq(player.pos, pos));
    player.pos = pos;
    phase = t;
    player.yaw = detail::wrapAngle(startYaw + turnTo * easeRange(0, .26f, t));
    const float arc = easeRange(0, .24f, t) * (1 - easeRange(.80f, 1, t));
    lift = (vaultBarrier->height + .14f) * arc;
    detail::animateWalk(player, distance, t > .76f && in.up ? (in.sprint ? 1.4f : 1.f) : 0.f,
                        0, dt);
    if (phase >= 1) {
        vaultBarrier = nullptr;
        recovery = .17f;
        finishFootMotion();
    }
}

void finishFootMotion() {
    move = Move::Walk;
    phase = 0;
    lift = roofIndex < 0 ? 0.f : roofLadders[roofIndex].deckHeight - bodyHeight(player.pos);
}

void advanceRoofLadder(Input in, float dt) {
    using detail::easeRange;
    const auto &ladder = roofLadders[roofLadder];
    const bool descending = roofIndex >= 0;
    const float base = bodyHeight(ladder.bottom());
    const float duration = .96f + (ladder.deckHeight - base) / 1.55f;
    const float next = std::min(1.f, phase + dt / duration);
    const float t = descending ? 1 - next : next;
    if (descending && t < .18f && !footFree(landing))
        return;
    const Vec approach = descending ? landing : launch;
    const Vec deck = descending ? launch : landing;
    const Vec grip = ladder.grip();
    const Vec pos = t < .18f ? traverseMix(approach, grip, easeRange(0, .18f, t))
                             : traverseMix(grip, deck, easeRange(.79f, 1, t));
    const float height = base + (ladder.deckHeight - base) * easeRange(.17f, .78f, t) +
                         .11f * easeRange(.72f, .79f, t) * (1 - easeRange(.82f, 1, t));
    const float groundedHeight = t < .18f ? bodyHeight(pos) : base;
    const float y = height + (groundedHeight - base) * (1 - easeRange(0, .18f, t));
    const float distance = std::sqrt(detail::distanceSq(player.pos, pos));
    player.pos = pos;
    const float turnAway = descending ? detail::pi * easeRange(.91f, 1, next) : 0.f;
    player.yaw = detail::wrapAngle(startYaw + turnTo * easeRange(0, .15f, next) + turnAway);
    player.gait = (y - base) * 9.f;
    const float exit = easeRange(.89f, 1, next);
    detail::animateWalk(player, distance, in.up ? exit * (in.sprint ? 1.4f : 1.f) : 0.f, 0, dt);
    lift = y - bodyHeight(pos);
    phase = next;
    if (phase >= 1) {
        roofIndex = descending ? -1 : roofLadder;
        roofLadder = -1;
        finishFootMotion();
    }
}

bool roofFootFree(Vec point) const {
    const auto &roof = roofLadders[roofIndex];
    const auto b = roof.deck;
    return point.x >= b.x0 && point.x <= b.x1 && point.z >= b.z0 && point.z <= b.z1 &&
           (roof.obstacle.x0 == roof.obstacle.x1 ||
            !detail::hitsRect(point, detail::footRadius * detail::footRadius, roof.obstacle));
}

bool leaveRoof(Vec next) {
    const auto b = roofLadders[roofIndex].deck;
    constexpr float clearance = detail::footRadius + .20f;
    Vec dest = next;
    if (next.x < b.x0)
        dest.x = b.x0 - clearance;
    else if (next.x > b.x1)
        dest.x = b.x1 + clearance;
    else if (next.z < b.z0)
        dest.z = b.z0 - clearance;
    else if (next.z > b.z1)
        dest.z = b.z1 + clearance;
    else
        return false;
    if (!footFree(dest))
        return false;
    startMotion(Move::RoofDrop, dest, player.yaw);
    return true;
}

void advanceRoofDrop(float dt) {
    using detail::easeRange;
    const float deck = roofLadders[roofIndex].deckHeight, ground = bodyHeight(landing);
    const float duration = .22f + std::sqrt(2.f * (deck - ground) / 9.8f);
    const float t = std::min(1.f, phase + dt / duration);
    if (t > .22f && !footFree(landing))
        return;
    player.pos = traverseMix(launch, landing, easeRange(0, .26f, t));
    const float fall = std::max(0.f, (t - .26f) / .74f);
    lift = deck + (ground - deck) * fall * fall - bodyHeight(player.pos);
    phase = t;
    if (phase >= 1) {
        roofIndex = -1;
        recovery = .17f;
        finishFootMotion();
    }
}

public:
