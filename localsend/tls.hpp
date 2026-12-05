// SPDX-License-Identifier: MIT
#pragma once
#include "protocol.hpp"
#include <pxa/app.hpp>
#include <mbedtls/ssl.h>
#include <mbedtls/sha256.h>

namespace ls {
uint64_t now_ms();
struct Identity {
    mbedtls_x509_crt cert{};
    mbedtls_pk_context key{};
    std::string fingerprint, detail;
    Identity();
    ~Identity();
    pxa::Task<void> load(pxa::Context &ctx);
};
struct Channel {
    pxa::Socket socket;
    mbedtls_ssl_context ssl{};
    mbedtls_ssl_config config{};
    bool encrypted = false, cancelled = false;
    uint64_t deadline = 0;
    std::string remote_cert, input;
    std::array<unsigned char, 4096> read_buffer{};
    std::coroutine_handle<> waiting{};
    Channel(pxa::Socket s);
    ~Channel();
    Channel(const Channel &) = delete;
    struct Tick {
        Channel &c;
        bool await_ready() const { return false; }
        void await_suspend(std::coroutine_handle<> h) { c.waiting = h; }
        bool await_resume() const { return !c.cancelled && now_ms() < c.deadline; }
    };
    void tick();
    pxa::Task<void> handshake(Identity &identity, bool server, const std::string &pin,
                              bool discovery = false);
    pxa::Task<void> write(std::string_view data);
    pxa::Task<int> more();
    pxa::Task<std::string> until(std::string_view separator, size_t limit);
    pxa::Task<Head> head(bool response);
    // A response without a length may end at EOF. Requests without a length have no body.
    using Sink = bool (*)(void *, std::string_view);
    pxa::Task<uint64_t> body(const Head &h, uint64_t limit, void *state, Sink sink);
    pxa::Task<std::string> json_body(const Head &h);
    pxa::Task<void> reply(int status, const std::string &body = {});
};
} // namespace ls
