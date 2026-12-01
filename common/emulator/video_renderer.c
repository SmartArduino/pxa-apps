/* Dynamic console geometry and mapped RGB565 surfaces. MPL-2.0. */
#include "video_renderer.h"
#include <stdlib.h>
#include <string.h>
/* WASI's byte-wise memcmp repeatedly checks linear-memory bounds in AOT.
 * Compare aligned RGB565 rows in native words, with exact tail bounds. Keep
 * the portable byte path for odd strides and externally supplied buffers. */
typedef uint32_t emu_video_word_t __attribute__((__may_alias__));
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
typedef uint32_t emu_video_half_aligned_word_t __attribute__((__aligned__(2), __may_alias__));
static inline uint32_t repeat_low_pixel(uint32_t pair) {
    return (pair&0xffffu)|(pair<<16);
}
static inline uint32_t repeat_high_pixel(uint32_t pair) {
    return (pair>>16)|(pair&0xffff0000u);
}
#endif
static int row_equal(const uint16_t *a,const uint16_t *b,unsigned pixels){
    if(((uintptr_t)a|(uintptr_t)b)&3u)return !memcmp(a,b,pixels*2u);
    const emu_video_word_t *x=(const emu_video_word_t *)a,*y=(const emu_video_word_t *)b;
    while(pixels>=8){
        if((x[0]^y[0])|(x[1]^y[1])|(x[2]^y[2])|(x[3]^y[3]))return 0;
        x+=4;y+=4;pixels-=8;
    }
    while(pixels>=2){if(*x++!=*y++)return 0;pixels-=2;}
    return !pixels || *(const uint16_t *)x==*(const uint16_t *)y;
}
static void scale_row(const emu_video_renderer_t *r,uint16_t *dst,const uint16_t *src){
    unsigned x=0;
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    if (r->view_width == r->source_width * 2u) {
        if ((uintptr_t)dst & 2u) {
            /* The 640-pixel MD picture starts at x=107 on ESPP4-A.
             * Align after one pixel, then pair consecutive source colors. */
            uint32_t previous = src[0];
            dst[0] = (uint16_t)previous;
            emu_video_word_t *out = (emu_video_word_t *)(dst + 1);
            for (unsigned sx = 1; sx < r->source_width; ++sx) {
                uint32_t next = src[sx];
                *out++ = previous | (next << 16);
                previous = next;
            }
            dst[r->view_width - 1] = (uint16_t)previous;
        } else {
            emu_video_word_t *out = (emu_video_word_t *)dst;
            for (unsigned sx = 0; sx < r->source_width; ++sx) {
                uint32_t color = src[sx];
                out[sx] = color | (color << 16);
            }
        }
        return;
    }
    if(r->view_width==r->source_width*3u){
        /* At 720x480 the 240x160 GBA picture starts at odd X on an
         * 854-pixel panel. Align the destination with one triplet, then
         * store two source pixels as three contiguous 32-bit words. */
        unsigned sx=0;
        if((uintptr_t)dst&2u){
            dst[0]=dst[1]=dst[2]=src[sx++];
            x=3;
        }
        emu_video_word_t *words=(emu_video_word_t *)(dst+x);
        for(;sx+1<r->source_width;sx+=2,words+=3){
            unsigned a=src[sx],b=src[sx+1];
            words[0]=a|(a<<16);
            words[1]=a|(b<<16);
            words[2]=b|(b<<16);
        }
        if(sx<r->source_width){
            uint16_t *tail=dst+sx*3;
            tail[0]=tail[1]=tail[2]=src[sx];
        }
        return;
    }
    /* A centered 640-pixel SNES row begins at an odd X on ESPP4-A.
     * Peel the first five output pixels so the remaining groups are aligned. */
    if(r->view_width*2u==r->source_width*5u &&
       !((uintptr_t)src&3u) && ((uintptr_t)dst&2u)){
        const emu_video_word_t *in=(const emu_video_word_t *)src;
        uint32_t first=*in++;
        dst[0]=(uint16_t)first;
        emu_video_word_t *out=(emu_video_word_t *)(dst+1);
        *out++=repeat_low_pixel(first);
        *out++=repeat_high_pixel(first);
        x=5;
        for(;x+10<=r->view_width;x+=10,in+=2,out+=5){
            uint32_t ab=in[0],cd=in[1];
            out[0]=repeat_low_pixel(ab);
            out[1]=ab;
            out[2]=(ab>>16)|(cd<<16);
            out[3]=repeat_low_pixel(cd);
            out[4]=repeat_high_pixel(cd);
        }
        if(x<r->view_width){
            uint32_t ab=*in;
            out[0]=repeat_low_pixel(ab);
            out[1]=ab;
            dst[x+4]=(uint16_t)(ab>>16);
        }
        return;
    }
    if(r->view_width*2u==r->source_width*5u){
        emu_video_half_aligned_word_t *out=(emu_video_half_aligned_word_t *)dst;
        for(unsigned sx=0;x+10<=r->view_width;x+=10,sx+=4,out+=5){
            uint32_t a=src[sx],b=src[sx+1],c=src[sx+2],d=src[sx+3];
            out[0]=a|(a<<16);
            out[1]=a|(b<<16);
            out[2]=b|(c<<16);
            out[3]=c|(c<<16);
            out[4]=d|(d<<16);
        }
    }
    /* At 480 pixels wide, two consecutive groups of eight SNES pixels map
     * to 30 output pixels. Pair across the shared boundary to keep all
     * stores aligned and avoid loading the nearest-neighbor map. */
    if(!x && r->view_width*8u==r->source_width*15u && !(((uintptr_t)src|(uintptr_t)dst)&3u)){
        const emu_video_word_t *in=(const emu_video_word_t *)src;
        emu_video_word_t *out=(emu_video_word_t *)dst;
        for(;x+30<=r->view_width;x+=30,in+=8,out+=15){
            uint32_t ab=in[0],cd=in[1],ef=in[2],gh=in[3];
            uint32_t ij=in[4],kl=in[5],mn=in[6],op=in[7];
            out[0]=repeat_low_pixel(ab);
            out[1]=repeat_high_pixel(ab);
            out[2]=repeat_low_pixel(cd);
            out[3]=repeat_high_pixel(cd);
            out[4]=repeat_low_pixel(ef);
            out[5]=repeat_high_pixel(ef);
            out[6]=repeat_low_pixel(gh);
            out[7]=(gh>>16)|(ij<<16);
            out[8]=ij;
            out[9]=(ij>>16)|(kl<<16);
            out[10]=kl;
            out[11]=(kl>>16)|(mn<<16);
            out[12]=mn;
            out[13]=(mn>>16)|(op<<16);
            out[14]=op;
        }
    }
    /* On a 480-pixel panel a 320-pixel Mega Drive row maps abcd to aabccd. */
    if(!x && r->view_width*2u==r->source_width*3u &&
        !(((uintptr_t)src|(uintptr_t)dst)&3u)){
        const emu_video_word_t *in=(const emu_video_word_t *)src;
        emu_video_word_t *out=(emu_video_word_t *)dst;
        for(;x+6<=r->view_width;x+=6,in+=2,out+=3){
            uint32_t ab=in[0],cd=in[1];
            out[0]=(ab&0xffffu)*0x10001u;
            out[1]=(ab>>16)|(cd<<16);
            out[2]=cd;
        }
    }
    /* A 3:4 enlargement maps abcdef to aabcddef. Transfer six source pixels
     * as three aligned words and write four words, avoiding eight lookup
     * table reads and individual halfword stores. The tail and unaligned
     * rows retain the general nearest-neighbor path. No extra frame copy. */
    if(!x && r->view_width*3u==r->source_width*4u && !(((uintptr_t)src|(uintptr_t)dst)&3u)){
        const emu_video_word_t *in=(const emu_video_word_t *)((uintptr_t)src&~(uintptr_t)3);
        emu_video_word_t *out=(emu_video_word_t *)((uintptr_t)dst&~(uintptr_t)3);
        for(;x+8<=r->view_width;x+=8,in+=3,out+=4){
            uint32_t ab=in[0],cd=in[1],ef=in[2];
            out[0]=(ab&0xffffu)*0x10001u;
            out[1]=(ab>>16)|(cd<<16);
            out[2]=(cd>>16)*0x10001u;
            out[3]=ef;
        }
    }
    if(!x && r->view_width>r->source_width){
        /* Fractional enlargement, including the ESP-Mosaico safe area.
         * Keep the nearest-neighbor map and combine adjacent output stores. */
        if((uintptr_t)dst&2u){dst[0]=src[r->sx[0]];x=1;}
        emu_video_word_t *words=(emu_video_word_t *)(dst+x);
        for(;x+1<r->view_width;x+=2,++words){
            uint32_t left=src[r->sx[x]],right=src[r->sx[x+1]];
            *words=left|(right<<16);
        }
    }
#endif
    for(;x<r->view_width;++x)dst[x]=src[r->sx[x]];
}
static emu_display_rect_t fit_view(const emu_video_renderer_t *r,emu_display_rect_t a){
    unsigned vw=a.width,vh=a.height;
    if(!r->fit && r->source_width<=vw && r->source_height<=vh){vw=r->source_width;vh=r->source_height;}
    else if((uint64_t)vw*r->aspect_den>(uint64_t)vh*r->aspect_num)vw=(uint64_t)vh*r->aspect_num/r->aspect_den;
    else vh=(uint64_t)vw*r->aspect_den/r->aspect_num;
    if(!vw)vw=1;if(!vh)vh=1;
    return (emu_display_rect_t){a.x+(a.width-vw)/2,a.y+(a.height-vh)/2,vw,vh};
}

