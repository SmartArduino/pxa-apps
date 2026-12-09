#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace store {

struct ViewerGeometry {
    std::uint16_t image_width, image_height, canvas_width, canvas_height;
};

// Fit once, then enlarge without changing the aspect ratio. Limit style
// coordinates independently of untrusted screenshot metadata.
[[nodiscard]] constexpr ViewerGeometry viewer_geometry_percent(
    std::uint32_t width, std::uint32_t height, std::uint16_t source_width,
    std::uint16_t source_height, unsigned zoom) noexcept {
    width = std::clamp(width, 1u, 8192u);
    height = std::clamp(height, 1u, 8192u);
    const auto sw = source_width ? source_width : width;
    const auto sh = source_height ? source_height : height;
    auto w = width, h = height;
    if (std::uint64_t{sw} * height > std::uint64_t{sh} * width)
        h = std::max(1u, std::uint32_t(std::uint64_t{width} * sh / sw));
    else
        w = std::max(1u, std::uint32_t(std::uint64_t{height} * sw / sh));
    zoom = std::clamp(zoom, 100u, 300u);
    w = w * zoom / 100u;
    h = h * zoom / 100u;
    return {std::uint16_t(w), std::uint16_t(h),
            std::uint16_t(std::max(w, width)), std::uint16_t(std::max(h, height))};
}

[[nodiscard]] constexpr ViewerGeometry viewer_geometry(
    std::uint32_t width, std::uint32_t height, std::uint16_t source_width,
    std::uint16_t source_height, unsigned zoom) noexcept {
    return viewer_geometry_percent(width, height, source_width, source_height,
                                   std::clamp(zoom, 1u, 3u) * 100u);
}

enum class ViewerAction : std::uint8_t { none, previous, next, zoom };

// Coordinates are logical dp. Native scrolling owns pan and inertia; moves
// never produce redraw requests. Swipes change pages only at the fit scale.
struct ViewerGesture {
    std::uint64_t last_tap = 0;
    std::int32_t down_x = 0, down_y = 0;
    bool active = false, moved = false;

    constexpr void begin(std::int32_t x, std::int32_t y) noexcept {
        down_x = x; down_y = y; active = true; moved = false;
    }
    constexpr void move(std::int32_t x, std::int32_t y) noexcept {
        if (magnitude(std::int64_t{x} - down_x) > 6 ||
            magnitude(std::int64_t{y} - down_y) > 6) moved = true;
    }
    constexpr void cancel() noexcept { active = false; moved = false; last_tap = 0; }
    [[nodiscard]] constexpr ViewerAction end(std::int32_t x, std::int32_t y,
        std::uint64_t timestamp_us, unsigned zoom) noexcept {
        if (!active) return ViewerAction::none;
        active = false;
        move(x, y);
        const auto dx = std::int64_t{x} - down_x, dy = std::int64_t{y} - down_y;
        if (moved) {
            last_tap = 0;
            if (zoom == 1 && magnitude(dx) >= 32 && magnitude(dx) >= magnitude(dy) * 2)
                return dx < 0 ? ViewerAction::next : ViewerAction::previous;
        } else {
            const bool twice = last_tap && timestamp_us > last_tap &&
                               timestamp_us - last_tap <= 350000;
            last_tap = twice ? 0 : timestamp_us;
            if (twice) return ViewerAction::zoom;
        }
        return ViewerAction::none;
    }
private:
    static constexpr std::int64_t magnitude(std::int64_t value) noexcept {
        return value < 0 ? -value : value;
    }
};

struct ViewerTransform {
    unsigned zoom = 100;
    int x = 0, y = 0;

    [[nodiscard]] static constexpr int limit(int offset, int image, int viewport) {
        return image <= viewport ? (viewport - image) / 2
                                 : std::clamp(offset, viewport - image, 0);
    }

    [[nodiscard]] static constexpr int anchor(int offset, int old_size, int new_size,
                                               int from, int to, int viewport) {
        return limit(to - int(std::int64_t{from - offset} * new_size / old_size),
                     new_size, viewport);
    }
};

// Track the actual IDs instead of treating a second finger as a new tap.
struct ViewerContacts {
    struct Point {
        int x = 0, y = 0;
        std::uint8_t id = 0;
    };
    Point points[2]{};
    unsigned count = 0;
    bool combined = false;
    double initial_distance = 0;
    int initial_x = 0, initial_y = 0;
    ViewerTransform start;

    bool add(Point point, ViewerTransform current) {
        if (find(point.id) || count == 2) return false;
        points[count++] = point;
        if (count == 2) {
            combined = true;
            initial_distance = std::max(8.0, distance());
            initial_x = center_x();
            initial_y = center_y();
            start = current;
        }
        return true;
    }

    Point *find(std::uint8_t id) {
        for (unsigned i = 0; i < count; ++i)
            if (points[i].id == id) return &points[i];
        return nullptr;
    }

    void remove(std::uint8_t id) {
        if (auto *point = find(id)) *point = points[--count];
        if (count == 0) combined = false;
    }

    [[nodiscard]] double distance() const {
        return std::hypot(double(points[0].x) - points[1].x,
                          double(points[0].y) - points[1].y);
    }
    [[nodiscard]] int center_x() const { return (points[0].x + points[1].x) / 2; }
    [[nodiscard]] int center_y() const { return (points[0].y + points[1].y) / 2; }
    [[nodiscard]] unsigned zoom() const {
        return unsigned(std::clamp(start.zoom * distance() / initial_distance, 100.0, 300.0) + .5);
    }
};
} // namespace store
