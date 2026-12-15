// SPDX-License-Identifier: MIT
#define main original_ui_fixture
#include "ui_test.cpp"
#undef main

static void check_contour(const sprites::Sprite &image, bool flame=false) {
  for (unsigned i=0; i<image.count; ++i) {
    auto span=image.spans[i];
    for (int n=0; n<span.count; ++n) {
      int x=span.x+n, y=span.y;
      if (art::hit(image,x-1,y) && art::hit(image,x+1,y) &&
          art::hit(image,x,y-1) && art::hit(image,x,y+1)) continue;
      auto c=image.pixels[span.offset+n];
      if (flame && y<11) assert(c==art::rgb(190,66,27));
      else assert((c>>11)<=11 && ((c>>5)&63)<=16 && (c&31)<=10);
    }
  }
}

static void check_stack(farm_ui::Rect cell,int item,const sprites::Sprite &picture) {
  using namespace pocket;
  clear(0);
  inventory_item(cell,item);
  int digits=cell.y+cell.h-10;
  int left=cell.center_x()-picture.w/2, top=digits-1-picture.h;
  assert(left>=cell.x+2 && top>=cell.y+2);
  for (int y=0;y<picture.h;++y) for(int x=0;x<picture.w;++x)
    assert((framebuffer()[(top+y)*WIDTH+left+x]!=0)==art::hit(picture,x,y));
  // A three-digit count cannot touch the icon or spill into a neighbouring cell.
  int ink=0;
  for (int y=cell.y-1; y<=cell.y+cell.h; ++y)
    for (int x=cell.x-1; x<=cell.x+cell.w; ++x) {
      if(!framebuffer()[y*WIDTH+x])continue;
      assert(cell.contains(x,y) && y!=digits-1);
      if(y>=digits)++ink;
    }
  assert(ink>30);
}

int main() {
  game::init();title_screen=false;
  WIDTH=HEIGHT=240;
  for(int id=8;id<=farm::ItemCount;++id) {
    if(id==37)continue;
    auto *picture=id<12?&sprites::seed_pouch:art::item_picture(id);
    assert(picture && picture->h<=14 && picture->w<=16);
    check_contour(*picture);
    assert(change_item(state,id,999-int(item_count(state,id))));
    for (auto cell : {layout().bag_slot(0),layout().tool(0),shipping_cell(20)})
      check_stack(cell,id,*picture);
  }
  for(int i=38;i<=42;++i)check_contour(art::ore_sprite(i));
  check_contour(sprites::ascend);
  check_contour(sprites::descend);
  check_contour(sprites::brazier,true);

  // A festival must not bake a strand of lights into the plaza paving.
  state.region=uint8_t(Region::Town);state.story=4;draw_base();
  std::vector<uint16_t> before(unlit_base,unlit_base+std::size(unlit_base));
  state.story=5;draw_base();
  assert(std::equal(before.begin(),before.end(),unlit_base));
  uint16_t board[64*48]{};
  art::Raster r{board,64,48};
  for (bool night : {false,true}) {
    art::village_board(r,32,46,true,night);
    for (int x : {6,58}) {
      for (int y=46-38; y<46-20; ++y) assert(board[y*64+x]);
      assert(board[(46-28)*64+x]==(night?art::rgb(255,254,223):art::rgb(220,68,43)));
    }
  }
  puts("PASS: closed icon edges, 999-count clearance, cave outlines and attached day/night lanterns");
}
