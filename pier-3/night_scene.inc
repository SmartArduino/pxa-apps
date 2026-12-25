shift::Role performer = shift::rYuan;
void act(const Model &m, rig::Pose &sk, const Stage &stage, shift::Role r) {
    using namespace shift;
    const auto &n = w.story;
    float t = stage.t, accent = std::sin(t * pi);
    if (m.actor.stride < .14f)
        sk.converse(n.time, t, stage.speaking(r), false);
    auto handProp = [&](V palm, float angle, auto &vertices, auto &faces) {
        rig::Pose held;
        held.parts[0].attach({}, palm, angle);
        mesh(m, held, vertices, faces, light(28, 22), 1, false, true);
    };
    // Solve both wrists against a common world-space contact, including
    // Lok's shorter rig. The shoulder follows the moving spine.
    auto reachTo = [&](int hand, V world, float scale, float weight) {
        float side = hand ? 1.f : -1.f;
        V root = sk.parts[0].apply({side * .257f, 0, 1.414f});
        float dx = (world.x - m.p.p.x) / scale, dz = (world.z - m.p.p.z) / scale;
        float across = dx * m.p.c - dz * m.p.s - root.x;
        float ahead = dx * m.p.s + dz * m.p.c - root.y;
        float down = root.z - (world.y - m.base) / scale;
        float span = std::sqrt(std::max(.001f, across * across + ahead * ahead - .042f * .042f));
        float yaw = std::atan2(across, ahead) - std::atan2(side * .042f, span);
        float upper, lower;
        rig::Pose::reach(span, down, .261f, .350f, -1, upper, lower);
        sk.grip(hand, (upper + .115f) * weight, (lower - .316f) * weight, yaw * weight);
    };
    if (stage.inCab() && (r == rYuan || n.node == Fare)) {
        const bool driver = r == rYuan;
        const float sit = driver ? stage.boarding() : 1-stage.stepOut();
        if (sit <= 0) return;
        auto seated = sk;
        float pull = n.line == q01_02 ? detail::easeRange(.06f,.26f,t) *
                     (1-detail::easeRange(.62f,.86f,t)) : 0;
        float turn = driver ? (n.node == Fare ? -.79f : 1.02f) : .62f;
        seated.parts[0].attach({0,0,.87f},{0,0,.716f},-.048f-.197f*pull,turn*.24f);
        V neck{0,0,1.52f};
        seated.parts[9].attach(neck,seated.parts[0].apply(neck),
            -.067f-.32f*pull+.054f*accent,turn*(.79f+.18f*accent-.63f*pull));
        for(int i=0;i<2;i++) {
            float x=i ? .105f : -.105f;
            V hip{x,0,.87f},knee{x,.018f,.48f},ankle{x,0,.113f};
            float a,b;
            auto root=seated.parts[0].apply(hip);
            rig::Pose::reach(.494f-root.y-(driver ? stage.seatSlide() : 0),
                             root.z-.422f,.3904f,.3674f,1,a,b);
            seated.parts[1+i].attach(hip,root,a-.0461f);
            seated.parts[3+i].attach(knee,seated.parts[1+i].apply(knee),b+.049f);
            seated.parts[5+i].attach(ankle,seated.parts[3+i].apply(ankle),.13f);
        }
        auto walking=sk;
        sk=seated;
        if (driver) {
            reachTo(0,stage.cabinPoint(.236f,1.004f,.451f),1,1);
            reachTo(1,stage.cabinPoint(.545f+.1f*pull,1.009f-.417f*pull,
                                       .451f-.343f*pull+stage.seatSlide()*pull),1,1);
        } else {
            sk.grip(0,.38f,.88f,.11f);
            auto palm=sk.grip(1,.58f+.33f*accent,1.65f,.21f);
            if (n.line>=qE1_04 && n.line<=qE1_06)
                handProp(palm,.17f,rig::stubPoints,rig::stubPolys);
        }
        sk.blendTo(walking,1-sit);
        return;
    }
    if (stage.clearHatch()) {
        if (r == rLok) {
            sk.grip(0, .40f + .89f * accent, 1.48f + .13f * accent, .19f);
        } else {
            V pivot{0, 0, 1.52f};
            sk.parts[9].attach(pivot, sk.parts[0].apply(pivot), -.41f * (1 - stage.pull()),
                               -.32f * accent);
        }
        return;
    }
    if (stage.waitingBelow() || stage.lifting()) {
        bool assisted = r == stage.right;
        const float size = r == rLok ? .87f : 1.f;
        const float p = stage.pull();
        const float reach =
            detail::easeRange(.055f, .255f, t) * (1 - detail::easeRange(.72f, .975f, t)) * stage.lid();
        // The helper backs away from the coaming. Both arms aim at the
        // same moving point, halfway between the two working shoulders.
        V clasp = stage.at(.294f - .965f * p, .787f + .52f * detail::easeRange(.04f, .8f, p), .052f);
        if (assisted) {
            // Four alternating steps. Shoes lift clear of the steel nosing
            // and remain stationary while the other foot swings.
            for (int i = 0; i < 2; i++) {
                float k = p * 5 - i;
                float move = detail::easeRange(0, 1, k) + detail::easeRange(2, 3, k);
                float leave = detail::easeRange(3.8f, 4.98f, 5 * p);
                float tx = (i ? .818f : 1.014f) - .392f * move;
                float dy = -.239f * std::max(0.f, (i ? 3.f : 4.f) - 2 * move);
                float kick = std::abs(std::sin(pi * move));
                float plant = detail::easeRange(2, 3, k);
                tx += ((i ? -.183f : -.061f) - tx) * plant;
                dy += .113f * kick + .037f * plant;
                float x = (i ? 1.f : -1.f) * .105f;
                rig::P hip{x, 0, .87f}, knee{x, .018f, .48f}, ankle{x, 0, .113f};
                auto root = sk.parts[0].apply(hip);
                float ahead = (stage.climbX() - tx) * (1 - leave) / size;
                float up = (dy - stage.climbY()) * (1 - leave) / size;
                float a, b;
                rig::Pose::reach(ahead, root.z - .113f - up, .39f, .367f, 1, a, b);
                sk.parts[1 + i].attach(hip, root, a - .046f);
                sk.parts[3 + i].attach(knee, sk.parts[1 + i].apply(knee), b + .049f);
                sk.parts[5 + i].attach(ankle, sk.parts[3 + i].apply(ankle), -.13f * kick);
            }
            reachTo(1, stage.at(std::max(.26f, stage.climbX() - .078f), .693f, .891f), size,
                    (1 - detail::easeRange(.25f, .57f, p)) * stage.lid());
        }
        if (!stage.waitingBelow())
            reachTo(assisted ? 0 : 1, clasp, size, reach);
        else if (assisted)
            sk.grip(0, .89f, 1.67f, .32f);
        if (!assisted && n.firstLift() && stage.lid() < 1) {
            float a = 1.76f * stage.lid();
            V handle = stage.at(.311f, .074f + .999f * std::sin(a) + .054f * std::cos(a),
                                1.026f - .999f * std::cos(a) + .054f * std::sin(a));
            reachTo(1, handle, 1, 1 - detail::easeRange(.68f, .96f, stage.lid()));
        }
        V neck{0, 0, 1.52f};
        sk.parts[9].attach(neck, sk.parts[0].apply(neck), (assisted ? .36f : -.42f) * (1 - p));
        return;
    }
    if (n.node == Brothers && n.line >= q13_06a) {
        float arm = n.line == q13_06a ? detail::easeRange(.27f, .94f, t) : 1.f;
        if (r == rWai)
            reachTo(0, stage.at(.21f, 1.28f, .13f), 1.f, arm);
        V neck{0, 0, 1.52f};
        sk.parts[9].attach(neck, sk.parts[0].apply(neck), r == rLok ? .15f * arm : -.2f * arm);
        return;
    }
    if (r == rKei && (n.line == q12_04d || n.line == q12_12)) {
        float show = detail::easeRange(.16f, .81f, t);
        auto palm = sk.grip(0, .41f + .23f * show, 1.92f - .45f * show, .86f - .59f * show);
        if (t > .16f) {
            palm.z += .072f * show;
            handProp(palm, .72f - .53f * show, rig::workSlipPoints, rig::workSlipPolys);
        }
        return;
    }
    if (n.node == Stretcher) {
        if (r == rWai) {
            float reach = n.line ? 1.f : detail::easeRange(.29f, .47f, t);
            reachTo(1, stage.handover(), 1, reach);
        } else if (n.line == q13_03) {
            // The clerk's left hand carries his case.
            reachTo(1, stage.at(-.35f, 1.238f, -.066f), 1, stage.snatch());
        }
        return;
    }
    if (n.node == Key && r == rYuan) {
        // The keys are inside the flat. He pats the empty jacket pocket.
        float u = n.line == qA13_02 ? accent : 0;
        sk.grip(1, .42f * u, .77f * u, -1.21f * u);
        V neck{0, 0, 1.52f};
        sk.parts[9].attach(neck, sk.parts[0].apply(neck), -.31f * u, .22f * u);
        return;
    }
    if (n.node == Meals && r == rKin && n.line == q03_01)
        return;
    if (n.node == Meals) {
        bool courier = r == rYuan;
        float h = stage.meal();
        float weight = courier ? 1 - detail::easeRange(.6f, .98f, h) : detail::easeRange(.02f, .4f, h);
        V contact = stage.at((h - .5f) * .59f + (courier ? -.095f : .095f),
                             1.138f + .153f * std::sin(h * pi), -.314f);
        reachTo(courier ? 1 : 0, contact, 1, weight);
        return;
    }
    if ((n.node == Cabin || n.node == Light) && r == rCheung) {
        reachTo(1, stage.receiver(), 1, detail::easeRange(.44f, .59f, t));
        return;
    }
    if (n.underway()) {
        float p = stage.passage();
        if (r == stage.right) {
            for (int hand = 0; hand < 2; hand++)
                reachTo(hand, stage.wheel(hand), 1, 1);
            V neck{0, 0, 1.52f};
            float glance =
                .59f * detail::easeRange(.28f, .49f, p) * (1 - detail::easeRange(.65f, .89f, p));
            sk.parts[9].attach(neck, sk.parts[0].apply(neck), -.08f + .053f * accent, glance);
        } else if (n.node == HaiRun) {
            float dip = detail::easeRange(.12f, .36f, p);
            auto palm = sk.grip(1, .45f - .22f * dip, 1.42f - .42f * dip, .08f);
            handProp(palm, -.17f - .49f * dip, rig::torchPoints, rig::torchPolys);
        } else {
            reachTo(1, stage.at(-.87f, 1.025f, -.31f), 1, .83f);
        }
        return;
    }
    if (r == rWing) {
        // Phase zero is still standing. Keep both hips on the stool even
        // in the reverse shot and let only the upper body answer.
        sk.gesture(w, Move::Sit, 1);
        sk.converse(n.time, t, stage.speaking(r), false);
        sk.grip(0, .34f + .23f * accent, 1.23f, .11f);
        return;
    }
    if (n.node == Wedding && r == rBestman) {
        auto palm = sk.grip(0, .43f, 1.89f, .23f);
        palm.z += .074f;
        handProp(palm, .18f, rig::recorderPoints, rig::recorderPolys);
        return;
    }
    if (n.node == Tail && r == rFung && n.line == q05_01) {
        V frame = sk.parts[9].apply({.113f, .161f, 1.658f});
        float u = detail::easeRange(.04f, .34f, t) * (1 - detail::easeRange(.54f, .94f, t));
        reachTo(1, m.p(frame.x, m.base + frame.z, frame.y), 1, u);
        return;
    }
    if (n.node == Phone && r == rWai) {
        reachTo(0, stage.handset(), 1, n.line ? 1.f : detail::easeRange(.09f, .34f, t));
        if (n.line >= q10_03) {
            float dip = (n.line == q10_10 ? .31f : .16f) * accent;
            V neck{0, 0, 1.52f};
            sk.parts[9].attach(neck, sk.parts[0].apply(neck), -dip, .17f * accent);
        }
        return;
    }
    if (n.node == Tape && stage.playingTape()) {
        V neck{0, 0, 1.52f};
        sk.parts[9].attach(neck, sk.parts[0].apply(neck), -.27f, r == rLing ? -1.14f : .77f);
        return;
    }
    if ((n.node == Soup || n.node == Amend || n.node == Roof) && r == stage.left) {
        auto palm = sk.grip(1, .49f + .32f * accent, 1.93f, -.46f);
        palm.z += .061f;
        handProp(palm, .26f * accent, rig::keychainPoints, rig::keychainPolys);
    } else if (n.node == Toy && r == stage.right) {
        auto palm = sk.grip(0, .66f, 1.56f + .23f * accent, .11f);
        palm.z += .062f;
        handProp(palm, -.1f * accent, rig::toyCabPoints, rig::toyCabPolys);
    } else if (n.node == Crew && r == rTim) {
        auto palm = sk.grip(0, .37f + .27f * accent, 1.86f, .51f);
        palm.z += .052f;
        handProp(palm, .23f, rig::logbookPoints, rig::logbookPolys);
    } else if (n.node == Slippers && r == rTong) {
        auto palm = sk.grip(0, .48f + .4f * accent, 1.65f, .35f);
        handProp(palm, 0, rig::slippersPoints, rig::slippersPolys);
    } else if (n.node == Umbrella && r == rTim) {
        auto grip = sk.grip(0, .31f, 1.09f + .14f * accent, -.32f);
        handProp(grip, -.11f, rig::wetUmbrellaPoints, rig::wetUmbrellaPolys);
    } else if ((n.node == Number || n.node == Amend) && r == rFung) {
        auto grip = sk.grip(0, .58f, 2.10f, .16f);
        handProp(grip, .05f * accent, rig::umbrellaPoints, rig::umbrellaPolys);
    } else if ((r == rWai && (n.node == Egg || n.node == Sorry)) ||
               (n.node == Closing && r == rTong)) {
        auto palm = sk.grip(1, .54f + .56f * accent, 1.49f + .19f * accent, -.33f);
        palm.z += .045f;
        handProp(palm, .035f * accent, rig::mealPoints, rig::mealPolys);
    } else if ((n.node == Twin && r == rYuan) || (n.node == Record && r == rYuan) ||
               (n.node == Radio && r == rKam) || (n.node == Receipt && r == rCheung)) {
        // Keep the dial facing the audience. The dispatch call is on
        // the portable set, not a second handset disconnected from the cafe.
        bool dispatch = n.node == Twin;
        auto palm =
            sk.grip(1, dispatch ? .39f : .34f, dispatch ? 1.69f : 1.63f, dispatch ? -.78f : -.49f);
        palm.z += .093f;
        rig::Pose held;
        held.parts[0].attach({}, palm, .09f, r == stage.left ? -1.34f : 1.48f);
        mesh(m, held, rig::portRadioPoints, rig::portRadioPolys, light(28, 24), 1, false, true);
    } else if ((n.node == Read || n.node == Promise || n.node == Meeting || n.node == Amend ||
                n.node == Serial || n.node == Offer || n.node == Pay) &&
               r == stage.left) {
        auto palm = sk.grip(1, .35f + .12f * accent, 1.69f, -.36f);
        palm.z += .056f;
        handProp(palm, .21f, rig::logbookPoints, rig::logbookPolys);
    } else if (r == rFung && n.node == Visit) {
        // One step back, then the admission. Do not repeat the gesture of
        // adjusting his glasses on every subsequent line.
        if (n.line == qI1_04 || n.line == qI1_06) {
            V neck{0, 0, 1.52f};
            sk.parts[9].attach(neck, sk.parts[0].apply(neck), -.27f * accent, .08f * accent);
        }
    } else if (n.node == Fare && r == rKuen && n.line >= qE1_04 && n.line <= qE1_06) {
        auto palm = sk.grip(0, .54f + .44f * accent, 1.72f, .18f);
        palm.z += .037f;
        handProp(palm, .22f, rig::stubPoints, rig::stubPolys);
    } else if (n.node == Rope && r == rWai) {
        auto palm = sk.grip(1, .49f + .22f * accent, 1.84f, -.36f);
        handProp(palm, .23f * accent, rig::redCordPoints, rig::redCordPolys);
    } else if (r == rTong && (n.beat().set == Cafe || n.beat().set == Stall)) {
        auto palm = sk.grip(0, .21f, 1.56f + .18f * accent, .26f);
        palm.z += .05f;
        handProp(palm, 0, rig::teaPoints, rig::teaPolys);
    }
    if ((n.node == Wing && r == rYuan) || n.node == Below || n.node == Return || n.node == Brothers) {
        float dip = .21f + .09f * accent;
        V neck{0, 0, 1.52f};
        sk.parts[9].attach(neck, sk.parts[0].apply(neck), r == rLok ? .14f : -dip, .04f);
    }
}
void castMember(const Actor &a, shift::Role r) {
    using namespace shift;
    performer = r;
    int style = 4;
    switch (r) {
    case rFung: style = 5; break;
    case rAnotherusher: style = 2; break;
    case rWai: style = 6; break;
    case rLing:
    case rLian:
    case rGirl:
    case rWingsdaughter:
    case rKam:
    case rKuen: style = 1; break;
    case rKei:
    case rHai:
    case rCheung:
    case rWing:
    case rChow: style = 0; break;
    case rTong:
    case rMum:
    case rMrsChan:
    case rMother: style = 3; break;
    case rBing:
    case rLin:
    case rTim:
    case rWhiteshirt: style = 2; break;
    default: break;
    }
    person(a, r == rYuan, style);
}
void stageBus(const Actor &a, bool dark, bool low = false, bool occupiedCab = false) {
    Model m(*this, a);
    if (w.story.showing) {
        m.base = Stage(w).ground;
        m.eyeHeight = cam.eye.y - m.base;
    }
    rig::Pose wheels;
    wheels.car(w, a, false, 0, 0, occupiedCab ? Stage(w).door() : 0);

    if (low)
        mesh(m, wheels, rig::shuttleFarPoints, rig::shuttleFarPolys, 18, 1, true);
    else
        mesh(m, wheels, rig::shuttlePoints, rig::shuttlePolys, 23, 1, true);

    auto plate = [&](float x, float y, float half, float h, Material tile, float u, float v,
                     float du, float dv, float intensity) {
        auto point = [&](float dx, float dy) {
            return cam.transform(m.p(x + dx, m.base + y + dy, tile == BLACK ? -2.032f : -2.045f));
        };
        if (tile == PANEL) {
            // Local coordinates give the plate and lamps stable sample
            // centres when viewed down the full length of the street.
            u -= 192;
            v -= panelHeight;
        }
        MeshVertex vertices[] = {{point(-half, h), u, v, intensity},
                                 {point(half, h), u + du, v, intensity},
                                 {point(half, -h), u + du, v + dv, intensity},
                                 {point(-half, -h), u, v + dv, intensity}};
        Wire clipped[10];
        if (auto count = project.project_polygon(vertices, clipped); count && *count >= 3)
            precise(tile, clipped, *count);
    };
    if (m.ez < -2.05f) {
        plate(0, .646f, .264f, .119f, PANEL, 160.5f, 144.5f, 31, 15, 33);
        for (int i : {-1, 1}) {
            // Both rear clusters share one gasket. The faulty unit retains
            // its lens but has no lit filament or wet reflection.
            plate(i * .648f, .682f, .093f, .133f, BLACK, 2, 2, 12, 16, 9);
            if (!(i > 0 && dark))
                plate(i * .648f, .682f, .081f, .12f, PANEL, 160.5f, 160.5f, 14, 18, 38);
        }
    }
}
template <class Points, class Polys>
void stageProp(const Actor &a, const Points &points, const Polys &faces, float base = 0,
               const rig::Pose &pose = {}) {
    Model m(*this, a);
    m.base += base;
    m.eyeHeight -= base;
    mesh(m, pose, points, faces, light(27, 21), 1);
}
// Each physical set is a collection of authored Blender meshes. Keep
// this table in one place for the opening act and the night shift.
struct Kit {
    std::span<const rig::Point> points;
    std::span<const rig::Poly> faces;
};
#define SET_MESH(name)                                                                                  \
    static constexpr Kit name {                                                                         \
        rig::name##Points, rig::name##Polys                                                             \
    }
