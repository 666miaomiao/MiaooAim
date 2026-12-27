#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include "fb_render.h"
#include "epd.h"

static bool has_red;
static epd_panel_t panel=EPD_PANEL_AC073TC1_7C;
static int alloc_calls, fail_at;
bool epd_has_red(void) { return has_red; }
bool epd_has_yellow(void) { return true; }
epd_panel_t epd_get_panel(void) { return panel; }
int epd_width(void) { return panel==EPD_PANEL_AC057TC1_7C?600:800; }
int epd_height(void) { return panel==EPD_PANEL_AC057TC1_7C?448:480; }
int epd_plane_bytes(void) { return epd_width()/8*epd_height(); }
void *heap_caps_malloc(size_t size, unsigned caps) { return ++alloc_calls==fail_at?NULL:malloc(size); }
size_t esp_get_free_heap_size(void) { return 1000000; }
size_t heap_caps_get_free_size(unsigned caps) { return 1000000; }
size_t heap_caps_get_largest_free_block(unsigned caps) { return 1000000; }
void fake_log(const char *tag,const char *fmt,...) {}

static fb_t frame(unsigned mode, uint8_t data[6][16])
{
    memset(data,0,6*16);memset(data[0],255,16);memset(data[1],0xA5,16);
    return (fb_t){.width=32,.height=4,.plane_bytes=16,.row_bytes=4,
        .black=data[0],.red=mode==2?NULL:data[1],.yellow=mode>=3?data[2]:NULL,
        .blue=mode>=4?data[3]:NULL,.green=mode>=4?data[4]:NULL,.orange=mode==5?data[5]:NULL};
}

static void lifecycle(void)
{
    has_red=true;
    const int w=epd_width(), h=epd_height(), pb=epd_plane_bytes();
    fb_t *fb=fb_create();assert(fb&&fb->orange);
    fb_clear(fb);fb_pixel(fb,w-1,h-1,COLOR_ORANGE);
    assert(fb->orange[pb-1]==1&&fb->black[pb-1]==255&&fb->red[pb-1]==0&&fb->yellow[pb-1]==0);
    char path[128];snprintf(path,sizeof(path),"/tmp/msp-ac073-fb-%ld.raw",(long)getpid());
    assert(fb_export(fb,path)==ESP_OK);
    FILE *f=fopen(path,"rb");assert(f);fseek(f,0,SEEK_END);assert(ftell(f)==pb*6);fclose(f);
    fb_clear(fb);assert(fb_import(fb,path)==ESP_OK&&fb->orange[pb-1]==1);
    for(int n=1;n<=5;++n) {
        f=fopen(path,"wb");assert(f);
        for(int i=0;i<pb*n;++i)fputc(i<pb?255:0,f);
        fclose(f);memset(fb->orange,255,pb);
        assert(fb_import(fb,path)==ESP_OK);
        for(int i=0;i<pb;++i)assert(fb->orange[i]==0);
    }
    f=fopen(path,"ab");assert(f);fputc(0,f);fclose(f);
    assert(fb_import(fb,path)!=ESP_OK);
    remove(path);fb_destroy(fb);
    for(int n=1;n<=5;++n) {
        alloc_calls=0;fail_at=n;
        fb=fb_create();if(fb)fb_destroy(fb);
    }
    fail_at=0;panel=EPD_PANEL_EL073TF1_E6;
    fb=fb_create();assert(fb&&fb->green&&!fb->orange);fb_destroy(fb);
    puts("PASS: real seven-color lifecycle, six-plane raw storage, legacy import, invalid length and allocation faults");
}

