/* Direct indexed-color to mapped RGB565 output. GPL-3.0-or-later. */
#include "framebuffer.h"
#include "font8x8.h"
#include <string.h>

static uint16_t source_x[320], source_y[240];
static int old_dw, old_dh, old_sw, old_sh;

void port_blit(uint16_t *dest, int dw, int dh, const uint8_t *pixels,
               int sw, int sh, int pitch, const uint16_t palette[256],
               const port_cursor_t *cursor) {
  if (dw != old_dw || dh != old_dh || sw != old_sw || sh != old_sh) {
    /* Keep the original 320x240 logical sampling grid, including on displays
     * such as 296x222. This avoids a change in the cursor or pixel positions. */
    for (int x = 0; x < dw; ++x) source_x[x] = (x * 320 / dw) * sw / 320;
    for (int y = 0; y < dh; ++y) source_y[y] = (y * 240 / dh) * sh / 240;
    old_dw = dw; old_dh = dh; old_sw = sw; old_sh = sh;
  }
  for (int y = 0; y < dh; ++y) {
    const uint8_t *row = pixels + (size_t)source_y[y] * pitch;
    uint16_t *out = dest + (size_t)y * dw;
    /* 320x200 engines repeat 40 rows on a 320x240 panel. Reuse their
     * resolved RGB565 row; the cursor is composed after the whole image. */
    if(y && source_y[y]==source_y[y-1]) {
      memcpy(out,out-dw,(size_t)dw*sizeof(*out));
      continue;
    }
    if (dw == 320 && sw == 320) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
      if (!((uintptr_t)out & 3u)) {
        out = __builtin_assume_aligned(out, 4);
        for (int x = 0; x < dw; x += 2) {
          uint32_t pair = palette[row[x]] | (uint32_t)palette[row[x+1]] << 16;
          __builtin_memcpy(out+x, &pair, sizeof(pair));
        }
      } else
#endif
      for (int x = 0; x < dw; ++x) out[x] = palette[row[x]];
    }
#ifndef PORT_CNC_GATHER_BLIT
    else if(dw==320 && sw==640) {
      for(int x=0;x<320;++x)out[x]=palette[row[x*2]];
    }
#endif
    else
      for (int x = 0; x < dw; ++x) out[x] = palette[row[source_x[x]]];
  }
  if (!cursor || !cursor->pixels || cursor->width <= 0 || cursor->height <= 0)
    return;
  int x0 = 0, x1 = dw;
  while (x0 < x1 && source_x[x0] < cursor->x) ++x0;
  while (x1 > x0 && source_x[x1-1] >= cursor->x + cursor->width) --x1;
  for (int y = 0; y < dh; ++y) {
    int cy = source_y[y] - cursor->y;
    if (cy < 0 || cy >= cursor->height) continue;
    const uint8_t *row = cursor->pixels + (size_t)cy * cursor->width;
    for (int x = x0; x < x1; ++x) {
      uint8_t color = row[source_x[x] - cursor->x];
      if (color) dest[y * dw + x] = palette[color];
    }
  }
}

static int scaled(int value, int size, int logical) {
  return (value * size + logical - 1) / logical;
}
static void pixel(uint16_t *dest, int w, int h, int x, int y, uint16_t c) {
  if (x < 0 || x >= 320 || y < 0 || y >= 240) return;
  if (w == 320 && h == 240) {dest[y*320+x]=c;return;}
  for (int dy = scaled(y,h,240); dy < scaled(y+1,h,240); ++dy)
    for (int dx = scaled(x,w,320); dx < scaled(x+1,w,320); ++dx)
      dest[dy*w+dx] = c;
}
void port_draw_text(uint16_t *dest, int w, int h, int x, int y, const char *s) {
  for (; *s; ++s, x += 8) {
    if (*s == '\n') {x = 8; y += 10; continue;}
    if (x > 312) {x = 8; y += 10;}
    if (y > 230) break;
    const uint8_t *glyph = font8x8_basic[(unsigned char)*s & 127];
    for (int j = 0; j < 8; ++j)
      for (int i = 0; i < 8; ++i)
        if (glyph[j] & (1 << i)) pixel(dest,w,h,x+i,y+j,0xffff);
  }
}
typedef struct {int x,y,w,h; const char *label; int key;} Control;
#ifdef PORT_RTS
#define RTS_CONFIRM , {240,0,40,24,"OK",13}
#else
#define RTS_CONFIRM
#endif
#ifdef PORT_SDL_CONTROLLER
#define CONTROL_DEFAULTS \
  {38,136,28,30,"^",224}, {38,200,28,30,"v",225}, \
  {6,168,30,30,"<",226}, {68,168,30,30,">",227}, \
  {270,166,42,38,"A",228}, {224,192,42,38,"B",229}, \
  {224,142,42,38,"X",232}, {270,116,42,38,"Y",233}, \
  {134,208,52,24,"START",230}, {134,178,52,24,"SEL",231}, \
  {6,6,36,24,"L",234}, {278,6,36,24,"R",235}
