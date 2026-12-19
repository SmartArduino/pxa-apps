/* Guest-side transport for the device catalog API. */

#include "store_client.h"
#include <algorithm>

#include "pxa_clock.h"
#include "pxa_device.h"
#include "pxa_net.h"
#include "pxa_permission.h"
#include "store_model.h"
#include "pxa_store_installer.h"

#define STORE_URL_CAPACITY 512
#define STORE_RESPONSE_TIMEOUT_MS UINT32_C(15000)

// An immutable, verified Host baseline, independent of the App's SDK version.
// Products with a newer verified baseline can override this build definition.
#ifndef STORE_PROFILE_SUFFIX
#define STORE_PROFILE_SUFFIX "-pxa-0.4.0-r3"
#endif

static const char device_permission_name[] = "device.identity";
static const char device_permission_scope[] = "mac.wifi.station.hardware";
static const char network_permission_name[] = "net.client";
static const char catalog_path[] = "/api/v2/catalog?profile=";
static const char artifact_path[] = "/api/v2/artifacts/";

static int append_text(char *output, size_t capacity, size_t *offset,
                       const char *value);

static int same_text(const char *left, const char *right) {
    while (*left != '\0' && *left == *right) {
        ++left;
        ++right;
    }
    return *left == *right;
}

int store_client_profile_for_device(char *output, size_t capacity,
                                    const char *target, const char *architecture,
                                    const char *engine, uint32_t formats,
                                    uint32_t installer_features) {
    size_t offset = 0;
    if (output == NULL || capacity == 0 || target == NULL ||
        architecture == NULL || engine == NULL ||
        (formats & (PXA_DEVICE_FORMAT_AOT | PXA_DEVICE_FORMAT_WASM)) == 0 ||
        !((same_text(target, "esp32-s3") &&
           same_text(architecture, "xtensa")) ||
          ((same_text(target, "esp32-s31") || same_text(target, "esp32-p4")) &&
           same_text(architecture, "riscv32")) ||
          ((same_text(target, "linux-x86_64") || same_text(target, "windows-x86_64")) &&
           same_text(architecture, "x86_64"))) ||
        !same_text(engine, "wamr"))
        return 0;
    const uint32_t native = PXA_STORE_CAP_RESOURCE_INSTALL | PXA_STORE_CAP_VOLUME_PLACEMENT;
    const char *suffix = STORE_PROFILE_SUFFIX;
    // P4 and Windows first appeared in the 0.9 published baseline. Never
    // request a nonexistent older profile or infer an unrelated CPU target.
    if (same_text(target, "esp32-p4") || same_text(target, "windows-x86_64")) {
        const uint32_t required = native | PXA_STORE_CAP_INDEXED_CONTAINER;
        if ((installer_features & required) != required) return 0;
        suffix = "-pxa-0.9.0";
    } else if ((installer_features & native) == native)
        suffix = (installer_features & PXA_STORE_CAP_INDEXED_CONTAINER)
            ? "-pxa-0.7.0" : "-pxa-0.5.0-r2";
    output[0] = '\0';
    return append_text(output, capacity, &offset, target) &&
           append_text(output, capacity, &offset, suffix);
}

static int append_text(char *output, size_t capacity, size_t *offset,
                       const char *value) {
    size_t index = 0;
    while (value[index] != '\0') {
        if (*offset + 1u >= capacity) return 0;
        output[(*offset)++] = value[index++];
    }
    output[*offset] = '\0';
    return 1;
}

