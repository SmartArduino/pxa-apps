// SPDX-License-Identifier: MIT
#include "transfer.hpp"
#include "page.hpp"
#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <unistd.h>

namespace media {
namespace {
constexpr uint64_t token_base = UINT64_C(0x3754000000000000);
uint64_t sequence = token_base;
uint64_t now() {
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return uint64_t(t.tv_sec) * 1000 + t.tv_nsec / 1000000;
}
void close(uint64_t &h) {
    if (h)
        pxa_close_handle(h);
    h = 0;
}
void cancel(uint64_t &t) {
    if (t)
        pxa_cancel(t);
    t = 0;
}
bool equal_ci(std::string_view a, std::string_view b) {
    if (a.size() != b.size())
        return false;
    for (size_t i = 0; i < a.size(); ++i) {
        char c = a[i];
        if (c >= 'A' && c <= 'Z')
            c += 32;
        if (c != b[i])
            return false;
    }
    return true;
}
int hex(char c) {
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}
} // namespace
std::string Transfer::decode_name(std::string_view path) {
    std::string name;
    for (size_t i = 0; i < path.size(); ++i) {
        unsigned char c = path[i];
        if (c == '%') {
            if (i + 2 >= path.size())
                return {};
            int hi = hex(path[i + 1]), lo = hex(path[i + 2]);
            if (hi < 0 || lo < 0)
                return {};
            c = hi * 16 + lo;
            i += 2;
        }
        if (c < 32 || c == 127 || c == '/' || c == '\\')
            return {};
        name += char(c);
    }
    return name;
}
std::string Transfer::encode_name(std::string_view name) {
    static constexpr char digits[] = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : name) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' ||
            c == '-')
            out += char(c);
        else {
            out += '%';
            out += digits[c >> 4];
            out += digits[c & 15];
        }
    }
    return out;
}
namespace {
std::string response_head(int status, std::string_view type) {
    const char *reason = status == 200   ? "OK"
                         : status == 201 ? "Created"
                         : status == 403 ? "Forbidden"
                         : status == 404 ? "Not Found"
                         : status == 409 ? "Conflict"
                         : status == 415 ? "Unsupported Media Type"
                         : status == 507 ? "Insufficient Storage"
                                         : "Request Failed";
    return "HTTP/1.1 " + std::to_string(status) + " " + reason +
           "\r\nConnection: close\r\nCache-Control: no-store\r\nReferrer-Policy: "
           "no-referrer\r\nX-Content-Type-Options: nosniff\r\nContent-Type: " +
           std::string(type) + "\r\n";
}
} // namespace
Transfer::Transfer(Filter filter, std::string_view accepted, bool use_private) : private_share(use_private), supported(filter), extensions(accepted) {
    if (private_share) {
        message = "正在开启文件管理";
        acquire(Work::net_permission, "net.listen", "local-network");
        return;
    }
    message = "选择允许手机传入文件的目录";
    acquire(Work::fs_permission, "fs.user-directory", "read-write");
}
Transfer::~Transfer() {
    cancel(pending);
    drop_peer();
    close(listener);
    close(root);
    close(net_permission);
    close(fs_permission);
}
uint64_t Transfer::request(Work what) {
    work = what;
    return pending = ++sequence;
}
void Transfer::acquire(Work what, const char *name, const char *scope) {
    uint8_t p[128];
    uint32_t size;
    if (!pxa_permission_build(p, sizeof(p), PXA_PERMISSION_ACQUIRE, request(what), name, strlen(name),
                              reinterpret_cast<const uint8_t *>(scope), strlen(scope), &size))
        return fail(PXA_STATUS_INVALID_ARGUMENT);
    if (int err = pxa_control_packet(p, size))
        fail(err);
}
bool Transfer::pause_for_prompt() {
    foreground = false;
    return !listener && work != Work::listen && (pending || root);
}
void Transfer::resume() {
    foreground = true;
    advance_setup();
}
void Transfer::advance_setup() {
    if (!foreground || pending || (!root && !private_share) || listener)
        return;
    if (!net_permission) {
        acquire(Work::net_permission, "net.listen", "local-network");
        return;
    }
    pxa_local_request_t req{};
    req.permission = net_permission;
    req.kind = PXA_LOCAL_LISTENER;
    req.bind.family = 4;
    req.buffer_bytes = 16384;
    req.max_items = 3;
    req.flags = PXA_LOCAL_NO_DELAY;
    uint8_t scratch[48];
    if (auto status = pxa_local_open(request(Work::listen), &req, scratch, sizeof(scratch)))
        fail(status);
}

