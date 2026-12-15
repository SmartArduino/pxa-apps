// SPDX-License-Identifier: MIT
// Included inside art, using native RGB565 animal poses.
#pragma once
inline const animal_sprites::Frame &animal_sprite(const farm::Animal&a,int heading,int frame) {
  return animal_sprites::frames[animal_sprites::animals[std::clamp(int(a.kind)-1,0,4)][farm::animal_stage(a)][heading==3][std::clamp(frame,0,animal_sprites::Poses-1)]];
}
inline bool animal_hit(const animal_sprites::Frame &f,int x,int y) {
  if(unsigned(x)>=32||unsigned(y)>=28)return false;
  const auto &row=animal_sprites::rows[f.rows[y]];
  for(unsigned i=0;i<row.count;++i){const auto &run=animal_sprites::runs[row.start+i];if(x>=run.x&&x<run.x+run.count)return true;}
  return false;
}
inline void animal_pixels(Raster&r,const animal_sprites::Frame &f,int x,int y) {
  x-=16+r.ox;y-=27+r.oy;
  if(x>=r.w||y>=r.h||x+32<=0||y+28<=0)return;
  for(int yy=std::max(0,-y);yy<std::min(28,r.h-y);++yy){
    const auto &row=animal_sprites::rows[f.rows[yy]];
    for(unsigned i=0;i<row.count;++i){
      const auto &run=animal_sprites::runs[row.start+i];
      int left=std::max(0,x+run.x),right=std::min(r.w,x+run.x+run.count);
      if(left>=right)continue;
      const auto *src=animal_sprites::pixels+run.offset+left-x-run.x;auto *dst=r.p+(y+yy)*r.w+left;
      if(r.tint)for(int n=0;n<right-left;++n)dst[n]=r.tint[src[n]];
      else std::copy_n(src,right-left,dst);
    }
  }
}
// UI uses the identical bank, grouping equal colors into short solid spans.
template<class Canvas>inline void animal_pixels(Canvas&r,const animal_sprites::Frame &f,int x,int y) {
  for(int yy=0;yy<28;++yy){const auto &row=animal_sprites::rows[f.rows[yy]];
    for(unsigned i=0;i<row.count;++i){const auto &run=animal_sprites::runs[row.start+i];const auto *src=animal_sprites::pixels+run.offset;
      for(int at=0;at<run.count;){int end=at+1;while(end<run.count&&src[end]==src[at])++end;r.rect(x-16+run.x+at,y-27+yy,end-at,1,src[at]);at=end;}
    }
  }
}
inline void animal_shadow(Raster&r,int x,int y,const farm::Animal&a,int heading,int frame) {
  const auto &s=animal_sprite(a,heading,frame);
  // Read only the baked planted sole row; lifted feet never cast contact strips.
  const auto &row=animal_sprites::rows[s.rows[26]];
  for(unsigned i=0;i<row.count;++i){const auto &run=animal_sprites::runs[row.start+i];shadow_strip(r,x-16+run.x,y,run.count,2);}
}
inline void animal(Raster&r,int x,int y,const farm::Animal&a,int heading,int frame,bool badge=true) {
  animal_pixels(r,animal_sprite(a,heading,frame),x,y);
  if(badge&&farm::animal_product(a)) {
    r.rect(x-3,y-32,6,3,Ink);r.rect(x-2,y-31,4,1,Gold);
    r.rect(x,y-29,1,2,Ink);
  }
}
inline void ranch_shed(Raster&r,int x,int y,int feed,bool reinforced=false,bool lit=false) {
  grounded(r, sprites::ranch_shed, x, y);
  constexpr auto dark = rgb(78, 45, 31), timber = rgb(144, 78, 43);
  Raster panes = r;
  if (lit) panes.tint = nullptr;
  r.rect(x+7,y-20,13,11,dark);
  r.rect(x+8,y-19,11,9,timber);
  for (int column : {8,13}) for (int row : {-19,-14}) {
    panes.rect(x+column,y+row,4,4,lit ? rgb(243,162,67) : rgb(59,108,111));
    panes.rect(x+column,y+row,3,3,lit ? Gold : rgb(88,145,141));
    panes.rect(x+column,y+row,2,1,lit ? Cream : rgb(151,185,159));
  }
  r.rect(x+6,y-10,14,2,timber);
  r.rect(x+7,y-10,12,1,Gold);
  r.rect(x+6,y-7,18,7,dark);
  r.rect(x+7,y-6,16,5,timber);
  r.rect(x+7,y-6,16,2,rgb(65,49,33));
  if (feed) {
    for (int stem=0;stem<7;++stem) {
      int left = x+8+stem*2;
      r.line(left,y-5,left+1,y-7-stem%2,stem%3 ? Gold : rgb(188,164,56));
    }
  }
  r.rect(x+7,y-4,16,1,Gold);
  r.rect(x+8,y-3,14,1,Earth);
  for (int column : {8,21}) r.rect(x+column,y-4,1,3,Ink);
  if (reinforced) {
    for (int column : {-25,22}) {
      r.rect(x+column,y-22,4,3,rgb(74,73,63));
      r.rect(x+column,y-21,3,1,rgb(147,153,128));
      r.rect(x+column+1,y-21,1,1,Cream);
    }
    r.rect(x-24,y-21,1,3,Ink);
    r.rect(x-25,y-20,5,7,dark);
    panes.rect(x-24,y-19,3,5,lit ? Gold : rgb(134,114,69));
    panes.rect(x-23,y-18,1,3,lit ? Cream : rgb(200,164,89));
  }
}
