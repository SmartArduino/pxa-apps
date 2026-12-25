// A stage uses the same ground coordinates as the street. Both reverse angles
// stay on the near side of the actors, even when the street turns a corner.
// The objective, live street furniture and every shot share a single survey mark.
inline Actor location(shift::Node node) {
    using namespace shift;
    const auto &b = beats[node];
    float yaw = 0;
    if (b.set == Cafe || node == Offer || node == Record ||
        node == Egg || node == Dinner)
        yaw = -pi / 2;
    else if (node == Shift || node == Last || node == Follow || b.set == Clinic)
        yaw = pi / 2;
    else if (b.set == Stall || node == Meals || node == Key || node == Soup || node == Order)
        yaw = pi;
    return {{b.x, b.z}, yaw, 0};
}
template<class V> struct Blocking {
    const World &world;
    const shift::Night &n;
    Actor origin;
    shift::Role left = shift::rYuan, right = shift::rFung;
    float t, sweep, ground;
    bool cutaway = false, bus = false, wide = false;
    explicit Blocking(const World &w) : Blocking(w, w.story) {}
    Blocking(const World &w, const shift::Night &script)
        : world(w), n(script), origin(location(n.node)), t(n.fraction()),
          sweep(t * t * (3 - 2 * t)) {
        using namespace shift;
        switch (n.node) {
        case Key:
        case Soup:
        case Order: right = rMum; break;
        case HaiRun: right = rHai; break;
        case KamRun: right = rKam; break;
        case CheungRun: right = rCheung; break;
        case Horn: right = rHai; break;
        case Twin: right = rKuen; break;
        case Wing: right = rWing; break;
        case Daughter: right = rWingsdaughter; break;
        case Meals:
        case WalkKin:
        case Escort: right = rKin; break;
        case Table:
            left = rTong;
            right = rKuen;
            if (n.line >= q03_07 && n.line <= q03_09) {
                left = rKin;
                right = rLian;
            }
            break;
        case Umbrella:
            left = rTong;
            right = rTim;
            break;
        case Egg:
            left = rTong;
            right = rWai;
            break;
        case Serial:
            right = rLin;
            if (n.line >= q06_03)
                left = rTong;
            break;
        case Offer:
        case Record:
        case Read: right = rBing; break;
        case Call:
        case Closing:
        case Promise:
        case Van: right = rTong; break;
        case Pay:
        case Fare: right = rKuen; break;
        case Visit:
            left = rFung;
            right = rWing;
            break;
        case Accounts:
            left = rTong;
            right = rKuen;
            break;
        case Tape:
        case Correct:
        case Broadcast:
        case Last: right = rLing; break;
        case Fish:
        case Dinner: right = rLian; break;
        case Stools:
            left = rTong;
            right = rBoy;
            break;
        case Radio:
        case Knock:
        case Launch:
        case Debt:
        case Meeting: right = rKam; break;
        case Cabin:
        case Light:
        case Lamp: right = rCheung; break;
        case Receipt:
            left = rCheung;
            right = rKam;
            break;
        case Phone:
        case Slippers:
            left = rTong;
            right = rWai;
            break;
        case Crew:
        case Stretcher:
            left = rWai;
            right = rTim;
            break;
        case Upper:
        case Below: right = n.withKei() ? rKei : rLok; break;
        case Ashore:
            left = rTong;
            right = rWai;
            break;
        case Return:
        case Brothers:
            left = rWai;
            right = n.withKei() ? rKei : rLok;
            break;
        case Rope: right = rWai; break;
        case Toy: right = rChow; break;
        case Seal:
            left = rMrsChan;
            right = rWhiteshirt;
            break;
        case Wedding:
            right = rBestman;
            if (n.line == qS3_02)
                left = rAnotherusher;
            break;
        case Roof:
            left = rGirl;
            right = rMother;
            break;
        case shift::Vinyl:
            left = rLian;
            right = rLin;
            break;
        case Sorry:
            left = rBoyAlt;
            right = rWai;
            break;
        default: break;
        }
        bus = n.node == Shift || n.node == Horn || n.node == Match || n.node == Tail || n.node == Tow ||
              n.node == Follow || n.node == Last || n.node == Fare ||
              (n.node == Twin && n.line == q01_08);
        cutaway = deckInsert() || (n.node == Tail && !n.line) || n.node == Follow || n.node == Match || (n.node == Twin && n.line == q01_08) ||
                  n.node == Upper || n.node == Knock || n.node == Lamp || n.node == Light ||
                  n.node == Cabin;
        wide =
            n.line == n.beat().first || n.picking || !n.line || (n.line - int(n.beat().first)) % 4 == 3;
        if (n.node == Twin && cutaway)
            origin.yaw = 0; // Pan out of the cafe to the road beside it.
        if (n.underway()) {
            origin=World::launchAt(passage());
            ground=.16f+.044f*std::sin(10*pi*passage());
        } else
            ground = bodyHeight(origin.pos);
    }
    static V point(const Actor &a, float x, float y, float z) {
        float c=std::cos(a.yaw), s=std::sin(a.yaw);
        return {a.pos.x+x*c+z*s, y, a.pos.z+z*c-x*s};
    }
    V at(float x, float y, float z) const { return point(origin, x, ground + y, z); }
    Actor local(float x, float z, float yaw = 0) const {
        auto p = at(x, 0, z);
        return {{p.x, p.z}, origin.yaw + yaw, 0};
    }
    // Distance along the launch shot is continuous at both dialogue cuts.
    float passage() const { return (n.line - int(n.beat().first) + t) / 3.f; }
    float steering() const {
        float pos = passage();
        float angle = n.node == shift::CheungRun ? -.63f : n.node == shift::KamRun ? .49f : .32f;
        return angle * std::sin(2 * pi * pos) + .065f * std::sin(7 * pi * pos);
    }
    V wheel(int hand) const {
        const float x = hand ? .225f : -.225f;
        return at(.90f + x * std::cos(steering()), 1.115f + x * std::sin(steering()), 2.54f);
    }
    bool deckInsert() const {
        using namespace shift;
        return n.node == Tape && (n.line == qI2_01 || n.line == qI2_02 || n.line == qI2_05);
    }
    bool playingTape() const {
        return n.node == shift::Tape && n.line >= shift::qI2_01 && n.line <= shift::qI2_06;
    }
    // A single continuous drive-away. A following shot joins the same vehicle
    // farther up the street. Let the choice freeze only after the lamp is seen.
    Actor minibus(bool original = false) const {
        using namespace shift;
        if (inCab()) {
            const bool yard = n.node == Shift || n.node == Last;
            if (world.coachIndex(yard) != -2 && (yard || world.ridingCoach()))
                return world.coach(yard);
            return {yard ? lineStops[0] : origin.pos, 0, 0};
        }
        if (n.node == Match)
            return original ? local(-2.32f, 2.94f) : local(0, 2.94f);
        if (n.node == Tail)
            return local(0, 3.25f);
        if (n.node == Twin || n.node == Follow) {
            float d = n.node == Twin ? 4.4f * t * t : 6.9f * t * (2 - t);
            Actor a = n.node == Twin ? local(6.88f, 2.94f + d) : local(0, d);
            a.gait = d / detail::rearWheelRadius;
            return a;
        }
        return cutaway ? local(0, 2.94f) : local(.1f, 1.81f, 1.34f);
    }
    // The phone lives at the front of the counter. Keep the handset in
    // the cradle until Wai reaches it, then take it with him as he turns.
    float answer() const { return n.line ? 1.f : detail::easeRange(.34f, .72f, t); }
    float turnPhone() const { return n.line ? 1.f : detail::easeRange(.54f, .96f, t); }
    V handset() const {
        float u = answer();
        Actor a = actor(true);
        V ear = point(a, -.157f, ground + 1.579f, .098f);
        V rest = at(.85f, 1.29f, 1.176f);
        return {rest.x + (ear.x - rest.x) * u,
                rest.y + (ear.y - rest.y) * u + .095f * std::sin(pi * u),
                rest.z + (ear.z - rest.z) * u};
    }
    bool speaking(shift::Role r) const {
        using namespace shift;
        auto q = n.cue().who;
        return n.line && !n.picking &&
               (q == r || (q == rBothvoices && r == rLin) ||
                (q == rYuansmiling && r == rYuan) || (q == rKinbehindthedoor && r == rKin));
    }
    bool lifting() const { return n.firstLift() || n.secondLift(); }
    bool waitingBelow() const { return n.line == shift::q12_04b || n.line == shift::q12_10; }
    bool clearHatch() const { return n.line == shift::q12_04a || n.line == shift::q12_09; }
    bool waitingKin() const {
        return n.node == shift::Meals && (!n.line || (n.line == shift::q03_01 && t < .45f));
    }
    bool collectSheet() const { return n.line == shift::q12_04d || n.line == shift::q12_12; }
    // The sleeve, wet paper, stretcher and reaching hand all follow this
    // timeline. Starting a shot midway (e.g. after resume) is deterministic.
    float trolley() const { return n.line ? 1.f : detail::easeRange(.01f, .36f, t); }
    float cartX() const {
        float departure = n.line == shift::q13_03 ? detail::easeRange(.02f, .99f, t) : 0;
        return .35f + 1.66f * (1 - trolley()) - 5.1f * departure;
    }
    float paper() const { return n.line ? 1.f : detail::easeRange(.48f, .83f, t); }
    float liftArm() const {
        return n.line
                   ? 0
                   : 1.915f * detail::easeRange(.25f, .475f, t) * (1 - detail::easeRange(.54f, .81f, t));
    }
    V handover() const {
        float u = paper(), arm = n.line || t > .475f ? 1.915f : liftArm();
        // The paper follows the fingers until contact, then only Wai's wrist.
        float y = 1.034f + .281f * std::sin(arm);
        float z = 1.077f - .219f + .281f * std::cos(arm);
        return at((cartX() - .312f) * (1 - u) - .435f * u - .285f * protect(),
                  y + (1.238f - y) * u + .053f * std::sin(pi * u) + .091f * protect(),
                  z - (z + .065f) * u - .216f * protect());
    }
    float exitWalk() const { return detail::easeRange(.29f, .98f, t); }
    Actor skipper() const {
        float u = exitWalk();
        auto a = local(-.23f * u, 2.17f - 1.76f * u, pi - .21f * u);
        a.stride = 4 * u * (1 - u);
        a.gait = u * 7.52f;
        return a;
    }
    float pickup() const { return n.node == shift::Knock ? 0 : detail::easeRange(.595f, .815f, t); }
    V receiver() const {
        float u = pickup();
        return at(-.715f + .19f * u, .769f + .415f * u, .93f + (.87f - 1.76f * exitWalk()) * u);
    }
    float snatch() const {
        return n.line == shift::q13_03
                   ? detail::easeRange(.05f, .43f, t) * (1 - detail::easeRange(.56f, .97f, t))
                   : 0;
    }
    float protect() const { return n.line == shift::q13_03 ? detail::easeRange(.28f, .59f, t) : 0; }
    float meal() const {
        return n.line <= shift::q03_01   ? 0
               : n.line == shift::q03_03 ? 1
                                         : detail::easeRange(.12f, .88f, t);
    }
    bool exchange() const { return n.node == shift::Meals && n.line == shift::q03_02; }
    bool rescue() const { return n.node == shift::Below || n.node == shift::Return; }
    bool hold() const { return rescue() || n.node == shift::Upper; }
    // In the first shot allow the lid to swing clear before the worker rises.
    float pull() const {
        if (clearHatch())
            return 1 - detail::easeRange(.28f, .98f, t);
        if (waitingBelow())
            return 0;
        return lifting() ? detail::easeRange(n.firstLift() ? .29f : .1f, .96f, t) : 1;
    }
    float lid() const {
        if (n.node == shift::Upper) {
            float r = n.time - shift::Night::knocks;
            if (r < 0 || r >= 3 * shift::Night::knockInterval)
                return 0;
            return .014f *
                   std::sin(pi * std::min(1.f, std::fmod(r, shift::Night::knockInterval) / .16f));
        }
        return n.firstLift() ? detail::easeRange(.01f, .28f, t) : 1;
    }
    float climbX() const { return .836f - .993f * pull(); }
    float climbY() const {
        if (clearHatch())
            return 0;
        return -.717f * (1 - detail::easeRange(.025f, .685f, pull())) -
               (n.firstLift() ? 1.08f * (1 - lid()) : 0);
    }
    bool inCab() const {
        using namespace shift;
        return n.node == Shift || n.node == Last || n.node == Fare || n.node == Horn;
    }
    V cabinPoint(float x, float y, float z) const {
        return point(minibus(), x, ground+y, z);
    }
    float boarding() const {
        return n.line ? 1 : detail::easeRange(.39f, .83f, t);
    }
    float seatSlide() const {
        using namespace shift;
        if (n.node != Shift || n.line > q01_02)
            return 0;
        if (n.line != q01_02)
            return -.105f;
        return -.105f + .0525f * (detail::easeRange(.28f,.41f,t) + detail::easeRange(.48f,.61f,t));
    }
    float stepOut() const {
        return n.line == shift::qE1_07 ? detail::easeRange(.06f,.51f,t) : 0;
    }
    float door() const {
        using namespace shift;
        if (n.node == Fare)
            return n.line == qE1_07 ? -1.17f*(1-detail::easeRange(.75f,.98f,t)) :
                   n.line == qE1_06 ? -1.17f*detail::easeRange(.66f,.99f,t) : 0;
        if (n.node == Horn)
            return 0;
        return 1.15f * (!n.line ? detail::easeRange(.08f,.39f,t) :
                       n.line == n.beat().last ? 1-detail::easeRange(.57f,.99f,t) : 1.f);
    }
    Actor busActor(bool second) const {
        using namespace shift;
        auto bus = minibus();
        auto spot = [&](float x,float y,float yaw) {
            V p = point(bus,x,0,y);
            return Actor{{p.x,p.z},bus.yaw+yaw,0};
        };
        if (!second) {
            float u=boarding();
            Actor a=spot(.392f+(1-u)*1.058f, .042f+seatSlide()-.18f*(1-u), -1.57f*(1-u));
            if (!n.line && detail::distanceSq(world.player.pos,a.pos)<6 && !world.driving) {
                float from=1-detail::easeRange(0,.27f,t);
                a.pos.x+=(world.player.pos.x-a.pos.x)*from;
                a.pos.z+=(world.player.pos.z-a.pos.z)*from;
                a.stride=.53f*std::sin(pi*from);
                a.gait=4*from;
            }
            return a;
        }
        if (n.node == Fare) {
            float u=stepOut(), walk=n.line == qE1_07 ? detail::easeRange(.44f,1,t) : 0;
            auto a=spot(-.392f-u*1.15f-walk*1.32f,.028f-.24f*u-1.54f*walk,.26f-1.93f*u-.77f*walk);
            a.gait=walk*9.5f;
            a.stride=.88f*std::sin(pi*walk);
            return a;
        }
        float u = !n.line ? detail::easeRange(0,.63f,t) : 1;
        float back = n.line == n.beat().last ? detail::easeRange(.44f,.96f,t) : 0;
        auto a = spot(1.39f+back*.59f, -.83f-1.45f*(1-u), -.955f*u);
        a.gait = 8*u+back*3;
        a.stride = .8f*std::sin(pi*u) + .42f*std::sin(pi*back);
        return a;
    }
    Actor actor(bool second) const {
        if (inCab())
            return busActor(second);
        Actor a = mark(second);
        if ((second ? right : left) != shift::rYuan || n.underway() || rescue() || cutaway ||
            world.driving || n.line != (!n.lead().zh.empty() ? shift::Silent : n.beat().first))
            return a;
        Vec from = world.player.pos;
        float d = std::sqrt(detail::distanceSq(a.pos,from));
        if (d < .05f || d > 3.2f || !world.samePlace(a.pos,3.25f))
            return a;
        float u = detail::easeRange(0, .38f + d * .43f, n.time);
        float yaw = std::atan2(a.pos.x-from.x, a.pos.z-from.z);
        a.yaw = yaw + detail::wrapAngle(a.yaw-yaw)*detail::easeRange(.54f,1,u);
        a.pos = {from.x + (a.pos.x-from.x)*u, from.z + (a.pos.z-from.z)*u};
        a.gait = u*d*4.74f;
        a.stride = std::min(1.f, d)*std::sin(pi*u);
        return a;
    }
    Actor mark(bool second) const {
        using namespace shift;
        float sign = second ? 1.f : -1.f, u = 1;
        if (n.node == Key && !second)
            return local(-.33f, 1.32f,
                         .47f + (n.line == qA13_02 ? .98f * detail::easeRange(0, .49f, t) : 0));
        if (n.underway()) {
            if (second)
                return local(.90f, 2.08f);
            float turn = detail::easeRange(.12f, .56f, passage());
            return local(-.59f, -.89f, .25f+.68f * turn);
        }
        if (n.node == Phone) {
            if (second) {
                float turn = turnPhone();
                Actor a = local(.43f + .22f * turn, .588f - .455f * turn, .97f - 2.85f * turn);
                a.stride = .54f * std::sin(pi * turn);
                a.gait = turn * 4.83f;
                return a;
            }
            float leave = n.line == q10_09   ? detail::easeRange(.51f, .99f, t)
                          : n.line == q10_10 ? 1.f
                                             : 0.f;
            Actor a = local(-.68f - 1.91f * leave, -.76f * leave,
                            1.88f + 2.45f * std::min(1.f, leave * 3));
            a.gait = leave * 9.54f;
            a.stride = .92f * std::sin(pi * leave);
            return a;
        }
        if (n.node == Visit) {
            if (second)
                return local(.59f, .13f, -1.97f);
            float step = n.line == qI1_01 ? 1 - detail::easeRange(.05f, .85f, t) : 0;
            Actor a = local(-.74f + .48f * step, -.17f + .17f * step, 1.61f);
            a.gait = (1 - step) * pi;
            a.stride = .53f * std::sin(step * pi);
            return a;
        }
        if (rescue()) {
            if (second && clearHatch()) {
                float u = detail::easeRange(.06f, .84f, t);
                auto a = local(-.157f - .88f * u, .316f + .91f * u, -pi / 2 - .29f - 2.3f * u);
                a.stride = .74f * std::sin(pi * u);
                a.gait = 6.283185f * u;
                return a;
            }
            float p = pull();
            float x = second ? climbX() : -.216f - .974f * p;
            auto a = local(x, second ? .316f : .244f, second ? -pi / 2 - .29f * p : pi / 2 + .29f * p);
            a.stride = second ? 0 : .60f * std::sin(pi * p);
            a.gait = (clearHatch() ? 1 - p : p) * 6.283185f;
            return a;
        }
        if (n.node == Stretcher && second) {
            float u = snatch();
            float approach = n.line ? 0 : 1 - detail::easeRange(.56f, .98f, t);
            Actor a = local(.68f - .57f * u + 1.82f * approach, -.14f * u, -1.88f - .21f * u);
            a.gait = u * pi - approach * 9.42f;
            a.stride = .62f * std::sin(pi * u) + .85f * std::sin(pi * approach);
            return a;
        }
        if (n.node == Stretcher && !second) {
            float u =
                n.line ? 0 : detail::easeRange(.19f, .41f, t) * (1 - detail::easeRange(.53f, .88f, t));
            Actor a = local(-.68f + .136f * u - .147f * protect(), .49f * u,
                            1.88f - 1.04f * u + .84f * protect());
            a.gait = u * pi;
            a.stride = .41f * std::sin(pi * u);
            return a;
        }
        if (n.node == Brothers && n.line >= q13_06a) {
            float walk = n.line == q13_06a ? detail::easeRange(.06f, .91f, t) : 1.f;
            Actor a = local(sign * (.68f - .36f * walk), .025f * sign, -sign * (1.88f + .43f * walk));
            a.stride = .48f * std::sin(walk * pi);
            a.gait = walk * 3.14f;
            return a;
        }
        if (n.node == Meals && second && n.line == q03_01) {
            float step = detail::easeRange(.49f, .99f, t);
            Actor a = local(.265f + .325f * step, 2.31f * (1 - step), -pi + .26f + 1.252f * step);
            a.stride = .97f * std::sin(pi * step);
            a.gait = step * 9.44f;
            return a;
        }
        if (n.node == Meals)
            return local(sign * .59f, 0, -sign * 1.63f);
        if (second && n.line == n.beat().first &&
            (n.node == Egg || n.node == Order || n.node == WalkKin))
            u = detail::easeRange(0, .7f, t);
        Actor a = local(sign * (.68f + .81f * (1 - u)), .19f * (1 - u), -sign * 1.88f);
        a.stride = std::sin(pi * u) * .87f;
        a.gait = u * 4.12f;
        return a;
    }
    void camera(V &eye, V &focus, float aspect) const {
        using namespace shift;
        const float retreat = std::max(1.f, 1.24f / aspect);
        const float s = sweep;
        if (inCab()) {
            if (!n.line) {
                eye=cabinPoint(4.31f-1.49f*s,1.42f+.29f*s,-1.94f+1.62f*s);
                focus=cabinPoint(1.04f-.41f*s,1.06f+.19f*s,-.08f);
            } else if (n.node == Fare && n.line == qE1_07) {
                eye=cabinPoint(-3.49f-1.56f*s,1.46f,-1.66f-1.68f*s);
                focus=cabinPoint(-.73f-1.68f*s,1.22f,-.11f-1.17f*s);
            } else if (n.node == Fare) {
                float side=speaking(left) ? 1.f : -1.f;
                eye=cabinPoint(-side*(.48f-.21f*s),1.56f,.734f+.14f*s);
                focus=cabinPoint(side*.319f,1.371f,.021f);
            } else if (n.node == Horn) {
                eye=cabinPoint(3.45f-.49f*s,1.52f,.19f+.32f*s);
                focus=cabinPoint(.772f,1.283f,-.037f);
            } else if (n.line == n.beat().first) {
                eye=cabinPoint(-.35f+.1f*s,1.476f,1.25f-.13f*s);
                focus=cabinPoint(.974f,1.385f,-.191f);
            } else if (n.line == q01_02 || n.line == q14_02) {
                eye=cabinPoint(1.91f-.39f*s,1.31f+.216f*s,.155f);
                focus=cabinPoint(.365f,1.146f+.181f*s,.09f);
            } else {
                eye=cabinPoint(3.86f-.22f*s,1.61f,-.114f-.148f*s);
                focus=cabinPoint(1.27f,1.315f,-.26f);
            }
        } else if (n.node == Key) {
            if (n.line == qA13_01) {
                eye = at(-1.57f + .41f * s, 1.53f, (-.68f + .28f * s) * retreat);
                focus = at(-.01f, 1.4f, 1.99f);
            } else {
                eye = at(1.29f - .39f * s, 1.53f, 1.57f - .51f * retreat);
                focus = at(-.29f, 1.405f, 1.33f);
            }
        } else if (n.node == Order) {
            float move = n.line == qC1_01 ? 0 : n.line == qC1_02 ? .5f * s : .5f + .5f * s;
            eye = at(-.13f - .38f * move, 1.64f + .09f * move,
                     1.13f - (3.25f - 2.38f * move) * retreat);
            focus = at(.56f - .86f * move, 1.36f - .36f * move, .13f + .98f * move);
        } else if (n.underway()) {
            float p = passage(), swell = .054f * std::sin(9 * pi * p);
            if (n.line == n.beat().first) {
                // Bow first. Follow the turn from just off the starboard bow.
                eye = at((7.25f - .86f*s)*retreat, 4.27f-.59f*s+swell, (7.98f+.68f*s)*retreat);
                focus = at(0, .91f + .09f*s, 1.12f);
            } else if (n.line == qW1_02 || (n.node != HaiRun && n.line == n.beat().last)) {
                // Cut on Yuan spotting the shirt, looking up from the water.
                eye = {14.4f-(5.61f-.66f*s)*retreat, 2.55f+swell+.46f*s, 101.38f+1.32f*s};
                focus = {14.46f, 3.64f, 102.5f};
            } else {
                // From the port side of the wheelhouse, show both hands,
                // the instruments and the open sightline ahead.
                eye = at(-.72f+.42f*s, 1.53f + swell, 1.88f+.21f*s);
                focus = at(.93f, 1.36f, 2.31f);
            }
        } else if (deckInsert()) {
            const float move =
                n.line == qI2_05 ? .85f - .32f * s : ((n.line == qI2_02 ? 1.f : 0.f) + s) * .5f;
            eye = at(.23f + .38f * move, 1.33f - .19f * move, 1.06f - .76f * retreat);
            focus = at(.614f, 1.086f, 1.1f);
        } else if (n.node == Phone && !n.line) {
            float widen = detail::easeRange(.32f, .98f, t);
            eye = at(1.53f - .97f * widen, 1.51f + .12f * s, (-.13f - 1.68f * widen) * retreat);
            focus = at(.84f - .31f * s, 1.21f + .22f * s, 1.055f - .82f * widen);
        } else if (n.node == Phone && (n.cue().who == rWaismumonthephone || n.line == q10_10)) {
            // Both of Mum's lines are heard through the receiver. Hold on
            // Wai for the reaction, including after Tong goes to the stove.
            eye = at(-.18f + .26f * s, 1.56f + .06f * s, (-1.30f + .16f * s) * retreat);
            focus = at(.617f, 1.487f, .118f);
        } else if (n.node == Phone && n.line == q10_09) {
            eye = at(-.13f - .45f * s, 1.48f, -2.96f * retreat);
            focus = at(-.09f - .39f * s, 1.21f, 0);
        } else if (n.node == Twin && n.line == q01_06) {
            eye = at(.42f - .17f * s, 1.6f, (-1.49f + .23f * s) * retreat);
            focus = at(-.59f, 1.39f, 0);
        } else if (n.node == Tail && !n.line) {
            eye = at(.62f + .64f * s, 1.09f + .88f * s, (-.46f - 1.17f * s) * retreat);
            focus = at(.65f - .37f * s, .78f + .76f * s, 1.24f);
        } else if (n.node == Meals && !n.line) {
            eye = at(1.66f - 1.1f * s, 1.67f, -2.3f * retreat);
            focus = at(.04f - .42f * s, 1.23f, .89f - .71f * s);
        } else if (n.node == Meals && n.line == q03_01) {
            eye = at(-.92f + .56f * s, 1.61f - .32f * s, -1.93f * retreat);
            focus = at(.27f - .26f * s, 1.28f, 1.04f - .94f * s);
        } else if (n.node == shift::Vinyl && n.line == qS5_02) {
            eye = at(.12f + .35f * s, 1.78f, .38f * retreat);
            focus = at(.70f, 1.12f, 1.26f);
        } else if (n.node == Seal && n.line == qS2_02) {
            eye = at(-.25f + .29f * s, 1.39f, .624f * retreat);
            focus = at(-.044f, 1.024f, 1.17f);
        } else if (n.node == Lamp || n.node == Light) {
            eye = at(.69f - .92f * s, 1.39f + .33f * s, (-.54f - 1.24f * s) * retreat);
            focus = at(.29f - .57f * s, 1.11f + .28f * s, .86f);
        } else if (n.node == Match) {
            float compare = detail::easeRange(.53f, 1.46f, n.time);
            float pull = detail::easeRange(1.68f, 4.18f, n.time);
            float centre = -2.32f + 2.32f * compare;
            eye = at(centre * (1 - pull) - 1.16f * pull, 1.07f + .47f * pull,
                     (-1.62f - 1.89f * pull) * retreat);
            focus = at(centre * (1 - pull) - 1.16f * pull, .91f + .21f * pull, .965f);
        } else if (n.node == Cabin) {
            eye = at(-.78f + .49f * s, 1.04f + .41f * s, -1.27f * retreat);
            focus = at(0, 1.21f, 1.64f - 1.17f * s);
        } else if (exchange()) {
            eye = at(-.52f + .82f * s, 1.71f - .22f * s, -1.36f * retreat);
            focus = at(-.19f + .38f * s, 1.25f, -.19f);
        } else if (rescue()) {
            if (clearHatch()) {
                eye = at(-.38f + .41f * s, 1.62f + .65f * s, -2.32f * retreat);
                focus = at(-.63f + 1.11f * s, 1.19f - .65f * s, .37f);
            } else if (collectSheet()) {
                eye = at(-1.04f + .52f * s, 1.63f - .11f * s, (-1.46f + .64f * s) * retreat);
                focus = at(-.28f - .19f * s, 1.48f - .33f * s, .17f);
            } else if (waitingBelow()) {
                eye = at(-.66f + .22f * s, 1.83f - .31f * s, -1.26f * retreat);
                focus = at(.81f, .68f, .33f);
            } else if (lifting()) {
                // Keep the open well, the rescuer's footing and the first
                // planted shoe in the same shot. Rise with the person.
                float p = pull();
                eye = at((n.firstLift() ? 1.68f : 1.29f) - 1.84f * p, 2.45f - .82f * p,
                         -(1.82f + .48f * p) * retreat);
                focus = at(.44f - 1.08f * p, .44f + .56f * p, .26f);
            } else if (wide) {
                eye = at(-1.14f + .94f * s, 1.79f, -2.41f * retreat);
                focus = at(-.59f, 1.11f, .27f);
            } else {
                bool leftTurn = speaking(left);
                eye = at(leftTurn ? -.44f : -1.1f, 1.54f + .052f * s, (-1.19f + .139f * s) * retreat);
                focus = at(leftTurn ? -1.16f : -.15f, leftTurn || n.withKei() ? 1.41f : 1.23f, .31f);
            }
        } else if (n.node == Brothers && n.line >= q13_06a) {
            float move = (n.line == q13_06a ? s : 1 + s) * .5f;
            eye = at(-.36f + .56f * move, 1.58f - .13f * move, (-2.16f + .58f * move) * retreat);
            focus = at(0, 1.36f, .03f);
        } else if (n.node == Stretcher && !n.line) {
            float back = detail::easeRange(.61f, 1.f, t);
            eye = at(.83f - .89f * s, 1.98f - .42f * s, (-.87f - 1.24f * back) * retreat);
            focus = at(1.38f - 1.51f * trolley() + .09f * back,
                       1.03f + .26f * detail::easeRange(.2f, .47f, t), 1.07f - 1.01f * paper());
        } else if (n.node == Stretcher && n.line == q13_03) {
            eye = at(.21f - .73f * s, 1.68f, (-2.23f + .51f * snatch()) * retreat);
            focus = at(-.1f - .32f * s, 1.23f, .11f);
        } else if (n.node == Wing && wide) {
            eye = at(-.93f + .65f * s, .79f + .21f * s, -2.39f * retreat);
            focus = at(.12f, 1.f, 0);
        } else if (cutaway && bus) {
            if (n.node == Follow) {
                const float d = 6.9f * t * (2 - t);
                eye = at(-.54f - 1.21f * s, 1.23f + .46f * s, d - (3.91f + .94f * s) * retreat);
                focus = at(.14f, 1.06f + .17f * s, d - 1.35f);
            } else if (n.node == Twin) {
                eye = at(1.77f + .84f * s, 1.27f + .18f * s, -1.57f * retreat);
                focus = at(6.88f, 1.03f, 1.45f + 4.4f * t * t);
            } else {
                eye = at(.43f + .2f * s, .91f + .32f * s, (-1.38f - .31f * s) * retreat);
                focus =
                    at(n.node == Horn ? .01f : .36f - .58f * s, .96f + .13f * s, 1.02f + 3.84f * s);
            }
        } else if (cutaway) {
            bool bags = n.node == Upper;
            if (bags) {
                if (n.time < 1.32f && !n.picking) {
                    // The line about four aboard needs a visible head count.
                    eye = {6.19f+.57f*n.time, 1.67f, 100.14f+2.65f*retreat};
                    focus = {6.6f, 1.08f, 99.89f};
                    return;
                }
                // Count the six bags in one pan, then tilt down on the knocks.
                float pan = detail::easeRange(.235f, .54f, t), tilt = detail::easeRange(.54f, .94f, t);
                eye = at(-1.34f + 2.22f * pan, 1.6f + .59f * tilt, (-1.73f - .55f * tilt) * retreat);
                focus = at(-.88f + 1.76f * pan - .19f * tilt, 1.5f - 1.33f * tilt, .97f - .59f * tilt);
                return;
            }
            eye = at(-.81f + 1.21f * s, 1.38f + .31f * s, -1.85f * retreat);
            focus = at(-.38f, 1.24f, 1);
        } else if (wide) {
            float pull = n.picking ? .12f : .43f;
            eye = at(-.48f + .75f * s, 1.46f + .24f * s, (-2.96f + pull * s) * retreat);
            focus = at(0, n.picking ? .87f : 1.11f, .18f);
        } else {
            float side = speaking(left) ? -1.f : 1.f;
            if (n.cue().who == rLingontape)
                side = -1;
            if (n.cue().who == rBingontape)
                side = 1;
            float low = right == rWing && side > 0 ? .32f : 0;
            eye = at(-side * (.36f - .14f * s), 1.62f - low + .048f * s, -(1.22f - .17f * s) * retreat);
            focus = at(side * .59f, (n.cue().who == rLok ? 1.30f : 1.43f) - low + .046f * s, .018f);
        }
    }
};
