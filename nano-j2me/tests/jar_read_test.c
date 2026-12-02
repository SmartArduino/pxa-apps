/* SPDX-License-Identifier: GPL-3.0-or-later */
#define PORT_CUSTOM_FRONTEND 1
#include "../frontend.c"
#include <assert.h>

enum { NORMAL, SHORT_READ, OVERSIZE_READ, END_EARLY, CANCEL_READ };
static const uint64_t file_handle = UINT64_C(1) << 32;
static unsigned scenario, reads, polls, sleeps, closes, sent;
static uint64_t expected_root;
static const unsigned bytes_total = 2 * JAR_READ_BYTES + 17;

const pxa_event_t *port_rpc(uint16_t service, uint16_t opcode, const void *data, uint32_t length) {
    static uint8_t reply[32];
    static pxa_event_t event;
    const uint8_t *raw = data;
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
    assert(route == (PXA_CORE_SERVICE | PXA_CORE_CLOSE_HANDLE << 16));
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
    return 0;
}