static void bwy_storage(void)
{
    uint8_t src[6][16],dst[6][16];has_red=false;panel=EPD_PANEL_ED057TC1_BWY;
    fb_t a=frame(3,src),b=frame(3,dst);fb_clear(&a);fb_pixel(&a,31,3,COLOR_YELLOW);
    char path[128];snprintf(path,sizeof(path),"/tmp/msp-bwy-%ld.raw",(long)getpid());
    assert(fb_export(&a,path)==ESP_OK);FILE *f=fopen(path,"rb");assert(f);fseek(f,0,SEEK_END);assert(ftell(f)==32);fclose(f);
    assert(fb_import(&b,path)==ESP_OK&&!memcmp(a.yellow,b.yellow,16)&&b.yellow[15]==1);
    f=fopen(path,"wb");assert(f);fwrite(a.black,1,16,f);fwrite(a.red,1,16,f);fwrite(a.yellow,1,16,f);fclose(f);
    fb_clear(&b);assert(fb_import(&b,path)==ESP_OK&&b.yellow[15]==1);
    f=fopen(path,"wb");assert(f);fwrite(a.black,1,16,f);fclose(f);
    assert(fb_import(&b,path)==ESP_OK&&b.yellow[15]==0);
    f=fopen(path,"ab");assert(f);fputc(0,f);fclose(f);assert(fb_import(&b,path)==ESP_ERR_INVALID_SIZE);
    remove(path);puts("PASS BWY raw: compact and padded yellow, monochrome import, truncated input");
}

static unsigned photo_sample(const fb_t *fb, int x, int y)
{
    const uint8_t *plane = fb->photo_bwr ? fb->photo_bwr : fb->photo_gray16;
    return (plane[((size_t)y * fb->width + x) / 2] >> ((x & 1) ? 0 : 4)) & 15;
}

