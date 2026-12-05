// SPDX-License-Identifier: MIT
#pragma once
#include "cJSON.h"
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ls {
using Json = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>;
Json parse(const std::string &body);
std::string field(const cJSON *object, const char *key);
std::string quote(std::string_view s);
std::string encode(std::string_view s);
std::string param(std::string_view target, std::string_view key);
bool decimal(std::string_view s, uint64_t &out, int base = 10);
bool safe_name(const std::string &s);
std::string hex(const unsigned char *p, size_t size);
std::string random_id();
std::string info(std::string_view fingerprint, std::string_view alias, std::string_view model, std::optional<bool> announce = {});
struct Peer {
    std::string alias, ip, fingerprint;
    uint16_t port;
    bool tls;
    uint64_t last_seen = 0;
    std::string model;
    uint64_t last_registration = 0;
    bool registration_pending = false;
};
std::string peer_model(const cJSON *object);
std::optional<Peer> device(const cJSON *object, std::string ip);
struct Item {
    std::string id, name, digest, token;
    uint64_t size;
    bool uploading = false, done = false;
    uint64_t written = 0;
};
std::vector<Item> offer(const cJSON *files);
struct Head {
    std::string method, target;
    int status = 0;
    bool has_length = false, chunked = false;
    uint64_t length = 0;
};
std::optional<Head> headers(std::string_view header, bool response);
constexpr std::string_view api = "/api/localsend/v2/";
} // namespace ls
