// West Point at dusk. The crane and the harbour are drawn in design pixels
// only while paused. The same layout works without an extra image page.
void skyline(Frame &f, int start, int end, int base) {
    constexpr int heights[] = {8, 14, 11, 16, 6, 9, 12, 19, 10, 11, 15, 6, 9};
    for (int x = start, i = 0; x < end; x += 6, ++i) {
        int h = heights[i % std::size(heights)];
        panel(f, x, base - h, std::min(5, end - x), h, 0x1148);
        if (x + 4 >= end)
            continue;
        panel(f, x + 1, base - h - 1, 2, 1, 0x1148);
        for (int j = 2; j < h - 1; j += 3) {
            panel(f, x + 1, base - h + j, 1, 1, (i + j) % 4 == 0 ? 0xc52b : 0x32cd);
            panel(f, x + 3, base - h + j, 1, 1, (i + j) % 5 == 0 ? 0xe5cb : 0x2249);
        }
    }
}
void banner(Frame &f, Text name, Icon art) {
    panel(f, 4, 19, 152, 28, 0x19ea);
    panel(f, 82, 27, 74, 20, 0x32cd);
    panel(f, 82, 33, 74, 14, 0x6470);
    panel(f, 82, 37, 74, 9, 0xc48b);
    for (int j = -7; j <= 7; ++j) {
        int h = int(std::sqrt(56 - j * j));
        panel(f, 133 - h, 31 + j, 2 * h + 1, 1, j < 0 ? 0xff53 : 0xfda8);
    }
    skyline(f, 82, 156, 43);
    // Lattice mast, jib, cable and suspended load.
    for (int j = 0; j < 10; ++j) {
        panel(f, 114 - j, 22 + j, 2, 1, ink);
        panel(f, 114 + j * 2, 22 + j, 2, 1, ink);
    }
    panel(f, 113, 21, 2, 22, ink);
    panel(f, 113, 20, 2, 1, rust);
    panel(f, 102, 30, 33, 2, ink);
    panel(f, 103, 32, 5, 3, ink);
    panel(f, 131, 31, 1, 6, ink);
    panel(f, 129, 36, 5, 3, ink);
    panel(f, 82, 43, 74, 4, enamel);
    for (int j = 0; j < 5; ++j)
        panel(f, 130 + (j * 13) % 9, 42 + j, 6 - j, 1, j % 2 ? 0xbc89 : 0x4b0e);
    // Mask the left part of the illustration under long English headlines.
    int width = measure(name);
    float zoom = std::min(1.35f, 108.f / std::max(1, width));
    int edge = std::max(80, 28 + int(width * zoom));
    panel(f, 4, 19, edge - 4, 28, 0x19ea);
    for (int i = 0; i < 7; i++)
        panel(f, edge + i, 19, 1, 28 - i * 4, 0x19ea);
    icon(f, art, 7, 24, 17, gold);
    float unit = space.unit, left = ox, top = oy;
    ox += 26 * unit;
    oy += (33 - 5 * zoom) * unit;
    space.unit *= zoom;
    text(f, 0, 0, width, name, Left, 0xffff);
    ox = left;
    oy = top;
    space.unit = unit;
}
void dispatch(Frame &f, const World &w, const View &v) {
    const int route = chart::route(w);
    const bool notes = v.entry >= 0, story = chart::paging(w), night = chart::nightLog(w);
    const int bleed = std::min(160, int(space.x / space.unit) + 1);
    if (bleed > 3) {
        skyline(f, -bleed, 0, 95);
        skyline(f, 161, 160 + bleed, 95);
    }
    panel(f, -bleed, 0, 160 + 2 * bleed, 16, enamel);
    panel(f, 0, 16, 160, 82, ink);
    panel(f, -bleed, 98, 160 + 2 * bleed, 22, enamel);
    panel(f, -bleed, 15, 160 + 2 * bleed, 1, line);
    panel(f, -bleed, 98, 160 + 2 * bleed, 1, line);
    icon(f, Icon::Ferry, 4, 1, 13, gold);
    text(f, 20, 3, 53,
         notes ? (night ? tr(U"夜班记录", U"Night log") : tr(U"行动指南", U"Guide"))
               : tr(U"西环地图", U"West Point"),
         Left, 0xffff);
    panel(f, 75, 1, 48, 13, 0x226b);
    panel(f, 75, 14, 48, 2, gold);
    Text tab = notes ? (v.touch ? tr(U"地图", U"Map") : tr(U"X 地图", U"X Map"))
                     : (v.touch ? tr(U"行动指南", U"Guide") : tr(U"X 指南", U"X Guide"));
    text(f, 75, 3, 48, tab, Center, gold);
    clock(f, 129, 3, w);
    constexpr Icon art[] = {Icon::Flag,   Icon::Enter, Icon::Truck, Icon::Record, Icon::Flag,
                            Icon::Wrench, Icon::Box,   Icon::Medic, Icon::Swim,   Icon::Wrench,
                            Icon::Bike,   Icon::Talk,  Icon::Truck, Icon::Bolt};
    static_assert(std::size(art) == Generator + 1);
    if (!notes) {
        atlas(f, w);
        icon(f, art[route], 124, 18, 14, gold);
        Text name = navLabel(route), task = currentTask(w);
        text(f, 106, 32, 50, name, Center, gold);
        text(f, 106, 44, 50, name == task ? tr(U"目的地", U"Waypoint") : task, Center, 0xffff);
        int distance = int(std::sqrt(detail::distanceSq(w.player.pos, w.objective())) + .5f);
        stamp(f, chart::Target, 117, 60, 9);
        number(f, 122, 55, 25, distance, U'M');
        panel(f, 109, 67, 44, 1, line);
        if (route == Minibus) {
            text(f, 109, 70, 22, tr(U"班次", U"Runs"), Left, mint);
            number(f, 130, 70, 25, w.shifts, 0, paper);
        } else {
            stamp(f, chart::Disc, 115, 75, 9);
            number(f, 125, 70, 10, w.found, 0, paper);
            text(f, 136, 70, 14, U"/6", Left, paper);
        }
        text(f, 109, 82, 18, U"HK$", Left, mint);
        number(f, 127, 82, 25, w.cash, 0, mint);
    } else if (night) {
        const auto &n = w.story;
        banner(f, english ? n.beat().en : n.beat().zh, Icon::Moon);
        text(f, 10, 50, 140,
             n.has(shift::Signed) && !n.has(shift::Retracted)
                 ? tr(U"已签换车声明", U"Van statement signed")
                 : tr(U"没有保留虚假声明", U"No false statement on file"));
        text(f, 10, 64, 110, tr(U"肯出面的工友", U"Workers on board"));
        number(f, 124, 64, 18, n.helpers());
        panel(f, 4, 78, 152, 16, 0x19ea);
        panel(f, 4, 78, 2, 16, mint);
        text(f, 10, 81, 140,
             n.has(shift::Ling) ? tr(U"阿玲愿意排班", U"Ling will dispatch")
                                : tr(U"排班人未定", U"Dispatcher not confirmed"),
             Left, mint);
    } else {
        Note n = story ? caseNote(v.entry, w.ending, english) : actionNote(w, route, english);
        banner(f, n.task, art[route]);
        text(f, 10, 50, 140, n.lead);
        text(f, 10, 63, 140, n.clue);
        panel(f, 4, 77, 152, 17, 0x11ca);
        panel(f, 4, 77, 2, 17, gold);
        text(f, 10, 81, 140, n.next, Left, gold);
    }
    if (notes && story) {
        text(f, 5, 103, 10, U"<", Center, gold);
        text(f, 17, 103, 40, tr(U"主线记录", U"Chapter"), Left, paper);
        number(f, 60, 103, 10, v.entry + 1);
        text(f, 70, 103, 15, U"/12", Left, gold);
        text(f, 91, 103, 10, U">", Center, gold);
        for (int i = 0; i <= lastChapter; i++)
            panel(f, 17 + i * 6, 115, 5, 1, i == v.entry ? gold : i <= w.chapter ? mint : line);
    } else if (notes)
        text(f, 5, 104, 96, tr(U"剧情纯属虚构", U"Fictional story"), Left, 0x9654);
    else if (chart::locked(w))
        text(f, 5, 104, 96, tr(U"任务进行中", U"Job in progress"), Center, mint);
    else {
        text(f, 4, 104, 45, tr(U"< 上一个", U"< Prev"), Center);
        panel(f, 51, 104, 1, 10, line);
        text(f, 54, 104, 46, tr(U"下一个 >", U"Next >"), Center);
    }
    panel(f, 105, 102, 51, 14, gold);
    text(f, 105, 104, 51,
         notes ? (v.touch ? tr(U"地图", U"Map") : tr(U"A 地图", U"A Map"))
               : (v.touch ? tr(U"返回", U"Back") : tr(U"A 返回", U"A Back")),
         Center, ink);
}
