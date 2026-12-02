/* GPL-2.0-or-later. Menu-only ROM library. */
#ifndef EMU_ROM_NAMES_H
#define EMU_ROM_NAMES_H
#include "packed_names.h"

/* Flash keeps its legacy roms/ namespace. SD opens the name relative to its
 * directory capability. Neither path is truncated into a fixed local array. */
static inline int emu_rom_open(uint64_t token, uint64_t media, int sd,
                               const char *name) {
    size_t bytes = strlen(name);
    if (sd) return pxa_fs_request_open_at(token, media, name, bytes, PXA_FS_OPEN_READ);
    char path[PXA_FS_MAX_PATH];
    if (bytes > sizeof(path) - 5) return PXA_STATUS_INVALID_ARGUMENT;
    memcpy(path, "roms/", 5);
    memcpy(path + 5, name, bytes);
    return pxa_fs_request_open(token, path, bytes + 5, PXA_FS_OPEN_READ);
}
#endif
