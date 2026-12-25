if (argc>2 && std::strcmp(argv[2],"selector")==0) {
    using namespace tide;
    using namespace rehearsal;
    bool seen[shift::Count]{};
    for (int i=0;i<clipCount;++i) {
        v={};
        v.preview=true;
        v.scale=2;
        v.touch=true;
        int id=entry(i);
        assert(!title(id,false).empty() && !title(id,true).empty());
        begin(w,v.film,id);
        if (id<shift::Count) {
            seen[id]=true;
            assert(w.story.node==id && w.story.showing);
            if (w.coachTrip()) assert(w.ridingCoach());
        } else if (id>=First) assert(v.film.playing());
        else if (id==BoardWalk) assert(w.atSea() && w.awaitingRescue());
        else assert(w.sailing<0 && w.rescuedAboard()==(id==FourBack?4:id==SixBack?6:2));
        char name[48];
        std::snprintf(name,sizeof name,"pick-%02d.png",i);
        draw(name);
    }
    for (int i=0;i<shift::Count;++i) assert(i==shift::Free || seen[i]);
    w={};
    v={};
    v.paused=true;
    v.scale=2;
    for (bool en:{false,true}) {
        v.english=en;
        v.touch=!en;
        draw(en?"pause-en.png":"pause-zh.png");
        for(int i=0;i<clipCount;i+=rows) {
            v.clip=i;
            char name[48];
            std::snprintf(name,sizeof name,"menu-%d-%02d.png",en,i/rows);
            draw(name);
        }
        v.clip=-1;
        auto &m=v.saves;
        m.selected=0;
        m.slots[0]={lastChapter,1,shift::HaiRun};
        m.slots[1]={3,0,shift::Free};
        for(bool load:{false,true}) {
            m.load=load;
            for(auto state:{SaveMenu::Browse,SaveMenu::Writing,SaveMenu::Failed,SaveMenu::Written,SaveMenu::Confirm}) {
                m.state=state;
                char name[48];
                std::snprintf(name,sizeof name,"slot-%d-%d-%d.png",en,load,int(state));
                draw(name);
            }
        }
        m={};
    }
    std::printf("Checked %d story entries and both languages, peak %u bytes\n",clipCount,peak);
    return 0;
}
const bool reviewReel = argc > 2 && std::strcmp(argv[2], "review-reel") == 0;
const bool returnReel = argc > 2 && std::strcmp(argv[2], "storm-return") == 0;
const bool stormReel = returnReel || (argc > 2 && std::strcmp(argv[2], "storm-reel") == 0);
if (reviewReel || stormReel || (argc > 2 && std::strcmp(argv[2], "night-reel") == 0)) {
    using namespace tide::shift;
    auto *movie = std::fopen("playback.rgb565", "wb"), *events = std::fopen("events.tsv", "w");
    assert(movie && events);
    tide::SoundEvents sound;
    unsigned frame = 0;
    auto cue = [&](tide::Cue id, int track, int db, bool loop) {
        std::fprintf(events, "%u %s %d %d %d\n", frame, id == tide::Silence ? "stop" : tide::sounds[id],
                     track, db, int(loop));
    };
    w.chapter = tide::lastChapter;
    w.ending = 1;
    v.touch = true;
    auto record = [&]() {
        draw();
        sound.update(w, false, false, cue);
        assert(std::fwrite(color, sizeof(color), 1, movie) == 1);
        ++frame;
        v.elapsed += 1 / 30.f;
    };
    auto sequence = [&](Node node, int from = -1, int to = -1, bool decision = false) {
        auto &n = w.story;
        if (stormReel && node != Upper) {
            // Only elide player travel. Keep the actual choice, route flags,
            // reward and transitions, including the trigger at the pier.
            assert(n.node == node);
            if (!n.showing) {
                w.player.pos = {n.beat().x, n.beat().z};
                w.step({.action = true}, .02f);
                assert(n.showing && n.node == node);
            }
        } else {
            n.enter(node, true);
            w.player.pos = {n.beat().x, n.beat().z};
            w.setTime(n.beat().minute);
        }
        if (from >= 0)
            n.line = from;
        else if (!stormReel && !reviewReel && !n.lead().zh.empty())
            n.line = n.beat().first;
        if (node == Horn) {
            w.horn = .15f;
            w.hornEcho = .32f;
        }
        std::printf("frame %u scene %u\n", frame, unsigned(node));
        while (n.showing && n.node == node && !n.picking && (to < 0 || n.line <= to)) {
            record();
            w.nightTick(1 / 30.f, false, false, 0);
        }
        if (decision && n.picking) {
            for (int i = 0; i < 57; i++) {
                w.nightTick(1 / 30.f, false, false, i == 27 && !returnReel ? 1 : 0);
                record();
            }
            if (stormReel)
                w.nightTick(1 / 30.f, true, false, 0);
        }
    };
    if (reviewReel) {
        sequence(Key);
        sequence(Horn);
        sequence(Twin);
        sequence(Follow);
        sequence(Tail, -1, q05_01);
        w.story.flags = Checked;
        w.horn = .15f;
        w.hornEcho = .32f;
        w.testHorn = 1.49f;
        sequence(Match);
        sequence(Umbrella, q04_01, q04_03);
        sequence(Visit, qI1_01, qI1_04);
        sequence(Tape, qI2_01, qI2_03);
        sequence(Phone, -1, q10_04);
        for (int choice = 0; choice < 3; ++choice) {
            w.story.flags = Waited;
            w.story.enter(Launch, true);
            w.nightTick(6.f, false, false, 0);
            w.nightTick(.02f, true, false, choice);
            assert(w.story.underway() && w.story.node == HaiRun + choice);
            sequence(w.story.node);
            assert(w.story.node == Upper && !w.story.showing);
        }
        std::printf("%u review frames; peak %u bytes\n", frame, peak);
        std::fclose(movie);
        std::fclose(events);
        return 0;
    }
    if (!stormReel) {
        sequence(Shift);
        sequence(Horn);
        sequence(Twin, -1, -1, true);
        sequence(Wing, q02_01, q02_03);
        sequence(Meals);
        sequence(Umbrella, q04_01, q04_02);
        sequence(Egg);
        sequence(Knock, -1, -1, true);
    }
    sequence(Upper, -1, -1, true);
    if (returnReel) {
        sequence(Ashore);
        sequence(Return);
    } else {
        sequence(Below);
    }
    if (stormReel) {
        assert(w.story.has(Stayed) == !returnReel && w.story.saved() == 6);
        sequence(Stretcher);
        sequence(Brothers);
        sequence(Slippers);
    } else
        sequence(Stretcher, q13_01, q13_02);
    std::printf("%u frames; peak %u bytes\n", frame, peak);
    std::fclose(movie);
    std::fclose(events);
    return 0;
}
// Sample each line in all languages with the real guest command encoder and
// host raster. Optionally capture representative shots and a 30fps preview.
if (argc > 2 && std::strcmp(argv[2], "night") == 0) {
    using namespace tide::shift;
    w.chapter = tide::lastChapter;
    w.ending = 1;
    for (int mode = 0; mode < 3; mode++) {
        w.mandarin = mode == 1;
        v.english = mode == 2;
        for (int id = 0; id < Count; id++) {
            if (id == Free)
                continue;
            w.story.flags = Waited | Ling | Wages | Kin;
            w.story.enter(Node(id), true);
            w.setTime(w.story.beat().minute);
            auto &n = w.story;
            if (!n.line && !n.lead().zh.empty()) {
                for (int k = 0; k <= 10; k++) {
                    n.time = n.duration() * k * .1f;
                    char file[64];
                    std::snprintf(file, sizeof(file), "lead-%02d-%02d.png", id, k);
                    draw(mode == 0 ? file : nullptr);
                }
            }
            for (n.line = n.beat().first; n.line <= n.beat().last; n.line++) {
                v.elapsed = n.line * 2.07f + .52f;
                n.time = .43f * n.duration();
                char name[80];
                std::snprintf(name, sizeof(name), "shot-%02d-%03d.png", id, n.line);
                draw(mode == 0 ? name : nullptr);
                // Splitting the first lift into opening, grasp and foot plants
                // catches clipping that a single midpoint cannot show.
                if (mode == 0 &&
                    (n.firstLift() || n.secondLift() || n.node == Cabin || n.node == Light ||
                     n.node == Meals || n.line == q12_04a || n.line == q12_09 || n.line == q13_03 ||
                     n.line == qE1_07 || n.node == Upper || n.node == Phone || n.node == Twin ||
                     n.node == Tail || n.node == Match || n.node == Follow || n.underway())) {
                    for (int frame = 0; frame <= 30; frame++) {
                        n.time = n.duration() * (frame / 30.f);
                        v.elapsed += 1 / 30.f;
                        std::snprintf(name, sizeof(name), "motion-%02d-%03d-%02d.png", id, n.line,
                                      frame);
                        draw(frame % 3 == 0 ? name : nullptr);
                    }
                }
            }
            n.line = n.beat().last;
            if (n.choices()) {
                n.picking = true;
                draw();
            }
        }
    }
    // Worst cases include rotated phones, circular dials and all choice rows.
    static uint16_t pixels[512 * 512], z[512 * 512];
    for (int scale : {1, 2})
        for (int format : {0, 1, 2, 3, 4}) {
            v.scale = scale;
            v.touch = true;
            int sizes[][2] = {{320, 240}, {480, 480}, {240, 320}, {720, 1280}, {854, 480}};
            v.viewport = tide::Viewport::fit(sizes[format][0], sizes[format][1], scale, format == 1);
            target = {pixels,
                      z,
                      uint16_t(v.width()),
                      uint16_t(v.width()),
                      uint16_t(v.width()),
                      uint16_t(v.height()),
                      0,
                      PXA_RASTER_SCRATCH_DEPTH16};
            v.paused = v.preview = true;
            for (int i = 0; i < tide::clipCount; i++) {
                v.clip = i;
                draw();
            }
            v.clip = -1;
            v.paused = v.preview = false;
            for (int id = 0; id < Count; id++) {
                if (id == Free)
                    continue;
                auto &n = w.story;
                n.enter(Node(id), true);
                w.setTime(n.beat().minute);
                if (!n.line && !n.lead().zh.empty())
                    draw();
                for (int line = n.beat().first; line <= n.beat().last; line++) {
                    n.line = line;
                    for (float t : {.035f, .55f, .96f}) {
                        n.time = n.duration() * t;
                        v.elapsed += .213f;
                        draw();
                    }
                }
                if (n.choices()) {
                    n.picking = true;
                    draw();
                }
                if (n.beat().travel) {
                    n.showing = false;
                    w.player.pos = {n.beat().x, n.beat().z - 1};
                    draw();
                }
            }
        }
    std::printf("Night shoot passed, peak %u bytes\n", peak);
    return 0;
}
