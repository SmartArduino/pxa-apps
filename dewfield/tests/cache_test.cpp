// SPDX-License-Identifier: MIT
#define main original_ui_fixture
#include "ui_test.cpp"
#undef main
// Reference the uncached full-map pass. Dynamic shadows crossing a cached
// contact must produce exactly the same pixels in daylight and at night.
static void verify_casts() {
  auto tone=ambient_light(state);
  std::vector<uint16_t> lit(std::size(base));
  for(unsigned i=0;i<lit.size();++i)lit[i]=apply_light(unlit_base[i],tone);
  auto reference=lit;
  art::Raster all{reference.data(),WorldPixelsW,WorldPixelsH};
  shadow_source(all);
  all.shadow_ground=lit.data();
  all.shadow_source_unlit=false;
  if(tone.key())all.tint=&light_palette;
  farm_scene::Queue q;
  farm_scene::View view{};view.season=season();
  q.build(state,view,{0,0,WorldPixelsW,WorldPixelsH});
  q.shadows(all,state,view);
  std::vector<uint16_t> cached(base,base+std::size(base));
  art::Raster dynamic{cached.data(),WorldPixelsW,WorldPixelsH};
  shadow_source(dynamic);
  dynamic.tint=all.tint;
  q.shadows(dynamic,state,view,ShadowPass::Live);
  assert(cached==reference);
}
static void verify_plot_refresh() {
  for (int minute : {720, 1260}) {
    state.minute = minute;
    for (int index = 0; index < PlotCount; ++index)
      state.plots[index] = {1, uint8_t(index % 4 + 1), 1, uint8_t(index % 2)};
    for (int index : {0, 9, 70, 79, 32, 47, 80, 107, 108, 135, 136, 147, 148, 159, 160, 175}) {
      state.region = uint8_t(field_for(index).region);
      base_dirty = true;
      scene();
      int neighbor = field_for(index).first + 4;
      state.plots[index] = {};
      state.plots[neighbor].wet ^= 1;
      state.plots[neighbor+1].crop = state.plots[neighbor+1].crop ? 0 : 1;
      state.plots[neighbor+1].growth = 0;
      scene();
      assert(!plots_changed());
      verify_casts();
      std::vector<uint16_t> lit(base, base + std::size(base));
      std::vector<uint16_t> raw(unlit_base, unlit_base + std::size(unlit_base));
      draw_base();
      assert(std::equal(lit.begin(), lit.end(), base));
      assert(std::equal(raw.begin(), raw.end(), unlit_base));
      state.plots[index] = {1, 0, 0, 1};
    }
  }
}
static void verify_pond() {
  constexpr int width = 120, height = 128;
  std::vector<uint16_t> expected(width * height), actual(width * height);
  for (auto region : {farm::Region::Farm, farm::Region::Lake}) {
    state.region = uint8_t(region);
    draw_base();
    auto area=water_area(region);
    int origin = area.left;
    for (bool rain : {false,true}) for (animation=0;animation<24;++animation) {
      state.rain=rain;
      std::fill(expected.begin(), expected.end(), 0);
      std::fill(actual.begin(), actual.end(), 0);
      art::Raster reference{expected.data(), width, height, origin, 14 * Tile};
      art::Raster cached{actual.data(), width, height, origin, 14 * Tile};
      draw_ripples(cached);
      for (int index = 0; index < 35; ++index) {
        constexpr int drift[]={0,1,2,3,4,5,6,5,4,3,2,1};
        int age=animation+index*11,anchor=origin+art::hash(index,3)%area.width;
        int left=anchor+drift[age%12];
        int row = area.top + art::hash(index, 7) % area.height;
        for (int offset = 0; offset < 3 + int(art::hash(index, 2) % 5); ++offset)
          if (terrain_map.material(left + offset, row) == terrain::Pond &&
              terrain_map.distance(left + offset, row, true, 4) >= 4 &&
              unlit_base[row * WorldPixelsW + left + offset] == terrain_map.pixel(left + offset,row,season()))
            reference.rect(left + offset, row, 1, 1, art::rgb(143, 196, 189));
        bool open=true;
        for(int y=row-2;y<=row+2;++y)for(int x=anchor;x<=anchor+10;++x) {
          if(terrain_map.material(x,y)!=terrain::Pond ||
             (y==row && terrain_map.distance(x,y,true,4)<4) ||
             unlit_base[y*WorldPixelsW+x]!=terrain_map.pixel(x,y,season()))open=false;
        }
        if(!open)continue;
        if(rain)art::fx::ring(reference,anchor+5,row,age%10,art::rgb(165,207,207));
        else art::fx::sparkle(reference,anchor+5,row,age%23,art::rgb(175,217,239));
      }
      assert(expected == actual);
    }
  }
}
int main() {
  game::init();title_screen=false;state.minute=720;state.weather=0;state.story=3;
  std::memset(state.cleared,1,sizeof(state.cleared));base_dirty=true;scene();
  const std::vector<uint16_t> ground(unlit_base,unlit_base+WorldPixelsW*WorldPixelsH);
  int geometry=cached_geometry;
  for(int minute:{1080,1130,1260,1440,720}) {
    state.minute=minute;scene();
    assert(cached_geometry==geometry && !base_dirty);
    assert(std::equal(ground.begin(),ground.end(),unlit_base));
    auto light=ambient_light(state);
    art::LightPalette table;
    table.build([light](uint16_t color) { return apply_light(color,light); });
    for(unsigned color=0;color<65536;++color) assert(table[color]==apply_light(color,light));
    verify_casts();
  }
  state.minute=1260;state.plots[11]={1,2,1,1};scene();
  const std::vector<uint16_t> partial(base,base+WorldPixelsW*WorldPixelsH);
  base_dirty=true;scene();assert(std::equal(partial.begin(),partial.end(),base));
  verify_plot_refresh();
  for(auto region:{farm::Region::Farm,farm::Region::Forest}) {
    state.region=unsigned(region);base_dirty=true;
    for(int n:{5,6,7,3,5}) {
      state.wild_age[4]=n;
      state.tree_age[7]=n>=6?(n-6)*2:n;
      state.cleared[7]=n>=6;
      state.plots[24]={1,4,uint8_t(n-3),1};
      state.sprinklers[3]^=1;
      state.rain=n==3;
      scene();
      verify_casts();
    }
  }
  verify_pond();
  // Decorative sprites are sorted once per map and never carried indoors.
  farm::fresh(state);
  for(auto region : {Region::Farm,Region::Town,Region::Forest,Region::Lake,Region::Orchard}) {
    for(int season = 0; season < 4; ++season) {
      state.region = unsigned(region);
      state.day = 1 + season * farm::SeasonDays;
      draw_base();
      assert(low_scenery.count && low_scenery.count < art::LowScenery::Capacity);
      for(unsigned i = 1; i < low_scenery.count; ++i)
        assert(low_scenery.pieces[i-1].feet <= low_scenery.pieces[i].feet);
    }
  }
  state.region = unsigned(Region::Home);
  draw_base();
  assert(!low_scenery.count);
  puts("PASS: cached ground survives daylight changes, exact RGB565 relighting, partial wet-soil refresh matches complete redraw and geometry cache is reused");
}
