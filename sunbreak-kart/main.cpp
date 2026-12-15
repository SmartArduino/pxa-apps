#include "../common/pocket-play/runtime.hpp"
#include "../common/pocket-studio/studio.hpp"
#include "audio.hpp"
#include "scene.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>

namespace game {
namespace {
using namespace pocket;
using namespace coast;
#include "kart_ui.inc"
constexpr auto navy = rgb(21, 44, 56), teal = rgb(26, 87, 94), gold = rgb(255, 195, 65);
constexpr auto cream = rgb(255, 244, 213), mint = rgb(152, 222, 205), red = rgb(238, 98, 64);
enum class Page { grid, garage, driving, finish };
enum class Mode : uint8_t { race, cup, trial, stunt, count };
Page page = Page::grid;
Mode mode = Mode::race;
Race race;
Camera camera = Camera::chase;
int detail = 1, slow_frames = 0, fast_frames = 0;
unsigned display_units = 0;
int refresh_frames = 0;
bool fast_refresh = false;
int track = 0, clock_units = 0;
uint32_t records[course_count]{};
uint32_t trial_records[course_count]{};
uint32_t stunt_records[course_count]{};
uint8_t cup_best[course_count / 2]{};
Car selected_car = Car::sunbreak, garage_car = Car::sunbreak, newly_unlocked = Car::count;
Course preview;
int cup_round = 0, cup_position = 0, cup_points[drivers]{};
V look;
bool rear_view = false;
Control finger;
bool touch_steering = false;
float touch_travel = 0;
bool best = false, help = false;
enum class Pad { free, joystick, gas, brake, drift };
enum class GasGesture : uint8_t { undecided, steer, drift };
constexpr int joystick_x = 48, joystick_bottom = 47, joystick_radius = 37, joystick_travel = 26;
struct Touch {
  Pad pad;
  uint32_t id;
  int anchor, y0, x, y;
  GasGesture gesture;
};
Touch contacts[4]{};
void image_at(const studio::Image &im, int x, int y, int w = 0, int h = 0) {
  studio::picture_region(x, y, w ? w : im.width, h ? h : im.height, im, 0, 0, im.width, im.height, 0, true);
}
int middle_x() { return (WIDTH - 288) / 2; }
int middle_y() { return (HEIGHT - 224) / 2; }
int menu_y() { return HEIGHT > 224 ? (HEIGHT - 180) / 2 : 32; }
void release_pads() {
  for (auto &c : contacts)
    c = {};
  finger = {};
  touch_steering = false;
  touch_travel = 0;
}
Control racing_pedals(const Sticks &analog) {
  Control in = finger;
  if (held(Key::A) || held(Key::UP)) in.throttle = 1;
  if (held(Key::DOWN) || held(Key::L)) in.brake = 1;
  if (!in.brake && !in.throttle && (analog.present & 1)) {
    const float pedal = stick_pedal(analog.left_x, analog.left_y);
    in.throttle = std::max(0.f, -pedal);
    in.brake = std::max(0.f, pedal);
  }
  in.drift |= held(Key::B) || held(Key::R);
  return in;
}
float steering_travel(const Sticks &analog) {
  if (touch_steering) return touch_travel;
  if (analog.present & 1)
    return analog.left_x / (analog.left_x < 0 ? 32768.f : 32767.f);
  return float(int(held(Key::RIGHT)) - int(held(Key::LEFT)));
}
float yaw = 0;

const char *car_name(Car car) {
  constexpr const char *en[] = {"SUNBREAK 7", "TIDECUTTER", "CANYON FOX", "GALE GT"};
  constexpr const char *zh[] = {"晴湾七号", "青潮", "赤岩狐", "疾风 GT"};
  return tr(en[int(car)], zh[int(car)]);
}
int silver_trials() {
  int count = 0;
  for (int i = 0; i < course_count; ++i)
    count += trial_records[i] && trial_records[i] <= unsigned(silver_trial_seconds[i] * 1000);
  return count;
}
bool unlocked(Car car) {
  switch (car) {
  case Car::sunbreak: return true;
  case Car::tide: return *std::max_element(cup_best, cup_best + std::size(cup_best)) >= 12;
  case Car::canyon: return *std::max_element(stunt_records, stunt_records + course_count) >= stunt_silver;
  case Car::gale: return silver_trials() >= 2;
  default: return false;
  }
}
const char *course_name() {
  switch (track) {
  case 1: return tr("SWITCHBACK COVE", "回旋海湾");
  case 2: return tr("REDSTONE CANYON", "红岩峡谷");
  case 3: return tr("PINEWIND RIDGE", "松风高地");
  default: return tr("LIGHTHOUSE BAY", "灯塔海岸");
  }
}
const char *mode_name() {
  if (mode == Mode::cup)
    return track < 2 ? tr("COASTAL CUP", "晴湾杯") : tr("HIGHLAND CUP", "高地杯");
  if (mode == Mode::trial) return tr("TIME TRIAL", "计时挑战");
  if (mode == Mode::stunt) return tr("STUNT RUN", "特技挑战");
  return tr("QUICK RACE", "单场竞速");
}
uint32_t &course_record() { return mode == Mode::trial ? trial_records[track] : records[track]; }
void time_text(char *out, size_t n, uint32_t ms) {
  std::snprintf(out, n, "%u:%02u.%02u", unsigned(ms / 60000), unsigned(ms / 1000 % 60),
                unsigned(ms / 10 % 100));
}
void centered(int x, int y, const char *s, uint16_t color, int scale = 1) {
  int span = text_width(s, scale) + 12;
  studio::label(x - span / 2, y, span, s, color, scale, 1);
}
void tint(int x, int y, int w, int h) { studio::round_alpha(x, y, w, h, 0, navy, 155); }
void badge(int x, int y, int size) {
  if (track < 2) {
    const auto &im = track ? cove_badge : lighthouse_badge;
    studio::picture_region(x, y, size, size, im, 0, 0, im.width, im.height, 0, true);
    return;
  }
  studio::round_alpha(x + 2, y + 2, size - 4, size - 4, size / 4,
                      track == 2 ? rgb(159, 83, 50) : teal, 255);
  const Course &layout = page == Page::finish ? race.course : preview;
  const float scale = float(size - 9) / 145.f;
  for (int i = 0; i < sections; i += 4) {
    const V a = layout.nodes[i].p, b = layout.nodes[(i + 4) % sections].p;
    line(x + size / 2 + int(a.x * scale), y + size / 2 - int(a.z * scale),
         x + size / 2 + int(b.x * scale), y + size / 2 - int(b.z * scale), cream);
  }
}
// Preserve the printed end caps while stretching the unmarked center of each
// enamel button.
void plate(int x, int y, int w, int h, bool active = false) {
  const auto &im = active ? gold_plate : blue_plate;
  constexpr int cap = 32;
  const int edge = std::min(w / 3, cap * h / im.height);
  studio::picture_region(x, y, edge, h, im, 0, 0, cap, im.height, 0, true);
  studio::picture_region(x + edge, y, w - 2 * edge, h, im, cap, 0, im.width - 2 * cap, im.height, 0, true);
  studio::picture_region(x + w - edge, y, edge, h, im, im.width - cap, 0, cap, im.height, 0, true);
}
void framed_panel(int x, int y, int w, int h) {
  rect(x, y, w, h, navy);
  rect(x, y, w, 2, mint);
  rect(x + 4, y + h - 2, w - 8, 1, teal);
}
void speaker(int x) {
  rect(x - 8, 12, 3, 5, cream);
  for (int i = 0; i < 5; ++i)
    rect(x - 5 + i, 12 - i, 1, 5 + i * 2, cream);
  if (sound::enabled) {
    line(x + 2, 10, x + 5, 14, gold);
    line(x + 5, 14, x + 2, 18, gold);
  } else {
    line(x + 2, 11, x + 7, 17, red);
    line(x + 7, 11, x + 2, 17, red);
  }
}
void toggle_sound() {
  sound::enabled = !sound::enabled;
  log(sound::enabled ? "Kart: audio on" : "Kart: audio off");
  save();
  redraw();
}
void chevron(int x, int y, int sign, uint16_t color) {
  for (int w = 0; w < 3; ++w) {
    line(x - 3 * sign + w, y - 4, x + sign + w, y, color);
    line(x + sign + w, y, x - 3 * sign + w, y + 4, color);
  }
}
void choose(int direction) {
  if (mode == Mode::cup) track = (track + 2) % course_count;
  else track = (track + direction + course_count) % course_count;
  if (track >= 2) preview.build(track);
  save();
  redraw();
}
void choose_mode(int step) {
  constexpr int count = int(Mode::count);
  mode = Mode((int(mode) + step + count) % count);
  save();
  redraw();
}
void switch_camera() {
  camera = Camera((int(camera) + 1) % 3);
  save();
  redraw();
}
void begin() {
  if (mode == Mode::cup)
    track = (track / 2) * 2 + cup_round;
  const auto style = mode == Mode::stunt ? RaceStyle::stunt :
                     mode == Mode::trial ? RaceStyle::time_trial : RaceStyle::competitive;
  race.start(track, style, selected_car);
  page = Page::driving;
  yaw = race.k[0].yaw;
  look = {};
  rear_view = false;
  clock_units = 0;
  display_units = 0;
  release_pads();
  help = false;
  best = false;
  newly_unlocked = Car::count;
  sound::racing = true;
  sound::beep(392, 90);
  redraw();
}
void new_race() {
  cup_round = cup_position = 0;
  for (auto &points : cup_points) points = 0;
  begin();
}
bool has_next_round() { return mode == Mode::cup && cup_round == 0; }
void next_race() {
  if (has_next_round()) {
    ++cup_round;
    begin();
  } else new_race();
}
void open_garage() {
  garage_car = selected_car;
  page = Page::garage;
  redraw();
}
void choose_car() {
  if (!unlocked(garage_car)) {
    sound::beep(240, 90);
    return;
  }
  selected_car = garage_car;
  page = Page::grid;
  sound::beep(660, 80);
  save();
  redraw();
}
void garage() {
  studio::raster_backdrop(cover_pixels(), cover_width, cover_height, 0, navy);
  const int x = middle_x(), y = middle_y();
  const bool available = unlocked(garage_car);
  const auto &spec = car_specs[int(garage_car)];
  const auto paint = rgb((spec.paint >> 16) & 255, (spec.paint >> 8) & 255, spec.paint & 255);
  framed_panel(x + 8, y + 26, 272, 183);
  centered(x + 144, y + 31, tr("GARAGE", "车库"), mint);
  centered(x + 144, y + 46, car_name(garage_car), gold, 2);
  studio::raster(x + 17, y + 67, garage_width, garage_height, garage_preview(garage_car),
                 garage_width, garage_height);
  const char *labels[] = {tr("TOP SPEED", "极速"), tr("ACCELERATION", "加速"), tr("GRIP", "抓地")};
  const unsigned values[] = {spec.speed_bar, spec.launch_bar, spec.grip_bar};
  for (int i = 0; i < 3; ++i) {
    const int row = y + 73 + 26 * i;
    studio::label(x + 161, row, 101, labels[i], cream, 1, 0);
    for (unsigned j = 0; j < 5; ++j)
      rect(x + 161 + int(j) * 19, row + 13, 16, 4, j < values[i] ? paint : teal);
  }
  char requirement[80];
  const char *message = tr("READY TO RACE", "可以出赛");
  if (garage_car == selected_car) {
    message = tr("CURRENT KART", "当前赛车");
  } else if (!available) {
    switch (garage_car) {
    case Car::tide:
      std::snprintf(requirement, sizeof(requirement), tr("CUP POINTS  %u / 12", "任一杯赛积分  %u / 12"),
                    unsigned(std::max(cup_best[0], cup_best[1])));
      break;
    case Car::canyon:
      std::snprintf(requirement, sizeof(requirement), tr("STUNT BEST  %u / 850", "特技单场最高  %u / 850"),
                    unsigned(*std::max_element(stunt_records, stunt_records + course_count)));
      break;
    default:
      std::snprintf(requirement, sizeof(requirement), tr("SILVER TRIAL COURSES  %d / 2", "计时银牌及以上赛道  %d / 2"),
                    silver_trials());
      break;
    }
    message = requirement;
  }
  centered(x + 144, y + 156, message, available ? mint : cream);
  for (int i = 0; i < car_count; ++i) {
    const int button = x + 104 + i * 21;
    const unsigned body = car_specs[i].paint;
    const auto color = rgb((body >> 16) & 255, (body >> 8) & 255, body & 255);
    if (i == int(garage_car)) outline(button - 2, y + 174, 17, 14, gold);
    rect(button, y + 176, 13, 10, color);
    if (!unlocked(Car(i))) {
      rect(button + 4, y + 180, 5, 4, navy);
      outline(button + 5, y + 178, 3, 4, navy);
    }
  }
  plate(x + 17, y + 190, 69, 16);
  centered(x + 51, y + 194, tr("B BACK", "B 返回"), cream);
  plate(x + 188, y + 190, 82, 16, available);
  centered(x + 229, y + 194, available ? tr("A EQUIP", "A 选用") : tr("LOCKED", "未解锁"),
           available ? navy : mint);
}
void grid() {
  const int y = HEIGHT - 67;
  studio::raster_backdrop(cover_pixels(), cover_width, cover_height, 67, navy);
  image_at(wordmark, 5, 5);
  const int mode_y = y - 33;
  plate(WIDTH - 160, mode_y, 155, 27);
  centered(WIDTH - 82, mode_y + 8, mode_name(), gold);
  plate(6, mode_y, 99, 27);
  centered(55, mode_y + 8, tr("Y  GARAGE", "Y  车库"), mint);
  rect(0, y - 3, WIDTH, 3, gold);
  badge(6, y + 2, 45);
  char course_number[28];
  std::snprintf(course_number, sizeof(course_number), "%s %02d / %02d", tr("COURSE", "赛道"),
                track + 1, course_count);
  studio::label(58, y + 7, WIDTH - 181, mode == Mode::cup ? tr("TWO RACES", "两站积分赛") :
                mode == Mode::stunt ? tr("TWO LAPS | SCORE", "两圈特技计分") : course_number, mint, 1, 0);
  studio::label(57, y + 23, WIDTH - 178, mode == Mode::cup ?
                (track < 2 ? tr("BAY SERIES", "海岸双站") : tr("RIDGE SERIES", "高地双站")) : course_name(),
                cream, english() ? 1 : 2, 0);
  chevron(WIDTH - 117, y + 26, -1, gold);
  chevron(WIDTH - 102, y + 26, 1, gold);
  plate(WIDTH - 91, y + 12, 88, 32, true);
  centered(WIDTH - 48, y + 19, tr("RACE", "发车"), navy, 2);
  rect(8, HEIGHT - 18, WIDTH - 16, 1, teal);
  text(11, HEIGHT - 14, tr("X  CONTROLS", "X  操作说明"), mint);
  const uint32_t record = mode == Mode::cup ? cup_best[track / 2] :
                          mode == Mode::stunt ? stunt_records[track] : course_record();
  if (record) {
    char s[16];
    if (mode == Mode::cup || mode == Mode::stunt) std::snprintf(s, sizeof(s), "%u PT", unsigned(record));
    else time_text(s, sizeof(s), record);
    studio::label(WIDTH - 140, HEIGHT - 14, 128, s, gold, 1, 2);
  }
  if (help) {
    int x = middle_x() + 11, top = middle_y() + 38;
    framed_panel(x, top, 266, 150);
    centered(x + 133, top + 8, tr("DRIVING", "驾驶操作"), gold, 2);
    if (mode == Mode::stunt) {
      text(x + 10, top + 34, tr("SCORE WITH DRIFTS, PADS AND TRICKS", "漂移、加速带、跳台特技都可得分"), cream);
      text(x + 10, top + 49, tr("CHAIN MOVES IN 7.5S FOR UP TO ×3", "7.5 秒内接续得分，最高三倍"), cream);
    } else {
      text(x + 10, top + 34, tr("DRAG THE STICK OR GAS TO STEER", "拖动左下摇杆，或按住油门滑动转向"), cream);
      text(x + 10, top + 49, tr("AIR TRICK: TAP DRIFT AFTER TAKEOFF", "冲上跳台后，点青键或按 B / R 特技"), cream);
    }
    text(x + 10, top + 64, tr("LEFT STICK STEERS / DPAD ON PAD-ONLY", "左摇杆按幅度转向，无摇杆用十字键"), mint);
    text(x + 10, top + 79, tr("RIGHT STICK LOOK / Y CAMERA", "右摇杆看四周，Y 切换镜头"), mint);
    text(x + 10, top + 94, tr("A GAS / L BRAKE / B OR R DRIFT", "A 油门，L 刹车，B / R 漂移"), mint);
    text(x + 10, top + 109, tr("X ITEM / LOOK BACK + X REAR THROW", "X 道具，回头看时按 X 向后投浮标"), mint);
    centered(x + 133, top + 133, tr("TAP TO CLOSE", "轻触返回"), gold);
  }
}

void map() {
  int x = 4, y = 38;
  tint(x, y, 45, 39);
  auto map_x = [&](V v) { return x + 22 + int(v.x * .29f); };
  auto map_y = [&](V v) { return y + 19 - int(v.z * .29f); };
  for (int i = 0; i < sections; i += 3) {
    V a = race.course.nodes[i].p, b = race.course.nodes[(i + 3) % sections].p;
    line(map_x(a), map_y(a), map_x(b), map_y(b), cream);
  }
  for (int i = race.entrants - 1; i >= 0; --i) {
    V v = race.k[i].p;
    rect(map_x(v) - 1, map_y(v) - 1, 3, 3, i ? red : gold);
  }
}
// Fast-changing readouts are drawn into the scene, keeping the native text
// overlay stable.
void digit(int x, int y, int value, int w, int h, int stroke, uint16_t color) {
  constexpr uint8_t segments[] = {0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f};
  unsigned mask = segments[value % 10];
  int middle = h / 2;
  if (mask & 0x01)
    rect(x + stroke, y, w - 2 * stroke, stroke, color);
  if (mask & 0x02)
    rect(x + w - stroke, y + stroke, stroke, middle - stroke, color);
  if (mask & 0x04)
    rect(x + w - stroke, y + middle + 1, stroke, h - middle - stroke - 1, color);
  if (mask & 0x08)
    rect(x + stroke, y + h - stroke, w - 2 * stroke, stroke, color);
  if (mask & 0x10)
    rect(x, y + middle + 1, stroke, h - middle - stroke - 1, color);
  if (mask & 0x20)
    rect(x, y + stroke, stroke, middle - stroke, color);
  if (mask & 0x40)
    rect(x + stroke, y + middle, w - 2 * stroke, stroke, color);
}
void hud() {
  const bool stunt = mode == Mode::stunt;
  const int lap = std::min(race.completed_laps + 1, race.lap_goal);
  plate(2, 3, 101, 31);
  if (race.entrants == 1)
    text(16, 13, stunt ? tr("STUNT", "特技") : tr("TRIAL", "计时"), gold);
  else {
    digit(29, 8, race.position(0), 13, 20, 3, gold);
    text(44, 15, "/4", cream);
  }
  text(65, 8, "LAP", mint);
  const char lap_label[] = {char('0' + lap), '/', char('0' + race.lap_goal), 0};
  text(65, 20, lap_label, cream);
  map();
  const auto &k = race.k[0];
  tint(4, 80, 45, 15);
  text(8, 83, "C", gold);
  digit(22, 83, k.coins / 10, 7, 9, 1, gold);
  digit(31, 83, k.coins, 7, 9, 1, gold);
  const int cx = WIDTH / 2, bottom = HEIGHT;
  tint(cx - 31, 4, 62, 17);
  int seconds = int(race.time);
  if (seconds >= 600)
    digit(cx - 26, 7, seconds / 600, 8, 12, 2, cream);
  digit(cx - 16, 7, seconds / 60, 8, 12, 2, cream);
  rect(cx - 6, 10, 2, 2, gold);
  rect(cx - 6, 15, 2, 2, gold);
  digit(cx + 1, 7, seconds % 60 / 10, 8, 12, 2, cream);
  digit(cx + 12, 7, seconds % 10, 8, 12, 2, cream);
  if (stunt) {
    char score[26];
    if (race.stunt.combo > 1 && race.time < race.stunt.until)
      std::snprintf(score, sizeof(score), "%d PT  ×%d", race.stunt.score, race.stunt.combo);
    else
      std::snprintf(score, sizeof(score), "%d PT", race.stunt.score);
    plate(cx - 52, 24, 104, 20);
    centered(cx, 28, score, gold);
  }
  const auto analog = sticks();
  const float travel = page == Page::driving ? steering_travel(analog) : 0.f;
  const int stick_y = bottom - joystick_bottom, r = joystick_radius;
  studio::round_alpha(joystick_x - r, stick_y - r, 2 * r + 1, 2 * r + 1, r, navy, 200);
  studio::round_outline(joystick_x - r, stick_y - r, 2 * r + 1, 2 * r + 1, r, mint);
  rect(joystick_x - joystick_travel, stick_y - 1, 2 * joystick_travel + 1, 3, teal);
  chevron(joystick_x - 26, stick_y, -1, mint);
  chevron(joystick_x + 24, stick_y, 1, mint);
  const int knob_x = joystick_x + int(std::lround(travel * joystick_travel));
  studio::disc(knob_x, stick_y, 10, teal);
  studio::disc(knob_x, stick_y, 7, std::abs(travel) > .13f ? gold : mint);
  const Control pedals = racing_pedals(analog);
  auto pedal = [&](const studio::Image &im, int x, int y, float pressure) {
    int inset = pressure > .06f ? 2 : 0;
    image_at(im, x + inset, y + inset, im.width - inset * 2, im.height - inset * 2);
    if (inset)
      rect(x + 3, y + im.height, std::max(1, int((im.width - 6) * pressure)), 2, gold);
  };
  pedal(gas_icon, WIDTH - 43, bottom - 52, pedals.throttle);
  pedal(brake_icon, WIDTH - 84, bottom - 34, pedals.brake);
  pedal(drift_icon, WIDTH - 41, bottom - 90, pedals.drift);
  int ix = WIDTH - 83, iy = bottom - 85;
  studio::round_alpha(ix, iy, 32, 32, 7, navy, 190);
  const studio::Image *items[] = {nullptr, &turbo_icon, &shield_icon, &buoy_icon, &ring_icon};
  auto icon = mode == Mode::trial && race.trial_boosts ? &turbo_icon : items[int(k.item)];
  if (icon)
    image_at(*icon, ix + 1, iy + 1);
  else if (!stunt) {
    for (int n = 0; n < 2; ++n) {
      int r = 7 + n;
      line(ix + 16 - r, iy + 16, ix + 16, iy + 16 - r, mint);
      line(ix + 16, iy + 16 - r, ix + 16 + r, iy + 16, mint);
      line(ix + 16 + r, iy + 16, ix + 16, iy + 16 + r, mint);
      line(ix + 16, iy + 16 + r, ix + 16 - r, iy + 16, mint);
    }
  }
  if (mode == Mode::trial)
    digit(ix + 22, iy + 21, race.trial_boosts, 7, 9, 1, cream);
  plate(cx - 47, bottom - 24, 94, 21);
  int speed = int(length(race.k[0].velocity) * 3.6f);
  if (speed >= 100)
    digit(cx - 26, bottom - 19, speed / 100, 8, 13, 2, gold);
  if (speed >= 10)
    digit(cx - 16, bottom - 19, speed / 10, 8, 13, 2, gold);
  digit(cx - 6, bottom - 19, speed, 8, 13, 2, gold);
  studio::label(cx + 8, bottom - 18, 29, "KM/H", cream, 1, 0);
  if (k.drift > .12f || k.boost > 0 || k.shield > 0) {
    float fraction = k.boost > 0 ? k.boost / 1.55f : k.shield > 0 ? k.shield / 5.f : k.drift / 1.45f;
    const uint16_t charge_colors[] = {mint, gold, red, rgb(224, 140, 255)};
    text(cx - 24, bottom - 38, k.boost > 0 ? "BOOST" : k.shield > 0 ? "SHIELD" : "DRIFT", cream);
    rect(cx - 32, bottom - 27, 64, 3, navy);
    rect(cx - 32, bottom - 27, int(64 * std::min(1.f, fraction)), 3,
         k.boost > 0 ? gold : k.shield > 0 ? mint : charge_colors[drift_level(k.drift)]);
  }
  if (race.countdown > 0 || race.time < .65f) {
    const char *count = race.countdown <= 0  ? "GO!"
                        : race.countdown > 2 ? "3"
                        : race.countdown > 1 ? "2"
                                             : "1";
    centered(WIDTH / 2, HEIGHT / 3, count, gold, 4);
    if (race.rocket_start)
      centered(WIDTH / 2, HEIGHT / 3 + 32, tr("ROCKET START", "弹射起步"), mint);
  } else if (k.airborne && (k.trick || k.vy > -.9f)) {
    centered(cx, HEIGHT / 3, k.trick ? tr("TRICK!", "空中特技") : tr("B / R  TRICK", "B / R 或点漂移键"), gold);
  } else if (stunt && race.stunt.until - race.time > 5.6f && race.stunt.combo && !k.finish) {
    char bonus[48];
    const char *names[] = {tr("DRIFT", "漂移"), tr("AIR TRICK", "空中特技"), tr("BOOST PAD", "加速带")};
    std::snprintf(bonus, sizeof(bonus), "%s +%d  ×%d", names[int(race.stunt.last)],
                  race.stunt.points, race.stunt.combo);
    plate(cx - 71, HEIGHT / 3 - 3, 142, 20);
    centered(cx, HEIGHT / 3 + 2, bonus, mint);
  } else if (mode == Mode::trial && race.completed_laps && race.time - race.lap_started < 2.8f) {
    char split[18];
    const auto centis = unsigned(std::abs(race.lap_delta) * 100);
    if (race.completed_laps > 1)
      std::snprintf(split, sizeof(split), "%c%u.%02u", race.lap_delta > 0 ? '+' : '-', centis / 100, centis % 100);
    else
      time_text(split, sizeof(split), uint32_t(race.last_lap * 1000));
    tint(cx - 34, 23, 68, 16);
    centered(cx, 25, split, race.lap_delta > 0 ? gold : mint);
  }
}
void results() {
  char s[40];
  int x = middle_x(), y = middle_y();
  framed_panel(x + 38, y + 49, 212, 131);
  badge(x + 202, y + 55, 36);
  if (newly_unlocked != Car::count) {
    std::snprintf(s, sizeof(s), tr("UNLOCKED  %s", "已解锁  %s"), car_name(newly_unlocked));
    plate(x + 39, y + 22, 211, 24, true);
    centered(x + 144, y + 29, s, navy);
  }
  const char *place[] = {"1ST", "2ND", "3RD", "4TH"};
  if (race.entrants > 1)
    text(x + 52, y + 65, place[(mode == Mode::cup && !has_next_round() ? cup_position : race.rank) - 1], gold, 3);
  else {
    int grade = 0;
    if (mode == Mode::stunt)
      grade = (race.stunt.score >= 450) + (race.stunt.score >= stunt_silver) + (race.stunt.score >= 1450);
    else {
      const int silver = silver_trial_seconds[track] * 1000;
      const auto ms = int(race.k[0].finish * 1000);
      grade = (ms <= silver + 13000) + (ms <= silver) + (ms <= silver - 9000);
    }
    const char *medals[] = {"", tr("BRONZE", "铜牌"), tr("SILVER", "银牌"), tr("GOLD", "金牌")};
    const char *medal = medals[grade];
    text(x + 52, y + 70, medal, gold, 2);
  }
  text(x + 135, y + 70, tr("FINISH", "冲线"), cream, 2);
  if (mode == Mode::stunt)
    std::snprintf(s, sizeof(s), "%d PT", race.stunt.score);
  else
    time_text(s, sizeof(s), uint32_t(race.k[0].finish * 1000));
  centered(x + 144, y + 100, s, cream, 2);
  if (mode == Mode::cup) {
    std::snprintf(s, sizeof(s), "%s %d", tr("CUP POINTS", "杯赛积分"), cup_points[0]);
  } else if (mode == Mode::stunt) {
    std::snprintf(s, sizeof(s), "%s %u", tr("BEST", "最高分"), unsigned(stunt_records[track]));
  } else if (!best && mode == Mode::trial) {
    char lap[16];
    time_text(lap, sizeof(lap), uint32_t(race.best_lap * 1000));
    std::snprintf(s, sizeof(s), "%s %s", tr("BEST LAP", "最佳单圈"), lap);
  }
  centered(x + 144, y + 124, mode == Mode::cup || mode == Mode::stunt || (!best && mode == Mode::trial) ? s
                           : best ? tr("NEW BEST", "新的最好成绩") : course_name(), mint);
  plate(x + 45, y + 143, 96, 28);
  centered(x + 93, y + 153, tr("COURSES", "选择赛道"), cream);
  plate(x + 147, y + 143, 96, 28, true);
  centered(x + 195, y + 153, has_next_round() ? tr("NEXT RACE", "下一站") : tr("RACE AGAIN", "再来一场"), navy);
}
} // namespace
const char *title() { return "晴湾卡丁车"; }
const char *app_id() { return "pxa-sunbreak-kart"; }
void init() {
  load_bank();
  load_art();
  sound::load();
  preview.build(track);
  page = Page::grid;
  redraw();
}
void reset() {
  page = Page::grid;
  sound::racing = false;
  help = false;
  release_pads();
  if (track >= 2) preview.build(track);
  redraw();
}
void key(Key key) {
  if (key == Key::SELECT) {
    toggle_sound();
    return;
  }
  if (page == Page::grid) {
    if (help) {
      help = false;
      return;
    }
    if (key == Key::RIGHT || key == Key::LEFT)
      choose(key == Key::RIGHT ? 1 : -1);
    if (key == Key::UP || key == Key::DOWN)
      choose_mode(key == Key::DOWN ? 1 : -1);
    if (key == Key::X)
      help = true;
    if (key == Key::Y)
      open_garage();
    if (key == Key::A)
      new_race();
  } else if (page == Page::garage) {
    if (key == Key::LEFT || key == Key::RIGHT)
      garage_car = Car((int(garage_car) + (key == Key::RIGHT ? 1 : car_count - 1)) % car_count);
    else if (key == Key::A)
      choose_car();
    else if (key == Key::B)
      reset();
  } else if (page == Page::finish) {
    if (key == Key::A)
      next_race();
    if (key == Key::B) {
      reset();
    }
  } else if (key == Key::Y)
    switch_camera();
  else if (key == Key::X && race.use_item(0, rear_view || camera == Camera::reverse || held(Key::DOWN)))
    sound::play(sound::Effect::item);
  else if ((key == Key::B || key == Key::R) && race.perform_trick())
    sound::play(sound::Effect::trick);
}
void pointer(Phase phase, int x, int y) {
  if (phase != Phase::DOWN)
    return;
  if (!help && y < 28 && x >= WIDTH - 63 && x < WIDTH - 28) {
    toggle_sound();
    return;
  }
  if (page == Page::grid) {
    if (help)
      help = false;
    else if (y >= HEIGHT - 100 && y < HEIGHT - 70 && x >= WIDTH - 165)
      choose_mode(1);
    else if (y >= HEIGHT - 100 && y < HEIGHT - 70 && x < 106)
      open_garage();
    else if (y >= HEIGHT - 58 && y < HEIGHT - 18 && x >= WIDTH - 94)
      new_race();
    else if (y >= HEIGHT - 18 && x < WIDTH / 2)
      help = true;
    else if (y >= HEIGHT - 67 && y < HEIGHT - 18 && x < WIDTH - 94)
      choose(x < WIDTH - 110 && x >= WIDTH - 132 ? -1 : 1);
  } else if (page == Page::garage) {
    x -= middle_x();
    y -= middle_y();
    if (y >= 189 && y <= 209) {
      if (x >= 188 && x < 272) choose_car();
      else if (x >= 17 && x < 88) reset();
    } else if (y >= 166 && y < 189 && x >= 101 && x < 185) {
      garage_car = Car((x - 101) / 21);
      redraw();
    }
  } else if (page == Page::finish) {
    x -= middle_x();
    y -= middle_y();
    if (y >= 143 && y <= 174) {
      if (x >= 147 && x <= 244)
        next_race();
      else if (x >= 44 && x < 141)
        reset();
    }
  }
}
bool multi_touch_active() { return page == Page::driving; }
void cancel_contacts() { release_pads(); }
void contact(Phase phase, uint32_t id, int x, int y) {
  Touch *slot = nullptr;
  for (auto &t : contacts)
    if (t.pad != Pad::free && t.id == id)
      slot = &t;
  if (phase == Phase::DOWN) {
    if (slot)
      return;
    if (y < 30 && x >= WIDTH - 96) {
      if (x >= WIDTH - 64)
        switch_camera();
      else
        toggle_sound();
      return;
    }
    Pad pad = Pad::free;
    const int dx = x - joystick_x, dy = y - (HEIGHT - joystick_bottom);
    const int hit_radius = joystick_radius + 5;
    if (dx * dx + dy * dy <= hit_radius * hit_radius)
      pad = Pad::joystick;
    else if (x >= WIDTH - 91 && y >= HEIGHT - 96) {
      if (x >= WIDTH - 50)
        pad = y >= HEIGHT - 55 ? Pad::gas : Pad::drift;
      else if (y >= HEIGHT - 46)
        pad = Pad::brake;
      else {
        if (race.use_item(0, camera == Camera::reverse))
          sound::play(sound::Effect::item);
        redraw();
        return;
      }
    }
    if (pad == Pad::free)
      return;
    if (pad == Pad::drift && race.perform_trick())
      sound::play(sound::Effect::trick);
    for (auto &t : contacts)
      if (t.pad == pad)
        return;
    for (auto &t : contacts)
      if (t.pad == Pad::free) {
        slot = &t;
        break;
      }
    if (!slot)
      return;
    *slot = {pad, id, x, y, x, y, GasGesture::undecided};
  }
  if (!slot)
    return;
  if (phase == Phase::UP || phase == Phase::CANCEL)
    *slot = {};
  else {
    slot->x = x;
    slot->y = y;
    if (slot->pad == Pad::gas && slot->gesture == GasGesture::undecided) {
      const int horizontal = std::abs(x - slot->anchor), up = slot->y0 - y;
      if (up >= 18 && up > horizontal) {
        slot->gesture = GasGesture::drift;
        slot->anchor = x;
      } else if (horizontal >= 8 && horizontal >= std::abs(y - slot->y0)) {
        slot->gesture = GasGesture::steer;
      }
    }
  }
  finger = {};
  touch_steering = false;
  touch_travel = 0;
  const Touch *joystick = nullptr;
  Touch *gas = nullptr;
  for (auto &t : contacts) {
    if (t.pad == Pad::joystick)
      joystick = &t;
    if (t.pad == Pad::gas) {
      finger.throttle = true;
      gas = &t;
      finger.drift |= t.gesture == GasGesture::drift;
    }
    if (t.pad == Pad::brake)
      finger.brake = true;
    if (t.pad == Pad::drift) {
      finger.drift = true;
      finger.throttle = true;
    }
  }
  if (joystick) {
    touch_travel = std::clamp(float(joystick->x - joystick->anchor) / joystick_travel, -1.f, 1.f);
    touch_steering = true;
    if (gas && gas->gesture != GasGesture::undecided) {
      gas->anchor = gas->x;
      if (gas->gesture == GasGesture::steer) {
        gas->y0 = gas->y;
        gas->gesture = GasGesture::undecided;
      }
    }
  } else if (gas && gas->gesture != GasGesture::undecided) {
    touch_travel = std::clamp((gas->x - gas->anchor) / 34.f, -1.f, 1.f);
    touch_steering = std::abs(touch_travel) > .13f;
  }
  if (phase != Phase::MOVE)
    redraw();
}
void tick(uint32_t ms) {
  if (page != Page::driving)
    return;
  const auto analog = sticks();
  Control in = racing_pedals(analog);
  in.steer = steering_response(steering_travel(analog));
  const V orbit = analog.present & 2 ? stick_look(analog.right_x, analog.right_y) : V{};
  look = look + (orbit - look) * std::min(1.f, ms * .013f);
  rear_view = analog.right_y > (rear_view ? 23600 : 27800) && std::abs(orbit.x) < .40f;
  int count = int(std::ceil(race.countdown));
  const int before_coins = race.k[0].coins;
  const int before_tricks = race.tricks, before_laps = race.completed_laps;
  float impact = race.k[0].hit, boost = race.k[0].boost;
  clock_units += int(ms) * 60;
  while (clock_units >= 1000) {
    clock_units -= 1000;
    race.advance(in);
    yaw = wrap(yaw + wrap(race.k[0].yaw - yaw) * .12f);
  }
  if (count != int(std::ceil(race.countdown))) {
    if (race.countdown > 0)
      sound::beep(440, 110);
    else
      sound::play(sound::Effect::green);
  } else if (race.tricks > before_tricks)
    sound::play(sound::Effect::land);
  else if (race.completed_laps > before_laps && !race.k[0].finish)
    sound::play(sound::Effect::lap);
  else if (race.k[0].boost > boost)
    sound::play(sound::Effect::turbo);
  else if (race.k[0].hit > impact && impact <= 0)
    sound::play(sound::Effect::impact);
  else if (race.k[0].coins > before_coins)
    sound::beep(1047, 55);
  if (race.k[0].finish) {
    const Car reward = mode == Mode::cup ? Car::tide : mode == Mode::stunt ? Car::canyon :
                       mode == Mode::trial ? Car::gale : Car::count;
    const bool already_unlocked = unlocked(reward);
    if (mode == Mode::stunt) {
      auto &record = stunt_records[track];
      best = unsigned(race.stunt.score) > record;
      if (best) record = unsigned(race.stunt.score);
    } else {
      const auto time = uint32_t(race.k[0].finish * 1000);
      auto &record = course_record();
      best = !record || time < record;
      if (best) record = time;
    }
    if (mode == Mode::cup) {
      constexpr int points[] = {10, 6, 3, 1};
      for (int i = 0; i < drivers; ++i)
        cup_points[i] += points[race.position(i) - 1];
      if (!has_next_round()) {
        cup_position = 1;
        for (int i = 1; i < drivers; ++i)
          cup_position += cup_points[i] > cup_points[0] ||
                          (cup_points[i] == cup_points[0] && race.position(i) < race.rank);
        if (cup_points[0] > cup_best[track / 2]) {
          cup_best[track / 2] = uint8_t(cup_points[0]);
          save();
        }
      }
    }
    if (!already_unlocked && unlocked(reward))
      newly_unlocked = reward;
    if (best) save();
    page = Page::finish;
    release_pads();
    sound::racing = false;
    sound::beep(988, 230);
    redraw();
    return;
  }
  display_units += ms * (fast_refresh ? 60u : 30u);
  if (display_units >= 1000) {
    display_units %= 1000;
    redraw();
  }
}
void draw() {
  if (page == Page::grid) {
    grid();
    return;
  }
  if (page == Page::garage) {
    garage();
    return;
  }
  uint32_t before = millis();
  const auto frame = studio::frame_size();
  render_race(framebuffer(), {frame.width, frame.height}, race, rear_view ? Camera::reverse : camera,
              wrap(yaw + look.x * 1.43f), rear_view ? 0.f : look.z * .165f, detail);
  studio::use_full_frame();
  hud();
  uint32_t cost = millis() - before;
  slow_frames = cost > 28 ? slow_frames + 1 : 0;
  fast_frames = cost < 16 ? fast_frames + 1 : 0;
  if ((detail < 2 && slow_frames >= 3) || (detail > 0 && fast_frames >= 65)) {
    detail += slow_frames >= 3 ? 1 : -1;
    fast_frames = slow_frames = 0;
    refresh_frames = 0;
    char msg[72];
    snprintf(msg, sizeof(msg), "Kart: surface=%dx%d detail=%d", frame.width, frame.height, detail);
    log(msg);
  }
  if (fast_refresh ? cost >= 15 : cost <= 10)
    ++refresh_frames;
  else
    refresh_frames = 0;
  if (refresh_frames >= (fast_refresh ? 3 : 50)) {
    fast_refresh = !fast_refresh;
    refresh_frames = 0;
    log(fast_refresh ? "Kart: 60 fps target" : "Kart: 30 fps target");
  }
  if (page == Page::finish)
    results();
}
bool menu_hit(int x, int y) { return x >= WIDTH - 28 && y < 30; }
void draw_menu(bool paused, int row, bool exiting) {
  bool driving = page == Page::driving;
  int first = WIDTH - (driving ? 104 : 71);
  plate(first, 2, WIDTH - 1 - first, 23);
  speaker(WIDTH - (driving ? 79 : 47));
  if (driving) {
    outline(WIDTH - 53, 11, 13, 8, cream);
    rect(WIDTH - 49, 8, 6, 3, cream);
    rect(WIDTH - 48, 13, 4, 4, gold);
  }
  rect(WIDTH - 20, 9, 3, 10, cream);
  rect(WIDTH - 14, 9, 3, 10, cream);
  if (!paused)
    return;
  int x = (WIDTH - 192) / 2, y = menu_y();
  framed_panel(x, y + 2, 192, 164);
  badge(x + 10, y + 8, 27);
  centered(WIDTH / 2, y + 13, exiting ? tr("SAVING", "保存中") : tr("PAUSE", "暂停"), cream, 2);
  const char *opts[] = {tr("CONTINUE", "继续"), tr("COURSE SELECT", "选择赛道"),
                        tr("SAVE AND EXIT", "保存并退出"), tr("LANGUAGE / EN", "语言 / 中文")};
  for (int i = 0; i < 4; ++i) {
    plate(x + 8, y + 40 + 30 * i, 176, 26, i == row);
    centered(WIDTH / 2, y + 48 + 30 * i, opts[i], i == row ? navy : cream);
  }
}
size_t serialize(uint8_t *dst, size_t cap) {
  constexpr size_t save_size = 40 + sizeof(stunt_records);
  if (cap < save_size)
    return 0;
  dst[0] = 5;
  dst[1] = uint8_t(track);
  dst[2] = uint8_t(camera);
  std::memcpy(dst + 3, records, 8);
  dst[11] = sound::enabled;
  dst[12] = uint8_t(mode);
  dst[13] = cup_best[0];
  std::memcpy(dst + 14, trial_records, 8);
  std::memcpy(dst + 22, records + 2, 8);
  std::memcpy(dst + 30, trial_records + 2, 8);
  dst[38] = cup_best[1];
  dst[39] = uint8_t(selected_car);
  std::memcpy(dst + 40, stunt_records, sizeof(stunt_records));
  return save_size;
}
void load(const uint8_t *src, size_t n) {
  const bool garage_save = n == 40 + sizeof(stunt_records) && src[0] == 5;
  const bool four_courses = garage_save || (n == 39 && src[0] == 4);
  const bool full_modes = four_courses || (n == 22 && src[0] == 3);
  const auto last_mode = garage_save ? Mode::stunt : Mode::trial;
  if (!(full_modes || (n == 11 && src[0] == 1) || (n == 12 && src[0] == 2)) ||
      src[1] >= (four_courses ? course_count : 2) || src[2] > 2 ||
      (full_modes && (src[12] > uint8_t(last_mode) || src[13] > 20)) ||
      (four_courses && src[38] > 20))
    return;
  sound::enabled = n == 11 || src[11] != 0;
  track = src[1];
  camera = Camera(src[2]);
  std::memcpy(records, src + 3, 8);
  if (full_modes) {
    mode = Mode(src[12]);
    cup_best[0] = src[13];
    std::memcpy(trial_records, src + 14, 8);
  }
  if (four_courses) {
    std::memcpy(records + 2, src + 22, 8);
    std::memcpy(trial_records + 2, src + 30, 8);
    cup_best[1] = src[38];
  }
  if (garage_save) {
    std::memcpy(stunt_records, src + 40, sizeof(stunt_records));
    if (src[39] < car_count && unlocked(Car(src[39])))
      selected_car = Car(src[39]);
  }
  if (track >= 2) preview.build(track);
  redraw();
}
} // namespace game
