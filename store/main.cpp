/* PXA App Store. */


#include "pxa_app_messages.h"
#include "pxa_log.h"
#include <cstdio>
static void store_ui_command_failed(unsigned opcode, int status) {
    char text[80];
    std::snprintf(text, sizeof(text), "store: UI transaction opcode=%u failed status=%d", opcode, status);
    (void)pxa_log_write(3, text);
}
#define PXA_UI_COMMAND_FAILED(opcode, status) store_ui_command_failed(opcode, status)
#include "pxa_ui.h"
#include "pxa_clock.h"
#include "pxa_device.h"
#include "pxa_i18n.h"
#include "pxa_net.h"
#include "pxa_permission.h"
#include "pxa_store_installer.h"
#include "pxa_window.h"

#include "store_client.h"
#include "store_account.hpp"
#include <time.h>
#include "store_binding.h"
#include "search_image.h"
#include "store_json.h"
#include "store_model.h"
#include "store_layout.h"
#include "../common/cpp/round_display.hpp"
#include "store_viewer.hpp"
#include "store_size.hpp"
#include "store_progress.hpp"
#include <pxa/ui_wire.hpp>
#include "store_media.hpp"
#include <algorithm>
#include <cstdlib>
#include <cstdio>

#define STORE_SCREEN_CATALOG 0
#define STORE_SCREEN_DETAIL 1
#define STORE_SCREEN_SEARCH 2
#define STORE_SCREEN_INSTALLED 3
#define STORE_SCREEN_DOWNLOADS 4
#define STORE_SCREEN_SUCCESS 5
#define STORE_SCREEN_VIEWER 6
#define STORE_SCREEN_ACCOUNT 7
#define NODE_ACCOUNT_TAB 1800u
#define NODE_ACCOUNT_TAB_LABEL 1801u
#define NODE_ACCOUNT_TAB_ICON 1802u
#define NODE_ACCOUNT_BODY 1803u
#define NODE_ACCOUNT_TEXT 1804u
#define NODE_ACCOUNT_URL 1805u
#define NODE_ACCOUNT_CODE 1806u
#define NODE_ACCOUNT_HINT 1807u
#define NODE_ACCOUNT_ACTION 1808u
#define NODE_ACCOUNT_ACTION_LABEL 1809u
#define NODE_ACCOUNT_CANCEL 1810u
#define NODE_ACCOUNT_CANCEL_LABEL 1811u
#define NODE_ACCOUNT_WARNING 1812u
#define NODE_LIKE 1813u
#define NODE_LIKE_LABEL 1814u

static store::Account account;
static bool account_return_detail;
static uint64_t account_now() {
    struct timespec value{};
    if (clock_gettime(CLOCK_MONOTONIC, &value) != 0) return 0;
    return (uint64_t)value.tv_sec * 1000 + (uint64_t)value.tv_nsec / 1000000;
}

#define STORE_IDLE 0
#define STORE_LOADING 1
#define STORE_READY 2
#define STORE_DENIED 3
#define STORE_FAILED 4

#define STORE_ERROR_NONE 0
#define STORE_ERROR_PERMISSION 1
#define STORE_ERROR_UNSUPPORTED 2
#define STORE_ERROR_UNAVAILABLE 3
#define STORE_ERROR_TIMEOUT 4
#define STORE_ERROR_LIMIT 5
#define STORE_ERROR_PROTOCOL 6
#define STORE_ERROR_NOT_FOUND 7
#define STORE_ERROR_HTTP 8
#define STORE_ERROR_FAILED 9

/* Empty catalog pages are possible because the Host applies rollout policy per
 * item, so a bounded number of pages is chained without user interaction. */
#define STORE_MAX_CHAIN 4

/* Set to 1 to trace the request state machine through the Host Log service. */
#define STORE_TRACE 0

/* Search field shape. The text-input variant reports edits through text events
 * and lets a Host input method attach to the field; it needs a Host that
 * forwards PXA_UI_EVENT_TEXT, so it stays off while the firmware in the field
 * does not carry the text payload yet. */
#define STORE_SEARCH_TEXT_INPUT 1

/* Debug: open the search screen directly so the text input and the system
 * input method can be checked without tapping the header. */
#define STORE_DEBUG_START_SEARCH 0

#define NODE_ROOT 1u
#define NODE_HEADER 2u
#define NODE_HEADER_TITLE 3u
#define NODE_REFRESH 4u
#define NODE_REFRESH_ICON 5u
#define NODE_REFRESH_LABEL 6u
#define NODE_FILTERS 7u
/* The status text lives in the footer next to the load-more button. */
#define NODE_STATUS_INLINE 49u
#define NODE_STATUS 8u
#define NODE_STATUS_TEXT 22u
#define NODE_COUNT 9u
#define NODE_LIST 10u
#define NODE_EMPTY 11u
#define NODE_FOOTER 12u
#define NODE_LOAD_MORE 13u
#define NODE_LOAD_MORE_LABEL 14u
#define NODE_BACK 15u
#define NODE_BACK_LABEL 16u
#define NODE_DETAIL_SCROLL 17u
#define NODE_DETAIL_STATUS 20u
#define NODE_HEADER_SEPARATOR 21u
#define NODE_INSTALL_BUTTON 18u
#define NODE_INSTALL_LABEL 19u
#define NODE_FORMAT_BUTTON 2200u
#define NODE_FORMAT_LABEL 2201u
#define NODE_KIND_ALL 96u
#define NODE_KIND_BASE 100u
#define NODE_CATEGORY_ALL 97u
#define NODE_CATEGORY_BASE 120u
#define NODE_CHIP_STRIDE 4u
/* Search screen: fixed nodes 40..53, then one row per keyboard line. */
#define NODE_SEARCH_BACK 40u
#define NODE_SEARCH_BACK_LABEL 41u
#define NODE_SEARCH_BAR 42u
#define NODE_SEARCH_CLEAR 43u
#define NODE_SEARCH_CLEAR_LABEL 44u
#define NODE_SEARCH_FIELD 45u
#define NODE_SEARCH_TEXT 46u
#define NODE_SEARCH_KEYBOARD 47u
#define NODE_SEARCH_ICON 48u
#define NODE_SEARCH_SUBMIT 56u
#define NODE_CLEAR_QUERY 57u
#define NODE_CLEAR_QUERY_LABEL 58u
#define NODE_SEARCH_EMPTY 53u
#define NODE_SEARCH_EMPTY_ICON 54u
#define NODE_SEARCH_EMPTY_TEXT 55u
#define NODE_SEARCH_ROW_BASE 50u
/* Catalog header search action; only used on the catalog surface. */
#define NODE_SEARCH_BUTTON 60u
#define NODE_SEARCH_BUTTON_LABEL 61u
/* Bottom tab bar and the header status line. */
#define NODE_TABBAR 62u
#define NODE_TAB_APPS 63u
#define NODE_TAB_APPS_LABEL 64u
#define NODE_TAB_APPS_ICON 1020u
#define NODE_TAB_GAMES 66u
#define NODE_TAB_GAMES_LABEL 67u
#define NODE_TAB_GAMES_ICON 1021u
#define NODE_HEADER_STATUS 69u
#define NODE_HEADER_ROW 70u
#define NODE_INSTALLED_ACTION 81u
#define NODE_INSTALLED_ACTION_LABEL 82u
#define NODE_DOWNLOADS_ACTION 83u
#define NODE_DOWNLOADS_ACTION_LABEL 84u
#define NODE_INSTALLED_ACTION_ICON 1022u
#define NODE_DOWNLOADS_ACTION_ICON 1023u
#define NODE_LIBRARY_STATUS 87u
#define NODE_LIBRARY_CHECK 88u
#define NODE_LIBRARY_CHECK_LABEL 89u
#define NODE_DOWNLOAD_STATUS 1650u
#define NODE_DOWNLOAD_BYTES 1651u
#define NODE_DOWNLOAD_TRACK 1652u
#define NODE_DOWNLOAD_FILL 1653u
#define NODE_LIBRARY_BASE 1100u
#define NODE_LIBRARY_STRIDE 12u
#define NODE_SUCCESS_OVERLAY 1500u
#define NODE_SUCCESS_ICON 1501u
#define NODE_SUCCESS_OPEN 1502u
#define NODE_SUCCESS_LATER 1504u
#define NODE_SUCCESS_ICON_LABEL 1506u
#define NODE_SUCCESS_NAME 1507u
#define NODE_SUCCESS_BODY 1508u
#define NODE_SUCCESS_ACTIONS 1509u
#define NODE_KEY_BASE 300u
#define NODE_KEY_COUNT 28u
#define NODE_KEY_STRIDE 2u
#define NODE_DETAIL_HERO 30u
#define NODE_DETAIL_HERO_ICON 31u
#define NODE_DETAIL_HERO_LETTER 32u
#define NODE_DETAIL_HERO_INFO 33u
#define NODE_DETAIL_HERO_NAME 34u
#define NODE_DETAIL_HERO_META 35u
#define NODE_DETAIL_HERO_IMAGE 36u
#define NODE_CARD_BASE 200u
#define NODE_CARD_STRIDE 12u
#define NODE_CARD_CONTINUATION 10000u
#define NODE_DETAIL_SECTION_BASE 900u
#define NODE_DETAIL_SECTION_STRIDE 4u
#define NODE_DETAIL_ROW_BASE 1000u
#define NODE_DETAIL_ROW_STRIDE 4u
#define NODE_SORT_BASE 1640u
#define STORE_SORT_COUNT 4u
#define NODE_TECHNICAL 1600u
#define NODE_TECHNICAL_LABEL 1601u
#define NODE_GALLERY 1610u
#define NODE_GALLERY_IMAGE 1611u
#define NODE_GALLERY_PLACEHOLDER 1612u
#define NODE_GALLERY_BAR 1613u
#define NODE_GALLERY_PREV 1614u
#define NODE_GALLERY_PREV_LABEL 1615u
#define NODE_GALLERY_COUNT 1616u
#define NODE_GALLERY_NEXT 1617u
#define NODE_GALLERY_NEXT_LABEL 1618u
#define NODE_VIEWPORT 1620u
#define NODE_VIEWER_CONTENT 1621u
#define NODE_VIEWER_IMAGE 1622u
#define NODE_VIEWER_STATUS 1623u
#define NODE_VIEWER_CONTROLS 1624u
#define NODE_VIEWER_PREV 1625u
#define NODE_VIEWER_PREV_LABEL 1626u
#define NODE_VIEWER_ZOOM 1627u
#define NODE_VIEWER_ZOOM_LABEL 1628u
#define NODE_VIEWER_NEXT 1629u
#define NODE_VIEWER_NEXT_LABEL 1630u

#define SECTION_SUMMARY 0u
#define SECTION_CHANGELOG 1u
#define SECTION_PERMISSIONS 2u
#define SECTION_SERVICES 3u
#define SECTION_INSTALL 4u
#define SECTION_DOWNLOAD_SIZE 5u

#define ROW_VERSION 0u
#define ROW_SIZE 1u
#define ROW_CHANNEL 2u
#define ROW_SEQUENCE 3u
#define ROW_PUBLISHER 4u
#define ROW_DIGEST 5u
#define ROW_PROFILE 6u
#define ROW_SDK 7u
#define ROW_PLATFORMS 8u
#define ROW_CODE_SIZE 9u
#define ROW_RESOURCE_SIZE 10u

#define ICON_STOP_CHECK "\xef\x80\x8d"
#define ICON_REFRESH "\xef\x80\xa1"
#define ICON_BACK "\xef\x81\x93"
/* HOME is present in both LVGL's symbol font and the product's compact
 * Font Awesome font. The previous TH_LIST (U+F00B) is not portable. */
#define ICON_APPS "\xef\x80\x95"
#define ICON_GAMES "\xef\x81\x8b"
#define ICON_INSTALLED "\xef\x80\x8c"
#define ICON_DOWNLOADS "\xef\x80\x99"

enum class UpdateScan { idle, running, complete, stopped };
enum class UpdateResult : uint8_t { unknown, current, available };

// Image and account services have separate token ranges. Ignore results from
// cancelled lookups even when a new scan already uses the shared JSON client.
static constexpr uint64_t update_token_base = UINT64_C(0x5500000000000000);
static bool is_update_token(uint64_t token) {
    return (token >> 56) == (update_token_base >> 56);
}

typedef struct {
    pxa_i18n_t i18n;
    store_client_t client;
    store_catalog_t catalog;
    uint32_t catalog_first;
    store_app_t detail;
    store_gallery_t gallery;
    struct DetailSnapshot {
        store_app_t item;
        store_gallery_t gallery;
        uint64_t seen_at;
    } recent_details[2];
    uint64_t detail_seen_at;
    uint8_t screenshot;
    store::ViewerTransform viewer;
    store::ViewerContacts viewer_contacts;
    uint64_t viewer_frame_us;
    uint8_t technical_expanded;
    uint8_t filters_expanded;
    uint64_t bound_icons[STORE_MAX_APPS];
    uint64_t bound_hero;
    uint64_t bound_screenshot;
    bool bound_screenshot_failed;
    uint8_t detail_ready;
    uint8_t detail_state;
    uint8_t screen;
    uint8_t state;
    uint8_t error;
    uint8_t selected;
    uint8_t busy;
    uint8_t chain;
    uint8_t install_feedback;
    uint8_t uninstall_feedback;
    uint8_t install_refresh;
    uint8_t downloading;
    uint8_t download_started;
    uint64_t downloaded_bytes;
    uint64_t download_total;
    uint64_t download_painted_at;
    uint64_t download_paint_at;
    uint8_t installed_count;
    uint8_t download_count;
    uint8_t failed_count;
    uint8_t deleting_index;
    uint8_t success_return_screen;
    UpdateScan update_scan;
    uint32_t update_serial;
    uint8_t update_found;
    uint8_t update_failed;
    uint8_t update_detail_target;
    uint8_t update_index;
    UpdateResult update_results[PXA_STORE_INSTALLED_MAX];
    pxa_store_installed_app_t installed[PXA_STORE_INSTALLED_MAX];
    pxa_store_download_entry_t downloads[PXA_STORE_DOWNLOAD_MAX];
    char failed_apps[PXA_STORE_DOWNLOAD_MAX][STORE_MAX_APP_ID];
    char completed_app_id[STORE_MAX_APP_ID];
    char completed_identity[130];
    char expected_detail_identity[130];
    struct { char identity[130],ticket[256],sha256[65],filename[20];uint64_t size; } install_candidate;
    uint8_t namespace_waiting;
    uint8_t install_retries;
    uint64_t install_retry_at;
    bool file_install_active;
    store_package_format_t preferred_format;
    /* A restart (chip, tab, refresh or search) requested while a catalog
     * request is in flight is replayed when that request completes. */
    uint8_t pending_restart;
    /* Node the current drag started on, so its samples share one origin. */
    uint32_t pointer_node;
    /* Set while a gesture is a drag; a drag must never count as a click. */
    uint8_t drag_active;
    /* Last pointer sample on the list, to read the drag direction even when
     * the content has no room left to scroll. */
    int32_t pointer_y;
    uint32_t detail_target;
    uint32_t detail_revision;
    uint8_t display_shape;
    uint32_t panel_diameter;
    uint8_t kind_index;
    uint8_t catalog_kind;
    uint8_t sort_index;
    int16_t category_entry;
    uint64_t pending_request;
    uint32_t safe_insets[4];
    uint32_t bar_insets[4];
    uint32_t density_q16;
    uint32_t corner_radii[4];
    uint32_t width;
    uint32_t height;
    int32_t auto_load_mark;
    /* Item count of the last viewport fill request, so a server that stops
     * producing items cannot spin. */
    uint8_t fill_count;
    uint8_t snapshot_received;
    uint8_t snapshot_attempts;
    store_taxonomy_t taxonomy;
    char draft[STORE_MAX_QUERY];
    int32_t list_scroll;
    uint64_t catalog_media_at;
    int32_t installed_scroll;
    int32_t downloads_scroll;
    int32_t detail_scroll;
    uint32_t generation;
    uint64_t request_cursor;
    char query[STORE_MAX_QUERY];
    char url[512];
    char device_id[24];
    char profile[64];
    pxa_device_runtime_info_t runtime_info;
    bool runtime_pending;
    bool runtime_ready;
    bool installer_pending;
    uint8_t profile_ready;
    uint8_t installer_ready;
    uint32_t installer_features;
    char scratch[384];
    char status[64];
    uint8_t packet[3072];
    uint8_t *body;
    uint32_t body_capacity;
    uint32_t body_limit;
    uint8_t transport_retries;
    uint64_t transport_retry_at;
    bool background;
    store::ViewerGesture viewer_gesture;
} store_state_t;

static store_state_t app;

static bool install_pending() {
    return app.install_refresh || app.namespace_waiting || app.install_retry_at ||
           app.downloading || app.file_install_active;
}

static uint32_t catalog_card_node(uint32_t index) {
    return index < STORE_MAX_APPS ? NODE_CARD_BASE + index * NODE_CARD_STRIDE
        : NODE_CARD_CONTINUATION + (index - STORE_MAX_APPS) * NODE_CARD_STRIDE;
}

static int catalog_card_index(uint32_t node) {
    const uint32_t first = node >= NODE_CARD_CONTINUATION ? NODE_CARD_CONTINUATION : NODE_CARD_BASE;
    if (node < first || (node - first) % NODE_CARD_STRIDE) return -1;
    uint32_t index = (node - first) / NODE_CARD_STRIDE;
    if (first == NODE_CARD_CONTINUATION) index += STORE_MAX_APPS;
    else if (index >= STORE_MAX_APPS) return -1;
    return index >= app.catalog_first && index - app.catalog_first < app.catalog.count
        ? int(index - app.catalog_first) : -1;
}

/* Layout metrics follow the density-independent size so the same App is
 * comfortable on a 296x240 panel and on a large phone display. */
typedef struct {
    uint16_t header_height;
    uint16_t status_height;
    uint16_t card_height;
    uint16_t header_pad_h;
    uint16_t header_pad_v;
    uint16_t action_height;
    uint16_t action_pad_h;
    uint16_t chip_height;
    uint16_t chip_pad_h;
    uint16_t chip_gap;
    uint16_t chips_row_height;
    uint16_t card_pad;
    uint16_t card_gap;
    uint16_t card_radius;
    uint16_t card_icon;
    uint16_t list_pad_h;
    uint16_t list_gap;
    uint16_t tab_height;
    uint16_t hero_icon;
    uint16_t search_height;
    uint16_t key_height;
    uint16_t key_gap;
    uint8_t title_role;
} store_metrics_t;

/* header_height, status_height, card_height, header_pad_h, header_pad_v,
 * action_height, action_pad_h, chip_height, chip_pad_h, chip_gap,
 * chips_row_height, card_pad, card_gap, card_radius, card_icon, list_pad_h,
 * list_gap, tab_height, hero_icon, search_height, key_height, key_gap,
 * title_role */
static const store_metrics_t metrics_compact = {
    38, 0, 48, 10, 2, 30, 9, 26, 10, 5, 28, 5, 6, 8, 32, 10, 5, 42, 36, 32,
    25, 3, PXA_UI_FONT_ROLE_BODY};
static const store_metrics_t metrics_regular = {
    60, 18, 96, 16, 4, 32, 12, 32, 14, 8, 42, 10, 8, 8, 48, 16, 7, 48, 56,
    42, 30, 4, PXA_UI_FONT_ROLE_TITLE};
static const store_metrics_t metrics_large = {
    74, 22, 124, 22, 8, 38, 16, 38, 18, 10, 52, 14, 10, 8, 60, 22, 8, 56,
    72, 50, 34, 5, PXA_UI_FONT_ROLE_HEADLINE};

static uint16_t effective_inset(uint8_t edge);
static unsigned filter_height();

static bool round_layout() {
    return app.display_shape == PXA_UI_DISPLAY_SHAPE_CIRCLE &&
        round_display::standard_circle(app.panel_diameter, app.panel_diameter,
            app.safe_insets[3], app.safe_insets[0], app.safe_insets[1], app.safe_insets[2]);
}

static const store_metrics_t metrics_round_compact = {
    38, 0, 42, 4, 2, 29, 6, 26, 8, 4, 28, 3, 5, 8, 30, 3, 3, 30, 36, 32,
    25, 3, PXA_UI_FONT_ROLE_BODY};

static const store_metrics_t *metrics(void) {
    if (app.width < 340u) return round_layout() ? &metrics_round_compact : &metrics_compact;
    if (app.width >= 480u) return &metrics_large;
    return &metrics_regular;
}

static unsigned filter_height() { return app.filters_expanded ? metrics()->chips_row_height : 0; }


static const char *message(pxa_i18n_message_id_t id) {
    return pxa_i18n_cstr(&app.i18n, id);
}

/* The detail screen prefers the fetched single-item payload and falls back to
 * the catalog entry while the request is pending or after a failure. */
static int text_equal(const char *left, const char *right);

static const store_app_t *detail_item(void) {
    if (app.update_detail_target || app.screen == STORE_SCREEN_DETAIL) return &app.detail;
    return app.detail_ready ? &app.detail
                           : store_catalog_at_const(&app.catalog, app.selected);
}

template <typename Item>
static int item_identity(const Item *item,char identity[130]) {
    if(!item)return 0;
    int n=snprintf(identity,130,"%s:%s",item->lineage_root_key_id,item->app_id);
    return n>0 && n<130 && pxa_store_identity_valid(identity);
}
static const pxa_store_installed_app_t *installed_for(const store_app_t *item) {
    char identity[130];if(!item_identity(item,identity))return NULL;
    for(uint8_t index=0;index<app.installed_count;++index)
        if(text_equal(app.installed[index].identity,identity))return &app.installed[index];
    return NULL;
}
static void toast_failure(pxa_i18n_message_id_t,int32_t);
static void launch_item(const store_app_t *item) {
    char identity[130];
    if(!item_identity(item,identity) || !pxa_store_manage(PXA_STORE_LAUNCH_IDENTITY_REQUEST,STORE_REQUEST_LAUNCH,
            identity,app.packet,sizeof(app.packet)))toast_failure(PXA_MSG_STATUS_FAILED,PXA_STATUS_BAD_STATE);
}

template <typename Item>
static bool newer_release(const Item *item, const pxa_store_installed_app_t &installed) {
    return item->release_sequence && installed.sequence
        ? item->release_sequence > installed.sequence
        : !text_equal(item->version, installed.version);
}

static bool has_update(const store_app_t *item) {
    const auto *installed = installed_for(item);
    return installed && newer_release(item, *installed);
}

static bool installed_update_available(uint8_t index) {
    if (app.update_results[index] != UpdateResult::unknown)
        return app.update_results[index] == UpdateResult::available;
    const auto &entry = app.installed[index];
    for (uint8_t i = 0; i < app.catalog.count; ++i) {
        const auto *item = store_catalog_at_const(&app.catalog, i);
        if (text_equal(item->app_id, entry.app_id) && installed_for(item) == &entry)
            return newer_release(item, entry);
    }
    return false;
}

static size_t string_length(const char *value) {
    size_t size = 0;
    if (value == NULL) return 0;
    while (value[size] != '\0') ++size;
    return size;
}

static int text_equal(const char *left, const char *right) {
    size_t index = 0;
    while (left[index] != '\0' && right[index] != '\0') {
        if (left[index] != right[index]) return 0;
        ++index;
    }
    return left[index] == right[index];
}

static void copy_text(char *output, size_t capacity, const char *value) {
    size_t index = 0;
    if (capacity == 0) return;
    while (value != NULL && value[index] != '\0' && index + 1u < capacity) {
        output[index] = value[index];
        ++index;
    }
    output[index] = '\0';
}

static size_t append_text(char *output, size_t capacity, size_t offset,
                          const char *value) {
    size_t index = 0;
    if (capacity == 0) return 0;
    while (value != NULL && value[index] != '\0' && offset + 1u < capacity)
        output[offset++] = value[index++];
    output[offset] = '\0';
    return offset;
}

