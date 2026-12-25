#pragma once
#include "speech.hpp"
#include <pxa/audio.hpp>
#include <pxa/assets.hpp>
#include <opus.h>
#include <cstring>

namespace tide {
// On small flash one indexed packet bank avoids two filesystem pages per
// take. Both languages share the decoder and one active packet buffer.
struct VoiceBank {
#include "generated/voice_bank.inc"
    static_assert(std::size(offsets) == speech::count + 1);
    static_assert(longest <= 32768);
    std::optional<pxa::AudioSession> channel;
    pxa::Context *ctx = nullptr;
    OpusDecoder *decoder = nullptr;
    std::array<std::byte, longest> compressed{};
    // Optional replay cache. No startup I/O, and incomplete or cancelled
    // reads are never exposed to the next take.
    std::span<std::byte> replay{};
    bool cached[speech::count]{};
    std::array<opus_int16, rate / 25> pcm{};
    unsigned pos = 0, size = 0, pcmStart = 0, pcmEnd = 0;
    int requested = -1, active = -1;
    bool loading = false, started = false;
    unsigned stalls = 0;
    ~VoiceBank() {
        if (decoder)
            opus_decoder_destroy(decoder);
    }
    pxa::Task<void> open(pxa::Context &context, const pxa::Permission &permission) {
        ctx = &context;
        auto dev = co_await context.audio().open_pcm(permission, rate, 1, true);
        if (dev) {
            channel.emplace(std::move(*dev));
        } else {
            auto fallback = co_await context.audio().open_pcm(permission, rate, 1);
            if (fallback)
                channel.emplace(std::move(*fallback));
        }
        if (channel && (co_await channel->graph(0))) {
            int error = 0;
            decoder = opus_decoder_create(rate, 1, &error);
        }
        if (!decoder)
            channel.reset();
        if (!channel)
            (void)ctx->log().write(pxa::LogLevel::warning, "Pier 03 speech channel unavailable");
        co_return pxa::Result<void>{};
    }
    bool waiting() const { return channel && requested >= 0 && (loading || !started); }
    pxa::Task<void> fetch() {
        // A tap can select the next cue while the SD/flash read is pending.
        // Drain the obsolete request before reusing the same buffer.
        if (active >= 0)
            (void)co_await channel->flush();
        while (requested >= 0) {
            int id = requested;
            unsigned start = offsets[id], bytes = offsets[id + 1] - start, n = 0;
            unsigned busy = 0;
            if (cached[id]) {
                std::memcpy(compressed.data(), replay.data() + start, bytes);
                n = bytes;
            }
            while (n < bytes && requested == id && bytes <= compressed.size()) {
                unsigned part = std::min(4064u, bytes - n);
                auto result = co_await ctx->assets().read("assets/voices.bin", start + n,
                                                          std::span(compressed).subspan(n, part));
                if (!result && result.error() == pxa::Error::would_block && ++busy < 6)
                    continue;
                if (!result || result->bytes != part || result->total_bytes != offsets[speech::count])
                    break;
                n += part;
            }
            if (requested != id)
                continue;
            if (!cached[id] && n && n == bytes && start + n <= replay.size()) {
                std::memcpy(replay.data() + start, compressed.data(), n);
                cached[id] = true;
            }
            opus_decoder_ctl(decoder, OPUS_RESET_STATE);
            size = n == bytes ? bytes : 0;
            if (!size)
                (void)ctx->log().write(pxa::LogLevel::warning, "Pier 03 voice read failed");
            break;
        }
        active = requested;
        pos = pcmStart = pcmEnd = 0;
        if (active < 0)
            size = 0;
        loading = false;
        pump();
        co_return pxa::Result<void>{};
    }
    void play(int id) {
        if (!channel)
            return;
        if (requested == id) {
            pump();
            return;
        }
        requested = id;
        stalls = 0;
        started = false;
        if (!loading) {
            loading = true;
            if (!ctx->tasks().start(fetch())) {
                loading = false;
                requested = -1;
                size = pcmEnd = 0;
            }
        }
    }
    void pump() {
        if (!channel || loading || active < 0)
            return;
        for (int i = 0; i < 24; i++) {
            if (pcmStart == pcmEnd) {
                if (pos == size) {
                    started = true;
                    return;
                }
                unsigned bytes = std::to_integer<unsigned>(compressed[pos++]);
                int n =
                    bytes && pos + bytes <= size
                        ? opus_decode(decoder,
                                      reinterpret_cast<const unsigned char *>(compressed.data() + pos),
                                      bytes, pcm.data(), int(pcm.size()), 0)
                        : -1;
                if (n != int(pcm.size())) {
                    (void)ctx->log().write(pxa::LogLevel::warning, "Pier 03 invalid speech packet");
                    pos = size;
                    started = true;
                    return;
                }
                pos += bytes;
                pcmStart = 0;
                pcmEnd = unsigned(n);
            }
            auto packet = std::span(pcm).subspan(pcmStart, std::min(rate / 50, pcmEnd - pcmStart));
            auto accepted = channel->write_pcm(std::as_bytes(packet));
            if (!accepted && accepted.error() == pxa::Error::would_block && ++stalls < 30)
                return;
            if (!accepted || !*accepted || *accepted % 2) {
                (void)ctx->log().write(pxa::LogLevel::warning, "Pier 03 speech playback failed");
                pos = size;
                pcmStart = pcmEnd = 0;
                started = true;
                return;
            }
            if (!started) {
                char msg[64];
                std::snprintf(msg, sizeof(msg), "Pier 03 voice id=%d bytes=%u", active, size);
                (void)ctx->log().write(pxa::LogLevel::info, msg);
            }
            started = true;
            stalls = 0;
            pcmStart += *accepted / 2;
        }
    }
};
} // namespace tide
