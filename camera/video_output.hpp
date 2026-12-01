// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "media.hpp"
#include <pxa/app.hpp>
#include <pxa_video.h>
#include <chrono>
#include <vector>

namespace camera_media {
class VideoOutput {
public:
    bool active() const { return bool(decoder_) && surface_.has_value(); }
    void reset() { (void)decoder_.close(); surface_.reset(); std::vector<std::byte>{}.swap(packet_); frame_id_ = 0; }
    uint64_t decoder() const { return decoder_.handle(); }

    pxa::Task<void> open(pxa::Context& ctx, const MovieInfo& movie, uint16_t screen_w, uint16_t screen_h,
                         uint16_t header_bottom, uint16_t footer_top, bool hardware_only = false) {
        if (active()) co_return pxa::Result<void>{};
        if (!screen_w || !screen_h) co_return std::unexpected(pxa::Error::unavailable);
        uint16_t index = 0;
        const auto codec = movie.h264 ? pxa::VideoCodec::h264 : pxa::VideoCodec::mjpeg;
        uint32_t max_packet = 0;
        for (unsigned i = 0; i < 16; ++i) {
            auto caps = co_await ctx.video().capability(uint16_t(i));
            if (!caps) co_return std::unexpected(caps.error());
            if (caps->codec == codec && caps->supports(movie.size.width, movie.size.height) &&
                (!hardware_only || caps->implementation == pxa::VideoImplementation::hardware)) {
                index = caps->index; max_packet = caps->max_packet_bytes;
                break;
            }
            if (i + 1 >= caps->count) break;
        }
        if (!max_packet) co_return std::unexpected(pxa::Error::unsupported);
        auto decoder = co_await ctx.video().open(index, movie.size.width, movie.size.height);
        if (!decoder) co_return std::unexpected(decoder.error());

        uint16_t w = screen_w, h = screen_h;
        if (uint32_t(w) * movie.size.height > uint32_t(h) * movie.size.width)
            w = uint16_t(uint32_t(h) * movie.size.width / movie.size.height);
        else h = uint16_t(uint32_t(w) * movie.size.height / movie.size.width);
        uint16_t native_w = w, native_h = h;
        if (!pxa_video_preferred_size(decoder->handle(), &native_w, &native_h) &&
            native_w <= w && native_h <= h && native_w * 100u >= w * 94u && native_h * 100u >= h * 94u) {
            w = native_w; h = native_h;
        }
        const bool cover = uint32_t(w) * h * 4 >= uint32_t(screen_w) * screen_h * 3;
        const uint16_t x = (screen_w - w) / 2, y = (screen_h - h) / 2;
        const uint16_t sw = cover ? screen_w : w, sh = cover ? screen_h : h;
        auto surface = co_await ctx.surface().create_stream({sw, sh, pxa::SurfaceFormat::rgb565, 2, cover, true});
        if (!surface) co_return std::unexpected(surface.error());
        if (const auto bound = pxa_video_bind_surface(decoder->handle(), surface->handle(), cover ? x : 0, cover ? y : 0, w, h); bound)
            co_return std::unexpected(pxa::Error(bound));
        auto configured = co_await surface->configure({cover ? 0 : x, cover ? 0 : y, sw, sh});
        if (!configured) co_return configured;
        const uint16_t surface_y=cover ? 0 : y;
        output_width_=sw; output_height_=sh;
        top_height_=uint16_t(std::clamp(int(header_bottom)-surface_y,0,int(sh)));
        bottom_top_=uint16_t(std::clamp(int(footer_top)-surface_y,int(top_height_),int(sh)));
        decoder_ = std::move(*decoder);
        surface_.emplace(std::move(*surface));
        controls_=-1;
        (void)co_await controls(1);
        max_packet_ = max_packet;
        co_return pxa::Result<void>{};
    }

    bool controls_changed(int state) const { return active() && controls_!=state; }
    pxa::Task<void> controls(int state) {
        if (!controls_changed(state)) co_return pxa::Result<void>{};
        controls_=state;
        std::array<pxa::SurfaceRect,2> regions{};
        unsigned count=0;
        if (state==2) regions[count++]={0,0,output_width_,output_height_};
        else if (state==1) {
            if (top_height_) regions[count++]={0,0,output_width_,top_height_};
            if (bottom_top_<output_height_)
                regions[count++]={0,bottom_top_,output_width_,uint16_t(output_height_-bottom_top_)};
        }
        (void)co_await surface_->opaque_ui_regions(std::span(regions).first(count));
        co_return pxa::Result<void>{};
    }
    std::span<std::byte> receive(uint32_t size) {
        if (!size || size > max_packet_) return {};
        packet_.resize(16 + size);
        return std::span(packet_).subspan(16);
    }
    pxa::Task<bool> decode(pxa::Context& ctx, uint64_t timestamp) {
        auto* raw = reinterpret_cast<uint8_t*>(packet_.data());
        auto status = pxa_video_queue_decode(decoder(), raw, uint32_t(packet_.size()), timestamp, false);
        if (status == PXA_STATUS_UNSUPPORTED) {
            status = pxa_video_decode(decoder(), raw, uint32_t(packet_.size()), timestamp, false);
        } else if (!status) {
            const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(1);
            do {
                status = pxa_video_poll_decode(decoder());
                if (status != PXA_STATUS_WOULD_BLOCK) break;
                if (std::chrono::steady_clock::now()>=deadline)
                    co_return std::unexpected(pxa::Error::timed_out);
                if (auto yielded = co_await ctx.clock().yield(); !yielded)
                    co_return std::unexpected(yielded.error());
            } while (active() && ctx.foreground());
        }
        if (status != PXA_STATUS_OK && status != PXA_STATUS_WOULD_BLOCK)
            co_return std::unexpected(pxa::Error(status));
        if (!active() || !ctx.foreground()) co_return false;
        pxa_video_frame_t frame{};
        status = pxa_video_frame_info(decoder(), &frame);
        if (status != PXA_STATUS_OK && status != PXA_STATUS_WOULD_BLOCK)
            co_return std::unexpected(pxa::Error(status));
        co_return !status;
    }
    pxa::Result<void> show() {
        if (const auto staged = pxa_video_prepare_surface(decoder()); staged)
            return std::unexpected(pxa::Error(staged));
        const auto status = pxa_video_present_surface(decoder(), frame_id_ + 1);
        if (status) return std::unexpected(pxa::Error(status));
        ++frame_id_;
        return {};
    }
    void rewind() {
        if (active()) (void)decoder_.reset();
    }
private:
    pxa::VideoDecoder decoder_;
    std::optional<pxa::SurfaceStream> surface_;
    std::vector<std::byte> packet_;
    uint16_t output_width_=0, output_height_=0, top_height_=0, bottom_top_=0;
    int controls_=-1;
    uint32_t max_packet_ = 0;
    uint64_t frame_id_ = 0;
};
} // namespace camera_media
