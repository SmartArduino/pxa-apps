/* PXA native GBA frontend. GPL-2.0-or-later. */
#pragma once
#include "core.h"
#include "pxa.h"

bool emu_gba_native_available(void);
int32_t emu_gba_native_open(uint32_t token, uint64_t file, uint32_t bytes);
bool emu_gba_native_result(const pxa_event_t *event, uint32_t token, int32_t *status, uint64_t *handle);
void emu_gba_native_accept(uint64_t handle, const pxa_event_t *event);
extern uint64_t emu_gba_native_handle;
static inline bool emu_gba_native_active(void) { return emu_gba_native_handle != 0; }
void emu_gba_native_close(void);
const rom_cache_t *emu_gba_native_rom_cache(void);
void emu_gba_native_set_audio_enabled(bool enabled);
void emu_gba_native_frame_render(uint16_t p1, bool render);
const uint16_t *emu_gba_native_video(void);
const int16_t *emu_gba_native_audio(size_t *frames);
size_t emu_gba_native_save_size(void);
bool emu_gba_native_save_export(uint8_t *data, size_t size);
bool emu_gba_native_save_import(const uint8_t *data, size_t size);