static size_t append_u64(char *output, size_t capacity, size_t offset,
                         uint64_t value) {
    char reverse[20];
    size_t count = 0;
    do {
        reverse[count++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value != 0 && count < sizeof(reverse));
    while (count != 0 && offset + 1u < capacity)
        output[offset++] = reverse[--count];
    output[offset] = '\0';
    return offset;
}

/* Diagnostic channel used while bringing up a Host. It stays compiled out of
 * release packages. */
static void store_trace(const char *tag, uint32_t value) {
#if STORE_TRACE
    char message[64];
    size_t offset = append_text(message, sizeof(message), 0, "store ");
    offset = append_text(message, sizeof(message), offset, tag);
    offset = append_text(message, sizeof(message), offset, "=");
    (void)append_u64(message, sizeof(message), offset, value);
    (void)pxa_log_write(2, message);
#else
    (void)tag;
    (void)value;
#endif
}

static void format_size(char *output, size_t capacity, uint64_t bytes) {
    store::format_package_size({output, capacity}, bytes);
}

static void format_download_size(char *output, size_t capacity, const store_app_t *item) {
    uint64_t bytes;
    if (store::package_download_size(*item, bytes)) format_size(output, capacity, bytes);
    else copy_text(output, capacity, "—");
}

/* Shows only the leading bytes of a long digest or key identifier. */
static void format_short_id(char *output, size_t capacity, const char *value) {
    size_t index = 0;
    if (capacity == 0) return;
    while (value != NULL && value[index] != '\0' && index + 4u < capacity &&
           index < 16u) {
        output[index] = value[index];
        ++index;
    }
    if (value != NULL && value[index] != '\0' && index + 4u < capacity) {
        output[index++] = '.';
        output[index++] = '.';
        output[index++] = '.';
    }
    output[index] = '\0';
}

static void format_service_requirement(char *output, size_t capacity,
                                       const store_service_t *service) {
    size_t offset = append_text(output, capacity, 0, service->name);
    offset = append_text(output, capacity, offset, " ");
    offset = append_u64(output, capacity, offset, service->min_major);
    offset = append_text(output, capacity, offset, ".");
    offset = append_u64(output, capacity, offset, service->min_minor);
    if (service->max_major != service->min_major ||
        service->max_minor != UINT16_MAX) {
        offset = append_text(output, capacity, offset, "-");
        offset = append_u64(output, capacity, offset, service->max_major);
        offset = append_text(output, capacity, offset, ".");
        (void)append_u64(output, capacity, offset, service->max_minor);
    }
}

static const char *error_text(void) {
    pxa_i18n_argument_t argument;
    char code[12];
    switch (app.error) {
        case STORE_ERROR_PERMISSION: return message(PXA_MSG_STATUS_PERMISSION);
        case STORE_ERROR_UNSUPPORTED: return message(PXA_MSG_STATUS_UNSUPPORTED);
        case STORE_ERROR_UNAVAILABLE: return message(PXA_MSG_STATUS_UNAVAILABLE);
        case STORE_ERROR_TIMEOUT: return message(PXA_MSG_STATUS_TIMEOUT);
        case STORE_ERROR_LIMIT: return message(PXA_MSG_STATUS_LIMIT);
        case STORE_ERROR_PROTOCOL: return message(PXA_MSG_STATUS_PROTOCOL);
        case STORE_ERROR_NOT_FOUND: return message(PXA_MSG_STATUS_NOT_FOUND);
        case STORE_ERROR_HTTP:
            code[0] = '\0';
            (void)append_u64(code, sizeof(code), 0, app.client.http_status);
            argument.name = "code";
            argument.name_size = 4u;
            argument.type = PXA_I18N_ARGUMENT_STRING;
            argument.value.string.data = code;
            argument.value.string.size = string_length(code);
            (void)pxa_i18n_format(&app.i18n, PXA_MSG_STATUS_HTTP, &argument, 1u,
                                  app.status, sizeof(app.status));
            return app.status;
        default: return message(PXA_MSG_STATUS_FAILED);
    }
}

/* Store rows show a generated icon placeholder: the first character of the
 * application name on the accent color. Guest Apps cannot decode a remote
 * image, so this keeps the list readable without shipping icons. */
static void format_icon_letter(char *output, size_t capacity,
                               const char *name) {
    size_t length = 0;
    size_t size;
    if (capacity == 0) return;
    output[0] = '\0';
    if (name == NULL || name[0] == '\0' || capacity < 2u) return;
    if ((uint8_t)name[0] < 0x80u) {
        char value = name[0];
        if (value >= 'a' && value <= 'z') value = (char)(value - 'a' + 'A');
        output[0] = value;
        length = 1;
    } else {
        size = (uint8_t)name[0] >= 0xf0u ? 4u
               : (uint8_t)name[0] >= 0xe0u ? 3u
                                           : 2u;
        while (length < size && name[length] != '\0' &&
               length + 1u < capacity)
            output[length] = name[length], ++length;
    }
    output[length] = '\0';
}

static int create_icon_image(pxa_ui_transaction_t *tx, uint32_t image, uint32_t box,
                             uint16_t size, uint64_t handle) {
    return pxa_ui_create(tx, image, box, 0, PXA_UI_NODE_IMAGE) &&
        pxa_ui_set_length(tx, image, PXA_UI_PROPERTY_WIDTH, PXA_UI_LENGTH_PX, size) &&
        pxa_ui_set_length(tx, image, PXA_UI_PROPERTY_HEIGHT, PXA_UI_LENGTH_PX, size) &&
        pxa_ui_set_u8(tx, image, PXA_UI_PROPERTY_IMAGE_FIT, PXA_UI_IMAGE_FIT_CONTAIN) &&
        pxa_ui_set_image(tx, image, handle);
}

// Keep the fixed-size icon slot and the placeholder alive across image loads.
static int patch_app_icon(pxa_ui_transaction_t *tx, uint32_t box, uint32_t letter,
                          uint32_t image, uint16_t size, uint64_t before, uint64_t after) {
    if (before && after) return pxa_ui_set_image(tx, image, after);
    if (after)
        return pxa_ui_set_u8(tx, letter, PXA_UI_PROPERTY_VISIBLE, 0) &&
            pxa_ui_clear_property(tx, box, PXA_UI_PROPERTY_BACKGROUND) &&
            create_icon_image(tx, image, box, size, after);
    return pxa_ui_remove(tx, image) &&
        pxa_ui_set_theme_color(tx, box, PXA_UI_PROPERTY_BACKGROUND, PXA_UI_THEME_BORDER) &&
        pxa_ui_set_u8(tx, letter, PXA_UI_PROPERTY_VISIBLE, 1);
}

static int create_app_icon(pxa_ui_transaction_t *transaction, uint32_t box,
                           uint32_t letter, uint32_t image, uint32_t parent,
                           uint16_t size, const char *name, uint64_t handle) {
    char initial[8];
    format_icon_letter(initial, sizeof(initial), name);
    return pxa_ui_create(transaction, box, parent, 0, PXA_UI_NODE_BOX) &&
           pxa_ui_set_length(transaction, box, PXA_UI_PROPERTY_WIDTH,
                             PXA_UI_LENGTH_PX, (uint16_t)size) &&
           pxa_ui_set_length(transaction, box, PXA_UI_PROPERTY_HEIGHT,
                             PXA_UI_LENGTH_PX, (uint16_t)size) &&
           pxa_ui_set_u8(transaction, box, PXA_UI_PROPERTY_LAYOUT,
                         PXA_UI_LAYOUT_ROW) &&
           pxa_ui_set_u8(transaction, box, PXA_UI_PROPERTY_JUSTIFY,
                         PXA_UI_ALIGN_CENTER) &&
           pxa_ui_set_u8(transaction, box, PXA_UI_PROPERTY_ALIGN,
                         PXA_UI_ALIGN_CENTER) &&
           pxa_ui_set_dp(transaction, box, PXA_UI_PROPERTY_RADIUS,
                         8) &&
           (handle || pxa_ui_set_theme_color(transaction, box, PXA_UI_PROPERTY_BACKGROUND,
                                              PXA_UI_THEME_BORDER)) &&
           pxa_ui_create(transaction, letter, box, 0, PXA_UI_NODE_TEXT) &&
           pxa_ui_set_text(transaction, letter, initial,
                           string_length(initial)) &&
           pxa_ui_set_font_role(transaction, letter,
                                size >= 48 ? PXA_UI_FONT_ROLE_TITLE
                                           : PXA_UI_FONT_ROLE_BODY) &&
           pxa_ui_set_theme_color(transaction, letter,
                                  PXA_UI_PROPERTY_FOREGROUND,
                                  PXA_UI_THEME_PRIMARY) &&
           (!handle || (pxa_ui_set_u8(transaction, letter, PXA_UI_PROPERTY_VISIBLE, 0) &&
                        create_icon_image(transaction, image, box, size, handle)));
}

static int locale_is_chinese(void) {
    return app.i18n.locale_size >= 2u && app.i18n.locale[0] == 'z' &&
           app.i18n.locale[1] == 'h';
}

/* The device API ships both store locales; pick the one the Host reported. */
static const char *taxonomy_label(const char *label, const char *label_en) {
    if (locale_is_chinese())
        return label[0] != '\0' ? label : label_en;
    return label_en[0] != '\0' ? label_en : label;
}

/* Entry index + 1 for a canonical kind value, or 0 when the taxonomy has not
 * arrived yet. */
static uint8_t kind_entry_for(const char *value) {
    uint8_t index;
    for (index = 0; index < app.taxonomy.kind_count; ++index) {
        if (text_equal(app.taxonomy.kinds[index].value, value))
            return (uint8_t)(index + 1u);
    }
    return 0;
}

static const char *selected_kind_value(void) {
    if (app.kind_index == 0 || app.kind_index > app.taxonomy.kind_count)
        return app.catalog_kind ? "game" : PXA_STORE_DEFAULT_KIND;
    return app.taxonomy.kinds[app.kind_index - 1u].value;
}

static const char *selected_category_value(void) {
    if (app.category_entry < 0 ||
        app.category_entry >= (int16_t)app.taxonomy.category_count)
        return "";
    if (!text_equal(app.taxonomy.categories[app.category_entry].kind,
                    selected_kind_value()))
        return "";
    return app.taxonomy.categories[app.category_entry].value;
}

static uint8_t visible_category_count(void) {
    const char *kind = selected_kind_value();
    uint8_t index;
    uint8_t count = 0;
    if (kind[0] == '\0') return 0;
    for (index = 0; index < app.taxonomy.category_count; ++index) {
        if (text_equal(app.taxonomy.categories[index].kind, kind)) ++count;
    }
    return count;
}

static const char *status_text(void) {
    if (app.state == STORE_LOADING) return message(PXA_MSG_STATUS_LOADING);
    if (app.state == STORE_DENIED) return message(PXA_MSG_STATUS_DENIED);
    if (app.state == STORE_FAILED) return error_text();
    return message(PXA_MSG_STATUS_READY);
}

static pxa_i18n_message_id_t install_feedback_message(void) {
    switch (app.install_feedback) {
        case 1: return app.downloading ?
            PXA_MSG_STATUS_DOWNLOADING : PXA_MSG_STATUS_INSTALL_LOADING;
        case 2: return PXA_MSG_STATUS_INSTALL_SUCCESS;
        case 4: return PXA_MSG_STATUS_DOWNLOAD_FAILED;
        case 5: return PXA_MSG_STATUS_DOWNLOADED;
        case 6: return PXA_MSG_STATUS_STORAGE_FULL;
        case 7: return PXA_MSG_STATUS_INSTALL_CANCELLED;
        case 8: return PXA_MSG_STATUS_INSTALL_UNSUPPORTED;
        default: return PXA_MSG_STATUS_INSTALL_FAILED;
    }
}

static const char *detail_status_text(void) {
    if (app.install_feedback) return message(install_feedback_message());
    if (app.detail_state == STORE_LOADING)
        return message(PXA_MSG_STATUS_LOADING);
    if (app.detail_state == STORE_FAILED) return error_text();
    if (app.detail_state == STORE_READY) return message(PXA_MSG_STATUS_READY);
    return message(PXA_MSG_STATUS_WAITING);
}

static uint8_t status_color(void) {
    if (app.state == STORE_FAILED || app.state == STORE_DENIED)
        return PXA_UI_THEME_DANGER;
    if (app.state == STORE_READY && app.catalog.count != 0)
        return PXA_UI_THEME_SUCCESS;
    return PXA_UI_THEME_MUTED;
}

static uint8_t detail_status_color(void) {
    if (app.install_feedback == 3 || app.install_feedback == 4 || app.install_feedback == 6)
        return PXA_UI_THEME_DANGER;
    if (app.install_feedback == 1 || app.install_feedback == 7) return PXA_UI_THEME_MUTED;
    if (app.detail_state == STORE_FAILED) return PXA_UI_THEME_DANGER;
    if (app.detail_state == STORE_READY) return PXA_UI_THEME_SUCCESS;
    return PXA_UI_THEME_MUTED;
}


static uint8_t error_from_status(int32_t status) {
    switch (status) {
        case PXA_STATUS_UNSUPPORTED: return STORE_ERROR_UNSUPPORTED;
        case PXA_STATUS_DENIED: return STORE_ERROR_PERMISSION;
        case PXA_STATUS_TIMED_OUT: return STORE_ERROR_TIMEOUT;
        case PXA_STATUS_LIMIT_EXCEEDED: return STORE_ERROR_LIMIT;
        case PXA_STATUS_PROTOCOL_ERROR: return STORE_ERROR_PROTOCOL;
        case PXA_STATUS_UNAVAILABLE: return STORE_ERROR_UNAVAILABLE;
        case PXA_STATUS_NOT_FOUND: return STORE_ERROR_NOT_FOUND;
        default: return STORE_ERROR_FAILED;
    }
}

static void toast_failure(pxa_i18n_message_id_t title, int32_t status) {
    pxa_i18n_message_id_t reason = PXA_MSG_STATUS_FAILED;
    char text[PXA_WINDOW_TOAST_MAX_BYTES + 1u];
    size_t size;
    switch (error_from_status(status)) {
        case STORE_ERROR_PERMISSION: reason = PXA_MSG_STATUS_PERMISSION; break;
        case STORE_ERROR_UNSUPPORTED: reason = PXA_MSG_STATUS_UNSUPPORTED; break;
        case STORE_ERROR_UNAVAILABLE: reason = PXA_MSG_STATUS_UNAVAILABLE; break;
        case STORE_ERROR_TIMEOUT: reason = PXA_MSG_STATUS_TIMEOUT; break;
        case STORE_ERROR_LIMIT: reason = PXA_MSG_STATUS_LIMIT; break;
        case STORE_ERROR_PROTOCOL: reason = PXA_MSG_STATUS_PROTOCOL; break;
        case STORE_ERROR_NOT_FOUND: reason = PXA_MSG_STATUS_NOT_FOUND; break;
        default: break;
    }
    if (title == PXA_MSG_STATUS_INSTALL_FAILED || title == PXA_MSG_STATUS_DOWNLOAD_FAILED) {
        if (status == PXA_STATUS_DENIED) reason = PXA_MSG_STATUS_INSTALL_DENIED;
        else if (status == PXA_STATUS_BUSY) reason = PXA_MSG_STATUS_INSTALL_BUSY;
        else if (status == PXA_STATUS_RESOURCE_LIMIT) reason = PXA_MSG_STATUS_INSTALL_RESOURCES;
        else if (status == PXA_STATUS_UNSUPPORTED) reason = PXA_MSG_STATUS_INSTALL_UNSUPPORTED;
        else if (status == PXA_STATUS_QUOTA_EXCEEDED) reason = PXA_MSG_STATUS_STORAGE_FULL;
        else if (status == PXA_STATUS_INVALID_ARGUMENT) reason = PXA_MSG_STATUS_PROTOCOL;
        else if (status == PXA_STATUS_IO_ERROR) reason = PXA_MSG_STATUS_TRANSFER_FAILED;
    }
    copy_text(text, sizeof(text), message(title));
    size = string_length(text);
    if (size + 3u < sizeof(text)) {
        text[size++] = ':';
        text[size++] = ' ';
        copy_text(text + size, sizeof(text) - size, message(reason));
    }
    (void)pxa_window_show_toast(2600u, text, string_length(text));
}

static void toast_current_error(void) {
    char text[PXA_WINDOW_TOAST_MAX_BYTES + 1u];
    size_t size;
    copy_text(text, sizeof(text), message(PXA_MSG_STATUS_FAILED));
    size = string_length(text);
    if (size + 3u < sizeof(text)) {
        text[size++] = ':';
        text[size++] = ' ';
        copy_text(text + size, sizeof(text) - size, error_text());
    }
    (void)pxa_window_show_toast(2600u, text, string_length(text));
}

/* ------------------------------------------------------------------ */
/* Rendering                                                          */
/* ------------------------------------------------------------------ */

static int footer_status_text(char *output, size_t capacity);
static uint8_t catalog_columns(void);
static int create_chip(pxa_ui_transaction_t *transaction, uint32_t chip,
                       const char *text, uint8_t active);
static uint16_t effective_inset(uint8_t edge);
static uint16_t inset_padding(uint8_t edge, uint16_t margin);
static void ensure_window_snapshot(void);

// Root sides fit the scrolling body. Header and footer controls sit in
// narrower chords measured from their own outer edge.
static unsigned round_bar_padding(unsigned edge, unsigned normal) {
    if (!round_layout()) return normal;
    const auto inset = round_display::side_inset(app.width, effective_inset(edge)) + 2;
    const auto root = inset_padding(3, metrics()->list_pad_h);
    return std::max(normal, inset > root ? inset - root : 0u);
}

static int create_action_button(pxa_ui_transaction_t *transaction, uint32_t node,
                                uint32_t label_node, const char *text,
                                uint8_t enabled) {
    const store_metrics_t *m = metrics();
    const bool symbol = node == NODE_BACK || node == NODE_LIBRARY_CHECK;
    const char *visual = node == NODE_BACK ? ICON_BACK :
                         node == NODE_LIBRARY_CHECK ? (app.update_scan == UpdateScan::running ? ICON_STOP_CHECK : ICON_REFRESH) :
                         node == NODE_CLEAR_QUERY ? "×" : text;
    return pxa_ui_create_typed(transaction, node, NODE_HEADER_ROW, 0,
                                 PXA_UI_NODE_CONTROL, PXA_UI_CONTROL_BUTTON) &&
             pxa_ui_set_length(transaction, node, PXA_UI_PROPERTY_WIDTH,
                               PXA_UI_LENGTH_PX, m->action_height + 8u) &&
             pxa_ui_set_length(transaction, node, PXA_UI_PROPERTY_HEIGHT,
                               PXA_UI_LENGTH_PX, m->action_height) &&
             pxa_ui_set_u8(transaction, node, PXA_UI_PROPERTY_LAYOUT,
                           PXA_UI_LAYOUT_ROW) &&
             pxa_ui_set_u8(transaction, node, PXA_UI_PROPERTY_JUSTIFY,
                           PXA_UI_ALIGN_CENTER) &&
             pxa_ui_set_u8(transaction, node, PXA_UI_PROPERTY_ALIGN,
                           PXA_UI_ALIGN_CENTER) &&
             pxa_ui_set_dp(transaction, node, PXA_UI_PROPERTY_RADIUS,
                          m->action_height / 2u) &&
             pxa_ui_set_dp(transaction, node, PXA_UI_PROPERTY_BORDER_WIDTH,
                           node == NODE_BACK ? 0 : 1) &&
             pxa_ui_set_theme_color(transaction, node,
                                    PXA_UI_PROPERTY_BORDER_COLOR,
                                    PXA_UI_THEME_BORDER) &&
             (node == NODE_BACK ?
                  pxa_ui_set_rgba(transaction, node,
                                  PXA_UI_PROPERTY_BACKGROUND, 0) :
                  pxa_ui_set_theme_color(transaction, node,
                                          PXA_UI_PROPERTY_BACKGROUND,
                                          PXA_UI_THEME_SURFACE)) &&
             pxa_ui_set_u8(transaction, node, PXA_UI_PROPERTY_ENABLED, enabled) &&
             pxa_ui_set_event_mask(transaction, node,
                                   PXA_UI_EVENT_MASK_CLICK) &&
             pxa_ui_set_property(transaction, node,
                                 PXA_UI_PROPERTY_ACCESSIBILITY_LABEL,
                                 text, string_length(text)) &&
             (node == NODE_SEARCH_BUTTON
                  ? (pxa_ui_create(transaction, label_node, node, 0,
                                   PXA_UI_NODE_IMAGE) &&
                     pxa_ui_set_length(transaction, label_node,
                                       PXA_UI_PROPERTY_WIDTH,
                                       PXA_UI_LENGTH_PX, 20) &&
                     pxa_ui_set_length(transaction, label_node,
                                       PXA_UI_PROPERTY_HEIGHT,
                                       PXA_UI_LENGTH_PX, 20) &&
                     pxa_ui_set_u8(transaction, label_node,
                                    PXA_UI_PROPERTY_IMAGE_FIT,
                                    PXA_UI_IMAGE_FIT_CONTAIN) &&
                     store_search_image_set(transaction, label_node) &&
                     pxa_ui_set_theme_color(transaction, label_node,
                                            PXA_UI_PROPERTY_FOREGROUND,
                                            PXA_UI_THEME_PRIMARY) &&
                     pxa_ui_set_event_mask(transaction, label_node, 0))
                  : (pxa_ui_create(transaction, label_node, node, 0,
                                    PXA_UI_NODE_TEXT) &&
                     pxa_ui_set_text(transaction, label_node, visual,
                                     string_length(visual)) &&
                     pxa_ui_set_font_role(transaction, label_node,
                                          symbol ? PXA_UI_FONT_ROLE_ICON :
                                          node == NODE_CLEAR_QUERY ? PXA_UI_FONT_ROLE_TITLE : PXA_UI_FONT_ROLE_CAPTION) &&
                     pxa_ui_set_theme_color(transaction, label_node,
                                            PXA_UI_PROPERTY_FOREGROUND,
                                            node == NODE_BACK ? PXA_UI_THEME_TEXT :
                                                                PXA_UI_THEME_PRIMARY)));
}

/* Flat title row on the page background, like the system application pages.
 * The catalog adds the request state as a second line. */
static int create_header(pxa_ui_transaction_t *transaction, uint8_t mode,
                         const char *title, size_t title_size) {
    const store_metrics_t *m = metrics();
    uint8_t back = (uint8_t)(mode == STORE_SCREEN_DETAIL);
    uint8_t catalog = (uint8_t)(mode == STORE_SCREEN_CATALOG);
    int ok = pxa_ui_create(transaction, NODE_ROOT, 0, 0, PXA_UI_NODE_ROOT) &&
             pxa_ui_set_u8(transaction, NODE_ROOT, PXA_UI_PROPERTY_LAYOUT,
                           PXA_UI_LAYOUT_COLUMN) &&
             pxa_ui_set_theme_color(transaction, NODE_ROOT,
                                    PXA_UI_PROPERTY_BACKGROUND,
                                    PXA_UI_THEME_BACKGROUND) &&
             pxa_ui_set_padding(transaction, NODE_ROOT,
                                inset_padding(3, m->list_pad_h),
                                inset_padding(0, m->header_pad_v),
                                inset_padding(1, m->list_pad_h),
                                effective_inset(2)) &&
             pxa_ui_create(transaction, NODE_HEADER, NODE_ROOT, 0,
                           PXA_UI_NODE_BOX) &&
             pxa_ui_set_length(transaction, NODE_HEADER, PXA_UI_PROPERTY_WIDTH,
                               PXA_UI_LENGTH_FILL, 0) &&
             pxa_ui_set_length(transaction, NODE_HEADER, PXA_UI_PROPERTY_HEIGHT,
                               PXA_UI_LENGTH_PX, m->header_height) &&
             pxa_ui_set_u8(transaction, NODE_HEADER, PXA_UI_PROPERTY_LAYOUT,
                           PXA_UI_LAYOUT_COLUMN) &&
             pxa_ui_set_u8(transaction, NODE_HEADER, PXA_UI_PROPERTY_JUSTIFY,
                           PXA_UI_ALIGN_CENTER) &&
             pxa_ui_set_padding(transaction, NODE_HEADER, round_bar_padding(0, m->header_pad_h),
                               m->header_pad_v, round_bar_padding(0, m->header_pad_h), 4) &&
             pxa_ui_set_dp(transaction, NODE_HEADER, PXA_UI_PROPERTY_GAP, 3) &&
             pxa_ui_set_theme_color(transaction, NODE_HEADER,
                                    PXA_UI_PROPERTY_BACKGROUND,
                                    PXA_UI_THEME_BACKGROUND) &&
             pxa_ui_create(transaction, NODE_HEADER_ROW, NODE_HEADER, 0,
                           PXA_UI_NODE_BOX) &&
             pxa_ui_set_length(transaction, NODE_HEADER_ROW,
                               PXA_UI_PROPERTY_WIDTH, PXA_UI_LENGTH_FILL, 0) &&
             pxa_ui_set_length(transaction, NODE_HEADER_ROW,
                               PXA_UI_PROPERTY_HEIGHT, PXA_UI_LENGTH_PX,
                               (uint16_t)(m->header_height -
                                          m->status_height -
                                          m->header_pad_v - 6)) &&
             pxa_ui_set_u8(transaction, NODE_HEADER_ROW, PXA_UI_PROPERTY_LAYOUT,
                           PXA_UI_LAYOUT_ROW) &&
             pxa_ui_set_u8(transaction, NODE_HEADER_ROW, PXA_UI_PROPERTY_ALIGN,
                           PXA_UI_ALIGN_CENTER) &&
             pxa_ui_set_dp(transaction, NODE_HEADER_ROW, PXA_UI_PROPERTY_GAP,
                           6);
    if (!ok) return 0;
    if (back) {
        ok = create_action_button(transaction, NODE_BACK, NODE_BACK_LABEL,
                                  message(PXA_MSG_ACTION_BACK), 1);
    } else {
        ok = pxa_ui_create(transaction, NODE_HEADER_TITLE, NODE_HEADER_ROW, 0,
                           PXA_UI_NODE_TEXT) &&
             pxa_ui_set_u16(transaction, NODE_HEADER_TITLE,
                            PXA_UI_PROPERTY_GROW, 1) &&
             pxa_ui_set_text(transaction, NODE_HEADER_TITLE, title,
                             title_size) &&
             pxa_ui_set_font_role(transaction, NODE_HEADER_TITLE, m->title_role) &&
             pxa_ui_set_theme_color(transaction, NODE_HEADER_TITLE,
                                    PXA_UI_PROPERTY_FOREGROUND,
                                    PXA_UI_THEME_TEXT) &&
             (!catalog ||
              ((!app.query[0] || create_action_button(transaction, NODE_CLEAR_QUERY,
                                     NODE_CLEAR_QUERY_LABEL, message(PXA_MSG_SEARCH_CLEAR_QUERY), 1)) &&
               create_action_button(transaction, NODE_SEARCH_BUTTON,
                                    NODE_SEARCH_BUTTON_LABEL,
                                    message(PXA_MSG_ACTION_SEARCH), 1) &&
               create_action_button(transaction, NODE_REFRESH,
                                    NODE_REFRESH_LABEL,
                                    message(PXA_MSG_ACTION_FILTERS), 1)));
    }
    if (!ok) return 0;
    if (back) {
        ok = pxa_ui_create(transaction, NODE_HEADER_TITLE, NODE_HEADER_ROW, 0,
                           PXA_UI_NODE_TEXT) &&
             pxa_ui_set_u16(transaction, NODE_HEADER_TITLE,
                            PXA_UI_PROPERTY_GROW, 1) &&
             pxa_ui_set_text(transaction, NODE_HEADER_TITLE, title,
                             title_size) &&
             pxa_ui_set_font_role(transaction, NODE_HEADER_TITLE, m->title_role) &&
             pxa_ui_set_theme_color(transaction, NODE_HEADER_TITLE,
                                    PXA_UI_PROPERTY_FOREGROUND,
                                    PXA_UI_THEME_TEXT);
    }
    if (!ok) return 0;
    if (catalog && m->status_height != 0) {
        char status[64];
        (void)footer_status_text(status, sizeof(status));
        ok = pxa_ui_create(transaction, NODE_HEADER_STATUS, NODE_HEADER, 0,
                           PXA_UI_NODE_TEXT) &&
             pxa_ui_set_length(transaction, NODE_HEADER_STATUS,
                               PXA_UI_PROPERTY_WIDTH, PXA_UI_LENGTH_CONTENT, 0) &&
             pxa_ui_set_length(transaction, NODE_HEADER_STATUS,
                               PXA_UI_PROPERTY_HEIGHT, PXA_UI_LENGTH_PX,
                               m->status_height) &&
             pxa_ui_set_text(transaction, NODE_HEADER_STATUS, status,
                             string_length(status)) &&
             pxa_ui_set_font_role(transaction, NODE_HEADER_STATUS,
                                  PXA_UI_FONT_ROLE_CAPTION) &&
             pxa_ui_set_theme_color(transaction, NODE_HEADER_STATUS,
                                    PXA_UI_PROPERTY_FOREGROUND,
                                    status_color());
    }
    return ok;
}

/* One horizontally scrollable row: kind filters first, then the categories of
 * the selected kind. */
static int create_chip(pxa_ui_transaction_t *transaction, uint32_t chip,
                       const char *text, uint8_t active) {
    const store_metrics_t *m = metrics();
    return pxa_ui_create_typed(transaction, chip, NODE_FILTERS, 0,
                               PXA_UI_NODE_CONTROL,
                               PXA_UI_CONTROL_BUTTON) &&
           pxa_ui_set_length(transaction, chip, PXA_UI_PROPERTY_HEIGHT,
                             PXA_UI_LENGTH_PX, m->chip_height) &&
           pxa_ui_set_u8(transaction, chip, PXA_UI_PROPERTY_LAYOUT,
                         PXA_UI_LAYOUT_ROW) &&
           pxa_ui_set_u8(transaction, chip, PXA_UI_PROPERTY_JUSTIFY,
                         PXA_UI_ALIGN_CENTER) &&
           pxa_ui_set_u8(transaction, chip, PXA_UI_PROPERTY_ALIGN,
                         PXA_UI_ALIGN_CENTER) &&
           pxa_ui_set_padding(transaction, chip, m->chip_pad_h, 2, m->chip_pad_h, 2) &&
           pxa_ui_set_dp(transaction, chip, PXA_UI_PROPERTY_RADIUS,
                          m->card_radius) &&
           pxa_ui_set_dp(transaction, chip, PXA_UI_PROPERTY_BORDER_WIDTH, 1) &&
           pxa_ui_set_theme_color(transaction, chip,
                                  PXA_UI_PROPERTY_BORDER_COLOR,
                                  active ? PXA_UI_THEME_PRIMARY
                                         : PXA_UI_THEME_BORDER) &&
           pxa_ui_set_theme_color(transaction, chip,
                                  PXA_UI_PROPERTY_BACKGROUND,
                                  active ? PXA_UI_THEME_PRIMARY
                                         : PXA_UI_THEME_SURFACE) &&
           pxa_ui_set_event_mask(transaction, chip, PXA_UI_EVENT_MASK_CLICK) &&
           pxa_ui_create(transaction, chip + 1u, chip, 0, PXA_UI_NODE_TEXT) &&
           pxa_ui_set_text(transaction, chip + 1u, text,
                           string_length(text)) &&
           pxa_ui_set_font_role(transaction, chip + 1u,
                                PXA_UI_FONT_ROLE_CAPTION) &&
           pxa_ui_set_theme_color(transaction, chip + 1u,
                                  PXA_UI_PROPERTY_FOREGROUND,
                                  active ? PXA_UI_THEME_ON_PRIMARY
                                         : PXA_UI_THEME_TEXT);
}

static int create_filters(pxa_ui_transaction_t *transaction) {
    if (!app.filters_expanded) return 1;
    const store_metrics_t *m = metrics();
    uint8_t index;
    if (!pxa_ui_create(transaction, NODE_FILTERS, NODE_ROOT, 0,
                       PXA_UI_NODE_SCROLL) ||
        !pxa_ui_set_length(transaction, NODE_FILTERS, PXA_UI_PROPERTY_WIDTH,
                           PXA_UI_LENGTH_FILL, 0) ||
        !pxa_ui_set_length(transaction, NODE_FILTERS, PXA_UI_PROPERTY_HEIGHT,
                           PXA_UI_LENGTH_PX, m->chips_row_height) ||
        !pxa_ui_set_u8(transaction, NODE_FILTERS, PXA_UI_PROPERTY_LAYOUT,
                       PXA_UI_LAYOUT_ROW) ||
        !pxa_ui_set_u8(transaction, NODE_FILTERS, PXA_UI_PROPERTY_ALIGN,
                       PXA_UI_ALIGN_CENTER) ||
        !pxa_ui_set_u8(transaction, NODE_FILTERS, PXA_UI_PROPERTY_SCROLL_AXIS,
                       1) ||
        !pxa_ui_set_u8(transaction, NODE_FILTERS, PXA_UI_PROPERTY_SCROLLBAR,
                       0) ||
        !pxa_ui_set_theme_color(transaction, NODE_FILTERS,
                                PXA_UI_PROPERTY_BACKGROUND,
                                PXA_UI_THEME_BACKGROUND) ||
        /* Dragging the chip row is a scroll gesture, not a chip tap. */
        !pxa_ui_set_event_mask(transaction, NODE_FILTERS,
                               PXA_UI_EVENT_MASK_POINTER) ||
        !pxa_ui_set_padding(transaction, NODE_FILTERS, m->list_pad_h,
                            (uint16_t)((m->chips_row_height -
                                        m->chip_height) / 2),
                            m->list_pad_h,
                            (uint16_t)((m->chips_row_height -
                                        m->chip_height) / 2)) ||
        !pxa_ui_set_dp(transaction, NODE_FILTERS, PXA_UI_PROPERTY_GAP, m->chip_gap))
        return 0;
    const uint32_t sort_labels[] = {PXA_MSG_SORT_FEATURED, PXA_MSG_SORT_UPDATED, PXA_MSG_SORT_DOWNLOADS, PXA_MSG_SORT_NAME};
    for (uint8_t order = 0; order < STORE_SORT_COUNT; ++order)
        if (!create_chip(transaction, NODE_SORT_BASE + order * NODE_CHIP_STRIDE,
                         message(sort_labels[order]), app.sort_index == order)) return 0;
    if (!create_chip(transaction, NODE_CATEGORY_ALL,
                     message(PXA_MSG_FILTER_ALL),
                     (uint8_t)(app.category_entry < 0)))
        return 0;
    for (index = 0; index < app.taxonomy.category_count; ++index) {
        const store_taxonomy_entry_t *entry = &app.taxonomy.categories[index];
        if (!text_equal(entry->kind, selected_kind_value())) continue;
        if (!create_chip(transaction,
                         NODE_CATEGORY_BASE + (uint32_t)index * NODE_CHIP_STRIDE,
                         taxonomy_label(entry->label, entry->label_en),
                         (uint8_t)(app.category_entry == (int16_t)index)))
            return 0;
    }
    return 1;
}

static int footer_status_text(char *output, size_t capacity) {
    pxa_i18n_argument_t argument;
    char count[12];
    output[0] = '\0';
    if (app.state == STORE_LOADING) {
        copy_text(output, capacity, message(PXA_MSG_STATUS_LOADING));
        return 1;
    }
    if (app.state == STORE_FAILED || app.state == STORE_DENIED) {
        copy_text(output, capacity, status_text());
        return 1;
    }
    if (app.catalog.count == 0) {
        copy_text(output, capacity, message(PXA_MSG_STATUS_READY));
        return 1;
    }
    count[0] = '\0';
    (void)append_u64(count, sizeof(count), 0, app.catalog.count);
    argument.name = "count";
    argument.name_size = 5u;
    argument.type = PXA_I18N_ARGUMENT_STRING;
    argument.value.string.data = count;
    argument.value.string.size = string_length(count);
    (void)pxa_i18n_format(&app.i18n, PXA_MSG_LIST_LOADED, &argument, 1u, output,
                          capacity);
    return 1;
}

static int create_card(pxa_ui_transaction_t *transaction, uint8_t index) {
    const store_metrics_t *m = metrics();
    const store_app_t *item = store_catalog_at_const(&app.catalog, index);
    uint32_t card = catalog_card_node(app.catalog_first + index);
    uint32_t icon = card + 1u;
    uint32_t letter = card + 2u;
    uint32_t info = card + 3u;
    uint32_t image = card + 4u;
    uint32_t name = card + 5u;
    uint32_t version = card + 6u;
    uint32_t summary = card + 7u;
    uint32_t meta = card + 8u;
    size_t offset;
    const auto handle = store::media_handle(item->icon_url);
    // The compact list has only an icon and two labels per row. Let its
    // single background show through instead of filling each rounded row
    // again on every scroll frame. Keep native button focus and hit targets.
    const bool flat = app.width < 340u;
    if (!pxa_ui_create_typed(transaction, card, NODE_LIST, 0,
                             PXA_UI_NODE_CONTROL, PXA_UI_CONTROL_BUTTON) ||
        !pxa_ui_set_length(transaction, card, PXA_UI_PROPERTY_WIDTH,
                           PXA_UI_LENGTH_FILL, 0) ||
        !pxa_ui_set_length(transaction, card, PXA_UI_PROPERTY_HEIGHT,
                           PXA_UI_LENGTH_PX, m->card_height) ||
        !pxa_ui_set_u8(transaction, card, PXA_UI_PROPERTY_LAYOUT,
                       PXA_UI_LAYOUT_ROW) ||
        !pxa_ui_set_u8(transaction, card, PXA_UI_PROPERTY_ALIGN,
                       PXA_UI_ALIGN_CENTER) ||
        !pxa_ui_set_padding(transaction, card, m->card_pad, m->card_pad,
                           m->card_pad, m->card_pad) ||
        !pxa_ui_set_dp(transaction, card, PXA_UI_PROPERTY_GAP, m->card_gap) ||
        !pxa_ui_set_dp(transaction, card, PXA_UI_PROPERTY_RADIUS, flat ? 0 : m->card_radius) ||
        !pxa_ui_set_dp(transaction, card, PXA_UI_PROPERTY_BORDER_WIDTH, 0) ||
        !(flat ? pxa_ui_set_rgba(transaction, card, PXA_UI_PROPERTY_BACKGROUND, 0)
               : pxa_ui_set_theme_color(transaction, card, PXA_UI_PROPERTY_BACKGROUND,
                                        PXA_UI_THEME_SURFACE_CONTAINER_LOW)) ||
        !pxa_ui_set_theme_color(transaction, card, PXA_UI_PROPERTY_BORDER_COLOR,
                                PXA_UI_THEME_BORDER) ||
        !pxa_ui_set_event_mask(transaction, card,
                               PXA_UI_EVENT_MASK_CLICK) ||
        !create_app_icon(transaction, icon, letter, image, card, m->card_icon,
                        item->name, handle) ||
        !pxa_ui_create(transaction, info, card, 0, PXA_UI_NODE_BOX) ||
        !pxa_ui_set_u16(transaction, info, PXA_UI_PROPERTY_GROW, 1) ||
        !pxa_ui_set_length(transaction, info, PXA_UI_PROPERTY_HEIGHT,
                           PXA_UI_LENGTH_PX,
                           (uint16_t)(m->card_height - 2u * m->card_pad)) ||
        !pxa_ui_set_u8(transaction, info, PXA_UI_PROPERTY_LAYOUT,
                       PXA_UI_LAYOUT_COLUMN) ||
        !pxa_ui_set_dp(transaction, info, PXA_UI_PROPERTY_GAP, 2) ||
        !pxa_ui_create(transaction, name, info, 0, PXA_UI_NODE_TEXT) ||
        !pxa_ui_set_length(transaction, name, PXA_UI_PROPERTY_WIDTH,
                           PXA_UI_LENGTH_FILL, 0) ||
        !pxa_ui_set_length(transaction, name, PXA_UI_PROPERTY_HEIGHT, PXA_UI_LENGTH_PX, 18) ||
        !pxa_ui_set_text(transaction, name, item->name,
                         string_length(item->name)) ||
        !pxa_ui_set_font_role(transaction, name, PXA_UI_FONT_ROLE_LABEL) ||
        !pxa_ui_set_theme_color(transaction, name, PXA_UI_PROPERTY_FOREGROUND,
                                PXA_UI_THEME_TEXT))
        return 0;
    {
        uint8_t columns = catalog_columns();
        if (columns > 1u) {
            if (!pxa_ui_set_u8(transaction, card, PXA_UI_PROPERTY_ALIGN,
                               PXA_UI_ALIGN_STRETCH) ||
                !pxa_ui_set_grid_cell(transaction, card,
                                      (uint16_t)(index % columns),
                                      (uint16_t)(index / columns), 1u, 1u))
                return 0;
        }
    }
    app.bound_icons[index] = handle;
    app.scratch[0] = '\0';
    offset = append_text(app.scratch, sizeof(app.scratch), 0, "v");
    offset = append_text(app.scratch, sizeof(app.scratch), offset, item->version);
    if (installed_for(item) != NULL) {
        offset = append_text(app.scratch, sizeof(app.scratch), offset, " · ");
        (void)append_text(app.scratch, sizeof(app.scratch), offset,
                          message(has_update(item) ? PXA_MSG_STATUS_UPDATE_AVAILABLE :
                                                     PXA_MSG_STATUS_INSTALLED));
    }
    if (!pxa_ui_create(transaction, version, info, 0, PXA_UI_NODE_TEXT) ||
        !pxa_ui_set_text(transaction, version, app.scratch,
                         string_length(app.scratch)) ||
        !pxa_ui_set_font_role(transaction, version, PXA_UI_FONT_ROLE_CAPTION) ||
        !pxa_ui_set_theme_color(transaction, version,
                                PXA_UI_PROPERTY_FOREGROUND,
                                PXA_UI_THEME_MUTED))
        return 0;
    if (flat) return 1;
    copy_text(app.scratch, sizeof(app.scratch), item->summary);
    if (!pxa_ui_create(transaction, summary, info, 0, PXA_UI_NODE_TEXT) ||
        !pxa_ui_set_length(transaction, summary, PXA_UI_PROPERTY_WIDTH,
                           PXA_UI_LENGTH_FILL, 0) ||
        !pxa_ui_set_length(transaction, summary, PXA_UI_PROPERTY_HEIGHT,
                           PXA_UI_LENGTH_PX, app.width >= 480u ? 36u : 18u) ||
        !pxa_ui_set_text(transaction, summary, app.scratch,
                         string_length(app.scratch)) ||
        !pxa_ui_set_font_role(transaction, summary, PXA_UI_FONT_ROLE_CAPTION) ||
        !pxa_ui_set_theme_color(transaction, summary,
                                PXA_UI_PROPERTY_FOREGROUND,
                                PXA_UI_THEME_MUTED))
        return 0;
    app.scratch[0] = '\0';
    offset = 0;

    if (item->size != 0) {
        char size[24];
        format_download_size(size, sizeof(size), item);
        if (offset != 0)
            offset = append_text(app.scratch, sizeof(app.scratch), offset,
                                 " · ");
        offset = append_text(app.scratch, sizeof(app.scratch), offset, size);
        if (item->requires_resources) {
            offset = append_text(app.scratch, sizeof(app.scratch), offset, " · ");
            (void)append_text(app.scratch, sizeof(app.scratch), offset,
                              message(PXA_MSG_DETAIL_INCLUDES_RESOURCES));
        }
    }
    return pxa_ui_create(transaction, meta, info, 0, PXA_UI_NODE_TEXT) &&
           pxa_ui_set_length(transaction, meta, PXA_UI_PROPERTY_WIDTH,
                             PXA_UI_LENGTH_FILL, 0) &&
           pxa_ui_set_text(transaction, meta, app.scratch,
                           string_length(app.scratch)) &&
           pxa_ui_set_font_role(transaction, meta, PXA_UI_FONT_ROLE_CAPTION) &&
           pxa_ui_set_theme_color(transaction, meta, PXA_UI_PROPERTY_FOREGROUND,
                                  PXA_UI_THEME_MUTED);
}

/* Wide displays get a multi-column card grid instead of a single list. */
static uint8_t catalog_columns(void) {
    if (app.width >= 1100u) return 3u;
    if (app.width >= 480u) return 2u;
    return 1u;
}

static int32_t catalog_view_height(void) {
    const store_metrics_t *m = metrics();
    int32_t height = (int32_t)app.height -
                     (int32_t)(m->header_height + filter_height() +
                               m->tab_height + 8u) -
                     (int32_t)inset_padding(0, m->header_pad_v) -
                     (int32_t)effective_inset(2);
    return height > 0 ? height : 0;
}

static uint8_t catalog_page_size(void) {
    const store_metrics_t *m = metrics();
    uint8_t columns = catalog_columns();
    int32_t row_height = (int32_t)m->card_height + m->list_gap;
    int32_t rows = (catalog_view_height() + row_height - 1) / row_height + 1;
    int32_t count = rows * columns;
    if (count < (int32_t)(STORE_PAGE_SIZE * columns))
        count = STORE_PAGE_SIZE * columns;
    if (app.request_cursor != 0) count = std::max(count, 5 * int32_t(columns));
    if (count > STORE_MAX_APPS) count = STORE_MAX_APPS;
    return (uint8_t)count;
}

static int32_t catalog_content_height(void) {
    const store_metrics_t *m = metrics();
    uint8_t columns = catalog_columns();
    return (int32_t)((app.catalog.count + columns - 1u) / columns) *
           (int32_t)(m->card_height + m->list_gap);
}

// Keep media residency tied to the current viewport, with one request at a
// time. Catalog JSON has its own request, so images never block navigation.
static void sync_media(void) {
    const bool paused = app.background || install_pending();
    if (paused) store::media_pause(true);
    if (app.screen != STORE_SCREEN_CATALOG) app.catalog_media_at = 0;
    store::MediaRequest visible[store::media_capacity];
    unsigned count = 0;
    if (app.screen == STORE_SCREEN_DETAIL || app.screen == STORE_SCREEN_VIEWER) {
        if (app.screen == STORE_SCREEN_DETAIL && detail_item()->icon_url[0])
            visible[count++] = {detail_item()->icon_url};
        if (app.screenshot < app.gallery.count) {
            visible[count++] = {app.gallery.screenshots[app.screenshot].url, true};
            if (app.screen == STORE_SCREEN_VIEWER && app.gallery.count > 1 && !install_pending()) {
                const unsigned neighbor = app.screenshot + 1u < app.gallery.count
                    ? app.screenshot + 1u : app.screenshot - 1u;
                visible[count++] = {app.gallery.screenshots[neighbor].url, true};
            }
        }
    } else if (app.screen == STORE_SCREEN_CATALOG) {
        const auto *m = metrics();
        const unsigned columns = catalog_columns();
        const unsigned pitch = m->card_height + m->list_gap;
        const unsigned first = unsigned(app.list_scroll) / pitch * columns;
        const unsigned last = std::min<unsigned>(app.catalog.count,
            first + (unsigned(catalog_view_height()) / pitch + 2) * columns);
        const auto add = [&](unsigned i) {
            const auto *item = store_catalog_at_const(&app.catalog, uint8_t(i));
            if (item->icon_url[0]) visible[count++] = {item->icon_url};
        };
        for (unsigned i = first; i < last && count < store::media_capacity; ++i) add(i);
        for (unsigned i = std::min(first, last); i > 0 && first - i < columns &&
             count < store::media_capacity; --i) add(i - 1);
    }
    store::media_update({visible, count}, app.client.network_permission);
    store::media_defer(app.catalog_media_at != 0);
    if (!paused) store::media_pause(false);
}

static int create_catalog_list(pxa_ui_transaction_t *transaction) {
    const store_metrics_t *m = metrics();
    uint8_t index;
    int ok = pxa_ui_create(transaction, NODE_LIST, NODE_ROOT, 0,
                           PXA_UI_NODE_SCROLL) &&
             pxa_ui_set_length(transaction, NODE_LIST, PXA_UI_PROPERTY_WIDTH,
                               PXA_UI_LENGTH_FILL, 0) &&
             pxa_ui_set_length(transaction, NODE_LIST, PXA_UI_PROPERTY_HEIGHT,
                               PXA_UI_LENGTH_PX, 0) &&
             pxa_ui_set_u16(transaction, NODE_LIST, PXA_UI_PROPERTY_GROW, 1) &&
             pxa_ui_set_u8(transaction, NODE_LIST, PXA_UI_PROPERTY_LAYOUT,
                           PXA_UI_LAYOUT_COLUMN) &&
             pxa_ui_set_u8(transaction, NODE_LIST, PXA_UI_PROPERTY_SCROLL_AXIS,
                           2) &&
             pxa_ui_set_u8(transaction, NODE_LIST, PXA_UI_PROPERTY_SCROLLBAR,
                           1) &&
             pxa_ui_set_event_mask(transaction, NODE_LIST,
                                   PXA_UI_EVENT_MASK_SCROLL |
                                       PXA_UI_EVENT_MASK_POINTER) &&
             pxa_ui_set_padding(transaction, NODE_LIST, m->list_pad_h, 4,
                                m->list_pad_h, 4) &&
             pxa_ui_set_dp(transaction, NODE_LIST, PXA_UI_PROPERTY_GAP, m->list_gap);
    if (!ok) return 0;
    {
        uint8_t columns = catalog_columns();
        uint8_t rows = (uint8_t)((app.catalog.count + columns - 1u) / columns);
        uint8_t footer_rows = 1;
        if (columns > 1u && rows != 0 &&
            rows + footer_rows <= PXA_UI_GRID_MAX_TRACKS) {
            pxa_ui_grid_track_t column_tracks[3];
            pxa_ui_grid_track_t row_tracks[PXA_UI_GRID_MAX_TRACKS];
            uint8_t index;
            for (index = 0; index < columns; ++index) {
                column_tracks[index].kind = PXA_UI_GRID_FRACTION;
                column_tracks[index].value = 1u;
            }
            for (index = 0; index < rows + footer_rows; ++index) {
                row_tracks[index].kind = PXA_UI_GRID_CONTENT;
                row_tracks[index].value = 0;
            }
            ok = pxa_ui_set_u8(transaction, NODE_LIST, PXA_UI_PROPERTY_LAYOUT,
                               PXA_UI_LAYOUT_GRID) &&
                 pxa_ui_set_grid_columns(transaction, NODE_LIST, column_tracks,
                                         columns) &&
                 pxa_ui_set_grid_rows(transaction, NODE_LIST, row_tracks,
                                      (uint8_t)(rows + footer_rows));
            if (!ok) return 0;
        }
    }
    /* LVGL scrolls a focusable child into view while the surface is laid out,
     * which clips the first card. Restore the tracked offset last so the
     * transaction commit overrides it. */
    ok = pxa_ui_set_dp(transaction, NODE_LIST, PXA_UI_PROPERTY_SCROLL_POSITION,
                       app.list_scroll);
    if (!ok) return 0;
    if (app.catalog.count == 0) {
        const char *text = app.state == STORE_LOADING ? message(PXA_MSG_LIST_LOADING) :
            app.state == STORE_FAILED ? error_text() :
            message(app.query[0] ? PXA_MSG_SEARCH_NO_MATCHES : PXA_MSG_LIST_EMPTY);
        return pxa_ui_create(transaction, NODE_EMPTY, NODE_LIST, 0,
                             PXA_UI_NODE_TEXT) &&
               pxa_ui_set_length(transaction, NODE_EMPTY, PXA_UI_PROPERTY_WIDTH,
                                 PXA_UI_LENGTH_FILL, 0) &&
               pxa_ui_set_length(transaction, NODE_EMPTY, PXA_UI_PROPERTY_HEIGHT,
                                 PXA_UI_LENGTH_PX, 60) &&
               pxa_ui_set_padding(transaction, NODE_EMPTY, 2, 8, 2, 8) &&
               pxa_ui_set_text(transaction, NODE_EMPTY, text,
                               string_length(text)) &&
               pxa_ui_set_font_role(transaction, NODE_EMPTY,
                                    PXA_UI_FONT_ROLE_BODY) &&
               pxa_ui_set_theme_color(transaction, NODE_EMPTY,
                                      PXA_UI_PROPERTY_FOREGROUND,
                                      PXA_UI_THEME_MUTED);
    }
    for (index = 0; ok && index < app.catalog.count; ++index)
        ok = create_card(transaction, index);
    return ok;
}

static const char *catalog_footer_label() {
    return message(app.busy ? PXA_MSG_STATUS_LOADING :
        app.state == STORE_FAILED ? PXA_MSG_ACTION_RETRY : PXA_MSG_ACTION_LOAD_MORE);
}

// Keep a stable identity for insertion, but remove the end-of-catalog footer
// from layout and hit testing. Compact screens need these updates too.
static int update_catalog_footer(pxa_ui_transaction_t *transaction) {
    const bool visible = app.busy || app.state == STORE_FAILED || app.catalog.has_more;
    const char *label = catalog_footer_label();
    return pxa_ui_set_text(transaction, NODE_LOAD_MORE, label, string_length(label)) &&
        pxa_ui_set_u8(transaction, NODE_FOOTER, PXA_UI_PROPERTY_VISIBLE, visible) &&
        pxa_ui_set_event_mask(transaction, NODE_FOOTER,
            visible && !app.busy ? PXA_UI_EVENT_MASK_CLICK : 0);
}

static int create_footer(pxa_ui_transaction_t *transaction) {
    const store_metrics_t *m = metrics();
    uint8_t columns = catalog_columns();
    uint8_t rows = (uint8_t)((app.catalog.count + columns - 1u) / columns);
    /* Automatic paging with a retry/load-more fallback. */
    return pxa_ui_create(transaction, NODE_FOOTER, NODE_LIST, 0,
                         PXA_UI_NODE_BOX) &&
           (columns == 1u || rows == 0 ||
            rows + 1u > PXA_UI_GRID_MAX_TRACKS ||
            pxa_ui_set_grid_cell(transaction, NODE_FOOTER, 0, rows,
                                 columns, 1u)) &&
           pxa_ui_set_length(transaction, NODE_FOOTER, PXA_UI_PROPERTY_WIDTH,
                             PXA_UI_LENGTH_FILL, 0) &&
           pxa_ui_set_length(transaction, NODE_FOOTER, PXA_UI_PROPERTY_HEIGHT,
                             PXA_UI_LENGTH_PX, m->action_height) &&
           pxa_ui_set_u8(transaction, NODE_FOOTER, PXA_UI_PROPERTY_LAYOUT,
                         PXA_UI_LAYOUT_ROW) &&
           pxa_ui_set_u8(transaction, NODE_FOOTER, PXA_UI_PROPERTY_JUSTIFY,
                         PXA_UI_ALIGN_CENTER) &&
           pxa_ui_set_theme_color(transaction, NODE_FOOTER,
                                  PXA_UI_PROPERTY_BACKGROUND,
                                  PXA_UI_THEME_BACKGROUND) &&
           pxa_ui_create(transaction, NODE_LOAD_MORE, NODE_FOOTER, 0,
                         PXA_UI_NODE_TEXT) &&
           pxa_ui_set_font_role(transaction, NODE_LOAD_MORE,
                                PXA_UI_FONT_ROLE_CAPTION) &&
           pxa_ui_set_theme_color(transaction, NODE_LOAD_MORE,
                                  PXA_UI_PROPERTY_FOREGROUND,
                                  PXA_UI_THEME_MUTED) &&
           update_catalog_footer(transaction);
}

/* Destinations pinned above the system navigation bar. */
static int create_tab(pxa_ui_transaction_t *transaction, uint32_t tab,
                      uint32_t label, uint32_t icon_node,
                      const char *icon, const char *text, uint8_t active) {
    // On narrow screens divide the available row by caption width. Chinese
    // captions need roughly twice as much room per glyph as Latin captions.
    unsigned grow = 1;
    if (app.width < 340u && !round_layout()) {
        unsigned units = 0;
        for (const auto *p = reinterpret_cast<const unsigned char *>(text); *p; ++p)
            if ((*p & 0xc0u) != 0x80u) units += *p < 0x80u ? 1u : 2u;
        grow = std::max(4u, units);
    }
    const bool icon_ready = pxa_ui_create_typed(transaction, tab, NODE_TABBAR, 0,
                               PXA_UI_NODE_CONTROL, PXA_UI_CONTROL_BUTTON) &&
           pxa_ui_set_padding(transaction, tab, 0, 0, 0, 0) &&
           pxa_ui_set_u16(transaction, tab, PXA_UI_PROPERTY_GROW, grow) &&
           pxa_ui_set_length(transaction, tab, PXA_UI_PROPERTY_HEIGHT,
                             PXA_UI_LENGTH_FILL, 0) &&
           pxa_ui_set_u8(transaction, tab, PXA_UI_PROPERTY_LAYOUT,
                         PXA_UI_LAYOUT_COLUMN) &&
           pxa_ui_set_u8(transaction, tab, PXA_UI_PROPERTY_JUSTIFY,
                         PXA_UI_ALIGN_CENTER) &&
           pxa_ui_set_u8(transaction, tab, PXA_UI_PROPERTY_ALIGN,
                         PXA_UI_ALIGN_CENTER) &&
           pxa_ui_set_dp(transaction, tab, PXA_UI_PROPERTY_GAP, 1) &&
           pxa_ui_set_theme_color(transaction, tab, PXA_UI_PROPERTY_BACKGROUND,
                                  active ? PXA_UI_THEME_PRIMARY_CONTAINER :
                                           PXA_UI_THEME_BACKGROUND) &&
           pxa_ui_set_event_mask(transaction, tab, PXA_UI_EVENT_MASK_CLICK) &&
           pxa_ui_set_property(transaction, tab,
                               PXA_UI_PROPERTY_ACCESSIBILITY_LABEL,
                               text, string_length(text)) &&
           pxa_ui_create(transaction, icon_node, tab, 0, PXA_UI_NODE_TEXT) &&
           pxa_ui_set_length(transaction, icon_node, PXA_UI_PROPERTY_HEIGHT,
                             PXA_UI_LENGTH_CONTENT, 0) &&
           pxa_ui_set_text(transaction, icon_node, icon, string_length(icon)) &&
           pxa_ui_set_font_role(transaction, icon_node, PXA_UI_FONT_ROLE_ICON) &&
           pxa_ui_set_theme_color(transaction, icon_node,
                                  PXA_UI_PROPERTY_FOREGROUND,
                                  active ? PXA_UI_THEME_ON_PRIMARY_CONTAINER :
                                           PXA_UI_THEME_MUTED);
    if (!icon_ready || (round_layout() && app.width < 340u)) return icon_ready;
    return pxa_ui_create(transaction, label, tab, 0, PXA_UI_NODE_TEXT) &&
           pxa_ui_set_text(transaction, label, text, string_length(text)) &&
           pxa_ui_set_font_role(transaction, label, PXA_UI_FONT_ROLE_CAPTION) &&
           pxa_ui_set_theme_color(transaction, label,
                                  PXA_UI_PROPERTY_FOREGROUND,
                                  active ? PXA_UI_THEME_TEXT : PXA_UI_THEME_MUTED);
}

static int create_tabbar(pxa_ui_transaction_t *transaction, uint8_t mode) {
    const store_metrics_t *m = metrics();
    const char *apps = message(PXA_MSG_KIND_APPS);
    const char *games = message(PXA_MSG_KIND_GAMES);
    uint8_t apps_active = (uint8_t)text_equal(selected_kind_value(), "app");
    uint8_t games_active = (uint8_t)text_equal(selected_kind_value(), "game");
    if (mode != STORE_SCREEN_CATALOG && mode != STORE_SCREEN_INSTALLED &&
        mode != STORE_SCREEN_DOWNLOADS && mode != STORE_SCREEN_ACCOUNT)
        return 1;
    return pxa_ui_create(transaction, NODE_TABBAR, NODE_ROOT, 0,
                         PXA_UI_NODE_BOX) &&
           pxa_ui_set_length(transaction, NODE_TABBAR, PXA_UI_PROPERTY_WIDTH,
                             PXA_UI_LENGTH_FILL, 0) &&
           pxa_ui_set_length(transaction, NODE_TABBAR, PXA_UI_PROPERTY_HEIGHT,
                             PXA_UI_LENGTH_PX, m->tab_height) &&
           pxa_ui_set_padding(transaction, NODE_TABBAR,
                              round_bar_padding(2, m->list_pad_h), 0, round_bar_padding(2, m->list_pad_h), 0) &&
           (app.width >= 340u || pxa_ui_set_dp(transaction, NODE_TABBAR, PXA_UI_PROPERTY_GAP, 0)) &&
           pxa_ui_set_u8(transaction, NODE_TABBAR, PXA_UI_PROPERTY_LAYOUT,
                         PXA_UI_LAYOUT_ROW) &&
           pxa_ui_set_theme_color(transaction, NODE_TABBAR,
                                  PXA_UI_PROPERTY_BACKGROUND,
                                  PXA_UI_THEME_BACKGROUND) &&
           create_tab(transaction, NODE_TAB_APPS, NODE_TAB_APPS_LABEL,
                      NODE_TAB_APPS_ICON, ICON_APPS, apps,
                      (uint8_t)(app.screen == STORE_SCREEN_CATALOG && apps_active)) &&
           create_tab(transaction, NODE_TAB_GAMES, NODE_TAB_GAMES_LABEL,
                      NODE_TAB_GAMES_ICON, ICON_GAMES, games,
                      (uint8_t)(app.screen == STORE_SCREEN_CATALOG && games_active)) &&
           create_tab(transaction, NODE_INSTALLED_ACTION,
                      NODE_INSTALLED_ACTION_LABEL,
                      NODE_INSTALLED_ACTION_ICON, ICON_INSTALLED,
                      message(PXA_MSG_SCREEN_INSTALLED),
                      (uint8_t)(app.screen == STORE_SCREEN_INSTALLED)) &&
           create_tab(transaction, NODE_DOWNLOADS_ACTION,
                      NODE_DOWNLOADS_ACTION_LABEL,
                      NODE_DOWNLOADS_ACTION_ICON, ICON_DOWNLOADS,
                      message(PXA_MSG_SCREEN_DOWNLOADS),
                      (uint8_t)(app.screen == STORE_SCREEN_DOWNLOADS)) &&
           create_tab(transaction, NODE_ACCOUNT_TAB, NODE_ACCOUNT_TAB_LABEL,
                      NODE_ACCOUNT_TAB_ICON, "\xef\x80\x93", message(PXA_MSG_ACCOUNT_TITLE),
                      (uint8_t)(app.screen == STORE_SCREEN_ACCOUNT));
}

static int render_catalog(void) {
    pxa_ui_transaction_t transaction = {0};
    uint32_t next = app.generation + 1u;
    int ok;
    if (next == 0 ||
        !pxa_ui_transaction_begin(&transaction, next,
                                  PXA_UI_TRANSACTION_REPLACE_SURFACE,
                                  app.packet, sizeof(app.packet)))
        return 0;
    const char *title = app.query[0] ? app.query : message(PXA_MSG_SCREEN_TITLE);
    ok = create_header(&transaction, STORE_SCREEN_CATALOG, title, string_length(title)) &&
         create_filters(&transaction) &&
         create_catalog_list(&transaction) && create_footer(&transaction) &&
         create_tabbar(&transaction, STORE_SCREEN_CATALOG);
    if (!ok || !pxa_ui_transaction_commit(&transaction)) {
        if (transaction.active) (void)pxa_ui_transaction_cancel(&transaction);
        return 0;
    }
    app.generation = next;
    return 1;
}

static int update_catalog_header(pxa_ui_transaction_t *tx) {
    if (metrics()->status_height == 0) return 1;
    char status[64];
    (void)footer_status_text(status, sizeof(status));
    return pxa_ui_set_text(tx, NODE_HEADER_STATUS, status, string_length(status)) &&
        pxa_ui_set_theme_color(tx, NODE_HEADER_STATUS, PXA_UI_PROPERTY_FOREGROUND, status_color());
}

static int patch_catalog_status(bool include_footer = true) {
    if (!include_footer && metrics()->status_height == 0) return 1;
    pxa_ui_transaction_t transaction{};
    const uint32_t next = app.generation + 1u;
    if (next == 0 ||
        !pxa_ui_transaction_begin(&transaction, next, PXA_UI_TRANSACTION_PATCH,
                                  app.packet, sizeof(app.packet)))
        return 0;
    if (!update_catalog_header(&transaction) || (include_footer && !update_catalog_footer(&transaction)) ||
        !pxa_ui_transaction_commit(&transaction)) {
        if (transaction.active) (void)pxa_ui_transaction_cancel(&transaction);
        return 0;
    }
    app.generation = next;
    return 1;
}

static int render_catalog_list(void) {
    sync_media();
    pxa_ui_transaction_t transaction = {0};
    uint32_t next = app.generation + 1u;
    if (next == 0 ||
        !pxa_ui_transaction_begin_target(&transaction, next, next,
                                         PXA_UI_PRIMARY_SURFACE, NODE_LIST,
                                         PXA_UI_TRANSACTION_REPLACE_SUBTREE,
                                         app.packet, sizeof(app.packet)))
        return 0;
    if (!create_catalog_list(&transaction) || !create_footer(&transaction) ||
        !pxa_ui_transaction_commit(&transaction)) {
        if (transaction.active) (void)pxa_ui_transaction_cancel(&transaction);
        return 0;
    }
    app.generation = next;
    return patch_catalog_status(false);
}

// Append a page to the retained scroll node. Existing cards keep their object
// identities, so an in-progress gesture survives background page completion.
static int append_catalog_page(uint8_t retained, uint8_t dropped) {
    sync_media();
    pxa_ui_transaction_t tx{};
    const uint32_t next = app.generation + 1;
    if (!next || !pxa_ui_transaction_begin(&tx, next, PXA_UI_TRANSACTION_PATCH,
        app.packet, sizeof(app.packet))) return 0;
    // A PATCH cannot remove and recreate the same identity. Keep the footer
    // alive, then move it after the appended cards and update it in place.
    // MOVE is also honored by deployed Hosts that ignore CREATE.before.
    int ok = 1;
    const auto columns = catalog_columns();
    for (uint8_t i = 0; ok && i < dropped; ++i)
        ok = pxa_ui_remove(&tx, catalog_card_node(app.catalog_first - dropped + i));
    if (columns > 1) {
        pxa_ui_grid_track_t rows[PXA_UI_GRID_MAX_TRACKS];
        const uint8_t count = uint8_t((app.catalog.count + columns - 1) / columns + 1);
        for (uint8_t i = 0; i < count; ++i) rows[i] = {PXA_UI_GRID_CONTENT, 0};
        ok = ok && pxa_ui_set_grid_rows(&tx, NODE_LIST, rows, count);
        for (uint8_t i = 0; dropped && ok && i < retained; ++i)
            ok = pxa_ui_set_grid_cell(&tx, catalog_card_node(app.catalog_first + i),
                                      i % columns, i / columns, 1, 1);
    }
    for (uint8_t i = retained; ok && i < app.catalog.count; ++i) ok = create_card(&tx, i);
    ok = ok && pxa_ui_move(&tx, NODE_FOOTER, NODE_LIST, 0) &&
        update_catalog_footer(&tx) && update_catalog_header(&tx);
    if (columns > 1)
        ok = ok && pxa_ui_set_grid_cell(&tx, NODE_FOOTER, 0,
            (app.catalog.count + columns - 1) / columns, columns, 1);
    if (dropped)
        ok = ok && pxa_ui_set_dp(&tx, NODE_LIST, PXA_UI_PROPERTY_SCROLL_POSITION, app.list_scroll);
    if (!ok || !pxa_ui_transaction_commit(&tx)) {
        if (tx.active) (void)pxa_ui_transaction_cancel(&tx);
        return 0;
    }
    app.generation = next;
    return 1;
}

static int create_library_button(pxa_ui_transaction_t *transaction,
                                 uint32_t node, uint32_t label,
                                 uint32_t parent, const char *text,
                                 uint8_t outlined) {
    return pxa_ui_create_typed(transaction, node, parent, 0,
                               PXA_UI_NODE_CONTROL, PXA_UI_CONTROL_BUTTON) &&
           pxa_ui_set_length(transaction, node, PXA_UI_PROPERTY_HEIGHT,
                             PXA_UI_LENGTH_PX, metrics()->action_height) &&
           pxa_ui_set_padding(transaction, node,
                              app.width < 340u ? 6 : 12, 2,
                              app.width < 340u ? 6 : 12, 2) &&
           pxa_ui_set_u8(transaction, node, PXA_UI_PROPERTY_LAYOUT,
                         PXA_UI_LAYOUT_ROW) &&
           pxa_ui_set_u8(transaction, node, PXA_UI_PROPERTY_JUSTIFY,
                         PXA_UI_ALIGN_CENTER) &&
           pxa_ui_set_u8(transaction, node, PXA_UI_PROPERTY_ALIGN,
                         PXA_UI_ALIGN_CENTER) &&
           pxa_ui_set_dp(transaction, node, PXA_UI_PROPERTY_RADIUS,
                         metrics()->action_height / 2u) &&
           pxa_ui_set_dp(transaction, node, PXA_UI_PROPERTY_BORDER_WIDTH, 1) &&
           pxa_ui_set_theme_color(transaction, node,
                                  PXA_UI_PROPERTY_BORDER_COLOR,
                                  outlined == 2u ? PXA_UI_THEME_DANGER :
                                  outlined == 0u ? PXA_UI_THEME_PRIMARY :
                                                    PXA_UI_THEME_BORDER) &&
           pxa_ui_set_theme_color(transaction, node,
                                  PXA_UI_PROPERTY_BACKGROUND,
                                  outlined == 0u ? PXA_UI_THEME_PRIMARY :
                                                   PXA_UI_THEME_SURFACE) &&
           pxa_ui_set_event_mask(transaction, node, PXA_UI_EVENT_MASK_CLICK) &&
           pxa_ui_create(transaction, label, node, 0, PXA_UI_NODE_TEXT) &&
           pxa_ui_set_text(transaction, label, text, string_length(text)) &&
           pxa_ui_set_font_role(transaction, label, PXA_UI_FONT_ROLE_LABEL) &&
           pxa_ui_set_theme_color(transaction, label,
                                  PXA_UI_PROPERTY_FOREGROUND,
                                  outlined == 0u ? PXA_UI_THEME_ON_PRIMARY :
                                  outlined == 2u ? PXA_UI_THEME_DANGER :
                                                   PXA_UI_THEME_PRIMARY);
}

static int create_library_row(pxa_ui_transaction_t *transaction,
                              uint8_t index, const char *name,
                              const char *detail, const char *action,
                              const char *secondary, const char *tertiary) {
    const store_metrics_t *m = metrics();
    const uint32_t row = NODE_LIBRARY_BASE + (uint32_t)index * NODE_LIBRARY_STRIDE;
    return pxa_ui_create(transaction, row, NODE_LIST, 0, PXA_UI_NODE_BOX) &&
           pxa_ui_set_length(transaction, row, PXA_UI_PROPERTY_WIDTH,
                             PXA_UI_LENGTH_FILL, 0) &&
           pxa_ui_set_length(transaction, row, PXA_UI_PROPERTY_HEIGHT,
                             PXA_UI_LENGTH_PX,
                             app.width < 340u ? 94u :
                             app.width >= 480u ? 94u : 92u) &&
           pxa_ui_set_padding(transaction, row, m->card_pad, 6,
                              m->card_pad, 6) &&
           pxa_ui_set_dp(transaction, row, PXA_UI_PROPERTY_GAP, 3) &&
           pxa_ui_set_u8(transaction, row, PXA_UI_PROPERTY_LAYOUT,
                         PXA_UI_LAYOUT_COLUMN) &&
           pxa_ui_set_dp(transaction, row, PXA_UI_PROPERTY_RADIUS,
                         m->card_radius) &&
           pxa_ui_set_dp(transaction, row, PXA_UI_PROPERTY_BORDER_WIDTH, 1) &&
           pxa_ui_set_theme_color(transaction, row, PXA_UI_PROPERTY_BORDER_COLOR,
                                  PXA_UI_THEME_BORDER) &&
           pxa_ui_set_theme_color(transaction, row, PXA_UI_PROPERTY_BACKGROUND,
                                  PXA_UI_THEME_SURFACE) &&
           pxa_ui_create(transaction, row + 1u, row, 0, PXA_UI_NODE_TEXT) &&
           pxa_ui_set_text(transaction, row + 1u, name, string_length(name)) &&
           pxa_ui_set_font_role(transaction, row + 1u, PXA_UI_FONT_ROLE_LABEL) &&
           pxa_ui_set_theme_color(transaction, row + 1u,
                                  PXA_UI_PROPERTY_FOREGROUND, PXA_UI_THEME_TEXT) &&
           pxa_ui_create(transaction, row + 2u, row, 0, PXA_UI_NODE_TEXT) &&
           pxa_ui_set_text(transaction, row + 2u, detail, string_length(detail)) &&
           pxa_ui_set_font_role(transaction, row + 2u, PXA_UI_FONT_ROLE_CAPTION) &&
           pxa_ui_set_theme_color(transaction, row + 2u,
                                  PXA_UI_PROPERTY_FOREGROUND,
                                  secondary != NULL ? PXA_UI_THEME_PRIMARY :
                                                      PXA_UI_THEME_MUTED) &&
           (action == NULL || pxa_ui_create(transaction, row + 7u, row, 0, PXA_UI_NODE_BOX)) &&
           (action == NULL ||
           pxa_ui_set_length(transaction, row + 7u, PXA_UI_PROPERTY_WIDTH,
                             PXA_UI_LENGTH_FILL, 0)) &&
           (action == NULL ||
           pxa_ui_set_u8(transaction, row + 7u, PXA_UI_PROPERTY_LAYOUT,
                         PXA_UI_LAYOUT_ROW)) &&
           (action == NULL || pxa_ui_set_dp(transaction, row + 7u, PXA_UI_PROPERTY_GAP, 8)) &&
           (action == NULL || create_library_button(transaction, row + 3u, row + 4u,
                                                    row + 7u, action, 0)) &&
           (secondary == NULL || create_library_button(transaction, row + 5u,
                                                       row + 6u, row + 7u,
                                                       secondary,
                                                       text_equal(secondary,
                                                           message(PXA_MSG_ACTION_DELETE)) ?
                                                           2u : 1u)) &&
           (tertiary == NULL || create_library_button(transaction, row + 8u,
                                                      row + 9u, row + 7u,
                                                      tertiary, 2u));
}

static bool download_in_detail(void) {
    char identity[130];
    return app.downloading && item_identity(detail_item(), identity) &&
           text_equal(identity, app.completed_identity);
}

static constexpr uint64_t download_paint_interval_ms = 125;

static store::DownloadPhase current_download_phase() {
    return store::download_phase(app.download_started, app.downloaded_bytes,
        app.download_total, app.install_candidate.size);
}

static void download_progress_text(char *status, size_t status_capacity,
                                   char *bytes, size_t bytes_capacity) {
    const auto phase = current_download_phase();
    const auto label = phase == store::DownloadPhase::waiting ? PXA_MSG_STATUS_INSTALL_CONFIRM :
        phase == store::DownloadPhase::installing ? PXA_MSG_STATUS_INSTALLING :
        phase == store::DownloadPhase::resources ? PXA_MSG_STATUS_DOWNLOAD_RESOURCES :
                                                  PXA_MSG_STATUS_DOWNLOAD_PROGRAM;
    size_t offset = append_text(status, status_capacity, 0, message(label));
    if (app.download_total && phase != store::DownloadPhase::waiting) {
        offset = append_text(status, status_capacity, offset, " · ");
        offset = append_u64(status, status_capacity, offset,
            store::download_percent(app.downloaded_bytes, app.download_total));
        (void)append_text(status, status_capacity, offset, "%");
    }
    char received[32], total[32];
    store::format_package_size(received, app.downloaded_bytes);
    if (app.download_total) store::format_package_size(total, app.download_total);
    else copy_text(total, sizeof(total), "—");
    std::snprintf(bytes, bytes_capacity, "%s / %s", received, total);
}

static int create_download_bar(pxa_ui_transaction_t *tx, uint32_t parent,
                                uint32_t track, uint32_t fill) {
    return pxa_ui_create(tx, track, parent, 0, PXA_UI_NODE_BOX) &&
        pxa_ui_set_length(tx, track, PXA_UI_PROPERTY_WIDTH, PXA_UI_LENGTH_FILL, 0) &&
        pxa_ui_set_length(tx, track, PXA_UI_PROPERTY_HEIGHT, PXA_UI_LENGTH_PX, 5) &&
        pxa_ui_set_dp(tx, track, PXA_UI_PROPERTY_RADIUS, 3) &&
        pxa_ui_set_theme_color(tx, track, PXA_UI_PROPERTY_BACKGROUND, PXA_UI_THEME_BORDER) &&
        pxa_ui_create(tx, fill, track, 0, PXA_UI_NODE_BOX) &&
        pxa_ui_set_length(tx, fill, PXA_UI_PROPERTY_WIDTH, PXA_UI_LENGTH_PERCENT,
            store::download_percent(app.downloaded_bytes, app.download_total)) &&
        pxa_ui_set_length(tx, fill, PXA_UI_PROPERTY_HEIGHT, PXA_UI_LENGTH_PX, 5) &&
        pxa_ui_set_dp(tx, fill, PXA_UI_PROPERTY_RADIUS, 3) &&
        pxa_ui_set_theme_color(tx, fill, PXA_UI_PROPERTY_BACKGROUND, PXA_UI_THEME_PRIMARY);
}

static void update_status_text(char *output, size_t capacity) {
    const auto id = app.update_scan == UpdateScan::running ? PXA_MSG_STATUS_CHECKING_UPDATES :
                    app.update_scan == UpdateScan::stopped ? PXA_MSG_STATUS_UPDATE_CHECK_STOPPED :
                    app.update_failed ? PXA_MSG_STATUS_UPDATE_CHECK_FAILED : PXA_MSG_STATUS_UPDATES_CHECKED;
    pxa_i18n_argument_t args[] = {
        {"done", 4, PXA_I18N_ARGUMENT_U32, {}}, {"total", 5, PXA_I18N_ARGUMENT_U32, {}},
        {"found", 5, PXA_I18N_ARGUMENT_U32, {}}, {"failed", 6, PXA_I18N_ARGUMENT_U32, {}},
    };
    args[0].value.u32 = app.update_index;
    args[1].value.u32 = app.installed_count;
    args[2].value.u32 = app.update_found;
    args[3].value.u32 = app.update_failed;
    (void)pxa_i18n_format(&app.i18n, id, args, std::size(args), output, capacity);
}

static int render_library(void) {
    const store_metrics_t *m = metrics();
    const uint8_t installed = app.screen == STORE_SCREEN_INSTALLED;
    const char *title = message(installed ? PXA_MSG_SCREEN_INSTALLED :
                                            PXA_MSG_SCREEN_DOWNLOADS);
    pxa_ui_transaction_t transaction = {0};
    uint32_t next = app.generation + 1u;
    uint8_t active = (uint8_t)(!installed && app.downloading);
    uint8_t total = installed ? app.installed_count :
                                (uint8_t)(active + app.download_count + app.failed_count);
    const char *check_label = message(app.update_scan == UpdateScan::running ?
        PXA_MSG_ACTION_STOP_CHECK : PXA_MSG_ACTION_CHECK_UPDATES);
    int ok;
    if (next == 0 || !pxa_ui_transaction_begin(&transaction, next,
                        PXA_UI_TRANSACTION_REPLACE_SURFACE,
                        app.packet, sizeof(app.packet))) return 0;
    ok = create_header(&transaction, app.screen, title,
                       string_length(title)) &&
         (!installed || (app.width < 340u ?
          create_action_button(&transaction, NODE_LIBRARY_CHECK,
                               NODE_LIBRARY_CHECK_LABEL,
                               check_label, 1) :
          create_library_button(&transaction, NODE_LIBRARY_CHECK,
                                NODE_LIBRARY_CHECK_LABEL, NODE_HEADER_ROW,
                                check_label, 1))) &&
         pxa_ui_create(&transaction, NODE_LIST, NODE_ROOT, 0, PXA_UI_NODE_SCROLL) &&
         pxa_ui_set_length(&transaction, NODE_LIST, PXA_UI_PROPERTY_WIDTH,
                           PXA_UI_LENGTH_FILL, 0) &&
         pxa_ui_set_length(&transaction, NODE_LIST, PXA_UI_PROPERTY_HEIGHT,
                           PXA_UI_LENGTH_PX, 0) &&
         pxa_ui_set_u16(&transaction, NODE_LIST, PXA_UI_PROPERTY_GROW, 1) &&
         pxa_ui_set_u8(&transaction, NODE_LIST, PXA_UI_PROPERTY_LAYOUT,
                       PXA_UI_LAYOUT_COLUMN) &&
         pxa_ui_set_u8(&transaction, NODE_LIST, PXA_UI_PROPERTY_SCROLL_AXIS, 2) &&
         pxa_ui_set_u8(&transaction, NODE_LIST, PXA_UI_PROPERTY_SCROLLBAR, 1) &&
         pxa_ui_set_event_mask(&transaction, NODE_LIST,
                               PXA_UI_EVENT_MASK_SCROLL |
                                   PXA_UI_EVENT_MASK_POINTER) &&
         pxa_ui_set_padding(&transaction, NODE_LIST, 4, 8, 4, 8) &&
         pxa_ui_set_dp(&transaction, NODE_LIST, PXA_UI_PROPERTY_GAP, m->list_gap);
    if (ok && installed && app.uninstall_feedback != 0u) {
        const char *feedback = message(app.uninstall_feedback == 1u ?
            PXA_MSG_STATUS_UNINSTALL_WAITING : app.uninstall_feedback == 2u ?
            PXA_MSG_STATUS_UNINSTALL_SUCCESS : app.uninstall_feedback == 4u ?
            PXA_MSG_STATUS_UNINSTALL_CANCELLED : PXA_MSG_STATUS_UNINSTALL_FAILED);
        ok = pxa_ui_create(&transaction, NODE_LIBRARY_STATUS, NODE_LIST, 0,
                           PXA_UI_NODE_TEXT) &&
             pxa_ui_set_text(&transaction, NODE_LIBRARY_STATUS, feedback,
                             string_length(feedback)) &&
             pxa_ui_set_font_role(&transaction, NODE_LIBRARY_STATUS,
                                  PXA_UI_FONT_ROLE_CAPTION);
    } else if (ok && installed && app.update_scan != UpdateScan::idle) {
        char feedback[112];
        update_status_text(feedback, sizeof(feedback));
        ok = pxa_ui_create(&transaction, NODE_LIBRARY_STATUS, NODE_LIST, 0,
                           PXA_UI_NODE_TEXT) &&
             pxa_ui_set_text(&transaction, NODE_LIBRARY_STATUS, feedback,
                             string_length(feedback));
    } else if (ok && app.install_feedback != 0u) {
        const char *feedback = message(install_feedback_message());
        ok = pxa_ui_create(&transaction, NODE_LIBRARY_STATUS, NODE_LIST, 0,
                           PXA_UI_NODE_TEXT) &&
             pxa_ui_set_text(&transaction, NODE_LIBRARY_STATUS, feedback,
                             string_length(feedback)) &&
             pxa_ui_set_font_role(&transaction, NODE_LIBRARY_STATUS,
                                  PXA_UI_FONT_ROLE_CAPTION);
    }
    if (ok && total == 0) {
        const char *empty = message(installed ? PXA_MSG_LIST_NO_INSTALLED :
                                                PXA_MSG_LIST_NO_DOWNLOADS);
        ok = pxa_ui_create(&transaction, NODE_EMPTY, NODE_LIST, 0, PXA_UI_NODE_TEXT) &&
             pxa_ui_set_text(&transaction, NODE_EMPTY, empty, string_length(empty));
    }
    for (uint8_t index = 0; ok && index < total; ++index) {
        uint8_t entry_index = (uint8_t)(index - active);
        const char *name;
        const char *detail;
        const char *action;
        const char *secondary = NULL;
        const char *tertiary = NULL;
        char progress[192] = {0};
        if (active && index == 0u) {
            char status[112], bytes[72];
            download_progress_text(status, sizeof(status), bytes, sizeof(bytes));
            std::snprintf(progress, sizeof(progress), "%s\n%s", status, bytes);
            name = app.completed_app_id;
            detail = progress;
            action = NULL;
        } else if (installed) {
            const pxa_store_installed_app_t *entry = &app.installed[index];
            name = entry->app_id;
            for(uint8_t other=0;other<app.installed_count;++other) {
                if(other!=index && text_equal(app.installed[other].app_id,entry->app_id)) {
                    std::snprintf(progress,sizeof(progress),"%s · %.8s",entry->app_id,entry->identity);
                    name=progress;break;
                }
            }
            detail = entry->version;
            action = message(PXA_MSG_ACTION_OPEN);
            if (entry->uninstallable &&
                !text_equal(entry->app_id, "pxa-store"))
                tertiary = message(PXA_MSG_ACTION_UNINSTALL);
            if (installed_update_available(index)) {
                detail = message(PXA_MSG_STATUS_UPDATE_AVAILABLE);
                secondary = message(PXA_MSG_ACTION_UPDATE);
            }
        } else if (entry_index < app.download_count) {
            name = app.downloads[entry_index].app_id;
            detail = message(PXA_MSG_STATUS_DOWNLOADED);
            action = message(PXA_MSG_ACTION_INSTALL);
            secondary = message(PXA_MSG_ACTION_DELETE);
        } else {
            name = app.failed_apps[entry_index - app.download_count];
            detail = message(PXA_MSG_STATUS_DOWNLOAD_FAILED);
            action = message(PXA_MSG_ACTION_DELETE);
        }
        ok = create_library_row(&transaction, index, name, detail, action,
                                secondary, tertiary);
        if (ok && active && index == 0u) {
            uint32_t row = NODE_LIBRARY_BASE;
            ok = create_download_bar(&transaction, row, row + 10u, row + 11u);
        }
    }
    const int32_t scroll = installed ? app.installed_scroll : app.downloads_scroll;
    if (ok && scroll > 0)
        ok = pxa_ui_set_dp(&transaction, NODE_LIST, PXA_UI_PROPERTY_SCROLL_POSITION, scroll);
    if (ok) ok = create_tabbar(&transaction, app.screen);
    if (!ok || !pxa_ui_transaction_commit(&transaction)) {
        if (transaction.active) (void)pxa_ui_transaction_cancel(&transaction);
        return 0;
    }
    app.generation = next;
    return 1;
}

static int patch_download_progress(uint64_t now) {
    app.download_paint_at = 0;
    const bool detail = app.screen == STORE_SCREEN_DETAIL && download_in_detail();
    if (!app.downloading || (!detail && app.screen != STORE_SCREEN_DOWNLOADS)) return 1;
    pxa_ui_transaction_t transaction = {0};
    const uint32_t next = app.generation + 1u;
    char status[112], bytes[72], progress[192];
    download_progress_text(status, sizeof(status), bytes, sizeof(bytes));
    std::snprintf(progress, sizeof(progress), "%s\n%s", status, bytes);
    if (!next || !pxa_ui_transaction_begin(&transaction, next, PXA_UI_TRANSACTION_PATCH,
                                           app.packet, sizeof(app.packet))) return 0;
    bool ok = detail ?
        pxa_ui_set_text(&transaction, NODE_DOWNLOAD_STATUS, status, string_length(status)) &&
        pxa_ui_set_text(&transaction, NODE_DOWNLOAD_BYTES, bytes, string_length(bytes)) :
        pxa_ui_set_text(&transaction, NODE_LIBRARY_BASE + 2u, progress, string_length(progress));
    ok = ok && pxa_ui_set_length(&transaction,
        detail ? NODE_DOWNLOAD_FILL : NODE_LIBRARY_BASE + 11u, PXA_UI_PROPERTY_WIDTH,
        PXA_UI_LENGTH_PERCENT, store::download_percent(app.downloaded_bytes, app.download_total));
    if (!ok || !pxa_ui_transaction_commit(&transaction)) {
        if (transaction.active) (void)pxa_ui_transaction_cancel(&transaction);
        return 0;
    }
    app.generation = next;
    app.download_painted_at = now;
    return 1;
}

static int render_success(void) {
    const store_metrics_t *m = metrics();
    pxa_ui_transaction_t transaction = {0};
    const char *title = message(PXA_MSG_STATUS_INSTALL_SUCCESS);
    const char *body = message(PXA_MSG_DIALOG_INSTALL_SUCCESS);
    const store_app_t *item = detail_item();
    const char *name = item != NULL &&
        text_equal(item->app_id, app.completed_app_id) ?
        item->name : app.completed_app_id;
    uint32_t next = app.generation + 1u;
    int ok;
    if (next == 0 || !pxa_ui_transaction_begin(&transaction, next,
                        PXA_UI_TRANSACTION_REPLACE_SURFACE,
                        app.packet, sizeof(app.packet))) return 0;
    ok = create_header(&transaction, STORE_SCREEN_DETAIL, title,
                       string_length(title)) &&
         pxa_ui_create(&transaction, NODE_LIST, NODE_ROOT, 0, PXA_UI_NODE_BOX) &&
         pxa_ui_set_length(&transaction, NODE_LIST, PXA_UI_PROPERTY_WIDTH,
                           PXA_UI_LENGTH_FILL, 0) &&
         pxa_ui_set_u16(&transaction, NODE_LIST, PXA_UI_PROPERTY_GROW, 1) &&
         pxa_ui_set_u8(&transaction, NODE_LIST, PXA_UI_PROPERTY_LAYOUT,
                       PXA_UI_LAYOUT_COLUMN) &&
         pxa_ui_set_u8(&transaction, NODE_LIST, PXA_UI_PROPERTY_JUSTIFY,
                       PXA_UI_ALIGN_CENTER) &&
         pxa_ui_set_dp(&transaction, NODE_LIST, PXA_UI_PROPERTY_GAP, 10) &&
         pxa_ui_create(&transaction, NODE_SUCCESS_OVERLAY, NODE_LIST, 0,
                       PXA_UI_NODE_BOX) &&
         pxa_ui_set_length(&transaction, NODE_SUCCESS_OVERLAY,
                           PXA_UI_PROPERTY_WIDTH, PXA_UI_LENGTH_FILL, 0) &&
         pxa_ui_set_length(&transaction, NODE_SUCCESS_OVERLAY,
                           PXA_UI_PROPERTY_HEIGHT, PXA_UI_LENGTH_PX,
                           app.width < 340u ? 110 : 160) &&
         pxa_ui_set_u8(&transaction, NODE_SUCCESS_OVERLAY,
                       PXA_UI_PROPERTY_LAYOUT, PXA_UI_LAYOUT_COLUMN) &&
         pxa_ui_set_u8(&transaction, NODE_SUCCESS_OVERLAY,
                       PXA_UI_PROPERTY_ALIGN, PXA_UI_ALIGN_CENTER) &&
         pxa_ui_set_u8(&transaction, NODE_SUCCESS_OVERLAY,
                       PXA_UI_PROPERTY_JUSTIFY, PXA_UI_ALIGN_CENTER) &&
         pxa_ui_set_dp(&transaction, NODE_SUCCESS_OVERLAY,
                        PXA_UI_PROPERTY_GAP, 4) &&
         pxa_ui_set_dp(&transaction, NODE_SUCCESS_OVERLAY,
                        PXA_UI_PROPERTY_RADIUS, m->card_radius + 6) &&
         pxa_ui_set_theme_color(&transaction, NODE_SUCCESS_OVERLAY,
                                PXA_UI_PROPERTY_BACKGROUND, PXA_UI_THEME_SURFACE) &&
         pxa_ui_create(&transaction, NODE_SUCCESS_ICON, NODE_SUCCESS_OVERLAY, 0,
                       PXA_UI_NODE_BOX) &&
         pxa_ui_set_length(&transaction, NODE_SUCCESS_ICON,
                           PXA_UI_PROPERTY_WIDTH, PXA_UI_LENGTH_PX, 36) &&
         pxa_ui_set_length(&transaction, NODE_SUCCESS_ICON,
                           PXA_UI_PROPERTY_HEIGHT, PXA_UI_LENGTH_PX, 36) &&
         pxa_ui_set_u8(&transaction, NODE_SUCCESS_ICON,
                       PXA_UI_PROPERTY_LAYOUT, PXA_UI_LAYOUT_ROW) &&
         pxa_ui_set_u8(&transaction, NODE_SUCCESS_ICON,
                       PXA_UI_PROPERTY_JUSTIFY, PXA_UI_ALIGN_CENTER) &&
         pxa_ui_set_u8(&transaction, NODE_SUCCESS_ICON,
                       PXA_UI_PROPERTY_ALIGN, PXA_UI_ALIGN_CENTER) &&
         pxa_ui_set_dp(&transaction, NODE_SUCCESS_ICON,
                        PXA_UI_PROPERTY_RADIUS, 18) &&
         pxa_ui_set_theme_color(&transaction, NODE_SUCCESS_ICON,
                                PXA_UI_PROPERTY_BACKGROUND, PXA_UI_THEME_PRIMARY) &&
         pxa_ui_create(&transaction, NODE_SUCCESS_ICON_LABEL, NODE_SUCCESS_ICON,
                       0, PXA_UI_NODE_TEXT) &&
         pxa_ui_set_text(&transaction, NODE_SUCCESS_ICON_LABEL,
                         ICON_INSTALLED, string_length(ICON_INSTALLED)) &&
         pxa_ui_set_font_role(&transaction, NODE_SUCCESS_ICON_LABEL,
                              PXA_UI_FONT_ROLE_ICON) &&
         pxa_ui_set_theme_color(&transaction, NODE_SUCCESS_ICON_LABEL,
                                PXA_UI_PROPERTY_FOREGROUND,
                                PXA_UI_THEME_ON_PRIMARY) &&
         pxa_ui_create(&transaction, NODE_SUCCESS_NAME, NODE_SUCCESS_OVERLAY,
                       0, PXA_UI_NODE_TEXT) &&
         pxa_ui_set_text(&transaction, NODE_SUCCESS_NAME, name,
                         string_length(name)) &&
         pxa_ui_set_font_role(&transaction, NODE_SUCCESS_NAME,
                              PXA_UI_FONT_ROLE_LABEL) &&
         pxa_ui_set_theme_color(&transaction, NODE_SUCCESS_NAME,
                                PXA_UI_PROPERTY_FOREGROUND, PXA_UI_THEME_TEXT) &&
         pxa_ui_create(&transaction, NODE_SUCCESS_BODY, NODE_SUCCESS_OVERLAY,
                       0, PXA_UI_NODE_TEXT) &&
         pxa_ui_set_text(&transaction, NODE_SUCCESS_BODY, body,
                         string_length(body)) &&
         pxa_ui_set_font_role(&transaction, NODE_SUCCESS_BODY,
                              PXA_UI_FONT_ROLE_CAPTION) &&
         pxa_ui_set_theme_color(&transaction, NODE_SUCCESS_BODY,
                                PXA_UI_PROPERTY_FOREGROUND, PXA_UI_THEME_MUTED) &&
         pxa_ui_create(&transaction, NODE_SUCCESS_ACTIONS, NODE_LIST, 0,
                       PXA_UI_NODE_BOX) &&
         pxa_ui_set_length(&transaction, NODE_SUCCESS_ACTIONS,
                           PXA_UI_PROPERTY_WIDTH, PXA_UI_LENGTH_FILL, 0) &&
         pxa_ui_set_u8(&transaction, NODE_SUCCESS_ACTIONS,
                       PXA_UI_PROPERTY_LAYOUT, PXA_UI_LAYOUT_ROW) &&
         pxa_ui_set_dp(&transaction, NODE_SUCCESS_ACTIONS,
                        PXA_UI_PROPERTY_GAP, 8) &&
         create_library_button(&transaction, NODE_SUCCESS_OPEN,
                               NODE_SUCCESS_OPEN + 1u, NODE_SUCCESS_ACTIONS,
                               message(PXA_MSG_ACTION_OPEN), 0) &&
         create_library_button(&transaction, NODE_SUCCESS_LATER,
                               NODE_SUCCESS_LATER + 1u, NODE_SUCCESS_ACTIONS,
                               message(PXA_MSG_ACTION_DONE), 1) &&
         pxa_ui_set_u16(&transaction, NODE_SUCCESS_OPEN,
                        PXA_UI_PROPERTY_GROW, 1) &&
         pxa_ui_set_u16(&transaction, NODE_SUCCESS_LATER,
                        PXA_UI_PROPERTY_GROW, 1);
    if (!ok || !pxa_ui_transaction_commit(&transaction)) {
        if (transaction.active) (void)pxa_ui_transaction_cancel(&transaction);
        return 0;
    }
    app.generation = next;
    return 1;
}

static int create_section(pxa_ui_transaction_t *transaction, uint8_t index,
                          const char *title, const char *body,
                          uint8_t warning) {
    const store_metrics_t *m = metrics();
    uint32_t box = NODE_DETAIL_SECTION_BASE +
                   (uint32_t)index * NODE_DETAIL_SECTION_STRIDE;
    uint32_t title_node = box + 1u;
    uint32_t body_node = box + 2u;
    return pxa_ui_create(transaction, box, NODE_DETAIL_SCROLL, 0,
                         PXA_UI_NODE_BOX) &&
           pxa_ui_set_length(transaction, box, PXA_UI_PROPERTY_WIDTH,
                             PXA_UI_LENGTH_FILL, 0) &&
           pxa_ui_set_u8(transaction, box, PXA_UI_PROPERTY_LAYOUT,
                         PXA_UI_LAYOUT_COLUMN) &&
           pxa_ui_set_padding(transaction, box, m->card_pad + 2, m->card_pad,
                           m->card_pad + 2, m->card_pad) &&
           pxa_ui_set_dp(transaction, box, PXA_UI_PROPERTY_GAP, 4) &&
           pxa_ui_set_dp(transaction, box, PXA_UI_PROPERTY_RADIUS, m->card_radius) &&
           pxa_ui_set_dp(transaction, box, PXA_UI_PROPERTY_BORDER_WIDTH, 1) &&
           pxa_ui_set_theme_color(transaction, box, PXA_UI_PROPERTY_BACKGROUND,
                                  PXA_UI_THEME_SURFACE) &&
           pxa_ui_set_theme_color(transaction, box,
                                  PXA_UI_PROPERTY_BORDER_COLOR,
                                  warning ? PXA_UI_THEME_WARNING
                                          : PXA_UI_THEME_BORDER) &&
           pxa_ui_create(transaction, title_node, box, 0, PXA_UI_NODE_TEXT) &&
           pxa_ui_set_text(transaction, title_node, title,
                           string_length(title)) &&
           pxa_ui_set_font_role(transaction, title_node,
                                PXA_UI_FONT_ROLE_CAPTION) &&
           pxa_ui_set_theme_color(transaction, title_node,
                                  PXA_UI_PROPERTY_FOREGROUND,
                                  warning ? PXA_UI_THEME_WARNING
                                          : PXA_UI_THEME_MUTED) &&
           pxa_ui_create(transaction, body_node, box, 0, PXA_UI_NODE_TEXT) &&
           pxa_ui_set_length(transaction, body_node, PXA_UI_PROPERTY_WIDTH,
                             PXA_UI_LENGTH_FILL, 0) &&
           pxa_ui_set_text(transaction, body_node, body,
                           string_length(body)) &&
           pxa_ui_set_font_role(transaction, body_node,
                                PXA_UI_FONT_ROLE_CAPTION) &&
           pxa_ui_set_theme_color(transaction, body_node,
                                  PXA_UI_PROPERTY_FOREGROUND,
                                  PXA_UI_THEME_TEXT);
}

static int create_row(pxa_ui_transaction_t *transaction, uint8_t index,
                      const char *label, const char *value) {
    uint32_t box = NODE_DETAIL_ROW_BASE +
                   (uint32_t)index * NODE_DETAIL_ROW_STRIDE;
    uint32_t label_node = box + 1u;
    uint32_t value_node = box + 2u;
    return pxa_ui_create(transaction, box, NODE_DETAIL_SCROLL, 0,
                         PXA_UI_NODE_BOX) &&
           pxa_ui_set_length(transaction, box, PXA_UI_PROPERTY_WIDTH,
                             PXA_UI_LENGTH_FILL, 0) &&
           pxa_ui_set_u8(transaction, box, PXA_UI_PROPERTY_LAYOUT,
                         PXA_UI_LAYOUT_ROW) &&
           pxa_ui_set_u8(transaction, box, PXA_UI_PROPERTY_ALIGN,
                         PXA_UI_ALIGN_START) &&
           pxa_ui_set_padding(transaction, box, 2, 0, 2, 0) &&
           pxa_ui_set_dp(transaction, box, PXA_UI_PROPERTY_GAP, 8) &&
           pxa_ui_create(transaction, label_node, box, 0, PXA_UI_NODE_TEXT) &&
           pxa_ui_set_length(transaction, label_node, PXA_UI_PROPERTY_WIDTH,
                             PXA_UI_LENGTH_PX, 86) &&
           pxa_ui_set_text(transaction, label_node, label,
                           string_length(label)) &&
           pxa_ui_set_font_role(transaction, label_node,
                                PXA_UI_FONT_ROLE_CAPTION) &&
           pxa_ui_set_theme_color(transaction, label_node,
                                  PXA_UI_PROPERTY_FOREGROUND,
                                  PXA_UI_THEME_MUTED) &&
           pxa_ui_create(transaction, value_node, box, 0, PXA_UI_NODE_TEXT) &&
           pxa_ui_set_u16(transaction, value_node, PXA_UI_PROPERTY_GROW, 1) &&
           pxa_ui_set_text(transaction, value_node, value,
                           string_length(value)) &&
           pxa_ui_set_font_role(transaction, value_node,
                                PXA_UI_FONT_ROLE_CAPTION) &&
           pxa_ui_set_theme_color(transaction, value_node,
                                  PXA_UI_PROPERTY_FOREGROUND,
                                  PXA_UI_THEME_TEXT);
}

static void build_permissions_text(char *output, size_t capacity) {
    const store_app_t *item = detail_item();
    size_t offset = 0;
    uint8_t index;
    output[0] = '\0';
    if (item->permission_count == 0) {
        copy_text(output, capacity, message(PXA_MSG_DETAIL_NONE));
        return;
    }
    for (index = 0; index < item->permission_count; ++index) {
        const store_permission_t *permission = &item->permissions[index];
        if (index != 0) offset = append_text(output, capacity, offset, "\n");
        offset = append_text(output, capacity, offset, permission->name);
        if (permission->scope[0] != '\0') {
            offset = append_text(output, capacity, offset, " (");
            offset = append_text(output, capacity, offset, permission->scope);
            offset = append_text(output, capacity, offset, ")");
        }
        offset = append_text(output, capacity, offset, " · ");
        (void)append_text(output, capacity, offset,
                          permission->required
                              ? message(PXA_MSG_DETAIL_REQUIRED)
                              : message(PXA_MSG_DETAIL_OPTIONAL));
    }
}

static void build_services_text(char *output, size_t capacity) {
    const store_app_t *item = detail_item();
    size_t offset = 0;
    uint8_t index;
    output[0] = '\0';
    if (item->service_count == 0) {
        copy_text(output, capacity, message(PXA_MSG_DETAIL_NONE));
        return;
    }
    for (index = 0; index < item->service_count; ++index) {
        if (index != 0) offset = append_text(output, capacity, offset, "\n");
        format_service_requirement(output + offset, capacity - offset,
                                   &item->services[index]);
        offset = string_length(output);
    }
}

static void build_size_text(char *output, size_t capacity) {
    const store_app_t *item = detail_item();
    char size[24];
    size_t offset = 0;
    output[0] = '\0';
    format_size(size, sizeof(size), item->size);
    offset = append_text(output, capacity, offset, message(PXA_MSG_DETAIL_CODE_SIZE));
    offset = append_text(output, capacity, offset, ": ");
    offset = append_text(output, capacity, offset, size);
    if (item->requires_resources) {
        offset = append_text(output, capacity, offset, "\n");
        offset = append_text(output, capacity, offset, message(PXA_MSG_DETAIL_RESOURCE_SIZE));
        offset = append_text(output, capacity, offset, ": ");
        if (item->resource_size_known) format_size(size, sizeof(size), item->resource_size);
        else copy_text(size, sizeof(size), "—");
        offset = append_text(output, capacity, offset, size);
        offset = append_text(output, capacity, offset, "\n");
        (void)append_text(output, capacity, offset, message(PXA_MSG_DETAIL_RESOURCE_REUSE));
    }
}

static void build_install_text(char *output, size_t capacity) {
    build_size_text(output, capacity);
    size_t offset = string_length(output);
    offset = append_text(output, capacity, offset, "\n");
    offset = append_text(output, capacity, offset,
                         message(PXA_MSG_INSTALL_HOST_CONFIRM));
    if (app.install_feedback != 0) {
        offset = append_text(output, capacity, offset, "\n");
        (void)append_text(output, capacity, offset,
                          message(install_feedback_message()));
    }
}

static store::ViewerGeometry viewer_geometry(unsigned zoom) {
    const auto *m = metrics();
    const auto &shot = app.gallery.screenshots[app.screenshot];
    const auto horizontal = inset_padding(3, m->list_pad_h) +
                            inset_padding(1, m->list_pad_h) + 2u * m->list_pad_h;
    const auto vertical = inset_padding(0, m->header_pad_v) + effective_inset(2) +
                          m->header_height + std::max(36u, unsigned(m->action_height)) + 12u;
    return store::viewer_geometry_percent(app.width > horizontal ? app.width - horizontal : 1u,
        app.height > vertical ? app.height - vertical : 1u,
        shot.width, shot.height, zoom);
}

static int viewer_image_geometry(pxa_ui_transaction_t *tx) {
    const auto fit = viewer_geometry(100);
    const auto size = viewer_geometry(app.viewer.zoom);
    const int x = store::ViewerTransform::limit(app.viewer.x, size.image_width, fit.canvas_width);
    const int y = store::ViewerTransform::limit(app.viewer.y, size.image_height, fit.canvas_height);
    return pxa_ui_set_length(tx, NODE_VIEWER_IMAGE, PXA_UI_PROPERTY_WIDTH,
                             PXA_UI_LENGTH_PX, size.image_width) &&
           pxa_ui_set_length(tx, NODE_VIEWER_IMAGE, PXA_UI_PROPERTY_HEIGHT,
                             PXA_UI_LENGTH_PX, size.image_height) &&
           pxa_ui_set_length(tx, NODE_VIEWER_IMAGE, PXA_UI_PROPERTY_X, PXA_UI_LENGTH_PX, x) &&
           pxa_ui_set_length(tx, NODE_VIEWER_IMAGE, PXA_UI_PROPERTY_Y, PXA_UI_LENGTH_PX, y);
}

static int create_viewer_content(pxa_ui_transaction_t *tx) {
    const auto &shot = app.gallery.screenshots[app.screenshot];
    const auto handle = store::media_handle(shot.url, true);
    const bool failed = store::media_failed(shot.url, true);
    const auto size = viewer_geometry(100);
    int ok = pxa_ui_create(tx, NODE_VIEWER_CONTENT, NODE_VIEWPORT, 0, PXA_UI_NODE_BOX) &&
        pxa_ui_set_length(tx, NODE_VIEWER_CONTENT, PXA_UI_PROPERTY_WIDTH,
                          PXA_UI_LENGTH_PX, size.canvas_width) &&
        pxa_ui_set_length(tx, NODE_VIEWER_CONTENT, PXA_UI_PROPERTY_HEIGHT,
                          PXA_UI_LENGTH_PX, size.canvas_height) &&
        pxa_ui_set_padding(tx, NODE_VIEWER_CONTENT, 0, 0, 0, 0) &&
        pxa_ui_set_u8(tx, NODE_VIEWER_CONTENT, PXA_UI_PROPERTY_LAYOUT, PXA_UI_LAYOUT_COLUMN) &&
        pxa_ui_set_u8(tx, NODE_VIEWER_CONTENT, PXA_UI_PROPERTY_JUSTIFY, PXA_UI_ALIGN_CENTER) &&
        pxa_ui_set_u8(tx, NODE_VIEWER_CONTENT, PXA_UI_PROPERTY_ALIGN, PXA_UI_ALIGN_CENTER);
    if (handle) {
        ok = ok && pxa_ui_create(tx, NODE_VIEWER_IMAGE, NODE_VIEWER_CONTENT, 0, PXA_UI_NODE_IMAGE) &&
            pxa_ui_set_u8(tx, NODE_VIEWER_IMAGE, PXA_UI_PROPERTY_POSITION, 1) &&
            viewer_image_geometry(tx) &&
            pxa_ui_set_image(tx, NODE_VIEWER_IMAGE, handle) &&
            pxa_ui_set_u8(tx, NODE_VIEWER_IMAGE, PXA_UI_PROPERTY_IMAGE_FIT, PXA_UI_IMAGE_FIT_CONTAIN);
    } else {
        const char *text = message(failed ? PXA_MSG_MEDIA_RETRY : PXA_MSG_MEDIA_LOADING);
        ok = ok && pxa_ui_create(tx, NODE_VIEWER_STATUS, NODE_VIEWER_CONTENT, 0, PXA_UI_NODE_TEXT) &&
            pxa_ui_set_length(tx, NODE_VIEWER_STATUS, PXA_UI_PROPERTY_WIDTH,
                              PXA_UI_LENGTH_FILL, 0) &&
            pxa_ui_set_u8(tx, NODE_VIEWER_STATUS, PXA_UI_PROPERTY_TEXT_ALIGN, 1) &&
            pxa_ui_set_text(tx, NODE_VIEWER_STATUS, text, string_length(text)) &&
            pxa_ui_set_font_role(tx, NODE_VIEWER_STATUS, PXA_UI_FONT_ROLE_CAPTION) &&
            pxa_ui_set_theme_color(tx, NODE_VIEWER_STATUS, PXA_UI_PROPERTY_FOREGROUND, PXA_UI_THEME_MUTED);
    }
    app.bound_screenshot = handle;
    app.bound_screenshot_failed = failed;
    return ok;
}

static int create_gallery(pxa_ui_transaction_t *tx) {
    if (!app.gallery.count) return 1;
    const auto &shot = app.gallery.screenshots[app.screenshot];
    const auto handle = store::media_handle(shot.url, true);
    const bool failed = store::media_failed(shot.url, true);
    const unsigned usable = app.height > effective_inset(0) + effective_inset(2) ?
        app.height - effective_inset(0) - effective_inset(2) : app.height;
    const unsigned height = usable < 240 ? 80 : 176;
    const char *placeholder = message(failed ? PXA_MSG_MEDIA_RETRY : PXA_MSG_MEDIA_LOADING);
    app.bound_screenshot = handle;
    app.bound_screenshot_failed = failed;
    char count[24];
    std::snprintf(count, sizeof(count), "%u / %u", app.screenshot + 1, app.gallery.count);
    int ok = pxa_ui_create(tx, NODE_GALLERY, NODE_DETAIL_SCROLL, 0, PXA_UI_NODE_BOX) &&
        pxa_ui_set_length(tx, NODE_GALLERY, PXA_UI_PROPERTY_WIDTH, PXA_UI_LENGTH_FILL, 0) &&
        pxa_ui_set_u8(tx, NODE_GALLERY, PXA_UI_PROPERTY_LAYOUT, PXA_UI_LAYOUT_COLUMN) &&
        pxa_ui_set_dp(tx, NODE_GALLERY, PXA_UI_PROPERTY_GAP, 4) &&
        pxa_ui_create_typed(tx, NODE_GALLERY_IMAGE, NODE_GALLERY, 0,
            handle ? PXA_UI_NODE_IMAGE : PXA_UI_NODE_CONTROL,
            handle ? 0 : PXA_UI_CONTROL_BUTTON) &&
        pxa_ui_set_length(tx, NODE_GALLERY_IMAGE, PXA_UI_PROPERTY_WIDTH, PXA_UI_LENGTH_FILL, 0) &&
        pxa_ui_set_length(tx, NODE_GALLERY_IMAGE, PXA_UI_PROPERTY_HEIGHT, PXA_UI_LENGTH_PX, height) &&
        pxa_ui_set_event_mask(tx, NODE_GALLERY_IMAGE,
            PXA_UI_EVENT_MASK_CLICK | PXA_UI_EVENT_MASK_POINTER) &&
        pxa_ui_set_property(tx, NODE_GALLERY_IMAGE, PXA_UI_PROPERTY_ACCESSIBILITY_LABEL,
            message(PXA_MSG_MEDIA_OPEN), string_length(message(PXA_MSG_MEDIA_OPEN)));
    if (handle) ok = ok && pxa_ui_set_image(tx, NODE_GALLERY_IMAGE, handle) &&
        pxa_ui_set_u8(tx, NODE_GALLERY_IMAGE, PXA_UI_PROPERTY_IMAGE_FIT, PXA_UI_IMAGE_FIT_CONTAIN);
    else ok = ok &&
        pxa_ui_set_u8(tx, NODE_GALLERY_IMAGE, PXA_UI_PROPERTY_LAYOUT, PXA_UI_LAYOUT_ROW) &&
        pxa_ui_set_u8(tx, NODE_GALLERY_IMAGE, PXA_UI_PROPERTY_JUSTIFY, PXA_UI_ALIGN_CENTER) &&
        pxa_ui_set_u8(tx, NODE_GALLERY_IMAGE, PXA_UI_PROPERTY_ALIGN, PXA_UI_ALIGN_CENTER) &&
        pxa_ui_set_theme_color(tx, NODE_GALLERY_IMAGE, PXA_UI_PROPERTY_BACKGROUND, PXA_UI_THEME_SURFACE_CONTAINER_LOW) &&
        pxa_ui_create(tx, NODE_GALLERY_PLACEHOLDER, NODE_GALLERY_IMAGE, 0, PXA_UI_NODE_TEXT) &&
        pxa_ui_set_text(tx, NODE_GALLERY_PLACEHOLDER, placeholder, string_length(placeholder)) &&
        pxa_ui_set_font_role(tx, NODE_GALLERY_PLACEHOLDER, PXA_UI_FONT_ROLE_CAPTION) &&
        pxa_ui_set_theme_color(tx, NODE_GALLERY_PLACEHOLDER, PXA_UI_PROPERTY_FOREGROUND, PXA_UI_THEME_MUTED);
    if (app.gallery.count == 1) return ok;
    ok = ok && pxa_ui_create(tx, NODE_GALLERY_BAR, NODE_GALLERY, 0, PXA_UI_NODE_BOX) &&
        pxa_ui_set_length(tx, NODE_GALLERY_BAR, PXA_UI_PROPERTY_WIDTH, PXA_UI_LENGTH_FILL, 0) &&
        pxa_ui_set_u8(tx, NODE_GALLERY_BAR, PXA_UI_PROPERTY_LAYOUT, PXA_UI_LAYOUT_ROW) &&
        pxa_ui_set_u8(tx, NODE_GALLERY_BAR, PXA_UI_PROPERTY_ALIGN, PXA_UI_ALIGN_CENTER) &&
        create_library_button(tx, NODE_GALLERY_PREV, NODE_GALLERY_PREV_LABEL, NODE_GALLERY_BAR, "‹", 1) &&
        pxa_ui_set_u8(tx, NODE_GALLERY_PREV, PXA_UI_PROPERTY_ENABLED, app.screenshot > 0) &&
        pxa_ui_create(tx, NODE_GALLERY_COUNT, NODE_GALLERY_BAR, 0, PXA_UI_NODE_TEXT) &&
        pxa_ui_set_u16(tx, NODE_GALLERY_COUNT, PXA_UI_PROPERTY_GROW, 1) &&
        pxa_ui_set_u8(tx, NODE_GALLERY_COUNT, PXA_UI_PROPERTY_TEXT_ALIGN, 1) &&
        pxa_ui_set_text(tx, NODE_GALLERY_COUNT, count, string_length(count)) &&
        pxa_ui_set_font_role(tx, NODE_GALLERY_COUNT, PXA_UI_FONT_ROLE_CAPTION) &&
        pxa_ui_set_theme_color(tx, NODE_GALLERY_COUNT, PXA_UI_PROPERTY_FOREGROUND, PXA_UI_THEME_MUTED) &&
        create_library_button(tx, NODE_GALLERY_NEXT, NODE_GALLERY_NEXT_LABEL, NODE_GALLERY_BAR, "›", 1) &&
        pxa_ui_set_u8(tx, NODE_GALLERY_NEXT, PXA_UI_PROPERTY_ENABLED, app.screenshot + 1 < app.gallery.count);
    return ok;
}

/* Native semantic buttons retain system focus/gamepad navigation and theme. */
static int account_text(pxa_ui_transaction_t *tx, uint32_t node, uint32_t parent,
                        const char *text, uint16_t role = PXA_UI_FONT_ROLE_BODY) {
    return pxa_ui_create(tx, node, parent, 0, PXA_UI_NODE_TEXT) &&
        pxa_ui_set_length(tx, node, PXA_UI_PROPERTY_WIDTH, PXA_UI_LENGTH_FILL, 0) &&
        pxa_ui_set_length(tx, node, PXA_UI_PROPERTY_HEIGHT, PXA_UI_LENGTH_CONTENT, 0) &&
        pxa_ui_set_font_role(tx, node, role) &&
        pxa_ui_set_theme_color(tx, node, PXA_UI_PROPERTY_FOREGROUND, PXA_UI_THEME_TEXT) &&
        pxa_ui_set_text(tx, node, text, string_length(text));
}
static int account_button(pxa_ui_transaction_t *tx, uint32_t node, uint32_t label,
                          uint32_t parent, const char *text, bool enabled) {
    return pxa_ui_create_typed(tx, node, parent, 0, PXA_UI_NODE_CONTROL, PXA_UI_CONTROL_BUTTON) &&
        pxa_ui_set_length(tx, node, PXA_UI_PROPERTY_WIDTH, PXA_UI_LENGTH_FILL, 0) &&
        pxa_ui_set_length(tx, node, PXA_UI_PROPERTY_HEIGHT, PXA_UI_LENGTH_PX, 44) &&
        pxa_ui_set_padding(tx, node, 10, 6, 10, 6) &&
        pxa_ui_set_dp(tx, node, PXA_UI_PROPERTY_RADIUS, 10) &&
        pxa_ui_set_u8(tx, node, PXA_UI_PROPERTY_LAYOUT, PXA_UI_LAYOUT_ROW) &&
        pxa_ui_set_u8(tx, node, PXA_UI_PROPERTY_ALIGN, PXA_UI_ALIGN_CENTER) &&
        pxa_ui_set_u8(tx, node, PXA_UI_PROPERTY_JUSTIFY, PXA_UI_ALIGN_CENTER) &&
        pxa_ui_set_u8(tx, node, PXA_UI_PROPERTY_ENABLED, enabled) &&
        pxa_ui_set_theme_color(tx, node, PXA_UI_PROPERTY_BACKGROUND, PXA_UI_THEME_PRIMARY_CONTAINER) &&
        pxa_ui_set_event_mask(tx, node, PXA_UI_EVENT_MASK_CLICK) &&
        pxa_ui_set_property(tx, node, PXA_UI_PROPERTY_ACCESSIBILITY_LABEL, text, string_length(text)) &&
        account_text(tx, label, node, text);
}
static int render_account(void) {
    pxa_ui_transaction_t tx{};
    const uint32_t next = app.generation + 1;
    if (!next || !pxa_ui_transaction_begin(&tx, next, PXA_UI_TRANSACTION_REPLACE_SURFACE,
                                          app.packet, sizeof(app.packet))) return 0;
    using Phase = store::AccountPhase;
    pxa_i18n_message_id_t status = PXA_MSG_ACCOUNT_INTRO;
    if (account.phase == Phase::restoring) status = PXA_MSG_ACCOUNT_RESTORING;
    else if (account.phase == Phase::starting) status = PXA_MSG_ACCOUNT_PREPARING;
    else if (account.phase == Phase::waiting) status = PXA_MSG_ACCOUNT_OPEN;
    else if (account.phase == Phase::signed_in) status = PXA_MSG_ACCOUNT_SIGNED_IN;
    else if (account.phase == Phase::failed) status = PXA_MSG_ACCOUNT_FAILED;
    else if (account.phase == Phase::expired) status = PXA_MSG_ACCOUNT_EXPIRED;
    else if (account.phase == Phase::denied) status = PXA_MSG_ACCOUNT_DENIED;
    bool ok = create_header(&tx, STORE_SCREEN_ACCOUNT, message(PXA_MSG_ACCOUNT_TITLE),
                             string_length(message(PXA_MSG_ACCOUNT_TITLE))) &&
        pxa_ui_create(&tx, NODE_ACCOUNT_BODY, NODE_ROOT, 0, PXA_UI_NODE_SCROLL) &&
        pxa_ui_set_length(&tx, NODE_ACCOUNT_BODY, PXA_UI_PROPERTY_WIDTH, PXA_UI_LENGTH_FILL, 0) &&
        pxa_ui_set_length(&tx, NODE_ACCOUNT_BODY, PXA_UI_PROPERTY_HEIGHT, PXA_UI_LENGTH_PX, 0) &&
        pxa_ui_set_u16(&tx, NODE_ACCOUNT_BODY, PXA_UI_PROPERTY_GROW, 1) &&
        pxa_ui_set_u8(&tx, NODE_ACCOUNT_BODY, PXA_UI_PROPERTY_LAYOUT, PXA_UI_LAYOUT_COLUMN) &&
        pxa_ui_set_u8(&tx, NODE_ACCOUNT_BODY, PXA_UI_PROPERTY_SCROLL_AXIS, 2) &&
        /* Subscribing also enables native hit testing on text/background. */
        pxa_ui_set_event_mask(&tx, NODE_ACCOUNT_BODY, PXA_UI_EVENT_MASK_SCROLL) &&
        pxa_ui_set_padding(&tx, NODE_ACCOUNT_BODY, 16, 14, 16, 14) &&
        pxa_ui_set_dp(&tx, NODE_ACCOUNT_BODY, PXA_UI_PROPERTY_GAP, 12) &&
        account_text(&tx, NODE_ACCOUNT_TEXT, NODE_ACCOUNT_BODY, message(status));
    if (account.authenticated())
        ok = ok && account_text(&tx, NODE_ACCOUNT_CODE, NODE_ACCOUNT_BODY, account.display_name, PXA_UI_FONT_ROLE_TITLE);
    if (account.phase == Phase::waiting) {
        ok = ok && account_text(&tx, NODE_ACCOUNT_URL, NODE_ACCOUNT_BODY, PXA_STORE_ORIGIN "/device") &&
            account_text(&tx, NODE_ACCOUNT_CODE, NODE_ACCOUNT_BODY, account.user_code, PXA_UI_FONT_ROLE_TITLE) &&
            account_text(&tx, NODE_ACCOUNT_HINT, NODE_ACCOUNT_BODY, message(PXA_MSG_ACCOUNT_WAITING));
    }
    if (account.authenticated() && !account.persistent)
        ok = ok && account_text(&tx, NODE_ACCOUNT_WARNING, NODE_ACCOUNT_BODY, message(PXA_MSG_ACCOUNT_TEMPORARY));
    if (account.phase != Phase::waiting)
        ok = ok && account_button(&tx, NODE_ACCOUNT_ACTION, NODE_ACCOUNT_ACTION_LABEL, NODE_ACCOUNT_BODY,
            message(account.authenticated() ? PXA_MSG_ACCOUNT_SIGN_OUT :
                account.phase == Phase::failed ? PXA_MSG_ACTION_RETRY : PXA_MSG_ACCOUNT_SIGN_IN),
            !account.busy() && account.phase != Phase::restoring);
    if (account.phase == Phase::waiting || account.phase == Phase::starting ||
        account_return_detail || (account.has_credential() && !account.authenticated()))
        ok = ok && account_button(&tx, NODE_ACCOUNT_CANCEL, NODE_ACCOUNT_CANCEL_LABEL, NODE_ACCOUNT_BODY,
            message(account.has_credential() ? PXA_MSG_ACCOUNT_SIGN_OUT : PXA_MSG_ACCOUNT_CANCEL), true);
    ok = ok && create_tabbar(&tx, STORE_SCREEN_ACCOUNT);
    if (!ok || !pxa_ui_transaction_commit(&tx)) {
        if (tx.active) (void)pxa_ui_transaction_cancel(&tx);
        return 0;
    }
    app.generation = next;
    return 1;
}
static int create_like(pxa_ui_transaction_t *tx) {
    char label[128];
    const char *action = message(!account.authenticated() ? PXA_MSG_LIKES_SIGN_IN :
        account.like_error ? PXA_MSG_LIKES_RETRY : !account.like_ready ? PXA_MSG_LIKES_LOADING :
        account.liked ? PXA_MSG_LIKES_LIKED : PXA_MSG_LIKES_LIKE);
    if (account.like_ready) std::snprintf(label, sizeof(label), "%s  ·  %llu", action,
                                         (unsigned long long)account.like_count);
    else copy_text(label, sizeof(label), action);
    return account_button(tx, NODE_LIKE, NODE_LIKE_LABEL, NODE_DETAIL_SCROLL, label,
                          !account.authenticated() || !account.busy());
}

static int render_detail(void) {
    const store_metrics_t *m = metrics();
    pxa_ui_transaction_t transaction = {0};
    const store_app_t *item = detail_item();
    const auto hero = store::media_handle(item->icon_url);
    uint32_t next = app.generation + 1u;
    char id_text[STORE_MAX_KEY_ID + 8];
    char size_text[32];
    char sequence_text[24];
    char sdk_text[40];
    int ok;
    if (next == 0 ||
        !pxa_ui_transaction_begin(&transaction, next,
                                  PXA_UI_TRANSACTION_REPLACE_SURFACE,
                                  app.packet, sizeof(app.packet)))
        return 0;
    ok = create_header(&transaction, STORE_SCREEN_DETAIL, item->name,
                       string_length(item->name)) &&
         pxa_ui_create(&transaction, NODE_DETAIL_SCROLL, NODE_ROOT, 0,
                       PXA_UI_NODE_SCROLL) &&
         pxa_ui_set_length(&transaction, NODE_DETAIL_SCROLL,
                           PXA_UI_PROPERTY_WIDTH, PXA_UI_LENGTH_FILL, 0) &&
         pxa_ui_set_length(&transaction, NODE_DETAIL_SCROLL,
                           PXA_UI_PROPERTY_HEIGHT, PXA_UI_LENGTH_PX, 0) &&
         pxa_ui_set_u16(&transaction, NODE_DETAIL_SCROLL, PXA_UI_PROPERTY_GROW,
                        1) &&
         pxa_ui_set_u8(&transaction, NODE_DETAIL_SCROLL, PXA_UI_PROPERTY_LAYOUT,
                       PXA_UI_LAYOUT_COLUMN) &&
         pxa_ui_set_u8(&transaction, NODE_DETAIL_SCROLL,
                       PXA_UI_PROPERTY_SCROLL_AXIS, 2) &&
         pxa_ui_set_u8(&transaction, NODE_DETAIL_SCROLL,
                       PXA_UI_PROPERTY_SCROLLBAR, 1) &&
         pxa_ui_set_event_mask(&transaction, NODE_DETAIL_SCROLL,
                               PXA_UI_EVENT_MASK_SCROLL) &&
         pxa_ui_set_padding(&transaction, NODE_DETAIL_SCROLL, 12, 8, 12, 8) &&
         pxa_ui_set_dp(&transaction, NODE_DETAIL_SCROLL, PXA_UI_PROPERTY_GAP,
                       8) &&
         pxa_ui_set_dp(&transaction, NODE_DETAIL_SCROLL,
                       PXA_UI_PROPERTY_SCROLL_POSITION, app.detail_scroll);
    if (app.detail_state != STORE_READY || (app.install_feedback && !download_in_detail())) ok = ok &&
         pxa_ui_create(&transaction, NODE_DETAIL_STATUS, NODE_DETAIL_SCROLL, 0,
                       PXA_UI_NODE_TEXT) &&
         pxa_ui_set_length(&transaction, NODE_DETAIL_STATUS,
                           PXA_UI_PROPERTY_WIDTH, PXA_UI_LENGTH_FILL, 0) &&
         pxa_ui_set_text(&transaction, NODE_DETAIL_STATUS, detail_status_text(),
                         string_length(detail_status_text())) &&
         pxa_ui_set_font_role(&transaction, NODE_DETAIL_STATUS,
                              PXA_UI_FONT_ROLE_CAPTION) &&
         pxa_ui_set_theme_color(&transaction, NODE_DETAIL_STATUS,
                                PXA_UI_PROPERTY_FOREGROUND,
                                detail_status_color());
    /* Icon and release line; the header already carries the display name. */
    {
        char hero_meta[96];
        char size_text[24];
        size_t offset;
        format_download_size(size_text, sizeof(size_text), item);
        hero_meta[0] = '\0';
        offset = append_text(hero_meta, sizeof(hero_meta), 0, "v");
        offset = append_text(hero_meta, sizeof(hero_meta), offset,
                             item->version);
        if (item->size != 0) {
            offset = append_text(hero_meta, sizeof(hero_meta), offset, " · ");
            (void)append_text(hero_meta, sizeof(hero_meta), offset, size_text);
        }
        ok = ok && pxa_ui_create(&transaction, NODE_DETAIL_HERO,
                                 NODE_DETAIL_SCROLL, 0, PXA_UI_NODE_BOX) &&
             pxa_ui_set_length(&transaction, NODE_DETAIL_HERO,
                               PXA_UI_PROPERTY_WIDTH, PXA_UI_LENGTH_FILL, 0) &&
             pxa_ui_set_u8(&transaction, NODE_DETAIL_HERO,
                           PXA_UI_PROPERTY_LAYOUT, PXA_UI_LAYOUT_ROW) &&
             pxa_ui_set_u8(&transaction, NODE_DETAIL_HERO,
                           PXA_UI_PROPERTY_ALIGN, PXA_UI_ALIGN_CENTER) &&
             pxa_ui_set_padding(&transaction, NODE_DETAIL_HERO, 2, 2, 2, 6) &&
             pxa_ui_set_dp(&transaction, NODE_DETAIL_HERO, PXA_UI_PROPERTY_GAP,
                           12) &&
             create_app_icon(&transaction, NODE_DETAIL_HERO_ICON,
                             NODE_DETAIL_HERO_LETTER, NODE_DETAIL_HERO_IMAGE,
                             NODE_DETAIL_HERO, m->hero_icon, item->name, hero) &&
             pxa_ui_create(&transaction, NODE_DETAIL_HERO_INFO,
                           NODE_DETAIL_HERO, 0, PXA_UI_NODE_BOX) &&
             pxa_ui_set_u16(&transaction, NODE_DETAIL_HERO_INFO,
                            PXA_UI_PROPERTY_GROW, 1) &&
             pxa_ui_set_u8(&transaction, NODE_DETAIL_HERO_INFO,
                           PXA_UI_PROPERTY_LAYOUT, PXA_UI_LAYOUT_COLUMN) &&
             pxa_ui_set_dp(&transaction, NODE_DETAIL_HERO_INFO,
                           PXA_UI_PROPERTY_GAP, 3) &&
             pxa_ui_create(&transaction, NODE_DETAIL_HERO_META,
                           NODE_DETAIL_HERO_INFO, 0, PXA_UI_NODE_TEXT) &&
             pxa_ui_set_length(&transaction, NODE_DETAIL_HERO_META,
                               PXA_UI_PROPERTY_WIDTH, PXA_UI_LENGTH_FILL, 0) &&
             pxa_ui_set_text(&transaction, NODE_DETAIL_HERO_META, hero_meta,
                             string_length(hero_meta)) &&
             pxa_ui_set_font_role(&transaction, NODE_DETAIL_HERO_META,
                                  PXA_UI_FONT_ROLE_CAPTION) &&
             pxa_ui_set_theme_color(&transaction, NODE_DETAIL_HERO_META,
                                    PXA_UI_PROPERTY_FOREGROUND,
                                    PXA_UI_THEME_MUTED);
    }
    ok = ok && create_like(&transaction);
    if (ok && item->requires_resources) {
        build_size_text(app.scratch, sizeof(app.scratch));
        ok = create_section(&transaction, SECTION_DOWNLOAD_SIZE,
                            message(PXA_MSG_DETAIL_SIZE), app.scratch, 0);
    }
    ok = ok && create_gallery(&transaction);
    app.scratch[0] = '\0';
    (void)append_text(app.scratch, sizeof(app.scratch), 0, item->summary);
    ok = ok && create_section(&transaction, SECTION_SUMMARY,
                              message(PXA_MSG_DETAIL_SUMMARY), app.scratch, 0);
    if (ok) {
        copy_text(app.scratch, sizeof(app.scratch),
                  item->changelog[0] != '\0' ? item->changelog
                                             : message(PXA_MSG_DETAIL_NONE));
        ok = create_section(&transaction, SECTION_CHANGELOG,
                            message(PXA_MSG_DETAIL_CHANGELOG), app.scratch, 0);
    }
    if (ok) ok = create_library_button(&transaction, NODE_TECHNICAL,
        NODE_TECHNICAL_LABEL, NODE_DETAIL_SCROLL,
        message(app.technical_expanded ? PXA_MSG_DETAIL_LESS : PXA_MSG_DETAIL_TECHNICAL), 1);
    if (app.technical_expanded) {
    format_download_size(size_text, sizeof(size_text), item);
    sequence_text[0] = '\0';
    (void)append_u64(sequence_text, sizeof(sequence_text), 0,
                     item->release_sequence);
    sdk_text[0] = '\0';
    {
        size_t offset = append_text(sdk_text, sizeof(sdk_text), 0,
                                    item->min_sdk);
        offset = append_text(sdk_text, sizeof(sdk_text), offset, " - ");
        (void)append_text(sdk_text, sizeof(sdk_text), offset, item->target_sdk);
    }
    format_short_id(id_text, sizeof(id_text), item->publisher_key_id);
    ok = ok && create_row(&transaction, ROW_VERSION,
                          message(PXA_MSG_DETAIL_VERSION), item->version) &&
         create_row(&transaction, ROW_SIZE, message(PXA_MSG_DETAIL_SIZE),
                    size_text);
    store::format_package_bytes(size_text, item->size);
    ok = ok && create_row(&transaction, ROW_CODE_SIZE, message(PXA_MSG_DETAIL_CODE_SIZE), size_text);
    if (item->requires_resources) {
        if (item->resource_size_known) store::format_package_bytes(size_text, item->resource_size);
        else copy_text(size_text, sizeof(size_text), "—");
        ok = ok && create_row(&transaction, ROW_RESOURCE_SIZE,
                              message(PXA_MSG_DETAIL_RESOURCE_SIZE), size_text);
    }
    ok = ok && create_row(&transaction, ROW_CHANNEL, message(PXA_MSG_DETAIL_CHANNEL),
                    item->channel) &&
         create_row(&transaction, ROW_SEQUENCE,
                    message(PXA_MSG_DETAIL_SEQUENCE), sequence_text) &&
         create_row(&transaction, ROW_PUBLISHER,
                    message(PXA_MSG_DETAIL_PUBLISHER), id_text);
    format_short_id(id_text, sizeof(id_text), item->sha256);
    ok = ok && create_row(&transaction, ROW_DIGEST, message(PXA_MSG_DETAIL_DIGEST),
                          id_text) &&
         create_row(&transaction, ROW_PROFILE, message(PXA_MSG_DETAIL_PROFILE),
                    item->target_profile) &&
         create_row(&transaction, ROW_SDK, message(PXA_MSG_DETAIL_SDK),
                    sdk_text) &&
         create_row(&transaction, ROW_PLATFORMS,
                    message(PXA_MSG_DETAIL_PLATFORMS), item->platforms);
    if (ok) {
        build_permissions_text(app.scratch, sizeof(app.scratch));
        ok = create_section(&transaction, SECTION_PERMISSIONS,
                            message(PXA_MSG_DETAIL_PERMISSIONS), app.scratch,
                            0);
    }
    if (ok) {
        build_services_text(app.scratch, sizeof(app.scratch));
        ok = create_section(&transaction, SECTION_SERVICES,
                            message(PXA_MSG_DETAIL_SERVICES), app.scratch, 0);
    }
    if (ok) {
        build_install_text(app.scratch, sizeof(app.scratch));
        ok = create_section(&transaction, SECTION_INSTALL,
                            message(PXA_MSG_INSTALL_TITLE), app.scratch, 1);
    }
    }
    if (ok && app.detail_ready && item->available_formats == (STORE_FORMAT_AOT | STORE_FORMAT_WASM)) {
        char size[24], label[160];
        format_download_size(size, sizeof(size), item);
        snprintf(label, sizeof(label), "%s · %s",
                 message(item->package_format == STORE_FORMAT_WASM
                             ? PXA_MSG_INSTALL_FORMAT_WASM : PXA_MSG_INSTALL_FORMAT_AOT), size);
        ok = account_button(&transaction, NODE_FORMAT_BUTTON, NODE_FORMAT_LABEL, NODE_DETAIL_SCROLL,
                            label, !app.busy && !install_pending() && app.detail_ready);
    }
    if (ok) {
        const pxa_store_installed_app_t *current = installed_for(item);
        const char *label = message(app.preferred_format != STORE_FORMAT_AUTO ? PXA_MSG_ACTION_INSTALL :
                                    current == NULL ? PXA_MSG_ACTION_INSTALL :
                                    has_update(item) ? PXA_MSG_ACTION_UPDATE :
                                                       PXA_MSG_ACTION_OPEN);
        ok = pxa_ui_create(&transaction, NODE_FOOTER, NODE_ROOT, 0,
                           PXA_UI_NODE_BOX) &&
             pxa_ui_set_length(&transaction, NODE_FOOTER, PXA_UI_PROPERTY_WIDTH,
                               PXA_UI_LENGTH_FILL, 0) &&
             pxa_ui_set_u8(&transaction, NODE_FOOTER, PXA_UI_PROPERTY_LAYOUT,
                           PXA_UI_LAYOUT_COLUMN) &&
             pxa_ui_set_padding(&transaction, NODE_FOOTER, round_bar_padding(2, 12), 2, round_bar_padding(2, 12), 6) &&
             pxa_ui_set_theme_color(&transaction, NODE_FOOTER,
                                    PXA_UI_PROPERTY_BACKGROUND,
                                    PXA_UI_THEME_BACKGROUND) &&
             pxa_ui_set_dp(&transaction, NODE_FOOTER, PXA_UI_PROPERTY_GAP, 4);
        if (ok && download_in_detail()) {
            char status[112], bytes[72];
            download_progress_text(status, sizeof(status), bytes, sizeof(bytes));
            ok = pxa_ui_create(&transaction, NODE_DOWNLOAD_STATUS, NODE_FOOTER, 0, PXA_UI_NODE_TEXT) &&
                 pxa_ui_set_length(&transaction, NODE_DOWNLOAD_STATUS, PXA_UI_PROPERTY_WIDTH, PXA_UI_LENGTH_FILL, 0) &&
                 pxa_ui_set_text(&transaction, NODE_DOWNLOAD_STATUS, status, string_length(status)) &&
                 pxa_ui_set_font_role(&transaction, NODE_DOWNLOAD_STATUS, PXA_UI_FONT_ROLE_CAPTION) &&
                 pxa_ui_create(&transaction, NODE_DOWNLOAD_BYTES, NODE_FOOTER, 0, PXA_UI_NODE_TEXT) &&
                 pxa_ui_set_length(&transaction, NODE_DOWNLOAD_BYTES, PXA_UI_PROPERTY_WIDTH, PXA_UI_LENGTH_FILL, 0) &&
                 pxa_ui_set_text(&transaction, NODE_DOWNLOAD_BYTES, bytes, string_length(bytes)) &&
                 pxa_ui_set_font_role(&transaction, NODE_DOWNLOAD_BYTES, PXA_UI_FONT_ROLE_CAPTION) &&
                 pxa_ui_set_theme_color(&transaction, NODE_DOWNLOAD_BYTES, PXA_UI_PROPERTY_FOREGROUND, PXA_UI_THEME_MUTED) &&
                 create_download_bar(&transaction, NODE_FOOTER, NODE_DOWNLOAD_TRACK, NODE_DOWNLOAD_FILL);
        }
        ok = ok && pxa_ui_create_typed(&transaction, NODE_INSTALL_BUTTON, NODE_FOOTER,
                                 0, PXA_UI_NODE_CONTROL,
                                 PXA_UI_CONTROL_BUTTON) &&
             pxa_ui_set_length(&transaction, NODE_INSTALL_BUTTON,
                               PXA_UI_PROPERTY_WIDTH, PXA_UI_LENGTH_FILL, 0) &&
             pxa_ui_set_length(&transaction, NODE_INSTALL_BUTTON,
                               PXA_UI_PROPERTY_HEIGHT, PXA_UI_LENGTH_PX,
                               (uint16_t)(m->action_height + 8)) &&
             pxa_ui_set_u8(&transaction, NODE_INSTALL_BUTTON,
                           PXA_UI_PROPERTY_LAYOUT, PXA_UI_LAYOUT_ROW) &&
             pxa_ui_set_u8(&transaction, NODE_INSTALL_BUTTON,
                           PXA_UI_PROPERTY_JUSTIFY, PXA_UI_ALIGN_CENTER) &&
             pxa_ui_set_u8(&transaction, NODE_INSTALL_BUTTON,
                           PXA_UI_PROPERTY_ALIGN, PXA_UI_ALIGN_CENTER) &&
             pxa_ui_set_dp(&transaction, NODE_INSTALL_BUTTON,
                           PXA_UI_PROPERTY_RADIUS,
                           (m->action_height + 8) / 2) &&
             pxa_ui_set_dp(&transaction, NODE_INSTALL_BUTTON,
                           PXA_UI_PROPERTY_BORDER_WIDTH, 1) &&
             pxa_ui_set_theme_color(&transaction, NODE_INSTALL_BUTTON,
                                    PXA_UI_PROPERTY_BORDER_COLOR,
                                    PXA_UI_THEME_PRIMARY) &&
             pxa_ui_set_theme_color(&transaction, NODE_INSTALL_BUTTON,
                                    PXA_UI_PROPERTY_BACKGROUND,
                                    PXA_UI_THEME_PRIMARY) &&
             pxa_ui_set_u8(&transaction, NODE_INSTALL_BUTTON,
                           PXA_UI_PROPERTY_ENABLED, (uint8_t)(!app.busy && !install_pending())) &&
             pxa_ui_set_event_mask(&transaction, NODE_INSTALL_BUTTON,
                                   PXA_UI_EVENT_MASK_CLICK) &&
             pxa_ui_create(&transaction, NODE_INSTALL_LABEL,
                           NODE_INSTALL_BUTTON, 0, PXA_UI_NODE_TEXT) &&
             pxa_ui_set_text(&transaction, NODE_INSTALL_LABEL, label,
                             string_length(label)) &&
             pxa_ui_set_font_role(&transaction, NODE_INSTALL_LABEL,
                                  PXA_UI_FONT_ROLE_BODY) &&
             pxa_ui_set_theme_color(&transaction, NODE_INSTALL_LABEL,
                                    PXA_UI_PROPERTY_FOREGROUND,
                                    PXA_UI_THEME_ON_PRIMARY);
    }
    if (!ok || !pxa_ui_transaction_commit(&transaction)) {
        if (transaction.active) (void)pxa_ui_transaction_cancel(&transaction);
        return 0;
    }
    app.generation = next;
    app.bound_hero = hero;
    return 1;
}

static void viewer_zoom_label(char (&label)[24]) {
    if (app.viewer.zoom == 100) copy_text(label, sizeof(label), message(PXA_MSG_MEDIA_ZOOM_FIT));
    else if (app.viewer.zoom % 100 == 0)
        std::snprintf(label, sizeof(label), "%u×", app.viewer.zoom / 100);
    else
        std::snprintf(label, sizeof(label), "%u%%", app.viewer.zoom);
}

static int patch_viewer_transform(void) {
    char zoom[24];
    viewer_zoom_label(zoom);
    pxa_ui_transaction_t tx{};
    const auto next = app.generation + 1;
    if (!next || !pxa_ui_transaction_begin(&tx, next, PXA_UI_TRANSACTION_PATCH,
                                           app.packet, sizeof(app.packet))) return 0;
    if ((app.bound_screenshot && !viewer_image_geometry(&tx)) ||
        !pxa_ui_set_text(&tx, NODE_VIEWER_ZOOM_LABEL, zoom, string_length(zoom)) ||
        !pxa_ui_transaction_commit(&tx)) {
        if (tx.active) (void)pxa_ui_transaction_cancel(&tx);
        return 0;
    }
    app.generation = next;
    return 1;
}

static int render_viewer(void) {
    if (!app.gallery.count) {
        app.screen = STORE_SCREEN_DETAIL;
        return render_detail();
    }
    app.viewer_contacts = {};
    app.viewer_gesture.cancel();
    const auto *m = metrics();
    char title[64], zoom[24];
    std::snprintf(title, sizeof(title), "%s %u / %u", message(PXA_MSG_MEDIA_SCREENSHOTS),
                  app.screenshot + 1, app.gallery.count);
    viewer_zoom_label(zoom);
    pxa_ui_transaction_t tx{};
    const auto next = app.generation + 1;
    if (!next || !pxa_ui_transaction_begin(&tx, next, PXA_UI_TRANSACTION_REPLACE_SURFACE,
                                           app.packet, sizeof(app.packet))) return 0;
    int ok = create_header(&tx, STORE_SCREEN_DETAIL, title, string_length(title)) &&
        pxa_ui_set_dp(&tx, NODE_ROOT, PXA_UI_PROPERTY_GAP, 0) &&
        pxa_ui_create(&tx, NODE_VIEWPORT, NODE_ROOT, 0, PXA_UI_NODE_SCROLL) &&
        pxa_ui_set_length(&tx, NODE_VIEWPORT, PXA_UI_PROPERTY_WIDTH, PXA_UI_LENGTH_FILL, 0) &&
        pxa_ui_set_length(&tx, NODE_VIEWPORT, PXA_UI_PROPERTY_HEIGHT, PXA_UI_LENGTH_PX, 0) &&
        pxa_ui_set_u16(&tx, NODE_VIEWPORT, PXA_UI_PROPERTY_GROW, 1) &&
        pxa_ui_set_u8(&tx, NODE_VIEWPORT, PXA_UI_PROPERTY_LAYOUT, PXA_UI_LAYOUT_COLUMN) &&
        pxa_ui_set_u8(&tx, NODE_VIEWPORT, PXA_UI_PROPERTY_SCROLL_AXIS, 0) &&
        pxa_ui_set_u8(&tx, NODE_VIEWPORT, PXA_UI_PROPERTY_SCROLLBAR, 0) &&
        pxa_ui_set_padding(&tx, NODE_VIEWPORT, m->list_pad_h, 0, m->list_pad_h, 0) &&
        pxa_ui_set_event_mask(&tx, NODE_VIEWPORT, PXA_UI_EVENT_MASK_POINTER) &&
        create_viewer_content(&tx) &&
        pxa_ui_create(&tx, NODE_VIEWER_CONTROLS, NODE_ROOT, 0, PXA_UI_NODE_BOX) &&
        pxa_ui_set_length(&tx, NODE_VIEWER_CONTROLS, PXA_UI_PROPERTY_WIDTH, PXA_UI_LENGTH_FILL, 0) &&
        pxa_ui_set_length(&tx, NODE_VIEWER_CONTROLS, PXA_UI_PROPERTY_HEIGHT,
                          PXA_UI_LENGTH_PX, std::max(36u, unsigned(m->action_height)) + 12u) &&
        pxa_ui_set_padding(&tx, NODE_VIEWER_CONTROLS, round_bar_padding(2, m->list_pad_h), 6, round_bar_padding(2, m->list_pad_h), 6) &&
        pxa_ui_set_u8(&tx, NODE_VIEWER_CONTROLS, PXA_UI_PROPERTY_LAYOUT, PXA_UI_LAYOUT_ROW) &&
        pxa_ui_set_dp(&tx, NODE_VIEWER_CONTROLS, PXA_UI_PROPERTY_GAP, 6);
    if (app.gallery.count > 1) ok = ok &&
        create_library_button(&tx, NODE_VIEWER_PREV, NODE_VIEWER_PREV_LABEL, NODE_VIEWER_CONTROLS, "‹", 1) &&
        pxa_ui_set_length(&tx, NODE_VIEWER_PREV, PXA_UI_PROPERTY_WIDTH, PXA_UI_LENGTH_PX, 36) &&
        pxa_ui_set_u8(&tx, NODE_VIEWER_PREV, PXA_UI_PROPERTY_ENABLED, app.screenshot > 0);
    ok = ok && create_library_button(&tx, NODE_VIEWER_ZOOM, NODE_VIEWER_ZOOM_LABEL,
                                     NODE_VIEWER_CONTROLS, zoom, 1) &&
        pxa_ui_set_u16(&tx, NODE_VIEWER_ZOOM, PXA_UI_PROPERTY_GROW, 1) &&
        pxa_ui_set_property(&tx, NODE_VIEWER_ZOOM, PXA_UI_PROPERTY_ACCESSIBILITY_LABEL,
            message(PXA_MSG_MEDIA_ZOOM), string_length(message(PXA_MSG_MEDIA_ZOOM)));
    if (app.gallery.count > 1) ok = ok &&
        create_library_button(&tx, NODE_VIEWER_NEXT, NODE_VIEWER_NEXT_LABEL, NODE_VIEWER_CONTROLS, "›", 1) &&
        pxa_ui_set_length(&tx, NODE_VIEWER_NEXT, PXA_UI_PROPERTY_WIDTH, PXA_UI_LENGTH_PX, 36) &&
        pxa_ui_set_u8(&tx, NODE_VIEWER_NEXT, PXA_UI_PROPERTY_ENABLED, app.screenshot + 1 < app.gallery.count);
    for (const auto node : {NODE_VIEWER_PREV, NODE_VIEWER_ZOOM, NODE_VIEWER_NEXT}) {
        if (node != NODE_VIEWER_ZOOM && app.gallery.count == 1) continue;
        ok = ok && pxa_ui_set_length(&tx, node, PXA_UI_PROPERTY_HEIGHT,
            PXA_UI_LENGTH_PX, std::max(36u, unsigned(m->action_height)));
    }
    if (!ok || !pxa_ui_transaction_commit(&tx)) {
        if (tx.active) (void)pxa_ui_transaction_cancel(&tx);
        return 0;
    }
    app.generation = next;
    return 1;
}

// Image completion only replaces the affected icon/preview subtree. It must
// never rebuild the list or disturb a drag, focus or scroll offset.
static int patch_catalog_icons() {
    uint64_t handles[STORE_MAX_APPS];
    bool changed = false;
    for (uint8_t i = 0; i < app.catalog.count; ++i) {
        const auto *item = store_catalog_at_const(&app.catalog, i);
        handles[i] = store::media_handle(item->icon_url);
        changed |= handles[i] != app.bound_icons[i];
    }
    if (!changed) return 1;
    pxa_ui_transaction_t tx{};
    const uint32_t next = app.generation + 1;
    if (!next || !pxa_ui_transaction_begin(&tx, next, PXA_UI_TRANSACTION_PATCH,
        app.packet, sizeof(app.packet))) return 0;
    int ok = 1;
    for (uint8_t i = 0; ok && i < app.catalog.count; ++i) {
        if (handles[i] == app.bound_icons[i]) continue;
        const uint32_t card = catalog_card_node(app.catalog_first + i);
        ok = patch_app_icon(&tx, card + 1, card + 2, card + 4, metrics()->card_icon,
                            app.bound_icons[i], handles[i]);
    }
    if (!ok || !pxa_ui_transaction_commit(&tx)) {
        if (tx.active) (void)pxa_ui_transaction_cancel(&tx);
        return 0;
    }
    std::copy_n(handles, app.catalog.count, app.bound_icons);
    app.generation = next;
    return 1;
}

static int patch_media(bool force_gallery = false) {
    const auto gallery_changed = [&] {
        const auto &shot = app.gallery.screenshots[app.screenshot];
        return force_gallery || app.bound_screenshot != store::media_handle(shot.url, true) ||
               app.bound_screenshot_failed != store::media_failed(shot.url, true);
    };
    if (app.screen == STORE_SCREEN_CATALOG) {
        return patch_catalog_icons();
    } else if (app.screen == STORE_SCREEN_VIEWER && app.gallery.count && gallery_changed()) {
        pxa_ui_transaction_t tx{};
        const auto next = app.generation + 1;
        if (!next || !pxa_ui_transaction_begin_target(&tx, next, next,
            PXA_UI_PRIMARY_SURFACE, NODE_VIEWER_CONTENT, PXA_UI_TRANSACTION_REPLACE_SUBTREE,
            app.packet, sizeof(app.packet))) return 0;
        if (!create_viewer_content(&tx) || !pxa_ui_transaction_commit(&tx)) {
            if (tx.active) (void)pxa_ui_transaction_cancel(&tx);
            return 0;
        }
        app.generation = next;
    } else if (app.screen == STORE_SCREEN_DETAIL) {
        const auto *item = detail_item();
        const auto handle = store::media_handle(item->icon_url);
        if (handle != app.bound_hero) {
            pxa_ui_transaction_t tx{};
            const uint32_t next = app.generation + 1;
            if (!next || !pxa_ui_transaction_begin(&tx, next, PXA_UI_TRANSACTION_PATCH,
                app.packet, sizeof(app.packet))) return 0;
            if (!patch_app_icon(&tx, NODE_DETAIL_HERO_ICON, NODE_DETAIL_HERO_LETTER,
                NODE_DETAIL_HERO_IMAGE, metrics()->hero_icon, app.bound_hero, handle) ||
                !pxa_ui_transaction_commit(&tx)) {
                if (tx.active) (void)pxa_ui_transaction_cancel(&tx);
                return 0;
            }
            app.generation = next;
            app.bound_hero = handle;
        }
        if (app.gallery.count && gallery_changed()) {
            pxa_ui_transaction_t tx{};
            const uint32_t next = app.generation + 1;
            if (!next || !pxa_ui_transaction_begin_target(&tx, next, next,
                PXA_UI_PRIMARY_SURFACE, NODE_GALLERY, PXA_UI_TRANSACTION_REPLACE_SUBTREE,
                app.packet, sizeof(app.packet))) return 0;
            if (!create_gallery(&tx) || !pxa_ui_transaction_commit(&tx)) {
                if (tx.active) (void)pxa_ui_transaction_cancel(&tx);
                return 0;
            }
            app.generation = next;
        }
    }
    return 1;
}

/* Rows of the compact on-screen keyboard: 7 keys per row, 28 keys total. */
static const char *keyboard_labels[4] = {
    "abcdefg",
    "hijklmn",
    "opqrstu",
    "vwxyz..",
};

static const char *keyboard_key_text(uint8_t key, char *scratch,
                                     size_t capacity) {
    if (key < 26u) {
        scratch[0] = keyboard_labels[key / 7u][key % 7u];
        scratch[1] = '\0';
        return scratch;
    }
    if (key == 26u) return message(PXA_MSG_KEY_DELETE);
    return message(PXA_MSG_ACTION_SEARCH);
}

static int create_key(pxa_ui_transaction_t *transaction, uint32_t parent,
                      uint8_t key) {
    const store_metrics_t *m = metrics();
    uint32_t box = NODE_KEY_BASE + (uint32_t)key * NODE_KEY_STRIDE;
    uint32_t label = box + 1u;
    char scratch[8];
    const char *text = keyboard_key_text(key, scratch, sizeof(scratch));
    uint8_t accent = (uint8_t)(key == 27u);
    return pxa_ui_create_typed(transaction, box, parent, 0,
                               PXA_UI_NODE_CONTROL,
                               PXA_UI_CONTROL_BUTTON) &&
           pxa_ui_set_length(transaction, box, PXA_UI_PROPERTY_HEIGHT,
                             PXA_UI_LENGTH_FILL, 0) &&
           pxa_ui_set_u16(transaction, box, PXA_UI_PROPERTY_GROW, 1) &&
           pxa_ui_set_u8(transaction, box, PXA_UI_PROPERTY_LAYOUT,
                         PXA_UI_LAYOUT_ROW) &&
           pxa_ui_set_u8(transaction, box, PXA_UI_PROPERTY_JUSTIFY,
                         PXA_UI_ALIGN_CENTER) &&
           pxa_ui_set_u8(transaction, box, PXA_UI_PROPERTY_ALIGN,
                         PXA_UI_ALIGN_CENTER) &&
           pxa_ui_set_dp(transaction, box, PXA_UI_PROPERTY_RADIUS, 8) &&
           pxa_ui_set_theme_color(transaction, box, PXA_UI_PROPERTY_BACKGROUND,
                                  accent ? PXA_UI_THEME_PRIMARY
                                         : PXA_UI_THEME_SURFACE) &&
           pxa_ui_set_event_mask(transaction, box, PXA_UI_EVENT_MASK_CLICK) &&
           pxa_ui_create(transaction, label, box, 0, PXA_UI_NODE_TEXT) &&
           pxa_ui_set_text(transaction, label, text, string_length(text)) &&
           pxa_ui_set_font_role(transaction, label,
                                key < 26u ? PXA_UI_FONT_ROLE_BODY
                                          : PXA_UI_FONT_ROLE_CAPTION) &&
           pxa_ui_set_theme_color(transaction, label,
                                  PXA_UI_PROPERTY_FOREGROUND,
                                  accent ? PXA_UI_THEME_ON_PRIMARY
                                         : PXA_UI_THEME_TEXT);
}

static int create_search_clear(pxa_ui_transaction_t *transaction) {
    const char *label = message(PXA_MSG_ACTION_CLEAR);
    return pxa_ui_create_typed(transaction, NODE_SEARCH_CLEAR, NODE_SEARCH_BAR,
                               0, PXA_UI_NODE_CONTROL, PXA_UI_CONTROL_BUTTON) &&
           pxa_ui_set_length(transaction, NODE_SEARCH_CLEAR,
                             PXA_UI_PROPERTY_WIDTH, PXA_UI_LENGTH_PX, 28) &&
           pxa_ui_set_length(transaction, NODE_SEARCH_CLEAR,
                             PXA_UI_PROPERTY_HEIGHT, PXA_UI_LENGTH_PX, 28) &&
           pxa_ui_set_u8(transaction, NODE_SEARCH_CLEAR,
                         PXA_UI_PROPERTY_LAYOUT, PXA_UI_LAYOUT_ROW) &&
           pxa_ui_set_u8(transaction, NODE_SEARCH_CLEAR,
                         PXA_UI_PROPERTY_JUSTIFY, PXA_UI_ALIGN_CENTER) &&
           pxa_ui_set_u8(transaction, NODE_SEARCH_CLEAR,
                         PXA_UI_PROPERTY_ALIGN, PXA_UI_ALIGN_CENTER) &&
           pxa_ui_set_dp(transaction, NODE_SEARCH_CLEAR,
                         PXA_UI_PROPERTY_RADIUS, 14) &&
           pxa_ui_set_dp(transaction, NODE_SEARCH_CLEAR,
                         PXA_UI_PROPERTY_BORDER_WIDTH, 0) &&
           pxa_ui_set_theme_color(transaction, NODE_SEARCH_CLEAR,
                                  PXA_UI_PROPERTY_BACKGROUND,
                                  PXA_UI_THEME_BACKGROUND) &&
           pxa_ui_set_u8(transaction, NODE_SEARCH_CLEAR,
                         PXA_UI_PROPERTY_VISIBLE,
                         (uint8_t)(app.draft[0] != '\0')) &&
           pxa_ui_set_event_mask(transaction, NODE_SEARCH_CLEAR,
                                 PXA_UI_EVENT_MASK_CLICK) &&
           pxa_ui_set_property(transaction, NODE_SEARCH_CLEAR,
                               PXA_UI_PROPERTY_ACCESSIBILITY_LABEL,
                               label, string_length(label)) &&
           pxa_ui_create(transaction, NODE_SEARCH_CLEAR_LABEL,
                         NODE_SEARCH_CLEAR, 0, PXA_UI_NODE_TEXT) &&
           pxa_ui_set_text(transaction, NODE_SEARCH_CLEAR_LABEL,
                           "×", sizeof("×") - 1u) &&
           pxa_ui_set_font_role(transaction, NODE_SEARCH_CLEAR_LABEL,
                                PXA_UI_FONT_ROLE_TITLE) &&
           pxa_ui_set_theme_color(transaction, NODE_SEARCH_CLEAR_LABEL,
                                  PXA_UI_PROPERTY_FOREGROUND,
                                  PXA_UI_THEME_MUTED);
}

static int render_search(void) {
    const store_metrics_t *m = metrics();
    pxa_ui_transaction_t transaction = {0};
    uint32_t next = app.generation + 1u;
    uint16_t bar_height = m->search_height + 4u;
    const bool compact_ring = round_layout() && app.width < 340u;
    const auto hint = compact_ring ? PXA_MSG_ACTION_SEARCH : PXA_MSG_SEARCH_PLACEHOLDER;
    uint16_t top_padding = inset_padding(0, m->header_pad_v);
    uint16_t left_padding = effective_inset(3);
    uint16_t right_padding = effective_inset(1);
    if (round_layout()) {
        top_padding = std::max<unsigned>(top_padding, app.height / 6);
        const auto search_side = round_display::side_inset(app.width, top_padding) + 2;
        left_padding = std::max<unsigned>(left_padding, search_side);
        right_padding = std::max<unsigned>(right_padding, search_side);
    }
    if (bar_height > 46u) bar_height = 46u;
    if (app.display_shape == PXA_UI_DISPLAY_SHAPE_ROUNDED_RECTANGLE) {
        uint16_t left_offset = (uint16_t)(store::layout::pixels_to_dp(
            app.corner_radii[0], app.density_q16) / 8u);
        uint16_t right_offset = (uint16_t)(store::layout::pixels_to_dp(
            app.corner_radii[1], app.density_q16) / 8u);
        if (left_offset > 8u) left_offset = 8u;
        if (right_offset > 8u) right_offset = 8u;
        left_padding = left_padding > left_offset ?
            left_padding - left_offset : 0u;
        right_padding += right_offset;
    }
    if (left_padding < m->list_pad_h) left_padding = m->list_pad_h;
    if (right_padding < m->list_pad_h) right_padding = m->list_pad_h;
    uint8_t row;
    int ok;
    if (next == 0 ||
        !pxa_ui_transaction_begin(&transaction, next,
                                  PXA_UI_TRANSACTION_REPLACE_SURFACE,
                                  app.packet, sizeof(app.packet)))
        return 0;
    ok = pxa_ui_create(&transaction, NODE_ROOT, 0, 0, PXA_UI_NODE_ROOT) &&
         pxa_ui_set_u8(&transaction, NODE_ROOT, PXA_UI_PROPERTY_LAYOUT,
                       PXA_UI_LAYOUT_COLUMN) &&
         pxa_ui_set_u8(&transaction, NODE_ROOT, PXA_UI_PROPERTY_ALIGN,
                       PXA_UI_ALIGN_CENTER) &&
         pxa_ui_set_theme_color(&transaction, NODE_ROOT,
                                PXA_UI_PROPERTY_BACKGROUND,
                                PXA_UI_THEME_BACKGROUND) &&
         pxa_ui_set_padding(&transaction, NODE_ROOT,
                            left_padding,
                            top_padding,
                            right_padding,
                            inset_padding(2, 6)) &&
         pxa_ui_create(&transaction, NODE_HEADER, NODE_ROOT, 0,
                       PXA_UI_NODE_BOX) &&
         pxa_ui_set_length(&transaction, NODE_HEADER, PXA_UI_PROPERTY_WIDTH,
                           PXA_UI_LENGTH_FILL, 0) &&
         pxa_ui_set_length(&transaction, NODE_HEADER,
                           PXA_UI_PROPERTY_MAX_WIDTH, PXA_UI_LENGTH_PX, 520) &&
         pxa_ui_set_u8(&transaction, NODE_HEADER, PXA_UI_PROPERTY_LAYOUT,
                       PXA_UI_LAYOUT_ROW) &&
         pxa_ui_set_u8(&transaction, NODE_HEADER, PXA_UI_PROPERTY_ALIGN,
                       PXA_UI_ALIGN_CENTER) &&
         pxa_ui_set_dp(&transaction, NODE_HEADER, PXA_UI_PROPERTY_GAP, 2) &&
         pxa_ui_set_theme_color(&transaction, NODE_HEADER,
                                PXA_UI_PROPERTY_BACKGROUND,
                                PXA_UI_THEME_BACKGROUND) &&
         pxa_ui_create_typed(&transaction, NODE_SEARCH_BACK, NODE_HEADER, 0,
                             PXA_UI_NODE_CONTROL, PXA_UI_CONTROL_BUTTON) &&
         pxa_ui_set_length(&transaction, NODE_SEARCH_BACK,
                           PXA_UI_PROPERTY_WIDTH, PXA_UI_LENGTH_PX, 32) &&
         pxa_ui_set_length(&transaction, NODE_SEARCH_BACK,
                           PXA_UI_PROPERTY_HEIGHT, PXA_UI_LENGTH_PX,
                           bar_height) &&
         pxa_ui_set_u8(&transaction, NODE_SEARCH_BACK, PXA_UI_PROPERTY_LAYOUT,
                       PXA_UI_LAYOUT_ROW) &&
         pxa_ui_set_u8(&transaction, NODE_SEARCH_BACK, PXA_UI_PROPERTY_JUSTIFY,
                       PXA_UI_ALIGN_CENTER) &&
         pxa_ui_set_u8(&transaction, NODE_SEARCH_BACK, PXA_UI_PROPERTY_ALIGN,
                       PXA_UI_ALIGN_CENTER) &&
         pxa_ui_set_padding(&transaction, NODE_SEARCH_BACK, 0, 0, 0, 0) &&
         pxa_ui_set_dp(&transaction, NODE_SEARCH_BACK, PXA_UI_PROPERTY_RADIUS,
                       m->card_radius) &&
         pxa_ui_set_dp(&transaction, NODE_SEARCH_BACK,
                       PXA_UI_PROPERTY_BORDER_WIDTH, 0) &&
         pxa_ui_set_rgba(&transaction, NODE_SEARCH_BACK,
                          PXA_UI_PROPERTY_BACKGROUND, 0) &&
         pxa_ui_set_event_mask(&transaction, NODE_SEARCH_BACK,
                               PXA_UI_EVENT_MASK_CLICK) &&
         pxa_ui_set_property(&transaction, NODE_SEARCH_BACK,
                             PXA_UI_PROPERTY_ACCESSIBILITY_LABEL,
                             message(PXA_MSG_ACTION_BACK),
                             string_length(message(PXA_MSG_ACTION_BACK))) &&
         pxa_ui_create(&transaction, NODE_SEARCH_BACK_LABEL, NODE_SEARCH_BACK, 0,
                       PXA_UI_NODE_TEXT) &&
         pxa_ui_set_text(&transaction, NODE_SEARCH_BACK_LABEL,
                         ICON_BACK, string_length(ICON_BACK)) &&
         pxa_ui_set_font_role(&transaction, NODE_SEARCH_BACK_LABEL,
                              PXA_UI_FONT_ROLE_ICON) &&
         pxa_ui_set_theme_color(&transaction, NODE_SEARCH_BACK_LABEL,
                                PXA_UI_PROPERTY_FOREGROUND,
                                PXA_UI_THEME_TEXT) &&
         pxa_ui_create(&transaction, NODE_SEARCH_BAR, NODE_HEADER, 0,
                       PXA_UI_NODE_BOX) &&
         pxa_ui_set_u16(&transaction, NODE_SEARCH_BAR, PXA_UI_PROPERTY_GROW,
                        1) &&
         pxa_ui_set_length(&transaction, NODE_SEARCH_BAR,
                           PXA_UI_PROPERTY_HEIGHT, PXA_UI_LENGTH_PX,
                           bar_height) &&
         pxa_ui_set_u8(&transaction, NODE_SEARCH_BAR, PXA_UI_PROPERTY_LAYOUT,
                       PXA_UI_LAYOUT_ROW) &&
         pxa_ui_set_u8(&transaction, NODE_SEARCH_BAR, PXA_UI_PROPERTY_ALIGN,
                       PXA_UI_ALIGN_CENTER) &&
         pxa_ui_set_padding(&transaction, NODE_SEARCH_BAR, compact_ring ? 4 : 12, 0, 6, 0) &&
         pxa_ui_set_dp(&transaction, NODE_SEARCH_BAR, PXA_UI_PROPERTY_GAP, compact_ring ? 2 : 6) &&
         pxa_ui_set_dp(&transaction, NODE_SEARCH_BAR, PXA_UI_PROPERTY_RADIUS,
                       14) &&
         pxa_ui_set_dp(&transaction, NODE_SEARCH_BAR,
                       PXA_UI_PROPERTY_BORDER_WIDTH, 1) &&
         pxa_ui_set_theme_color(&transaction, NODE_SEARCH_BAR,
                                PXA_UI_PROPERTY_BORDER_COLOR,
                                PXA_UI_THEME_BORDER) &&
         pxa_ui_set_theme_color(&transaction, NODE_SEARCH_BAR,
                                PXA_UI_PROPERTY_BACKGROUND,
                                PXA_UI_THEME_SURFACE_CONTAINER_HIGH) &&
         pxa_ui_create_typed(&transaction, NODE_SEARCH_SUBMIT, NODE_SEARCH_BAR, 0,
                             PXA_UI_NODE_CONTROL, PXA_UI_CONTROL_BUTTON) &&
         pxa_ui_set_length(&transaction, NODE_SEARCH_SUBMIT,
                           PXA_UI_PROPERTY_WIDTH, PXA_UI_LENGTH_PX, compact_ring ? 28 : 36) &&
         pxa_ui_set_length(&transaction, NODE_SEARCH_SUBMIT,
                           PXA_UI_PROPERTY_HEIGHT, PXA_UI_LENGTH_PX, bar_height - 2u) &&
         pxa_ui_set_u8(&transaction, NODE_SEARCH_SUBMIT, PXA_UI_PROPERTY_LAYOUT,
                       PXA_UI_LAYOUT_ROW) &&
         pxa_ui_set_u8(&transaction, NODE_SEARCH_SUBMIT, PXA_UI_PROPERTY_JUSTIFY,
                       PXA_UI_ALIGN_CENTER) &&
         pxa_ui_set_u8(&transaction, NODE_SEARCH_SUBMIT, PXA_UI_PROPERTY_ALIGN,
                       PXA_UI_ALIGN_CENTER) &&
         pxa_ui_set_padding(&transaction, NODE_SEARCH_SUBMIT, 0, 0, 0, 0) &&
         pxa_ui_set_dp(&transaction, NODE_SEARCH_SUBMIT,
                       PXA_UI_PROPERTY_BORDER_WIDTH, 0) &&
         pxa_ui_set_rgba(&transaction, NODE_SEARCH_SUBMIT,
                         PXA_UI_PROPERTY_BACKGROUND, 0) &&
         pxa_ui_set_event_mask(&transaction, NODE_SEARCH_SUBMIT,
                               PXA_UI_EVENT_MASK_CLICK) &&
         pxa_ui_set_property(&transaction, NODE_SEARCH_SUBMIT,
                             PXA_UI_PROPERTY_ACCESSIBILITY_LABEL,
                             (const uint8_t *)message(PXA_MSG_ACTION_SEARCH),
                             string_length(message(PXA_MSG_ACTION_SEARCH))) &&
         pxa_ui_create(&transaction, NODE_SEARCH_ICON, NODE_SEARCH_SUBMIT, 0,
                       PXA_UI_NODE_IMAGE) &&
         pxa_ui_set_length(&transaction, NODE_SEARCH_ICON,
                           PXA_UI_PROPERTY_WIDTH, PXA_UI_LENGTH_PX, 20) &&
         pxa_ui_set_length(&transaction, NODE_SEARCH_ICON,
                           PXA_UI_PROPERTY_HEIGHT, PXA_UI_LENGTH_PX, 20) &&
         pxa_ui_set_u8(&transaction, NODE_SEARCH_ICON,
                        PXA_UI_PROPERTY_IMAGE_FIT,
                        PXA_UI_IMAGE_FIT_CONTAIN) &&
         store_search_image_set(&transaction, NODE_SEARCH_ICON) &&
         pxa_ui_set_theme_color(&transaction, NODE_SEARCH_ICON,
                                 PXA_UI_PROPERTY_FOREGROUND,
                                 PXA_UI_THEME_PRIMARY);
    if (!ok) goto failed;
    /* Search field. */
    {
        const char *text = app.draft[0] != '\0'
                               ? app.draft
                               : message(PXA_MSG_SEARCH_PLACEHOLDER);
        uint8_t empty = (uint8_t)(app.draft[0] == '\0');
        (void)text;
        (void)empty;
#if STORE_SEARCH_TEXT_INPUT
        /* The real text input keeps the system input method and text events. */
        ok = pxa_ui_create_typed(&transaction, NODE_SEARCH_FIELD,
                                 NODE_SEARCH_BAR, 0,
                                 PXA_UI_NODE_CONTROL,
                                 PXA_UI_CONTROL_TEXT_INPUT) &&
             pxa_ui_set_u16(&transaction, NODE_SEARCH_FIELD,
                            PXA_UI_PROPERTY_GROW, 1) &&
             pxa_ui_set_length(&transaction, NODE_SEARCH_FIELD,
                               PXA_UI_PROPERTY_HEIGHT, PXA_UI_LENGTH_PX,
                               bar_height - 2u) &&
             pxa_ui_set_padding(&transaction, NODE_SEARCH_FIELD, 2, 4, 2, 4) &&
             pxa_ui_set_dp(&transaction, NODE_SEARCH_FIELD,
                           PXA_UI_PROPERTY_RADIUS, 0) &&
             pxa_ui_set_dp(&transaction, NODE_SEARCH_FIELD,
                           PXA_UI_PROPERTY_BORDER_WIDTH, 0) &&
             pxa_ui_set_rgba(&transaction, NODE_SEARCH_FIELD,
                              PXA_UI_PROPERTY_BACKGROUND, 0) &&
             pxa_ui_set_event_mask(&transaction, NODE_SEARCH_FIELD,
                                   PXA_UI_EVENT_MASK_CLICK |
                                       PXA_UI_EVENT_MASK_TEXT) &&
             pxa_ui_set_u8(&transaction, NODE_SEARCH_FIELD,
                            pxa::ui::protocol::text_single_line, 1) &&
             pxa_ui_set_u32(&transaction, NODE_SEARCH_FIELD,
                             pxa::ui::protocol::text_max_bytes, STORE_MAX_QUERY - 1u) &&
             pxa_ui_set_text(&transaction, NODE_SEARCH_FIELD, app.draft,
                             string_length(app.draft)) &&
             pxa_ui_create(&transaction, NODE_SEARCH_TEXT, NODE_SEARCH_FIELD,
                           0, PXA_UI_NODE_TEXT) &&
             pxa_ui_set_u8(&transaction, NODE_SEARCH_TEXT,
                           PXA_UI_PROPERTY_POSITION, 1) &&
             pxa_ui_set_length(&transaction, NODE_SEARCH_TEXT,
                               PXA_UI_PROPERTY_X, PXA_UI_LENGTH_PX, 2) &&
             pxa_ui_set_length(&transaction, NODE_SEARCH_TEXT,
                               PXA_UI_PROPERTY_Y, PXA_UI_LENGTH_PX,
                               app.width < 340u ? 3u : 9u) &&
             pxa_ui_set_text(&transaction, NODE_SEARCH_TEXT,
                             empty ? message(hint) : "",
                             empty ? pxa_i18n_size(
                                 &app.i18n, hint) : 0) &&
             pxa_ui_set_font_role(&transaction, NODE_SEARCH_TEXT,
                                  PXA_UI_FONT_ROLE_LABEL) &&
             pxa_ui_set_theme_color(&transaction, NODE_SEARCH_TEXT,
                                    PXA_UI_PROPERTY_FOREGROUND,
                                    PXA_UI_THEME_MUTED);
#else
        ok = pxa_ui_create_typed(&transaction, NODE_SEARCH_FIELD,
                                 NODE_SEARCH_BAR, 0,
                                 PXA_UI_NODE_CONTROL,
                                 PXA_UI_CONTROL_BUTTON) &&
             pxa_ui_set_u16(&transaction, NODE_SEARCH_FIELD,
                            PXA_UI_PROPERTY_GROW, 1) &&
             pxa_ui_set_length(&transaction, NODE_SEARCH_FIELD,
                               PXA_UI_PROPERTY_HEIGHT, PXA_UI_LENGTH_PX,
                               bar_height - 2u) &&
             pxa_ui_set_u8(&transaction, NODE_SEARCH_FIELD,
                           PXA_UI_PROPERTY_LAYOUT, PXA_UI_LAYOUT_ROW) &&
             pxa_ui_set_u8(&transaction, NODE_SEARCH_FIELD,
                           PXA_UI_PROPERTY_ALIGN, PXA_UI_ALIGN_CENTER) &&
             pxa_ui_set_padding(&transaction, NODE_SEARCH_FIELD, 2, 4, 2, 4) &&
             pxa_ui_set_dp(&transaction, NODE_SEARCH_FIELD,
                           PXA_UI_PROPERTY_RADIUS, 0) &&
             pxa_ui_set_dp(&transaction, NODE_SEARCH_FIELD,
                           PXA_UI_PROPERTY_BORDER_WIDTH, 0) &&
             pxa_ui_set_rgba(&transaction, NODE_SEARCH_FIELD,
                              PXA_UI_PROPERTY_BACKGROUND, 0) &&
             pxa_ui_set_event_mask(&transaction, NODE_SEARCH_FIELD,
                                   PXA_UI_EVENT_MASK_CLICK) &&
             pxa_ui_create(&transaction, NODE_SEARCH_TEXT, NODE_SEARCH_FIELD, 0,
                           PXA_UI_NODE_TEXT) &&
             pxa_ui_set_u16(&transaction, NODE_SEARCH_TEXT,
                            PXA_UI_PROPERTY_GROW, 1) &&
             pxa_ui_set_text(&transaction, NODE_SEARCH_TEXT, text,
                             string_length(text)) &&
             pxa_ui_set_theme_color(&transaction, NODE_SEARCH_TEXT,
                                    PXA_UI_PROPERTY_FOREGROUND,
                                    empty ? PXA_UI_THEME_MUTED
                                          : PXA_UI_THEME_TEXT);
#endif
    }
    if (!ok || !create_search_clear(&transaction)) goto failed;
#if STORE_SEARCH_TEXT_INPUT
    ok = pxa_ui_create(&transaction, NODE_SEARCH_EMPTY, NODE_ROOT, 0,
                       PXA_UI_NODE_BOX) &&
         pxa_ui_set_length(&transaction, NODE_SEARCH_EMPTY,
                           PXA_UI_PROPERTY_WIDTH, PXA_UI_LENGTH_FILL, 0) &&
         pxa_ui_set_u8(&transaction, NODE_SEARCH_EMPTY,
                       PXA_UI_PROPERTY_VISIBLE,
                       (uint8_t)(app.draft[0] == '\0')) &&
         pxa_ui_set_u16(&transaction, NODE_SEARCH_EMPTY, PXA_UI_PROPERTY_GROW,
                        1) &&
         pxa_ui_set_u8(&transaction, NODE_SEARCH_EMPTY, PXA_UI_PROPERTY_LAYOUT,
                       PXA_UI_LAYOUT_COLUMN) &&
         pxa_ui_set_u8(&transaction, NODE_SEARCH_EMPTY, PXA_UI_PROPERTY_JUSTIFY,
                       PXA_UI_ALIGN_CENTER) &&
         pxa_ui_set_u8(&transaction, NODE_SEARCH_EMPTY, PXA_UI_PROPERTY_ALIGN,
                       PXA_UI_ALIGN_CENTER) &&
         pxa_ui_set_dp(&transaction, NODE_SEARCH_EMPTY, PXA_UI_PROPERTY_GAP,
                       10) &&
         pxa_ui_create(&transaction, NODE_SEARCH_EMPTY_ICON,
                       NODE_SEARCH_EMPTY, 0, PXA_UI_NODE_IMAGE) &&
         pxa_ui_set_length(&transaction, NODE_SEARCH_EMPTY_ICON,
                           PXA_UI_PROPERTY_WIDTH, PXA_UI_LENGTH_PX, 36) &&
         pxa_ui_set_length(&transaction, NODE_SEARCH_EMPTY_ICON,
                           PXA_UI_PROPERTY_HEIGHT, PXA_UI_LENGTH_PX, 36) &&
         store_search_image_set(&transaction, NODE_SEARCH_EMPTY_ICON) &&
         pxa_ui_set_theme_color(&transaction, NODE_SEARCH_EMPTY_ICON,
                                 PXA_UI_PROPERTY_FOREGROUND,
                                 PXA_UI_THEME_PRIMARY) &&
         pxa_ui_create(&transaction, NODE_SEARCH_EMPTY_TEXT,
                       NODE_SEARCH_EMPTY, 0, PXA_UI_NODE_TEXT) &&
         pxa_ui_set_text(&transaction, NODE_SEARCH_EMPTY_TEXT,
                         message(PXA_MSG_SEARCH_PLACEHOLDER),
                         pxa_i18n_size(&app.i18n,
                                       PXA_MSG_SEARCH_PLACEHOLDER)) &&
         pxa_ui_set_font_role(&transaction, NODE_SEARCH_EMPTY_TEXT,
                              PXA_UI_FONT_ROLE_LABEL) &&
         pxa_ui_set_theme_color(&transaction, NODE_SEARCH_EMPTY_TEXT,
                                PXA_UI_PROPERTY_FOREGROUND,
                                PXA_UI_THEME_MUTED);
    if (!ok) goto failed;
#endif
#if !STORE_SEARCH_TEXT_INPUT
    ok = pxa_ui_create(&transaction, NODE_SEARCH_KEYBOARD, NODE_ROOT, 0,
                       PXA_UI_NODE_BOX) &&
         pxa_ui_set_length(&transaction, NODE_SEARCH_KEYBOARD,
                           PXA_UI_PROPERTY_WIDTH, PXA_UI_LENGTH_FILL, 0) &&
         pxa_ui_set_u16(&transaction, NODE_SEARCH_KEYBOARD,
                        PXA_UI_PROPERTY_GROW, 1) &&
         pxa_ui_set_u8(&transaction, NODE_SEARCH_KEYBOARD,
                       PXA_UI_PROPERTY_LAYOUT, PXA_UI_LAYOUT_COLUMN) &&
         pxa_ui_set_padding(&transaction, NODE_SEARCH_KEYBOARD, m->list_pad_h, 4,
                       m->list_pad_h, 8) &&
         pxa_ui_set_dp(&transaction, NODE_SEARCH_KEYBOARD, PXA_UI_PROPERTY_GAP,
                       m->key_gap);
    for (row = 0; ok && row < 4u; ++row) {
        uint32_t row_node = NODE_SEARCH_ROW_BASE + row;
        uint8_t column;
        ok = pxa_ui_create(&transaction, row_node, NODE_SEARCH_KEYBOARD, 0,
                           PXA_UI_NODE_BOX) &&
             pxa_ui_set_length(&transaction, row_node, PXA_UI_PROPERTY_WIDTH,
                               PXA_UI_LENGTH_FILL, 0) &&
             pxa_ui_set_length(&transaction, row_node, PXA_UI_PROPERTY_HEIGHT,
                               PXA_UI_LENGTH_PX, 0) &&
             pxa_ui_set_u16(&transaction, row_node, PXA_UI_PROPERTY_GROW, 1) &&
             pxa_ui_set_u8(&transaction, row_node, PXA_UI_PROPERTY_LAYOUT,
                           PXA_UI_LAYOUT_ROW) &&
             pxa_ui_set_dp(&transaction, row_node, PXA_UI_PROPERTY_GAP,
                       m->key_gap);
        for (column = 0; ok && column < 7u; ++column) {
            uint8_t key = (uint8_t)(row * 7u + column);
            if (key == 27u && column != 6u) {
                /* only the last cell of the last row holds the search key */
                ok = pxa_ui_create(&transaction, NODE_KEY_BASE +
                                   (uint32_t)key * NODE_KEY_STRIDE, row_node, 0,
                                   PXA_UI_NODE_BOX) &&
                     pxa_ui_set_u16(&transaction, NODE_KEY_BASE +
                                    (uint32_t)key * NODE_KEY_STRIDE,
                                    PXA_UI_PROPERTY_GROW, 1);
                continue;
            }
            ok = create_key(&transaction, row_node, key);
        }
    }
#endif /* !STORE_SEARCH_TEXT_INPUT */
    if (!ok || !pxa_ui_transaction_commit(&transaction)) {
failed:
        store_trace("search build ok", ok ? 1u : 0u);
        if (transaction.active) (void)pxa_ui_transaction_cancel(&transaction);
        return 0;
    }
    app.generation = next;
    return 1;
}

#if STORE_SEARCH_TEXT_INPUT
static int sync_search_decoration(uint8_t update_field) {
    pxa_ui_transaction_t transaction = {0};
    uint32_t next = app.generation + 1u;
    uint8_t empty = (uint8_t)(app.draft[0] == '\0');
    const char *hint = message(round_layout() && app.width < 340u ? PXA_MSG_ACTION_SEARCH : PXA_MSG_SEARCH_PLACEHOLDER);
    if (app.screen != STORE_SCREEN_SEARCH || next == 0 ||
        !pxa_ui_transaction_begin(&transaction, next,
                                  PXA_UI_TRANSACTION_PATCH, app.packet,
                                  sizeof(app.packet)))
        return 0;
    if ((update_field && !pxa_ui_set_text(&transaction, NODE_SEARCH_FIELD,
                                          app.draft, string_length(app.draft))) ||
        !pxa_ui_set_text(&transaction, NODE_SEARCH_TEXT,
                         empty ? hint : "",
                         empty ? string_length(hint) : 0) ||
        !pxa_ui_set_u8(&transaction, NODE_SEARCH_CLEAR,
                        PXA_UI_PROPERTY_VISIBLE, !empty) ||
        !pxa_ui_set_u8(&transaction, NODE_SEARCH_EMPTY,
                        PXA_UI_PROPERTY_VISIBLE, empty) ||
        !pxa_ui_transaction_commit(&transaction)) {
        if (transaction.active) (void)pxa_ui_transaction_cancel(&transaction);
        return 0;
    }
    app.generation = next;
    return 1;
}

/* Copies the text the system input method reported into the draft query. */
static void adopt_field_text(const char *text, size_t length) {
    size_t copy = length < sizeof(app.draft) ? length : sizeof(app.draft) - 1u;
    while (copy < length && copy && (static_cast<uint8_t>(text[copy]) & 0xc0u) == 0x80u) --copy;
    std::memcpy(app.draft, text, copy);
    app.draft[copy] = '\0';
}
#endif

static int patch_search_images(void) {
    pxa_ui_transaction_t transaction{};
    const auto next = app.generation + 1u;
    if (!next || !pxa_ui_transaction_begin(&transaction, next,
            PXA_UI_TRANSACTION_PATCH, app.packet, sizeof(app.packet))) return 0;
    const bool ok = app.screen == STORE_SCREEN_CATALOG ?
        store_search_image_set(&transaction, NODE_SEARCH_BUTTON_LABEL) :
        store_search_image_set(&transaction, NODE_SEARCH_ICON) &&
            (!STORE_SEARCH_TEXT_INPUT ||
                store_search_image_set(&transaction, NODE_SEARCH_EMPTY_ICON));
    if (!ok || !pxa_ui_transaction_commit(&transaction)) {
        if (transaction.active) (void)pxa_ui_transaction_cancel(&transaction);
        return 0;
    }
    app.generation = next;
    return 1;
}

static int render(void) {
    sync_media();
    account.target((app.screen == STORE_SCREEN_DETAIL && app.detail_ready) ||
                   account_return_detail ? &app.detail : nullptr, account_now());
    account.changed = false;
    if (app.screen == STORE_SCREEN_ACCOUNT) return render_account();
    if (app.screen == STORE_SCREEN_SEARCH) return render_search();
    if (app.screen == STORE_SCREEN_DETAIL) return render_detail();
    if (app.screen == STORE_SCREEN_VIEWER) return render_viewer();
    if (app.screen == STORE_SCREEN_INSTALLED || app.screen == STORE_SCREEN_DOWNLOADS)
        return render_library();
    if (app.screen == STORE_SCREEN_SUCCESS) return render_success();
    return render_catalog();
}

/* ------------------------------------------------------------------ */
/* Catalog requests                                                   */
/* ------------------------------------------------------------------ */

#define STORE_DRAG_DELTA 6

/* LVGL scrolls a newly focused card into view after the surface layout, which
 * would leave the list scrolled on entry. Re-apply the tracked offset with a
 * patch transaction so the commit's scroll restore wins. */
static int restore_scroll(uint32_t node, int32_t offset) {
    pxa_ui_transaction_t transaction = {0};
    uint32_t next = app.generation + 1u;
    int ok;
    if (next == 0 ||
        !pxa_ui_transaction_begin_target(&transaction, next, next,
                                         PXA_UI_PRIMARY_SURFACE, 0,
                                         PXA_UI_TRANSACTION_PATCH, app.packet,
                                         sizeof(app.packet)))
        return 0;
    ok = pxa_ui_set_dp(&transaction, node, PXA_UI_PROPERTY_SCROLL_POSITION,
                       offset);
    if (!ok || !pxa_ui_transaction_commit(&transaction)) {
        if (transaction.active) (void)pxa_ui_transaction_cancel(&transaction);
        return 0;
    }
    app.generation = next;
    return 1;
}

static int close_viewer(void) {
    app.viewer_gesture.cancel();
    app.viewer_contacts = {};
    app.screen = STORE_SCREEN_DETAIL;
    return render() && restore_scroll(NODE_DETAIL_SCROLL, app.detail_scroll);
}

static int viewer_page(int delta) {
    const int selected = int(app.screenshot) + delta;
    if (selected < 0 || selected >= app.gallery.count) return 1;
    app.screenshot = uint8_t(selected);
    app.viewer = {};
    app.viewer_contacts = {};
    app.viewer_gesture.cancel();
    return render();
}

static store::ViewerTransform viewer_transform(store::ViewerTransform start,
    unsigned zoom, int from_x, int from_y, int to_x, int to_y) {
    const auto fit = viewer_geometry(100);
    const auto before = viewer_geometry(start.zoom);
    const auto after = viewer_geometry(zoom);
    const int x = store::ViewerTransform::limit(start.x, before.image_width, fit.canvas_width);
    const int y = store::ViewerTransform::limit(start.y, before.image_height, fit.canvas_height);
    return {zoom,
        store::ViewerTransform::anchor(x, before.image_width, after.image_width, from_x, to_x, fit.canvas_width),
        store::ViewerTransform::anchor(y, before.image_height, after.image_height, from_y, to_y, fit.canvas_height)};
}

static int viewer_apply(store::ViewerTransform next, uint64_t timestamp, bool force) {
    if (next.zoom == app.viewer.zoom && next.x == app.viewer.x && next.y == app.viewer.y)
        return 1;
    if (!force && timestamp >= app.viewer_frame_us && timestamp - app.viewer_frame_us < 32000)
        return 1;
    app.viewer = next;
    app.viewer_frame_us = timestamp;
    return patch_viewer_transform();
}

static int viewer_set_zoom(unsigned zoom) {
    const auto fit = viewer_geometry(100);
    const int x = fit.canvas_width / 2, y = fit.canvas_height / 2;
    return viewer_apply(viewer_transform(app.viewer, zoom, x, y, x, y), 0, true);
}

static int viewer_pointer(const pxa_ui_pointer_data_t &pointer) {
    auto &contacts = app.viewer_contacts;
    auto &gesture = app.viewer_gesture;
    // The event is relative to the viewport border; the image is relative to its padded content.
    const store::ViewerContacts::Point sample{
        std::clamp(pointer.x, -32768, 32767) - metrics()->list_pad_h,
        std::clamp(pointer.y, -32768, 32767), pointer.pointer_id};
    if (pointer.phase == PXA_POINTER_DOWN) {
        if (contacts.add(sample, app.viewer)) {
            if (contacts.count == 1) {
                app.viewer_frame_us = 0;
                contacts.start = app.viewer;
                contacts.initial_x = sample.x;
                contacts.initial_y = sample.y;
                gesture.begin(sample.x, sample.y);
            } else {
                gesture.cancel();
            }
        }
        return 1;
    }
    auto *point = contacts.find(sample.id);
    if (!point) return 1;
    if (pointer.phase != PXA_POINTER_MOVE && pointer.phase != PXA_POINTER_UP) {
        contacts.remove(sample.id);
        gesture.cancel();
        if (contacts.count) {
            contacts.start = app.viewer;
            contacts.initial_x = contacts.points[0].x;
            contacts.initial_y = contacts.points[0].y;
        }
        return 1;
    }
    *point = sample;
    const bool released = pointer.phase == PXA_POINTER_UP;
    int ok = 1;
    if (contacts.count == 2 && app.bound_screenshot) {
        ok = viewer_apply(viewer_transform(contacts.start, contacts.zoom(),
            contacts.initial_x, contacts.initial_y, contacts.center_x(), contacts.center_y()),
            pointer.timestamp_us, released);
    } else if (contacts.count == 1) {
        if (!contacts.combined) gesture.move(sample.x, sample.y);
        if (app.viewer.zoom > 100 && (gesture.moved || contacts.combined)) {
            ok = viewer_apply(viewer_transform(contacts.start, contacts.start.zoom,
                contacts.initial_x, contacts.initial_y, sample.x, sample.y),
                pointer.timestamp_us, released);
        }
    }
    if (!released) return ok;
    const bool combined = contacts.combined;
    contacts.remove(sample.id);
    if (combined) {
        if (contacts.count) {
            contacts.start = app.viewer;
            contacts.initial_x = contacts.points[0].x;
            contacts.initial_y = contacts.points[0].y;
        }
        return ok;
    }
    const auto action = gesture.end(sample.x, sample.y, pointer.timestamp_us,
                                    app.viewer.zoom == 100 ? 1u : 2u);
    if (action == store::ViewerAction::next || action == store::ViewerAction::previous)
        return viewer_page(action == store::ViewerAction::next ? 1 : -1);
    if (action == store::ViewerAction::zoom && app.bound_screenshot)
        return viewer_set_zoom(app.viewer.zoom == 100 ? 200 : 100);
    if (!gesture.moved && app.gallery.count &&
        store::media_failed(app.gallery.screenshots[app.screenshot].url, true)) {
        store::media_retry();
        return patch_media();
    }
    return ok;
}

static int restart_catalog(const char *query);

static int restart_pending_catalog(void) {
    app.pending_restart = 0;
    return restart_catalog(app.query);
}

static int fail_request(uint8_t error) {
    store_trace("catalog failure", error);

    if (app.client.body_handle != 0)
        (void)store_client_close_body(&app.client);
    app.state = STORE_FAILED;
    app.error = error;
    app.busy = 0;
    app.transport_retry_at = 0;
    if (app.pending_restart)
        return restart_pending_catalog();
    toast_current_error();
    if (app.screen == STORE_SCREEN_CATALOG && app.catalog.count) return patch_catalog_status();
    return app.screen == STORE_SCREEN_SEARCH || render();
}

static int ensure_body_capacity(void) {
    if (app.body_limit == 0) app.body_limit = 4096u;
    if (app.body_capacity >= app.body_limit) return 1;
    auto *buffer = static_cast<uint8_t *>(std::realloc(app.body, app.body_limit));
    if (!buffer) return 0;
    app.body = buffer;
    app.body_capacity = app.body_limit;
    return 1;
}

static int retry_larger_body(void) {
    if (app.body_limit >= PXA_NET_MAX_RESPONSE_BODY_BYTES) return 0;
    if (app.client.body_handle != 0)
        (void)store_client_close_body(&app.client);
    app.body_limit *= 2u;
    if (app.body_limit > PXA_NET_MAX_RESPONSE_BODY_BYTES)
        app.body_limit = PXA_NET_MAX_RESPONSE_BODY_BYTES;
    if (!ensure_body_capacity()) return 0;
    return store_client_fetch(&app.client, app.pending_request, app.url,
                              string_length(app.url), app.body_limit,
                              app.packet, sizeof(app.packet));
}

static int retry_json_transport(void) {
    static constexpr uint16_t delays[] = {300, 850};
    if (app.transport_retries >= std::size(delays) || app.pending_restart ||
        is_update_token(app.pending_request))
        return 0;
    if (app.client.body_handle != 0)
        (void)store_client_close_body(&app.client);
    app.transport_retry_at = account_now() + delays[app.transport_retries++];
    return 1;
}

static int submit_json(void) {
    const auto status = store_client_fetch_status(&app.client, app.pending_request, app.url,
        string_length(app.url), app.body_limit, app.packet, sizeof(app.packet));
    return status == PXA_STATUS_OK ||
           (store_retryable_network(status) && retry_json_transport());
}

static int start_catalog_fetch(void) {
    store_trace("catalog fetch cursor", (uint32_t)app.request_cursor);
    app.busy = 1;
    app.state = STORE_LOADING;
    app.pending_request = STORE_REQUEST_CATALOG;
    app.pending_restart = 0;
    app.transport_retries = 0;
    static const char *const sorts[] = {"featured", "updated", "downloads", "name"};
    if (!store_client_build_catalog_url(app.url, sizeof(app.url),
                                        app.profile,
                                        app.device_id, app.request_cursor,
                                        app.query, selected_kind_value(),
                                        selected_category_value(), sorts[app.sort_index],
                                        catalog_page_size()))
        return 0;
    // Include taxonomy and UTF-8 summaries when budgeting the first page;
    // avoid fetching the same page twice merely to discover its byte size.
    const uint32_t estimate = uint32_t(catalog_page_size()) * 1536u + 2048u;
    if (!app.body_limit) app.body_limit = 4096;
    while (app.body_limit < estimate && app.body_limit < PXA_NET_MAX_RESPONSE_BODY_BYTES)
        app.body_limit *= 2;
    if (!ensure_body_capacity()) return 0;
    return submit_json();
}

/* Fetches the full metadata for one catalog entry. The compact catalog page
 * omits compatibility detail, so the detail screen requests it separately. */
static int start_detail_fetch(void) {
    const store_app_t *item = detail_item();
    store_trace("detail fetch index", app.selected);
    app.detail_target = app.detail_revision;
    app.detail_ready = 0;
    app.detail_seen_at = 0;
    app.detail_state = STORE_LOADING;
    if (!app.client.has_network_permission) {
        app.detail_state = STORE_FAILED;
        return 0;
    }
    if (!item_identity(item,app.expected_detail_identity) ||
        !store_client_build_variant_url(app.url, sizeof(app.url), app.profile, item->app_id,
                                    item->lineage_root_key_id,app.device_id, app.preferred_format))
        return 0;
    app.pending_request = STORE_REQUEST_DETAIL;
    app.transport_retries = 0;
    if (!ensure_body_capacity()) return 0;
    if (!submit_json()) return 0;
    app.busy = 1;
    return 1;
}

static void stop_update_check() {
    if (app.update_scan != UpdateScan::running) return;
    if (app.client.body_handle) (void)store_client_close_body(&app.client);
    else if (is_update_token(app.pending_request)) (void)pxa_cancel(app.pending_request);
    app.pending_request = 0;
    app.busy = 0;
    app.update_scan = UpdateScan::stopped;
}

static int patch_update_status() {
    char feedback[112];
    update_status_text(feedback, sizeof(feedback));
    pxa_ui_transaction_t tx{};
    const uint32_t next = app.generation + 1u;
    if (!pxa_ui_transaction_begin(&tx, next, PXA_UI_TRANSACTION_PATCH,
            app.packet, sizeof(app.packet))) return 0;
    if (!pxa_ui_set_text(&tx, NODE_LIBRARY_STATUS, feedback, string_length(feedback)) ||
        !pxa_ui_transaction_commit(&tx)) {
        if (tx.active) (void)pxa_ui_transaction_cancel(&tx);
        return 0;
    }
    app.generation = next;
    return 1;
}

static int next_update_check(bool first = false) {
    while (app.update_index < app.installed_count) {
        const auto &installed = app.installed[app.update_index];
        char root[65] = {};
        const uint64_t token = update_token_base | ++app.update_serial;
        if (pxa_store_identity_valid(installed.identity)) {
            memcpy(root, installed.identity, 64);
            if (store_client_build_identity_url(app.url, sizeof(app.url), app.profile,
                    installed.app_id, root, app.device_id, true) && ensure_body_capacity() &&
                store_client_fetch(&app.client, token, app.url, string_length(app.url),
                    app.body_limit, app.packet, sizeof(app.packet))) {
                app.pending_request = token;
                app.busy = 1;
                return first ? render_library() : patch_update_status();
            }
        }
        ++app.update_failed;
        ++app.update_index;
    }
    app.update_scan = UpdateScan::complete;
    app.busy = 0;
    app.pending_request = 0;
    return render_library();
}

static int skip_update_check(bool failed) {
    if (app.client.body_handle && !store_client_close_body(&app.client)) failed = true;
    if (failed) ++app.update_failed;
    else app.update_results[app.update_index] = UpdateResult::current;
    ++app.update_index;
    return next_update_check();
}

static int finish_update_check(bool failed) {
    if (app.client.body_handle && !store_client_close_body(&app.client)) failed = true;
    const auto &installed = app.installed[app.update_index];
    store_version_t version{};
    char identity[130];
    if (failed ||
        ((app.client.response_flags & PXA_NET_BODY_LENGTH_KNOWN) &&
         app.client.response_length != app.client.response_size) ||
        !store_json_parse_version(app.body, app.client.response_size, &version) ||
        !item_identity(&version, identity) || !text_equal(identity, installed.identity))
        return skip_update_check(true);
    const bool available = newer_release(&version, installed);
    app.update_results[app.update_index++] = available ? UpdateResult::available : UpdateResult::current;
    if (available) ++app.update_found;
    return next_update_check();
}

/* Queues the permission, identity and catalog steps in order. A send failure
 * means the Host has no such service, which the SDK helper reports only as
 * failure. */
/* Queues the next step of the catalog sequence: device permission, device
 * identity, network permission, then the catalog request itself. Result
 * handlers call this to continue, so it must not check app.busy. */
static int advance_catalog_request(void) {
    if (!app.installer_ready && !app.installer_pending) {
        app.installer_pending =
            pxa_store_request_capabilities(STORE_REQUEST_CAPABILITIES) == PXA_STATUS_OK;
        app.installer_ready = !app.installer_pending;
    }
    if (!app.runtime_ready && !app.runtime_pending) {
        if (pxa_device_request_runtime_info(
                STORE_REQUEST_RUNTIME_INFO) != PXA_STATUS_OK) {
            (void)fail_request(STORE_ERROR_UNSUPPORTED);
            return 0;
        }
        app.runtime_pending = true;
    }
    // Runtime discovery and installer capabilities are independent requests.
    // Profile selection still depends on both, including on older Hosts.
    if (!app.installer_ready || !app.runtime_ready) return 1;
    if (!app.profile_ready) {
        const auto &info = app.runtime_info;
        if (info.status == PXA_STATUS_OK)
            (void)store_client_profile_for_device(app.profile, sizeof(app.profile),
                info.target, info.architecture, info.engine, info.formats, app.installer_features);
        app.profile_ready = 1;
    }
    if (app.profile[0] == '\0') {
        (void)fail_request(STORE_ERROR_UNSUPPORTED);
        return 0;
    }
    if (!app.client.device_permission_resolved) {
        store_trace("acquire device permission", 1);
        if (!store_client_acquire_device_permission(
                app.packet, sizeof(app.packet))) {
            (void)fail_request(STORE_ERROR_UNSUPPORTED);
            return 0;
        }
        return 1;
    }
    if (!app.client.has_mac) {
        store_trace("fetch device mac", 1);
        if (!store_client_fetch_mac(&app.client)) {
            (void)fail_request(STORE_ERROR_UNSUPPORTED);
            return 0;
        }
        return 1;
    }
    if (!app.client.has_network_permission) {
        store_trace("acquire network permission", 1);
        if (!store_client_acquire_network_permission(
                app.packet, sizeof(app.packet))) {
            (void)fail_request(STORE_ERROR_UNSUPPORTED);
            return 0;
        }
        return 1;
    }
    if (!start_catalog_fetch()) {
        (void)fail_request(STORE_ERROR_UNSUPPORTED);
        return 0;
    }
    return 1;
}

static int start_catalog_request(void) {
    if (app.busy) {
        /* Do not drop the request: replay it when the running one finishes. */
        app.pending_restart = 1;
        return 1;
    }
    app.busy = 1;
    app.state = STORE_LOADING;
    app.error = STORE_ERROR_NONE;
    return advance_catalog_request();
}

/* Drops the last UTF-8 codepoint from the draft query. */
static void draft_backspace(void) {
    size_t length = string_length(app.draft);
    if (length == 0) return;
    --length;
    while (length > 0 && ((uint8_t)app.draft[length] & 0xc0u) == 0x80u) --length;
    app.draft[length] = '\0';
}

static int open_search(void) {
    copy_text(app.draft, sizeof(app.draft), app.query);
    app.screen = STORE_SCREEN_SEARCH;
    return render();
}

static int leave_detail() {
    app.screen = app.update_detail_target ? STORE_SCREEN_INSTALLED : STORE_SCREEN_CATALOG;
    app.install_feedback = 0;
    app.install_refresh = 0;
    app.detail_ready = 0;
    app.detail_state = STORE_IDLE;
    app.update_detail_target = 0;
    ++app.detail_revision;
    return render();
}

static int show_search_results(const char *query) {
    app.screen = STORE_SCREEN_CATALOG;
    if (!text_equal(app.query, query) && !restart_catalog(query)) return 0;
    return render();
}

static int select_kind(uint8_t chip_index) {
    app.kind_index = chip_index;
    if (chip_index != 0u && chip_index <= app.taxonomy.kind_count)
        app.catalog_kind = (uint8_t)text_equal(
            app.taxonomy.kinds[chip_index - 1u].value, "game");
    app.category_entry = -1;
    app.list_scroll = 0;
    return restart_catalog(app.query);
}

static int select_category(int16_t entry) {
    app.category_entry = entry;
    app.filters_expanded = 0;
    app.list_scroll = 0;
    return restart_catalog(app.query);
}

static int restart_catalog(const char *query) {
    copy_text(app.query, sizeof(app.query), query == NULL ? "" : query);
    app.state = STORE_LOADING;
    app.error = STORE_ERROR_NONE;
    app.catalog.head = 0;
    app.catalog_first = 0;
    app.catalog.count = 0;
    app.catalog.dropped = 0;
    app.catalog.has_more = 0;
    app.catalog.next_cursor = 0;
    app.request_cursor = 0;
    app.auto_load_mark = 0;
    app.chain = 0;
    app.selected = 0;
    app.install_feedback = 0;
    app.uninstall_feedback = 0;
    app.install_refresh = 0;
    app.list_scroll = 0;
    app.detail_scroll = 0;
    return start_catalog_request();
}

static int continue_body(void);
static int fail_detail(uint8_t error);

/* A page that does not fill the list leaves it barely scrollable, which would
 * stall the incremental loading that the scroll offset drives. Keep fetching
 * while the content is shorter than the viewport plus one card. */
static int catalog_needs_fill(void) {
    const store_metrics_t *m = metrics();
    if (!app.catalog.has_more) return 0;
    if (app.catalog.count == app.fill_count) return 0;
    return catalog_content_height() <
           catalog_view_height() + (int32_t)(m->card_height + m->list_gap);
}

static int finish_catalog_body(void) {
    uint8_t before = app.catalog.count;
    uint8_t moved;
    uint8_t window_shifted;

    if (app.client.body_handle != 0 &&
        !store_client_close_body(&app.client))
        return fail_request(STORE_ERROR_FAILED);
    // New search/filter selections have already cleared the visible catalog.
    // Discard the previous page before it can change the new window or taxonomy.
    if (app.pending_restart) {
        app.busy = 0;
        return restart_pending_catalog();
    }
    if ((app.client.response_flags & PXA_NET_BODY_LENGTH_KNOWN) != 0 &&
        app.client.response_length != app.client.response_size)
        return retry_json_transport() || fail_request(STORE_ERROR_PROTOCOL);
    app.catalog.has_more = 0;
    if (!store_json_parse_catalog(app.body, app.client.response_size,
                                  &app.catalog, &app.taxonomy))
        return fail_request(STORE_ERROR_PROTOCOL);
    window_shifted = app.catalog.dropped;
    moved = (uint8_t)(app.catalog.count != before || window_shifted);
    if (app.kind_index > app.taxonomy.kind_count)
        app.kind_index = kind_entry_for(app.catalog_kind ? "game" :
                                        PXA_STORE_DEFAULT_KIND);
    if (app.category_entry >= (int16_t)app.taxonomy.category_count)
        app.category_entry = -1;
    app.request_cursor = app.catalog.next_cursor;
    if (window_shifted) {
        /* Eviction can displace several cards in a page. Preserve the row offset. */
        store_metrics_t metrics_value = *metrics();
        int32_t removed = ((window_shifted + catalog_columns() - 1) / catalog_columns()) *
            (metrics_value.card_height + metrics_value.list_gap);
        app.list_scroll -= removed;
        if (app.list_scroll < 0) app.list_scroll = 0;
        app.catalog_first += window_shifted;
        if (window_shifted < before)
            std::memmove(app.bound_icons, app.bound_icons + window_shifted,
                (before - window_shifted) * sizeof(app.bound_icons[0]));
        app.catalog.dropped = 0;
    }
    app.busy = 0;
    if (!moved && app.catalog.has_more &&
        app.chain < STORE_MAX_CHAIN) {
        ++app.chain;
        app.state = STORE_READY;
        if (app.screen != STORE_SCREEN_SEARCH && !render()) return 0;
        if (!start_catalog_fetch()) return fail_request(STORE_ERROR_UNSUPPORTED);
        return app.screen != STORE_SCREEN_CATALOG || patch_catalog_status();
    }
    app.state = STORE_READY;
    if (moved) app.auto_load_mark = -1;
    ensure_window_snapshot();
    if (app.screen == STORE_SCREEN_CATALOG && before != 0u) {
        if ((window_shifted > before || !append_catalog_page(before - window_shifted, window_shifted)) &&
            !render_catalog_list()) return 0;
    } else if (app.screen != STORE_SCREEN_SEARCH && !render()) return 0;
    if (app.screen == STORE_SCREEN_CATALOG && !app.catalog_media_at) {
        if (store::media_changed() && !patch_media()) return 0;
    }
    if (app.screen == STORE_SCREEN_DETAIL && app.detail_state == STORE_IDLE) {
        if (!start_detail_fetch()) return fail_detail(STORE_ERROR_UNAVAILABLE);
        return render();
    }
    if (app.screen == STORE_SCREEN_CATALOG && catalog_needs_fill()) {
        app.fill_count = app.catalog.count;
        app.request_cursor = app.catalog.next_cursor;
        app.chain = 0;
        if (!start_catalog_fetch()) return fail_request(STORE_ERROR_UNSUPPORTED);
        return patch_catalog_status();
    }
    return 1;
}

// Navigation stays responsive while a JSON response is in flight. A late
// detail belongs to its selection revision, never to a reused ring index.
static bool detail_request_stale() {
    return app.detail_target != app.detail_revision || app.pending_restart;
}
static int resume_detail_navigation() {
    app.busy = 0;
    if (app.pending_restart) {
        return restart_pending_catalog();
    } else if (app.screen == STORE_SCREEN_DETAIL && !app.detail_ready) {
        app.detail_state = STORE_IDLE;
        if (!start_detail_fetch()) return fail_detail(STORE_ERROR_UNAVAILABLE);
        return render();
    }
    return 1;
}

static int fail_detail(uint8_t error) {
    store_trace("detail failure", error);

    if (app.client.body_handle != 0)
        (void)store_client_close_body(&app.client);
    app.busy = 0;
    app.transport_retry_at = 0;
    if (app.install_refresh) {
        app.install_refresh = 0;
        app.install_feedback = 3;
    }
    if (detail_request_stale()) return resume_detail_navigation();
    app.detail_state = STORE_FAILED;
    app.detail_ready = 0;
    app.error = error;
    toast_current_error();
    return render();
}

static int32_t submit_install_candidate(void) {
    static constexpr uint16_t delays[] = {250, 500, 1000, 1500};
    const auto filename = app.install_candidate.filename;
    const bool local_file = filename[0] != '\0';
    const int32_t status = local_file ? pxa_store_send_status(
                           PXA_STORE_INSTALL_FILE_REQUEST, STORE_REQUEST_INSTALL,
                           reinterpret_cast<const uint8_t *>(filename), 19u,
                           app.packet, sizeof(app.packet)) :
                           pxa_store_install_identity_status(STORE_REQUEST_INSTALL,
                           app.install_candidate.identity,
                           app.install_candidate.ticket, app.install_candidate.sha256,
                           app.install_candidate.size, app.packet, sizeof(app.packet));
    if (status == PXA_STATUS_BUSY && app.install_retries < std::size(delays)) {
        app.install_retry_at = account_now() + delays[app.install_retries++];
        return PXA_STATUS_OK;
    }
    if (status == PXA_STATUS_OK && local_file) {
        app.file_install_active = true;
    } else if (status == PXA_STATUS_OK) {
        app.downloading = 1u;
        app.downloaded_bytes = 0u;
        app.download_total = 0u;
        app.download_started = 0u;
        app.download_paint_at = 0;
        app.download_painted_at = 0;
    }
    else {
        char text[96];
        std::snprintf(text, sizeof(text), "store: install request rejected status=%ld",
                      (long)status);
        (void)pxa_log_write(3, text);
    }
    return status;
}

static int32_t send_package_request(void) {
    const store_app_t *item = detail_item();
    if (!app.detail_ready) return PXA_STATUS_BAD_STATE;
    if (item->size == 0 || item->sha256[0] == '\0' ||
        !store_client_build_download_url(app.url, sizeof(app.url),
                                         item->download_ticket_url))
        return PXA_STATUS_PROTOCOL_ERROR;
    if(!item_identity(item,app.install_candidate.identity))return PXA_STATUS_PROTOCOL_ERROR;
    app.install_candidate.filename[0] = '\0';
    app.install_retries = 0;
    copy_text(app.install_candidate.ticket,sizeof(app.install_candidate.ticket),item->download_ticket_url);
    copy_text(app.install_candidate.sha256,sizeof(app.install_candidate.sha256),item->sha256);
    app.install_candidate.size=item->size;
    if(item->publisher_binding[0]) {
        uint8_t binding[396];size_t bytes=store_binding_decode(item->publisher_binding,binding);
        if(!bytes || !store_binding_matches(binding,bytes,app.install_candidate.identity))return PXA_STATUS_PROTOCOL_ERROR;
        int32_t status=pxa_store_register_namespace_status(STORE_REQUEST_NAMESPACE,binding,bytes,app.packet,sizeof(app.packet));
        if(status==PXA_STATUS_OK){app.namespace_waiting=1;return status;}
        // A display binding is optional when this Host has no issuer policy.
        // The installer still validates the full signed application identity.
        if(status==PXA_STATUS_UNAVAILABLE || status==PXA_STATUS_UNSUPPORTED)
            return submit_install_candidate();
        return status;
    }
    return submit_install_candidate();
}

static bool same_detail_release(const store_app_t &left, const store_app_t &right) {
    return text_equal(left.app_id, right.app_id) &&
           text_equal(left.lineage_root_key_id, right.lineage_root_key_id) &&
           text_equal(left.version, right.version) &&
           (!left.sha256[0] || !right.sha256[0] || text_equal(left.sha256, right.sha256));
}

static bool restore_recent_detail() {
    const auto now = account_now();
    for (auto &snapshot : app.recent_details) {
        if (!snapshot.seen_at || now - snapshot.seen_at >= 60000 ||
            !same_detail_release(app.detail, snapshot.item)) continue;
        app.detail = snapshot.item;
        app.gallery = snapshot.gallery;
        app.detail_seen_at = snapshot.seen_at;
        app.detail_ready = 1;
        app.detail_state = STORE_READY;
        return true;
    }
    return false;
}

static void remember_detail() {
    if (app.preferred_format != STORE_FORMAT_AUTO) return;
    auto *slot = &app.recent_details[0];
    for (auto &snapshot : app.recent_details) {
        if (snapshot.seen_at && same_detail_release(app.detail, snapshot.item)) {
            slot = &snapshot;
            break;
        }
        if (snapshot.seen_at < slot->seen_at) slot = &snapshot;
    }
    *slot = {app.detail, app.gallery, app.detail_seen_at};
}

static int finish_detail_body(void) {

    if (app.client.body_handle != 0 &&
        !store_client_close_body(&app.client))
        return fail_detail(STORE_ERROR_FAILED);
    if ((app.client.response_flags & PXA_NET_BODY_LENGTH_KNOWN) != 0 &&
        app.client.response_length != app.client.response_size)
        return (!detail_request_stale() && retry_json_transport()) ||
               fail_detail(STORE_ERROR_PROTOCOL);
    app.busy = 0;
    if (detail_request_stale()) return resume_detail_navigation();
    if (!store_json_parse_app_detail(app.body, app.client.response_size,
                                     &app.detail, &app.gallery))
        return fail_detail(STORE_ERROR_PROTOCOL);
    char received_identity[130];
    if(!item_identity(&app.detail,received_identity) || !text_equal(received_identity,app.expected_detail_identity) ||
       (app.preferred_format != STORE_FORMAT_AUTO && app.detail.package_format != app.preferred_format))
        return fail_detail(STORE_ERROR_PROTOCOL);
    if (app.screenshot >= app.gallery.count) app.screenshot = 0;
    app.detail_ready = 1;
    app.detail_state = STORE_READY;
    app.detail_seen_at = account_now();
    remember_detail();
    if (app.install_refresh) {
        app.install_refresh = 0;
        const int32_t status = send_package_request();
        if (status != PXA_STATUS_OK) {
            app.install_feedback = 3;
            toast_failure(PXA_MSG_STATUS_INSTALL_FAILED, status);
        }
    }
    store_trace("detail ready", 1);
    if (!render()) return 0;
    if (app.screen == STORE_SCREEN_DETAIL)
        (void)restore_scroll(NODE_DETAIL_SCROLL, app.detail_scroll);
    return 1;
}

static int continue_body(void) {
    int result;
    store_trace("continue body", app.client.response_size);
    result = store_client_consume_body(
        &app.client, app.body, app.body_capacity);
    if (result == STORE_BODY_WAITING) return 1;
    if (result == STORE_BODY_DONE) {
        if (is_update_token(app.pending_request))
            return finish_update_check(0);
        if (app.pending_request == STORE_REQUEST_DETAIL)
            return finish_detail_body();
        return finish_catalog_body();
    }
    if (result == STORE_BODY_LIMIT && retry_larger_body()) return 1;
    if (store_retryable_network(result) &&
        (app.pending_request != STORE_REQUEST_DETAIL || !detail_request_stale()) &&
        retry_json_transport()) return 1;
    if (is_update_token(app.pending_request))
        return finish_update_check(1);
    if (app.pending_request == STORE_REQUEST_DETAIL)
        return fail_detail(result == STORE_BODY_LIMIT ? STORE_ERROR_LIMIT
                                                      : STORE_ERROR_FAILED);
    return fail_request(result == STORE_BODY_LIMIT ? STORE_ERROR_LIMIT
                                                   : STORE_ERROR_FAILED);
}

static int handle_json_result(const pxa_event_t *parsed) {
    pxa_net_result_t result;
    uint8_t detail = (uint8_t)(parsed->token == STORE_REQUEST_DETAIL);
    if (!pxa_net_parse_result(parsed, parsed->token,
                                  PXA_NET_HTTP_REQUEST, &result)) {
        if (is_update_token(parsed->token))
            return finish_update_check(1);
        return detail ? fail_detail(STORE_ERROR_PROTOCOL)
                      : fail_request(STORE_ERROR_PROTOCOL);
    }
    if (detail && detail_request_stale()) {
        app.client.body_handle = result.body_handle;
        if (app.client.body_handle) (void)store_client_close_body(&app.client);
        return resume_detail_navigation();
    }
    store_trace("HTTP result", (uint32_t)result.status);
    store_trace("body limit", app.body_limit);
    app.client.body_handle = result.body_handle;
    if (result.status == PXA_STATUS_LIMIT_EXCEEDED && retry_larger_body()) return 1;
    if (store_retryable_network(result.status) ||
        (result.status == PXA_STATUS_OK && store_retryable_http(result.status_code))) {
        if (retry_json_transport()) return 1;
    }
    if (is_update_token(parsed->token)) {
        app.client.response_flags = result.flags;
        app.client.response_length = result.body_length;
        if (result.status == PXA_STATUS_OK && result.status_code == 404)
            return skip_update_check(0);
        if (result.status != PXA_STATUS_OK || result.status_code != 200 ||
            result.body_handle == 0) return skip_update_check(1);
        return continue_body();
    }
    if (result.status != PXA_STATUS_OK || result.status_code != 200 || !app.client.body_handle) {
        const uint8_t error = result.status != PXA_STATUS_OK ? error_from_status(result.status) :
            uint8_t(result.status_code == 404 ? STORE_ERROR_NOT_FOUND : STORE_ERROR_HTTP);
        return detail ? fail_detail(error) : fail_request(error);
    }
    app.client.http_status = result.status_code;
    app.client.response_flags = result.flags;
    app.client.response_length = result.body_length;
    return continue_body();
}

static int handle_permission_result(const pxa_event_t *parsed) {
    pxa_permission_acquire_result_t result;
    if (!pxa_permission_parse_acquire(parsed, parsed->token, &result))
        return fail_request(STORE_ERROR_PROTOCOL);
    if (parsed->token == STORE_REQUEST_DEVICE_PERMISSION &&
        result.status != PXA_STATUS_OK) {
        /* Hardware identity only selects a rollout bucket. Browsing and
         * installation remain available without sending a device ID. */
        app.client.device_permission_resolved = 1;
        app.client.has_mac = 1;
        copy_text(app.device_id, sizeof(app.device_id), "");
        (void)advance_catalog_request();
        return PXA_EVENT_HANDLED;
    }
    if (result.status != PXA_STATUS_OK) {
        app.state = STORE_DENIED;
        app.busy = 0;
        return render();
    }
    if (parsed->token == STORE_REQUEST_DEVICE_PERMISSION) {
        app.client.device_permission = result.handle;
        app.client.device_permission_resolved = 1;
    } else {
        app.client.network_permission = result.handle;
        app.client.has_network_permission = 1;
    }
    if (!advance_catalog_request()) return PXA_EVENT_HANDLED;
    return PXA_EVENT_HANDLED;
}

static int handle_mac_result(const pxa_event_t *parsed) {
    pxa_device_mac_result_t result;
    if (!pxa_device_parse_get_mac(parsed, STORE_REQUEST_DEVICE_MAC,
                                     &result) ||
        result.status != PXA_STATUS_OK ||
        result.kind != PXA_DEVICE_MAC_WIFI_STATION_HARDWARE) {
        /* A stable device identity only affects rollout bucketing. */
        copy_text(app.device_id, sizeof(app.device_id), "");
    } else {
        (void)pxa_device_format_mac_colon(result.mac, app.device_id,
                                          sizeof(app.device_id));
    }
    app.client.has_mac = 1;
    if (!advance_catalog_request()) return PXA_EVENT_HANDLED;
    return PXA_EVENT_HANDLED;
}

static int handle_runtime_info(const pxa_event_t *parsed) {
    if (!app.runtime_pending) return PXA_EVENT_HANDLED;
    if (!pxa_device_parse_runtime_info(parsed, STORE_REQUEST_RUNTIME_INFO, &app.runtime_info))
        app.runtime_info.status = PXA_STATUS_PROTOCOL_ERROR;
    app.runtime_pending = false;
    app.runtime_ready = true;
    if (app.busy) (void)advance_catalog_request();
    return PXA_EVENT_HANDLED;
}

/* Hide the status bar. Keep system navigation visible so the Host reports
 * its real reserved region instead of overlaying the Store destinations. */
static int configure_window(void) {
    pxa_window_config_t config = {0};
    config.status_bar_mode = 1;
    config.navigation_bar_mode = 0;
    return pxa_window_configure(&config) == PXA_STATUS_OK;
}

static void apply_environment(const pxa_ui_environment_t *environment) {
    uint8_t index;
    app.density_q16 = environment->density_q16;
    for (index = 0; index < 4u; ++index)
        app.safe_insets[index] = environment->safe_insets[index];
    app.display_shape = environment->display_shape;
    app.panel_diameter = environment->width == environment->height ? environment->width : 0;
    if (environment->system_bar_insets_known)
        std::copy_n(environment->system_bar_insets, 4, app.bar_insets);
    for (index = 0; index < 4u; ++index)
        app.corner_radii[index] = environment->corner_radii[index];
    if (environment->width != 0)
        app.width = store::layout::pixels_to_dp(environment->width, app.density_q16);
    if (environment->height != 0)
        app.height = store::layout::pixels_to_dp(environment->height, app.density_q16);
}

/* The UI environment reports the panel's physical safe area. The Window
 * service additionally reports the status and navigation bar insets, so an
 * ordinary application window uses the larger value per edge. */
static uint16_t effective_inset(uint8_t edge) {
    uint32_t safe = store::layout::pixels_to_dp(app.safe_insets[edge], app.density_q16);
    uint32_t bar = store::layout::pixels_to_dp(app.bar_insets[edge], app.density_q16);
    if (round_layout()) {
        if (edge == 0 || edge == 2)
            return std::max(bar, app.height / 10u);
        const auto top = effective_inset(0) + metrics()->header_height;
        const auto bottom = effective_inset(2) + metrics()->tab_height;
        return std::max(bar, round_display::side_inset(app.width, std::min(top, bottom)) + 2);
    }
    uint32_t shape = 0;
    uint32_t value;
    if (app.display_shape == PXA_UI_DISPLAY_SHAPE_CIRCLE) {
        uint32_t diameter = app.width < app.height ? app.width : app.height;
        shape = diameter / 6u;
        if (edge == 1u || edge == 3u)
            shape += (app.width - diameter) / 2u;
        else
            shape += (app.height - diameter) / 2u;
    } else if (app.display_shape == PXA_UI_DISPLAY_SHAPE_ROUNDED_RECTANGLE) {
        uint32_t first = app.corner_radii[edge];
        uint32_t second = app.corner_radii[(edge + 1u) % 4u];
        if (edge == 1u) {
            first = app.corner_radii[1];
            second = app.corner_radii[2];
        } else if (edge == 2u) {
            first = app.corner_radii[2];
            second = app.corner_radii[3];
        } else if (edge == 3u) {
            first = app.corner_radii[3];
            second = app.corner_radii[0];
        }
        shape = store::layout::pixels_to_dp(first > second ? first : second,
                                           app.density_q16) / 3u;
    }
    value = safe > bar ? safe : bar;
    if (shape > value) value = shape;
    if (value > 512u) value = 512u;
    return (uint16_t)value;
}

/* The screen's own margins already keep content away from an edge, so the
 * root only adds the part of the safe area they do not cover. Without this the
 * gesture strip and the layout margin stack up and the content drifts. */
static uint16_t inset_padding(uint8_t edge, uint16_t margin) {
    uint16_t inset = effective_inset(edge);
    if (round_layout()) return inset;
    return inset > margin ? (uint16_t)(inset - margin) : 0;
}

static int request_window_snapshot(void);

/* Applies a window snapshot: the panel safe area and the system bar insets. */
static int parse_window_snapshot(const pxa_event_t *event, bool with_status, bool &changed) {
    pxa_window_snapshot_t view;
    if (!(with_status ? pxa_window_parse_snapshot(
                            event, STORE_REQUEST_WINDOW_SNAPSHOT, &view)
                     : pxa_window_parse_metrics_changed(event, &view)) ||
        view.status != PXA_STATUS_OK) return 0;
    uint32_t safe[4], bars[4];
    store::layout::copy_window_insets(safe, view.safe_insets);
    store::layout::copy_window_insets(bars, view.system_bar_insets);
    changed = std::memcmp(safe, app.safe_insets, sizeof(safe)) ||
              std::memcmp(bars, app.bar_insets, sizeof(bars));
    std::memcpy(app.safe_insets, safe, sizeof(safe));
    std::memcpy(app.bar_insets, bars, sizeof(bars));
    app.snapshot_received = 1;
    return 1;
}

/* Some Hosts only have a snapshot once the component is fully active, so the
 * request is best effort and retried a few times. */
static void ensure_window_snapshot(void) {
    if (app.snapshot_received || app.snapshot_attempts >= 3u) return;
    ++app.snapshot_attempts;
    (void)request_window_snapshot();
}

static int request_window_snapshot(void) {
    return pxa_window_request_snapshot(STORE_REQUEST_WINDOW_SNAPSHOT) ==
           PXA_STATUS_OK;
}

/* ------------------------------------------------------------------ */
/* Application lifecycle                                              */
/* ------------------------------------------------------------------ */

extern "C" int32_t pxa_app_start(const uint8_t *config, uint32_t config_length) {
    (void)pxa_i18n_init_from_start_config(&app.i18n, &pxa_app_i18n_bundle,
                                          config, config_length);
    store_client_init(&app.client);
    account.start();
    store::media_start();
    store_search_image_request();
    app.installed_count = 0;
    app.download_count = 0;
    app.failed_count = 0;
    app.update_scan = UpdateScan::idle;
    std::fill_n(app.update_results, PXA_STORE_INSTALLED_MAX, UpdateResult::unknown);
    app.update_detail_target = 0;
    app.screen = STORE_SCREEN_CATALOG;
#if STORE_DEBUG_START_SEARCH
    app.screen = STORE_SCREEN_SEARCH;
#endif
    app.state = STORE_IDLE;
    app.error = STORE_ERROR_NONE;
    app.selected = 0;
    app.busy = 0;
    app.chain = 0;
    app.install_feedback = 0;
    app.uninstall_feedback = 0;
    app.install_refresh = 0;
    app.generation = 0;
    app.request_cursor = 0;
    app.catalog.head = 0;
    app.catalog.count = 0;
    app.catalog.dropped = 0;
    app.catalog.has_more = 0;
    app.catalog.next_cursor = 0;
    app.auto_load_mark = 0;
    app.catalog_media_at = 0;
    app.detail_ready = 0;
    app.detail_state = STORE_IDLE;
    app.detail_target = 0;
    app.pending_request = 0;
    app.kind_index = 0;
    app.catalog_kind = 0;
    app.category_entry = -1;
    app.list_scroll = 0;
    app.detail_scroll = 0;
    app.width = 0;
    app.height = 0;
    app.density_q16 = 65536u;
    app.draft[0] = '\0';
    app.taxonomy.kind_count = 0;
    app.taxonomy.category_count = 0;
    copy_text(app.query, sizeof(app.query), "");
    copy_text(app.device_id, sizeof(app.device_id), "");
    app.profile[0] = '\0';
    app.profile_ready = 0;
    app.runtime_pending = app.runtime_ready = app.installer_pending = false;
    app.installer_ready = 0;
    app.installer_features = 0;
    store_trace("start", 1);
    {
        pxa_ui_environment_t environment;
        if (pxa_ui_parse_start_environment(config, config_length, &environment))
            apply_environment(&environment);
    }
    if (!configure_window()) return PXA_STATUS_INTERNAL;
    ensure_window_snapshot();
    if (start_catalog_request()) {
        if (!render()) return PXA_STATUS_INTERNAL;
    }
    (void)pxa_store_manage(PXA_STORE_INSTALLED_LIST_REQUEST, STORE_REQUEST_INSTALLED,
                           NULL, app.packet, sizeof(app.packet));
    return PXA_STATUS_OK;
}

static int32_t handle_installed_list(const pxa_event_t *parsed) {
    size_t count = 0;
    pxa_store_installed_app_t entries[PXA_STORE_INSTALLED_MAX];
    if (!pxa_store_parse_installed(parsed, entries, std::size(entries), &count))
        return PXA_EVENT_HANDLED;
    bool changed = count != app.installed_count;
    for (size_t i = 0; !changed && i < count; ++i) {
        const auto &old = app.installed[i];
        const auto &entry = entries[i];
        changed = !text_equal(old.identity, entry.identity) || !text_equal(old.version, entry.version) ||
            old.sequence != entry.sequence || old.uninstallable != entry.uninstallable;
    }
    if (!changed) return PXA_EVENT_HANDLED;
    stop_update_check();
    std::copy_n(entries, count, app.installed);
    app.installed_count = (uint8_t)count;
    app.update_scan = UpdateScan::idle;
    std::fill_n(app.update_results, PXA_STORE_INSTALLED_MAX, UpdateResult::unknown);
    if (app.screen != STORE_SCREEN_INSTALLED && app.screen != STORE_SCREEN_DETAIL)
        return PXA_EVENT_HANDLED;
    return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
}

static int32_t store_on_event(const uint8_t *event, uint32_t length, uint64_t now) {
    if (store::media_event({reinterpret_cast<const std::byte *>(event), length})) {
        return app.catalog_media_at || !store::media_changed() || patch_media()
            ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
    }
    pxa_event_t parsed;
    pxa_ui_event_data_t ui_event;
    if (!pxa_parse_event(event, length, &parsed)) {
        store_trace("unparsed event length", length);
        return PXA_EVENT_UNHANDLED;
    }
    if (account.event(parsed, now)) return PXA_EVENT_HANDLED;
    store_trace("event service", parsed.service);
    store_trace("event opcode", parsed.opcode);
    if (store_search_image_on_event(&parsed)) {
        if (store_search_image_handle()) {
            pxa_log_write(2,"store: search image ready");
            if (app.screen == STORE_SCREEN_CATALOG || app.screen == STORE_SCREEN_SEARCH)
                return patch_search_images() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
            return PXA_EVENT_HANDLED;
        }
        if (store_search_image_error()) pxa_log_write(3,"store: search image unavailable");
        return PXA_EVENT_HANDLED;
    }
    if (parsed.service==PXA_SERVICE_SYSTEM && parsed.opcode==PXA_SYSTEM_LIFECYCLE_EVENT && parsed.payload_size==1) {
        app.background = parsed.payload[0] == PXA_SYSTEM_LIFECYCLE_BACKGROUND;
        account.pause(app.background);
        if (!app.background) account.tick(now);
        else {
            app.viewer_gesture.cancel();
            app.viewer_contacts = {};
        }
        store_search_image_pause(app.background);
        store::media_pause(app.background || install_pending());
        return PXA_EVENT_HANDLED;
    }
    {
        int locale_result = pxa_i18n_handle_event(&app.i18n, &parsed);
        if (locale_result != 0)
            return locale_result == 1 && !render() ? PXA_STATUS_INTERNAL
                                                   : PXA_EVENT_HANDLED;
    }
    if (parsed.service == PXA_WINDOW_SERVICE &&
        ((parsed.opcode == PXA_WINDOW_GET_SNAPSHOT && parsed.token == STORE_REQUEST_WINDOW_SNAPSHOT) ||
         parsed.opcode == PXA_WINDOW_METRICS_CHANGED)) {
        bool changed = false;
        if (!parse_window_snapshot(&parsed, parsed.opcode == PXA_WINDOW_GET_SNAPSHOT, changed))
            return PXA_EVENT_UNHANDLED;
        return !changed || render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
    }
    if (parsed.service == PXA_UI_SERVICE &&
        parsed.opcode == PXA_UI_ENVIRONMENT_CHANGED) {
        pxa_ui_environment_t environment;
        if (!pxa_ui_parse_environment_event(&parsed, &environment))
            return PXA_EVENT_UNHANDLED;
        apply_environment(&environment);
        ensure_window_snapshot();
        return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
    }
    if (pxa_window_is_back_requested(&parsed)) {
        if (app.screen == STORE_SCREEN_ACCOUNT) {
            account.cancel();
            app.screen = account_return_detail ? STORE_SCREEN_DETAIL : STORE_SCREEN_CATALOG;
            account_return_detail = false;
            return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
        }
        if (app.screen == STORE_SCREEN_VIEWER)
            return close_viewer() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
        if (app.screen == STORE_SCREEN_SUCCESS) {
            app.screen = app.success_return_screen;
            return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
        }
        if (app.screen == STORE_SCREEN_INSTALLED || app.screen == STORE_SCREEN_DOWNLOADS) {
            stop_update_check();
            app.screen = STORE_SCREEN_CATALOG;
            return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
        }
        if (app.screen == STORE_SCREEN_SEARCH) {
            app.screen = STORE_SCREEN_CATALOG;
            return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
        }
        if (app.screen == STORE_SCREEN_DETAIL)
            return leave_detail() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
        if (app.screen == STORE_SCREEN_CATALOG && app.query[0])
            return show_search_results("") ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
        return PXA_EVENT_UNHANDLED;
    }
    if (parsed.service == PXA_PERMISSION_SERVICE &&
        parsed.opcode == PXA_PERMISSION_ACQUIRE)
        return handle_permission_result(&parsed);
    if (parsed.service == PXA_SERVICE_STORE_INSTALLER &&
        parsed.opcode == PXA_STORE_CAPABILITIES_REQUEST && parsed.token == STORE_REQUEST_CAPABILITIES) {
        if (!app.installer_pending) return PXA_EVENT_HANDLED;
        pxa_store_capabilities_t capabilities;
        app.installer_pending = false;
        app.installer_ready = 1;
        if (pxa_store_parse_capabilities(&parsed, STORE_REQUEST_CAPABILITIES, &capabilities) &&
            capabilities.status == PXA_STATUS_OK && capabilities.major == 0 && capabilities.minor >= 8)
            app.installer_features = capabilities.features;
        if (app.busy) (void)advance_catalog_request();
        return PXA_EVENT_HANDLED;
    }
    if (parsed.service == PXA_DEVICE_SERVICE &&
        parsed.opcode == PXA_DEVICE_GET_RUNTIME_INFO &&
        parsed.token == STORE_REQUEST_RUNTIME_INFO)
        return handle_runtime_info(&parsed);
    if (parsed.service == PXA_DEVICE_SERVICE &&
        parsed.opcode == PXA_DEVICE_GET_MAC &&
        parsed.token == STORE_REQUEST_DEVICE_MAC)
        return handle_mac_result(&parsed);
    if (parsed.service == PXA_NET_SERVICE &&
        parsed.opcode == PXA_NET_HTTP_REQUEST &&
        (parsed.token == STORE_REQUEST_CATALOG ||
         parsed.token == STORE_REQUEST_DETAIL ||
         is_update_token(parsed.token))) {
        if (is_update_token(parsed.token) && parsed.token != app.pending_request) {
            pxa_net_result_t late{};
            if (pxa_net_parse_result(&parsed, parsed.token, PXA_NET_HTTP_REQUEST, &late) && late.body_handle)
                (void)pxa_close_handle(late.body_handle);
            return PXA_EVENT_HANDLED;
        }
        return handle_json_result(&parsed);
    }
    if (parsed.service == PXA_SERVICE_STORE_INSTALLER &&
        parsed.opcode == PXA_STORE_INSTALLED_LIST_REQUEST &&
        parsed.token == STORE_REQUEST_INSTALLED) {
        return handle_installed_list(&parsed);
    }
    if (parsed.service == PXA_SERVICE_STORE_INSTALLER &&
        (parsed.opcode == PXA_STORE_UNINSTALL_REQUEST || parsed.opcode == PXA_STORE_UNINSTALL_IDENTITY_REQUEST) &&
        parsed.token == STORE_REQUEST_UNINSTALL) {
        int32_t status;
        app.uninstall_feedback = pxa_store_uninstall_result(&parsed, &status) ?
            status == PXA_STATUS_OK ? 2u :
            status == PXA_STATUS_DENIED ? 4u : 3u : 3u;
        if (app.uninstall_feedback == 2u) {
            stop_update_check();
            app.update_scan = UpdateScan::idle;
            std::fill_n(app.update_results, PXA_STORE_INSTALLED_MAX, UpdateResult::unknown);
            (void)pxa_store_manage(PXA_STORE_INSTALLED_LIST_REQUEST,
                                   STORE_REQUEST_INSTALLED, NULL,
                                   app.packet, sizeof(app.packet));
        }
        return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
    }
    if (parsed.service == PXA_SERVICE_STORE_INSTALLER &&
        parsed.opcode == PXA_STORE_DOWNLOAD_LIST_REQUEST &&
        parsed.token == STORE_REQUEST_DOWNLOADS) {
        size_t count = 0;
        if (pxa_store_parse_downloads(&parsed, app.downloads,
                                      PXA_STORE_DOWNLOAD_MAX, &count))
            app.download_count = (uint8_t)count;
        if (app.screen != STORE_SCREEN_DOWNLOADS) return PXA_EVENT_HANDLED;
        return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
    }
    if (parsed.service == PXA_SERVICE_STORE_INSTALLER &&
        parsed.opcode == PXA_STORE_DELETE_REQUEST &&
        parsed.token == STORE_REQUEST_DELETE) {
        if (parsed.payload != NULL && parsed.payload_size == 4u &&
            (int32_t)pxa_load_u32(parsed.payload) == PXA_STATUS_OK) {
            (void)pxa_store_manage(PXA_STORE_DOWNLOAD_LIST_REQUEST,
                                   STORE_REQUEST_DOWNLOADS, NULL,
                                   app.packet, sizeof(app.packet));
        }
        return PXA_EVENT_HANDLED;
    }
    if(parsed.service==PXA_SERVICE_STORE_INSTALLER && parsed.opcode==PXA_STORE_REGISTER_NAMESPACE_REQUEST && parsed.token==STORE_REQUEST_NAMESPACE) {
        if(!app.namespace_waiting)return PXA_EVENT_HANDLED;
        app.namespace_waiting=0;
        int32_t status=parsed.payload_size==4?(int32_t)pxa_load_u32(parsed.payload):PXA_STATUS_PROTOCOL_ERROR;
        // Products without configured issuer policy/clock retain offline author paths.
        if(status==PXA_STATUS_OK || status==PXA_STATUS_UNAVAILABLE || status==PXA_STATUS_UNSUPPORTED)status=submit_install_candidate();
        if(status!=PXA_STATUS_OK){app.install_feedback=3;toast_failure(PXA_MSG_STATUS_INSTALL_FAILED,status);}
        return app.screen != STORE_SCREEN_DETAIL || render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
    }
    if(parsed.service==PXA_SERVICE_STORE_INSTALLER && parsed.opcode==PXA_STORE_LAUNCH_IDENTITY_REQUEST && parsed.token==STORE_REQUEST_LAUNCH) {
        int32_t status=parsed.payload_size==4?(int32_t)pxa_load_u32(parsed.payload):PXA_STATUS_PROTOCOL_ERROR;
        if(status!=PXA_STATUS_OK)toast_failure(PXA_MSG_STATUS_FAILED,status);
        return PXA_EVENT_HANDLED;
    }
    if (parsed.service == PXA_SERVICE_STORE_INSTALLER &&
        parsed.opcode == PXA_STORE_DOWNLOAD_PROGRESS) {
        pxa_store_token_t request_id;
        uint64_t received, total;
        if (pxa_store_parse_download_progress(&parsed, &request_id, &received, &total) &&
            (request_id == STORE_REQUEST_DOWNLOAD || request_id == STORE_REQUEST_INSTALL) &&
            app.downloading) {
            const auto previous = current_download_phase();
            const bool changed = !app.download_started || received != app.downloaded_bytes ||
                total != app.download_total;
            app.downloaded_bytes = received;
            app.download_total = total;
            app.download_started = 1u;
            if (!changed || (app.screen != STORE_SCREEN_DOWNLOADS &&
                (app.screen != STORE_SCREEN_DETAIL || !download_in_detail()))) return PXA_EVENT_HANDLED;
            const auto next = app.download_painted_at + download_paint_interval_ms;
            if (!app.background && (previous != current_download_phase() || now >= next))
                return patch_download_progress(now) ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
            app.download_paint_at = next;
        }
        return PXA_EVENT_HANDLED;
    }
    if (parsed.service == PXA_SERVICE_STORE_INSTALLER &&
        parsed.opcode == PXA_STORE_DOWNLOAD_REQUEST &&
        parsed.token == STORE_REQUEST_DOWNLOAD) {
        app.downloading = 0u;
        app.download_paint_at = 0;
        int32_t status = PXA_STATUS_PROTOCOL_ERROR;
        char filename[20];
        if (!pxa_store_download_result(&parsed, &status, filename) ||
            status != PXA_STATUS_OK) {
            toast_failure(PXA_MSG_STATUS_DOWNLOAD_FAILED, status);
            app.install_feedback = 4;
            if (app.failed_count < PXA_STORE_DOWNLOAD_MAX)
                copy_text(app.failed_apps[app.failed_count++], STORE_MAX_APP_ID,
                          app.completed_app_id);
        } else {
            (void)pxa_store_manage(PXA_STORE_DOWNLOAD_LIST_REQUEST,
                                   STORE_REQUEST_DOWNLOADS, NULL,
                                   app.packet, sizeof(app.packet));
            app.install_feedback = 5;
        }
        return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
    }
    if (parsed.service == PXA_SERVICE_STORE_INSTALLER &&
        (parsed.opcode == PXA_STORE_INSTALL_FILE_REQUEST ||
         parsed.opcode == PXA_STORE_INSTALL_REQUEST || parsed.opcode == PXA_STORE_INSTALL_IDENTITY_REQUEST) &&
        parsed.token == STORE_REQUEST_INSTALL) {
        app.downloading = 0u;
        app.download_paint_at = 0;
        app.file_install_active = false;
        if (parsed.opcode == PXA_STORE_INSTALL_FILE_REQUEST)
            (void)pxa_store_manage(PXA_STORE_DOWNLOAD_LIST_REQUEST,
                                   STORE_REQUEST_DOWNLOADS, NULL,
                                   app.packet, sizeof(app.packet));
        int32_t status = PXA_STATUS_PROTOCOL_ERROR;
        app.install_feedback = pxa_store_install_result(&parsed, &status) ?
            status == PXA_STATUS_OK ? 2u :
            status == PXA_STATUS_QUOTA_EXCEEDED ? 6u :
            status == PXA_STATUS_DENIED ? 7u :
            status == PXA_STATUS_UNSUPPORTED ? 8u : 3u : 3u;
        if (app.install_feedback == 3u || app.install_feedback == 6u)
            toast_failure(app.install_feedback == 6u ? PXA_MSG_STATUS_STORAGE_FULL :
                          PXA_MSG_STATUS_INSTALL_FAILED, status);
        if (app.install_feedback == 2u) {
            app.success_return_screen = app.screen;
            app.screen = STORE_SCREEN_SUCCESS;
            stop_update_check();
            app.update_scan = UpdateScan::idle;
            std::fill_n(app.update_results, PXA_STORE_INSTALLED_MAX, UpdateResult::unknown);
            (void)pxa_store_manage(PXA_STORE_INSTALLED_LIST_REQUEST,
                                   STORE_REQUEST_INSTALLED, NULL,
                                   app.packet, sizeof(app.packet));
        }
        return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
    }
    if (parsed.service == PXA_CLOCK_SERVICE &&
        parsed.opcode == PXA_CLOCK_TICK) {
        account.tick(now);
        if (app.background) return PXA_EVENT_HANDLED;
        if (app.catalog_media_at && now >= app.catalog_media_at) {
            app.catalog_media_at = 0;
            sync_media();
            if (store::media_changed() && !patch_media()) return PXA_STATUS_INTERNAL;
        }
        if (app.download_paint_at && now >= app.download_paint_at &&
            !patch_download_progress(now)) return PXA_STATUS_INTERNAL;
        if (app.transport_retry_at && now >= app.transport_retry_at) {
            app.transport_retry_at = 0;
            if (app.pending_request == STORE_REQUEST_DETAIL && detail_request_stale())
                return resume_detail_navigation() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
            if (app.pending_restart) {
                app.busy = 0;
                return restart_pending_catalog() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
            }
            if (submit_json()) return PXA_EVENT_HANDLED;
            const auto failed = app.pending_request == STORE_REQUEST_DETAIL ?
                fail_detail(STORE_ERROR_UNAVAILABLE) : fail_request(STORE_ERROR_UNAVAILABLE);
            return failed ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
        }
        if (app.install_retry_at && now >= app.install_retry_at) {
            app.install_retry_at = 0;
            const int32_t status = submit_install_candidate();
            if (status != PXA_STATUS_OK) {
                app.install_feedback = 3;
                toast_failure(PXA_MSG_STATUS_INSTALL_FAILED, status);
            }
            if (!app.install_retry_at && (app.screen == STORE_SCREEN_DETAIL ||
                app.screen == STORE_SCREEN_DOWNLOADS))
                return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
            return PXA_EVENT_HANDLED;
        }
        if (app.client.stream_waiting && app.client.body_handle != 0) {
            app.client.stream_waiting = 0;
            return continue_body() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
        }
        return PXA_EVENT_UNHANDLED;
    }
    if (!pxa_ui_parse_event(&parsed, &ui_event)) return PXA_EVENT_UNHANDLED;
    if (ui_event.kind == PXA_UI_EVENT_POINTER_KIND) {
        pxa_ui_pointer_data_t pointer;
        if (app.screen == STORE_SCREEN_VIEWER && ui_event.node == NODE_VIEWPORT &&
            pxa_ui_parse_pointer(&parsed, &pointer)) {
            return viewer_pointer(pointer) ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
        }
        if (app.screen == STORE_SCREEN_DETAIL && ui_event.node == NODE_GALLERY_IMAGE &&
            pxa_ui_parse_pointer(&parsed, &pointer)) {
            if (pointer.phase == PXA_POINTER_DOWN) {
                app.viewer_gesture.begin(pointer.x, pointer.y);
                app.drag_active = 0;
            } else if (pointer.phase == PXA_POINTER_MOVE) {
                app.viewer_gesture.move(pointer.x, pointer.y);
                app.drag_active = app.viewer_gesture.moved;
            } else if (pointer.phase != PXA_POINTER_UP) {
                app.viewer_gesture.cancel();
                app.drag_active = 1;
            }
            return PXA_EVENT_HANDLED;
        }
        if ((ui_event.node == NODE_LIST || ui_event.node == NODE_FILTERS ||
             ui_event.node == NODE_HEADER) &&
            pxa_ui_parse_pointer(&parsed, &pointer)) {
            if (pointer.phase == PXA_POINTER_DOWN ||
                app.pointer_node != ui_event.node) {
                app.pointer_node = ui_event.node;
                app.pointer_y = pointer.y;
                app.drag_active = 0;
            } else if (pointer.phase == PXA_POINTER_MOVE) {
                int32_t dy = pointer.y - app.pointer_y;
                if (dy >= STORE_DRAG_DELTA || dy <= -STORE_DRAG_DELTA) {
                    app.pointer_y = pointer.y;
                    app.drag_active = 1;
                }

            }
        }
        return PXA_EVENT_HANDLED;
    }
    if (ui_event.kind == PXA_UI_EVENT_SCROLL_KIND) {
        if (ui_event.node == NODE_LIST && app.screen == STORE_SCREEN_CATALOG) {
            int32_t raw = ui_event.value;
            int32_t offset = raw > 0 ? raw : 0;
            const auto pitch = metrics()->card_height + metrics()->list_gap;
            const bool row_changed = app.list_scroll / pitch != offset / pitch;
            app.list_scroll = offset;
            // Focus can also scroll a partially visible card into view. Only
            // pointer movement identifies a drag; scrolling alone is no reason
            // to discard the subsequent legitimate card click.
            if (row_changed || app.catalog_media_at) {
                app.catalog_media_at = now + 75;
                store::media_defer(true);
            }
            if (!app.busy && app.catalog.has_more &&
                offset > app.auto_load_mark &&
                offset + catalog_view_height() +
                    2 * (int32_t)(metrics()->card_height + metrics()->list_gap) >=
                    catalog_content_height()) {
                app.auto_load_mark = offset;
                app.request_cursor = app.catalog.next_cursor;
                app.chain = 0;
                if (!start_catalog_request() || !patch_catalog_status())
                    return PXA_STATUS_INTERNAL;
            }
        } else if (ui_event.node == NODE_LIST && app.screen == STORE_SCREEN_INSTALLED) {
            app.installed_scroll = std::max(0, ui_event.value);
        } else if (ui_event.node == NODE_LIST && app.screen == STORE_SCREEN_DOWNLOADS) {
            app.downloads_scroll = std::max(0, ui_event.value);
        } else if (ui_event.node == NODE_DETAIL_SCROLL && app.screen == STORE_SCREEN_DETAIL) {
            app.detail_scroll = ui_event.value > 0 ? ui_event.value : 0;
        }
        return PXA_EVENT_HANDLED;
    }
#if STORE_SEARCH_TEXT_INPUT
    if (ui_event.kind == PXA_UI_EVENT_TEXT_KIND &&
        app.screen == STORE_SCREEN_SEARCH &&
        ui_event.node == NODE_SEARCH_FIELD) {
        char text[PXA_UI_EVENT_TEXT_MAX_BYTES + 1u];
        size_t length;
        if (!pxa_ui_event_text(&ui_event, text, sizeof(text)))
            return PXA_EVENT_HANDLED;
        length = string_length(text);
        if (!text_equal(text, app.draft)) {
            const bool was_empty = !app.draft[0];
            adopt_field_text(text, length);
            if (was_empty != !app.draft[0] && !sync_search_decoration(0))
                return PXA_STATUS_INTERNAL;
        }
        /* The field already shows the text the input method wrote; editing
         * never restarts a search in flight, the query is applied when the
         * input is submitted or searched. */
        return PXA_EVENT_HANDLED;
    }
#endif
    if (ui_event.kind != PXA_UI_EVENT_CLICK_KIND) return PXA_EVENT_UNHANDLED;
    const int card_index = app.screen == STORE_SCREEN_CATALOG ? catalog_card_index(ui_event.node) : -1;
    /* A drag is not a click. When the list cannot scroll - a short page, or
     * content already at its end - the release still arrives as a click on
     * the card under the finger, which opened a detail instead of scrolling. */
    if (app.drag_active) {
        app.drag_active = 0;
        if (ui_event.node == NODE_LIST || ui_event.node == NODE_FILTERS ||
            ui_event.node == NODE_GALLERY_IMAGE ||
            ui_event.node == NODE_CATEGORY_ALL ||
            (ui_event.node >= NODE_SORT_BASE && ui_event.node < NODE_SORT_BASE + STORE_SORT_COUNT * NODE_CHIP_STRIDE) ||
            (ui_event.node >= NODE_CATEGORY_BASE &&
             ui_event.node < NODE_CATEGORY_BASE +
                              STORE_MAX_TAXONOMY * NODE_CHIP_STRIDE) ||
            card_index >= 0)
            return PXA_EVENT_HANDLED;
    }
    if (ui_event.node == NODE_CLEAR_QUERY && app.screen == STORE_SCREEN_CATALOG && app.query[0])
        return show_search_results("") ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
    if (ui_event.node == NODE_SEARCH_BUTTON &&
        app.screen == STORE_SCREEN_CATALOG) {
        if (!open_search()) return PXA_EVENT_HANDLED;
        return PXA_EVENT_HANDLED;
    }
    if (app.screen == STORE_SCREEN_SEARCH) {
        if (ui_event.node == NODE_SEARCH_BACK) {
            app.screen = STORE_SCREEN_CATALOG;
            return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
        }
        if (ui_event.node == NODE_SEARCH_CLEAR) {
            app.draft[0] = '\0';
#if STORE_SEARCH_TEXT_INPUT
            return sync_search_decoration(1) ? PXA_EVENT_HANDLED
                                             : PXA_STATUS_INTERNAL;
#else
            return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
#endif
        }
        if (ui_event.node == NODE_SEARCH_FIELD || ui_event.node == NODE_SEARCH_SUBMIT) {
            return show_search_results(app.draft) ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
        }
        if (ui_event.node >= NODE_KEY_BASE &&
            ui_event.node < NODE_KEY_BASE +
                               NODE_KEY_COUNT * NODE_KEY_STRIDE &&
            (ui_event.node - NODE_KEY_BASE) % NODE_KEY_STRIDE == 0) {
            uint8_t key = (uint8_t)((ui_event.node - NODE_KEY_BASE) /
                                    NODE_KEY_STRIDE);
            if (key < 26u) {
                size_t length = string_length(app.draft);
                if (length + 1u < sizeof(app.draft)) {
                    app.draft[length] = (char)('a' + key);
                    app.draft[length + 1u] = '\0';
                }
            } else if (key == 26u) {
                draft_backspace();
            } else {
                return show_search_results(app.draft) ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
            }
#if STORE_SEARCH_TEXT_INPUT
            return sync_search_decoration(1) ? PXA_EVENT_HANDLED
                                       : PXA_STATUS_INTERNAL;
#else
            return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
#endif
        }
        return PXA_EVENT_HANDLED;
    }
    if (ui_event.node == NODE_ACCOUNT_TAB) {
        stop_update_check();
        account_return_detail = false;
        app.screen = STORE_SCREEN_ACCOUNT;
        return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
    }
    if (ui_event.node == NODE_ACCOUNT_ACTION && app.screen == STORE_SCREEN_ACCOUNT) {
        if (account.authenticated()) account.logout(now);
        else if (account.phase == store::AccountPhase::failed) account.retry(now);
        else account.login(now);
        return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
    }
    if (ui_event.node == NODE_ACCOUNT_CANCEL && app.screen == STORE_SCREEN_ACCOUNT) {
        if (account.has_credential()) account.logout(now);
        else account.cancel();
        if (account_return_detail) { app.screen = STORE_SCREEN_DETAIL; account_return_detail = false; }
        return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
    }
    if (ui_event.node == NODE_LIKE && app.screen == STORE_SCREEN_DETAIL) {
        if (!account.authenticated()) {
            account_return_detail = true;
            app.screen = STORE_SCREEN_ACCOUNT;
        } else account.toggle_like(now);
        return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
    }
    if (ui_event.node == NODE_TAB_APPS || ui_event.node == NODE_TAB_GAMES) {
        stop_update_check();
        uint8_t requested_kind = (uint8_t)(ui_event.node == NODE_TAB_GAMES);
        uint8_t next = kind_entry_for(requested_kind ? "game" : "app");
        if (app.screen != STORE_SCREEN_CATALOG) {
            app.screen = STORE_SCREEN_CATALOG;
            if (app.kind_index == next && app.catalog_kind == requested_kind)
                return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
        } else if (app.kind_index == next && app.catalog_kind == requested_kind) {
            if (!app.busy) {
                store::media_retry();
                return restart_catalog(app.query) && render() ?
                    PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
            }
            return PXA_EVENT_HANDLED;
        }
        app.catalog_kind = requested_kind;
        if (!select_kind(next)) return PXA_EVENT_HANDLED;
        return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
    }
    if (ui_event.node >= NODE_SORT_BASE && ui_event.node < NODE_SORT_BASE + STORE_SORT_COUNT * NODE_CHIP_STRIDE &&
        (ui_event.node - NODE_SORT_BASE) % NODE_CHIP_STRIDE == 0) {
        uint8_t order = (uint8_t)((ui_event.node - NODE_SORT_BASE) / NODE_CHIP_STRIDE);
        if (app.sort_index == order) return PXA_EVENT_HANDLED;
        app.sort_index = order;
        return restart_catalog(app.query) && render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
    }
    if (ui_event.node == NODE_CATEGORY_ALL) {
        if (app.category_entry < 0) return PXA_EVENT_HANDLED;
        if (!select_category(-1)) return PXA_EVENT_HANDLED;
        return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
    }
    if (ui_event.node >= NODE_CATEGORY_BASE &&
        ui_event.node <
            NODE_CATEGORY_BASE + STORE_MAX_TAXONOMY * NODE_CHIP_STRIDE &&
        (ui_event.node - NODE_CATEGORY_BASE) % NODE_CHIP_STRIDE == 0) {
        int16_t entry = (int16_t)((ui_event.node - NODE_CATEGORY_BASE) /
                                  NODE_CHIP_STRIDE);
        if (entry >= (int16_t)app.taxonomy.category_count ||
            app.category_entry == entry)
            return PXA_EVENT_HANDLED;
        if (!select_category(entry)) return PXA_EVENT_HANDLED;
        return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
    }
    if (ui_event.node == NODE_TECHNICAL && app.screen == STORE_SCREEN_DETAIL) {
        app.technical_expanded = !app.technical_expanded;
        return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
    }
    if (app.screen == STORE_SCREEN_VIEWER) {
        if (ui_event.node == NODE_BACK)
            return close_viewer() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
        if (ui_event.node == NODE_VIEWER_PREV || ui_event.node == NODE_VIEWER_NEXT)
            return viewer_page(ui_event.node == NODE_VIEWER_NEXT ? 1 : -1)
                ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
        if (ui_event.node == NODE_VIEWER_ZOOM) {
            app.viewer_gesture.cancel();
            app.viewer_contacts = {};
            const unsigned next = app.viewer.zoom < 200 ? 200 : app.viewer.zoom < 300 ? 300 : 100;
            return viewer_set_zoom(next) ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
        }
        return PXA_EVENT_HANDLED;
    }
    if (app.screen == STORE_SCREEN_DETAIL && ui_event.node == NODE_GALLERY_IMAGE && app.gallery.count) {
        app.screen = STORE_SCREEN_VIEWER;
        app.viewer = {};
        app.viewer_contacts = {};
        app.viewer_gesture.cancel();
        app.drag_active = 0;
        return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
    }
    if (app.screen == STORE_SCREEN_DETAIL && (ui_event.node == NODE_GALLERY_PREV ||
        ui_event.node == NODE_GALLERY_NEXT)) {
        if (ui_event.node == NODE_GALLERY_PREV && app.screenshot) --app.screenshot;
        if (ui_event.node == NODE_GALLERY_NEXT && app.screenshot + 1 < app.gallery.count) ++app.screenshot;
        store::media_retry();
        sync_media();
        return patch_media(true) ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
    }
    if (ui_event.node == NODE_REFRESH && app.screen == STORE_SCREEN_CATALOG) {
        app.filters_expanded = !app.filters_expanded;
        return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
    }
    if (ui_event.node == NODE_FOOTER && app.screen == STORE_SCREEN_CATALOG && !app.busy) {
        if (app.catalog.has_more) {
            app.request_cursor = app.catalog.next_cursor;
            return start_catalog_request() && patch_catalog_status() ?
                PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
        }
        store_search_image_retry();
        store::media_retry();
        if (!restart_catalog(app.query)) return PXA_EVENT_HANDLED;
        return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
    }
    if (ui_event.node == NODE_INSTALLED_ACTION ||
        ui_event.node == NODE_DOWNLOADS_ACTION) {
        if ((ui_event.node == NODE_INSTALLED_ACTION &&
             app.screen == STORE_SCREEN_INSTALLED) ||
            (ui_event.node == NODE_DOWNLOADS_ACTION &&
             app.screen == STORE_SCREEN_DOWNLOADS)) return PXA_EVENT_HANDLED;
        stop_update_check();
        app.screen = ui_event.node == NODE_INSTALLED_ACTION ?
            STORE_SCREEN_INSTALLED : STORE_SCREEN_DOWNLOADS;
        (void)pxa_store_manage(app.screen == STORE_SCREEN_INSTALLED ?
                               PXA_STORE_INSTALLED_LIST_REQUEST :
                               PXA_STORE_DOWNLOAD_LIST_REQUEST,
                               app.screen == STORE_SCREEN_INSTALLED ?
                               STORE_REQUEST_INSTALLED : STORE_REQUEST_DOWNLOADS,
                               NULL, app.packet, sizeof(app.packet));
        return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
    }
    if (ui_event.node == NODE_LIBRARY_CHECK &&
        app.screen == STORE_SCREEN_INSTALLED) {
        if (app.update_scan == UpdateScan::running) {
            stop_update_check();
            return render_library() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
        }
        if (app.busy || !app.client.has_network_permission || app.uninstall_feedback == 1u) {
            const char *notice = message(app.uninstall_feedback == 1u ? PXA_MSG_STATUS_UNINSTALL_WAITING :
                app.busy ? PXA_MSG_STATUS_CHECK_BUSY : PXA_MSG_STATUS_UNAVAILABLE);
            (void)pxa_window_show_toast(2000, notice, string_length(notice));
            return PXA_EVENT_HANDLED;
        }
        app.uninstall_feedback = 0;
        app.update_scan = UpdateScan::running;
        app.update_found = app.update_failed = app.update_index = 0;
        return next_update_check(true) ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
    }
    if (ui_event.node == NODE_BACK) {
        stop_update_check();
        if (app.screen == STORE_SCREEN_DETAIL)
            return leave_detail() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
        app.screen = app.screen == STORE_SCREEN_SUCCESS ? app.success_return_screen : STORE_SCREEN_CATALOG;
        return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
    }
    if (ui_event.node == NODE_SUCCESS_LATER) {
        app.screen = app.success_return_screen;
        return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
    }
    if (ui_event.node == NODE_SUCCESS_OPEN) {
        if(!app.completed_identity[0]) {
            const pxa_store_installed_app_t *candidate=NULL;unsigned matches=0;
            for(uint8_t i=0;i<app.installed_count;++i)if(text_equal(app.installed[i].app_id,app.completed_app_id)){candidate=&app.installed[i];++matches;}
            if(matches==1)copy_text(app.completed_identity,sizeof(app.completed_identity),candidate->identity);
        }
        if(!pxa_store_identity_valid(app.completed_identity) ||
           !pxa_store_manage(PXA_STORE_LAUNCH_IDENTITY_REQUEST,STORE_REQUEST_LAUNCH,
                            app.completed_identity,app.packet,sizeof(app.packet)))
            toast_failure(PXA_MSG_STATUS_FAILED,PXA_STATUS_BAD_STATE);
        return PXA_EVENT_HANDLED;
    }
    if ((app.screen == STORE_SCREEN_INSTALLED || app.screen == STORE_SCREEN_DOWNLOADS) &&
        ui_event.node >= NODE_LIBRARY_BASE &&
        ui_event.node < NODE_LIBRARY_BASE +
                            (PXA_STORE_DOWNLOAD_MAX * 2u + 1u) * NODE_LIBRARY_STRIDE) {
        uint8_t index = (uint8_t)((ui_event.node - NODE_LIBRARY_BASE) /
                                  NODE_LIBRARY_STRIDE);
        uint8_t action = (uint8_t)((ui_event.node - NODE_LIBRARY_BASE) %
                                   NODE_LIBRARY_STRIDE);
        if (app.screen == STORE_SCREEN_DOWNLOADS && app.downloading) {
            if (index == 0u) return PXA_EVENT_HANDLED;
            --index;
        }
        if (app.screen == STORE_SCREEN_INSTALLED && index < app.installed_count) {
            if (action == 3u) {
                if (app.update_scan == UpdateScan::running) {
                    stop_update_check();
                    if (!render_library()) return PXA_STATUS_INTERNAL;
                }
                (void)pxa_store_manage(PXA_STORE_LAUNCH_IDENTITY_REQUEST,
                                       STORE_REQUEST_LAUNCH,
                                       app.installed[index].identity,
                                       app.packet, sizeof(app.packet));
                return PXA_EVENT_HANDLED;
            }
            if (action == 5u && installed_update_available(index)) {
                stop_update_check();
                if (app.busy) return PXA_EVENT_HANDLED;
                app.screen = STORE_SCREEN_DETAIL;
                app.detail_ready = 0;
                app.detail_state = STORE_IDLE;
                app.update_detail_target = 1;
                app.preferred_format = STORE_FORMAT_AUTO;
                ++app.detail_revision;
                app.gallery = {};
                app.screenshot = 0;
                app.technical_expanded = 0;
                app.detail_scroll = 0;
                app.detail = (store_app_t){0};
                copy_text(app.detail.app_id, sizeof(app.detail.app_id),
                          app.installed[index].app_id);
                if(pxa_store_identity_valid(app.installed[index].identity)) {
                    memcpy(app.detail.lineage_root_key_id,app.installed[index].identity,64);
                    app.detail.lineage_root_key_id[64]=0;
                }
                (void)start_detail_fetch();
                return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
            }
            if (action == 8u && app.installed[index].uninstallable &&
                !text_equal(app.installed[index].app_id, "pxa-store") &&
                app.uninstall_feedback != 1u) {
                stop_update_check();
                app.uninstall_feedback = pxa_store_manage(
                    PXA_STORE_UNINSTALL_IDENTITY_REQUEST, STORE_REQUEST_UNINSTALL,
                    app.installed[index].identity, app.packet,
                    sizeof(app.packet)) ? 1u : 3u;
                return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
            }
        } else if (app.screen == STORE_SCREEN_DOWNLOADS &&
                   index < app.download_count && action == 3u && !install_pending()) {
            const auto filename = app.downloads[index].filename;
            if (!pxa_store_filename_valid(filename)) return PXA_EVENT_HANDLED;
            app.completed_identity[0]=0;
            copy_text(app.completed_app_id, sizeof(app.completed_app_id),
                      app.downloads[index].app_id);
            copy_text(app.install_candidate.filename, sizeof(app.install_candidate.filename), filename);
            app.install_retries = 0;
            const int32_t status = submit_install_candidate();
            app.install_feedback = status == PXA_STATUS_OK ? 1u : 3u;
            if (status != PXA_STATUS_OK) toast_failure(PXA_MSG_STATUS_INSTALL_FAILED, status);
            return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
        } else if (app.screen == STORE_SCREEN_DOWNLOADS &&
                   index < app.download_count && action == 5u) {
            (void)pxa_store_manage(PXA_STORE_DELETE_REQUEST, STORE_REQUEST_DELETE,
                                   app.downloads[index].filename,
                                   app.packet, sizeof(app.packet));
            return PXA_EVENT_HANDLED;
        } else if (app.screen == STORE_SCREEN_DOWNLOADS &&
                   index >= app.download_count &&
                   index < app.download_count + app.failed_count && action == 3u) {
            const uint8_t failed = (uint8_t)(index - app.download_count);
            for (uint8_t next = failed + 1u; next < app.failed_count; ++next)
                copy_text(app.failed_apps[next - 1u], STORE_MAX_APP_ID,
                          app.failed_apps[next]);
            --app.failed_count;
            return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
        }
        return PXA_EVENT_HANDLED;
    }
    if (ui_event.node == NODE_FORMAT_BUTTON) {
        if (app.busy || app.downloading || !app.detail_ready) return PXA_EVENT_HANDLED;
        app.preferred_format = app.detail.package_format == STORE_FORMAT_WASM ? STORE_FORMAT_AOT : STORE_FORMAT_WASM;
        ++app.detail_revision;
        app.install_feedback = 0;
        app.detail_scroll = 0;
        if (!start_detail_fetch()) return fail_detail(STORE_ERROR_UNAVAILABLE) ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
        return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
    }
    if (ui_event.node == NODE_INSTALL_BUTTON) {
        if (install_pending() || app.busy || !app.detail_ready) return PXA_EVENT_HANDLED;
        const store_app_t *item = detail_item();
        if (installed_for(item) != NULL && !has_update(item) && app.preferred_format == STORE_FORMAT_AUTO) {
            launch_item(item);
            return PXA_EVENT_HANDLED;
        }
        copy_text(app.completed_app_id, sizeof(app.completed_app_id), item->app_id);
        app.completed_identity[0]=0;
        (void)item_identity(item,app.completed_identity);
        app.install_feedback = 1;
        store::media_pause(true);
        if (store_client_download_ticket_reusable(item->download_ticket_url,
            app.detail_seen_at, now, time(nullptr))) {
            const int32_t status = send_package_request();
            if (status != PXA_STATUS_OK) {
                app.install_feedback = 3;
                toast_failure(PXA_MSG_STATUS_INSTALL_FAILED, status);
            }
            return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
        }
        app.install_refresh = 1;
        if (!start_detail_fetch()) {
            app.install_feedback = 3;
            app.install_refresh = 0;
            app.busy = 0;
            toast_failure(PXA_MSG_STATUS_INSTALL_FAILED, PXA_STATUS_UNAVAILABLE);
        }
        return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
    }
    if (card_index >= 0) {
        uint8_t index = uint8_t(card_index);
        app.selected = index;
        app.preferred_format = STORE_FORMAT_AUTO;
        app.detail = *store_catalog_at_const(&app.catalog, index);
        ++app.detail_revision;
        app.detail_ready = 0;
        app.detail_state = STORE_IDLE;
        app.gallery = {};
        app.screenshot = 0;
        app.technical_expanded = 0;
        app.detail_scroll = 0;
        app.install_feedback = 0;
        app.install_refresh = 0;
        app.screen = STORE_SCREEN_DETAIL;
        app.update_detail_target = 0;
        if (restore_recent_detail()) return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
        if (app.busy) return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
        (void)start_detail_fetch();
        return render() ? PXA_EVENT_HANDLED : PXA_STATUS_INTERNAL;
    }
    return PXA_EVENT_UNHANDLED;
}

extern "C" int32_t pxa_app_on_event(const uint8_t *event, uint32_t length) {
    const uint64_t now = account_now();
    const int32_t result = store_on_event(event, length, now);
    store::media_pause(app.background || install_pending());
    account.network(app.client.has_network_permission ? app.client.network_permission : 0, now);
    if (account_return_detail && account.authenticated() && app.screen == STORE_SCREEN_ACCOUNT) {
        app.screen = STORE_SCREEN_DETAIL;
        account_return_detail = false;
        account.changed = true;
    }
    account.target((app.screen == STORE_SCREEN_DETAIL && app.detail_ready) ||
                   account_return_detail ? &app.detail : nullptr, now);
    bool ok = true;
    if (account.changed) {
        account.changed = false;
        if (app.screen == STORE_SCREEN_ACCOUNT || app.screen == STORE_SCREEN_DETAIL) ok = render();
    }
    static uint16_t previous_period;
    uint16_t period = account.clock_period();
    if (!app.background && (app.transport_retry_at || app.install_retry_at || app.client.stream_waiting))
        period = app.client.stream_waiting ? 24 : 50;
    if (!app.background && (app.catalog_media_at || app.download_paint_at))
        period = period ? std::min<uint16_t>(period, 25) : 25;
    if (previous_period != period) {
        if (pxa_clock_set_period(period) == PXA_STATUS_OK) previous_period = period;
    }
    return ok ? result : PXA_STATUS_INTERNAL;
}

extern "C" void pxa_app_stop(uint32_t reason) {
    (void)reason;
    account.stop();
    store_search_image_stop();
    store::media_stop();
    if (app.client.body_handle) (void)store_client_close_body(&app.client);
    std::free(app.body);
    app.body = nullptr;
    app.body_capacity = 0;
}
