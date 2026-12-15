namespace {
constexpr unsigned fog_depth_step = 4;
constexpr unsigned fog_depth_bins = 768;

struct Atmosphere {
    uint16_t color;
    uint8_t strength[fog_depth_bins]{};
    constexpr Atmosphere(unsigned haze, float start, float end, int density) : color(rgb(haze)) {
        strength[0] = uint8_t(density);
        for (unsigned i = 1; i < fog_depth_bins; ++i) {
            const float distance = depth_scale / (i * fog_depth_step);
            const float t = std::clamp((distance - start) / (end - start), 0.f, 1.f);
            strength[i] = uint8_t(.5f + density * t * t * (3.f - 2.f * t));
        }
    }
    uint16_t blend(uint16_t source, unsigned alpha) const {
        const unsigned opposite = 64 - alpha;
        const auto rb = ((source & 0xf81fu) * opposite + (color & 0xf81fu) * alpha + 0x10020u) >> 6;
        const auto g = ((source & 0x07e0u) * opposite + (color & 0x07e0u) * alpha + 0x00400u) >> 6;
        return uint16_t((rb & 0xf81fu) | (g & 0x07e0u));
    }
    uint16_t surface(uint16_t source, uint16_t depth) const {
        const unsigned i = depth / fog_depth_step;
        if (i >= fog_depth_bins || !strength[i])
            return source;
        return blend(source, strength[i]);
    }
};
constexpr Atmosphere atmospheres[] = {
    {0xb6dedd, 20.f, 112.f, 44}, // Lighthouse Bay sea spray
    {0xafd4dc, 17.f, 100.f, 49}, // Switchback Cove marine haze
    {0xe4bf9b, 23.f, 118.f, 47}, // Redstone Canyon dry dust
    {0xc3d9d9, 19.f, 105.f, 53}, // Pinewind Ridge cloud mist
};
static_assert(std::size(atmospheres) == course_count);

// Periodic interpolated heights keep the skyline continuous as the camera turns.
int ridge_height(int azimuth, int stride, unsigned seed) {
    const auto height = [seed](unsigned i) {
        unsigned x = (i * 2654435761u) ^ seed;
        x ^= x >> 15;
        x *= 2246822519u;
        return int(x >> 26);
    };
    const int count = 1280 / stride, cell = azimuth / stride;
    const int t = 64 * (azimuth % stride) / stride;
    const int eased = (t * t * (192 - 2 * t)) >> 12;
    const int a = height(cell), b = height((cell + 1) % count);
    return a + ((b - a) * eased >> 6);
}

struct PanoramaView {
    int16_t column[max_render_width];
    uint8_t far_ridge[max_render_width], near_ridge[max_render_width];
    uint16_t near_colors[max_render_width];
    float horizon, scale;
    int course;
    const Atmosphere &air;
    PanoramaView(RenderSize frame, int course_id) : course(course_id), air(atmospheres[course_id]) {
        static int last_w, last_h;
        static int16_t offsets[max_render_width];
        const float lens = view.lens;
        if (last_w != frame.w || last_h != frame.h) {
            for (int x = 0; x < frame.w; ++x)
                offsets[x] = int16_t(std::lround(std::atan((x + .5f - frame.w * .5f) / lens) * (640.f / pi)));
            last_w = frame.w;
            last_h = frame.h;
        }
        int heading = 1280 + int(std::lround(angle(view.forward) * (640.f / pi)));
        for (int x = 0; x < frame.w; ++x) {
            int col = (heading + offsets[x]) % 1280;
            column[x] = int16_t(col < 640 ? col : 1279 - col);
            if (course < 2) continue;
            const bool canyon = course == 2;
            const unsigned seed = canyon ? 31u : 9051u;
            const int distant = ridge_height(col, 160, seed);
            const int nearer = ridge_height(col, 80, seed + 319u);
            far_ridge[x] = uint8_t(117 - distant / 4 - ridge_height(col, 40, seed + 17u) / 9);
            near_ridge[x] = uint8_t(140 - nearer / (canyon ? 3 : 4) - distant / 9);
            near_colors[x] = air.blend(rgb(canyon ? 0x9d674c : 0x638777), 15 + nearer / 5);
        }
        horizon = frame.h * .5f - lens * view.sp / view.cp;
        scale = 123.f / lens;
    }
    int row(int y) const {
        return std::clamp(int(134.f + (y + .5f - horizon) * scale), 0, 179);
    }
    uint16_t sample(int row, int x, unsigned haze) const {
        if (course >= 2) {
            if (row > near_ridge[x]) return near_colors[x];
            if (row > far_ridge[x]) return course == 2 ? rgb(0xd4af93) : rgb(0xa5bdbe);
        }
        const uint16_t color = panorama[row * 640 + column[x]];
        return haze ? air.blend(color, haze) : color;
    }
    unsigned haze(int row) const {
        return unsigned(std::max(0, 21 - std::abs(row - 134) * (course < 2 ? 1 : 2)));
    }
};

} // namespace

