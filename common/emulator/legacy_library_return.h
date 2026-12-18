/* GPL-2.0-or-later. GB and NES share the cartridge-to-library transition. */
static uint64_t rom_load_token(unsigned request) {
    return (uint64_t)rom_load_generation << 32 | request;
}

static unsigned rom_load_reply(const pxa_event_t *event) {
    if (!(event->token >> 32)) return 0;
    switch ((unsigned)event->token) {
        case T_ROM:
        case T_ROM + 100:
        case T_ROM + 101:
        case T_ROM_REWIND:
        case T_SAVE_READ:
            return (unsigned)event->token;
        default:
            return 0;
    }
}

static void discard_rom_reply(const pxa_event_t *event, unsigned request) {
    if (request != T_ROM && request != T_SAVE_READ) return;
    if (event->opcode == PXA_FS_OPEN_AT) {
        pxa_fs_at_result_t opened;
        if (pxa_fs_parse_open_at(event, event->token, &opened) && !opened.status)
            pxa_close_handle(opened.handle);
    } else {
        pxa_fs_open_result_t opened;
        if (pxa_fs_parse_open(event, event->token, &opened) && !opened.status)
            pxa_close_handle(opened.handle);
    }
}

static void library_return_tick(void) {
    if (!library_return_pending) return;
    const bool cancelled = mode == LOADING;
    if (!cancelled && (save_pending || writing_save || save_replace_pending || reading_save))
        return;
    library_return_pending = false;
    if (!cancelled && save_failed) {
        redraw = 1;
        return;
    }

    legacy_core_close();
    close_handle(&rom_file.handle);
    close_handle(&file);
    free(rom_data);
    free(save_data);
    rom_data = save_data = NULL;
    rom_loaded = reading_save = save_baseline_valid = 0;
    snapshot_restored = false;
    legacy_audio_clear();
    release_input();

    if (!library_ready || library_folder_fresh || (source == ROM_LIBRARY_FOLDER && !library_folder.root)) {
        open_library();
        return;
    }
    mode = MENU;
    menu_focus = count ? MENU_FOCUS_LIST : MENU_FOCUS_FOLDER;
    redraw = 1;
}

static void return_to_library(void) {
    if (exit_requested) return;
    library_return_pending = true;
    if (snapshot_restored || save_failed) start_save();
    library_return_tick();
}
