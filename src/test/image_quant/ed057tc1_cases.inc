static void test_ed057tc1_png(void)
{
    panel=EPD_PANEL_ED057TC1_BWY;width=600;height=448;accent_red=false;accent_yellow=true;
    size_t n=(size_t)width*height*4;
    uint8_t *rgba=malloc(n);assert(rgba);
    for(int y=0;y<height;y++)for(int x=0;x<width;x++){
        uint8_t *p=rgba+((size_t)y*width+x)*4;
        p[0]=p[1]=x<200?0:255;p[2]=x<200||x>=400?0:255;p[3]=255;
    }
    LodePNGState state;lodepng_state_init(&state);state.encoder.auto_convert=0;
    state.info_png.color.colortype=LCT_RGBA;state.info_png.color.bitdepth=8;
    uint8_t *png=NULL;size_t length=0;assert(!lodepng_encode(&png,&length,rgba,width,height,&state));lodepng_state_cleanup(&state);
    image_prepared_t prepared={0};assert(image_prepare_memory(png,length,&prepared)==ESP_OK);
    assert(prepared.fb&&prepared.fb->yellow&&!prepared.fb->red&&prepared.compat.compatible);
    assert(prepared.stats.decode_count==1&&prepared.stats.fallback_count==0);
#ifdef CONFIG_MIAOOAIM_PNG_OFFICIAL
    assert(!prepared.stats.full_rgba);
#endif
    for(int y=0;y<height;y++)for(int x=0;x<width;x++){
        int off=y*75+x/8;uint8_t bit=0x80u>>(x%8);
        assert(!!(prepared.fb->black[off]&bit)==(x>=200));
        assert(!!(prepared.fb->yellow[off]&bit)==(x>=400));
    }
    const char *raw="ed057tc1-png.raw";
    assert(image_convert_to_epd_raw(png,length,raw)==ESP_OK);
    FILE *f=fopen(raw,"rb");assert(f);fseek(f,0,SEEK_END);assert(ftell(f)==67200);rewind(f);
    uint8_t *actual=malloc(33600);assert(actual);
    assert(fread(actual,1,33600,f)==33600&&!memcmp(actual,prepared.fb->black,33600));
    assert(fread(actual,1,33600,f)==33600&&!memcmp(actual,prepared.fb->yellow,33600));
    fclose(f);remove(raw);free(actual);image_prepared_release(&prepared);free(rgba);free(png);
    accent_red=true;
    puts("PASS ED057TC1 BWY PNG: exact native yellow, one decode, no red plane, two-plane raw order");
}