namespace {
uint32_t rgb_lanes(uint16_t c) { return (c & 0xf81fu) | ((uint32_t(c) & 0x07e0u) << 16); }
uint16_t resolve_samples(const EdgePixel &pixel, uint16_t background, const Atmosphere &air) {
    uint32_t sum = 0;
    for (int lane = 0; lane < 4; lane += coverage_samples == 4 ? 1 : 3)
        sum += rgb_lanes(pixel.z[lane] ? air.surface(pixel.color[lane], pixel.z[lane]) : background);
    sum += 0x00200801u * (coverage_samples / 2);
    sum = (sum >> (coverage_samples == 4 ? 2 : 1)) & 0x07e0f81fu;
    return uint16_t(sum | (sum >> 16));
}
void render_band(uint16_t *surface, RenderSize frame, const Race &race, const PanoramaView &sky, int first_y,
                 int height) {
    view.h = height;
    view.cy = frame.h * .5f - first_y;
    view.top_slope = view.cy / view.lens;
    view.bottom_slope = (view.cy - height) / view.lens;
    view.pixels = surface + first_y * frame.w;
    const int pixels = height * frame.w;
    std::memset(depth, 0, pixels * sizeof(*depth));
    reset_edges(pixels);
    draw_world_geometry(race);
    // A dense strip can always be subdivided. Even a completely covered
    // single row fits the edge pool, including overlapping transparent gaps.
    if (edge_overflow) {
        int half = height / 2;
        render_band(surface, frame, race, sky, first_y, half);
        render_band(surface, frame, race, sky, first_y + half, height - half);
        return;
    }
    for (int y = 0; y < height; ++y) {
        const int sky_row = sky.row(first_y + y);
        const unsigned haze = sky.haze(sky_row);
        for (int x = 0; x < frame.w; ++x) {
            const int pos = y * frame.w + x;
            const uint16_t z = depth[pos];
            view.pixels[pos] = z ? sky.air.surface(view.pixels[pos], z) : sky.sample(sky_row, x, haze);
        }
    }
    for (int i = 0; i < edge_count; ++i) {
        auto &edge = edge_pixels[i];
        if (edge.position == unused_edge) continue;
        auto &pixel = view.pixels[edge.position];
        pixel = resolve_samples(edge, pixel, sky.air);
    }
}
// Shade uniform 2x2 display blocks once. The coverage rasterizer still tests
// the four actual display-pixel centres on polygons and sprite silhouettes.
void render_blocks(uint16_t *surface, RenderSize frame, const Race &race, const PanoramaView &sky, int first,
                   int rows) {
    const int w = view.w;
    view.h = rows;
    view.cy = frame.h * .25f - first;
    view.top_slope = view.cy / view.lens;
    view.bottom_slope = (view.cy - rows) / view.lens;
    view.pixels = surface + 2 * first * frame.w;
    view.color_stride = frame.w;
    std::memset(depth, 0, w * rows * sizeof(*depth));
    reset_edges(w * rows);
    draw_world_geometry(race);
    if (edge_overflow) {
        int split = rows / 2;
        render_blocks(surface, frame, race, sky, first, split);
        render_blocks(surface, frame, race, sky, first + split, rows - split);
        return;
    }
    // Expand in reverse so the temporary colors fit in the destination itself.
    for (int y = rows - 1; y >= 0; --y) {
        int top = 2 * (first + y);
        auto *p = surface + top * frame.w;
        auto *q = top + 1 < frame.h ? p + frame.w : nullptr;
        const int sky0 = sky.row(top), sky1 = sky.row(top + 1);
        const unsigned haze0 = sky.haze(sky0), haze1 = sky.haze(sky1);
        for (int x = w - 1; x >= 0; --x) {
            int pos = y * w + x, left = 2 * x, right = std::min(left + 1, frame.w - 1);
            const uint16_t z = depth[pos], slot = edge_indices[pos];
            const uint16_t base = z ? sky.air.surface(view.pixels[y * frame.w + x], z) : 0;
            if (!slot && z) {
                p[left] = p[right] = base;
                if (q)
                    q[left] = q[right] = base;
                continue;
            }
            uint16_t colors[4];
            if (z)
                std::fill_n(colors, 4, base);
            else {
                colors[0] = sky.sample(sky0, left, haze0);
                colors[1] = sky.sample(sky0, right, haze0);
                colors[2] = sky.sample(sky1, left, haze1);
                colors[3] = sky.sample(sky1, right, haze1);
            }
            if (slot) {
                const auto &edge = edge_pixels[slot - 1];
                uint32_t lanes[4], sum = 0;
                for (int j = 0; j < 4; j++) {
                    if (edge.z[j])
                        colors[j] = sky.air.surface(edge.color[j], edge.z[j]);
                    lanes[j] = rgb_lanes(colors[j]);
                    sum += lanes[j];
                }
                // Keep the display-pixel sample dominant, with a wider
                // reconstruction filter across high-contrast silhouettes.
                for (int j = 0; j < 4; j++) {
                    uint32_t mixed = ((8 * lanes[j] + 2 * sum + 8 * 0x00200801u) >> 4) & 0x07e0f81fu;
                    colors[j] = uint16_t(mixed | (mixed >> 16));
                }
            }
            if (right != left)
                p[right] = colors[1];
            p[left] = colors[0];
            if (q) {
                if (right != left)
                    q[right] = colors[3];
                q[left] = colors[2];
            }
        }
    }
}
} // namespace

