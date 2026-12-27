/* Compile and run only against fake GPIO/SPI. No physical device access. */
#define main epd_fault_test_main
#include "test_epd.c"
#undef main

static void record(int id,int adapter,int operation,esp_err_t result)
{
    epd_image_profile_t profile;
    assert(epd_panel_image_profile(id,&profile));
    printf("%s{\"id\":%d,\"adapter\":%d,\"operation\":%d,\"result\":%d,"
           "\"spi_hash\":%u,\"control_hash\":%u,\"spi_calls\":%d,\"gpio_calls\":%d,"
           "\"rtos_ms\":%lld,\"rom_us\":%llu,\"refreshes\":%d,\"complete\":%d,"
           "\"width\":%d,\"height\":%d,\"busy_idle\":%d,\"caps\":%u,"
           "\"profile\":\"%s\",\"color_type\":\"%s\"}",
           id==0&&adapter==0&&operation==0?"":",\n",id,adapter,operation,result,
           stream_hash,control_hash,spi_calls,gpio_calls,(long long)now_ms,
           (unsigned long long)rom_delay_us_total,refreshes,complete_count,
           epd_width(),epd_height(),epd_panel_default_busy_idle(id),epd_refresh_capabilities(),
           profile.id,profile.color_type);
    previous_bw_release();assert(!alloc_count&&!mutex_depth);
}

int main(void)
{
    puts("[");
    for(int id=0;id<EPD_PANEL_COUNT;++id){
        if(!panel_valid(id))continue;
        int adapters=id==55?AC073_DRIVER_COUNT:id==58?AC057_DRIVER_COUNT:1;
        for(int a=0;a<adapters;++a)for(int op=0;op<3;++op){
            runtime_driver_for_test=id==55?a:AC073_DEFAULT_DRIVER;
            reset_fake(id);if(id==58)atomic_store(&s_ac057_driver,a);
            if(op==2){record(id,a,op,epd_display_test_pattern());continue;}
            size_t pb=(size_t)epd_plane_bytes();uint8_t *planes[6]={0};
            for(unsigned n=0;n<6;++n){
                planes[n]=malloc(pb);assert(planes[n]);
                for(size_t i=0;i<pb;++i)planes[n][i]=(uint8_t)(i*(37u+n*12u)+i/(unsigned)(epd_width()/8)+n*43u);
            }
            fb_t fb={.width=epd_width(),.height=epd_height(),.row_bytes=epd_width()/8,.plane_bytes=(int)pb,
                .black=planes[0],.red=planes[1],.yellow=planes[2],.blue=planes[3],.green=planes[4],.orange=planes[5]};
            esp_err_t result;
            if(op==0)result=epd_display_from_buffer(&fb);
            else{
                const char *path="epd-compatibility.raw";FILE *f=fopen(path,"wb");assert(f);
                unsigned count=epd_panel_has_seven_color(id)?6:panel_is_e6_6c()?5:epd_has_yellow()?3:epd_has_red()?2:1;
                for(unsigned n=0;n<count;++n)assert(fwrite(planes[n],1,pb,f)==pb);
                assert(!fclose(f));result=epd_display_from_file(path);assert(!remove(path));
            }
            record(id,a,op,result);
            for(unsigned n=0;n<6;++n)free(planes[n]);
        }
    }
    puts("\n]");return 0;
}
