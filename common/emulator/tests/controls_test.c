/* Check NES-style hit targets and RGB565 cache against arithmetic blending. */
#include "controls.h"
#include "../../controls/touch_layout.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint16_t blend(unsigned back,unsigned front,unsigned alpha) {
    unsigned r=(((back>>11)*(8-alpha)+(front>>11)*alpha+4)/8)<<11;
    unsigned g=(((((back>>5)&63)*(8-alpha)+((front>>5)&63)*alpha+4)/8)<<5);
    unsigned b=((back&31)*(8-alpha)+(front&31)*alpha+4)/8;
    return r|g|b;
}
int main(void) {
    const unsigned sizes[][2]={{200,160},{296,240},{320,240},{240,320},{480,480},{800,480},
                               {480,854},{854,480},{854,854}};
    emu_controls_t *c=malloc(sizeof(*c));assert(c);
    for(unsigned n=0;n<sizeof(sizes)/sizeof(*sizes);++n) {
        unsigned w=sizes[n][0],h=sizes[n][1],stride=w+7;
        emu_controls_init(c,w,h,(emu_display_rect_t){8,4,w-16,h-8});c->stride=stride;
        assert(c->mask_used && c->mask_used<=EMU_CONTROLS_MASK_BYTES);
        emu_touch_rect_t expected[EMU_TOUCH_COUNT];
        emu_touch_layout(expected,c->safe.width,c->safe.height,EMU_CONTROLLER_STYLE,c->safe.x,c->safe.y);
        for(unsigned i=0;i<EMU_CONTROLS_COUNT;++i) {
            const emu_control_button_t *b=&c->buttons[i];
            assert(b->w==expected[i].w && b->h==expected[i].h);
            if(!b->w || !b->h)continue;
            assert(b->x>=(int)c->safe.x && b->x+b->w<=(int)(c->safe.x+c->safe.width));
            assert(b->y>=(int)c->safe.y && b->y+b->h<=(int)(c->safe.y+c->safe.height));
            assert(b->y+b->h<=(int)(c->safe.y+c->safe.height)-24);
            int bit=emu_controls_hit(c,b->x+b->w/2,b->y+b->h/2);
            assert(bit==(b->bit?b->bit:-1));
        }
        assert(!emu_controls_hit(c,w/2,h/4));
        unsigned diagonal=emu_controls_hit(c,c->buttons[0].x+1,c->buttons[2].y+1);
        assert(diagonal==(EMU_PAD_LEFT|EMU_PAD_UP));
        int cx=c->buttons[2].x+c->buttons[2].w/2,cy=c->buttons[0].y+c->buttons[0].h/2;
        assert(!emu_controls_hit(c,cx,cy));
        int step=c->buttons[2].w/3;
        assert(emu_controls_hit(c,cx+step,cy)==EMU_PAD_RIGHT);
        const emu_control_button_t *action=&c->buttons[8],*menu=&c->buttons[6];
        assert(emu_controls_hit(c,action->x+action->w+1,action->y+action->h/2)==action->bit);
        assert(!emu_controls_hit(c,menu->x+menu->w/2,menu->y-3));
        assert(!emu_controls_hit(c,cx,c->safe.y+c->safe.height-1));
        size_t pixels=stride*h+64;
        uint16_t *a=malloc(pixels*2),*b=malloc(pixels*2);assert(a && b);
        emu_display_rect_t view={w/6,h/7,w*2/3,h*2/3};
        for(unsigned frame=0;frame<4;++frame) {
            unsigned pressed=frame&1?EMU_PAD_A|EMU_PAD_UP:0;
            for(size_t i=0;i<pixels;++i)a[i]=0xdead;
            for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x) {
                unsigned game=x>=view.x && x<view.x+view.width && y>=view.y && y<view.y+view.height;
                uint16_t color=game?(uint16_t)((x+y*w)*109+frame*193):0;
                a[y*stride+x]=color;
                if(!frame || game)b[y*stride+x]=color;
            }
            if(!frame)for(size_t i=0;i<pixels;++i)b[i]=a[i];
            emu_controls_clear_bars(c,b,&view);
            emu_controls_draw(c,a,pressed);emu_controls_draw(c,b,pressed);
            assert(!memcmp(a,b,pixels*2));
        }
        if(!n)for(unsigned i=0;i<EMU_CONTROLS_COUNT;++i)for(unsigned part=1;part<=3;++part) {
            unsigned a=c->alpha+(c->buttons[i].bit&(EMU_PAD_A|EMU_PAD_UP)?2:0);
            a+=part==2?1:part==3?3:0;if(a>8)a=8;
            unsigned style=i*3+part,color=part==1?c->buttons[i].tint:0xffff;
            for(unsigned v=0;v<65536;++v)assert(emu_controls_blend_rgb565(c->blend[style],v)==blend(v,color,a));
        }
        emu_display_rect_t area=c->safe;
        unsigned alpha=c->alpha;
        assert(c->cached_alpha==alpha);
        emu_controls_set_area(c,area);
        assert(c->cached_alpha==alpha);
        c->controller_hidden=1;
        ++area.x;
        int button_x=c->buttons[0].x;
        emu_controls_set_area(c,area);
        assert(c->buttons[0].x==button_x+1);
        assert(c->cached_alpha!=alpha && c->alpha==alpha && c->stride==stride);
        assert(c->controller_hidden && !emu_controls_hit(c,w/2,h/2));
        free(a);free(b);
    }
    free(c);
    puts("PASS: nine resolutions, safe area changes, RGB565 blends and repeated-frame bar restoration");
}
