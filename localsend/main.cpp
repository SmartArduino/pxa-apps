// SPDX-License-Identifier: MIT
#include "tls.hpp"
#include <pxa/ui_layout.hpp>
#include "scroll_list.hpp"
#include <deque>
#include <pxa/ui_environment.hpp>
#include <algorithm>
#include <array>
#include <cstdio>

namespace ls {
using namespace pxa;
using namespace pxa::ui;
using namespace pxa::ui::literals;
static std::string address(const NetworkEndpoint &ep) {
    char buf[24];
    snprintf(buf, sizeof buf, "%u.%u.%u.%u", unsigned(ep.address[0]), unsigned(ep.address[1]),
             unsigned(ep.address[2]), unsigned(ep.address[3]));
    return buf;
}
static std::string bytes_label(uint64_t n) {
    if (n < 1024)
        return std::to_string(n) + " B";
    if (n < 1024 * 1024)
        return std::to_string(n / 1024) + " KiB";
    return std::to_string(n / (1024 * 1024)) + " MiB";
}
struct Session {
    std::string id, ip, certificate;
    std::vector<Item> items;
    uint64_t activity = now_ms();
    uint64_t total_bytes = 0, next_progress = 0;
    bool progress_dirty = false;
    int decision = 0;
};
struct LocalSend {
    static constexpr game::LoopOptions loop_options{.frame_period_ms = 32};
    Context *ctx = nullptr;
    Environment<> env;
    Identity identity;
    Permission listen_perm, udp_perm, send_perm, folder_perm;
    Listener listener;
    DatagramSocket udp;
    Directory folder, file_cursor;
    std::array<std::byte, 16> grant{};
    std::array<std::unique_ptr<Channel>, 4> channels;
    std::unique_ptr<Channel> registration_channel;
    bool registering = false, registration_denied = false;
    uint64_t next_broadcast = 0, broadcast_again = 0, announcement_window = 0;
    struct CallbackAddress { std::string ip; uint64_t expires; bool pending; };
    std::deque<CallbackAddress> callback_addresses;
    std::shared_ptr<Session> session;
    std::vector<Peer> peers;
    size_t selected_peer = 0;
    std::string filename;
    std::string model;
    State<std::string> model_label{""};
    uint64_t next_announce = 0;
    bool choosing = false, listing = false, sending = false, network_setup = false;
    bool stop_send = false, accepting = false;
    State<bool> can_cancel{false}, receiving_page{false};
    State<int> receive_percent{0};
    State<std::string> percent_label{""}, received_size{""}, received_files{""};
    State<std::string> device_name{"本机设备"}, endpoint{"正在连接"}, status{"正在加载设备身份"},
        file_label{"选择文件"}, offer_label{""}, offer_from{""}, offer_summary{""};
    struct Choice { std::string name; uint64_t size; };
    std::deque<Choice> files;
    ListState rows;
    size_t file_base = 0, known_files = 0, wanted = SIZE_MAX;
    bool file_eof = false, file_failed = false, receiving_udp = false, alias_loaded = false, saving_name = false;
    uint32_t file_epoch = 0, row_epoch = 0;
    uint64_t discovery_until = 0;
    State<bool> feedback{true}, browsing{false}, file_picker{false}, detail_page{false}, empty_list{true};
    State<bool> rename_page{false}, home_page{true}, send_page{false}, confirm{false}, address_page{false};
    State<std::string> list_note{"未发现设备"}, edit_name{""}, target_ip{""};
    TextInputRef name_input;
    enum class Panel { home, send, incoming, receiving, address, files, rename };
    Panel current = Panel::home;
    void sync_rows(bool reset = false) {
        const auto count = current == Panel::files ? known_files + (!file_eof && !file_failed)
                         : current == Panel::send ? peers.size() : 0;
        if (reset) { ++row_epoch; rows.invalidate(); }
        rows.set_count(static_cast<uint32_t>(count));
        empty_list.set(!count || (current == Panel::files && file_failed));
        if (current == Panel::send)
            list_note.set(discovery_until ? "正在查找附近设备…" : "未发现设备，可点 + 按 IP 添加");
        else if (current == Panel::files)
            list_note.set(file_failed ? "读取失败，请重新打开文件夹" : "文件夹中没有文件");
    }
    void panel(Panel p) {
        if (current == Panel::files && p != current) {
            ++file_epoch;
            file_cursor = {};
            files.clear();
            wanted = SIZE_MAX;
        }
        // The host animates file scrolling independently. Keep network housekeeping
        // active without waking the interpreter at animation frequency on this page.
        if ((current == Panel::files) != (p == Panel::files))
            (void)ctx->clock().set_period(p == Panel::files ? 128 : loop_options.frame_period_ms);
        current = p;
        browsing.set(p == Panel::send || p == Panel::files);
        file_picker.set(p == Panel::files);
        detail_page.set(p == Panel::address || p == Panel::rename || p == Panel::incoming);
        rename_page.set(p == Panel::rename);
        feedback.set(p == Panel::home);
        sync_rows(true);
        home_page.set(p == Panel::home);
        send_page.set(p == Panel::send);
        confirm.set(p == Panel::incoming);
        receiving_page.set(p == Panel::receiving);
        address_page.set(p == Panel::address);
    }
    void report(std::string s) {
        (void)ctx->log().write(LogLevel::info, s);
        status.set(std::move(s));
        feedback.set(current == Panel::home || current == Panel::send || current == Panel::address || current == Panel::rename);
    }
    void start(Task<void> t) {
        auto r = ctx->tasks().start(std::move(t));
        if (!r)
            on_error(*ctx, r.error());
    }
    void on_error(Context &, Error e) { report("操作失败 (" + std::to_string(int(e)) + ")"); }
    Result<void> on_start(Context &c, std::span<const std::byte> config) {
        ctx = &c;
        auto init = env.initialize(config);
        if (!init)
            return init;
        return c.tasks().start(start_network());
    }
    void on_foreground(Context &c) {
        (void)c.window().fullscreen();
        (void)c.window().keep_screen_on(true);
        if (udp) announce();
    }
    Result<bool> on_event(Context &, const Event &e) { return env.update(e); }
    Task<void> start_network() {
        if (network_setup || listener)
            co_return Result<void>{};
        network_setup = true;
        auto r = co_await setup();
        network_setup = false;
        if (!r)
            report("网络不可用，请连接 Wi-Fi 后点发现设备 (" + std::to_string(int(r.error())) + ")");
        co_return Result<void>{};
    }
    Task<void> setup() {
        auto id = identity.fingerprint.empty() ? co_await identity.load(*ctx) : Result<void>{};
        if (!id) {
            report("设备身份加载失败 (" + (identity.detail.empty() ? std::to_string(int(id.error())) : identity.detail) + ")");
            co_return Result<void>{};
        }
        if (model.empty()) {
            auto runtime = co_await ctx->device().runtime_info();
            model = runtime ? std::string(runtime->target.view()) : "PXA";
#ifdef LOCALSEND_BOARD_MODEL
            if (!runtime || runtime->target.view().starts_with("esp32")) {
                model = LOCALSEND_BOARD_MODEL;
                model_label.set("设备型号 · " + model);
            } else
#endif
                model_label.set(runtime ? "运行目标 · " + model : "设备型号未知");
        }
        if (!alias_loaded) {
            std::array<std::byte, 96> saved_name{};
            auto saved = co_await ctx->storage().get("device-name", saved_name);
            if (!alias_loaded) {
                const auto alias = saved && *saved && *saved <= saved_name.size()
                    ? std::string(reinterpret_cast<char *>(saved_name.data()), *saved)
                    : (model == "PXA" ? "PXA " + identity.fingerprint.substr(0, 6) : model);
                device_name.set(alias);
                alias_loaded = true;
            }
        }
        auto p = co_await ctx->permissions().acquire("net.listen", "local-network");
        if (!p)
            co_return std::unexpected(p.error());
        listen_perm = std::move(*p);
        NetworkOptions opts;
        opts.bind.port = 53317;
        opts.buffer_bytes = 16384;
        opts.max_items = 4;
        auto l = co_await ctx->network().listen(listen_perm, opts);
        if (!l) {
            report("无法监听 53317，请检查 Wi-Fi 和端口占用");
            co_return Result<void>{};
        }
        listener = std::move(*l);
        auto ep = listener.local_endpoint();
        if (!ep)
            co_return std::unexpected(ep.error());
        endpoint.set(address(*ep));
        (void)ctx->log().write(LogLevel::info, "LocalSend HTTPS " + address(*ep) + ":53317");
        p = co_await ctx->permissions().acquire("net.datagram", "network");
        if (p) {
            udp_perm = std::move(*p);
            NetworkOptions options;
            options.bind.port = 53317;
            options.broadcast = true;
            auto d = co_await ctx->network().bind_datagram(udp_perm, options);
            if (!d) d = co_await ctx->network().bind_datagram(udp_perm);
            if (d) {
                udp = std::move(*d);
                announce();
            }
        }
        // Recover an explicit folder choice if the Host still recognizes it.
        auto saved = co_await ctx->storage().get("folder", grant);
        if (saved && *saved == grant.size()) {
            auto access = co_await ctx->permissions().acquire("fs.user-directory", "read-write");
            if (access) {
                folder_perm = std::move(*access);
                auto d = co_await ctx->fs().open_grant(folder_perm, grant);
                if (d)
                    folder = std::move(*d);
            }
        }
        report(folder ? "等待接收" : "请选择收发文件夹");
        co_return Result<void>{};
    }
    bool announce(bool explicit_refresh = true) {
        const auto now = now_ms();
        // Net 0.7 cannot subscribe to the LocalSend multicast group. A peer
        // which opens its scanner after us must hear a fresh announcement.
        next_announce = now + 6500;
        if (!udp)
            return false;
        announcement_window = now_ms() + 4500;
        auto msg = info(identity.fingerprint, device_name.get(), model, true);
        const bool multicast = send_discovery(NetworkEndpoint::ipv4(224, 0, 0, 167, 53317), msg);
        // A listener on both addresses dials back for each announcement. Give its
        // first TLS handshake time to finish before announcing to broadcast peers.
        if (multicast) {
            if (explicit_refresh || now >= broadcast_again) {
                next_broadcast = now + 1800;
                broadcast_again = now + 30000;
            }
            return true;
        }
        next_broadcast = 0;
        return send_discovery(NetworkEndpoint::ipv4(255, 255, 255, 255, 53317), msg);
    }
    bool send_discovery(const NetworkEndpoint &destination, const std::string &msg) {
        std::array<std::byte, 1232> scratch{};
        return bool(udp.send_to(destination, std::as_bytes(std::span(msg)), scratch));
    }
    Task<void> read_discovery() {
        receiving_udp = true;
        std::array<std::byte, 1224> buffer{};
        auto packet = co_await udp.receive_from(buffer);
        receiving_udp = false;
        if (!packet || !udp || packet->source.family != 4) co_return Result<void>{};
        auto payload = packet->payload;
        auto json = parse({reinterpret_cast<const char *>(payload.data()), payload.size()});
        auto peer = device(json.get(), address(packet->source));
        if (!peer || peer->fingerprint == identity.fingerprint) co_return Result<void>{};
        const auto *flag = cJSON_GetObjectItemCaseSensitive(json.get(), "announce");
        remember(*peer, !cJSON_IsFalse(flag));
        co_return Result<void>{};
    }
    void edit_device_name() {
        edit_name.set(device_name.get());
        panel(Panel::rename);
    }
    Task<void> save_name() {
        if (saving_name) co_return Result<void>{};
        std::string name = edit_name.get();
        const auto first = name.find_first_not_of(" ");
        if (first != name.npos) name = name.substr(first, name.find_last_not_of(" ") - first + 1);
        if (first == name.npos || name.size() > 96 || std::any_of(name.begin(), name.end(),
            [](unsigned char c) { return c < 32 || c == 127; })) {
            report("请输入有效的设备名称"); co_return Result<void>{};
        }
        saving_name = true;
        (void)name_input.hide_keyboard();
        std::array<std::byte, 128> record{};
        auto saved = co_await ctx->storage().set("device-name", std::as_bytes(std::span(name)), record);
        saving_name = false;
        if (!saved) { report("保存名称失败，请重试"); co_return Result<void>{}; }
        alias_loaded = true;
        device_name.set(std::move(name));
        if (udp) announce();
        if (current == Panel::rename) { panel(Panel::home); report("设备名称已更新"); }
        co_return Result<void>{};
    }
    void on_background(Context &c) {
        (void)c.window().keep_screen_on(false);
        // A system picker or permission prompt may temporarily cover the page.
        if (session)
            end_session("已取消接收");
    }
    void on_frame(Context &, game::FrameTick) {
        if (current == Panel::files && !listing && wanted != SIZE_MAX) {
            const size_t index = std::exchange(wanted, SIZE_MAX);
            start(read_files(index, file_epoch));
        }
        if (udp && !receiving_udp) start(read_discovery());
        if (discovery_until && now_ms() >= discovery_until) {
            discovery_until = 0;
            const auto previous = peers.size();
            if (!sending) std::erase_if(peers, [](const Peer &p) { return now_ms() - p.last_seen > 120000; });
            sync_rows(previous != peers.size());
            if (current == Panel::send && status.get() == "正在刷新附近设备") feedback.set(false);
        }
        if (udp && next_broadcast && now_ms() >= next_broadcast) {
            next_broadcast = 0;
            send_discovery(NetworkEndpoint::ipv4(255, 255, 255, 255, 53317),
                           info(identity.fingerprint, device_name.get(), model, true));
        }
        if (!registering && !registration_denied && !sending && !session && ctx->foreground()) {
            std::erase_if(callback_addresses, [](const auto &a) { return now_ms() >= a.expires; });
            for (auto &peer : peers) {
                if (!peer.registration_pending) continue;
                peer.registration_pending = false;
                peer.last_registration = now_ms();
                start(register_back(peer));
                break;
            }
            for (auto &a : callback_addresses) {
                if (registering || !a.pending) continue;
                a.pending = false;
                if (!std::any_of(peers.begin(), peers.end(), [&](const Peer &p) { return p.ip == a.ip; }))
                    start(register_back(Peer{{}, a.ip, {}, 53317, true}));
                break;
            }
        }
        if (registration_channel) registration_channel->tick();
        if (udp && !session && !sending && ctx->foreground() && now_ms() >= next_announce)
            announce(false);
        if (session && current == Panel::receiving && session->progress_dirty &&
            now_ms() >= session->next_progress)
            update_receive_progress(*session);
        if (session && now_ms() - session->activity > 120000)
            end_session("接收请求已过期");
        for (auto &c : channels)
            if (c)
                c->tick();
        ctx->tasks().reap();
        if (listener && !accepting) {
            // Stop accepting when all readers are busy. Keep the last channel
            // available for an outgoing request and let TCP queue the next peer.
            auto end = channels.end() - 1;
            auto slot = std::find(channels.begin(), end, nullptr);
            if (slot != end)
                start(accept_one(*slot));
        }
    }
    void update_receive_progress(Session &job) {
        uint64_t written = 0;
        size_t saved = 0;
        for (const auto &item : job.items) {
            written += item.written;
            saved += item.done;
        }
        // Count zero-byte batches by files. Reserve completion for verified,
        // published files, including when all the payload bytes have arrived.
        const double fraction = job.total_bytes ? double(written) / job.total_bytes
                                                : double(saved) / job.items.size();
        const int percent = saved == job.items.size() ? 100 : std::min(99, int(fraction * 100));
        receive_percent.set(percent);
        percent_label.set(std::to_string(percent) + "%");
        received_size.set(bytes_label(written) + " / " + bytes_label(job.total_bytes));
        received_files.set("已保存 " + std::to_string(saved) + " / " +
                           std::to_string(job.items.size()) + " 个文件");
        job.progress_dirty = false;
        job.next_progress = now_ms() + 200;
    }
    void end_session(const std::string &message) {
        session.reset();
        can_cancel.set(false);
        panel(Panel::home);
        report(message);
    }
    Task<void> choose_folder() {
        if (!folder_perm) {
            auto p = co_await ctx->permissions().acquire("fs.user-directory", "read-write");
            if (!p)
                co_return std::unexpected(p.error());
            folder_perm = std::move(*p);
        }
        // The C++ directory picker currently requests read-only rights. Use the
        // public FS request with READ | ENUMERATE | WRITE | CREATE.
        constexpr std::string_view reason = "选择保存接收文件和读取发送文件的目录";
        std::array<std::byte, 18 + reason.size()> packet{};
        wire::put64(packet.data(), folder_perm.handle());
        wire::put32(packet.data() + 8, 15);
        wire::put32(packet.data() + 12, 1);
        wire::put16(packet.data() + 16, reason.size());
        memcpy(packet.data() + 18, reason.data(), reason.size());
        auto ev = co_await ctx->request(5, 10, packet, true);
        if (!ev)
            co_return std::unexpected(ev.error());
        auto b = wire::result_body(ev->payload);
        if (!b)
            co_return std::unexpected(b.error());
        if (b->size() != 28)
            co_return std::unexpected(Error::protocol_error);
        auto picked = wire::result_resource<FileTag>(ctx->transport(), *b);
        std::array<std::byte, 16> chosen{};
        std::copy_n(b->begin() + 12, 16, chosen.begin());
        auto opened = co_await ctx->fs().open_grant(folder_perm, chosen);
        if (!opened)
            co_return std::unexpected(opened.error());
        auto meta = co_await opened->info();
        if (!meta || !meta->supports_staged_create())
            co_return std::unexpected(Error::unsupported);
        folder = std::move(*opened);
        grant = chosen;
        filename.clear();
        file_label.set("选择文件");
        std::array<std::byte, 64> record{};
        auto saved = co_await ctx->storage().set("folder", grant, record);
        report(saved ? "收发文件夹已就绪" : "文件夹仅本次有效");
        co_return Result<void>{};
    }
    Task<void> pick() {
        if (choosing || sending || session || listing)
            co_return Result<void>{};
        choosing = true;
        auto r = co_await choose_folder();
        choosing = false;
        if (r && (send_page.get() || current == Panel::files)) open_files();
        if (!r)
            report(r.error() == Error::cancelled
                       ? "已取消选择"
                       : "无法使用所选文件夹 (" + std::to_string(int(r.error())) + ")");
        co_return Result<void>{};
    }
    void open_files() {
        if (sending || choosing || session) return;
        if (!folder) { start(pick()); return; }
        ++file_epoch;
        files.clear();
        file_cursor = {};
        file_base = known_files = 0;
        file_eof = file_failed = false;
        wanted = 0;
        panel(Panel::files);
    }
    bool cached(size_t i) const { return i >= file_base && i - file_base < files.size(); }
    Task<void> read_files(size_t index, uint32_t epoch) {
        listing = true;
        // Retain a window of names. Successive forward swipes continue the same directory cursor.
        // A jump outside the window repositions asynchronously; drawing never reads storage.
        constexpr size_t batch = 24, capacity = 192;
        size_t skip = 0;
        if (index < file_base || index > file_base + files.size()) {
            file_base = index > batch ? index - batch : 0;
            skip = file_base;
            files.clear();
            file_cursor = {};
        }
        Directory dir = std::move(file_cursor);
        if (!dir) {
            auto opened = co_await ctx->fs().open_grant(folder_perm, grant);
            if (opened) dir = std::move(*opened);
        }
        bool eof = false, failed = !dir;
        size_t added = 0;
        while (dir && epoch == file_epoch && (skip || added < batch || !cached(index))) {
            auto row = co_await dir.next();
            if (epoch != file_epoch) break;
            if (!row) { failed = true; break; }
            if (!*row) { eof = true; break; }
            const auto &f = **row;
            if (f.info.kind != FileKind::regular || !safe_name(f.bytes)) continue;
            if (skip) { --skip; continue; }
            if (files.size() == capacity) { files.pop_front(); ++file_base; }
            files.push_back({f.bytes, f.info.size});
            ++added;
        }
        if (epoch == file_epoch) {
            file_cursor = std::move(dir);
            const size_t end = file_base + files.size();
            known_files = eof ? end : std::max(known_files, end);
            if (eof) file_eof = true;
            file_failed = failed;
            rows.invalidate();
            sync_rows();
        }
        listing = false;
        co_return Result<void>{};
    }
    uint64_t row_key(uint32_t i) {
        bool ready = current != Panel::files || cached(i);
        if (current == Panel::files && !listing && !file_failed) {
            if (!ready) wanted = std::min(wanted, size_t(i));
            else if (!file_eof && i + 5 >= known_files) wanted = std::min(wanted, known_files);
        }
        return (uint64_t(row_epoch) << 32) | (uint64_t(i) << 1) | unsigned(ready);
    }
    void select_row(uint64_t key) {
        if (uint32_t(key >> 32) != row_epoch || sending || session) return;
        const size_t i = uint32_t(key) >> 1;
        if (current == Panel::files && cached(i)) {
            const auto &f = files[i - file_base];
            filename = f.name;
            file_label.set(f.name + " · " + bytes_label(f.size));
            panel(Panel::send);
        } else if (current == Panel::send && i < peers.size()) {
            if (filename.empty()) { open_files(); return; }
            selected_peer = i;
            start(send());
        }
    }
    void remember(Peer p, bool register_back = false) {
        if (p.fingerprint == identity.fingerprint) return;
        auto it = std::find_if(peers.begin(), peers.end(), [&](const Peer &old) {
            return old.tls == p.tls && old.fingerprint == p.fingerprint;
        });
        if (it != peers.end()) {
            const bool changed = it->alias != p.alias || it->ip != p.ip || it->port != p.port || it->model != p.model;
            p.last_registration = changed ? 0 : it->last_registration;
            p.registration_pending = it->registration_pending;
            if (register_back && (!p.last_registration || now_ms() - p.last_registration >= 12000))
                p.registration_pending = true;
            p.last_seen = now_ms();
            *it = std::move(p);
            if (changed && current == Panel::send) sync_rows(true);
        } else if (peers.size() < 32) {
            p.registration_pending = register_back;
            p.last_seen = now_ms();
            peers.push_back(std::move(p));
            if (current == Panel::send) sync_rows();
        }
    }
    Task<void> accept_one(std::unique_ptr<Channel> &slot) {
        accepting = true;
        auto s = co_await listener.accept();
        accepting = false;
        if (!s) {
            listener = Listener{};
            udp = DatagramSocket{};
            peers.clear();
            callback_addresses.clear();
            selected_peer = 0;
            if (current == Panel::send) sync_rows(true);
            endpoint.set("等待网络");
            report("网络已断开，重连后点发现设备");
            co_return Result<void>{};
        }
        auto ep = s->peer_endpoint();
        if (ep && ctx->foreground()) {
            slot = std::make_unique<Channel>(std::move(*s));
            co_await incoming(*slot, address(*ep));
            slot.reset();
        }
        co_return Result<void>{};
    }
    Task<void> incoming(Channel &c, std::string ip) {
        const bool after_announcement = now_ms() < announcement_window;
        auto tls = co_await c.handshake(identity, true, {});
        if (tls) {
            auto h = co_await c.head(false);
            if (h) {
                auto served = co_await route(c, *h, ip);
                if (!served && !c.cancelled)
                    (void)co_await c.reply(400);
                co_return Result<void>{};
            }
        }
        // A desktop can close its discovery connection before it sends HTTP.
        // Only probe the connecting address after our announcement and after
        // the TLS server sent a handshake flight. Keep hints out of the UI.
        if (after_announcement && listener && callback_addresses.size() < 8) {
            const auto stats = c.socket.stats();
            if (stats && stats->sent_bytes > 256 &&
                std::none_of(callback_addresses.begin(), callback_addresses.end(),
                             [&](const auto &a) { return a.ip == ip; }))
                callback_addresses.push_back({std::move(ip), now_ms() + 30000, true});
        }
        co_return Result<void>{};
    }
    Task<void> route(Channel &c, const Head &h, const std::string &ip) {
        std::string_view path(h.target);
        path = path.substr(0, path.find('?'));
        if (!path.starts_with(api))
            co_return co_await c.reply(404);
        path.remove_prefix(api.size());
        if (path == "info" && h.method == "GET")
            co_return co_await c.reply(200, info(identity.fingerprint, device_name.get(), model));
        if (h.method != "POST")
            co_return co_await c.reply(405);
        if (path == "register" || path == "prepare-upload") {
            auto body = co_await c.json_body(h);
            if (!body)
                co_return co_await c.reply(400);
            auto json = parse(*body);
            auto p = device(
                path == "register" ? json.get() : cJSON_GetObjectItemCaseSensitive(json.get(), "info"), ip);
            if (!p)
                co_return co_await c.reply(400);
            if (!c.remote_cert.empty() && p->fingerprint != c.remote_cert)
                co_return co_await c.reply(403);
            if (path == "register") {
                remember(*p, true);
                co_return co_await c.reply(200, info(identity.fingerprint, device_name.get(), model));
            }
            if (session || choosing || sending || !ctx->foreground())
                co_return co_await c.reply(409);
            if (!folder) {
                report("请选择收发文件夹后让对方重试");
                co_return co_await c.reply(403);
            }
            auto files = offer(cJSON_GetObjectItemCaseSensitive(json.get(), "files"));
            if (files.empty())
                co_return co_await c.reply(400);
            auto job = std::make_shared<Session>();
            job->ip = ip;
            job->certificate = c.remote_cert;
            job->items = std::move(files);
            job->id = random_id();
            if (job->id.empty())
                co_return co_await c.reply(500);
            std::string tokens;
            for (auto &f : job->items) {
                f.token = random_id();
                if (f.token.empty())
                    co_return co_await c.reply(500);
                if (!tokens.empty())
                    tokens += ',';
                tokens += quote(f.id) + ":" + quote(f.token);
                job->total_bytes += f.size;
            }
            session = job;
            panel(Panel::incoming);
            std::string names;
            for (const auto &f : job->items) {
                if (names.size() + f.name.size() > 480) {
                    names += "…\n";
                    break;
                }
                names += f.name + "\n";
            }
            offer_from.set(p->alias);
            offer_summary.set(std::to_string(job->items.size()) + " 个文件 · " + bytes_label(job->total_bytes));
            if (!names.empty() && names.back() == '\n') names.pop_back();
            offer_label.set(std::move(names));
            report("等待确认接收");
            c.deadline = now_ms() + 120000;
            while (!job->decision && session == job) {
                if (!ctx->foreground() || !(co_await Channel::Tick{c}))
                    break;
                auto state = c.socket.state();
                if (!state || !*state)
                    break;
            }
            if (job->decision != 1 || session != job) {
                if (session == job)
                    end_session("已拒绝接收");
                co_return co_await c.reply(403);
            }
            update_receive_progress(*job);
            panel(Panel::receiving);
            job->activity = now_ms();
            can_cancel.set(true);
            report("等待对方上传");
            auto r =
                co_await c.reply(200, "{\"sessionId\":" + quote(job->id) + ",\"files\":{" + tokens + "}}");
            if (!r && session == job)
                end_session("发送方已断开");
            co_return r;
        }
        if (path != "cancel" && path != "upload")
            co_return co_await c.reply(404);
        auto job = session;
        if (!job || job->ip != ip || job->certificate != c.remote_cert ||
            param(h.target, "sessionId") != job->id)
            co_return co_await c.reply(403);
        if (path == "cancel") {
            end_session("对方已取消");
            co_return co_await c.reply(200);
        }
        auto id = param(h.target, "fileId"), token = param(h.target, "token");
        auto f =
            std::find_if(job->items.begin(), job->items.end(), [&](const Item &v) { return v.id == id; });
        if (job->decision != 1 || f == job->items.end() || token != f->token || f->done)
            co_return co_await c.reply(403);
        if (f->uploading)
            co_return co_await c.reply(409);
        if ((h.has_length && h.length != f->size) || (!h.has_length && !h.chunked && f->size))
            co_return co_await c.reply(400);
        f->uploading = true;
        auto code = co_await receive_file(c, h, job, *f);
        f->uploading = false;
        if (session == job) {
            f->done = code && *code == 200;
            if (!f->done) {
                f->written = 0;
                report("文件未保存 · " + f->name);
            } else {
                auto next = std::find_if(job->items.begin(), job->items.end(),
                                         [](const Item &item) { return item.uploading; });
                if (next != job->items.end()) status.set(next->name);
                else status.set("等待下一个文件");
            }
            update_receive_progress(*job);
            if (std::all_of(job->items.begin(), job->items.end(), [](const auto &i) { return i.done; }))
                end_session("已接收 " + std::to_string(job->items.size()) + " 个文件");
        }
        co_return co_await c.reply(code ? *code : 500);
    }
    struct Writer {
        LocalSend &app;
        Session &job;
        File &file;
        Item &item;
        mbedtls_sha256_context hash{};
        Writer(LocalSend &a, Session &j, File &f, Item &i) : app(a), job(j), file(f), item(i) { mbedtls_sha256_init(&hash); }
        ~Writer() { mbedtls_sha256_free(&hash); }
        static bool append(void *state, std::string_view chunk) {
            auto &w = *static_cast<Writer *>(state);
            if (w.app.session.get() != &w.job)
                return false;
            w.job.activity = now_ms();
            if (mbedtls_sha256_update(&w.hash, reinterpret_cast<const unsigned char *>(chunk.data()),
                                      chunk.size()))
                return false;
            while (!chunk.empty()) {
                auto bytes = w.file.write(std::as_bytes(std::span(chunk)));
                if (!bytes || !*bytes)
                    return false;
                w.item.written += *bytes;
                w.job.progress_dirty = true;
                chunk.remove_prefix(*bytes);
            }
            return true;
        }
    };
    Task<int> receive_file(Channel &c, const Head &h, const std::shared_ptr<Session> &job, Item &f) {
        auto dest = co_await folder.open(f.name, OpenMode::staged_create);
        if (!dest)
            co_return dest.error() == Error::busy ? 409 : 500;
        if (session != job) co_return 403;
        status.set(f.name);
        Writer w(*this, *job, *dest, f);
        if (mbedtls_sha256_starts(&w.hash, 0))
            co_return 500;
        auto size = co_await c.body(h, f.size, &w, Writer::append);
        if (session != job)
            co_return 403;
        if (!size || *size != f.size)
            co_return 400;
        unsigned char digest[32];
        if (mbedtls_sha256_finish(&w.hash, digest))
            co_return 500;
        if (!f.digest.empty() && hex(digest, 32) != f.digest)
            co_return 422;
        auto done = dest->publish(f.size);
        co_return done ? 200 : done.error() == Error::busy ? 409 : 500;
    }
    Task<void> connect_peer(const Peer &peer, std::unique_ptr<Channel> &c, bool discovery = false) {
        auto s = co_await ctx->network().connect("tcp://" + peer.ip + ":" + std::to_string(peer.port),
                                                 send_perm, {.buffer_bytes = 16384});
        if (!s)
            co_return std::unexpected(s.error());
        c = std::make_unique<Channel>(std::move(*s));
        if (peer.tls)
            co_return co_await c->handshake(identity, false, peer.fingerprint, discovery);
        co_return Result<void>{};
    }
    std::string request(const Peer &p, const std::string &route, uint64_t length, bool binary = false) {
        return "POST " + std::string(api) + route + " HTTP/1.1\r\nHost: " + p.ip + ":" +
               std::to_string(p.port) + "\r\nConnection: close\r\nContent-Type: " +
               (binary ? "application/octet-stream" : "application/json") +
               "\r\nContent-Length: " + std::to_string(length) + "\r\n\r\n";
    }
    Task<void> send_file(Peer peer, std::string name) {
        if (!send_perm) {
            auto p = co_await ctx->permissions().acquire("net.socket", "outbound");
            if (!p)
                co_return std::unexpected(p.error());
            send_perm = std::move(*p);
        }
        auto file = co_await folder.open(name);
        if (!file)
            co_return std::unexpected(file.error());
        auto size = co_await file->seek(0, SeekOrigin::end);
        if (!size)
            co_return std::unexpected(size.error());
        auto seek = co_await file->seek(0);
        if (!seek)
            co_return std::unexpected(seek.error());
        std::string id = random_id();
        if (id.empty())
            co_return std::unexpected(Error::internal);
        auto meta = "{\"info\":" + info(identity.fingerprint, device_name.get(), model) + ",\"files\":{" + quote(id) +
                    ":{\"id\":" + quote(id) + ",\"fileName\":" + quote(name) +
                    ",\"size\":" + std::to_string(*size) + ",\"fileType\":\"application/octet-stream\"}}}";
        auto &c = channels.back();
        report("正在连接 · " + peer.alias);
        auto connected = co_await connect_peer(peer, channels.back());
        if (!connected)
            co_return std::unexpected(connected.error());
        if (stop_send)
            co_return std::unexpected(Error::cancelled);
        auto written = co_await c->write(request(peer, "prepare-upload", meta.size()) + meta);
        if (!written)
            co_return std::unexpected(written.error());
        report("等待对方接收");
        c->deadline = now_ms() + 120000;
        auto h = co_await c->head(true);
        if (!h)
            co_return std::unexpected(h.error());
        if (h->status != 200) {
            report(h->status == 403   ? "对方已拒绝"
                   : h->status == 401 ? "对方要求 PIN，本版暂不支持"
                   : h->status == 204 ? "对方已处理请求"
                                      : "对方未就绪 (HTTP " + std::to_string(h->status) + ")");
            co_return Result<void>{};
        }
        auto body = co_await c->json_body(*h);
        if (!body)
            co_return std::unexpected(body.error());
        auto json = parse(*body);
        auto sid = field(json.get(), "sessionId"),
             token = field(cJSON_GetObjectItemCaseSensitive(json.get(), "files"), id.c_str());
        if (sid.empty() || token.empty() || sid.size() > 256 || token.size() > 256)
            co_return std::unexpected(Error::protocol_error);
        c.reset();
        auto result = co_await upload(peer, *file, *size,
                                      "upload?sessionId=" + encode(sid) + "&fileId=" + encode(id) +
                                          "&token=" + encode(token));
        if (!result) {
            c.reset();
            auto cancel = co_await connect_peer(peer, channels.back());
            if (cancel) {
                auto req = co_await c->write(request(peer, "cancel?sessionId=" + encode(sid), 0));
                if (req)
                    (void)co_await c->head(true);
            }
            co_return std::unexpected(result.error());
        }
        report("已发送 · " + name);
        co_return Result<void>{};
    }
    Task<void> upload(const Peer &p, File &file, uint64_t size, std::string route) {
        auto connected = co_await connect_peer(p, channels.back());
        if (!connected)
            co_return std::unexpected(connected.error());
        auto &c = *channels.back();
        if (stop_send)
            co_return std::unexpected(Error::cancelled);
        auto header = co_await c.write(request(p, route, size, true));
        if (!header)
            co_return std::unexpected(header.error());
        auto buf = std::make_unique<std::array<std::byte, 4096>>();
        uint64_t sent = 0, last = 0;
        while (sent < size) {
            auto n = file.read(std::span(*buf).first(std::min<uint64_t>(buf->size(), size - sent)));
            if (!n || !*n)
                co_return std::unexpected(Error::io_error);
            auto write = co_await c.write({reinterpret_cast<char *>(buf->data()), *n});
            if (!write)
                co_return std::unexpected(write.error());
            sent += *n;
            if (now_ms() - last > 300) {
                status.set("发送中 " + bytes_label(sent) + " / " + bytes_label(size));
                last = now_ms();
            }
        }
        auto h = co_await c.head(true);
        if (!h || h->status != 200)
            co_return std::unexpected(h ? Error::denied : h.error());
        co_return Result<void>{};
    }
    Task<void> send() {
        if (sending || listing || choosing || session)
            co_return Result<void>{};
        if (filename.empty() || selected_peer >= peers.size()) {
            report("请先选择文件和接收设备");
            co_return Result<void>{};
        }
        sending = true;
        stop_send = false;
        can_cancel.set(true);
        auto r = co_await send_file(peers[selected_peer], filename);
        channels.back().reset();
        sending = false;
        can_cancel.set(false);
        if (stop_send)
            report("已取消发送");
        else if (!r)
            report("发送中断 (" + std::to_string(int(r.error())) + ")");
        co_return Result<void>{};
    }
    Task<void> discover() {
        if (sending || session)
            co_return Result<void>{};
        std::string host = target_ip.get();
        uint64_t port = 53317;
        auto sep = host.find(':');
        if (sep != host.npos) {
            if (!decimal(std::string_view(host).substr(sep + 1), port) || !port || port > 65535)
                port = 0;
            host.resize(sep);
        }
        unsigned a, b, c, d;
        char extra;
        if (!port || std::sscanf(host.c_str(), "%3u.%3u.%3u.%3u%c", &a, &b, &c, &d, &extra) != 4 || a == 0 ||
            a >= 224 || b > 255 || c > 255 || d > 255 || host != address(NetworkEndpoint::ipv4(a, b, c, d))) {
            report("请输入 IPv4 地址，可附加端口号");
            co_return Result<void>{};
        }
        sending = true;
        report("正在连接 " + host);
        auto r = co_await register_address({{}, host, {}, uint16_t(port), true}, channels.back());
        channels.back().reset();
        sending = false;
        if (r) {
            panel(Panel::send);
            report("已添加设备");
        } else
            report("无法连接此 HTTPS 设备 (" + std::to_string(int(r.error())) + ")");
        co_return Result<void>{};
    }
    Task<void> register_back(Peer peer) {
        registering = true;
        const auto result = co_await register_address(peer, registration_channel, true);
        registration_channel.reset();
        registering = false;
        if (!result && udp) {
            send_discovery(NetworkEndpoint::ipv4(224, 0, 0, 167, 53317),
                           info(identity.fingerprint, device_name.get(), model, false));
        }
        co_return Result<void>{};
    }
    Task<void> register_address(Peer peer, std::unique_ptr<Channel> &channel, bool automatic = false) {
        if (!send_perm) {
            auto p = co_await ctx->permissions().acquire("net.socket", "outbound");
            if (!p) {
                if (automatic && p.error() == Error::denied) registration_denied = true;
                co_return std::unexpected(p.error());
            }
            registration_denied = false;
            send_perm = std::move(*p);
        }
        auto r = co_await connect_peer(peer, channel, peer.fingerprint.empty());
        if (!r)
            co_return r;
        auto &c = *channel;
        auto data = info(identity.fingerprint, device_name.get(), model);
        auto sent = co_await c.write(request(peer, "register", data.size()) + data);
        if (!sent)
            co_return sent;
        auto h = co_await c.head(true);
        if (!h || h->status != 200)
            co_return std::unexpected(Error::protocol_error);
        auto body = co_await c.json_body(*h);
        if (!body)
            co_return std::unexpected(body.error());
        auto obj = parse(*body);
        peer.alias = field(obj.get(), "alias");
        peer.model = peer_model(obj.get());
        peer.fingerprint = peer.tls ? c.remote_cert : field(obj.get(), "fingerprint");
        if (peer.alias.empty() || peer.alias.size() > 96 || !field(obj.get(), "version").starts_with("2.") ||
            peer.fingerprint.empty() || peer.fingerprint.size() > 128 || peer.fingerprint == identity.fingerprint)
            co_return std::unexpected(Error::protocol_error);
        if (automatic && (!listener || !ctx->foreground())) co_return std::unexpected(Error::unavailable);
        remember(peer);
        if (automatic) co_return Result<void>{};
        auto it = std::find_if(peers.begin(), peers.end(), [&](const Peer &p) {
            return p.tls == peer.tls && p.fingerprint == peer.fingerprint;
        });
        if (it == peers.end())
            co_return std::unexpected(Error::limit_exceeded);
        selected_peer = size_t(it - peers.begin());
        if (current == Panel::send) sync_rows(true);
        co_return Result<void>{};
    }
    void refresh() {
        if (!listener) { start(start_network()); return; }
        if (!udp || !announce()) { report("发现不可用，可点 + 按 IP 添加"); return; }
        discovery_until = now_ms() + 4500;
        sync_rows();
        report("正在刷新附近设备");
    }
    // All sizes are density-independent. A single retained page binds the live labels.
    static constexpr uint32_t paper = 0xf1f5f3ff, white = 0xffffffff, ink = 0x142e32ff;
    static constexpr uint32_t muted = 0x456569ff, teal = 0x006c63ff, mint = 0xa0f1d6ff;
    static constexpr uint32_t deep = 0x123e41ff, pale = 0xdcece6ff;
    using Click = void (*)(LocalSend &);

