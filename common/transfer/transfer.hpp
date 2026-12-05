// SPDX-License-Identifier: MIT
#pragma once
#include <pxa_fs_roots.h>
#include <pxa_permission.h>
#include <pxa_network.h>
#include <pxa_resource.h>
#include "../../bilibili/vendor/qrcodegen/qrcodegen.h"
#include <array>
#include <string>
#include <string_view>

namespace media {
// Owned only while the transfer screen is open. Call from the Guest event loop.
class Transfer {
  public:
    using Filter = bool (*)(std::string_view);
    explicit Transfer(Filter filter, std::string_view extensions, bool use_private = false);
    virtual ~Transfer();
    Transfer(const Transfer &) = delete;
    bool event(const pxa_event_t &);
    static bool orphan(const pxa_event_t &);
    void tick();
    const auto &destination() const { return grant; }
    bool has_peer() const { return peer != 0; }
    bool serving() const { return !address.empty(); }
    // A trusted picker or permission dialog can temporarily cover the player.
    bool pause_for_prompt();
    void resume();
    unsigned revision = 1, saved = 0;
    std::string address, code, message;
    std::array<uint8_t, qrcodegen_BUFFER_LEN_FOR_VERSION(4)> qr{};
    template <class Rect> void draw_qr(int x, int y, int module, uint32_t density, Rect rect) const {
        if (!serving())
            return;
        // Canvas snaps a rectangle's origin and length separately. Cover the
        // span between snapped grid edges so touching modules have no seams.
        auto span = [density](int start, int length) {
            auto pixel = [density](int coord) { return int64_t(coord) * density >> 16; };
            int64_t pixels = pixel(start + length) - pixel(start);
            return int(((pixels << 16) + density - 1) / density);
        };
        int n = qrcodegen_getSize(qr.data());
        rect(x, y, (n + 8) * module, (n + 8) * module, true);
        for (int row = 0; row < n; ++row)
            for (int col = 0; col < n;) {
                if (!qrcodegen_getModule(qr.data(), col, row)) {
                    ++col;
                    continue;
                }
                int start = col++;
                while (col < n && qrcodegen_getModule(qr.data(), col, row))
                    ++col;
                int left = x + (4 + start) * module;
                int top = y + (4 + row) * module;
                rect(left, top, span(left, (col - start) * module), span(top, module), false);
            }
    }

  protected:
    virtual void peer_closed() {}
    static uint64_t detached_token();
    void opened_directory(uint64_t handle);
    virtual bool serve_files(std::string_view, std::string_view, std::string_view) { return false; }
    virtual bool custom_result(const pxa_event_t &) { return false; }
    virtual bool finish_upload() { return false; }
    virtual std::string_view web_page() const;
    virtual void append_entry(const pxa_fs_directory_result_t &);
    void opened_file(uint64_t handle, uint64_t size, bool receiving);
    void uploaded(int status);
    static std::string decode_name(std::string_view);
    static std::string encode_name(std::string_view);
    bool private_share;
    enum class Work { fs_permission, picker, net_permission, listen, list_root, entry, upload, download, custom };
    enum class Phase { idle, headers, receive, send, list, download, drain };
    Filter supported;
    std::string_view extensions;
    uint64_t fs_permission = 0, net_permission = 0, root = 0, listener = 0, peer = 0, file = 0, cursor = 0;
    uint64_t pending = 0, wait = 0, remaining = 0, expected = 0, activity = 0, session_activity = 0;
    bool foreground = true;
    unsigned failed_pairs = 0;
    Work work{};
    Phase phase = Phase::idle, after_send = Phase::drain;
    std::array<uint8_t, 16> grant{};
    std::array<uint8_t, 8192> buffer{};
    size_t first = 0, end = 0, sent = 0;
    std::string headers, output, cookie;
    uint64_t request(Work);
    void acquire(Work, const char *, const char *);
    void advance_setup();
    void fail(int);
    void drop_peer();
    void run();
    void arm(uint64_t, uint32_t);
    void route();
    void respond(int, std::string_view, std::string_view = {}, std::string_view = {});
    void queue(std::string, Phase);
    void next_entry();
};
} // namespace media
