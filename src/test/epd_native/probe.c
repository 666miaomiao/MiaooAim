#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "epd.h"
#include "ui_theme.h"
#include "calendar_font_data.h"
#include "font_ext.h"
#include "esp_spiffs.h"
#include "freertos/semphr.h"
static epd_panel_t s_panel=EPD_PANEL_ED057TC1_BWY;
#include "production_chart.inc"

epd_panel_t epd_get_panel(void) { return s_panel; }
bool epd_has_red(void) { return epd_panel_has_seven_color(s_panel); }
bool ui_color_theme_applicable(void) { return false; }
fb_color_t ui_color_resolve(ui_color_page_t p,ui_color_role_t r,fb_color_t fallback) { return fallback; }
SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *s) { return s; }
int xSemaphoreTake(SemaphoreHandle_t s,TickType_t timeout) { return 1; }
int xSemaphoreGive(SemaphoreHandle_t s) { return 1; }
void vTaskDelay(TickType_t ticks) {}
esp_err_t esp_vfs_spiffs_register(const esp_vfs_spiffs_conf_t *c) { return ESP_OK; }
esp_err_t esp_spiffs_info(const char *label,size_t *total,size_t *used) { *total=3000000;*used=2300000;return ESP_OK; }

static unsigned wire_pixel(const uint8_t *wire,int x,int y)
{
    return (wire[y*300+x/2]>>(x%2?0:4))&15;
}

static void check_text(const uint8_t *wire,int x,int y,const char *text,unsigned ink,unsigned paper)
{
    unsigned set=0,total=0;
    for(unsigned k=0;text[k];k++)for(int row=0;row<16;row++)for(int col=0;col<8;col++){
        unsigned char ch=(unsigned char)text[k];assert(ch>=32&&ch<127);
        bool on=!!(cal_font_ascii[ch-32][row]&(0x80u>>col));
        assert(wire_pixel(wire,x+(int)k*8+col,y+row)==(on?ink:paper));
        set+=on;total++;
    }
    assert(set>0&&set<total);
    printf("PASS exact native glyphs in packed stream: %s (foreground=%u background=%u ink_pixels=%u)\n",text,ink,paper,set);
}

int main(int argc,char **argv)
{
    assert(argc==2||argc==3);
    const bool seven=argc==3&&!strcmp(argv[2],"58");
    if(seven)s_panel=EPD_PANEL_AC057TC1_7C;
    uint8_t *storage=malloc(33600*6),*wire=malloc(134400);assert(storage&&wire);
    uint8_t *black=storage,*yellow=storage+33600*2;
    const uint8_t *planes[]={storage,storage+33600,storage+33600*2,storage+33600*3,storage+33600*4,storage+33600*5};
    fb_t fb={.width=600,.height=448,.row_bytes=75,.plane_bytes=33600,.black=black,.yellow=yellow,
        .red=seven?storage+33600:NULL,.blue=seven?storage+33600*3:NULL,
        .green=seven?storage+33600*4:NULL,.orange=seven?storage+33600*5:NULL};
    fb_clear(&fb);
    if(seven)draw_e6_test_pattern(fb.black,fb.red,fb.yellow,fb.blue,fb.green,fb.orange,33600,75,600,448);
    else draw_ed057tc1_test_pattern(&fb);
    unsigned counts[8]={0};
    for(int row=0;row<448;row++)for(int x=0;x<75;x++){
        int offset=row*75+x;
        if(seven)for(int bit=0;bit<8;bit+=2){
            uint8_t mask=0x80u>>bit;
            wire[row*300+x*4+bit/2]=(ac073tc1_pixel(planes,offset,mask,255,0)<<4)|ac073tc1_pixel(planes,offset,mask>>1,255,0);
        }else uc8159_interleave_color(wire+row*300+x*4,black[offset],yellow[offset]);
    }
    for(int y=0;y<448;y++)for(int x=0;x<600;x++){
        unsigned code=wire_pixel(wire,x,y);assert(seven?code<=6:(code==0||code==3||code==4));counts[code]++;
    }
    if(seven){
        const char *labels[]={"BLACK 0x0","WHITE 0x1","RED 0x4","YELLOW 0x5","BLUE 0x3","GREEN 0x2","ORANGE 0x6"};
        const unsigned codes[]={0,1,4,5,3,2,6};
        for(int i=0;i<7;++i){
            check_text(wire,12,i*64+(i==6?12:44),labels[i],i==0||i==4?1:0,codes[i]);
            assert(wire_pixel(wire,100,i*64+5)==codes[i]&&counts[i]>0);
        }
    }else{
    check_text(wire,16,16,"ED057TC1 BWY - EXPERIMENTAL",0,3);
    check_text(wire,24,70,"BLACK 0",3,0);
    check_text(wire,224,70,"WHITE 3",0,3);
    check_text(wire,424,70,"YELLOW 4",0,4);
    check_text(wire,16,418,"600x448 / 134400 bytes / full only",0,3);
    assert(wire_pixel(wire,100,200)==0&&wire_pixel(wire,300,200)==3&&wire_pixel(wire,500,200)==4);
    }
    const char *name=seven?"ac057tc1":"ed057tc1";
    char path[512];snprintf(path,sizeof(path),"%s/%s-expected.bin",argv[1],name);
    FILE *f=fopen(path,"wb");assert(f);assert(fwrite(wire,1,134400,f)==134400&&!fclose(f));
    snprintf(path,sizeof(path),"%s/%s-expected.ppm",argv[1],name);
    f=fopen(path,"wb");assert(f);fprintf(f,"P6\n600 448\n255\n");
    for(int y=0;y<448;y++)for(int x=0;x<600;x++){
        unsigned code=wire_pixel(wire,x,y);
        uint8_t rgb[3]={255,255,255};if(!code)memset(rgb,0,3);else if(code==4){rgb[0]=210;rgb[1]=165;rgb[2]=24;}
        if(seven){const uint8_t palette[][3]={{0,0,0},{255,255,255},{0,255,0},{0,0,255},{255,0,0},{255,255,0},{255,128,0}};memcpy(rgb,palette[code],3);}
        assert(fwrite(rgb,1,3,f)==3);
    }
    assert(!fclose(f));
    printf("PASS %s frame: 134400 bytes (logical colors, not measured ink)\n",name);
    free(wire);free(storage);return 0;
}
