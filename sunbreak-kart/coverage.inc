// Full pixels share one color and depth. Only a triangle boundary needs
// independent visibility at the four quarter-pixel sample positions.
struct EdgePixel {
    uint16_t position;
    uint16_t z[4];
    uint16_t color[4];
};
constexpr int edge_capacity = 10240;
constexpr uint16_t unused_edge = UINT16_MAX;
static_assert(max_scene_pixels <= unused_edge);
EdgePixel edge_pixels[edge_capacity];
uint16_t edge_indices[max_scene_pixels];
int edge_count, coverage_samples;
uint16_t free_edge;
bool edge_overflow;

void reset_edges(int pixels) {
    std::memset(edge_indices, 0, pixels * sizeof(*edge_indices));
    edge_count = 0;
    free_edge = 0;
    edge_overflow = false;
}

EdgePixel *acquire_edge(int position) {
    auto &slot = edge_indices[position];
    if (!slot) {
        if (free_edge) {
            slot = free_edge;
            free_edge = edge_pixels[slot - 1].color[0];
        } else if (edge_count != edge_capacity) {
            slot = uint16_t(++edge_count);
        } else {
            edge_overflow = true;
            return nullptr;
        }
        auto &edge = edge_pixels[slot - 1];
        edge.position = uint16_t(position);
        std::fill_n(edge.z, 4, 0);
    }
    return &edge_pixels[slot - 1];
}
void supersede_edges(int position, uint16_t z) {
    auto &slot = edge_indices[position];
    if (!slot)
        return;
    auto &edge = edge_pixels[slot - 1];
    uint16_t remaining = 0;
    for (auto &sample : edge.z) {
        if (sample <= z)
            sample = 0;
        remaining |= sample;
    }
    if (!remaining) {
        edge.position = unused_edge;
        edge.color[0] = free_edge;
        free_edge = slot;
        slot = 0;
    }
}
void span(int y, int x, int last, float q, float u, float v, float dq, float du, float dv, Paint paint);

struct CrossSection {
    int from = 0, until = 0; // half-pixel columns
};

void coverage_triangle(Screen a, Screen b, Screen c, Paint paint) {
    const int first = std::max(0, int(std::ceil(a.y - .75f)));
    const int end = std::min(view.h, int(std::ceil(c.y - .25f)));
    if (first >= end || edge_overflow)
        return;
    const float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    if (std::abs(area) < 1e-7f)
        return;
    const float slope_ac = (c.x - a.x) / (c.y - a.y);
    const float slope_ab = b.y > a.y ? (b.x - a.x) / (b.y - a.y) : 0.f;
    const float slope_bc = c.y > b.y ? (c.x - b.x) / (c.y - b.y) : 0.f;
    const bool long_edge_is_left = area > 0;
    const float inv_area = 1.f / area;
    auto gradient = [&](float va, float vb, float vc) -> V {
        return {((vb - va) * (c.y - a.y) - (vc - va) * (b.y - a.y)) * inv_area,
                ((b.x - a.x) * (vc - va) - (c.x - a.x) * (vb - va)) * inv_area};
    };
    const V dq = gradient(a.q, b.q, c.q);
    const V du = paint.tile ? gradient(a.u, b.u, c.u) : V{};
    const V dv = paint.tile ? gradient(a.v, b.v, c.v) : V{};
    auto cross_section = [&](float py) -> CrossSection {
        if (py < a.y || py >= c.y)
            return {};
        const float long_edge = a.x + (py - a.y) * slope_ac;
        const float short_edge = py < b.y ? a.x + (py - a.y) * slope_ab : b.x + (py - b.y) * slope_bc;
        const float left = long_edge_is_left ? long_edge : short_edge;
        const float right = long_edge_is_left ? short_edge : long_edge;
        return {std::clamp(int(std::ceil(2 * left - .5f)), 0, 2 * view.w),
                std::clamp(int(std::ceil(2 * right - .5f)), 0, 2 * view.w)};
    };
    for (int y = first; y < end; ++y) {
        const auto top = cross_section(y + .25f), bottom = cross_section(y + .75f);
        const bool has_top = top.from < top.until, has_bottom = bottom.from < bottom.until;
        if (!has_top && !has_bottom)
            continue;
        int left =
            (has_top && has_bottom ? std::min(top.from, bottom.from) : (has_top ? top.from : bottom.from)) / 2;
        int right =
            ((has_top && has_bottom ? std::max(top.until, bottom.until) : (has_top ? top.until : bottom.until)) +
             1) /
            2;
        int core_left = (std::max(top.from, bottom.from) + 1) / 2, core_end = std::min(top.until, bottom.until) / 2;
        const float py = y + .5f, ry = py - a.y;
        const float row_q = a.q + dq.z * ry, row_u = a.u + du.z * ry, row_v = a.v + dv.z * ry;
        if (core_left < core_end) {
            const float x = core_left + .5f - a.x;
            span(y, core_left, core_end, row_q + dq.x * x, row_u + du.x * x, row_v + dv.x * x,
                 dq.x, du.x, dv.x, paint);
        } else {
            core_left = core_end = right;
        }
        for (int x = left; x < right; ++x) {
            if (x == core_left) {
                x = core_end - 1;
                continue;
            }
            const int xx = 2 * x;
            unsigned mask = unsigned(xx >= top.from && xx < top.until) |
                            (unsigned(xx + 1 >= top.from && xx + 1 < top.until) << 1) |
                            (unsigned(xx >= bottom.from && xx < bottom.until) << 2) |
                            (unsigned(xx + 1 >= bottom.from && xx + 1 < bottom.until) << 3);
            if (coverage_samples == 2)
                mask &= 9u;
            if (!mask)
                continue;
            int pos = y * view.w + x;
            float rx = (x + .5f) - a.x;
            float q = row_q + dq.x * rx;
            uint16_t z = uint16_t(std::clamp(q, 1.f, 65535.f));
            if (z < view.zbuf[pos])
                continue;
            EdgePixel *edge = acquire_edge(pos);
            if (!edge)
                return;
            uint16_t color = paint.color;
            if (paint.tile) {
                // Shade a covered point even on a triangle thinner than one pixel.
                int lane = __builtin_ctz(mask);
                float sx = rx + ((lane & 1) ? .25f : -.25f), sy = (lane & 2) ? .25f : -.25f;
                float invq = 1.f / std::max(1.f, row_q + dq.x * sx + dq.z * sy);
                int u = int((row_u + du.x * sx + du.z * sy) * invq);
                int v = int((row_v + dv.x * sx + dv.z * sy) * invq);
                color = paint.tile[(v & 31) * 32 + (u & 31)];
            }
            while (mask) {
                int i = __builtin_ctz(mask);
                mask &= mask - 1;
                if (z >= edge->z[i]) {
                    edge->z[i] = z;
                    edge->color[i] = color;
                }
            }
        }
    }
}
