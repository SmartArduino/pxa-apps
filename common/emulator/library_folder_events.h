/* Integrates directory grants with the existing asynchronous ROM listing. */
static void library_scanned(void);
static void library_scan_complete(void);

static void library_read_entry(void) {
    if (pxa_fs_request_read_directory(T_ENTRY, directory)) library_scanned();
}

static void library_clear_folder(void) {
    emu_rom_names_clear(&rom_names[ROM_LIBRARY_FOLDER], &source_count[ROM_LIBRARY_FOLDER],
                        &name_capacity[ROM_LIBRARY_FOLDER]);
}

static void library_scan_folder(void) {
    library_folder_fresh = false;
    library_clear_folder();
    source = ROM_LIBRARY_FOLDER;
    names = rom_names[source];
    count = scan_errors = 0;
    scan_pending = 1;
    directory = library_folder.root;
    library_read_entry();
}

static bool library_queue_folder(void) {
    if (library_folder_fresh) {
        library_scan_folder();
        return true;
    }
    if (library_folder.saved && !library_folder.pending &&
        !pxa_directory_grant_open(&library_folder, false, UI_FOLDER_PURPOSE)) {
        library_folder_waiting = true;
        return true;
    }
    return false;
}

static unsigned library_default_source(void) {
    if (preferred_source == ROM_LIBRARY_FOLDER ? library_folder.root != 0 : source_count[preferred_source] != 0)
        return preferred_source;
    for (unsigned i = ROM_LIBRARY_PRIVATE; i < ROM_LIBRARY_FOLDER; ++i)
        if (source_count[i]) return i;
    return library_folder.root ? ROM_LIBRARY_FOLDER : ROM_LIBRARY_MEDIA;
}

static bool library_source_visible(unsigned index) {
    return index == ROM_LIBRARY_FOLDER ? library_folder.root != 0 : source_count[index] != 0;
}

static unsigned library_visible_sources(void) {
    return library_source_visible(0) + library_source_visible(1) + library_source_visible(2);
}

static unsigned library_source_at(unsigned slot) {
    for (unsigned i = 0; i < ROM_LIBRARY_SOURCES; ++i)
        if (library_source_visible(i) && slot-- == 0) return i;
    return ROM_LIBRARY_SOURCES;
}

static const char *library_source_label(unsigned index) {
    return index == ROM_LIBRARY_FOLDER ? UI_FOLDER : index == ROM_LIBRARY_MEDIA ? UI_SD : UI_FLASH;
}

static void library_choose_folder(void) {
    if (mode != MENU || scan_pending || import_pending || file) return;
    int32_t status = pxa_directory_grant_open(&library_folder, true, UI_FOLDER_PURPOSE);
    if (status && status != PXA_STATUS_BUSY)
        (void)pxa_window_show_toast(3000, UI_FOLDER_UNAVAILABLE, strlen(UI_FOLDER_UNAVAILABLE));
}

static inline bool library_folder_event(const pxa_event_t *event) {
    if (event->service != PXA_PERMISSION_SERVICE &&
        (event->token < PXA_LIBRARY_DIRECTORY_RESTORE || event->token > PXA_LIBRARY_DIRECTORY_SAVE))
        return false;
    const uint64_t prior_root = library_folder.root;
    const bool picking = library_folder.picking;
    int32_t status = 0;
    const pxa_directory_grant_event_t result =
        pxa_directory_grant_event(&library_folder, event, UI_FOLDER_PURPOSE, &status);
    if (result == PXA_DIRECTORY_GRANT_IGNORED) return false;
    if (result == PXA_DIRECTORY_GRANT_READY) {
        library_folder_fresh = true;
        if (picking || !prior_root) preferred_source = ROM_LIBRARY_FOLDER;
        if (mode == MENU && (!scan_pending || library_folder_waiting)) {
            library_folder_waiting = false;
            library_scan_folder();
        }
    } else if (result == PXA_DIRECTORY_GRANT_REVOKED) {
        library_folder_fresh = false;
        if (directory && directory == prior_root) {
            /* Its outstanding entry reply still owns the shared scan token. */
            directory = 0;
            library_clear_folder();
            names = NULL;
            count = 0;
        }
        if (mode == MENU && !scan_pending) {
            library_clear_folder();
            library_scan_complete();
        }
    }
    if (result == PXA_DIRECTORY_GRANT_FAILED || result == PXA_DIRECTORY_GRANT_REVOKED) {
        if (library_folder_waiting) {
            library_folder_waiting = false;
            library_scan_complete();
        }
        if (status != PXA_STATUS_CANCELLED && (picking || result == PXA_DIRECTORY_GRANT_REVOKED))
            (void)pxa_window_show_toast(3000, UI_FOLDER_UNAVAILABLE, strlen(UI_FOLDER_UNAVAILABLE));
    }
    return true;
}
