/* GPL-2.0-or-later. Layout and glyphs adapted from ../nes/controls.c. */
#include "controls.h"
#include "../controls/touch_layout.h"
#include "font8x8.h"
#include <string.h>

static uint8_t small_letter(char c,unsigned y) {
    static const char letters[]="ACELMNRSTU";
    static const uint8_t rows[][7]={
        {14,17,17,31,17,17,17},{15,16,16,16,16,16,15},
        {31,16,16,30,16,16,31},{16,16,16,16,16,16,31},
        {17,27,21,21,17,17,17},{17,25,25,21,19,19,17},
        {30,17,17,30,20,18,17},{15,16,16,14,1,1,30},
        {31,4,4,4,4,4,4},{17,17,17,17,17,17,14}};
    const char *p=strchr(letters,c);return p?rows[p-letters][y]:0;
}
static int rounded_inset(int y, int height, int radius) {
    int edge = y < height - 1 - y ? y : height - 1 - y;
    if (edge >= radius - 1) return 0;
    int dy = radius - edge - 1;
    int dx = radius - 1;
    const int limit = radius * radius - dy * dy;
    while (dx * dx >= limit) --dx;
    return radius - 1 - dx;
}

static bool direction_glyph(unsigned direction, unsigned x, unsigned y) {
    static const uint8_t chevron[8] = {0, 0x0c, 0x18, 0x30, 0x30, 0x18, 0x0c, 0};
    switch (direction) {
    case EMU_CONTROL_LEFT: return (chevron[y] >> (7 - x)) & 1;
    case EMU_CONTROL_RIGHT: return (chevron[y] >> x) & 1;
    case EMU_CONTROL_UP: return (chevron[x] >> (7 - y)) & 1;
    default: return (chevron[7 - x] >> y) & 1;
    }
}

/* One byte per span: two bits for the mask part and six for length - 1.
 * Each row's count lets drawing skip clean rows without decoding them. */
static size_t encode_mask_row(uint8_t *out,size_t capacity,const uint8_t *row,unsigned width) {
    if(!capacity)return 0;
    size_t count=1;
    for(unsigned x=0;x<width;) {
        unsigned part=row[x],end=x+1;
        while(end<width && end-x<64 && row[end]==part)++end;
        if(count==capacity || count>UINT8_MAX)return 0;
        out[count++]=(uint8_t)(((end-x-1)<<2)|part);
        x=end;
    }
    out[0]=(uint8_t)(count-1);
    return count;
}

void emu_controls_set_area(emu_controls_t *c,emu_display_rect_t safe) {
    if(!safe.width || !safe.height)safe=(emu_display_rect_t){0,0,c->width,c->height};
    if(c->scale_q16 && c->safe.x==safe.x && c->safe.y==safe.y &&
       c->safe.width==safe.width && c->safe.height==safe.height)return;
    c->safe=safe;
    emu_touch_rect_t rects[EMU_TOUCH_COUNT];
    c->scale_q16=emu_touch_layout(rects,safe.width,safe.height,EMU_CONTROLLER_STYLE,safe.x,safe.y);
    emu_control_button_t layout[EMU_CONTROLS_COUNT]={
        {0,0,0,0,EMU_PAD_LEFT,0,"<",0},
        {0,0,0,0,EMU_PAD_RIGHT,0,">",0},
        {0,0,0,0,EMU_PAD_UP,0,"^",0},
        {0,0,0,0,EMU_PAD_DOWN,0,"v",0},
        {0,0,0,0,EMU_PAD_SELECT,0,"SELECT",0},
        {0,0,0,0,EMU_PAD_START,0,"START",0},
        {0,0,0,0,0,0,"",0},
        {0,0,0,0,EMU_PAD_B,0x6808,"B",0},
        {0,0,0,0,EMU_PAD_A,0x980b,"A",0},
        {0,0,0,0,EMU_PAD_X,0x180b,"X",0},
        {0,0,0,0,EMU_PAD_Y,0x1108,"Y",0},
        {0,0,0,0,EMU_PAD_L,0,"L",0},
        {0,0,0,0,EMU_PAD_R,0,"R",0},
    };
#if EMU_CONTROLLER_STYLE == 6
    const unsigned slots[]={EMU_CONTROL_A,EMU_CONTROL_B,EMU_CONTROL_X,EMU_CONTROL_Y,EMU_CONTROL_L,EMU_CONTROL_R};
    const uint16_t bits[]={EMU_PAD_A,EMU_PAD_B,EMU_PAD_Y,EMU_PAD_X,EMU_PAD_L,EMU_PAD_R};
    const char *labels[]={"A","B","C","X","Y","Z"};
    for(unsigned n=0;n<6;++n){layout[slots[n]].bit=bits[n];layout[slots[n]].label=labels[n];layout[slots[n]].tint=0x4008;}
#endif
    c->mask_used=0;c->cached_alpha=255;c->mask_ready=false;
    for(unsigned i=0;i<EMU_CONTROLS_COUNT;++i) {
        emu_control_button_t *b=&c->buttons[i];*b=layout[i];
        b->x=rects[i].x;b->y=rects[i].y;b->w=rects[i].w;b->h=rects[i].h;
        if (b->w <= 0 || b->h <= 0 || (unsigned)b->w > EMU_DISPLAY_MAX_WIDTH)
            b->w = b->h = 0;
    }
}

