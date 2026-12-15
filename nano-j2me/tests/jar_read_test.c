/* SPDX-License-Identifier: GPL-3.0-or-later */
#define PORT_CUSTOM_FRONTEND 1
#include "../frontend.c"
#include <assert.h>

enum { NORMAL, SHORT_READ, OVERSIZE_READ, END_EARLY, CANCEL_READ };
static const uint64_t file_handle = UINT64_C(1) << 32;
static unsigned scenario, reads, polls, sleeps, closes, sent;
static uint64_t expected_root;
static unsigned requests, directory_entries, scanning;
static const unsigned bytes_total = 2 * JAR_READ_BYTES + 17;

const pxa_event_t *port_rpc(uint16_t service, uint16_t opcode, const void *data, uint32_t length) {
    static uint8_t reply[32];
    static pxa_event_t event;
    const uint8_t *raw = data;
    if (scanning) {
        assert(service == PXA_FS_SERVICE && opcode == PXA_FS_READ_DIRECTORY && length == 8);
        assert(pxa_load_u64(raw) == f.directory.root);
        static uint8_t body[128];
        size_t offset = 4, encoded;
        const unsigned entry = directory_entries++;
        if (entry == 0) {
            pxa_store_u32(body, (uint32_t)PXA_STATUS_IO_ERROR);
        } else if (entry == 201) {
            pxa_store_u32(body, 0);
            assert(pxa_wire_record_encode(body + offset, sizeof(body) - offset, 7, NULL, 0, &encoded));
            offset += encoded;
        } else {
            char name[48];
            int bytes = snprintf(name, sizeof(name), "%03u 示例.JAR", 201 - entry);
            uint8_t kind = PXA_FS_KIND_REGULAR, file_size[8] = {7};
            pxa_store_u32(body, 0);
            assert(pxa_wire_record_encode(body + offset, sizeof(body) - offset, 4,
                                          (const uint8_t *)name, bytes, &encoded));
            offset += encoded;
            assert(pxa_wire_record_encode(body + offset, sizeof(body) - offset, 5, &kind, 1, &encoded));
            offset += encoded;
            assert(pxa_wire_record_encode(body + offset, sizeof(body) - offset, 6, file_size, 8, &encoded));
            offset += encoded;
        }
        event = (pxa_event_t){service, opcode, 1, body, offset};
        return &event;
    }
    assert(service == PXA_FS_SERVICE && opcode == PXA_FS_OPEN_AT && length == 24);
    assert(pxa_load_u64(raw) == expected_root && pxa_load_u16(raw + 12) == 10);
    assert(!memcmp(raw + 14, "sample.jar", 10));
    pxa_store_u64(reply + 4, file_handle);
    reply[12] = 1;
    pxa_store_u64(reply + 24, bytes_total);
    event = (pxa_event_t){service, opcode, 1, reply, sizeof(reply)};
    return &event;
}

int32_t pxa_call(uint32_t route, uint64_t token, const uint8_t *data, uint32_t length) {
    if (route != (PXA_CORE_SERVICE | PXA_CORE_CLOSE_HANDLE << 16)) {
        assert(token >= PXA_LIBRARY_DIRECTORY_RESTORE && token <= PXA_LIBRARY_DIRECTORY_ROOT);
        ++requests;
        return 0;
    }
    assert(!token && length == 8 && pxa_load_u64(data) == file_handle);
    ++closes;
    return 0;
}

int32_t pxa_io(uint64_t handle, uint32_t operation, uint8_t *out, uint32_t size) {
    assert(handle == file_handle && operation == PXA_FS_IO_READ);
    assert(size && size <= JAR_READ_BYTES && size <= bytes_total - sent);
    ++reads;
    if (scenario == SHORT_READ && reads == 1) return PXA_STATUS_WOULD_BLOCK;
    if (scenario == OVERSIZE_READ) return size + 1;
    if (scenario == END_EARLY && sent) return 0;
    if (scenario == SHORT_READ && size > 7000) size = 7000;
    for (unsigned i = 0; i < size; ++i) out[i] = (uint8_t)(sent + i);
    sent += size;
    return size;
}

