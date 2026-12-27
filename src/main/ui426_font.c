#include "ui_miaoyue.h"
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#include "miniz.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#else
#include "lodepng.h"
#endif

typedef struct {
    int px, count, bytes, block;
    const uint32_t *cps;
    const uint8_t *advance;
    const uint32_t *offset;
    const uint8_t *compressed;
} ui426_font_asset_t;
#include "ui426_font_data.inc"

static uint32_t next_cp(const char **text)
{
    const unsigned char *p=(const unsigned char *)*text;
    unsigned n=p[0]<128?1:(p[0]>=0xc2&&p[0]<0xe0?2:p[0]<0xf0?3:p[0]<=0xf4?4:1);
    uint32_t cp=p[0]&(n==1?127:n==2?31:n==3?15:7);
    for(unsigned i=1;i<n;i++) {
        if(!p[i]||(p[i]&0xc0)!=0x80){(*text)++;return '?';}
        cp=(cp<<6)|(p[i]&63);
    }
    *text+=n;
    return cp;
}

static int lookup(const ui426_font_asset_t *font,uint32_t cp)
{
    int lo=0,hi=font->count;
    while(lo<hi){int m=lo+(hi-lo)/2;if(font->cps[m]<cp)lo=m+1;else hi=m;}
    return lo<font->count&&font->cps[lo]==cp?lo:-1;
}

static const ui426_font_asset_t *select_font(uint32_t cp,int px,int *index)
{
    /* Native body faces; large ASCII gets high-resolution outlines. */
    int preferred=px<=24?0:px<=40?1:px<=64?2:px<=128?3:4;
    if(cp<128&&px>40)preferred=4;
    const int order[]={preferred,3,2,1,0};
    for(unsigned i=0;i<sizeof(order)/sizeof(order[0]);i++){
        const ui426_font_asset_t *font=&ui426_fonts[order[i]];
        int n=lookup(font,cp);if(n>=0){*index=n;return font;}
    }
    *index=lookup(&ui426_fonts[preferred],'?');
    return &ui426_fonts[preferred];
}

static int glyph_advance(const ui426_font_asset_t *font,int index,int px)
{
    return ((int)font->advance[index]*px+font->px/2)/font->px;
}

/* Low-memory fallback keeps the same advances, wrapping and right alignment.
 * It uses an on-stack 16px builtin glyph, never another heap/fontfs allocation. */
static int fallback_text(fb_t *fb,int x,int y,const char *text,int px,int max_w,fb_color_t color)
{
    int used=0;
    while(*text){
        const char *start=text;
        int index;const ui426_font_asset_t *font=select_font(next_cp(&text),px,&index);
        int adv=glyph_advance(font,index,px);if(used+adv>max_w)break;
        char one[5]={0};size_t n=(size_t)(text-start);if(n>4)n=4;memcpy(one,start,n);
        uint8_t bits[32];memset(bits,255,sizeof(bits));
        fb_t glyph={.width=16,.height=16,.row_bytes=2,.plane_bytes=32,.black=bits};
        int width=fb_utf8_scaled_builtin(&glyph,0,0,one,COLOR_BLACK,1);
        if(width<1||width>16)width=16;
        for(int yy=0;yy<px;yy++)for(int xx=0;xx<adv;xx++){
            int sx=xx*width/adv,sy=yy*16/px;
            if(!(bits[sy*2+sx/8]&(0x80u>>(sx%8))))fb_pixel(fb,x+used+xx,y+yy,color);
        }
        used+=adv;
    }
    return used;
}

int ui426_font_width(const char *text,int px)
{
    if(!text||px<8||px>240)return 0;
    int width=0;
    while(*text){int index;const ui426_font_asset_t *font=select_font(next_cp(&text),px,&index);width+=glyph_advance(font,index,px);}
    return width;
}

