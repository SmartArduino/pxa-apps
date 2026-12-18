// SPDX-License-Identifier: MIT
#include "../main.cpp"
#include <cassert>
static unsigned back_requests = 0, storage_writes = 0, control_calls = 0;
static bool reject_frame = false, reject_patch = false;
static unsigned replacements = 0, removals = 0;
extern "C" int32_t pxa_call(uint32_t op, uint64_t, const uint8_t *data, uint32_t len) {
  if (op == (PXA_UI_TX_BEGIN << 16 | PXA_UI_SERVICE) && len == 20) {
    if (data[16] == PXA_UI_TRANSACTION_REPLACE_SURFACE)
      ++replacements;
    if (reject_patch && data[16] == PXA_UI_TRANSACTION_PATCH) {
      reject_patch = false;
      return PXA_STATUS_WOULD_BLOCK;
    }
  }
  if (op == (PXA_UI_TX_WRITE << 16 | PXA_UI_SERVICE) && len >= 12 &&
      data[4] == PXA_UI_COMMAND_REMOVE && pxa_read_u32(data + 8) == SearchInput)
    ++removals;
  if (op == (PXA_UI_CANVAS_PRESENT << 16 | PXA_UI_SERVICE) && reject_frame) {
    reject_frame = false;
    return PXA_STATUS_WOULD_BLOCK;
  }
  ++control_calls;
  if (op == (PXA_WINDOW_REQUEST_BACK << 16 | PXA_WINDOW_SERVICE))
    ++back_requests;
  if (op == (PXA_STORAGE_SET << 16 | PXA_STORAGE_SERVICE))
    ++storage_writes;
  return 0;
}
extern "C" int32_t pxa_io(uint64_t, uint32_t, uint8_t *, uint32_t) {
  return PXA_STATUS_WOULD_BLOCK;
}
static void tap_search_button() {
  assert(scene.find(140, 122) == Submit);
  for (uint8_t phase : {PXA_POINTER_DOWN, PXA_POINTER_UP}) {
    uint8_t event[96]{}, body[36]{};
    uint32_t n = 0;
    pxa_store_u32(body, 1);
    pxa_store_u32(body + 4, 2);
    pxa_store_u32(body + 8, scene.ui_generation);
    pxa_store_u16(body + 12, PXA_UI_EVENT_POINTER_KIND);
    body[25] = phase;
    pxa_store_u32(body + 28, 140);
    pxa_store_u32(body + 32, 122);
    assert(pxa_build_message(event, sizeof(event), PXA_UI_SERVICE, PXA_UI_EVENT,
                             0, body, sizeof(body), &n));
    assert(pxa_app_on_event(event, n) == PXA_EVENT_HANDLED);
  }
}
static void test_search_frames() {
  view = 0;
  render();
  const auto roots = replacements;
  click(SearchOpen);
  render();
  assert(scene.input_mode);
  std::strcpy(draft, "海");
  tap_search_button();
  assert(view == 1 && !scene.input_mode && job == Search);
  assert(removals == 1 && replacements == roots);
  assert(!scene.find(55, 96));
  const char songs[] = R"({"result":{"songs":[{"id":42,"name":"海风"}]}})";
  std::memcpy(json_data, songs, sizeof(songs) - 1);
  json_size = sizeof(songs) - 1;
  job_done();
  assert(count == 1 && results_pending);
  reject_frame = true;
  render();
  assert(dirty && results_pending && !scene.find(55, 96) && !have_current);
  // Press A before the retry. Dispatch can redraw, but may not start a song.
  uint8_t buttons[32]{}, event[96]{};
  uint32_t event_size = 0;
  pxa_store_u32(buttons, 1);
  pxa_store_u32(buttons + 4, 1);
  pxa_store_u32(buttons + 8, scene.ui_generation);
  pxa_store_u16(buttons + 12, PXA_UI_EVENT_CONTROLLER_STATE_KIND);
  buttons[25] = 1;
  pxa_store_u32(buttons + 28, PXA_CONTROLLER_A);
  assert(pxa_build_message(event, sizeof(event), PXA_UI_SERVICE, PXA_UI_EVENT,
                           0, buttons, sizeof(buttons), &event_size));
  assert(pxa_app_on_event(event, event_size) == PXA_EVENT_HANDLED);
  assert(view == 1 && !have_current && last_buttons == PXA_CONTROLLER_A);
  last_buttons = 0;
  assert(!dirty && !results_pending && scene.find(55, 96) == TrackBase);
  assert(std::search(scene.data, scene.data + scene.frame.length,
                     tracks[0].name, tracks[0].name + std::strlen(tracks[0].name),
                     [](uint8_t a, char b) { return a == uint8_t(b); }) !=
         scene.data + scene.frame.length);
  click(SearchOpen);
  render();
  assert(scene.input_mode);
  reject_patch = true;
  tap_search_button();
  assert(!reject_patch && !scene.input_mode && replacements == roots + 1);
  assert(!simple_results && !scene.find(55, 96));
  const char empty[] = R"({"result":{"songs":[]}})";
  std::memcpy(json_data, empty, sizeof(empty) - 1);
  json_size = sizeof(empty) - 1;
  job_done();
  render();
  assert(!count && !results_pending && !scene.find(55, 96) &&
         std::strstr(catalog_status, "没有找到歌曲"));
  cancel_job();
  draft[0] = 0;
}
int main() {
  test_search_frames();
  view = 0;
  click(SearchOpen);
  assert(view == 3 && search_return_view == 0);
  // A text update edits the draft. Only READY from the active input submits.
  scene.ui_generation = 13;
  background = true; // exercise event dispatch without opening a real canvas
  auto input_event = [](uint32_t generation, uint16_t kind, const char *text) {
    uint8_t bytes[96]{}, body[48]{};
    uint32_t size = 0;
    pxa_store_u32(body, 1);
    pxa_store_u32(body + 4, 20);
    pxa_store_u32(body + 8, generation);
    pxa_store_u16(body + 12, kind);
    std::memcpy(body + 24, text, std::strlen(text));
    assert(pxa_build_message(bytes, sizeof(bytes), PXA_UI_SERVICE, PXA_UI_EVENT,
                             0, body, 24 + std::strlen(text), &size));
    assert(pxa_app_on_event(bytes, size) == PXA_EVENT_HANDLED);
  };
  input_event(13, PXA_UI_EVENT_ACTION_KIND, "");
  assert(empty_search && view == 3);
  input_event(13, PXA_UI_EVENT_TEXT_KIND, "晴天");
  assert(!empty_search && view == 3);
  input_event(12, PXA_UI_EVENT_ACTION_KIND, "");
  assert(view == 3);
  input_event(13, PXA_UI_EVENT_ACTION_KIND, "");
  assert(view == 1 && job == Search);
  input_event(13, PXA_UI_EVENT_TEXT_KIND, "过期");
  assert(!std::strcmp(draft, "晴天"));
  cancel_job();
  assert(std::strstr(catalog_status, "中断"));
  view = 3;
  job_cooldown = UINT64_MAX;
  click(Submit);
  assert(view == 1 && job == None && std::strstr(catalog_status, "频繁"));
  job_cooldown = 0;
  background = false;
  assert(view == 1 && !std::strcmp(query, "晴天"));
  count = 2;
  tracks[0].id = 1;
  tracks[1].id = 2;
  focus = 1;
  scroll.layout(77, 193, 48, 12);
  scroll.offset = scroll.target = 88;
  choose(tracks[1]);
  assert(view == 4 && player_return_view == 1);
  click(ShowLyrics);
  assert(view == 5);
  click(Back);
  assert(view == 4);
  click(Back);
  assert(view == 1 && focus == 1 && scroll.offset == 88 && count == 2);
  click(SearchOpen);
  assert(view == 3 && search_return_view == 0);
  search();
  assert(view == 1);
  click(Back);
  assert(view == 3);
  click(Back);
  assert(view == 0);
  view = 2;
  click(SearchOpen);
  assert(search_return_view == 2);
  click(Back);
  assert(view == 2);
  click(Back);
  assert(view == 0);
  uint8_t event[32]{};
  uint32_t n = 0;
  assert(pxa_build_message(event, sizeof(event), PXA_WINDOW_SERVICE,
                           PXA_WINDOW_BACK_REQUESTED, 0, nullptr, 0, &n));
  view = 4;
  player_return_view = 1;
  dirty = false;
  assert(pxa_app_on_event(event, n) == PXA_EVENT_HANDLED && view == 1);
  view = 0;
  assert(pxa_app_on_event(event, n) == PXA_EVENT_UNHANDLED);
  click(Back);
  assert(back_requests == 1);
  view = 1;
  player_return_view = 2;
  choose(tracks[0], true);
  assert(view == 1 && player_return_view == 2);
  view = 5;
  choose(tracks[1], true);
  assert(view == 5 && player_return_view == 2);
  // A list tap on the active song reopens the player without touching the
  // current session, queued samples, pending metadata or playback queue.
  view = 1;
  count = 2;
  tracks[1] = current;
  have_current = want_play = true;
  paused = false;
  audio = UINT64_C(0x10000000b);
  stream = UINT64_C(0x100000007);
  cover = UINT64_C(0x10000000d);
  job_token = 999;
  position = 42321;
  played_frames = 123456;
  sent_frames = 125000;
  queue_count = 2;
  queue_index = 1;
  queue[0].id = 777;
  scene.initialized = 1;
  auto before_calls = control_calls;
  click(TrackBase + 1);
  assert(view == 4 && player_return_view == 1 && position == 42321 &&
         played_frames == 123456 && sent_frames == 125000 && !paused &&
         audio == UINT64_C(0x10000000b) && stream == UINT64_C(0x100000007) &&
         cover == UINT64_C(0x10000000d) && job_token == 999 &&
         queue_count == 2 && queue_index == 1 && queue[0].id == 777 &&
         control_calls == before_calls && scene.initialized);
  assert(navigate_back() && view == 1 && scene.initialized);
  paused = true;
  click(TrackBase + 1);
  assert(view == 4 && paused && position == 42321 &&
         control_calls == before_calls);
  assert(!storage_writes);
  std::puts("music: system/controller/toolbar back, lyrics -> player -> search "
            "results -> search -> origin, scroll/focus retention and "
            "current-song reopen preserves session and pause state passed");
}