static void text_tones(void)
{
    const epd_panel_t panels[] = {EPD_PANEL_42_BWR, EPD_PANEL_REF_SSD1619_42_BWR,
                                  EPD_PANEL_REF_UC8176_42_BW, EPD_PANEL_HINK_E0583A51_BW,
                                  EPD_PANEL_AC073TC1_7C, EPD_PANEL_REF_SSD1619_42_BW};
    const uint8_t shades[] = {11, 8, 4};
    const uint8_t ranks[2][2] = {{0, 3}, {2, 1}};
    for (unsigned k = 0; k < sizeof(panels)/sizeof(*panels); ++k) {
        panel = panels[k];
        bool bwr = epd_supports_bwr42_trial(panel);
        bool native = k < 4;
        has_red = bwr || panel==EPD_PANEL_AC073TC1_7C;
        int w = k == 3 ? 648 : 400, h = k == 3 ? 480 : 300, bytes = (w/8)*h;
        fb_t fb = {.width=w, .height=h, .row_bytes=w/8, .plane_bytes=bytes,
                   .black=malloc(bytes), .red=calloc(1,bytes)};
        assert(fb.black && fb.red);
        memset(fb.black,255,bytes);
        fb_pixel(&fb, 1, 0, bwr ? COLOR_RED : COLOR_BLACK);
        fb_pixel(&fb, -1, 0, (fb_color_t)FB_TONE_GRAY_LIGHT);
        assert(!fb.photo_gray16 && !fb.photo_bwr);
        for (int i = 0; i < 12; ++i) {
            int shade=i%3;
            bool forced=i%6>=3, pink=i>=6;
            fb_color_t c = (fb_color_t)(FB_TONE_GRAY_LIGHT + i);
            int x = 7, y = 2*shade;
            fb_fill_rect(&fb,x,y,4,2,c);
            assert(!!(fb.photo_gray16 || fb.photo_bwr) == native);
            for (int dy=0; dy<2; ++dy) for (int dx=0; dx<4; ++dx) {
                int xx=x+dx, yy=y+dy;
                bool dot=ranks[yy&1][xx&1]<=shade;
                if (native) {
                    unsigned expect = forced ? (bwr ? (dot?(pink?15:7):0) : (dot?0:15))
                                             : (bwr ? (pink?10:2)+2*shade : shades[shade]);
                    assert(photo_sample(&fb,xx,yy)==expect);
                } else {
                    size_t off=yy*fb.row_bytes+xx/8;uint8_t bit=0x80u>>(xx&7);
                    bool red=pink && has_red;
                    assert(!!(fb.red[off]&bit) == (red && dot));
                    assert(!!(fb.black[off]&bit) == (red || !dot));
                }
            }
        }
        if (native) {
            assert(photo_sample(&fb,1,0)==(bwr ? 15 : 0));
            assert(photo_sample(&fb,2,0)==(bwr ? 0 : 15));
        }
        /* The counter of a real glyph must retain the earlier layer. Even on
         * a native photo frame, forced dots contain only paper and solid ink. */
        uint8_t mask[16];
        memset(mask,255,sizeof(mask));
        fb_t glyph={.width=8,.height=16,.row_bytes=1,.plane_bytes=16,.black=mask};
        assert(fb_char(&glyph,0,0,'R',COLOR_BLACK)==8);
        for (int ink_choice=33; ink_choice<=42; ink_choice+=3) {
            bool forced=ink_choice==36 || ink_choice==42, pink=ink_choice>=38;
            fb_fill_rect(&fb,21,15,8,16,bwr ? COLOR_RED : COLOR_BLACK);
            fb_char(&fb,21,15,'R',(fb_color_t)ink_choice);
            if (forced) fb_gray16_soften(&fb,21,15,8,16); /* Later overlapping text. */
            for (int y=0; y<16; ++y) for (int x=0; x<8; ++x) {
                int xx=21+x, yy=15+y;
                bool ink=!(mask[y] & (0x80u>>x));
                bool dot=ranks[yy&1][xx&1]<2;
                if (native) {
                    unsigned expected = bwr ? 15 : 0;
                    if (ink) expected = forced ? (bwr ? (dot?(pink?15:7):0) : (dot?0:15))
                                               : (bwr?(pink?12:4):8);
                    assert(photo_sample(&fb,xx,yy)==expected);
                } else {
                    size_t off=yy*fb.row_bytes+xx/8;uint8_t bit=0x80u>>(xx&7);
                    bool red=pink && has_red;
                    assert(!!(fb.red[off]&bit) == (ink && red && dot));
                    assert(!!(fb.black[off]&bit) == (ink && (red || !dot)));
                }
            }
        }
        if (bwr || k == 3) {
            assert((bwr ? fb.photo_bwr_version : fb.gray61_photo_version)==2);
            /* A subsequent explicit photo can select V1 or portrait while
             * preserving the tones already painted by earlier text layers. */
            fb_pixel(&fb,9,9,(fb_color_t)(FB_TONE_GRAY_LIGHT+1));
            assert(fb_enable_photo_plane(&fb,bwr,bwr ? 1 : 3));
            fb.tone_photo_attempted=false;
            assert(fb_enable_photo_plane(&fb,bwr,2));
            assert((bwr ? fb.photo_bwr_version : fb.gray61_photo_version)==(bwr ? 1 : 3));
            assert(photo_sample(&fb,9,9)==(bwr ? 4 : 8));
        }
        free(fb.photo_gray16);free(fb.photo_bwr);free(fb.black);free(fb.red);
    }
    uint8_t *black=malloc(15000);assert(black);memset(black,255,15000);
    fb_t constrained={.width=400,.height=300,.row_bytes=50,.plane_bytes=15000,.black=black};
    panel=EPD_PANEL_42_BWR;
    fail_at=alloc_calls+1;
    fb_fill_rect(&constrained,0,0,8,2,(fb_color_t)FB_TONE_GRAY_LIGHT);
    assert(alloc_calls==fail_at && !constrained.photo_bwr && black[0]==0x55 && black[50]==0xff);
    fail_at=0;
    fb_clear(&constrained);
    fb_pixel(&constrained,0,0,(fb_color_t)FB_TONE_GRAY_LIGHT);
    assert(constrained.photo_bwr && photo_sample(&constrained,0,0)==2);
    free(constrained.photo_bwr);free(black);
    panel=EPD_PANEL_AC073TC1_7C;
    puts("PASS text tones: native grays, forced paper/ink Bayer, base layer and photo waveform");
}

