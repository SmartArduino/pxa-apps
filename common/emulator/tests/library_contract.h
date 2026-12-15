/* UTF-8 directory entries use the real Guest FS codec and frontend scanner. */
static void library_test_entry(const char *name) {
    uint8_t payload[1100]={0},packet[1132];uint32_t size;size_t at=4,written;
    assert(pxa_wire_record_encode(payload+at,sizeof(payload)-at,4,
        (const uint8_t*)name,strlen(name),&written));at+=written;
    const uint8_t kind=PXA_FS_KIND_REGULAR;
    assert(pxa_wire_record_encode(payload+at,sizeof(payload)-at,5,&kind,1,&written));at+=written;
    const uint8_t file_size[8]={0};
    assert(pxa_wire_record_encode(payload+at,sizeof(payload)-at,6,file_size,8,&written));at+=written;
    assert(pxa_build_message(packet,sizeof(packet),PXA_FS_SERVICE,
        PXA_FS_READ_DIRECTORY,T_ENTRY,payload,(uint32_t)at,&size));
    assert(pxa_app_on_event(packet,size)==PXA_EVENT_HANDLED);
}
static void test_library_contract(const char *extension) {
    mode=MENU;source=1;names=rom_names[1].items;count=0;scan_pending=1;
    directory=media=UINT64_C(0x100000001);
    char first[32],last[32],chinese[769];
    snprintf(first,sizeof(first),"before.%s",extension);
    snprintf(last,sizeof(last),"after.%s",extension);
    memcpy(chinese,"中文",6);
    memset(chinese+6,'a',sizeof(chinese)-6);
    const size_t ext=strlen(extension);
    chinese[768-ext-1]='.';memcpy(chinese+768-ext,extension,ext);chinese[768]=0;
    library_test_entry(first);
    library_test_entry(chinese);
    library_test_entry(last);
    assert(count==3 && strlen(names[1])==768 && strcmp(names[1],chinese)==0);
    assert(strcmp(names[2],last)==0); // A long entry cannot hide later ROMs.
    for(unsigned i=0;i<200;++i) {
        char row[48];snprintf(row,sizeof(row),"game-%u.%s",i,extension);
        library_test_entry(row);
    }
    assert(count==203); // No fixed 128-row ceiling.
    library_test_entry("../invalid.sfc");
    assert(scan_pending && count==203); // Malformed row cannot end scanning.
    library_test_entry(last);assert(count==204);
    emu_rom_names_sort(&rom_names[source]);
    for(unsigned i=1;i<count;++i)assert(strcmp(names[i-1],names[i])<=0);
    emu_rom_names_clear(&rom_names[1]);
    names=NULL;count=0;directory=media=0;scan_pending=0;
}

#ifndef EMU_LIBRARY_TEST_NO_MEDIA_TIMEOUT
static void library_test_media_path(int32_t status, const char *path) {
    uint8_t payload[1024]={0},packet[1056];uint32_t size;
    size_t length=path?strlen(path):0;
    assert(length+6<=sizeof(payload));
    pxa_store_u32(payload,(uint32_t)status);
    pxa_store_u16(payload+4,(uint16_t)length);
    if(length)memcpy(payload+6,path,length);
    assert(pxa_build_message(packet,sizeof(packet),PXA_FS_SERVICE,
        PXA_FS_APP_MEDIA_PATH,T_MEDIA_PATH,payload,(uint32_t)(status?4:length+6),&size));
    assert(pxa_app_on_event(packet,size)==PXA_EVENT_HANDLED);
}
static void test_media_path_contract(void) {
    sd_media_path_pending=1;redraw=0;
    library_test_media_path(0,"/sdcard/中文/roms");
    assert(!sd_media_path_pending && redraw && !strcmp(sd_media_path,"/sdcard/中文/roms"));
    /* Display paths are optional and limited to 255 bytes by FS 0.4. A long
     * simulator state directory must not leave the library querying forever. */
    char long_path[293];memset(long_path,'a',sizeof(long_path)-1);long_path[292]=0;
    sd_media_path_pending=1;redraw=0;
    library_test_media_path(0,long_path);
    assert(!sd_media_path_pending && !sd_media_path[0] && redraw);
    sd_media_path_pending=1;redraw=0;
    library_test_media_path(PXA_STATUS_UNSUPPORTED,NULL);
    assert(!sd_media_path_pending && !sd_media_path[0] && redraw);
    /* A Host that never completes this optional request cannot block the
     * import instructions either. Exercise the real clock-tick path. */
    sd_media_path_pending=1;sd_media_path_started=0;redraw=0;background=1;
    tick(1000);tick(3000999);assert(sd_media_path_pending && !redraw);
    tick(3001000);assert(!sd_media_path_pending && redraw);
    background=0;
}
#endif


static void folder_test_event(uint16_t service, uint16_t opcode, uint64_t token,
                              const uint8_t *body, uint32_t size) {
    uint8_t packet[112];
    uint32_t length;
    assert(pxa_build_message(packet, sizeof(packet), service, opcode, token, body, size, &length));
    assert(pxa_app_on_event(packet, length) == PXA_EVENT_HANDLED);
}