    void open_address() {
        if (sending || session) return;
        if (target_ip.get().empty()) {
            const auto &ip = endpoint.get();
            const auto dot = ip.rfind('.');
            if (dot != ip.npos) target_ip.set(ip.substr(0, dot + 1));
        }
        panel(Panel::address);
    }
    BackAction on_back() {
        if (sending || session || choosing || saving_name) return BackAction::stay;
        if (current == Panel::rename) { (void)name_input.hide_keyboard(); panel(Panel::home); }
        else if (current == Panel::address || current == Panel::files)
            panel(Panel::send);
        else if (current == Panel::send) panel(Panel::home);
        else return BackAction::close;
        return BackAction::stay;
    }
    auto button(const char *label, Click click, bool primary = false) {
        return Button(label).on_click([this, click] { click(*this); }).justify(Justify::center)
            .padding(3_dp).height(37_dp).radius(12_dp)
            .background(primary ? teal : white).rgba(primary ? white : ink);
    }
    auto tool(const char *glyph, Click click) {
        return Button(glyph).on_click([this, click] { click(*this); }).font(Font::icon)
            .justify(Justify::center).padding(2_dp).height(34_dp).width(34_dp)
            .radius(17_dp).background(white).rgba(teal);
    }
    auto nav_item(const char *glyph, Panel target, bool active) {
        return Button(glyph).on_click([this, target] {
            if (!sending && !session && current != target) {
                panel(target);
                if (target == Panel::send && udp) announce();
            }
        }).font(Font::icon).justify(Justify::center).padding(2_dp).height(32_dp).grow()
          .radius(16_dp).background(active ? teal : pale).rgba(active ? white : muted);
    }
    auto tabs(bool receive) {
        return Row(nav_item("\uf019", Panel::home, receive), nav_item("\uf093", Panel::send, !receive))
            .gap(3_dp).padding(3_dp).radius(19_dp).background(pale).fill();
    }
    auto receive_view() {
        return Column(
            Row(Text("接收").font(Font::title).rgba(ink).grow(),
                tool("\uf07b", [](auto &s) { s.start(s.pick()); }),
                tool("\uf304", [](auto &s) { s.edit_device_name(); })).gap(5_dp).fill(),
            Column(Column(Text("\uf1eb").font(Font::icon).rgba(deep))
                       .align(Align::center).justify(Justify::center).width(30_dp).height(30_dp)
                       .radius(15_dp).background(mint),
                   Text(device_name).font(Font::headline).rgba(white).text_align(TextAlign::center).fill(),
                   Text(endpoint).font(Font::label).rgba(mint).text_align(TextAlign::center).fill())
                .align(Align::center).justify(Justify::center).gap(2_dp).padding(5_dp)
                .radius(18_dp).background(deep).fill().grow(),
            Text(status).font(Font::label).rgba(muted).fill())
            .gap(6_dp).fill().grow().visible(home_page);
    }
    auto receive_progress_view() {
        return Column(
            Row(Text("正在接收").font(Font::title).rgba(ink),
                Text(offer_from).font(Font::label).rgba(muted).text_align(TextAlign::end)
                    .max_height(25_dp).grow())
                .align(Align::center).gap(6_dp).fill(),
            Column(Text(percent_label).font(Font::headline).rgba(white).fill(),
                   Progress(receive_percent).height(8_dp).radius(4_dp).fill(),
                   Text(received_size).font(Font::label).rgba(mint).fill())
                .justify(Justify::center).padding(9_dp).gap(4_dp).radius(14_dp)
                .background(deep).fill().grow(),
            Text(status).font(Font::label).rgba(ink).max_height(32_dp).fill(),
            Text(received_files).font(Font::caption).rgba(muted).fill())
            .gap(4_dp).fill().grow().visible(receiving_page);
    }
    auto selection(const char *glyph, State<std::string> &value, Click click) {
        return Row(Text(glyph).font(Font::icon).rgba(teal),
                   Button(value).on_click([this, click] { click(*this); })
                       .justify(Justify::start).padding(4_dp).min_height(34_dp).grow()
                       .radius(10_dp).background(white).rgba(ink))
            .padding(Padding{7_dp, 1_dp, 2_dp, 1_dp}).align(Align::center)
            .gap(4_dp).radius(11_dp).background(white).fill();
    }
    auto list_row(uint64_t key) {
        const size_t i = uint32_t(key) >> 1;
        std::string label;
        if (current == Panel::files && cached(i)) {
            const auto &f = files[i - file_base];
            label = f.name + "\n" + bytes_label(f.size);
        } else if (current == Panel::send && i < peers.size()) {
            const auto &p = peers[i];
            label = p.alias + "\n" + p.ip + (p.tls ? "" : " · HTTP");
            if (!p.model.empty() && p.model != p.alias) label += " · " + p.model;
        } else label = "正在读取…";
        return Button(std::move(label)).on_click([this, key] { select_row(key); })
            .font(Font::label).justify(Justify::start).padding(4_dp).height(38_dp)
            .radius(current == Panel::files ? 0_dp : 9_dp)
            .background(current == Panel::files ? paper : white).rgba(ink).fill();
    }
    auto browser_view() {
        return Column(
            Column(Row(Text("发送").font(Font::title).rgba(ink).grow(),
                       tool("\uf07b", [](auto &s) { s.start(s.pick()); })).fill(),
                   selection("\uf15b", file_label, [](auto &s) { s.open_files(); }),
                   Row(Text("附近设备").font(Font::label).rgba(ink).grow(),
                       tool("\uf021", [](auto &s) { s.refresh(); }),
                       tool("\uf067", [](auto &s) { s.open_address(); })).gap(4_dp).fill(),
                   Text(status).font(Font::caption).rgba(muted).fill().visible(feedback))
                .gap(2_dp).fill().visible(send_page),
            Row(tool("\uf053", [](auto &s) { (void)s.on_back(); }),
                Text("选择文件").font(Font::title).rgba(ink).grow(),
                tool("\uf07b", [](auto &s) { s.start(s.pick()); })).gap(5_dp).fill().visible(file_picker),
            Text(list_note).font(Font::label).rgba(muted).fill().visible(empty_list),
            ScrollList(VirtualList<24>(rows, 40_dp, [this](uint32_t i) { return row_key(i); },
                            [this](uint64_t key) { return list_row(key); }).grow(), rows, env.display()))
            .gap(3_dp).fill().grow().visible(browsing);
    }
    auto rename_form() {
        return Column(Row(tool("\uf053", [](auto &s) { (void)s.on_back(); }),
                          Text("设备名称").font(Font::title).rgba(ink)).gap(6_dp).fill(),
                      Text(model_label).font(Font::label).rgba(muted).fill(),
                      TextInput(edit_name, name_input).max_bytes(96).single_line()
                          .on_submit([this] { start(save_name()); }).height(42_dp).fill()
                          .border_width(1_dp).border_color(teal).radius(9_dp)
                          .padding(6_dp).background(white).rgba(ink),
                      button("保存", [](auto &s) { s.start(s.save_name()); }, true).fill())
            .gap(7_dp).fill().visible(rename_page);
    }
    auto offer_view() {
        return Column(Text("接收请求").font(Font::title).rgba(ink),
            Column(Text(offer_from).font(Font::title).rgba(white).fill(),
                   Text(offer_summary).font(Font::label).rgba(mint).fill())
                .padding(8_dp).radius(12_dp).background(deep).fill(),
            Text(offer_label).font(Font::label).rgba(ink).fill())
            .gap(5_dp).fill().visible(confirm);
    }
    auto key(std::string_view label) {
        const bool erase = label == "退格", clear = label == "清空";
        return Button(erase ? "\uf55a" : clear ? "\uf00d" : std::string(label)).on_click([this,label] {
            if (sending) return;
            auto value = target_ip.get();
            if (label == "退格") { if (!value.empty()) value.pop_back(); }
            else if (label == "清空") value.clear();
            else if (value.size() < 21) value.append(label);
            target_ip.set(std::move(value));
        }).font(erase || clear ? Font::icon : Font::body).justify(Justify::center)
            .padding(2_dp).height(29_dp).radius(8_dp).background(white).rgba(ink).grow();
    }
    auto address_form() {
        return Column(Text("设备 IP").font(Font::caption).rgba(muted),
                  Text(target_ip).font(Font::title).rgba(ink).fill(),
                  Row(key("1"),key("2"),key("3"),key("退格")).gap(3_dp).fill(),
                  Row(key("4"),key("5"),key("6"),key("清空")).gap(3_dp).fill(),
                  Row(key("7"),key("8"),key("9"),key(":")).gap(3_dp).fill(),
                  Row(key("."),key("0"),button("连接", [](auto &s) { s.start(s.discover()); }, true).grow(),
                      tool("\uf053", [](auto &s) { (void)s.on_back(); }).grow()).gap(3_dp).fill())
            .gap(3_dp).fill().visible(address_page);
    }
    auto view() {
        return SafeArea(env.display(), Column(
            receive_view(), receive_progress_view(),
            browser_view(),
            Scroll(Column(offer_view(), address_form(), rename_form(),
                Text(status).font(Font::label).rgba(muted).fill().visible(feedback))
                .gap(5_dp).fill()).grow().fill().visible(detail_page),
            button("取消传输", [](auto &s) {
                    if (s.session) s.end_session("已取消接收");
                    else if (s.sending) {
                        s.stop_send = true;
                        if (s.channels.back()) s.channels.back()->cancelled = true;
                    }
                }).fill().visible(can_cancel),
            Row(button("拒绝", [](auto &s) { if (s.session) s.session->decision = -1; }).grow(),
                button("接收", [](auto &s) { if (s.session) s.session->decision = 1; }, true).grow())
                .gap(6_dp).fill().visible(confirm),
            tabs(true).visible(home_page), tabs(false).visible(send_page))
            .padding(6_dp).gap(4_dp).background(paper).fill().fill_height()).background(paper);
    }
};
} // namespace ls
PXA_APPLICATION(ls::LocalSend)