const uint16_t *garage_preview(Car car) {
    static uint16_t image[garage_width * garage_height];
    static Car previous = Car::count;
    if (previous == car)
        return image;
    previous = car;
    view.w = view.color_stride = garage_width;
    view.h = garage_height;
    view.cx = garage_width * .5f;
    view.cy = 39.f;
    view.lens = 109.f;
    view.cp = .941f;
    view.sp = .338f;
    view.eye = {0, 2.32f, -4.20f};
    view.forward = {0, 1};
    view.side = {1, 0};
    view.zbuf = depth;
    view.pixels = image;
    std::fill_n(depth, garage_width * garage_height, 0);
    reset_edges(garage_width * garage_height);
    coverage_samples = 4;
    for (int y = 0; y < garage_height; ++y) {
        const unsigned l = unsigned(y / 9);
        const auto color = y < 51 ? rgb(0x204457 + 0x010202 * l)
                                 : rgb(0x22394a + 0x010101 * l);
        std::fill_n(image + y * garage_width, garage_width, color);
    }
    Model pedestal({0, 0, 0}, {0, 1});
    pedestal.shell(0, 0, -.20f, 0, 2.06f, 1.77f, 1.95f, 1.66f, 0x548798, 12, true);
    Kart display;
    display.car = car;
    display.steer = -.37f;
    Model body({0, 0, 0}, direction(pi - .71f));
    kart_body(body, display, car == Car::sunbreak ? 0 : car_specs[int(car)].paint);
    static constexpr Atmosphere clear{0, 20, 100, 0};
    for (int i = 0; i < edge_count; ++i) {
        const auto &edge = edge_pixels[i];
        if (edge.position != unused_edge)
            image[edge.position] = resolve_samples(edge, image[edge.position], clear);
    }
    return image;
}

void render_race(uint16_t *surface, RenderSize frame, const Race &race, Camera camera,
                 float yaw, float camera_tilt, int detail) {
    setup_camera(race, camera, yaw, camera_tilt, frame, detail);
    PanoramaView sky(frame, race.course.id);
    coverage_samples = 4;
    if (detail > 0 && frame.w >= 160 && frame.h >= 120) {
        view.w = (frame.w + 1) / 2;
        view.cx *= .5f;
        view.lens *= .5f;
        render_blocks(surface, frame, race, sky, 0, (frame.h + 1) / 2);
        return;
    }
    const int rows = max_scene_pixels / frame.w;
    for (int y = 0; y < frame.h; y += rows)
        render_band(surface, frame, race, sky, y, std::min(rows, frame.h - y));
}
