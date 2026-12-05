// SPDX-License-Identifier: MIT
#include "tls.hpp"
#include <algorithm>
#include <ctime>
#include <unistd.h>
#include <mbedtls/ecp.h>

namespace ls {
using namespace pxa;
uint64_t now_ms() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return uint64_t(ts.tv_sec) * 1000 + ts.tv_nsec / 1000000;
}
static int random_bytes(void *, unsigned char *out, size_t n) {
    while (n) {
        auto size = std::min<size_t>(n, 256);
        if (getentropy(out, size))
            return -1;
        n -= size;
        out += size;
    }
    return 0;
}
static std::string cert_hash(const mbedtls_x509_crt &c) {
    unsigned char hash[32];
    if (mbedtls_sha256(c.raw.p, c.raw.len, hash, 0))
        return {};
    return hex(hash, sizeof hash);
}
Identity::Identity() {
    mbedtls_x509_crt_init(&cert);
    mbedtls_pk_init(&key);
}
Identity::~Identity() {
    mbedtls_x509_crt_free(&cert);
    mbedtls_pk_free(&key);
}
static int make_cert(mbedtls_pk_context &key, unsigned char *out, size_t size) {
    unsigned char serial[16];
    if (random_bytes(nullptr, serial, sizeof serial))
        return -1;
    serial[0] = (serial[0] & 0x7f) | 1;
    mbedtls_x509write_cert crt;
    mbedtls_x509write_crt_init(&crt);
    mbedtls_x509write_crt_set_md_alg(&crt, MBEDTLS_MD_SHA256);
    mbedtls_x509write_crt_set_subject_key(&crt, &key);
    mbedtls_x509write_crt_set_issuer_key(&crt, &key);
    int rc = mbedtls_x509write_crt_set_serial_raw(&crt, serial, sizeof serial);
    if (!rc)
        rc = mbedtls_x509write_crt_set_subject_name(&crt, "CN=PXA LocalSend");
    if (!rc)
        rc = mbedtls_x509write_crt_set_issuer_name(&crt, "CN=PXA LocalSend");
    if (!rc)
        rc = mbedtls_x509write_crt_set_validity(&crt, "20200101000000", "20991231235959");
    if (!rc)
        rc = mbedtls_x509write_crt_der(&crt, out, size, random_bytes, nullptr);
    mbedtls_x509write_crt_free(&crt);
    return rc;
}
Task<void> Identity::load(Context &ctx) {
    // Storage.set commits a single record so the certificate and key rotate together.
    std::array<std::byte, 1024> blob{};
    auto *p = reinterpret_cast<unsigned char *>(blob.data());
    auto stored = co_await ctx.storage().get("tls-identity", blob);
    auto failed = [&](const char *stage, int code, Error error = Error::internal) {
        detail = std::string(stage) + " " + std::to_string(code);
        return std::unexpected(error);
    };
    detail.clear();
    size_t key_size = 0, cert_size = 0;
    if (!stored && stored.error() == Error::not_found) {
        mbedtls_pk_free(&key);
        mbedtls_pk_init(&key);
        int rc = mbedtls_pk_setup(&key, mbedtls_pk_info_from_type(MBEDTLS_PK_ECKEY));
        if (rc)
            co_return failed("初始化密钥", rc);
        rc = mbedtls_ecp_gen_key(MBEDTLS_ECP_DP_SECP256R1, mbedtls_pk_ec(key), random_bytes, nullptr);
        if (rc)
            co_return failed("生成密钥", rc);
        int n = mbedtls_pk_write_key_der(&key, p + 2, 256);
        if (n <= 0)
            co_return failed("导出密钥", n);
        key_size = n;
        memmove(p + 2, p + 258 - n, n);
        wire::put16(blob.data(), key_size);
        n = make_cert(key, p + 2 + key_size, blob.size() - 2 - key_size);
        if (n <= 0)
            co_return failed("签发证书", n);
        cert_size = n;
        memmove(p + 2 + key_size, p + blob.size() - n, n);
        auto packet = std::make_unique<std::array<std::byte, 1100>>();
        auto saved = co_await ctx.storage().set("tls-identity",
                                                std::span(blob).first(2 + key_size + cert_size), *packet);
        if (!saved)
            co_return failed("保存身份", int(saved.error()), saved.error());
    } else {
        if (!stored)
            co_return failed("读取身份", int(stored.error()), stored.error());
        key_size = wire::get16(blob.data());
        if (*stored <= 2 + key_size ||
            mbedtls_pk_parse_key(&key, p + 2, key_size, nullptr, 0, random_bytes, nullptr))
            co_return std::unexpected(Error::protocol_error);
        cert_size = *stored - 2 - key_size;
    }
    int rc = mbedtls_x509_crt_parse_der(&cert, p + 2 + key_size, cert_size);
    if (rc)
        co_return failed("读取证书", rc);
    fingerprint = cert_hash(cert);
    co_return Result<void>{};
}
Channel::Channel(Socket s) : socket(std::move(s)), deadline(now_ms() + 15000) {
    mbedtls_ssl_init(&ssl);
    mbedtls_ssl_config_init(&config);
}
Channel::~Channel() {
    mbedtls_ssl_free(&ssl);
    mbedtls_ssl_config_free(&config);
}
void Channel::tick() {
    if (waiting)
        std::exchange(waiting, {}).resume();
}
static int bio_read(void *s, unsigned char *out, size_t size) {
    auto n =
        static_cast<Socket *>(s)->read({reinterpret_cast<std::byte *>(out), std::min<size_t>(size, 4096)});
    if (n)
        return *n;
    return n.error() == Error::would_block ? MBEDTLS_ERR_SSL_WANT_READ : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
}
static int bio_write(void *s, const unsigned char *in, size_t size) {
    auto n = static_cast<Socket *>(s)->write(
        {reinterpret_cast<const std::byte *>(in), std::min<size_t>(size, 4096)});
    if (n && *n)
        return *n;
    return (n || n.error() == Error::would_block) ? MBEDTLS_ERR_SSL_WANT_WRITE
                                                  : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
}
static bool again(int r) { return r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE; }
Task<void> Channel::handshake(Identity &id, bool server, const std::string &pin, bool discovery) {
    encrypted = true;
    if (mbedtls_ssl_config_defaults(&config, server ? MBEDTLS_SSL_IS_SERVER : MBEDTLS_SSL_IS_CLIENT,
                                    MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT))
        co_return std::unexpected(Error::internal);
    // LocalSend identifies self-signed peers by the leaf certificate hash. Request
    // client certificates, also permitting older clients to send anonymously.
    mbedtls_ssl_conf_authmode(&config, MBEDTLS_SSL_VERIFY_OPTIONAL);
    mbedtls_ssl_conf_rng(&config, random_bytes, nullptr);
    if (mbedtls_ssl_conf_own_cert(&config, &id.cert, &id.key) || mbedtls_ssl_setup(&ssl, &config))
        co_return std::unexpected(Error::internal);
    mbedtls_ssl_set_bio(&ssl, &socket, bio_write, bio_read, nullptr);
    int r;
    while (again(r = mbedtls_ssl_handshake(&ssl)))
        if (!(co_await Tick{*this}))
            co_return std::unexpected(Error::timed_out);
    if (r)
        co_return std::unexpected(Error::protocol_error);
    auto *crt = mbedtls_ssl_get_peer_cert(&ssl);
    if (crt)
        remote_cert = cert_hash(*crt);
    if (!server && (remote_cert.empty() || (!discovery && remote_cert != pin)))
        co_return std::unexpected(Error::denied);
    co_return Result<void>{};
}
Task<void> Channel::write(std::string_view data) {
    while (!data.empty()) {
        if (cancelled)
            co_return std::unexpected(Error::cancelled);
        auto *p = reinterpret_cast<const unsigned char *>(data.data());
        auto size = std::min<size_t>(data.size(), 4096);
        int n = encrypted ? mbedtls_ssl_write(&ssl, p, size) : bio_write(&socket, p, size);
        if (again(n)) {
            if (co_await Tick{*this})
                continue;
            co_return std::unexpected(Error::timed_out);
        }
        if (n <= 0)
            co_return std::unexpected(Error::io_error);
        data.remove_prefix(n);
        deadline = now_ms() + 30000;
    }
    co_return Result<void>{};
}
Task<int> Channel::more() {
    auto &data = read_buffer;
    for (;;) {
        if (cancelled)
            co_return std::unexpected(Error::cancelled);
        int n = encrypted ? mbedtls_ssl_read(&ssl, data.data(), data.size())
                          : bio_read(&socket, data.data(), data.size());
        if (again(n)) {
            if (co_await Tick{*this})
                continue;
            co_return std::unexpected(Error::timed_out);
        }
        if (n == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || !n)
            co_return 0;
        if (n < 0)
            co_return std::unexpected(Error::io_error);
        input.append(reinterpret_cast<char *>(data.data()), n);
        deadline = now_ms() + 30000;
        co_return n;
    }
}
Task<std::string> Channel::until(std::string_view sep, size_t limit) {
    for (;;) {
        auto at = input.find(sep);
        if (at != input.npos && at <= limit) {
            auto line = input.substr(0, at + sep.size());
            input.erase(0, line.size());
            co_return line;
        }
        if (input.size() > limit + sep.size() - 1)
            co_return std::unexpected(Error::limit_exceeded);
        auto n = co_await more();
        if (!n || !*n)
            co_return std::unexpected(n ? Error::protocol_error : n.error());
    }
}
Task<Head> Channel::head(bool response) {
    auto raw = co_await until("\r\n\r\n", 8192);
    if (!raw)
        co_return std::unexpected(raw.error());
    auto h = headers(*raw, response);
    if (!h)
        co_return std::unexpected(Error::protocol_error);
    co_return *h;
}
Task<uint64_t> Channel::body(const Head &h, uint64_t limit, void *state, Sink sink) {
    uint64_t total = 0, remaining = h.length;
    bool eof = h.status && !h.chunked && !h.has_length && h.status != 204;
    do {
        if (h.chunked) {
            auto line = co_await until("\r\n", 128);
            if (!line)
                co_return std::unexpected(line.error());
            auto digits = std::string_view(*line).substr(0, line->find_first_of(";\r"));
            if (!decimal(digits, remaining, 16))
                co_return std::unexpected(Error::protocol_error);
            if (!remaining) {
                size_t trailer = 0;
                do {
                    auto row = co_await until("\r\n", 1024);
                    if (!row || (trailer += row->size()) > 4096)
                        co_return std::unexpected(Error::protocol_error);
                    if (row->size() == 2)
                        break;
                } while (true);
                break;
            }
        }
        if (remaining > limit - total)
            co_return std::unexpected(Error::limit_exceeded);
        while (remaining || eof) {
            if (cancelled)
                co_return std::unexpected(Error::cancelled);
            if (input.empty()) {
                auto n = co_await more();
                if (n && !*n && eof)
                    break;
                if (!n || !*n)
                    co_return std::unexpected(n ? Error::protocol_error : n.error());
            }
            auto size = eof ? input.size() : size_t(std::min<uint64_t>(remaining, input.size()));
            if (size > limit - total)
                co_return std::unexpected(Error::limit_exceeded);
            if (!sink(state, std::string_view(input).substr(0, size)))
                co_return std::unexpected(Error::io_error);
            input.erase(0, size);
            total += size;
            if (!eof)
                remaining -= size;
        }
        if (h.chunked) {
            auto crlf = co_await until("\r\n", 0);
            if (!crlf)
                co_return std::unexpected(crlf.error());
        }
    } while (h.chunked);
    co_return total;
}
Task<std::string> Channel::json_body(const Head &h) {
    std::string data;
    auto n = co_await body(h, 16384, &data, [](void *s, std::string_view v) {
        static_cast<std::string *>(s)->append(v);
        return true;
    });
    if (!n)
        co_return std::unexpected(n.error());
    co_return data;
}
Task<void> Channel::reply(int code, const std::string &body) {
    std::string data = "HTTP/1.1 " + std::to_string(code) + (code == 200 ? " OK" : " Request failed") +
                       "\r\nConnection: close\r\nContent-Type: application/json\r\nContent-Length: " +
                       std::to_string(body.size()) + "\r\n\r\n" + body;
    auto sent = co_await write(data);
    if (!sent)
        co_return sent;
    if (encrypted) {
        int r;
        while (again(r = mbedtls_ssl_close_notify(&ssl)))
            if (!(co_await Tick{*this}))
                break;
    }
    for (;;) {
        auto stats = socket.stats();
        if (!stats || !stats->send_queued_bytes)
            break;
        if (!(co_await Tick{*this}))
            break;
    }
    co_return Result<void>{};
}
} // namespace ls
