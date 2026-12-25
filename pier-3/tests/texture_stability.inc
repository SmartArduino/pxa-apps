// Follow a fixed asphalt patch with a slow camera pan. Capture both
// coordinates from the actual sampler and compare to a world-space ray.
{
    using namespace tide;
    static uint16_t savedPalette[64 * 256], mask[320 * 240], uImage[320 * 240];
    static uint8_t saved[2][4096];
    for (int scale : {1, 2}) {
        w = {};
        v = {};
        v.scale = scale;
        int count = 0, bad = 0, nearCount = 0, farCount = 0;
        double total = 0;
        float worst = 0;
        for (int step = -10; step <= 10; ++step) {
            float yaw = step * .066f;
            v.tilt = .12f;
            w.player = {{-16, 13}, yaw, 0};
            float sn = std::sin(yaw), cs = std::cos(yaw), cp = std::cos(.17f + v.tilt),
                  sp = std::sin(.17f + v.tilt);
            float ex = -16 - 4.31f * sn, ez = 13 - 4.31f * cs;
            float h = 1.55f + (.185f + v.tilt) * 4.31f;
            float focal = 60 * scale / std::tan(v.verticalFov() * .5f);
            draw();
            constexpr Material slots[] = {ASPHALT, Sampling::select(ASPHALT, 2, true).slot};
            memcpy(savedPalette, palette, sizeof(palette));
            for (int i = 0; i < 2; ++i)
                memcpy(saved[i], images[slots[i]], 4096);
            for (int pass = 0; pass < 3; ++pass) {
                // White tags mark only unblended road pixels. Exclude shadows
                // and opaque props before decoding the two coordinate passes.
                for (unsigned j = 0; j < std::size(palette); ++j)
                    palette[j] = pass            ? 0x4000 + j % 256
                                 : j % 256 == 1  ? 0xffff
                                 : j % 256 == 81 ? 0xffef
                                                 : 0;
                for (int i = 0; i < 2; ++i) {
                    int side = assets.textures[slots[i]].width;
                    assert(side <= 64);
                    for (int j = 0; j < side * side; ++j)
                        images[slots[i]][j] = 1 + i * 80 +
                                              (pass == 0   ? 0
                                               : pass == 1 ? j % side
                                                           : j / side);
                }
                draw(nullptr, true, false);
                if (pass < 2)
                    memcpy(pass == 0 ? mask : uImage, color, sizeof(color));
            }
            memcpy(palette, savedPalette, sizeof(palette));
            for (int k = 0; k < 2; ++k)
                memcpy(images[slots[k]], saved[k], 4096);
            for (int y = 0; y < v.height(); ++y)
                for (int x = 0; x < v.width(); ++x) {
                    int i = y * 320 + x;
                    int level = mask[i] == 0xffef ? 1 : 0;
                    if ((mask[i] != 0xffff && mask[i] != 0xffef) ||
                        (uImage[i] == color[i] && uImage[i] == 0x4001 + level * 80))
                        continue;
                    float dx = (x + .5f - 80 * scale) / focal, dy = (y + .5f - 60 * scale) / focal;
                    float d = h / (sp + dy * cp);
                    float X = ex + d * (dx * cs + (cp - dy * sp) * sn),
                          Z = ez + d * ((cp - dy * sp) * cs - dx * sn);
                    if (d < 0 || X < -19.94f || X > -12.26f || Z < 1 || Z > 42)
                        continue;
                    int side = assets.textures[slots[level]].width;
                    auto error = [&](float q, int p) {
                        return std::abs(
                            std::remainder(q * .32f * side - (p - 0x4001 - level * 80 + .5f), float(side)));
                    };
                    float e = std::max(error(X, uImage[i]), error(-Z, color[i]));
                    if (e > worst)
                        worst = e;
                    total += e;
                    bad += e > 1.5f;
                    ++count;
                    if (level)
                        ++farCount;
                    else
                        ++nearCount;
                }
        }
        assert(nearCount > 30000 && farCount > 30000 && total / count < .39 && worst < 1.5f && bad == 0);
        printf("Street %d near %d far %d mean %.4f max %.3f over 1.5 texels %d\n", scale, nearCount,
               farCount, total / count, worst, bad);
    }
}
// Count a flash only when the middle of three frames exceeds both
// neighbours (or falls below both) by over 12 luma units. A clean edge
// panning across a pixel produces a monotonic step, not a flash.
{
    using namespace tide;
    for (auto binding : repeats) {
        const auto &image = assets.textures[binding.slot];
        int size = tileSize(binding.source) >> binding.shift;
        assert(image.width == size && image.height == size);
    }
    assert(assets.textures[BLACK].width == packedSize && assets.textures[BLACK].height == packedHeight);
    assert(assets.textures[NEON].width == neonWidth && assets.textures[NEON].height == neonHeight);
    assert(assets.textures[NOTICE].width == dialWidth && assets.textures[NOTICE].height == dialHeight);
    for (bool small : {false,true}) {
        const auto box = Fascia::street(small);
        bool ink[256]{};
        for (int y=0; y<box.height; ++y)
            for (int x=0; x<box.width; ++x)
                ink[images[box.page][(box.y+y)*dialWidth+box.x+x]] = true;
        assert(!ink[0] && std::count(ink, ink+256, true) >= 8);
    }
    assert(assets.textures[farPage].width == farWidth && assets.textures[farPage].height == farHeight);
    for (int id = 0; id < 12; ++id) {
        const auto a = Fascia::close(id);
        const auto &texture = assets.textures[a.page];
        assert(a.x >= 0 && a.y >= 0 && a.x+a.width <= texture.width && a.y+a.height <= texture.height);
        if (a.page == BLACK) assert(a.y >= packedSize);
        if (a.page == NEON) assert(a.x >= 128 || a.y >= 128);
        if (a.page == farPage) assert(a.y >= farSignY && a.y+a.height <= farDetailY);
        for (int k = 0; k < id; ++k) {
            const auto b = Fascia::close(k);
            assert(a.page != b.page || a.x >= b.x+b.width || b.x >= a.x+a.width ||
                   a.y >= b.y+b.height || b.y >= a.y+a.height);
        }
        bool used[256]{};
        for (int y = 0; y < a.height; ++y)
            for (int x = 0; x < a.width; ++x)
                used[images[a.page][(a.y+y)*texture.width+a.x+x]] = true;
        assert(!used[0] && std::count(used, used+256, true) >= 8);
    }
    for (auto m : smallPages) {
        int side = tileSize(m.source) >> m.shift;
        for (int y = 0; y < side; ++y) {
            auto row = images[farPage] + (m.y + y) * farWidth + m.x;
            assert(std::find(row, row + side, 0) == row + side);
            if (m.source == WIND || m.source == HULL) {
                assert(side == 16);
                int start = m.source == WIND ? 0 : 128, end = m.source == WIND ? 128 : farWidth;
                for (int x = start; x < end; x += side)
                    assert(!std::memcmp(row, images[farPage] + (farRows + y) * farWidth + x, side));
            }
        }
    }
    // The distant metallic glow and the record occupy two otherwise
    // empty, disjoint regions of the sign page. Verify actual upload data.
    auto pixel = [](int x, int y) { return images[GLASS][y * detailWidth + x]; };
    assert(!pixel(vinylX, vinylY) && !pixel(vinylX + 15, vinylY + 15));
    assert(pixel(vinylX + 10, vinylY + 15) && pixel(vinylX + 4, vinylY + 15));
    for (auto tint : {NeonRed, Sodium, IceBlue}) {
        assert(!pixel(haloU(tint), haloV(tint)));
        assert(pixel(haloU(tint) + 7, haloV(tint) + 7));
    }
    auto checkNormals = [](const auto &mesh) {
        size_t count = 0;
        for (auto pt : mesh) {
            assert(pt.normal <= std::size(rig::normals));
            count += pt.normal != 0;
        }
        assert(count >= std::size(mesh) / 3);
    };
    checkNormals(rig::courierPoints);
    checkNormals(rig::courierLowPoints);
    checkNormals(rig::waiPoints);
    checkNormals(rig::fungPoints);
    struct Route {
        const char *name;
        float x, z, yaw, tilt;
    };
    const Route routes[] = {{"street", -16, 11, 0, 0},
                            {"shops", -16, 11, -.49f, -.12f},
                            {"road", -16, 20, .02f, .14f},
                            {"docks", -16, 39, .13f, 0},
                            {"ferry", -16, 61, .52f, -.08f},
                            {"wall", -19.95f, 14, -.67f, 0},
                            {"curve", -23.2f, 2.5f, -.46f, -.08f},
                            {"market", 13, 27.8f, 3.14f, .03f},
                            {"facade", -16, 17, -1.54f, -.08f},
                            {"bus", -16, 24, 1.23f, .01f},
                            {"sign", -16, 33.45f, .12f, -.13f},
                            {"alley", 7.23f, -39.82f, 0, 0},
                            {"dockside", -6, 53, 1.95f, 0},
                            {"city", -16, -4, .38f, -.12f}};

    static uint8_t history[2][320 * 240];
    for (int scale : {1, 2}) {
        int flashes = 0, samples = 0;
        for (auto r : routes) {
            w = {};
            v = {};
            v.scale = scale;
            v.tilt = r.tilt;
            w.player = {{r.x, r.z}, r.yaw, 0};
            w.setTime(991);
            for (int k = 0; k < 57; ++k) {
                v.orbit = (k - 28) * .00028f * (2.f / scale);
                draw();
                int missing = 0;
                for (int y = 0; y < v.height(); ++y)
                    for (int x = 0; x < v.width(); ++x) {
                        int i = y * 320 + x;
                        unsigned c = color[i];
                        int luma =
                            ((c >> 11) * 77 * 8 + ((c >> 5) & 63) * 150 * 4 + (c & 31) * 29 * 8) >> 8;
                        if (k >= 2) {
                            int a = history[k & 1][i], b = history[1 - (k & 1)][i];
                            flashes += b > std::max(a, luma) + 12 || b < std::min(a, luma) - 12;
                            ++samples;
                        }
                        history[k & 1][i] = luma;
                        if (y >= v.height() * 2 / 5 && !depth[i])
                            ++missing;
                    }
                // The cafe's gold horizontal fascia must survive every
                // frame, even as other visible meshes fill the command list.
                if (scale == 2 && std::strcmp(r.name, "shops") == 0) {
                    int gold = 0;
                    for (int y = 63; y < 86; ++y)
                        for (int x = 94; x < 129; ++x) {
                            unsigned c = color[y * 320 + x];
                            gold += (c >> 11) > 19 && ((c >> 5) & 63) > 22 && (c & 31) < 16;
                        }
                    assert(gold > 140);
                    // The vertical blade is a separate draw group. Its cream
                    // letters could vanish for a frame while the fascia stayed.
                    int blade = 0;
                    for (int y = 56; y < 95; ++y)
                        for (int x = 165; x < 188; ++x) {
                            unsigned c = color[y * 320 + x];
                            blade += (c >> 11) > 22 && ((c >> 5) & 63) > 36 && (c & 31) > 8;
                        }
                    assert(blade > 140);
                }
                if (std::strcmp(r.name, "street") == 0 && k == 28)
                    assert(missing < 40);
            }
        }
        printf("Pan %d flashes %d/%d (%.3f%%)\n", scale, flashes, samples, 100. * flashes / samples);
        assert(samples > 10000000 && double(flashes) / samples < (scale == 1 ? .0026 : .00153));
    }
}
