// SPDX-License-Identifier: MIT
#include "../scene.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
using namespace farm;

static Point stand(State &s, int index) {
  s.region = uint8_t(field_for(index).region);
  s.visited |= 1u << s.region;
  auto tile = plot_tile(index);
  s.px = tile.x * Tile + Tile / 2;
  s.py = tile.y * Tile + Tile / 2;
  return tile;
}

int main() {
  State s;
  fresh(s);
  s.story = 5;
  s.minute = 600;
  std::memset(s.cleared, 1, sizeof s.cleared);
  int count = 0;
  for (const auto &field : Fields) {
    assert(count == field.first);
    for (; count < field.end(); ++count) {
      auto tile = stand(s, count);
      auto range = plot_range(s.region);
      assert(range.first <= count && count < range.end);
      assert(plot_index(tile.x, tile.y, s.region) == count);
      assert(walkable(s, tile.x, tile.y));
      assert(!portal_at(s, tile.x, tile.y));
      assert(wild_tree_at(s, tile.x, tile.y) < 0);
      assert(forage_at(s, tile.x, tile.y) < 0);
    }
  }
  assert(count == PlotCount && count == 176);
  assert(plot_index(NorthPath, 2) == -1);
  assert(plot_index(10, 14, unsigned(Region::Town)) == -1);
  assert(plot_index(10, 14) != plot_index(10, 14, unsigned(Region::Forest)));

  fresh(s);
  s.story = 5;
  assert(!seed_available(s, 2));
  for (const auto &field : Fields) {
    int index = field.first + field.width + 1;
    auto tile = stand(s, index);
    assert(equip_item(s, 1) && act(s, tile.x, tile.y) == Result::Tilled);
    assert(equip_item(s, 8) && act(s, tile.x, tile.y) == Result::Planted);
    assert(equip_item(s, 3) && act(s, tile.x, tile.y) == Result::Watered);
    assert(s.plots[index].wet && s.plots[index].crop == 1);
    s.wood = 8;
    s.stone = 6;
    assert(craft_sprinkler(s, index));
  }
  assert(seed_available(s, 2));
  sync_inventory(s);
  uint8_t packed[StorageSaveBytes];
  State loaded;
  assert(encode_storage(s, packed, sizeof packed) == sizeof packed);
  assert(decode(loaded, packed, sizeof packed));
  assert(!std::memcmp(s.plots, loaded.plots, sizeof s.plots));
  assert(!std::memcmp(s.sprinklers, loaded.sprinklers, sizeof s.sprinklers));
  sleep(loaded);
  for (const auto &field : Fields) {
    int i = field.first + field.width + 1;
    assert(loaded.plots[i].growth == 1);
    for(int d : {-1, 0, 1, -field.width, field.width}) assert(loaded.plots[i+d].wet);
    assert(loaded.plots[field.first].wet == loaded.rain);
  }
  loaded.day = SeasonDays;
  sleep(loaded);
  for (const auto &field : Fields) {
    int index = field.first + field.width + 1;
    auto tile = stand(loaded, index);
    if (field.region == Region::Orchard) {
      assert(loaded.plots[index].growth == Crops[0].days);
      assert(equip_item(loaded, 4) && act(loaded, tile.x, tile.y) == Result::Harvested);
    }
    assert(!loaded.plots[index].crop && equip_item(loaded, 8));
    Result expected = field.region == Region::Orchard ? Result::Planted : Result::WrongSeason;
    assert(act(loaded, tile.x, tile.y) == expected);
  }
  puts("PASS: six plots, 176 tiles, independent watering, overnight growth, seasons and orchard harvest");
}