static int visible_corners(const emu_video_renderer_t *r,emu_display_rect_t view){
    const unsigned right=r->width-view.x-view.width,bottom=r->height-view.y-view.height;
    const unsigned x[]={view.x,right,right,view.x},y[]={view.y,view.y,bottom,bottom};
    const unsigned limit=(r->width<r->height?r->width:r->height)/2;
    for(unsigned i=0;i<4;++i){
        const unsigned radius=r->corner_radii[i]<limit?r->corner_radii[i]:limit;
        if(x[i]>=radius || y[i]>=radius)continue;
        const unsigned dx=radius-x[i],dy=radius-y[i];
        if(dx*dx+dy*dy>radius*radius)return 0;
    }
    return 1;
}

void emu_video_set_fit(emu_video_renderer_t *r,emu_display_rect_t a,unsigned fit){
    r->cache_valid=0;r->fit=!!fit;
#if EMU_ADAPTIVE_RGB565_SCALE
    r->probes_valid = r->sparse_frames = 0;
#endif
    if(!r->width || !r->height || r->width>EMU_DISPLAY_MAX_WIDTH || r->height>EMU_DISPLAY_MAX_HEIGHT){r->view_width=r->view_height=0;return;}
    if(!a.width || !a.height || a.x>=r->width || a.y>=r->height || a.width>r->width-a.x || a.height>r->height-a.y)a=(emu_display_rect_t){0,0,r->width,r->height};
    r->area=a;
    unsigned sw=EMU_VIDEO_WIDTH,sh=EMU_VIDEO_HEIGHT;
    if(!sw || !sh || sw>EMU_MAX_SOURCE_WIDTH || sh>EMU_MAX_SOURCE_HEIGHT){r->view_width=r->view_height=0;return;}
    r->source_width=sw;r->source_height=sh;r->source_stride=emu_core_info.stride;
    r->aspect_num=emu_core_info.aspect_num?emu_core_info.aspect_num:sw;
    r->aspect_den=emu_core_info.aspect_den?emu_core_info.aspect_den:sh;
    emu_display_rect_t view=fit_view(r,a);
    if(r->corner_radii[0]|r->corner_radii[1]|r->corner_radii[2]|r->corner_radii[3]){
        /* Letterboxing can already clear the corners on a rounded panel. */
        emu_display_rect_t full=fit_view(r,(emu_display_rect_t){0,0,r->width,r->height});
        if(visible_corners(r,full))view=full;
    }
    unsigned vw=view.width,vh=view.height;
    r->view_x=view.x;r->view_y=view.y;r->view_width=vw;r->view_height=vh;
    for(unsigned x=0;x<vw;++x)r->sx[x]=(uint64_t)x*sw/vw;
    for(unsigned y=0;y<vh;++y)r->sy[y]=(uint64_t)y*sh/vh;
#if EMU_ADAPTIVE_RGB565_SCALE
    for (unsigned x = 0; x < EMU_PROBE_COLS; ++x)
        r->probe_columns[x] = (2 * x + 1) * sw / (2 * EMU_PROBE_COLS);
    for (unsigned y = 0; y < EMU_PROBE_ROWS; ++y)
        r->probe_rows[y] = ((2 * y + 1) * sh / (2 * EMU_PROBE_ROWS)) * r->source_stride;
#endif
    if((size_t)sw*sh!=r->previous_pixels)emu_video_deinit(r);
}

