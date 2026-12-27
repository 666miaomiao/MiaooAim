/* Reuse the production decoder host stand-ins; only this main runs here. */
#define main image_quant_existing_suite_main
#include "test_image_quant.c"
#undef main

int main(int argc, char **argv)
{
    assert(argc > 1);
    const uint8_t colors[4][3]={{0,0,0},{255,255,255},{192,57,43},{210,165,24}};
    for(int arg=1;arg<argc;arg++){
        panel=EPD_PANEL_REF_JD79668_42_BWRY;
        width=400;height=300;accent_red=true;accent_yellow=true;
        fail_size=0;fail_frame=false;change_panel_on_alloc=false;fs_allocs=0;
        log_len=0;logs[0]=0;
        FILE *file=fopen(argv[arg],"rb");assert(file);
        assert(!fseek(file,0,SEEK_END));long length=ftell(file);rewind(file);
        assert(length>8 && length<=1024*1024);
        uint8_t *png=malloc((size_t)length);assert(png);
        assert(fread(png,1,(size_t)length,file)==(size_t)length);assert(fclose(file)==0);
        unsigned char *rgba=NULL;unsigned png_width=0,png_height=0;
        assert(lodepng_decode32(&rgba,&png_width,&png_height,png,(size_t)length)==0);
        assert(png_width==400 && png_height==300);
        fb_t *fb=NULL;
        assert(image_convert_to_epd_fb(png,(size_t)length,&fb)==ESP_OK && fb);
        assert(fb->width==400 && fb->height==300 && fb->black && fb->red && fb->yellow);
        assert(fs_allocs==0); /* Already-quantized PNG must not be dithered again. */
        unsigned counts[4]={0};
        for(int y=0;y<300;y++)for(int x=0;x<400;x++){
            const uint8_t *pixel=rgba+((size_t)y*400+x)*4;
            int ink=-1;for(int k=0;k<4;k++)if(!memcmp(pixel,colors[k],3))ink=k;
            assert(ink>=0 && pixel[3]==255);counts[ink]++;
            size_t offset=(size_t)y*fb->row_bytes+x/8;uint8_t mask=(uint8_t)(0x80>>(x%8));
            assert(!!(fb->black[offset]&mask)==(ink!=0));
            assert(!!(fb->red[offset]&mask)==(ink==2));
            assert(!!(fb->yellow[offset]&mask)==(ink==3));
        }
        assert(counts[0] && counts[1]);
        printf("PASS generated ID37 PNG -> production framebuffer: %ld bytes, B/W/R/Y=%u/%u/%u/%u; no requantization\n",
               length,counts[0],counts[1],counts[2],counts[3]);
        fb_destroy(fb);free(rgba);free(png);
    }
    return 0;
}
