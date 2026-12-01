/* MPL-2.0. Dynamic geometry and two-buffer composition against independent scaling. */
#include "video_renderer.h"
#include "controls.h"
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
static const unsigned screens[][2]={{200,160},{296,240},{320,240},{240,320},{480,480},{800,480},{480,854},{854,480}};
static const unsigned sources[][4]={{159,143,10,9},{257,225,4,3},{160,144,10,9},{240,160,3,2},{256,192,4,3},{256,224,4,3},{320,240,4,3},{512,478,4,3}};
#if EMU_ADAPTIVE_RGB565_SCALE
static void adaptive_video_test(void) {
    enum { SW = 64, SH = 48, PITCH = 66, W = 320, H = 240 };
    uint16_t source[PITCH * SH] = {0};
    uint16_t *out[2] = {calloc(W * H, sizeof(uint16_t)), calloc(W * H, sizeof(uint16_t))};
    assert(out[0] && out[1]);
    emu_core_info.width = SW;
    emu_core_info.height = SH;
    emu_core_info.stride = PITCH;
    emu_core_info.aspect_num = 4;
    emu_core_info.aspect_den = 3;
    emu_video_renderer_t r;
    emu_video_init(&r, W, H, (emu_display_rect_t){0, 0, W, H});
    for (unsigned frame = 0; frame < EMU_SPARSE_FRAME_LIMIT; ++frame)
        assert(emu_video_prefer_native(&r, source));
    assert(!r.previous[0] && !r.previous[1]);
    assert(!emu_video_prefer_native(&r, source));
    uint8_t dirty[EMU_DISPLAY_MAX_HEIGHT];
    for (unsigned i = 0; i < 2; ++i) {
        memset(dirty, 0, sizeof(dirty));
        assert(emu_video_render_cached(&r, out[i], source, i, 0, dirty) == W * H);
    }
    /* An unsampled change still restores the corresponding rows in both buffers. */
    source[0] = UINT16_MAX;
    for (unsigned i = 0; i < 2; ++i) {
        assert(!emu_video_prefer_native(&r, source));
        memset(dirty, 0, sizeof(dirty));
        assert(emu_video_render_cached(&r, out[i], source, i, 0, dirty) == W * (H / SH));
        assert(out[i][0] == UINT16_MAX && out[i][W * (H / SH)] == 0);
    }
    memset(source, 0xac, sizeof(source));
    assert(emu_video_prefer_native(&r, source));
    for (unsigned frame = 1; frame < EMU_SPARSE_FRAME_LIMIT; ++frame)
        assert(emu_video_prefer_native(&r, source));
    assert(!emu_video_prefer_native(&r, source));
    emu_video_set_fit(&r, r.area, r.fit);
    assert(emu_video_prefer_native(&r, source));
    emu_video_deinit(&r);
    assert(!r.previous[0] && !r.previous[1]);
    r.previous_pixels = SW * SH;
    for (unsigned frame = 0; frame < EMU_SPARSE_FRAME_LIMIT * 2; ++frame)
        assert(emu_video_prefer_native(&r, source));
    free(out[0]);
    free(out[1]);
}
#endif
static void rounded_display_test(void){
 emu_core_info.width=240;emu_core_info.height=160;emu_core_info.stride=240;
 emu_core_info.aspect_num=3;emu_core_info.aspect_den=2;
 const unsigned insets[]={12,12,12,12},mosaico[]={58,58,58,58},larger[]={58,58,100,58};
 emu_display_rect_t safe=emu_display_safe_rect(480,480,1,insets,mosaico);
 assert(safe.x==17 && safe.y==17 && safe.width==446 && safe.height==446);
 emu_video_renderer_t r;
 emu_video_init_display(&r,480,480,safe,mosaico,1);
 assert(r.view_x==0 && r.view_y==80 && r.view_width==480 && r.view_height==320);
 emu_video_set_fit(&r,safe,0);
 assert(r.view_x==120 && r.view_y==160 && r.view_width==240 && r.view_height==160);
 emu_video_set_fit(&r,safe,1);
 assert(r.view_width==480 && r.view_height==320);
 emu_video_deinit(&r);
 safe=emu_display_safe_rect(480,480,1,insets,larger);
 emu_video_init_display(&r,480,480,safe,larger,1);
 assert(r.view_x==safe.x && r.view_width==safe.width);
 emu_video_deinit(&r);
}
static void enlargement_test(unsigned numerator,unsigned denominator){
 /* Include packed rows, a four-pixel tail, odd pitches, shifted pointers,
  * and both cached buffers. Compare every output byte including padding. */
 const unsigned sizes[]={1,8,9,15,16,24,60,240,242,256,320};
 for(unsigned k=0;k<sizeof(sizes)/sizeof(*sizes);++k){
  unsigned sw=sizes[k],sh=7,w=sw*numerator/denominator,h=12;
  if(sw>EMU_MAX_SOURCE_WIDTH || sh>EMU_MAX_SOURCE_HEIGHT || w>EMU_DISPLAY_MAX_WIDTH)continue;
  for(unsigned odd=0;odd<2;++odd)for(unsigned shift=0;shift<2;++shift){
   unsigned ss=sw+odd,stride=w+odd;size_t count=stride*h+8;
   uint16_t *data=calloc(ss*sh+8,2),*out=calloc(count,2),*ref=calloc(count,2);
   assert(data&&out&&ref);uint16_t *src=data+shift,*dst=out+shift;
   for(unsigned i=0;i<ss*sh;++i)src[i]=(uint16_t)(i*109+73);
   emu_core_info.width=sw;emu_core_info.height=sh;emu_core_info.stride=ss;
   emu_core_info.aspect_num=w;emu_core_info.aspect_den=h;
   emu_video_renderer_t r;emu_video_init(&r,w,h,(emu_display_rect_t){0,0,w,h});
   emu_video_set_stride(&r,stride);uint8_t dirty[EMU_DISPLAY_MAX_HEIGHT];
   assert(r.view_width==w && r.view_height==h);
   for(unsigned frame=0;frame<6;++frame){
    if(frame==4)src[sw-1]^=0x5c73;
    memset(dirty,0,h);
    unsigned pixels=emu_video_render_cached(&r,dst,src,frame&1,frame<2,dirty);
    if(frame==2 || frame==3)assert(!pixels);
    for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x)
     ref[shift+y*stride+x]=src[(y*sh/h)*ss+x*sw/w];
    assert(!memcmp(out,ref,count*2));
   }
   emu_video_deinit(&r);free(data);free(out);free(ref);
  }
 }
}
int main(void){
 emu_core_defaults();
#if EMU_ADAPTIVE_RGB565_SCALE
 adaptive_video_test();
#endif
 uint16_t *source=malloc(523u*512u*2u);assert(source);
 for(unsigned n=0;n<sizeof(screens)/sizeof(*screens);++n){
  unsigned w=screens[n][0],h=screens[n][1],stride=w+7;
  size_t bytes=(stride*h+64)*2u;
  uint16_t *out[2]={calloc(1,bytes),calloc(1,bytes)},*reference=calloc(1,bytes);
  emu_video_renderer_t r;emu_controls_t *c=malloc(sizeof(*c));assert(out[0]&&out[1]&&reference&&c);
  emu_video_init(&r,w,h,(emu_display_rect_t){3,4,w-6,h-8});emu_video_set_stride(&r,stride);
  assert(!r.previous[0]&&!r.previous[1]&&!r.previous_pixels);
  emu_controls_init(c,w,h,(emu_display_rect_t){0,0,w,h});c->stride=stride;
  for(unsigned mode=0;mode<sizeof(sources)/sizeof(*sources);++mode){
   unsigned sw=sources[mode][0],sh=sources[mode][1],ss=sw+11;
   emu_core_info.width=sw;emu_core_info.height=sh;emu_core_info.stride=ss;
   emu_core_info.aspect_num=sources[mode][2];emu_core_info.aspect_den=sources[mode][3];
   if(sw>EMU_MAX_SOURCE_WIDTH || sh>EMU_MAX_SOURCE_HEIGHT){
    emu_video_sync(&r);assert(!r.view_width && !r.view_height);continue;
   }
   emu_video_sync(&r);assert(r.view_width && r.view_height);
   assert(r.view_x+r.view_width<=w && r.view_y+r.view_height<=h);
   for(size_t i=0;i<(size_t)ss*sh;++i)source[i]=(uint16_t)(i*109+73);
   memset(out[0],0,bytes);memset(out[1],0,bytes);
   unsigned previous_pressed[2]={0,0};
   for(unsigned frame=0;frame<24;++frame){
    unsigned index=frame&1,pressed=frame>=12 && frame<18?EMU_PAD_A|EMU_PAD_UP:0;
    unsigned force=frame<2;
    if(frame>=8 && frame<12)source[(frame*13%sh)*ss+(frame*7%sw)]^=0x5c73;
    uint8_t dirty[EMU_DISPLAY_MAX_HEIGHT]={0};
    unsigned changed=previous_pressed[index]^pressed,damaged=0;
    if(changed) {
     emu_controls_mark_pressed_rows(c,changed,dirty);
     for(unsigned y=r.view_y;y<r.view_y+r.view_height;++y)damaged+=dirty[y]!=0;
    }
    unsigned pixels=emu_video_render_cached(&r,out[index],source,index,force,dirty);
    if(changed && frame>12)assert(pixels==damaged*r.view_width && damaged<r.view_height);
    previous_pressed[index]=pressed;
    assert(r.previous[0]&&r.previous[1]&&r.previous_pixels==(size_t)sw*sh);
    if(frame>=2 && frame<8)assert(!pixels);
    emu_display_rect_t view={r.view_x,r.view_y,r.view_width,r.view_height};
    emu_controls_clear_bars_rows(c,out[index],&view,dirty);emu_controls_draw_rows(c,out[index],pressed,dirty);
    memset(reference,0,bytes);
    for(unsigned y=0;y<r.view_height;++y)for(unsigned x=0;x<r.view_width;++x)
     reference[(r.view_y+y)*stride+r.view_x+x]=source[(y*sh/r.view_height)*ss+x*sw/r.view_width];
    emu_controls_draw(c,reference,pressed);
    assert(!memcmp(out[index],reference,bytes));
   }
  }
  emu_video_deinit(&r);emu_video_deinit(&r);free(c);free(out[0]);free(out[1]);free(reference);
 }
 free(source);rounded_display_test();enlargement_test(4,3);enlargement_test(3,2);enlargement_test(5,2);enlargement_test(15,8);enlargement_test(69,40);enlargement_test(2,1);enlargement_test(3,1);puts("PASS: dynamic geometry, hires, aspect fit, two buffers, controls, strides and eight screen sizes");
}
