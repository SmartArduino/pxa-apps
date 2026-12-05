// SPDX-License-Identifier: MIT
#pragma once
#include <pxa/list.hpp>
#include <pxa/ui_display.hpp>

namespace ls {
// ESP Host 2.1 forwards the scroll offset, but omits the visible-range payload.
// Keep native scrolling and the SDK's keyed row pool, supplying its window from
// the offset and the display height. All offsets are in logical pixels.
template<class Base>
class ScrollList : public Base {
    pxa::ui::ListState &items_;
    const pxa::ui::State<pxa::ui::DisplayMetrics> &display_;
    uint32_t node_ = 0, offset_ = 0;
    static constexpr uint32_t extent = 40, capacity = 24, stride = 4;
    bool track_scroll_ = false, pending_track_ = false;
    template<class Owner> struct Mount {
        Owner &owner;
        ScrollList &list;
        auto create(uint32_t parent, uint16_t type) {
            return list.node_ = owner.create(parent, type);
        }
        bool dynamic(Base &) { return owner.dynamic(list); }
        bool fail(pxa::Error e) { return owner.fail(e); }
        auto &transaction() { return owner.transaction(); }
    };
    void update_window() {
        const auto &metrics = display_.get();
        const auto density = std::max(metrics.density_q16, 1u);
        const uint32_t height = (uint64_t(metrics.height) << 16) / density;
        const uint32_t visible = (height + extent - 1) / extent;
        // Short directories stay fully retained, so motion generates no Guest events.
        const uint32_t count = items_.size() <= capacity ? items_.size() :
            std::min(capacity, visible + 3 * stride);
        const uint32_t top = offset_ / extent;
        const uint32_t window = top > stride ? (top - stride) / stride * stride : 0;
        const uint32_t first = std::min(window, items_.size() - count);
        std::array<std::byte, 32> event{};
        pxa::wire::put32(event.data() + 4, node_);
        pxa::wire::put16(event.data() + 12, 9);
        pxa::wire::put32(event.data() + 24, first);
        pxa::wire::put32(event.data() + 28, count);
        Base::handle({pxa::ui::protocol::service, 0x8001, 0, event});
    }
public:
    ScrollList(Base base, pxa::ui::ListState &items, const pxa::ui::State<pxa::ui::DisplayMetrics> &display)
        : Base(std::move(base)), items_(items), display_(display) {}
    template<class Owner> bool render(Owner &owner, uint32_t parent) {
        Mount<Owner> mount{owner, *this};
        return Base::render(mount, parent) &&
            owner.transaction().u64(node_, pxa::ui::protocol::event_mask, 0);
    }
    bool handle(const pxa::Event &e) {
        if (e.payload.size() == 28 && pxa::wire::get32(e.payload.data() + 4) == node_ &&
            pxa::wire::get16(e.payload.data() + 12) == 3) {
            offset_ = std::max(0, static_cast<int32_t>(pxa::wire::get32(e.payload.data() + 24)));
            update_window();
            return true;
        }
        return Base::handle(e);
    }
    auto prepare(pxa::ui::Transaction<> &tx, uint32_t &ids, pxa::Transport &transport) {
        pending_track_ = items_.size() > capacity;
        if (!pending_track_) offset_ = 0;
        if (pending_track_ != track_scroll_ &&
            !tx.u64(node_, pxa::ui::protocol::event_mask, pending_track_ ? uint64_t{1} << 2 : 0))
            return pxa::Result<void>(std::unexpected(tx.error()));
        update_window();
        return Base::prepare(tx, ids, transport);
    }
    void commit(uint32_t generation) {
        Base::commit(generation);
        track_scroll_ = pending_track_;
    }
};
} // namespace ls