uint64_t Transfer::detached_token() { return ++sequence; }
void Transfer::drop_peer() {
    peer_closed();
    cancel(wait);
    if (peer)
        cancel(pending);
    close(file);
    close(cursor);
    close(peer);
    phase = Phase::idle;
    headers.clear();
    output.clear();
    first = end = sent = 0;
}
void Transfer::fail(int status) {
    char diagnostic[80];
    snprintf(diagnostic, sizeof(diagnostic), "Media transfer failed: stage=%u status=%d", unsigned(work),
             status);
    pxa_log_write(PXA_LOG_LEVEL_WARN, diagnostic);
    cancel(pending);
    drop_peer();
    close(listener);
    close(root);
    close(net_permission);
    close(fs_permission);
    address.clear();
    code.clear();
    cookie.clear();
    message = status == PXA_STATUS_UNSUPPORTED ? "请使用支持目录写入和局域网监听的固件"
              : status == PXA_STATUS_DENIED    ? "目录或网络权限未获授权"
              : status == PXA_STATUS_CANCELLED ? "已取消传输"
              : status == PXA_STATUS_TIMED_OUT ? "传输会话已过期"
                                               : "传输不可用，请检查 Wi-Fi 和 SD 卡";
    ++revision;
}
bool Transfer::orphan(const pxa_event_t &e) {
    if ((e.token >> 48) != (token_base >> 48))
        return false;
    if (e.payload_size >= 12 && !pxa_load_u32(e.payload) &&
        ((e.service == PXA_FS_SERVICE && (e.opcode == PXA_FS_OPEN || e.opcode == PXA_FS_OPEN_AT || e.opcode == PXA_FS_REQUEST_ACCESS ||
                                          e.opcode == PXA_FS_OPEN_ROOT)) ||
         (e.service == PXA_PERMISSION_SERVICE && e.opcode == PXA_PERMISSION_ACQUIRE) ||
         (e.service == PXA_NETWORK_SERVICE && e.opcode == PXA_NETWORK_OPEN)))
        pxa_close_handle(pxa_load_u64(e.payload + 4));
    return true;
}
bool Transfer::event(const pxa_event_t &e) {
    pxa_permission_revoked_t revoked{};
    if (pxa_permission_parse_revoked(&e, &revoked)) {
        if (std::string_view(reinterpret_cast<const char *>(revoked.name), revoked.name_size) ==
                "net.listen" ||
            std::string_view(reinterpret_cast<const char *>(revoked.name), revoked.name_size) ==
                "fs.user-directory")
            fail(PXA_STATUS_DENIED);
        return false;
    }
    if (wait && e.token == wait) {
        wait = 0;
        if (e.payload_size < 4 || pxa_load_u32(e.payload)) {
            if (peer)
                drop_peer();
            else
                fail(PXA_STATUS_UNAVAILABLE);
        }
        run();
        return true;
    }
    if (!pending || e.token != pending)
        return orphan(e);
    pending = 0;
    int status = e.payload_size < 4 ? PXA_STATUS_PROTOCOL_ERROR : int32_t(pxa_load_u32(e.payload));
    if (status) {
        if (!peer)
            fail(status);
        else if (work == Work::entry)
            drop_peer();
        else
            respond(status == PXA_STATUS_BUSY             ? 409
                    : status == PXA_STATUS_NOT_FOUND      ? 404
                    : status == PXA_STATUS_QUOTA_EXCEEDED ? 507
                    : status == PXA_STATUS_DENIED         ? 403
                                                          : 400,
                    "text/plain");
        run();
        return true;
    }
    pxa_fs_root_result_t dir{};
    pxa_fs_at_result_t opened{};
    switch (work) {
    case Work::fs_permission:
    case Work::net_permission: {
        pxa_permission_acquire_result_t p{};
        if (!pxa_permission_parse_acquire(&e, e.token, &p)) {
            fail(-1);
            break;
        }
        if (work == Work::fs_permission) {
            fs_permission = p.handle;
            constexpr char purpose[] = "允许手机浏览、下载，并在此目录新建文件";
            constexpr auto rights =
                PXA_FS_RIGHT_READ | PXA_FS_RIGHT_ENUMERATE | PXA_FS_RIGHT_WRITE | PXA_FS_RIGHT_CREATE;
            status = pxa_fs_request_directory(request(Work::picker), fs_permission, purpose,
                                              sizeof(purpose) - 1, rights, 1);
        } else {
            net_permission = p.handle;
        }
        break;
    }
    case Work::picker:
        if (!pxa_fs_parse_root(&e, e.token, &dir)) {
            status = -1;
            break;
        }
        root = dir.handle;
        std::copy_n(dir.grant_id, 16, grant.begin());
        break;
    case Work::listen:
        if (e.payload_size != 12) {
            status = -1;
            break;
        }
        listener = pxa_load_u64(e.payload + 4);
        session_activity = now();
        break;
    case Work::list_root:
        if (!pxa_fs_parse_root(&e, e.token, &dir)) {
            status = -1;
            break;
        }
        opened_directory(dir.handle);
        break;
    case Work::entry: {
        pxa_fs_directory_result_t entry{};
        if (!pxa_fs_parse_directory(&e, e.token, &entry)) {
            drop_peer();
            break;
        }
        if (entry.end) {
            close(cursor);
            if (output.empty())
                phase = Phase::drain;
            else
                queue(std::move(output), Phase::drain);
            break;
        }
        append_entry(entry);
        if (output.size() >= 2048)
            queue(std::move(output), Phase::list);
        break;
    }
    case Work::download:
    case Work::upload:
        if (!pxa_fs_parse_open_at(&e, e.token, &opened)) {
            status = -1;
            break;
        }
        opened_file(opened.handle, opened.size, work == Work::upload);
        break;
    case Work::custom:
        if (!custom_result(e))
            status = PXA_STATUS_PROTOCOL_ERROR;
        break;
    }
    if (status)
        fail(status);
    else if (!listener)
        advance_setup();
    run();
    return true;
}
void Transfer::opened_directory(uint64_t handle) {
    cursor = handle;
    queue(response_head(200, "text/plain; charset=utf-8") + "\r\n", Phase::list);
}
void Transfer::append_entry(const pxa_fs_directory_result_t &entry) {
    std::string_view name(reinterpret_cast<const char *>(entry.name), entry.name_size);
    if (entry.kind == PXA_FS_KIND_REGULAR && supported(name))
        output += encode_name(name) + "\n";
}
void Transfer::opened_file(uint64_t handle, uint64_t size, bool receiving) {
        file = handle;
        if (receiving) {
            // The initial socket read may contain both HTTP headers and file bytes.
            end -= first;
            std::memmove(buffer.data(), buffer.data() + first, end);
            first = 0;
            phase = Phase::receive;
        } else {
            remaining = size;
            queue(response_head(200, "application/octet-stream") +
                      "Content-Disposition: attachment\r\nContent-Length: " + std::to_string(remaining) +
                      "\r\n\r\n",
                  Phase::download);
        }
}
std::string_view Transfer::web_page() const { return transfer_page; }
void Transfer::queue(std::string bytes, Phase next) {
    output = std::move(bytes);
    sent = 0;
    phase = Phase::send;
    after_send = next;
}
void Transfer::respond(int status, std::string_view type, std::string_view body, std::string_view extra) {
    auto bytes = response_head(status, type);
    bytes.append(extra);
    bytes += "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n";
    bytes.append(body);
    queue(std::move(bytes), Phase::drain);
}
void Transfer::route() {
    std::string_view h = headers;
    auto line = h.substr(0, h.find("\r\n"));
    auto a = line.find(' '), b = line.rfind(' ');
    if (a == line.npos || a == b || line.substr(b + 1) != "HTTP/1.1")
        return respond(400, "text/plain");
    auto method = line.substr(0, a), path = line.substr(a + 1, b - a - 1);
    auto fields = h.substr(line.size() + 2);
    std::string_view host, origin, pair, cookies, length;
    while (!fields.starts_with("\r\n")) {
        auto n = fields.find("\r\n");
        auto row = fields.substr(0, n);
        auto colon = row.find(':');
        if (n == fields.npos || !colon || colon == row.npos)
            return respond(400, "text/plain");
        auto name = row.substr(0, colon), value = row.substr(colon + 1);
        while (!value.empty() && (value.front() == ' ' || value.front() == '\t'))
            value.remove_prefix(1);
        std::string_view *field = equal_ci(name, "host")             ? &host
                                  : equal_ci(name, "content-length") ? &length
                                  : equal_ci(name, "origin")         ? &origin
                                  : equal_ci(name, "x-pxa-pair")     ? &pair
                                  : equal_ci(name, "cookie")         ? &cookies
                                                                     : nullptr;
        if (field) {
            if (!field->empty() || value.empty())
                return respond(400, "text/plain");
            *field = value;
        }
        if (equal_ci(name, "transfer-encoding"))
            return respond(400, "text/plain");
        fields.remove_prefix(n + 2);
    }
    if (host != std::string_view(address).substr(7) || (!origin.empty() && origin != address))
        return respond(403, "text/plain");
    if (method == "GET" && path == "/") {
        constexpr std::string_view marker = "@ACCEPT@";
        auto html = web_page();
        auto offset = html.find(marker);
        size_t length = html.size() + (offset == html.npos ? 0 : extensions.size() - marker.size());
        auto page = response_head(200, "text/html; charset=utf-8") +
                    "Content-Length: " + std::to_string(length) + "\r\n\r\n";
        page.reserve(page.size() + length);
        page.append(html.substr(0, offset));
        if (offset != html.npos)
            page.append(extensions).append(html.substr(offset + marker.size()));
        return queue(std::move(page), Phase::drain);
    }
    if (method == "POST" && path == "/pair") {
        if (failed_pairs >= 8 || code.empty() || pair != code) {
            if (failed_pairs < 8)
                ++failed_pairs;
            return respond(403, "text/plain");
        }
        code.clear();
        session_activity = now();
        message = "手机已配对";
        ++revision;
        return respond(200, "text/plain", {},
                       "Set-Cookie: " + cookie + "; Path=/; HttpOnly; SameSite=Strict\r\n");
    }
    bool authenticated = false;
    while (!cookies.empty()) {
        auto split = cookies.find(';');
        auto field = cookies.substr(0, split);
        while (field.starts_with(" "))
            field.remove_prefix(1);
        if (field == cookie) {
            authenticated = true;
            break;
        }
        if (split == cookies.npos)
            break;
        cookies.remove_prefix(split + 1);
    }
    if (!authenticated)
        return respond(403, "text/plain");
    session_activity = now();
    if (serve_files(method, path, length))
        return;
    if (method == "GET" && path == "/files") {
        if (pxa_fs_request_open_grant(request(Work::list_root), fs_permission, grant.data())) {
            pending = 0;
            respond(503, "text/plain");
        }
        return;
    }
    if (!path.starts_with("/file/"))
        return respond(404, "text/plain");
    auto name = decode_name(path.substr(6));
    if (name.empty() || !pxa_fs_valid_utf8(name.data(), name.size()))
        return respond(400, "text/plain");
    if (!supported(name))
        return respond(415, "text/plain");
    bool upload = method == "PUT";
    if (!upload && method != "GET")
        return respond(405, "text/plain");
    if (upload) {
        if (length.empty())
            return respond(411, "text/plain");
        auto parsed = std::from_chars(length.data(), length.data() + length.size(), expected);
        if (length.empty() || parsed.ec != std::errc{} || parsed.ptr != length.data() + length.size())
            return respond(400, "text/plain");
        remaining = expected;
    }
    if (pxa_fs_request_open_at(request(upload ? Work::upload : Work::download), root, name.data(),
                               name.size(), upload ? PXA_FS_OPEN_STAGED : PXA_FS_OPEN_READ)) {
        pending = 0;
        respond(400, "text/plain");
    }
}
void Transfer::arm(uint64_t handle, uint32_t interests) {
    wait = ++sequence;
    if (pxa_resource_wait(wait, handle, interests))
        wait = 0; // clock tick retries transient admission failures
}
void Transfer::next_entry() {
    if (pxa_fs_request_read_directory(request(Work::entry), cursor)) {
        pending = 0;
        drop_peer();
    }
}
void Transfer::uploaded(int err) {
    if (!err) {
        ++saved;
        ++revision;
        message = "已保存 " + std::to_string(saved) + " 个文件";
    }
    respond(err == PXA_STATUS_BUSY ? 409 : err ? 500 : 201, "text/plain");
}
void Transfer::tick() {
    if (!listener)
        return;
    auto t = now();
    if (peer && t - activity > (phase == Phase::headers ? 6000u : 60000u))
        drop_peer();
    if (t - session_activity > 15 * 60 * 1000) {
        fail(PXA_STATUS_TIMED_OUT);
        return;
    }
    run();
}
void Transfer::run() {
    if (!listener || pending || wait)
        return;
    if (address.empty()) {
        uint8_t endpoint[24];
        int n = pxa_io(listener, PXA_LOCAL_IO_ENDPOINT, endpoint, sizeof(endpoint));
        if (n == PXA_STATUS_WOULD_BLOCK) {
            arm(listener, PXA_RESOURCE_READY_WRITE);
            return;
        }
        if (n != 24 || pxa_load_u16(endpoint) != 4) {
            fail(PXA_STATUS_UNAVAILABLE);
            return;
        }
        uint32_t pin;
        uint8_t secret[16];
        if (getentropy(&pin, sizeof(pin)) || getentropy(secret, sizeof(secret))) {
            fail(PXA_STATUS_UNAVAILABLE);
            return;
        }
        char label[64];
        snprintf(label, sizeof(label), "http://%u.%u.%u.%u:%u", endpoint[8], endpoint[9], endpoint[10],
                 endpoint[11], pxa_load_u16(endpoint + 2));
        address = label;
        snprintf(label, sizeof(label), "%08u", unsigned(pin % 100000000));
        code = label;
        // Cookie names include the port because cookies are shared across ports.
        cookie = "pxa" + std::to_string(pxa_load_u16(endpoint + 2)) + "=";
        for (auto byte : secret) {
            snprintf(label, sizeof(label), "%02x", unsigned(byte));
            cookie += label;
        }
        auto url = address + "/#" + code;
        decltype(qr) tmp;
        if (!qrcodegen_encodeText(url.c_str(), tmp.data(), qr.data(), qrcodegen_Ecc_LOW, 1, 4,
                                  qrcodegen_Mask_AUTO, false)) {
            fail(-1);
            return;
        }
        message = "手机扫码，或打开地址并输入配对码";
        ++revision;
    }
    // Bound work per dispatch so input and other components can run.
    for (unsigned step = 0; step < 12 && !pending && !wait; ++step) {
        if (!peer) {
            uint8_t handle[8];
            int n = pxa_io(listener, PXA_LOCAL_IO_ACCEPT, handle, 8);
            if (n == PXA_STATUS_WOULD_BLOCK) {
                arm(listener, PXA_RESOURCE_READY_READ);
                return;
            }
            if (n != 8) {
                fail(n);
                return;
            }
            peer = pxa_load_u64(handle);
            phase = Phase::headers;
            activity = now();
        }
        if (phase == Phase::headers) {
            int n = pxa_io(peer, 1, buffer.data(), buffer.size());
            if (n == PXA_STATUS_WOULD_BLOCK) {
                arm(peer, PXA_RESOURCE_READY_READ | PXA_RESOURCE_READY_END);
                return;
            }
            if (n <= 0) {
                drop_peer();
                continue;
            }
            activity = now();
            first = 0;
            end = size_t(n);
            size_t old = headers.size();
            headers.append(reinterpret_cast<const char *>(buffer.data()), std::min(end, 4096 - old));
            auto pos = headers.find("\r\n\r\n", old > 3 ? old - 3 : 0);
            if (pos == headers.npos) {
                if (headers.size() == 4096)
                    respond(431, "text/plain");
                continue;
            }
            first = pos + 4 - old;
            headers.resize(pos + 4);
            route();
            continue;
        }
        if (phase == Phase::receive) {
            // Fill consecutive blocks in place so packet boundaries never split SD writes.
            const size_t target = std::min<uint64_t>(remaining, buffer.size());
            if (!first && end < target) {
                int n = pxa_io(peer, 1, buffer.data() + end, target - end);
                if (n == PXA_STATUS_WOULD_BLOCK) {
                    arm(peer, PXA_RESOURCE_READY_READ | PXA_RESOURCE_READY_END);
                    return;
                }
                if (n <= 0) {
                    drop_peer();
                    continue;
                }
                end += n;
                session_activity = activity = now();
                if (end < target) continue;
            }
            if (first < end) {
                if (end - first > remaining) {
                    close(file);
                    respond(400, "text/plain");
                    continue;
                }
                int n = pxa_fs_write(file, buffer.data() + first, end - first);
                if (n <= 0) {
                    close(file);
                    respond(n == 0 || n == PXA_STATUS_QUOTA_EXCEEDED ? 507 : 500, "text/plain");
                    continue;
                }
                remaining -= n;
                first += n;
                if (first == end) first = end = 0;
                session_activity = activity = now();
            }
            if (!remaining) {
                if (!finish_upload()) {
                    int err = pxa_fs_publish(file, expected);
                    close(file);
                    uploaded(err);
                }
            }
        } else if (phase == Phase::send) {
            int n =
                pxa_io(peer, 2, reinterpret_cast<uint8_t *>(output.data() + sent), output.size() - sent);
            if (n == PXA_STATUS_WOULD_BLOCK) {
                arm(peer, PXA_RESOURCE_READY_WRITE);
                return;
            }
            if (n <= 0) {
                drop_peer();
                continue;
            }
            sent += n;
            activity = now();
            if (sent == output.size()) {
                output.clear();
                phase = after_send;
                first = end = 0;
            }
        } else if (phase == Phase::list)
            next_entry();
        else if (phase == Phase::download) {
            if (first == end) {
                if (!remaining) {
                    phase = Phase::drain;
                    continue;
                }
                int n = pxa_fs_read(file, buffer.data(), std::min<uint64_t>(remaining, buffer.size()));
                if (n <= 0) {
                    drop_peer();
                    continue;
                }
                remaining -= n;
                first = 0;
                end = n;
            }
            int n = pxa_io(peer, 2, buffer.data() + first, end - first);
            if (n == PXA_STATUS_WOULD_BLOCK) {
                arm(peer, PXA_RESOURCE_READY_WRITE);
                return;
            }
            if (n <= 0) {
                drop_peer();
                continue;
            }
            first += n;
            session_activity = activity = now();
        } else if (phase == Phase::drain) {
            uint8_t stats[32];
            if (pxa_io(peer, PXA_LOCAL_IO_STATS, stats, 32) == 32 && pxa_load_u32(stats + 24))
                return;
            drop_peer();
        }
    }
}
} // namespace media
