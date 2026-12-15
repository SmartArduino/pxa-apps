// SPDX-License-Identifier: MIT
// Included in art. Details follow art/reference/village.png and interior-mine.png.
#pragma once
inline const building_sprites::Image &building_image(int kind){return *building_sprites::Images[std::clamp(kind,0,5)];}
inline const sprites::Sprite &building_shape(int kind){return building_image(kind).shape;}
inline void village_house(Raster&r,int x,int y,int kind) {
  const auto &image=building_image(kind);const auto &s=image.shape;
  int left=x+40-s.anchor_x-r.ox,top=y+61-s.anchor_y-r.oy;
  uint16_t lit[16];
  const auto* palette=image.palette;
  if(r.tint) {
    for(int i=0;i<16;++i)lit[i]=r.tint[palette[i]];
    palette=lit;
  }
  // Fixed 4-bit colour lookup within opaque spans: no image allocation, PNG
  // decoding, per-pixel clipping, or recolouring of a reused cottage model.
  for(unsigned i=0;i<s.count;++i) {
    const auto &span=s.spans[i];int yy=top+span.y;if(yy<0||yy>=r.h)continue;
    int begin=std::max(0,left+span.x),end=std::min(r.w,left+span.x+span.count);
    if(begin>=end)continue;
    unsigned at=span.offset+begin-left-span.x;
    auto* row=r.p+yy*r.w;
    if(at&1)row[begin++]=palette[image.indices[at++/2]>>4];
    for(;begin+1<end;begin+=2,at+=2) {
      auto packed=image.indices[at/2];
      row[begin]=palette[packed&15];
      row[begin+1]=palette[packed>>4];
    }
    if(begin<end)row[begin]=palette[image.indices[at/2]&15];
  }
}
// Centres measured against the door-registered 84px facades. Small pools
// of warm light cross the sill, but the frames and shutters stay dark.
inline void lit_windows(Raster& r,int x,int y,int kind,int light) {
  struct Pane { int8_t x,y; };
  constexpr Pane panes[6][4]={
    {{20,39},{62,39},{24,12},{56,15}},
    {{55,39},{35,43}},
    {{13,36},{69,36},{16,14},{64,14}},
    {{17,36},{37,12}},
    {{17,34},{60,34},{40,5}},
    {{22,30},{59,41}}};
  if(!light || unsigned(kind)>=6)return;
  for(auto pane:panes[kind]) {
    if(!pane.x)break;
    int cx=x+pane.x,cy=y+pane.y;
    fx::glow(r,cx,cy,11,rgb(255,148,46),light+2);
    for(int j=-3;j<=3;++j) {
      int yy=cy+j-r.oy;
      if(!j || unsigned(yy)>=unsigned(r.h))continue;
      for(int i=-3;i<=3;++i) {
        int xx=cx+i-r.ox;
        if(!i || unsigned(xx)>=unsigned(r.w))continue;
        auto& c=r.p[yy*r.w+xx];
        c=blend(c,j<0?rgb(255,233,139):rgb(255,182,73),light);
      }
    }
  }
}
inline void room_workbench(Raster&r,int x,int y,int owner) {
  furniture(r,furniture_sprites::Workbench,x,y);
  if(owner==0) {
    for(int i=0;i<4;++i){int xx=x-25+i*14;r.rect(xx,y-28,10,5,Ink);r.rect(xx+1,y-27,8,3,Earth);leaf(r,xx+2,y-29);}
  } else if(owner==2) {
    r.rect(x-20,y-28,24,6,Cream);r.rect(x-14,y-27,14,3,Water);r.rect(x-1,y-28,2,4,Gold);
    for(int dx:{10,22}){r.rect(x+dx,y-31,8,8,Ink);r.rect(x+dx+1,y-30,6,6,Earth);r.rect(x+dx+1,y-31,6,2,Cream);}
  } else {
    r.rect(x-23,y-25,24,5,Gold);r.line(x-21,y-25,x-5,y-27,Cream);
    r.line(x+7,y-24,x+19,y-31,Ink);r.rect(x+16,y-32,9,4,Ink);r.rect(x+17,y-31,7,2,rgb(154,164,151));
    for(int i=0;i<4;++i)r.rect(x-19+i*8,y-29+i%3,5,1,Cream);
  }
}
inline void room_bookcase(Raster&r,int x,int y,int owner) {
  (void)owner;furniture(r,furniture_sprites::Bookcase,x,y);
}
inline void room_woodrack(Raster&r,int x,int y,int owner) {
  furniture(r,owner==2?furniture_sprites::Barrels:furniture_sprites::WoodRack,x,y);
}
inline void room_divider(Raster&r,int x,int y,int owner) {
  (void)owner;furniture(r,furniture_sprites::Divider,x,y);
}
inline void room_armchair(Raster&r,int x,int y) {
  furniture(r,furniture_sprites::Armchair,x,y);
}
inline void home_rug(Raster&r,int x,int y,int w,int h,uint16_t c,bool oval=false) {
  for(int yy=0;yy<h;++yy) {
    int corner=std::min(yy,h-1-yy),cut=std::max(0,(oval?9:3)-corner);
    r.rect(x+cut,y+yy,w-cut*2,1,blend(c,Ink,2));
    if(yy&&yy<h-1)r.rect(x+cut+1,y+yy,w-cut*2-2,1,c);
    if(yy==3||yy==h-4)r.rect(x+cut+3,y+yy,w-cut*2-6,1,Cream);
    if(yy>3&&yy<h-4){r.rect(x+cut+3,y+yy,1,1,Cream);r.rect(x+w-cut-4,y+yy,1,1,Cream);}
  }
  for(int xx=x+8;xx<x+w-7;xx+=8){r.rect(xx,y+6,2,1,Gold);r.rect(xx+1,y+h-7,2,1,Gold);}
}
inline void home_details(Raster&r,int owner) {
  uint16_t accent[]={Leaf,rgb(115,139,148),rgb(111,154,149),rgb(194,138,119)};
  if(owner==0) {
    for(int i=0;i<3;++i){int x=126+i*14;r.line(x,52,x,66,Earth);leaf(r,x,68);r.rect(x-2,73,8,6,Earth);}
    home_rug(r,141,163,52,27,accent[0]);home_rug(r,126,254,82,38,accent[0]);home_rug(r,302,265,78,26,accent[0]);
  } else if(owner==1) {
    home_rug(r,140,258,88,43,accent[1]);home_rug(r,283,245,88,36,accent[1]);
    for(int i=0;i<7;++i)r.rect(146+i*10,295+(i%3)*4,4,1,Gold);
  } else if(owner==2) {
    for(int i=0;i<3;++i){int x=360+i*14;r.line(x,54,x+4,73,Gold);r.line(x+4,73,x+2,77,Cream);}
    for(int i=0;i<5;++i){r.line(126+i*7,53,151+i*3,74,Earth);r.line(128,55+i*4,163,55+i*4,Earth);}
    home_rug(r,300,254,86,39,accent[2],true);home_rug(r,128,278,82,29,accent[2]);
  } else {
    for(int x:{140,210}){r.rect(x,53,24,24,Ink);r.rect(x+2,55,20,20,Cream);leaf(r,x+9,67);flower(r,x+13,62,rgb(191,132,110));}
    home_rug(r,282,269,88,37,accent[3]);
    home_rug(r,144,281,72,40,accent[0],true);
    for(int i=0;i<3;++i)flower(r,161+i*10,296+i%2*4,Cream);
  }
  // A small framed local landscape, wall-mounted behind all moving furniture.
  int px=owner==3?365:211;
  r.rect(px,54,30,21,Ink);r.rect(px+2,56,26,17,Cream);r.rect(px+5,59,20,10,rgb(176,194,153));
  for(int i=0;i<20;++i){int hill=3+std::abs(i-9)/3;r.rect(px+5+i,59+hill,1,10-hill,Leaf);}
  r.rect(px+5,67,20,2,Water);r.rect(px+18,60,2,2,Gold);
}
inline void paving(Raster&r,const paving_sprites::Image&image,int x,int y) {
  int left=x-r.ox,top=y-r.oy;
  int x0=std::max(0,left),x1=std::min(r.w,left+image.w);
  for(int yy=std::max(0,top);yy<std::min(r.h,top+image.h);++yy) {
    unsigned at=(yy-top)*image.w+x0-left;
    for(int xx=x0;xx<x1;++xx,++at) {
      auto packed=image.indices[at/2];unsigned c=(packed>>((at&1)*4))&15;
      if(c){auto color=paving_sprites::Palette[c];r.p[yy*r.w+xx]=r.tint?r.tint[color]:color;}
    }
  }
}
inline void pier(Raster &ground, int center_x, int center_y) {
  constexpr auto deep = rgb(41, 89, 101);
  ground.rect(center_x-8,center_y+10,31,5,deep);
  ground.rect(center_x+22,center_y-8,3,22,rgb(54,110,121));
  for (int row : {-11,10}) {
    ground.rect(center_x+19,center_y+row+3,9,1,rgb(114,175,161));
    ground.rect(center_x+21,center_y+row+4,4,1,Cream);
  }
  grounded(ground,sprites::jetty,center_x,center_y);
}
inline void lily(Raster &ground, int left, int top, bool blossom) {
  constexpr auto edge=rgb(41, 101, 92), leaf=rgb(107, 154, 73);
  ground.rect(left-3,top+2,8,2,edge);
  ground.rect(left-4,top,9,3,edge);
  ground.rect(left-3,top-1,6,3,leaf);
  ground.rect(left-2,top+1,6,1,leaf);
  ground.rect(left-2,top-1,3,1,rgb(161,189,85));
  if (!blossom) return;
  ground.rect(left-2,top-3,5,3,rgb(202,108,110));
  ground.rect(left-1,top-4,3,3,rgb(253,191,172));
  ground.rect(left-2,top-3,1,2,Cream);
  ground.rect(left+1,top-2,2,1,Cream);
  ground.rect(left,top-2,1,1,Gold);
}
// Ground art is cached, but raised clumps must be able to hide shoes. Keep
// their foot order across frames and merge it with actors at draw time.
struct LowScenery {
  struct Piece {
    const sprites::Sprite *image;
    int16_t left, feet;
  };
  static constexpr unsigned Capacity = 64;
  Piece pieces[Capacity];
  unsigned count = 0;