#if EMU_ADAPTIVE_RGB565_SCALE
bool emu_video_prefer_native(emu_video_renderer_t *r, const uint16_t *source) {
    /* A failed snapshot allocation is recorded until the source changes. */
    if (r->previous_pixels && !r->previous[0]) return true;
    unsigned changes = 0;
    for (unsigned y = 0; y < EMU_PROBE_ROWS; ++y) {
        const uint16_t *row = source + r->probe_rows[y];
        for (unsigned x = 0; x < EMU_PROBE_COLS; ++x) {
            const uint16_t pixel = row[r->probe_columns[x]];
            changes += pixel != r->probes[y][x];
            r->probes[y][x] = pixel;
        }
    }
    /* Samples choose the route only. The per-buffer row comparison still
     * decides which pixels need restoring, including unsampled changes. */
    if (!r->probes_valid || changes > 4) r->sparse_frames = 0;
    else if (r->sparse_frames < EMU_SPARSE_FRAME_LIMIT) ++r->sparse_frames;
    r->probes_valid = 1;
    return r->sparse_frames < EMU_SPARSE_FRAME_LIMIT;
}
#endif

void emu_video_sync(emu_video_renderer_t *r){
    if(r->source_width!=EMU_VIDEO_WIDTH || r->source_height!=EMU_VIDEO_HEIGHT ||
       r->source_stride!=emu_core_info.stride || r->aspect_num!=emu_core_info.aspect_num || r->aspect_den!=emu_core_info.aspect_den)
        emu_video_set_fit(r,r->area,r->fit);
}
unsigned emu_video_render_cached(emu_video_renderer_t *r,uint16_t *out,const uint16_t *src,unsigned buffer,unsigned force,uint8_t *dirty){
    emu_video_sync(r);
    if(!out || !src || !dirty || buffer>1 || !r->view_width || !r->view_height)return 0;
    if(!r->previous_pixels){
        /* Allocate row snapshots only on the software difference path.
         * On allocation failure paint uncached until the source size changes. */
        size_t pixels=(size_t)r->source_width*r->source_height;
        r->previous[0]=malloc(pixels*sizeof(*src));
        r->previous[1]=malloc(pixels*sizeof(*src));
        if(!r->previous[0] || !r->previous[1])emu_video_deinit(r);
        r->previous_pixels=pixels;
    }
    force=force || !r->previous[buffer] || !(r->cache_valid&(1u<<buffer));
    if(force)memset(dirty,1,r->height);
    unsigned pixels=0;int old=-1,changed=0;uint16_t *last=NULL;
    for(unsigned y=0;y<r->view_height;++y){
        unsigned sy=r->sy[y];const uint16_t *line=src+(size_t)sy*r->source_stride;
        uint16_t *prior=r->previous[buffer]?r->previous[buffer]+(size_t)sy*r->source_width:NULL;
        uint16_t *dst=out+(size_t)(r->view_y+y)*r->stride+r->view_x;
        if((int)sy!=old){changed=force || !row_equal(prior,line,r->source_width);if(changed && prior)memcpy(prior,line,r->source_width*2u);}
        if(changed || dirty[r->view_y+y]){
            dirty[r->view_y+y]=1;pixels+=r->view_width;
            if(last && (int)sy==old)memcpy(dst,last,r->view_width*2u);
            else if(r->view_width==r->source_width)memcpy(dst,line,r->view_width*2u);
            else scale_row(r,dst,line);
            last=dst;
        } else last=NULL;
        old=sy;
    }
    r->cache_valid|=1u<<buffer;return pixels;
}
void emu_video_init_display(emu_video_renderer_t *r,unsigned w,unsigned h,emu_display_rect_t a,
                            const unsigned *radii,unsigned fit){
    memset(r,0,sizeof(*r));r->width=w;r->height=h;r->stride=w;
    if(radii)memcpy(r->corner_radii,radii,sizeof(r->corner_radii));
    emu_video_set_fit(r,a,fit);
}
void emu_video_init(emu_video_renderer_t *r,unsigned w,unsigned h,emu_display_rect_t a){
    emu_video_init_display(r,w,h,a,NULL,1);
}
void emu_video_deinit(emu_video_renderer_t *r){
    free(r->previous[0]);
    free(r->previous[1]);
    r->previous[0] = r->previous[1] = NULL;
    r->previous_pixels = r->cache_valid = 0;
#if EMU_ADAPTIVE_RGB565_SCALE
    r->probes_valid = r->sparse_frames = 0;
#endif
}
void emu_video_set_stride(emu_video_renderer_t *r,unsigned stride){if(stride>=r->width){if(r->stride!=stride)r->cache_valid=0;r->stride=stride;}}
void emu_video_render(emu_video_renderer_t *r,uint16_t *out,const uint16_t *src){uint8_t dirty[EMU_DISPLAY_MAX_HEIGHT];emu_video_render_cached(r,out,src,0,1,dirty);}