#define CONTROL_BEGIN 0
#define CONTROL_END (sizeof(controls)/sizeof(controls[0]))
#else
/* Fullscreen hides the status bar, but a touch at its top edge can still
 * start a system gesture. Keep both labels and hit boxes below that strip. */
#if defined(PORT_DUKE_CONTROLLER) || defined(PORT_PAK_MEDIA_HANDLES)
#define FPS_TOP_CONTROLS {16,20,44,30,"MENU",27}, {276,20,44,30,"WPN",'q'},
#else
#define FPS_TOP_CONTROLS {0,0,38,23,"MENU",27}, {280,0,40,24,"WPN",'q'},
#endif
#define CONTROL_DEFAULTS \
  FPS_TOP_CONTROLS \
  {276,116,44,26,"USE",'e'}, {276,148,44,28,"JMP",' '}, \
  {268,192,52,48,"FIRE",200}, {280,0,40,24,"RMB",202} RTS_CONFIRM
#define CONTROL_BEGIN (rts?5:0)
#define CONTROL_END (rts?sizeof(controls)/sizeof(controls[0]):5)
#endif
static const Control control_defaults[] = {CONTROL_DEFAULTS};
static Control controls[] = {CONTROL_DEFAULTS};
static int controls_visible = 1;
#undef CONTROL_DEFAULTS
#undef FPS_TOP_CONTROLS
#undef RTS_CONFIRM
static int clamp(int value,int low,int high) {
  return value<low?low:value>high?high:value;
}
void port_controls_safe_area(int top,int right,int bottom,int left) {
  top=clamp(top,0,239);bottom=clamp(bottom,0,239-top);
  left=clamp(left,0,319);right=clamp(right,0,319-left);
  for(unsigned i=0;i<sizeof(controls)/sizeof(controls[0]);++i) {
    controls[i]=control_defaults[i];
    Control *b=&controls[i];
    if(b->w>320-left-right)b->w=320-left-right;
    if(b->h>240-top-bottom)b->h=240-top-bottom;
    b->x=clamp(b->x,left,320-right-b->w);
    b->y=clamp(b->y,top,240-bottom-b->h);
  }
}
int port_controls_set_visible(int visible) {
  visible = !!visible;
  int changed = controls_visible != visible;
  controls_visible = visible;
  return changed;
}
int port_controls_visible(void) { return controls_visible; }
int port_control_key_at(int x,int y,int rts) {
  if (!controls_visible) return 0;
  for(unsigned i=CONTROL_BEGIN;i<CONTROL_END;++i) {
    const Control *b=&controls[i];
    if(x>=b->x && x<b->x+b->w && y>=b->y && y<b->y+b->h)return b->key;
  }
  return 0;
}
void port_draw_controls(uint16_t *dest, int w, int h, int rts) {
  if (!controls_visible) return;
  for (unsigned i = CONTROL_BEGIN; i < CONTROL_END; ++i) {
    int bx=controls[i].x, by=controls[i].y, bw=controls[i].w, bh=controls[i].h;
    if (w==320 && h==240) {
      for(int y=by;y<by+bh;++y) {
        uint16_t *row=dest+y*w+bx;
        if(y==by || y==by+bh-1) {
          for(int x=0;x<bw;++x)row[x]=0xffff;
        } else {
          row[0]=row[bw-1]=0xffff;
          for(int x=1;x<bw-1;++x)row[x]=rts?0:(row[x]&0xf7de)>>1;
        }
      }
    } else for (int y=scaled(by,h,240); y<scaled(by+bh,h,240); ++y)
      for (int x=scaled(bx,w,320); x<scaled(bx+bw,w,320); ++x) {
        int lx=x*320/w, ly=y*240/h;
        uint16_t *p=&dest[y*w+x];
        *p=lx==bx || lx==bx+bw-1 || ly==by || ly==by+bh-1
               ? 0xffff : rts ? 0 : (*p & 0xf7de) >> 1;
      }
    if(bw>=(int)strlen(controls[i].label)*8 && bh>=8)
      port_draw_text(dest,w,h,bx+(bw-(int)strlen(controls[i].label)*8)/2,
                    by+(bh-8)/2,controls[i].label);
  }
}