  void add(const sprites::Sprite &image, int center, int feet) {
    if (count == Capacity) __builtin_trap();
    unsigned at = count++;
    while (at && pieces[at - 1].feet > feet) {
      pieces[at] = pieces[at - 1];
      --at;
    }
    pieces[at] = {&image, int16_t(center - image.w / 2), int16_t(feet)};
  }

  void draw_through(Raster &r, unsigned &next, int depth) const {
    while (next < count && pieces[next].feet <= depth) {
      const auto &p = pieces[next++];
      sprite(r, *p.image, p.left, p.feet - p.image->h);
    }
  }
};
inline void meadow(Raster &ground, int season, LowScenery &low) {
  if (season == 3) return;
  for (auto center : {farm::Point{58,50}, farm::Point{127,228}, farm::Point{448,65},
                      farm::Point{51,195}, farm::Point{132,169}, farm::Point{53,277},
                      farm::Point{184,323}, farm::Point{311,322}, farm::Point{434,177}}) {
    for (int stem=0;stem<22;++stem) {
      auto seed=hash(center.x+stem,center.y);
      int column=center.x+int(seed%37)-18;
      int row=center.y+int((seed>>8)%17)-8;
      int blade_height=2+(seed>>16)%3;
      int side=stem%2?1:-1;
      ground.line(column,row,column+side,row-blade_height,Green);
      ground.rect(column-side,row-2,1,2,season==2?Gold:Leaf);
      if (stem%6==0) {
        ground.rect(column-1,row-4,3,2,seed%2 ? Cream : rgb(229,158,111));
        ground.rect(column,row-4,1,1,Gold);
      }
    }
    if (season != 2)
      low.add(hash(center.x,center.y)%2?sprites::clover:sprites::herbs,center.x,center.y+5);
  }
}
inline void pond_garden(Raster &ground, int season, LowScenery &low) {
  meadow(ground,season,low);
  pier(ground,(farm::PierStart+farm::PierEnd+1)*farm::Tile/2,
       farm::PierRow*farm::Tile+farm::Tile/2);
  if (season != 3) {
    lily(ground,446,240,season<2);
    lily(ground,455,245,false);
    lily(ground,419,315,false);
    lily(ground,409,319,season<2);
    lily(ground,469,295,false);
  }
  low.add(sprites::cattails,403,230);
  low.add(sprites::cattails,473,257);
  low.add(sprites::cattails,386,316);
  low.add(sprites::cattails,461,336);
  for (auto tuft : {farm::Point{382,233}, farm::Point{430,224}, farm::Point{461,227},
                    farm::Point{477,275}, farm::Point{388,326}, farm::Point{436,335}}) {
    for (int blade = -3; blade <= 3; ++blade) {
      int height = 3 + hash(tuft.x+blade,tuft.y)%5;
      ground.line(tuft.x+blade,tuft.y,tuft.x+blade*2,tuft.y-height,
                  season==3 ? rgb(157,143,99) : blade%2 ? Green : Dark);
      ground.rect(tuft.x+blade*2,tuft.y-height,1,2,season==3 ? Cream : Leaf);
    }
  }
  if (season != 3) {
    flower(ground,363,237,Cream);
    flower(ground,358,240,Gold);
    flower(ground,379,198,Cream);
    flower(ground,373,201,rgb(238,157,119));
  }
  paving(ground,*paving_sprites::Stones[1],336,205);
  paving(ground,*paving_sprites::Stones[2],345,215);
  paving(ground,*paving_sprites::Stones[0],368,210);
  paving(ground,*paving_sprites::Stones[3],344,260);
  paving(ground,*paving_sprites::Stones[5],355,276);
}
// Place low details in groups. Leave the walkable gaps, the doorsteps and all
// plantable cells clear, including the outer pixels of the sprite shadows.
inline void garden_border(Raster &r,int x,int y,int length,int season) {
  for (int n=0;n<length;++n) {
    int left=x+n*9, height=5+int(hash(x+n,y)%3);
    shadow_strip(r,left,y,10,2);
    r.rect(left,y-height,9,height,Ink);
    r.rect(left+1,y-height-1,7,height,rgb(116,89,61));
    r.rect(left+1,y-height-1,6,2,rgb(222,184,118));
    r.rect(left+1,y-height+1,4,2,rgb(174,141,95));
    r.rect(left+5,y-2,2,1,rgb(145,118,81));
    if(season==3) r.rect(left,y-height-2,7,2,rgb(224,233,220));
    else if(n%3!=1) {
      r.rect(left-1,y-height-2,4,3,rgb(67,98,41));
      r.rect(left-1,y-height-2,2,2,Leaf);
      r.rect(left+2,y-height-1,2,3,Green);
      r.rect(left+3,y-height+2,1,2,Green);
    }
  }
}
inline void wash_line(Raster &r,int x,int y) {
  for(int post : {x,x+47}) {
    shadow_strip(r,post-2,y,7,2);
    r.rect(post-1,y-23,4,23,Ink);
    r.rect(post,y-22,2,21,farm_palette::Wood);
    r.rect(post,y-21,1,11,Gold);
    r.rect(post-2,y-21,5,2,farm_palette::WoodDark);
  }
  r.line(x+1,y-20,x+22,y-17,Ink);
  r.line(x+23,y-17,x+47,y-20,Ink);
  for(int n=0;n<3;++n) {
    int left=x+6+n*13, top=y-19+(n==1);
    auto cloth=n==0?rgb(250,224,176):n==1?rgb(133,196,194):rgb(215,111,82);
    int height=n==1?13:9;
    r.rect(left-1,top,11,height,rgb(123,79,59));
    r.rect(left,top,9,height-1,cloth);
    r.rect(left+1,top+1,1,height-3,blend(cloth,Cream,4));
    r.rect(left+6,top,2,height-1,blend(cloth,Ink,2));
    r.rect(left,top+height-3,9,1,n==0?Gold:Cream);
    for(int i : {1,7})r.rect(left+i,top-2,1,3,farm_palette::WoodDark);
  }
}
inline void district_details(Raster &ground,const farm::State &state,LowScenery &low) {
  using namespace sprites;
  int season=farm::season_of(state.day);
  auto prop=[&](const Sprite &picture,int center,int feet) {
    if (&picture==&boat || &picture==&lotus || &picture==&shoal) {
      sprite(ground,picture,center-picture.w/2,feet-picture.h);
      return;
    }
    // Keep the cast shadow in the terrain cache, never the raised sprite.
    soft_ground_shadow(ground,center,feet,picture.w-4,3);
    low.add(picture,center,feet);
  };
  auto flowerbed=[&](int center,int feet) {
    if (season!=3) prop(season==2?hedge:tulips,center,feet);
  };
  auto pool=[&](int center,int feet) {
    if (season!=3) prop(lotus,center,feet);
  };
  switch (farm::Region(state.region)) {
  case farm::Region::Farm:
    wash_line(ground,34,153);
    garden_border(ground,37,135,5,season);
    garden_border(ground,423,98,5,season);
    prop(hedge,27,166);
    prop(fern,35,173);
    prop(hedge,467,90);
    prop(fern,419,92);
    prop(hedge,136,294);
    prop(fern,150,288);
    prop(hedge,318,312);
    prop(fern,302,315);
    prop(hedge,361,342);
    prop(fern,374,337);
    prop(scarecrow,414,78);
    prop(hay_bales,442,91);
    prop(barrels,56,116);
    flowerbed(54,130);
    flowerbed(150,132);
    flowerbed(330,133);
    prop(fern,85,265);
    prop(moss,51,240);
    prop(hedge,442,141);
    break;
  case farm::Region::Town:
    garden_border(ground,194,76,11,season);
    garden_border(ground,43,244,5,season);
    garden_border(ground,310,231,5,season);
    prop(hedge,76,100);
    prop(hedge,343,98);
    prop(hedge,443,93);
    prop(hedge,80,235);
    prop(hedge,61,230);
    prop(hedge,301,232);
    prop(hedge,197,279);
    prop(fern,188,285);
    prop(fern,113,268);
    prop(fern,319,97);
    prop(fern,461,97);
    prop(fern,443,283);
    if(season!=3)wash_line(ground,266,295);
    prop(barrels,459,253);
    prop(violets,457,267);
    prop(fruit_basket,64,111);
    prop(hedge,157,192);
    prop(hedge,184,192);
    flowerbed(55,252);
    flowerbed(75,253);
    flowerbed(324,229);
    flowerbed(338,225);
    flowerbed(353,124);
    prop(rushes,54,286);
    pool(117,294);
    prop(shoal,78,316);
    prop(fern,146,308);
    prop(hedge,450,146);
    if (season!=3) {
      prop(tulips,218,66);
      prop(tulips,246,65);
      prop(tulips,274,67);
    }
    break;
  case farm::Region::Forest:
    for(int i=0;i<6;++i) {
      int x=304+i*22, y=33+int(hash(4,i)%9);
      low.add(rock_sprite(x,y),x,y);
      if(i!=2&&i!=3)prop(moss,x+3,y+6);
    }
    for(auto p:{farm::Point{33,124}, {145,64}, {216,113}, {440,167},
                {203,313}, {318,262}, {348,270}, {456,321}, {355,326}}) {
      prop(hedge,p.x,p.y);
      prop(fern,p.x-9,p.y+5);
    }
    prop(moss,297,54);
    prop(hedge,323,50);
    prop(fern,328,60);
    prop(hedge,410,108);
    prop(violets,433,177);
    prop(toadstools,210,329);
    prop(violets,352,284);
    prop(fallen,125,254);
    prop(toadstools,115,261);
    prop(moss,147,316);
    prop(moss,189,88);
    prop(fern,200,94);
    prop(fern,93,175);
    prop(fern,150,172);
    prop(fern,396,313);
    prop(fern,334,102);
    prop(fallen,435,251);
    prop(fern,448,259);
    prop(toadstools,413,256);
    prop(rushes,169,139);
    prop(shoal,94,138);
    prop(shoal,49,273);
    pool(181,114);
    prop(barrels,404,64);
    break;
  case farm::Region::Lake:
    prop(hedge,118,123);
    prop(rushes,110,133);
    prop(moss,108,288);
    prop(rushes,131,312);
    prop(rushes,302,150);
    prop(hedge,316,296);
    prop(fern,311,307);
    prop(hedge,444,137);
    garden_border(ground,438,145,4,season);
    prop(fern,378,142);
    // A mooring rope sags from the bow to the upstream post.
    ground.line(322,149,331,170,rgb(97,65,42));
    ground.line(331,170,343,179,rgb(97,65,42));
    ground.line(323,149,332,170,rgb(233,184,116));
    ground.line(332,170,344,179,rgb(233,184,116));
    prop(boat,307,177);
    prop(barrels,453,174);
    prop(rushes,124,96);
    prop(rushes,67,175);
    prop(rushes,156,327);
    prop(rushes,286,296);
    prop(fern,186,43);
    prop(moss,70,301);
    prop(shoal,144,117);
    prop(shoal,231,304);
    prop(shoal,91,240);
    pool(249,111);
    pool(264,103);
    pool(101,182);
    pool(114,191);
    pool(292,245);
    pool(163,302);
    flowerbed(371,261);
    break;
  case farm::Region::Orchard:
    garden_border(ground,171,325,6,season);
    garden_border(ground,318,150,4,season);
    for(auto p:{farm::Point{49,78},{128,58},{183,316},{283,120},{334,144},
                {414,307},{428,302},{376,262},{75,329}}) {
      prop(hedge,p.x,p.y);
      if(season==0)prop(violets,p.x+9,p.y+4);
    }
    prop(fruit_basket,177,315);
    prop(hay_bales,202,311);
    prop(fern,210,321);
    prop(fern,362,150);
    prop(scarecrow,114,293);
    prop(hive,383,148);
    prop(hive,410,148);
    prop(fruit_basket,234,299);
    prop(barrels,451,307);
    prop(hedge,57,159);
    prop(hedge,82,157);
    prop(rushes,441,190);
    pool(392,195);
    flowerbed(380,233);
    flowerbed(388,247);
    flowerbed(178,78);
    flowerbed(336,53);
    break;
  default:break;
  }
}
inline void settlement_ground(Raster&r,const farm::State&s,LowScenery &low) {
  district_details(r,s,low);
  if(s.region==unsigned(farm::Region::Town))paving(r,paving_sprites::Plaza,194,146);
  if(s.region==unsigned(farm::Region::Farm)) {
    // Loose stepping flags follow the actual narrow path, not a 3-column grid
    // stamped over the surrounding lawn. Spacing, width and outlines vary.
    paving(r,*paving_sprites::Stones[0],97,128);
    paving(r,*paving_sprites::Stones[1],99,142);
    paving(r,*paving_sprites::Stones[2],96,154);
    paving(r,*paving_sprites::Stones[5],99,170);
    paving(r,*paving_sprites::Stones[3],87,179);
    paving(r,*paving_sprites::Stones[3],116,115);
  }
  for(const auto&site:farm::Buildings)if(unsigned(site.area)==s.region) {
    auto p=site.door();int x=p.x*16+8,y=p.y*16-3;
    if(site.kind==5) {
      for(int i=0;i<3;++i){r.rect(x-12,y+i*3,25,3,farm_palette::WoodDark);r.rect(x-11,y+i*3,23,2,Earth);r.rect(x-9,y+i*3,19,1,Gold);}
    } else {
      paving(r,*paving_sprites::Stones[5],x-13,y);
      paving(r,*paving_sprites::Stones[0],x+1,y+1);
      paving(r,*paving_sprites::Stones[1],x-5,y+11);
      if(site.kind==1)paving(r,*paving_sprites::Stones[2],x+25,y+1);
    }
    if(site.kind==3)for(int i=0;i<7;++i) {
      int xx=x-28+(i*11)%51,yy=y+15+(i%3)*4;
      if(farm::walkable(s,xx/16,yy/16))r.rect(xx,yy,3,1,Gold);
    }
  }
  if(s.region==unsigned(farm::Region::Lake))for(auto p:{farm::Point{22,8},farm::Point{23,16},farm::Point{24,19}}) {
    int x=p.x*16+8,y=p.y*16+13;
    for(int i=0;i<3;++i){r.line(x+i*3,y,x+i*3-1,y-6-i%2*2,Green);r.rect(x+i*3-2,y-7-i%2*2,3,2,Gold);}
  }
}
