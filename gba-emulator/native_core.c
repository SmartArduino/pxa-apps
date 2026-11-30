/* PXA native GBA frontend. GPL-2.0-or-later. */
#include "native_core.h"
#include "pxa_native_gba.h"
#include <stdlib.h>

uint64_t emu_gba_native_handle;
static bool audio_enabled;
static rom_cache_t status;
static pxa_native_gba_frame_t *frame;

bool emu_gba_native_available(void) {
    return pxa_control_call(PXA_NATIVE_GBA_SERVICE, PXA_NATIVE_GBA_PROBE, 0, NULL, 0) == PXA_STATUS_OK;
}

int32_t emu_gba_native_open(uint32_t token, uint64_t file, uint32_t bytes) {
    frame = malloc(sizeof(*frame));
    if (!frame) return PXA_STATUS_RESOURCE_LIMIT;
    frame->audio_frames = 0;
    uint8_t packet[PXA_NATIVE_GBA_OPEN_BYTES] = {PXA_NATIVE_GBA_ABI, PXA_NATIVE_GBA_AUTO};
    pxa_store_u32(packet + PXA_NATIVE_GBA_OPEN_ROM_BYTES, bytes);
    pxa_store_u64(packet + PXA_NATIVE_GBA_OPEN_ROM_HANDLE, file);
    int32_t result = pxa_control_call(PXA_NATIVE_GBA_SERVICE, PXA_NATIVE_GBA_OPEN, token, packet, sizeof(packet));
    if (result) emu_gba_native_close();
    return result;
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
    emu_gba_native_handle = handle;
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
    emu_core_log("EMU NATIVE GBA active");
}

void emu_gba_native_close(void) {
    if (emu_gba_native_handle) (void)pxa_close_handle(emu_gba_native_handle);
    emu_gba_native_handle = 0;
    free(frame);
    frame = NULL;
    status.error = 0;
}

const rom_cache_t *emu_gba_native_rom_cache(void) { return &status; }
void emu_gba_native_set_audio_enabled(bool enabled) { audio_enabled = enabled; }

void emu_gba_native_frame_render(uint16_t p1, bool render) {
    frame->buttons = (uint16_t)(((p1 & (EMU_PAD_A | EMU_PAD_B)) >> 4) |
        ((p1 & (EMU_PAD_START | EMU_PAD_SELECT)) >> 8) |
        ((p1 & (EMU_PAD_RIGHT | EMU_PAD_LEFT | EMU_PAD_UP | EMU_PAD_DOWN)) << 4) |
        ((p1 & EMU_PAD_R) >> 1) | ((p1 & EMU_PAD_L) << 1));
    frame->outputs = (render ? PXA_NATIVE_GBA_VIDEO : 0) | (audio_enabled ? PXA_NATIVE_GBA_AUDIO : 0);
    if (pxa_io(emu_gba_native_handle, PXA_NATIVE_GBA_STEP, (uint8_t *)frame, sizeof(*frame)) != PXA_STATUS_OK ||
        frame->audio_frames > PXA_NATIVE_GBA_AUDIO_CAPACITY) {
        frame->audio_frames = 0;
        status.error = 1;
    }
}

const uint16_t *emu_gba_native_video(void) { return frame->pixels; }

const int16_t *emu_gba_native_audio(size_t *frames) {
    if (frames) *frames = frame->audio_frames;
    return frame->audio;
}

size_t emu_gba_native_save_size(void) { return PXA_NATIVE_GBA_BATTERY_SIZE; }

bool emu_gba_native_save_export(uint8_t *data, size_t size) {
    return size == PXA_NATIVE_GBA_BATTERY_SIZE &&
        pxa_io(emu_gba_native_handle, PXA_NATIVE_GBA_BATTERY_READ, data, size) == PXA_STATUS_OK;
}

bool emu_gba_native_save_import(const uint8_t *data, size_t size) {
    return size == PXA_NATIVE_GBA_BATTERY_SIZE &&
        pxa_io(emu_gba_native_handle, PXA_NATIVE_GBA_BATTERY_WRITE, (uint8_t *)data, size) == PXA_STATUS_OK;
}