int main(void)
{
    {
        uint8_t data[6][16], photo[32*4];
        memset(photo, 3, sizeof(photo));
        fb_t fb = frame(3, data);
        fb.jd37_tone16 = photo;
        fb_fill_rect(&fb, 4, 1, 9, 1, COLOR_BLACK);
        fb_pixel(&fb, 13, 1, COLOR_RED);
        fb_pixel(&fb, 14, 1, COLOR_YELLOW);
        assert(photo[32+3] == 3 && photo[32+4] == 16 && photo[32+12] == 16);
        assert(photo[32+13] == 32 && photo[32+14] == 48 && photo[32+15] == 3);
        assert(fb_export(&fb, "/tmp/unused-tone16.bin") == ESP_ERR_NOT_SUPPORTED);
        fb_clear(&fb);
        for (unsigned i = 0; i < sizeof(photo); ++i) assert(photo[i] == 0);
    }
    text_tones();
    uint8_t *shadow=malloc(15000);assert(shadow);memset(shadow,0x59,15000);
    fb_t weather={.width=400,.height=300,.row_bytes=50,.plane_bytes=15000,.black=shadow};
    assert(!fb_enable_id26_gray16(&weather) && !weather.photo_gray16);
    panel=EPD_PANEL_REF_UC8176_42_BW;
    fail_at=alloc_calls+1;assert(!fb_enable_id26_gray16(&weather) && !weather.photo_gray16);fail_at=0;
    assert(fb_enable_id26_gray16(&weather));
    for(int i=0;i<120000;++i)assert(((weather.photo_gray16[i/2]>>((i&1)?0:4))&15)==
        ((shadow[i/8]&(0x80u>>(i%8)))?15:0));
    fb_gray16_pixel(&weather,398,299,5);fb_gray16_pixel(&weather,399,299,12);
    assert(weather.photo_gray16[59999]==0x5c && (shadow[14999]&3)==1);
    assert(fb_enable_id26_gray16(&weather) && weather.photo_gray16[59999]==0x5c);
    fb_gray16_pixel(&weather,400,299,0);fb_gray16_pixel(&weather,-1,0,0);
    free(shadow);free(weather.photo_gray16);panel=EPD_PANEL_AC073TC1_7C;
    uint8_t mono[4]={0}, gray[16];memset(gray,0x77,sizeof(gray));
    fb_t photo={.width=16,.height=2,.plane_bytes=4,.row_bytes=2,.black=mono,.photo_gray16=gray};
    has_red=false;
    fb_fill_rect(&photo,1,0,3,1,COLOR_WHITE);
    fb_pixel(&photo,3,0,COLOR_BLACK);
    assert(gray[0]==0x7f && gray[1]==0xf0 && gray[2]==0x77 && gray[8]==0x77);
    fb_clear(&photo);assert(gray[0]==0xff && gray[15]==0xff);
    photo.gray61_photo_version=2;
    fb_fill_rect(&photo,3,1,3,1,COLOR_BLACK);
    assert(gray[9]==0xf0 && gray[10]==0x00 && gray[11]==0xff);
    assert(fb_export(&photo,"id61-cannot-store-in-1bit.raw")==ESP_ERR_NOT_SUPPORTED);
    uint8_t red[4]={0};
    fb_t tri={.width=16,.height=2,.row_bytes=2,.plane_bytes=4,.black=mono,.red=red,.photo_bwr=malloc(16)};
    assert(tri.photo_bwr);memset(tri.photo_bwr,0xba,16);
    has_red=true;fb_fill_rect(&tri,1,0,3,1,COLOR_WHITE);
    fb_pixel(&tri,2,0,COLOR_BLACK);fb_pixel(&tri,3,0,COLOR_RED);
    assert(tri.photo_bwr[0]==0xb0 && tri.photo_bwr[1]==0x7f && tri.photo_bwr[2]==0xba);
    fb_clear(&tri);assert(!tri.photo_bwr);
    unsigned cases=0;
    const int xs[]={-5,-1,0,7,15,31,36},ys[]={-1,0,3,5},widths[]={1,2,9,30,44};
    for(unsigned mode=0;mode<6;++mode)for(int color=0;color<=6;++color)
    for(size_t ix=0;ix<sizeof(xs)/sizeof(xs[0]);++ix)
    for(size_t iy=0;iy<sizeof(ys)/sizeof(ys[0]);++iy)
    for(size_t iw=0;iw<sizeof(widths)/sizeof(widths[0]);++iw)for(int rows=1;rows<=3;rows+=2) {
        uint8_t expected[6][16],actual[6][16];has_red=mode!=0;
        fb_t a=frame(mode,expected),b=frame(mode,actual);
        int x=xs[ix],y=ys[iy],w=widths[iw];
        for(int dy=0;dy<rows;++dy)for(int dx=0;dx<w;++dx)fb_pixel(&a,x+dx,y+dy,color);
        if(rows==1)fb_hline(&b,x,y,w,color);else fb_fill_rect(&b,x,y,w,rows,color);
        assert(memcmp(expected,actual,sizeof(expected))==0);cases++;
    }
    printf("PASS: %u real framebuffer color/clip/span/rectangle cases\n",cases);
    lifecycle();
    panel=EPD_PANEL_AC057TC1_7C; lifecycle();
    bwy_storage();
    return 0;
}
