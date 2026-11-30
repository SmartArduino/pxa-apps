/* PXA native GBA frontend. GPL-2.0-or-later. */
#include "core.h"
#include "native_core.h"
#include "pxa_native_gba.h"

static uint64_t backend;
static bool audio_enabled;
static rom_cache_t status;
static pxa_native_gba_frame_t frame;

int32_t emu_gba_native_open(uint32_t token, uint64_t file, uint32_t bytes) {
    uint8_t packet[PXA_NATIVE_GBA_OPEN_BYTES] = {PXA_NATIVE_GBA_ABI, PXA_GBA_NATIVE_MODE};
    pxa_store_u32(packet + PXA_NATIVE_GBA_OPEN_ROM_BYTES, bytes);
    pxa_store_u64(packet + PXA_NATIVE_GBA_OPEN_ROM_HANDLE, file);
    return pxa_control_call(PXA_NATIVE_GBA_SERVICE, PXA_NATIVE_GBA_OPEN, token, packet, sizeof(packet));
}

bool emu_gba_native_result(const pxa_event_t *event, uint32_t token, int32_t *result, uint64_t *handle) {
    if (event->service != PXA_NATIVE_GBA_SERVICE || event->opcode != PXA_NATIVE_GBA_OPEN ||
        event->token != token || event->payload_size < 4) return false;
    *handle = 0;
    *result = (int32_t)pxa_load_u32(event->payload);
    if (*result == PXA_STATUS_OK) {
        if (event->payload_size == 28) *handle = pxa_load_u64(event->payload + 4);
        if (!*handle) *result = PXA_STATUS_PROTOCOL_ERROR;
    }
    return true;
}

void emu_gba_native_accept(uint64_t handle, const pxa_event_t *event) {
    backend = handle;
    emu_core_info = (emu_core_info_t){
        .width = PXA_NATIVE_GBA_WIDTH, .height = PXA_NATIVE_GBA_HEIGHT,
        .stride = PXA_NATIVE_GBA_WIDTH, .aspect_num = 3, .aspect_den = 2,
        .rate_num = 16777216, .rate_den = 280896,
        .audio_rate = PXA_NATIVE_GBA_AUDIO_RATE, .checksum = pxa_load_u32(event->payload + 12),
    };
    for (unsigned i = 0; i < 12; ++i) {
        const uint8_t value = event->payload[16 + i];
        emu_core_info.title[i] = value >= 32 && value < 127 ? (char)value : ' ';
    }
    emu_core_info.title[12] = 0;
    emu_core_log("EMU NATIVE GBA backend=%u", PXA_GBA_NATIVE_MODE);
}

void emu_core_close(void) {
    if (backend) (void)pxa_close_handle(backend);
    backend = 0;
    frame.audio_frames = 0;
    status.error = 0;
}

const rom_cache_t *emu_core_rom_cache(void) { return &status; }
void emu_core_set_audio_enabled(bool enabled) { audio_enabled = enabled; }

void emu_core_frame_render(uint16_t p1, uint16_t p2, bool render) {
    (void)p2;
    if (!backend) return;
    frame.buttons = (uint16_t)(((p1 & (EMU_PAD_A | EMU_PAD_B)) >> 4) |
        ((p1 & (EMU_PAD_START | EMU_PAD_SELECT)) >> 8) |
        ((p1 & (EMU_PAD_RIGHT | EMU_PAD_LEFT | EMU_PAD_UP | EMU_PAD_DOWN)) << 4) |
        ((p1 & EMU_PAD_R) >> 1) | ((p1 & EMU_PAD_L) << 1));
    frame.outputs = (render ? PXA_NATIVE_GBA_VIDEO : 0) | (audio_enabled ? PXA_NATIVE_GBA_AUDIO : 0);
    if (pxa_io(backend, PXA_NATIVE_GBA_STEP, (uint8_t *)&frame, sizeof(frame)) != PXA_STATUS_OK ||
        frame.audio_frames > PXA_NATIVE_GBA_AUDIO_CAPACITY) {
        frame.audio_frames = 0;
        status.error = 1;
    }
}

const uint16_t *emu_core_video(void) { return frame.pixels; }

const int16_t *emu_core_audio(size_t *frames) {
    if (frames) *frames = frame.audio_frames;
    return frame.audio;
}

size_t emu_core_save_size(void) { return backend ? PXA_NATIVE_GBA_BATTERY_SIZE : 0; }

bool emu_core_save_export(uint8_t *data, size_t size) {
    return backend && size == PXA_NATIVE_GBA_BATTERY_SIZE &&
        pxa_io(backend, PXA_NATIVE_GBA_BATTERY_READ, data, size) == PXA_STATUS_OK;
}

bool emu_core_save_import(const uint8_t *data, size_t size) {
    return backend && size == PXA_NATIVE_GBA_BATTERY_SIZE &&
        pxa_io(backend, PXA_NATIVE_GBA_BATTERY_WRITE, (uint8_t *)data, size) == PXA_STATUS_OK;
}

size_t emu_state_size(void) { return 0; }
const char *emu_state_save(void *data, size_t size) {
    (void)data;
    (void)size;
    return "Native GBA supports cartridge saves only";
}
const char *emu_state_load(const void *data, size_t size) {
    (void)data;
    (void)size;
    return "Native GBA supports cartridge saves only";
}