void port_sleep(unsigned ms) { assert(ms == 1); ++sleeps; }
void port_poll_input(void) {
    ++polls;
    if (scenario == CANCEL_READ) f.exiting = 1;
}

void port_wake(void) {}
void port_log(const char *fmt, ...) { (void)fmt; }
int system_text_height(void) { return 20; }

static void test_library(void) {
    f.directory = (pxa_directory_grant_t){0};
    f.action = ACTION_NONE;
    start_library();
    assert(f.restoring_library && f.loading_library && f.action == ACTION_NONE && requests == 1);

    uint8_t payload[32] = {0}, grant[16] = {5, 6};
    size_t encoded;
    assert(pxa_wire_record_encode(payload + 4, sizeof(payload) - 4, 2, grant, sizeof(grant), &encoded));
    pxa_event_t event =
        {PXA_STORAGE_SERVICE, PXA_STORAGE_GET, PXA_LIBRARY_DIRECTORY_RESTORE, payload, 4 + encoded};
    assert(port_game_custom_event(&event));
    assert(f.restoring_library && f.action == ACTION_NONE && requests == 2);
    const uint64_t handle = UINT64_C(0x100000088);
    pxa_store_u64(payload + 4, handle);
    event = (pxa_event_t){PXA_PERMISSION_SERVICE, PXA_PERMISSION_ACQUIRE,
                          PXA_LIBRARY_DIRECTORY_PERMISSION, payload, 12};
    assert(port_game_custom_event(&event));
    assert(f.restoring_library && f.action == ACTION_NONE && requests == 3);
    pxa_store_u32(payload + 12, PXA_FS_RIGHT_READ | PXA_FS_RIGHT_ENUMERATE);
    event = (pxa_event_t){PXA_FS_SERVICE, PXA_FS_OPEN_ROOT, PXA_LIBRARY_DIRECTORY_ROOT, payload, 16};
    assert(port_game_custom_event(&event));
    assert(!f.restoring_library && f.action == ACTION_SCAN_FOLDER);

    f.media = 0;
    f.folder_selected = true;
    scanning = 1;
    scan();
    assert(!f.busy && !f.loading_library && directory_entries == 202);
    assert(f.library.count == 200 && !strcmp(f.library.items[0], "001 示例.JAR"));
    assert(!strcmp(f.library.items[199], "200 示例.JAR"));
    emu_rom_names_clear(&f.library);

    f.directory = (pxa_directory_grant_t){0};
    f.action = ACTION_NONE;
    start_library();
    pxa_store_u32(payload, (uint32_t)PXA_STATUS_NOT_FOUND);
    event = (pxa_event_t){PXA_STORAGE_SERVICE, PXA_STORAGE_GET,
                          PXA_LIBRARY_DIRECTORY_RESTORE, payload, 4};
    assert(port_game_custom_event(&event));
    assert(!f.restoring_library && f.action == ACTION_SCAN);
}

int main(void) {
    f.media = expected_root = 77;
    for (scenario = NORMAL; scenario <= CANCEL_READ; ++scenario) {
        reads = polls = sleeps = closes = sent = f.exiting = 0;
        nj_u4 size = 0;
        uint8_t *jar = nano_frontend_read_jar("sample.jar", &size);
        assert(closes == 1 && !f.busy);
        if (scenario == NORMAL || scenario == SHORT_READ) {
            assert(jar && size == bytes_total && sent == bytes_total);
            for (unsigned i = 0; i < size; ++i) assert(jar[i] == (uint8_t)i);
            assert(scenario == NORMAL ? (reads == 3 && polls == 3 && !sleeps) : (reads > 3 && sleeps == 1));
            free(jar);
        } else {
            assert(!jar && !size);
            assert(scenario != CANCEL_READ || (reads == 1 && polls == 1));
        }
    }
    f.folder_selected = true;
    f.directory.root = expected_root = 88;
    scenario = NORMAL;
    reads = polls = sleeps = closes = sent = f.exiting = 0;
    nj_u4 size = 0;
    uint8_t *jar = nano_frontend_read_jar("sample.jar", &size);
    assert(jar && size == bytes_total && closes == 1);
    free(jar);
    test_library();
    return 0;
}
