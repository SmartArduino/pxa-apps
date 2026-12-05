// SPDX-License-Identifier: MIT
#include "protocol.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <unistd.h>

namespace ls {
Json parse(const std::string &body) {
    if (body.find('\0') != body.npos || body.find("\\u0000") != body.npos)
        return {nullptr, cJSON_Delete};
    return {cJSON_ParseWithLengthOpts(body.c_str(), body.size() + 1, nullptr, true), cJSON_Delete};
}
std::string field(const cJSON *obj, const char *key) {
    const auto *v = cJSON_GetObjectItemCaseSensitive(obj, key);
    return cJSON_IsString(v) ? v->valuestring : "";
}
std::string quote(std::string_view s) {
    std::string out = "\"";
    for (unsigned char c : s) {
        if (c < 32) {
            char escaped[8];
            snprintf(escaped, sizeof escaped, "\\u%04x", c);
            out += escaped;
        } else {
            if (c == '"' || c == '\\')
                out += '\\';
            out += char(c);
        }
    }
    return out + '"';
}
std::string hex(const unsigned char *p, size_t n) {
    constexpr char digits[] = "0123456789ABCDEF";
    std::string s;
    for (size_t i = 0; i < n; i++) {
        s += digits[p[i] >> 4];
        s += digits[p[i] & 15];
    }
    return s;
}
std::string random_id() {
    unsigned char b[16];
    return getentropy(b, sizeof b) == 0 ? hex(b, sizeof b) : "";
}
std::string encode(std::string_view s) {
    std::string out;
    for (unsigned char c : s) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
            c == '.' || c == '_')
            out += char(c);
        else
            out += "%" + hex(&c, 1);
    }
    return out;
}
bool decimal(std::string_view s, uint64_t &out, int base) {
    if (s.empty())
        return false;
    auto r = std::from_chars(s.data(), s.data() + s.size(), out, base);
    return r.ec == std::errc{} && r.ptr == s.data() + s.size();
}
std::string param(std::string_view target, std::string_view key) {
    auto q = target.find('?');
    if (q == target.npos)
        return {};
    target.remove_prefix(q + 1);
    std::string result;
    while (!target.empty()) {
        auto split = target.find('&');
        auto part = target.substr(0, split);
        auto eq = part.find('=');
        if (eq != part.npos && part.substr(0, eq) == key) {
            if (!result.empty())
                return {};
            part.remove_prefix(eq + 1);
            for (size_t i = 0; i < part.size(); ++i) {
                if (part[i] != '%') {
                    result += part[i];
                    continue;
                }
                uint64_t n;
                if (i + 2 >= part.size() || !decimal(part.substr(i + 1, 2), n, 16) || n == 0)
                    return {};
                result += char(n);
                i += 2;
            }
        }
        if (split == target.npos)
            break;
        target.remove_prefix(split + 1);
    }
    return result;
}
static bool label(std::string_view s, size_t max) {
    return !s.empty() && s.size() <= max &&
           std::none_of(s.begin(), s.end(), [](unsigned char c) { return c < 32 || c == 127; });
}
bool safe_name(const std::string &s) {
    return label(s, 240) && s != "." && s != ".." && !s.starts_with(".pxa-") &&
           s.find_first_of("/\\:*?\"<>|") == s.npos && s.back() != '.' && s.back() != ' ';
}
std::string info(std::string_view fp, std::string_view alias, std::string_view model, std::optional<bool> announce) {
    return "{\"alias\":" + quote(alias) +
           ",\"version\":\"2.2\",\"deviceModel\":" + quote(model) + ",\"deviceType\":\"mobile\",\"protocol\":\"https\","
           "\"port\":53317,\"download\":false,\"fingerprint\":" +
           quote(fp) + (announce ? (*announce ? ",\"announce\":true}" : ",\"announce\":false}") : "}");
}
std::string peer_model(const cJSON *obj) {
    auto model = field(obj, "deviceModel");
    return label(model, 96) ? model : std::string{};
}
std::optional<Peer> device(const cJSON *obj, std::string ip) {
    auto scheme = field(obj, "protocol");
    auto port = cJSON_GetObjectItemCaseSensitive(obj, "port");
    Peer p{field(obj, "alias"), std::move(ip), field(obj, "fingerprint"), 0, scheme == "https"};
    if (!label(p.alias, 96) || !label(p.fingerprint, 128) || !field(obj, "version").starts_with("2.") ||
        (!p.tls && scheme != "http") || !cJSON_IsNumber(port) || port->valueint < 1 ||
        port->valueint > 65535 || port->valueint != port->valuedouble)
        return {};
    if (p.tls) {
        for (auto &digit : p.fingerprint)
            if (digit >= 'a' && digit <= 'f') digit -= 'a' - 'A';
    }
    p.port = uint16_t(port->valueint);
    p.model = peer_model(obj);
    return p;
}
std::vector<Item> offer(const cJSON *files) {
    std::vector<Item> result;
    if (!cJSON_IsObject(files))
        return {};
    for (auto *f = files->child; f; f = f->next) {
        auto id = field(f, "id"), name = field(f, "fileName"), digest = field(f, "sha256");
        auto *n = cJSON_GetObjectItemCaseSensitive(f, "size");
        if (result.size() == 32 || !label(id, 128) || id != f->string || !safe_name(name) ||
            !cJSON_IsNumber(n) || n->valuedouble < 0 || n->valuedouble > 9007199254740991. ||
            std::floor(n->valuedouble) != n->valuedouble ||
            std::any_of(result.begin(), result.end(),
                        [&](const auto &v) { return v.id == id || v.name == name; }))
            return {};
        if (!digest.empty()) {
            if (digest.size() != 64 || digest.find_first_not_of("0123456789abcdefABCDEF") != digest.npos)
                return {};
            for (char &c : digest)
                if (c >= 'a' && c <= 'f')
                    c -= 32;
        }
        result.push_back({id, name, digest, {}, uint64_t(n->valuedouble)});
    }
    return result;
}
std::optional<Head> headers(std::string_view h, bool response) {
    auto end = h.find("\r\n");
    auto line = h.substr(0, end);
    auto a = line.find(' '), b = line.find(' ', a + 1);
    if (end == h.npos || a == h.npos)
        return {};
    Head out;
    if (response) {
        uint64_t status;
        if (!line.starts_with("HTTP/1.") || !decimal(line.substr(a + 1, b - a - 1), status) || status < 100 ||
            status > 599)
            return {};
        out.status = int(status);
    } else {
        if (b == h.npos || !line.substr(b + 1).starts_with("HTTP/1."))
            return {};
        out.method = line.substr(0, a);
        out.target = line.substr(a + 1, b - a - 1);
    }
    h.remove_prefix(end + 2);
    while (!h.starts_with("\r\n")) {
        end = h.find("\r\n");
        line = h.substr(0, end);
        auto colon = line.find(':');
        if (end == h.npos || !colon || colon == line.npos)
            return {};
        std::string key(line.substr(0, colon));
        for (char &c : key)
            if (c >= 'A' && c <= 'Z')
                c += 32;
        auto value = line.substr(colon + 1);
        while (value.starts_with(" ") || value.starts_with("\t"))
            value.remove_prefix(1);
        while (value.ends_with(" ") || value.ends_with("\t"))
            value.remove_suffix(1);
        if (key == "content-length") {
            if (out.has_length || !decimal(value, out.length))
                return {};
            out.has_length = true;
        } else if (key == "transfer-encoding") {
            if (out.chunked || value != "chunked")
                return {};
            out.chunked = true;
        }
        h.remove_prefix(end + 2);
    }
    if (out.chunked && out.has_length)
        return {};
    return out;
}
} // namespace ls