static void prepare_masks(emu_controls_t *c) {
    const unsigned q = c->scale_q16;
    unsigned scale = (q + 32768) >> 16;
    if (!scale) scale = 1;
    uint8_t row[EMU_DISPLAY_MAX_WIDTH];
    for(unsigned i=0;i<EMU_CONTROLS_COUNT;++i) {
        emu_control_button_t *b = &c->buttons[i];
        if (!b->w) continue;
        b->mask_offset=c->mask_used;
        int radius=emu_touch_px(i>=6?11:6,q);
        if(radius>b->w/2)radius=b->w/2;if(radius>b->h/2)radius=b->h/2;
        if(radius<1)radius=1;
        unsigned count=strlen(b->label),small=count>1;
        unsigned logical_width=small?count*6-1:8,logical_height=small?7:8;
        unsigned lw=logical_width*scale,lh=logical_height*scale;
        if(lw>(unsigned)b->w-4){lw=b->w>4?b->w-4:1;lh=(logical_height*lw+logical_width-1)/logical_width;}
        int left=(b->w-(int)lw)/2,top=(b->h-(int)lh)/2;
        for(int yy=0;yy<b->h;++yy) {
            /* Rounded corners are symmetric. Compute the border and interior
             * spans once per row, so the first draw avoids per-pixel tests. */
            int inset = rounded_inset(yy, b->h, radius);
            memset(row, 0, (size_t)b->w);
            memset(row + inset, 2, (size_t)(b->w - 2 * inset));
            if (radius > 1 && yy > 0 && yy < b->h - 1) {
                int inner = 1 + rounded_inset(yy - 1, b->h - 2, radius - 1);
                memset(row + inner, 1, (size_t)(b->w - 2 * inner));
            }
            if(yy>=top && (unsigned)(yy-top)<lh) {
                unsigned sy=(unsigned)(yy-top)*logical_height/lh;
                for(unsigned xx=0;xx<lw;++xx) {
                    unsigned sx=xx*logical_width/lw;
                    unsigned ink;
                    if(i<=EMU_CONTROL_DOWN)ink=direction_glyph(i,sx,sy);
                    else if(i==EMU_CONTROL_MENU)ink=sy>=1 && sy<=6 && (0x66 & (1u<<sx));
                    else if(small)ink=sx%6<5 && (small_letter(b->label[sx/6],sy)&(1u<<(4-sx%6)));
                    else ink=font8x8_basic[(unsigned char)b->label[0]&127][sy]&(1u<<sx);
                    int at=left+(int)xx;
                    if(ink && at>=0 && at<b->w)row[at]=3;
                }
            }
            size_t bytes=encode_mask_row(c->mask+c->mask_used,
                EMU_CONTROLS_MASK_BYTES-c->mask_used,row,(unsigned)b->w);
            if(!bytes) {
                c->mask_used=b->mask_offset;
                b->w=b->h=0;
                break;
            }
            c->mask_used+=bytes;
        }
    }
    c->mask_ready = true;
}
void emu_controls_init(emu_controls_t *c,unsigned width,unsigned height,emu_display_rect_t safe) {
    c->width=width;c->height=height;c->stride=width;c->alpha=3;
    c->controller_hidden=0;c->cached_pressed=0;c->scale_q16=0;
    emu_controls_set_area(c,safe);
}
unsigned emu_controls_cycle(emu_controls_t *c) {
    c->alpha=c->alpha==3?2:(c->alpha==2?5:(c->alpha==5?0:3));return c->alpha;
}
int emu_controls_visible(const emu_controls_t *c){return c->alpha && !c->controller_hidden;}
int emu_controls_use_controller(const emu_controls_t *c){return c->controller_hidden;}
int emu_controls_use_touch(const emu_controls_t *c){return !c->controller_hidden;}
int emu_controls_hit(const emu_controls_t *c,int x,int y) {
    unsigned q=c->scale_q16;
    if(c->controller_hidden || x<(int)c->safe.x || x>=(int)(c->safe.x+c->safe.width) ||
       y<(int)c->safe.y || y>=(int)(c->safe.y+c->safe.height)-emu_touch_gesture_margin(q))return 0;
    if(!c->alpha) {
        const emu_control_button_t *pause=&c->buttons[EMU_CONTROL_MENU];
        return x>=pause->x && x<pause->x+pause->w && y>=pause->y && y<pause->y+pause->h ? -1 : 0;
    }
    emu_touch_rect_t b[EMU_CONTROLS_COUNT];
    for(unsigned i=0;i<EMU_CONTROLS_COUNT;++i)b[i]=(emu_touch_rect_t){c->buttons[i].x,c->buttons[i].y,c->buttons[i].w,c->buttons[i].h};
    int target=emu_touch_target(b,EMU_CONTROLS_COUNT,x,y,q);
    if(target>=16){unsigned bits=target-16,result=0;for(unsigned i=0;i<4;++i)if(bits&(1u<<i))result|=c->buttons[i].bit;return result;}
    return target<0?0:(c->buttons[target].bit?c->buttons[target].bit:-1);
}
static void update(emu_controls_t *c,unsigned pressed) {
    if(c->cached_alpha==c->alpha && c->cached_pressed==pressed)return;
    for(unsigned i=0;i<EMU_CONTROLS_COUNT;++i) {
        unsigned down=(c->buttons[i].bit&pressed)!=0;
        if(c->cached_alpha==c->alpha && ((c->cached_pressed&c->buttons[i].bit)!=0)==down)continue;
        unsigned alpha=(i==EMU_CONTROL_MENU && !c->alpha?3:c->alpha)+(down?2:0);if(alpha>8)alpha=8;
        for(unsigned part=1;part<=3;++part) {
            unsigned a=alpha+(part==2?1:part==3?3:0);if(a>8)a=8;
            uint16_t color=part==1?c->buttons[i].tint:0xffff;
            unsigned style=i*3+part;
            /* The spaced RGB fields leave room to multiply all three
             * channels without carries. Round each independently by +4. */
            c->blend[style]=(emu_control_blend_t){8-a,
                emu_controls_pack_rgb565(color)*a+UINT32_C(0x00802004)};
        }
    }
    c->cached_alpha=c->alpha;c->cached_pressed=pressed;
}
void emu_controls_mark_pressed_rows(const emu_controls_t *c,unsigned changed,uint8_t *dirty) {
    for(unsigned i=0;i<EMU_CONTROLS_COUNT;++i) {
        const emu_control_button_t *b=&c->buttons[i];
        if(!(b->bit&changed) || b->w<=0)continue;
        int top=b->y<0?0:b->y;
        int bottom=b->y+b->h<(int)c->height?b->y+b->h:(int)c->height;
        if(top<bottom)memset(dirty+top,1,(size_t)(bottom-top));
    }
}
void emu_controls_clear_bars_rows(const emu_controls_t *c,uint16_t *out,const emu_display_rect_t *view,const uint8_t *dirty) {
    if(c->controller_hidden)return;
    unsigned stride=c->stride?c->stride:c->width;
    const unsigned first=c->alpha?0:EMU_CONTROL_MENU, end=c->alpha?EMU_CONTROLS_COUNT:EMU_CONTROL_MENU+1;
    for(unsigned i=first;i<end;++i) {
        const emu_control_button_t *b=&c->buttons[i];
        for(int yy=0;yy<b->h;++yy) {
            int y=b->y+yy;if(y<0 || y>=(int)c->height)continue;
            if(dirty && !dirty[y])continue;
            int left=b->x<0?0:b->x,right=b->x+b->w;
            if(right>(int)c->width)right=c->width;if(right<=left)continue;
            uint16_t *row=out+(unsigned)y*stride;
            if(y<(int)view->y || y>=(int)(view->y+view->height))memset(row+left,0,(right-left)*2u);
            else {
                int end=right<(int)view->x?right:(int)view->x;
                if(end>left)memset(row+left,0,(end-left)*2u);
                int begin=left>(int)(view->x+view->width)?left:(int)(view->x+view->width);
                if(right>begin)memset(row+begin,0,(right-begin)*2u);
            }
        }
    }
}
void emu_controls_draw_rows(emu_controls_t *c,uint16_t *out,unsigned pressed,const uint8_t *dirty) {
    if(c->controller_hidden)return;
    if (!c->mask_ready) prepare_masks(c);
    update(c,pressed);
    unsigned stride=c->stride?c->stride:c->width;
    const unsigned first=c->alpha?0:EMU_CONTROL_MENU, end=c->alpha?EMU_CONTROLS_COUNT:EMU_CONTROL_MENU+1;
    for(unsigned i=first;i<end;++i) {
        const emu_control_button_t *b=&c->buttons[i];
        const int left=b->x<0?0:b->x;
        const int right=b->x+b->w<(int)c->width?b->x+b->w:(int)c->width;
        const int top=b->y<0?0:b->y;
        const int bottom=b->y+b->h<(int)c->height?b->y+b->h:(int)c->height;
        if(left>=right || top>=bottom)continue;
        const emu_control_blend_t *styles=c->blend+i*3;
        const uint8_t *runs=c->mask+b->mask_offset;
        for(int y=b->y;y<top;++y)runs+=1+*runs;
        for(int y=top;y<bottom;++y) {
            unsigned count=*runs++;
            const uint8_t *end=runs+count;
            if(!dirty || dirty[y]) {
                uint16_t *row=out+(unsigned)y*stride;
                int x=b->x;
                for(;runs<end;++runs) {
                    unsigned token=*runs,part=token&3u;
                    int next=x+(int)(token>>2)+1;
                    int start=x>left?x:left;
                    int stop=next<right?next:right;
                    if(part && start<stop) {
                        emu_control_blend_t style=styles[part];
                        if(!style.inverse_alpha) {
                            uint16_t color=emu_controls_blend_rgb565(style,0);
                            for(int px=start;px<stop;++px)row[px]=color;
                        } else {
                            for(int px=start;px<stop;++px)
                                row[px]=emu_controls_blend_rgb565(style,row[px]);
                        }
                    }
                    x=next;
                }
            }
            runs=end;
        }
    }
}
void emu_controls_clear_bars(const emu_controls_t *c,uint16_t *out,const emu_display_rect_t *view) {
    emu_controls_clear_bars_rows(c,out,view,NULL);
}
void emu_controls_draw(emu_controls_t *c,uint16_t *out,unsigned pressed) {
    emu_controls_draw_rows(c,out,pressed,NULL);
}
