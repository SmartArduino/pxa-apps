// HUD design coordinates stay isotropic on wide, portrait and round screens.
void stamp(Frame &f, chart::Stamp glyph, float x, float y, int size) {
    // Keep the enamel plate and brass glyph on the same pixel centre.
    static constexpr uint16_t tints[] = {
        paper,gold,0xa6ff,0x9e3c,0xfaa8,gold,gold,paper,
        0xa6ff,mint,0xa6ff,mint,gold,paper,paper,gold};
    static_assert(std::size(tints)==std::size(chartMask));
    const auto d=len(size);
    const auto plate=HudCell::badge(HudCell::backing,size);
    const auto mark=HudCell::badge(int(glyph),size);
    const auto src=hudPixels(size,space.unit,plate.size);
    Sprite s{int16_t(std::round(ox+x*space.unit-d*.5f)),
             int16_t(std::round(oy+y*space.unit-d*.5f)),d,d,
             uint16_t(plate.x),uint16_t(plate.y),src,src};
    f.sprites({NOTICE},{&s,1},{.solid_color=true,.texel_alpha=true,.color={0x0062}});
    s.source_x=mark.x;
    s.source_y=mark.y;
    f.sprites({NOTICE},{&s,1},{.solid_color=true,.texel_alpha=true,.color={tints[glyph]}});
}
void arrow(Frame &f, float x, float y, float angle, float size, uint16_t color) {
    // Independent slots: the route arrow and player can occur in one list.
    if (renderer && renderer->supports(pxa::game::RenderCapability::region_upload)) {
        using Upload=pxa::game::Upload;
        const int slot=size<2.35f ? 1 : 0;
        const uint16_t d=hudPixels(size>3 ? 12 : 10,space.unit,24);
        int q=int(std::round(angle*256/(2*detail::pi))) & 255;
        int key=q+(int(size*100+.5f)<<8)+(d<<18);
        int v=bearingY+slot*24;
        if (bearingCache[slot]!=key) {
            static std::byte scratch[Upload::header_bytes+2*24*24];
            auto payload=std::span(scratch).subspan(Upload::header_bytes,2*d*d);
            harbour3d::BearingArrow::bake(reinterpret_cast<uint8_t*>(payload.data()),d,
                q*(2*detail::pi/256.f),size*space.unit,std::max(.78f,space.unit*.67f));
            bearingCache[slot]=Upload(*renderer,scratch).update_region({MAP},chipU,v,2*d,d,payload) ? key : -1;
        }
        if (bearingCache[slot]==key) {
            Sprite mark{int16_t(std::round(ox+x*space.unit-d*.5f)),
                        int16_t(std::round(oy+y*space.unit-d*.5f)),d,d,chipU,uint16_t(v),d,d};
            f.sprites({MAP},{&mark,1},{.solid_color=true,.texel_alpha=true,.color={0x0022}});
            mark.source_x+=d;
            f.sprites({MAP},{&mark,1},{.solid_color=true,.texel_alpha=true,.color={color}});
            return;
        }
    }
    float c = std::cos(angle) * space.unit * 16, s = std::sin(angle) * space.unit * 16;
    auto point = [&](float a, float b) {
        return std::array<int16_t, 2>{int16_t(std::round((ox + x * space.unit) * 16 + c * a + s * b)),
                                      int16_t(std::round((oy + y * space.unit) * 16 + s * a - c * b))};
    };
    for (int i = 0; i < 2; i++) {
        float r = size + (i ? 0 : 1.f);
        auto a = point(0, r * 1.26f), b = point(-r, -r * .95f), d = point(r, -r * .95f),
             e = point(0, -r * .50f);
        f.quad({a[0], a[1], b[0], b[1], e[0], e[1], d[0], d[1]}, {i ? color : uint16_t(0x0022)});
    }
}
void radar(Frame &f, const World &w, const View &v) {
    // A 16-sided fan sits under the dial's opaque ring. Interpolate the
    // same coordinates on both sides of each shared edge, in Q4.
    constexpr float x = chart::cx;
    const int y = miniMapY(w) + 14;
    float facing = v.transit > 0 ? v.transitYaw(w) : w.player.yaw;
    float heading = v.followYaw(w, facing);
    chart::Radar radar(w, heading);
    using Vertex = pxa::game::Vertex;
    constexpr Vec dial[] = {{14, 0},  {12.94f, 5.36f},   {9.9f, 9.9f},   {5.36f, 12.94f},
                            {0, 14},  {-5.36f, 12.94f},  {-9.9f, 9.9f},  {-12.94f, 5.36f},
                            {-14, 0}, {-12.94f, -5.36f}, {-9.9f, -9.9f}, {-5.36f, -12.94f},
                            {0, -14}, {5.36f, -12.94f},  {9.9f, -9.9f},  {12.94f, -5.36f}};
    // Clipping a convex 16-gon against four half-planes adds at most four vertices.
    Vec first[22], second[22];
    int count = 0;
    bool clipped = false;
    for (Vec q : dial) {
        Vec p = radar.world(q);
        first[count++] = p;
        clipped |= p.x < westEdge || p.x > eastEdge || p.z < southEdge || p.z > northEdge;
    }
    Vec *poly = first, *scratch = second;
    if (clipped) {
        // The open sea extends beyond the playable map. Clamp the field,
        // never the individual corners, to keep the scale at the quay.
        auto cut = [&](bool vertical, float bound, bool high) {
            if (count < 3)
                return;
            int n = 0;
            auto dist = [&](Vec a) { return ((vertical ? a.x : a.z) - bound) * (high ? -1.f : 1.f); };
            Vec a = poly[count - 1];
            float da = dist(a);
            for (int i = 0; i < count; ++i) {
                Vec b = poly[i];
                float db = dist(b);
                if ((da < 0) != (db < 0)) {
                    float t = da / (da - db);
                    scratch[n++] = {a.x + (b.x - a.x) * t, a.z + (b.z - a.z) * t};
                }
                if (db >= 0)
                    scratch[n++] = b;
                a = b;
                da = db;
            }
            count = n;
            std::swap(poly, scratch);
        };
        cut(true, westEdge, false);
        cut(true, eastEdge, true);
        cut(false, southEdge, false);
        cut(false, northEdge, true);
        for (int i = 1; i < 15; i += 2) {
            std::array<int16_t, 8> xy{};
            int j = 0;
            for (int k : {0, i, i + 1, i + 2}) {
                xy[j++] = int16_t(std::round(16 * (ox + (x + dial[k].x) * space.unit)));
                xy[j++] = int16_t(std::round(16 * (oy + (y + dial[k].z) * space.unit)));
            }
            f.quad(xy, {0x21aa});
        }
    }
    Vertex verts[22];
    for (int i = 0; i < count; i++) {
        auto p = poly[i], q = radar.local(p);
        verts[i] = {.x_q4 = int16_t(std::round(16 * (ox + (x + q.x) * space.unit))),
                    .y_q4 = int16_t(std::round(16 * (oy + (y + q.z) * space.unit))),
                    .u_q4 = int16_t(std::clamp(int(chartWidth * 16 * chart::u(p.x) + .5f), 8, chartWidth * 16 - 9)),
                    .v_q4 = int16_t(std::clamp(int(chartHeight * 16 * chart::v(p.z) + .5f), 8, chartHeight * 16 - 9)),
                    .light = 0,
                    .depth_q8 = 0};
    }
    for (int i = 1; i + 1 < count; i += 2)
        f.textured_quad({MAP}, {verts[0], verts[i], verts[i + 1], verts[std::min(count - 1, i + 2)]},
                        {.affine_uv = true, .painter = true});
    uint16_t d = len(32), source = hudPixels(32,space.unit,64);
    Sprite rim{int16_t(std::round(ox+x*space.unit-d*.5f)),int16_t(std::round(oy+y*space.unit-d*.5f)),
               d,d,64,0,source,source};
    for (uint16_t tint : {uint16_t(0x08c4), uint16_t(0xe6b4)}) {
        f.sprites({NOTICE},{&rim,1},{.solid_color=true,.texel_alpha=true,.color={tint}});
        rim.source_x = 0;
        rim.source_y = 64;
    }
    Vec goal = radar.local(w.guidedGoal());
    float range = std::hypot(goal.x, goal.z);
    auto clampPoint = [&](Vec a, float distance) {
        return Vec{x + a.x * distance / std::max(.001f, range),
                   y + a.z * distance / std::max(.001f, range)};
    };
    Vec pin = clampPoint(goal, std::clamp(range, 7.6f, 10.3f));
    Vec north{x - 14 * radar.s, y - 14 * radar.c};
    if (detail::distanceSq(north, pin) > 31)
        stamp(f, chart::North, north.x, north.z, 7);
    // Spare landmarks never cover a turn, the player or the objective.
    int remaining = 2;
    Vec previous{-30, -30};
    auto nearby = [&](Vec p, chart::Stamp id) {
        if (!remaining)
            return;
        auto local = radar.local(p);
        float d = local.x * local.x + local.z * local.z;
        Vec pos{x + local.x, y + local.z};
        if (d < 38 || d > 110 || detail::distanceSq(pos, pin) < 47 ||
            detail::distanceSq(pos, north) < 26)
            return;
        if (detail::distanceSq(previous, pos) < 42)
            return;
        previous = pos;
        stamp(f, id, pos.x, pos.z, 7);
        --remaining;
    };
    if (f.bytes_used() < 45100) {
        if (!w.driving)
            nearby(w.car.pos, chart::Taxi);
        if (!w.bike.riding)
            nearby(w.bike.frame.pos, chart::Bike);
        nearby(garage, chart::Mechanic);
        nearby(clinic, chart::Medical);
        nearby(World::clerk.pos, chart::Seal);
        nearby(poolEntry, chart::Anchor);
        if (w.inCase() && w.trail.phase == World::Sneak)
            nearby(w.trail.runner.pos, chart::Person);
    }
    if (range > 11.5f)
        arrow(f, pin.x, pin.z, std::atan2(goal.x, -goal.z), 2.25f, gold);
    else if (range > .35f)
        stamp(f, chart::Target, pin.x, pin.z, 9);
    arrow(f, x, y, facing - heading, 2.4f, range <= .35f ? gold : uint16_t(0xfffc));
}
void atlas(Frame &f, const World &w) {
    using namespace chart;
    panel(f, left - 1, top - 1, width + 2, height + 2, 0x4aeb);
    Sprite s{int16_t(sx(left)), int16_t(sy(top)), len(width), len(height), 0, 0, chartWidth, chartHeight};
    f.sprites({MAP}, {&s, 1}, {.transparent_index0 = false});
    auto goal = w.guidedGoal();
    auto pin = [&](Vec p, Stamp mark, int size) { stamp(f, mark, mapX(p), mapY(p), size); };
    if (route(w) == Minibus) {
        for (int i = 1; i <= lastStop; ++i) {
            auto a = lineStops[i - 1], b = lineStops[i];
            panel(f, std::min(mapX(a), mapX(b)), mapY(a), std::abs(mapX(a) - mapX(b)) + 1, 1, gold);
            panel(f, mapX(b), std::min(mapY(a), mapY(b)), 1, std::abs(mapY(a) - mapY(b)) + 1, gold);
        }
        for (auto p : lineStops)
            pin(p, Dot, 4);
    }
    if (route(w) == Vinyl)
        for (int i = 0; i < recordCount; i++)
            if (!(w.records & (1 << i)))
                pin(recordSpots[i], Disc, 7);
    if (w.completed() && w.story.node == shift::Free && route(w) == Story)
        for (int i = shift::Toy; i < shift::sideEnd; i++)
            if (!w.story.has(shift::Side << (i - shift::Toy)))
                pin({shift::beats[i].x, shift::beats[i].z}, Person, 7);
    Key key(w);
    for (int i = 0; i < key.count; i++)
        pin(key.points[i].pos, key.points[i].stamp, 9);
    stamp(f, North, left + width - 6, top + 6, 7);
    // The ship's brass sight has four arms so close objectives can share
    // a map pixel with the player and still be distinguishable.
    int x = mapX(goal), y = mapY(goal);
    int px = mapX(w.player.pos), py = mapY(w.player.pos);
    bool together = (px - x) * (px - x) + (py - y) * (py - y) < 49;
    if (together) {
        x = px;
        y = py;
    }
    int arm = together ? 5 : 4;
    for (int i : {-1, 1}) {
        panel(f, x - 2, y + i * arm, 5, 1, gold);
        panel(f, x + i * arm, y - 2, 1, 5, gold);
    }
    if (!together)
        pin(goal, Target, 9);
    arrow(f, px, py, w.player.yaw, 3.1f, 0xfffc);
}