struct Sets {
    SET_MESH(casualty);
    SET_MESH(workSlip);
    SET_MESH(portRadio);
    SET_MESH(dockLadder);
    SET_MESH(medicCase);
    SET_MESH(fishTub);
    SET_MESH(foodCarrier);
    SET_MESH(slippers);
    SET_MESH(wheelDeck);
    SET_MESH(mooring);
    SET_MESH(pile);
    SET_MESH(busSign);
    SET_MESH(wardStool);
    SET_MESH(cassetteDeck);
    SET_MESH(redCord);
    SET_MESH(turnstile);
    SET_MESH(teaRoom);
    SET_MESH(tenement);
    SET_MESH(dispatch);
    SET_MESH(sickBay);
    SET_MESH(hawker);
    SET_MESH(backLane);
    SET_MESH(launchDeck);
    SET_MESH(hold);
    SET_MESH(roofline);
    SET_MESH(payphone);
    SET_MESH(receiver);
    SET_MESH(keychain);
    SET_MESH(toyCab);
    SET_MESH(recordDeck);
    SET_MESH(weddingRing);
    SET_MESH(soupBowl);
    SET_MESH(relayBox);
    SET_MESH(lampPost);
    SET_MESH(riceCart);
    SET_MESH(stampPad);
    SET_MESH(fender);
    SET_MESH(towHook);
    SET_MESH(luggage);
    SET_MESH(reelTape);
    SET_MESH(meal);
    SET_MESH(stool);
    SET_MESH(bags);
    SET_MESH(stretcher);
    SET_MESH(tea);
    SET_MESH(logbook);
    SET_MESH(recorder);
};
#undef SET_MESH
void onSet(Actor a, float h, Kit piece, const rig::Pose &pose = {}, float exposure = 0) {
    Model m(*this, a);
    m.base = h;
    m.eyeHeight = cam.eye.y - h;
    mesh(m, pose, piece.points, piece.faces, light(24, 17) + exposure, 1, false, true);

}
// Both moorings, the sea crossing and scripted shots share a single launch.
// The low-detail prefix keeps the entire hull and deck, including the door.
void launch(Actor boat, float height, const rig::Pose &wheel = {}, const rig::Pose &door = {}) {
    const bool wide = cam.distance(boat.pos) > 5.7f;
    Kit hull = Sets::wheelDeck, house = Sets::launchDeck;
    if (wide) {
        hull = {hull.points.first(rig::wheelDeckBodyPoints), hull.faces.first(rig::wheelDeckBodyPolys)};
        house = {house.points.first(rig::launchDeckBodyPoints), house.faces.first(rig::launchDeckBodyPolys)};
    }
    onSet(boat, height, hull, wheel, 2);
    onSet(boat, height, house, door, 2);
}
// Four different responses to the approaching launch, on the two
// stretches of rail either side of the working gangway. Keep the centre clear.
void signalCrew() {
    constexpr Vec rail[]={{14.43f,100.51f},{14.56f,101.34f},{14.52f,103.71f},{14.38f,104.65f}};
    for (int i=0;i<4;++i) {
        Vec p=rail[i];
        if (!cam.visible(p.x,p.z,1.44f,27)) continue;
        float t=view.elapsed*(3.95f-.37f*i)+i*2.43f;
        float wave=std::sin(t), lift=std::cos(t);
        Actor worker{p,-pi/2+.14f*(1.5f-i)+.07f*wave,0};
        Model m(*this,worker);
        m.base=bodyHeight(p);
        m.eyeHeight=cam.eye.y-m.base;
        rig::Pose sk;
        sk.walk(worker,view.elapsed,0,0,0,nullptr,false);
        constexpr rig::P neck{0,0,1.52f};
        sk.parts[9].attach(neck,sk.parts[0].apply(neck),-.24f+.09f*wave,.22f*lift);
        if (i==0 || i==1) {
            const int hand=i==0?0:1;
            const float side=hand?1.f:-1.f;
            auto palm=sk.grip(hand,2.24f+.35f*lift,2.77f+.24f*wave,side*(.68f+.93f*wave));
            sk.grip(1-hand,.47f+.16f*wave,1.46f,.15f*side);
            if (i==1) {
                rig::Pose shirt;
                shirt.parts[0].cr=std::cos(.75f+.74f*lift);
                shirt.parts[0].sr=std::sin(.75f+.74f*lift);
                shirt.parts[0].attach({},palm,.25f*wave,.21f*lift);
                constexpr rig::P crease{.032f,.035f,-.298f};
                shirt.parts[1]=shirt.parts[0];
                shirt.parts[1].attach(crease,shirt.parts[0].apply(crease),.6f*lift,.21f*lift);
                mesh(m,shirt,rig::signalShirtPoints,rig::signalShirtPolys,light(31,26),1,false,true);
            }
        } else {
            // One calls down with cupped hands. The other points out the ramp.
            sk.grip(0,.74f+.18f*wave,2.43f+.18f*lift,.58f);
            sk.grip(1,i==2?1.31f+.23f*lift:.76f,i==2?1.19f+.26f*lift:2.51f,-.59f+.18f*wave);
        }
        mesh(m,sk,rig::distantPoints,rig::distantPolys,light(29,23),1+i);
    }
}
void passengers(Actor boat, int aboard) {
    rig::Pose seated;
    constexpr rig::P neck{0,.092f,1.147f};
    for (int i=0;i<aboard;++i) {
        auto pos=Pose(boat)((i-.5f*(aboard-1))*.69f,.16f,-2.61f);
        Actor guest{{pos.x,pos.z},boat.yaw,0};
        Model m(*this,guest);
        m.base=.16f;
        m.eyeHeight=cam.eye.y-m.base;
        float t=view.elapsed*(1.44f+i*.12f)+i*2.54f, sway=std::sin(t);
        seated.parts[9].attach(neck,neck,-.065f+.11f*sway,.42f*sway);
        for (int j=0;j<2;++j) {
            rig::P shoulder{j?.218f:-.218f,.057f,1.091f};
            float raise=i==0 && j==0 ? 1.68f+.37f*std::sin(t*2.52f) : .12f+.13f*sway;
            seated.parts[7+j].attach(shoulder,shoulder,raise,j?-.12f:.12f);
        }
        mesh(m,seated,rig::benchGuestPoints,rig::benchGuestPolys,light(26,21),1+i%5);
    }
}
// The freighter has one hinged lid both before and after the rescue. Other fixtures
// are shared with exploration, so cuts preserve the actual street and room.
void fixtures(const Stage *shot = nullptr) {
    using namespace shift;
    auto place = [&](Node id, Kit kit, float range) {
        auto at = location(id);
        if (shot && detail::distanceSq(shot->origin.pos, at.pos) < .01f)
            return;
        // Permanent takeaway furniture shares the same world transform as
        // the Twin/Umbrella shots. The four-metre trigger applies only to
        // temporary props. Cull the cabinets from behind the exterior wall.
        if (id == Twin && cam.eye.x < detail::shops[0].front()-.12f)
            return;
        if (!shot && !view.film.playing() && id != Upper && id != Twin &&
            detail::distanceSq(at.pos, w.player.pos) > sq(4.f) && !w.completed())
            return;
        if (cam.visible(at.pos.x, at.pos.z, 3, range) && (id == Upper || id == Twin || f.bytes_used() < 30000))
            onSet(at, bodyHeight(at.pos), kit, {}, 2);
    };
    if (w.awaitingRescue()) signalCrew();
    if (!shot || (!w.story.underway() && w.story.beat().set!=Boat && w.story.node!=Launch)) {
        Actor boat=w.workboat();
        if (shot && shot->hold()) boat={seaBerth,0,0};
        if (w.sailing || cam.visible(boat.pos.x, boat.pos.z, 5.8f, 26)) {
            launch(boat, .16f);
            if (int count=w.rescuedAboard()) passengers(boat,count);
        }
    }
    place(Upper, Sets::hold, 22);
    place(Twin, Sets::teaRoom, 20);
    place(Serial, Sets::dispatch, 9);
    place(Meals, Sets::backLane, 10);
    place(Daughter, Sets::sickBay, 12);
    place(Stools, Sets::hawker, 10);
    place(Accounts, Sets::hawker, 10);
    place(Egg, Sets::hawker, 10);
    place(Roof, Sets::roofline, 8);
    place(Offer, Sets::dispatch, 9);
    place(Key, w.story.node == Soup || w.story.node == Order ? Sets::tenement : Sets::backLane, 9);
}
void setDress(const Stage &st) {
    using namespace shift;
    const auto &n = w.story;
    auto prop = [&](Kit kit, float x, float z, float h = 0, float yaw = 0, const rig::Pose &pose = {}) {
        onSet(st.local(x, z, yaw), st.ground + h, kit, pose, 3);
    };
    rig::Pose motion;
    Kit set{};
    switch (n.beat().set) {
    case Home:
        set = n.node == Roof ? Sets::roofline : n.node == Key ? Sets::backLane : Sets::tenement;
        break;
    case Cafe:
        if (!st.bus && detail::shopAt(st.origin.pos)<0) set = Sets::teaRoom;
        break;
    case Clinic: set = Sets::sickBay; break;
    case Office: set = Sets::dispatch; break;
    case Depot: if (n.node == Offer || n.node == Record) set = Sets::dispatch; break;
    case Lane: if (n.node == Meals) set = Sets::backLane; break;
    case Stall: set = Sets::hawker; break;
    case Boat: break;
    case Deck: set = Sets::hold; break;
    case Bus:
    case Quay: break;
    }
    if (n.underway()) {
        auto &wheel = motion.parts[1];
        wheel.cr = std::cos(st.steering());
        wheel.sr = std::sin(st.steering());
        V axle{.90f, 2.54f, 1.115f};
        wheel.attach(axle, axle, 0);
        launch(st.origin, st.ground, motion);
        if (n.node == KamRun) {
            prop(Sets::mooring, -.97f, -.59f);
            prop(Sets::fender, 1.72f, .455f);
        } else
            prop(Sets::mooring, 1.35f, .73f);
        return;
    }
    if (n.node == Launch && n.beat().set != Boat)
        launch(st.origin, st.ground);
    if (st.hold())
        motion.parts[1].attach({.73f, 1.026f, .074f}, {.73f, 1.026f, .074f}, -1.76f * st.lid());
    else if (n.node == Meals)
        motion.parts[1].attach({},
                               {-1.418f * (!n.line            ? 0
                                           : n.line == q03_01 ? detail::easeRange(.19f, .49f, st.t)
                                                              : 1),
                                0, 0},
                               0);
    else if (n.node == Roof)
        motion.parts[1].attach({0, 1.69f, 2.76f}, {0, 1.69f, 2.76f},
                               .14f * std::sin(view.elapsed * 2.6f));
    if (!set.points.empty())
        onSet(st.origin, st.ground, set, motion, 2);
    if (st.inCab()) {
        auto bus=st.minibus();
        V eye=cam.eye;
        bool inside=detail::distanceSq({eye.x,eye.z},bus.pos)<4.1f;
        // The full instrument cluster is only visible looking in through a
        // door or from the seats. Reserve the wide angle budget for the road.
        if (inside || detail::distanceSq({eye.x,eye.z},bus.pos)<6.25f)
            cabin(bus,CarType::Shuttle,inside,st.seatSlide(),0,0);
        stageBus(bus,false,false,true);
        return;
    }
    if (st.bus) {
        bool pass = n.node == Twin || n.node == Follow;
        if (pass)
            prop(Sets::busSign, n.node == Twin ? 1.95f : -2.32f, 9.12f);
        else if (n.node == Tail)
            prop(Sets::busSign, -1.54f, 3.08f);
        stageBus(st.minibus(), pass || n.node == Tail || n.node == Match,
                 !st.cutaway && f.bytes_used() > 27700);
        if (n.node == Match)
            stageBus(st.minibus(true), false, true);
        if (n.node == Tow || n.node == Match)
            prop(Sets::towHook, 0, 1.18f);
        return;
    }
    if (st.hold()) {
        rig::Pose bags;
        for (int j = 0; j < 6; j++) {
            V anchor{(j - 2.5f) * .56f, 0, 2.12f};
            bags.parts[j + 1].attach(anchor, anchor, .14f * std::sin(2.9f * view.elapsed + j * .34f));
        }
        prop(Sets::bags, 0, 1.92f, 0, 0, bags);
    } else if (n.beat().set == Boat) {
        rig::Pose hatch;
        float travel = n.node == Cabin || n.node == Light ? detail::easeRange(.04f, .55f, st.t) : 0;
        float tap = std::sin(6 * pi * std::min(1.f, n.time / .94f));
        hatch.parts[1].attach({}, {1.341f * travel, n.node == Knock ? .036f * tap : 0, 0}, 0);
        launch(st.origin, st.ground, {}, hatch);
        auto radio = st.receiver();
        prop(Sets::fender, -.715f, .93f);
        onSet({{radio.x, radio.z}, st.origin.yaw - .36f * st.pickup(), 0}, radio.y, Sets::portRadio, {},
              3);
    }
    if (n.node == Meals) {
        float h = st.meal();
        prop(Sets::foodCarrier, (h - .5f) * .59f, -.314f, 1.186f + .153f * std::sin(h * pi));
    }
    if (n.beat().set == Cafe && detail::shopAt(st.origin.pos)==0) {
        bool call = n.node == Phone;
        prop(Sets::payphone, .85f, 1.176f, 1.026f);
        if (call) {
            auto point = st.handset();
            rig::Pose held;
            float u = st.answer();
            held.parts[0].attach({}, {}, 1.31f * u);
            onSet({{point.x, point.z}, st.origin.yaw + pi * .5f - 3.45f * u, 0}, point.y,
                  Sets::receiver, held, 4);
            // A gravity bow below the receiver. Clip and depth-test every
            // segment against the caller and the edge of the counter.
            V base = st.at(.937f, 1.112f, 1.075f), prev = base;
            for (int j = 1; j <= 9; j++) {
                float f = j / 9.f;
                V next = {base.x + (point.x - base.x) * f,
                          base.y + (point.y - base.y - .087f) * f -
                              4 * f * (1 - f) * (.27f + .14f * u),
                          base.z + (point.z - base.z) * f};
                V a = cam.transform(prev), b = cam.transform(next);
                float x = b.x - a.x, y = b.y - a.y;
                float k = .0055f / std::max(.002f, std::sqrt(x * x + y * y));
                V h = {-y * k, x * k, 0};
                MeshVertex cable[] = {{{a.x - h.x, a.y - h.y, a.z}, 1, 1, 8},
                                      {{a.x + h.x, a.y + h.y, a.z}, 5, 1, 8},
                                      {{b.x + h.x, b.y + h.y, b.z}, 5, 7, 8},
                                      {{b.x - h.x, b.y - h.y, b.z}, 1, 7, 8}};
                Wire clip[10];
                if (auto count = project.project_polygon(cable, clip); count && *count >= 3)
                    precise(BLACK, clip, *count);
                prev = next;
            }
        } else
            prop(Sets::receiver, .85f, 1.176f, 1.29f, pi * .5f);
        if (n.node == Table || n.node == Closing) {
            for (int i = 0; i < 6; i++)
                prop(Sets::foodCarrier, -1.36f + .309f * (i % 3), 1.24f + .245f * (i / 3), 1.035f);
        } else
            prop(Sets::logbook, -.88f, 1.31f, 1.035f);
        if (n.node == Meeting || n.node == Table || n.node == Umbrella)
            prop(Sets::stool, -1.66f, .38f);
    }
    if (n.beat().set == Office) {
        prop(Sets::reelTape, .11f, 1.13f, .962f);
        if (n.node == shift::Vinyl) {
            rig::Pose disc;
            disc.parts[1].attach({}, {}, 0, view.elapsed * 3.491f);
            prop(Sets::recordDeck, .715f, 1.263f, .96f, 0, disc);
        } else if (n.node == Tape || n.node == Correct || n.node == Broadcast) {
            rig::Pose deck;
            float playing = st.playingTape() ? view.elapsed : 0;
            for (int i = 0; i < 2; ++i) {
                V hub{i ? .073f : -.073f, -.126f, .161f};
                auto &reel = deck.parts[i + 1];
                reel.cr = std::cos(playing * 5.4f);
                reel.sr = std::sin(playing * 5.4f);
                reel.attach(hub, hub, 0);
            }
            deck.parts[3].attach({}, {0, 0, st.playingTape() ? -.010f : 0.f}, 0);
            prop(Sets::cassetteDeck, .61f, 1.139f, .962f, 0, deck);
        } else
            prop(Sets::recorder, .78f, 1.18f, 1.009f);
    }
    switch (n.node) {
    case Wing: prop(Sets::stool, .68f, .026f); break;
    case Daughter: prop(Sets::wardStool, -1.42f, .19f); break;
    case Visit: prop(Sets::wardStool, .59f, .13f); break;
    case Stretcher: {
        float x = st.cartX();
        auto sheet = st.handover();
        rig::Pose fold;
        fold.parts[0].attach({}, {}, .08f + .44f * st.paper() + .25f * st.liftArm() * (1 - st.paper()),
                             .2f - .61f * st.paper());
        onSet({{sheet.x, sheet.z}, st.origin.yaw, 0}, sheet.y + .043f, Sets::workSlip, fold, 4);
        rig::Pose breath;
        breath.parts[1].attach({}, {0, 0, .012f * std::sin(view.elapsed * 2.1f)}, 0);
        V elbow{-.312f, -.219f, 1.034f};
        breath.parts[2].attach(elbow, elbow, st.liftArm());
        prop(Sets::stretcher, x, 1.077f);
        prop(Sets::casualty, x, 1.077f, 0, 0, breath);
        prop(Sets::medicCase, -1.63f, .25f);
        break;
    }
    case Slippers:
    case Brothers: prop(Sets::medicCase, -1.63f, .25f); break;
    case Ashore: prop(Sets::stretcher, -1.62f, 1.83f, 0, .48f); break;
    case Soup:
    case Order:
        if (n.node == Order)
            prop(Sets::logbook, -.33f, 1.137f, .98f);
        prop(Sets::soupBowl, .09f, 1.128f, .964f);
        prop(Sets::tea, -.51f, 1.21f, 1.043f);
        break;
    case Egg:
    case Sorry:
    case Stools:
        prop(Sets::stool, 1.41f, .033f);
        prop(Sets::foodCarrier, .1f, 1.164f, 1.014f);
        break;
    case Accounts:
    case Pay:
    case Seal: {
        prop(Sets::stampPad, 0, 1.164f, .968f);
        if (n.node == Seal)
            prop(Sets::soupBowl, -.35f, 1.21f, .969f);
        break;
    }
    case Fish:
    case Dinner:
        prop(Sets::riceCart, -1.72f, .021f);
        prop(Sets::fishTub, -1.23f, -.78f);
        break;
    case Light:
    case Lamp: {
        if (n.node == Lamp)
            break; // The live breaker is bolted to the east leg of the 03 gantry.
        float on = detail::easeRange(.22f, .42f, st.t);
        rig::Pose lever;
        lever.parts[1].attach({.112f, -.247f, .337f}, {.112f, -.247f, .337f}, .56f - 1.12f * on);
        prop(Sets::lampPost, 1.34f, .84f);
        prop(Sets::fender, .76f, 1.03f);
        prop(Sets::relayBox, .76f, 1.03f, .659f, 0, lever);
        break;
    }
    case Radio:
    case Receipt:
    case Crew:
        prop(Sets::fender, -1.57f, .43f);
        if (n.node == Crew)
            prop(Sets::logbook, -1.57f, .438f, .708f);
        break;
    case Wedding:
    case Rope:
        prop(Sets::weddingRing, .1f, 2.65f, 1.085f + .022f * std::sin(view.elapsed * 2.7f));
        break;
    case Offer:
        prop(Sets::fender, -1.32f, .79f);
        prop(Sets::logbook, -1.32f, .79f, .724f);
        break;
    default: break;
    }
}
void rain() {
    const int level = w.story.weather();
    if (!level || weather::dryView(w, {cam.eye.x, cam.eye.z}, cam.eye.y, view.driverView(w)))
        return;
    const int scale = view.scale;
    const unsigned limit = w.story.showing ? 40400 : 43900;
    if (f.bytes_used() >= limit)
        return;
    // Small, depth-tested rings are anchored to the pavement, not the lens.
    // The same droplet expands and fades at a fixed point for its whole life.
    if (view.graphics.particles && level > 1 && cam.eye.y > .35f &&
        !(w.story.showing && (Stage(w).hold() || w.story.underway()))) {
        int cellX = int(std::floor(cam.eye.x + cam.s * 2.5f)),
            cellZ = int(std::floor(cam.eye.z + cam.c * 2.5f));
        for (int i = 0; i < level * 3 && f.bytes_used() + 128 < limit; i++) {
            int X = cellX + i % 3 - 1, Z = cellZ + i / 3 - 1;
            unsigned seed = unsigned(X) * 73856093u ^ unsigned(Z) * 19349663u;
            float time = view.elapsed * 1.74f + (seed & 255) / 256.f;
            seed = (seed + unsigned(time)) * 2654435761u;
            float u = time - int(time), radius = .028f + .165f * u;
            float x = X + .1f + ((seed >> 8) & 255) * .0031f,
                  z = Z + .1f + ((seed >> 19) & 255) * .0031f;
            if (z > 56 && (z > 69 || x < -24 || x > -8))
                continue;
            float y = terrain(x, z) + .048f;
            if (weather::fixedCover({x, z}, y) || (z > 63 && launchFloor({x,z},w.berth())))
                continue;
            auto p = [&](float a, float b) {
                return cam.transform({x + a * radius, y, z + b * radius});
            };
            float l = 32 - 21 * u;
            MeshVertex quad[] = {{p(-1, -1), 129, 129, l},
                                 {p(1, -1), 191, 129, l},
                                 {p(1, 1), 191, 191, l},
                                 {p(-1, 1), 129, 191, l}};
            Wire out[10];
            if (auto count = project.project_polygon(quad, out); count && *count >= 3)
                precise(DISTANT, out, *count,
                        {.transparent_index0 = true, .lit_palette = true, .blend_75 = true});
        }
    }
    const float gust = .20f + .13f * std::sin(view.elapsed * .85f);
    // Keep the storm legible for story beats even without spray and rings.
    const int streaks = (view.graphics.particles ? (scale == 1 ? 11 : 18) : 5) * level;
    for (int i = 0; i < streaks && f.bytes_used() + 32 < limit; i++) {
        const bool near = i % 4 == 0;
        float cycle = view.elapsed * (near ? 1.93f : 1.18f) + .61803f * i;
        int k = int(cycle);
        float u = cycle - k;
        float q = i * .75488f + .217f * k;
        float x = (q - std::floor(q)) * (width + height * .36f) - u * gust * height;
        float y = u * (height + 12) - 6;
        float length = (near ? 5.5f : 2.5f) * scale + .46f * level;
        if (x < 5 || x >= width - 2 || y < 0 || y + length >= height)
            continue;
        if (w.story.showing && (y > height * .77f || y < height * .12f))
            continue;
        // Reject streaks inside the next bay when looking in from the street.
        float depth = near ? .78f : 3.2f;
        float dx = (x - width * .5f) * depth / focal;
        float dy = (height * .5f - y) * depth / focal;
        float dz = depth * cam.cp + dy * cam.sp;
        Vec drop{cam.eye.x + dx * cam.c + dz * cam.s, cam.eye.z - dx * cam.s + dz * cam.c};
        if (weather::fixedCover(drop, cam.eye.y + dy * cam.cp - depth * cam.sp))
            continue;
        int16_t ax = int(x * 16), ay = int(y * 16), bx = int((x - gust * length) * 16),
                by = int((y + length) * 16);
        int16_t span = near ? 17 : 12;
        f.quad({ax, ay, int16_t(ax + span), ay, int16_t(bx + span), by, bx, by},
               {uint16_t(near    ? 0x8595
                         : night ? 0x432d
                                 : 0x6c51)});
    }
}
// The opening chapter keeps its harbour establishing shots and street
// stunts. Dialogue sets face the same side of the line as the camera.
void orderly(const Stage &stage, float x, bool departing) {
        // The attendant and both hands move with the push bar, including
        // during the shot of Tim reaching across Wai.

        auto aide = stage.local(x + 1.395f, 1.077f, -pi * .5f);
        aide.gait = (2.01f - x) * 5.4f;
        aide.stride = .82f * std::min(1.f, std::abs(x - .35f) * 3) * detail::easeRange(-13.7f,-13.12f,x);
        Model m(*this, aide);
        m.base = stage.ground;
        m.eyeHeight = cam.eye.y - m.base;
        rig::Pose sk;
        sk.walk(aide, view.elapsed, .15f, 0, 0, nullptr, false);
        for (int hand = 0; hand < 2; hand++)
            sk.grip(hand, .06f, .99f, hand ? -.14f : .14f);
        performer = shift::rWhiteshirt;
        mesh(m, sk, rig::distantPoints, rig::distantPolys, light(29, 24), 3);
        if (departing) {
            onSet(stage.local(x,1.077f),stage.ground,Sets::stretcher,{},2);
            onSet(stage.local(x,1.077f),stage.ground,Sets::casualty,{},2);
        }
        shadow(aide, false);
    }

