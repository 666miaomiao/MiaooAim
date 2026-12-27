#ifdef CONFIG_MIAOOAIM_PNG_OFFICIAL
#include "png.h"
#include "zlib.h"
#endif

static void compare_fb(const fb_t *a, const fb_t *b)
{
    assert(a&&b&&a->width==b->width&&a->height==b->height);
    const uint8_t *aa[]={a->black,a->red,a->yellow,a->blue,a->green,a->orange};
    const uint8_t *bb[]={b->black,b->red,b->yellow,b->blue,b->green,b->orange};
    for(unsigned i=0;i<6;++i){assert(!!aa[i]==!!bb[i]);if(aa[i])assert(!memcmp(aa[i],bb[i],a->plane_bytes));}
}

static void test_png_decoder_cases(epd_panel_t id)
{
#ifdef CONFIG_MIAOOAIM_PNG_OFFICIAL
    assert(!strcmp(PNG_LIBPNG_VER_STRING,"1.6.58"));
    assert(!strcmp(zlibVersion(),"1.3.2"));
#endif
    const uint8_t inks[][4]={{0,0,0,255},{255,255,255,255},{196,36,28,255},
        {255,232,0,255},{20,80,185,255},{40,150,90,255},{0,0,0,0},{255,128,0,255}};
    const unsigned ink_count=epd_panel_has_seven_color(id)?8:7;
    for(int kind=0;kind<6;kind++){
        panel=id;width=32;height=24;accent_red=accent_yellow=true;
        unsigned sw=kind==5?16:32,sh=kind==5?16:24;
        uint8_t rgba[32*24*4];
        for(unsigned i=0;i<sw*sh;i++)memcpy(rgba+i*4,inks[i%ink_count],4);
        LodePNGState state;lodepng_state_init(&state);state.encoder.auto_convert=0;
        state.info_png.color.colortype=LCT_RGBA;state.info_png.color.bitdepth=8;
        state.info_png.interlace_method=kind==1?1:0;
        if(kind==2){state.info_png.color.colortype=LCT_PALETTE;for(unsigned k=0;k<ink_count;k++)lodepng_palette_add(&state.info_png.color,inks[k][0],inks[k][1],inks[k][2],inks[k][3]);}
        if(kind==3)state.info_png.color.bitdepth=16;
        if(kind==4){state.info_png.gama_defined=1;state.info_png.gama_gamma=100000;}
        unsigned char *png=NULL;size_t len=0;
        assert(lodepng_encode(&png,&len,rgba,sw,sh,&state)==0);lodepng_state_cleanup(&state);
        unsigned char *reference=NULL;unsigned rw,rh;
        assert(!lodepng_decode32(&reference,&rw,&rh,png,len));
        fb_t *expected=NULL;assert(png_decode_to_epd(reference,rw,rh,NULL,&expected)==ESP_OK);
        image_prepared_t p={0};assert(image_prepare_memory(png,len,&p)==ESP_OK);
        compare_fb(expected,p.fb);
        assert(p.stats.decode_count==1&&p.stats.fallback_count==0);
#ifdef CONFIG_MIAOOAIM_PNG_OFFICIAL
        assert(!strcmp(p.stats.backend,"libpng"));
        assert(p.stats.full_rgba==(kind==1||kind==3||kind==5));
#else
        assert(!strcmp(p.stats.backend,"lodepng")&&p.stats.full_rgba);
#endif
        image_prepared_release(&p);fb_destroy(expected);
        /* Corrupt an IDAT CRC without modifying any header or pixel dimensions. */
        unsigned char *idat=lodepng_chunk_find(png+8,png+len,"IDAT");assert(idat);
        unsigned crc_at=8+lodepng_chunk_length(idat);idat[crc_at]^=1;
        p=(image_prepared_t){0};assert(image_prepare_memory(png,len,&p)!=ESP_OK&&!p.fb&&!p.stats.fallback_count);
        idat[crc_at]^=1;
        p=(image_prepared_t){0};assert(image_prepare_memory(png,len-1,&p)!=ESP_OK&&!p.fb);
        p=(image_prepared_t){0};assert(image_prepare_memory(png,IMAGE_PNG_MAX_BYTES+1,&p)==ESP_ERR_INVALID_SIZE&&!p.fb&&p.stats.decode_count==0);
        free(png);
    }
    panel=id;width=id==58?600:800;height=id==58?448:480;accent_red=accent_yellow=true;
    uint8_t *rgba=malloc((size_t)width*height*4);assert(rgba);
    for(int i=0;i<width*height;i++)memcpy(rgba+i*4,inks[i%(epd_panel_has_seven_color(id)?8:6)],4);
    LodePNGState st;lodepng_state_init(&st);st.encoder.auto_convert=0;
    st.info_png.color.colortype=LCT_RGBA;st.info_png.color.bitdepth=8;
    unsigned char *png=NULL;size_t len=0;assert(!lodepng_encode(&png,&len,rgba,width,height,&st));
    lodepng_state_cleanup(&st);free(rgba);
    image_prepared_t p={0};assert(image_prepare_memory(png,len,&p)==ESP_OK);
#ifdef CONFIG_MIAOOAIM_PNG_OFFICIAL
    assert(!p.stats.full_rgba&&p.stats.decode_count==1&&p.stats.tracked_peak_bytes<128*1024);
    image_prepared_release(&p);
    fail_size=(size_t)width*4;p=(image_prepared_t){0};
    assert(image_prepare_memory(png,len,&p)==ESP_OK&&p.stats.fallback_count==1&&!strcmp(p.stats.backend,"lodepng"));
    fail_size=0;image_prepared_release(&p);
    change_panel_on_alloc=true;p=(image_prepared_t){0};
    assert(image_prepare_memory(png,len,&p)==ESP_ERR_INVALID_STATE&&!p.fb&&!p.stats.fallback_count);
    panel=id;
#endif
    image_prepared_release(&p);
    fail_frame=true;p=(image_prepared_t){0};assert(image_prepare_memory(png,len,&p)==ESP_ERR_NO_MEM&&!p.fb);
    fail_frame=false;p=(image_prepared_t){0};assert(image_prepare_memory(png,len,&p)==ESP_OK);
    panel=53;assert(image_prepared_take_fb(&p)==NULL&&!p.fb);panel=id;
    free(png);
    puts("PASS: pinned PNG libraries, row memory bound, palette/tRNS/16bit/Adam7/gamma/resize parity, CRC/truncation/size limits, OOM and panel-change cleanup");
}