static void test_folder_contract(void) {
    const uint64_t permission_handle = UINT64_C(0x10000002a);
    const uint64_t folder_handle = UINT64_C(0x10000002b);
    uint8_t body[44] = {0};
    pxa_i18n_init(&i18n, &pxa_app_i18n_bundle);
    mode = MENU;
    source = preferred_source = ROM_LIBRARY_MEDIA;
    directory = file = scan_pending = import_pending = 0;
    library_folder = (pxa_directory_grant_t){0};

    pxa_directory_grant_restore(&library_folder);
    size_t written;
    const uint8_t grant[16] = {1, 2, 3, 4};
    assert(pxa_wire_record_encode(body + 4, sizeof(body) - 4, 2, grant, sizeof(grant), &written));
    folder_test_event(PXA_STORAGE_SERVICE, PXA_STORAGE_GET, PXA_LIBRARY_DIRECTORY_RESTORE, body, 4 + written);
    assert(library_folder.saved && !library_folder.picking &&
           library_folder.pending == PXA_LIBRARY_DIRECTORY_PERMISSION);

    pxa_store_u64(body + 4, permission_handle);
    folder_test_event(PXA_PERMISSION_SERVICE, PXA_PERMISSION_ACQUIRE,
                      PXA_LIBRARY_DIRECTORY_PERMISSION, body, 12);
    assert(library_folder.permission == permission_handle &&
           library_folder.pending == PXA_LIBRARY_DIRECTORY_ROOT);
    pxa_store_u64(body + 4, folder_handle);
    pxa_store_u32(body + 12, PXA_FS_RIGHT_READ | PXA_FS_RIGHT_ENUMERATE);
    folder_test_event(PXA_FS_SERVICE, PXA_FS_OPEN_ROOT, PXA_LIBRARY_DIRECTORY_ROOT, body, 16);
    assert(source == ROM_LIBRARY_FOLDER && directory == folder_handle && scan_pending);
    library_scanned();
    assert(library_folder.root == folder_handle && source == ROM_LIBRARY_FOLDER && !scan_pending);

    library_choose_folder();
    assert(library_folder.picking && library_folder.pending == PXA_LIBRARY_DIRECTORY_ROOT);
    pxa_store_u32(body, (uint32_t)PXA_STATUS_CANCELLED);
    folder_test_event(PXA_FS_SERVICE, PXA_FS_REQUEST_ACCESS, PXA_LIBRARY_DIRECTORY_ROOT, body, 4);
    assert(!library_folder.pending && library_folder.saved && library_folder.root == folder_handle &&
           !memcmp(library_folder.grant, grant, sizeof(grant)));
    pxa_directory_grant_close_root(&library_folder);
    library_folder = (pxa_directory_grant_t){0};
    source = preferred_source = ROM_LIBRARY_MEDIA;
}

/* GB and NES retain the list through the normal pause/save and Back paths. */
#if defined(EMU_TEST_LEGACY_RETURN)
static void test_legacy_library_return(void) {
    mode = PAUSED;
    library_ready = true;
    rom_loaded = save_pending = 1;
    source = ROM_LIBRARY_MEDIA;
    count = 10;
    selected = 8;
    page = 5;
    file = reading_save = writing_save = save_replace_pending = save_failed = 0;
    rom_data = malloc(512);
    save_data = malloc(256);
    assert(rom_data && save_data);
    rom_file.handle = UINT64_C(0x100000078);
    const unsigned before = closed;

    return_to_library();
    assert(library_return_pending && mode == PAUSED && rom_data && save_data && closed == before);
    save_pending = 0;
    memset(calls, 0, sizeof(calls));
    library_return_tick();
    assert(!library_return_pending && mode == MENU && library_ready && !rom_loaded);
    assert(!rom_file.handle && !rom_data && !save_data && closed == before + 1);
    assert(count == 10 && selected == 8 && page == 5 && !scan_pending);
    assert(calls[PXA_FS_SERVICE][PXA_FS_OPEN] == 0 &&
           calls[PXA_FS_SERVICE][PXA_FS_READ_DIRECTORY] == 0);

    mode = LOADING;
    rom_load_generation = 7;
    const uint64_t old = rom_load_token(T_ROM);
    return_to_library();
    assert(mode == MENU && library_ready);
    mode = LOADING;
    ++rom_load_generation;
    uint8_t reply[32] = {0};
    pxa_store_u64(reply + 4, UINT64_C(0x100000079));
    reply[12] = PXA_FS_KIND_REGULAR;
    pxa_store_u64(reply + 24, 8192);
    folder_test_event(PXA_FS_SERVICE, PXA_FS_OPEN_AT, old, reply, sizeof(reply));
    assert(mode == LOADING && !file && closed == before + 2);
    return_to_library();
    assert(mode == MENU && library_ready);
    library_ready = false;
}
#endif