static int append_u64(char *output, size_t capacity, size_t *offset,
                      uint64_t value) {
    char reverse[20];
    size_t count = 0;
    do {
        reverse[count++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value != 0 && count < sizeof(reverse));
    while (count != 0) {
        if (*offset + 1u >= capacity) return 0;
        output[(*offset)++] = reverse[--count];
    }
    output[*offset] = '\0';
    return 1;
}

/* Percent-encodes every byte outside the RFC 3986 unreserved set. */
static int append_query_value(char *output, size_t capacity, size_t *offset,
                              const char *value) {
    static const char hex[] = "0123456789ABCDEF";
    size_t index = 0;
    while (value[index] != '\0') {
        uint8_t byte = (uint8_t)value[index++];
        int unreserved = (byte >= 'a' && byte <= 'z') ||
                         (byte >= 'A' && byte <= 'Z') ||
                         (byte >= '0' && byte <= '9') || byte == '-' ||
                         byte == '.' || byte == '_' || byte == '~';
        if (unreserved) {
            if (*offset + 1u >= capacity) return 0;
            output[(*offset)++] = (char)byte;
        } else {
            if (*offset + 3u >= capacity) return 0;
            output[(*offset)++] = '%';
            output[(*offset)++] = hex[byte >> 4];
            output[(*offset)++] = hex[byte & 0x0fu];
        }
    }
    output[*offset] = '\0';
    return 1;
}

static int close_handle(uint64_t handle) {
    if (handle == 0) return 1;
    return pxa_close_handle(handle) == PXA_STATUS_OK;
}

void store_client_init(store_client_t *client) {
    client->device_permission = 0;
    client->network_permission = 0;
    client->body_handle = 0;
    client->response_size = 0;
    client->response_flags = 0;
    client->response_length = 0;
    client->http_status = 0;
    client->stream_waiting = 0;
    client->device_permission_resolved = 0;
    client->has_network_permission = 0;
    client->has_mac = 0;
    for (size_t index = 0; index < sizeof(client->mac); ++index)
        client->mac[index] = 0;
}

int store_client_acquire_device_permission(uint8_t *packet,
                                           size_t packet_capacity) {
    uint32_t packet_size = 0;
    return pxa_permission_build(
               packet, packet_capacity, PXA_PERMISSION_ACQUIRE,
               STORE_REQUEST_DEVICE_PERMISSION, device_permission_name,
               sizeof(device_permission_name) - 1u,
               (const uint8_t *)device_permission_scope,
               sizeof(device_permission_scope) - 1u, &packet_size) &&
           pxa_control_packet(packet, packet_size) == PXA_STATUS_OK;
}

int store_client_acquire_network_permission(uint8_t *packet,
                                            size_t packet_capacity) {
    static const char scope[] = PXA_STORE_ORIGIN;
    uint32_t packet_size = 0;
    return pxa_permission_build(
               packet, packet_capacity, PXA_PERMISSION_ACQUIRE,
               STORE_REQUEST_NETWORK_PERMISSION, network_permission_name,
               sizeof(network_permission_name) - 1u,
               (const uint8_t *)scope, sizeof(scope) - 1u,
               &packet_size) &&
           pxa_control_packet(packet, packet_size) == PXA_STATUS_OK;
}

int store_client_fetch_mac(const store_client_t *client) {
    return pxa_device_request_get_mac(
               STORE_REQUEST_DEVICE_MAC,
               PXA_DEVICE_MAC_WIFI_STATION_HARDWARE,
               client->device_permission) == PXA_STATUS_OK;
}

int store_client_build_catalog_url(char *output, size_t capacity,
                                   const char *profile,
                                   const char *device_id, uint64_t cursor,
                                   const char *query, const char *kind,
                                   const char *category, const char *sort, uint8_t page_size) {
    size_t offset = 0;
    if (output == NULL || capacity == 0 || capacity > STORE_URL_CAPACITY ||
        profile == NULL || profile[0] == '\0' ||
        page_size == 0 || page_size > STORE_MAX_APPS)
        return 0;
    output[0] = '\0';
    if (!append_text(output, capacity, &offset, PXA_STORE_ORIGIN) ||
        !append_text(output, capacity, &offset, catalog_path) ||
        !append_query_value(output, capacity, &offset, profile) ||
        !append_text(output, capacity, &offset, "&channel=") ||
        !append_query_value(output, capacity, &offset, PXA_STORE_CHANNEL) ||
        !append_text(output, capacity, &offset, "&view=compact&page_size=") ||
        !append_u64(output, capacity, &offset, page_size))
        return 0;
    if (sort != NULL && sort[0] != '\0') {
        if (!same_text(sort, "featured") && !same_text(sort, "updated") &&
            !same_text(sort, "downloads") && !same_text(sort, "name")) return 0;
        if (!append_text(output, capacity, &offset, "&sort=") ||
            !append_query_value(output, capacity, &offset, sort)) return 0;
    }
    if (kind != NULL && kind[0] != '\0') {
        if (!append_text(output, capacity, &offset, "&kind=") ||
            !append_query_value(output, capacity, &offset, kind))
            return 0;
    }
    if (category != NULL && category[0] != '\0') {
        if (!append_text(output, capacity, &offset, "&category=") ||
            !append_query_value(output, capacity, &offset, category))
            return 0;
    }
    if (device_id != NULL && device_id[0] != '\0') {
        if (!append_text(output, capacity, &offset, "&device_id=") ||
            !append_query_value(output, capacity, &offset, device_id))
            return 0;
    }
    if (cursor != 0) {
        if (!append_text(output, capacity, &offset, "&cursor=") ||
            !append_u64(output, capacity, &offset, cursor))
            return 0;
    }
    if (query != NULL && query[0] != '\0') {
        if (!append_text(output, capacity, &offset, "&q=") ||
            !append_query_value(output, capacity, &offset, query))
            return 0;
    }
    return offset != 0;
}

int store_client_build_app_url(char *output, size_t capacity,
                               const char *profile, const char *app_id,
                               const char *device_id) {
    size_t offset = 0;
    if (output == NULL || capacity == 0 || capacity > STORE_URL_CAPACITY ||
        profile == NULL || profile[0] == '\0' ||
        app_id == NULL || app_id[0] == '\0')
        return 0;
    output[0] = '\0';
    if (!append_text(output, capacity, &offset, PXA_STORE_ORIGIN) ||
        !append_text(output, capacity, &offset, "/api/v2/apps/") ||
        !append_query_value(output, capacity, &offset, app_id) ||
        !append_text(output, capacity, &offset, "?profile=") ||
        !append_query_value(output, capacity, &offset, profile) ||
        !append_text(output, capacity, &offset, "&channel=") ||
        !append_query_value(output, capacity, &offset, PXA_STORE_CHANNEL) ||
        !append_text(output, capacity, &offset, "&view=compact&icon_size=64"))
        return 0;
    if (device_id != NULL && device_id[0] != '\0') {
        if (!append_text(output, capacity, &offset, "&device_id=") ||
            !append_query_value(output, capacity, &offset, device_id))
            return 0;
    }
    return offset != 0;
}

int store_client_build_identity_url(char *output,size_t capacity,const char *profile,
    const char *app_id,const char *root,const char *device_id, bool check_only) {
    if(!root)return 0;
    for(size_t i=0;i<64;++i)if(!((root[i]>='0' && root[i]<='9') || (root[i]>='a' && root[i]<='f')))return 0;
    if(root[64] || !store_client_build_app_url(output,capacity,profile,app_id,device_id))return 0;
    size_t offset=0;while(output[offset])++offset;
    return append_text(output,capacity,&offset,"&lineage_root_key_id=") && append_text(output,capacity,&offset,root) &&
        (!check_only || append_text(output,capacity,&offset,"&check_only=true"));
}

int store_client_build_variant_url(char *output, size_t capacity, const char *profile,
    const char *app_id, const char *root, const char *device_id, store_package_format_t format) {
    if (format != STORE_FORMAT_AUTO && format != STORE_FORMAT_AOT && format != STORE_FORMAT_WASM)
        return 0;
    if (!store_client_build_identity_url(output, capacity, profile, app_id, root, device_id)) return 0;
    if (format == STORE_FORMAT_AUTO) return 1;
    size_t offset = 0;
    while (output[offset]) ++offset;
    return append_text(output, capacity, &offset, "&artifact_format=") &&
           append_text(output, capacity, &offset, format == STORE_FORMAT_WASM ? "wasm" : "aot");
}

static bool parse_download_ticket(const char *ticket_path, uint64_t &expiry) {
    size_t index = 0;
    static const char download_suffix[] = "/download?expires=";
    static const char signature_key[] = "&signature=";
    if (ticket_path == NULL) return false;
    while (index < STORE_MAX_DOWNLOAD_TICKET && ticket_path[index] != '\0')
        ++index;
    if (index == STORE_MAX_DOWNLOAD_TICKET) return 0;
    index = 0;
    while (artifact_path[index] != '\0') {
        if (ticket_path[index] != artifact_path[index]) return 0;
        ++index;
    }
    if (ticket_path[index] < '0' || ticket_path[index] > '9') return 0;
    while (ticket_path[index] >= '0' && ticket_path[index] <= '9') ++index;
    for (size_t suffix = 0; download_suffix[suffix] != '\0'; ++suffix)
        if (ticket_path[index++] != download_suffix[suffix]) return 0;
    if (ticket_path[index] < '0' || ticket_path[index] > '9') return 0;
    expiry = 0;
    while (ticket_path[index] >= '0' && ticket_path[index] <= '9') {
        const uint8_t digit = uint8_t(ticket_path[index++] - '0');
        if (expiry > (UINT64_MAX - digit) / 10u) return false;
        expiry = expiry * 10u + digit;
    }
    for (size_t key = 0; signature_key[key] != '\0'; ++key)
        if (ticket_path[index++] != signature_key[key]) return 0;
    for (size_t digit = 0; digit < 64u; ++digit) {
        uint8_t byte = (uint8_t)ticket_path[index++];
        if (!((byte >= '0' && byte <= '9') ||
              (byte >= 'a' && byte <= 'f'))) return 0;
    }
    return index < STORE_MAX_DOWNLOAD_TICKET && ticket_path[index] == '\0';
}

int store_client_build_download_url(char *output, size_t capacity,
                                    const char *ticket_path) {
    if (output == NULL || capacity == 0 || capacity > STORE_URL_CAPACITY) return 0;
    output[0] = '\0';
    uint64_t expiry;
    size_t offset = 0;
    return parse_download_ticket(ticket_path, expiry) &&
           append_text(output, capacity, &offset, PXA_STORE_ORIGIN) &&
           append_text(output, capacity, &offset, ticket_path);
}

bool store_client_download_ticket_reusable(const char *ticket_path,
                                           uint64_t obtained_ms, uint64_t now_ms,
                                           int64_t unix_seconds) {
    // Use a fresh view and leave time for the Host to authenticate and ask for consent.
    constexpr uint64_t max_age_ms = 60000;
    constexpr uint64_t min_remaining_seconds = 120;
    constexpr int64_t earliest_clock = 1700000000; // Detect an unset RTC.
    if (!obtained_ms || now_ms < obtained_ms || now_ms - obtained_ms >= max_age_ms ||
        unix_seconds < earliest_clock) return false;
    uint64_t expiry;
    return parse_download_ticket(ticket_path, expiry) &&
           expiry > uint64_t(unix_seconds) + min_remaining_seconds;
}

int32_t store_client_fetch_status(store_client_t *client, uint64_t request_id,
                                 const char *url, size_t url_length,
                                 uint32_t max_response_bytes, uint8_t *packet,
                                 size_t packet_capacity) {
    static const char accept_name[] = "accept";
    static const uint8_t accept_value[] = "application/json";
    static const pxa_net_header_t headers[] = {
        {accept_name, sizeof(accept_name) - 1u, accept_value,
         sizeof(accept_value) - 1u},
    };
    pxa_net_request_t request{};
    client->response_size = 0;
    client->response_length = 0;
    client->response_flags = 0;
    client->http_status = 0;
    client->stream_waiting = 0;
    request.method = PXA_NET_GET;
    request.url = url;
    request.url_size = (uint16_t)url_length;
    request.permission_handle = client->network_permission;
    request.max_response_bytes = max_response_bytes;
    request.timeout_ms = STORE_RESPONSE_TIMEOUT_MS;
    request.headers = headers;
    request.header_count = 1;
    return pxa_net_submit(packet, packet_capacity, PXA_NET_HTTP_REQUEST, request_id, &request);
}

int store_client_fetch(store_client_t *client, uint64_t request_id,
                       const char *url, size_t url_length,
                       uint32_t max_response_bytes, uint8_t *packet,
                       size_t packet_capacity) {
    return store_client_fetch_status(client, request_id, url, url_length,
        max_response_bytes, packet, packet_capacity) == PXA_STATUS_OK;
}

int store_client_close_body(store_client_t *client) {
    int ok = close_handle(client->body_handle);
    client->body_handle = 0;
    client->stream_waiting = 0;
    return ok;
}

int store_client_consume_body(store_client_t *client, uint8_t *body,
                              size_t body_capacity) {
    uint8_t overflow;
    // Bound synchronous Host reads so a buffered response cannot monopolize an event.
    for (unsigned read = 0; read < 8; ++read) {
        uint32_t remaining =
            (uint32_t)(body_capacity - client->response_size);
        uint8_t *output = remaining == 0 ? &overflow
                                         : body + client->response_size;
        uint32_t capacity = remaining == 0 ? 1u : std::min(remaining, 2048u);
        int32_t count = pxa_io(client->body_handle, PXA_NET_IO_READ,
                                  output, capacity);
        if (count == PXA_STATUS_WOULD_BLOCK) break;
        if (count < 0 || (remaining == 0 && count != 0) ||
            (uint32_t)(count < 0 ? 0 : count) > remaining) {
            (void)store_client_close_body(client);
            return count < 0 ? count :
                   remaining == 0 ? STORE_BODY_LIMIT : STORE_BODY_ERROR;
        }
        if (count == 0) {
            client->stream_waiting = 0;
            return STORE_BODY_DONE;
        }
        client->response_size += (uint32_t)count;
    }
    client->stream_waiting = 1;
    return STORE_BODY_WAITING;
}