void evacuation() {
    if (w.stretcherTime<0 || f.bytes_used()>23500) return;
    float x=-4.75f-std::min(8.95f,w.stretcherTime*1.38f);
    if (!cam.visible(-15+x,47.077f,2.6f,20)) return;
    shift::Night shot;
    shot.enter(shift::Stretcher,true);
    Stage stage(w,shot);
    orderly(stage,x,true);
}
void streetCars(const Stage *stage) {
    for (int i=-1;i<fleetCount && f.bytes_used()<23600;++i) {
        const auto &a=i<0 ? w.car : w.traffic[i];
        if (stage && stage->bus && detail::distanceSq(stage->minibus().pos,a.pos)<4)
            continue;
        if (cam.distance(a.pos)<2.22f || !cam.visible(a.pos.x,a.pos.z,2.4f,20)) continue;
        vehicle(a,i+1);
    }
}
void filmNight() {
    Stage stage(w);
    auto a = stage.actor(false), b = stage.actor(true);
    bool behindDoor = stage.waitingKin() || w.story.node == shift::Key;
    if (!stage.cutaway) {
        if (w.story.node != shift::Order)
            castMember(a, stage.left);
        if (!behindDoor)
            castMember(b, stage.right);
    }
    if (w.story.node == shift::Cabin || w.story.node == shift::Light) {
        auto skipper = stage.skipper();
        castMember(skipper, shift::rCheung);
        if (stage.exitWalk() > .48f)
            shadow(skipper, false);
    }
    if (w.story.node == shift::Stretcher)
        orderly(stage,stage.cartX(),false);
    else
        evacuation();
    // Lok stays where he stepped aside while the helper goes back for Kei.
    if (stage.rescue() && w.story.withKei()) {
        auto witness = stage.local(-1.037f, 1.226f, pi * 1.5f - .29f - 2.3f);
        Model m(*this, witness);
        m.base = stage.ground;
        m.eyeHeight = cam.eye.y - m.base;
        rig::Pose sk;
        sk.walk(witness, view.elapsed, 0, 0, 0, nullptr, false);
        performer = shift::rLok;
        mesh(m, sk, rig::distantPoints, rig::distantPolys, light(25, 18), 5);
        shadow(witness, false);
    }
    setDress(stage);
    streetCars(&stage);
    fixtures(&stage);
    city();
    if (!stage.cutaway) {
        if (w.story.node != shift::Order && (!stage.inCab() || stage.boarding()<.54f))
            shadow(a, false, true);
        if ((!stage.rescue() || stage.pull() > .95f) && !behindDoor &&
            (w.story.node != shift::Fare || stage.stepOut()>.55f))
            shadow(b, false);
    }
    atmosphere();
    rain();
}