static bool unpack(const ui426_font_asset_t *font,int block,uint8_t *out,size_t *size,void *state)
{
    int count=font->count-block*font->block;if(count>font->block)count=font->block;
    size_t expected=(size_t)count*font->bytes;
    const uint8_t *data=font->compressed+font->offset[block];
    size_t length=font->offset[block+1]-font->offset[block];
#ifdef ESP_PLATFORM
    /* The convenience mem_to_mem helper keeps an ~11KiB inflater on stack.
     * Render tasks have smaller stacks, so keep it beside the heap scratch. */
    tinfl_decompressor *inflater=state;
    tinfl_init(inflater);
    size_t consumed=length;*size=8192;
    tinfl_status status=tinfl_decompress(inflater,data,&consumed,out,out,size,
        TINFL_FLAG_PARSE_ZLIB_HEADER|TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
    return status==TINFL_STATUS_DONE&&consumed==length&&*size==expected;
#else
    (void)state;
    unsigned char *decoded=NULL;size_t decoded_size=0;
    LodePNGDecompressSettings settings=lodepng_default_decompress_settings;
    settings.max_output_size=8192;
    unsigned error=lodepng_zlib_decompress(&decoded,&decoded_size,data,length,&settings);
    bool ok=!error&&decoded_size==expected;
    if(ok)memcpy(out,decoded,decoded_size);
    free(decoded);*size=decoded_size;return ok;
#endif
}

int ui426_font_draw(fb_t *fb,int x,int y,const char *text,int px,int max_w,fb_color_t color)
{
    if(!fb||!text||px<8||px>240||max_w<1)return 0;
#ifdef ESP_PLATFORM
    size_t allocation=8192+sizeof(tinfl_decompressor);
    uint8_t *scratch=heap_caps_malloc(allocation,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!scratch)scratch=heap_caps_malloc(allocation,MALLOC_CAP_8BIT);
    void *state=scratch?scratch+8192:NULL;
#else
#ifdef UI426_FONT_TEST
    extern void *ui426_font_test_alloc(size_t size);
    uint8_t *scratch=ui426_font_test_alloc(8192);
#else
    uint8_t *scratch=malloc(8192);
#endif
    void *state=NULL;
#endif
    if(!scratch)return fallback_text(fb,x,y,text,px,max_w,color);
    int used=0,last_block=-1,drawn=0;const ui426_font_asset_t *last_font=NULL;
    while(*text){
        int index;const ui426_font_asset_t *font=select_font(next_cp(&text),px,&index);
        int adv=glyph_advance(font,index,px);if(used+adv>max_w)break;
        int block=index/font->block;
        if(font!=last_font||block!=last_block){
            size_t size;if(!unpack(font,block,scratch,&size,state))break;
            last_font=font;last_block=block;
        }
        const uint8_t *bits=scratch+(index%font->block)*font->bytes;
        int source=font->px,stride=(source+7)/8;
        for(int yy=0;yy<px;yy++)for(int xx=0;xx<adv;xx++){
            if(px==source){if(bits[yy*stride+xx/8]&(0x80u>>(xx%8)))fb_pixel(fb,x+used+xx,y+yy,color);continue;}
            int x0=xx*source,x1=(xx+1)*source,y0=yy*source,y1=(yy+1)*source,ink=0;
            for(int sy=y0/px;sy<=(y1-1)/px;sy++){
                int dy=(y1<(sy+1)*px?y1:(sy+1)*px)-(y0>sy*px?y0:sy*px);
                for(int sx=x0/px;sx<=(x1-1)/px;sx++){
                    int dx=(x1<(sx+1)*px?x1:(sx+1)*px)-(x0>sx*px?x0:sx*px);
                    if(bits[sy*stride+sx/8]&(0x80u>>(sx%8)))ink+=dx*dy;
                }
            }
            if(ink*2>=source*source)fb_pixel(fb,x+used+xx,y+yy,color);
        }
        used+=adv;drawn++;
#ifdef ESP_PLATFORM
        if((drawn&7)==0)vTaskDelay(1);
#endif
    }
    free(scratch);return used;
}
