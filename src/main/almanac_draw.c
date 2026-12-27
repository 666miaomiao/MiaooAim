#include "almanac.h"
#include "almanac_scene.h"
#include "font_ext.h"
#include "lunar.h"
#include "epd.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef ALMANAC_DATA_PATH
#define ALMANAC_DATA_PATH "/fontfs/almanac.bin"
#endif

typedef struct { fb_color_t accent,good,bad,season; } inks_t;

static inks_t inks(const fb_t *fb)
{
    bool red=epd_has_red();
    return (inks_t){fb->blue?COLOR_BLUE:red?COLOR_RED:COLOR_BLACK,
        fb->green?COLOR_GREEN:red?COLOR_RED:fb->yellow?COLOR_YELLOW:COLOR_BLACK,
        fb->green && red?COLOR_RED:COLOR_BLACK,fb->yellow?COLOR_YELLOW:COLOR_WHITE};
}

static uint32_t codepoint(const char **s)
{
    const unsigned char *p=(const unsigned char *)*s;
    unsigned n=p[0]<128?1:p[0]<224?2:p[0]<240?3:4;
    uint32_t cp=p[0] & (n==1?127:n==2?31:n==3?15:7);
    for(unsigned i=1;i<n;i++) cp=(cp<<6)|(p[i]&63);
    *s+=n;
    return cp;
}

static int text_width(const char *s,int px)
{
    int width=0;
    while(*s) {int advance=px;font_ext_probe_glyph_px(codepoint(&s),px,&advance);width+=advance;}
    return width;
}

/* Every glyph is measured before drawing; no clipped half-glyphs at cell edges. */
static int text(fb_t *fb,int x,int y,int width,const char *s,int px,fb_color_t color)
{
    if(y<0 || y+px>fb->height || width<=0) return 0;
    int used=0;
    while(*s) {
        uint32_t cp=codepoint(&s);
        int advance=px;
        bool found=font_ext_probe_glyph_px(cp,px,&advance);
        if(!found) { cp='?';font_ext_probe_glyph_px(cp,px,&advance); }
        if(used+advance>width || x+used+px>fb->width) break;
        font_ext_draw_glyph_px(fb,x+used,y,cp,color,px,&advance);
        used+=advance;
    }
    return used;
}

static void flow(fb_t *fb,int x,int y,int width,int height,const char *s,int px)
{
    int row=0,used=0;
    while(*s && row+px<=height) {
        if(used && *s!=' ') {
            const char *end=strchr(s,' ');
            char word[128];size_t n=end?(size_t)(end-s):strlen(s);
            if(n<sizeof(word)) {
                memcpy(word,s,n);word[n]=0;
                int ww=text_width(word,px);
                if(ww<=width && used+ww>width){used=0;row+=px+4;}
            }
        }
        if(row+px>height) {
            fb_fill_rect(fb,x+width-24,y+height-16,24,16,COLOR_WHITE);
            text(fb,x+width-24,y+height-16,24,"...",16,COLOR_BLACK);
            break;
        }
        const char *start=s;
        uint32_t cp=codepoint(&s);
        int advance=px;
        font_ext_probe_glyph_px(cp,px,&advance);
        if(used+advance>width) { used=0;row+=px+4; }
        if(row+px>height) {
            fb_fill_rect(fb,x+width-24,y+height-16,24,16,COLOR_WHITE);
            text(fb,x+width-24,y+height-16,24,"...",16,COLOR_BLACK);
            break;
        }
        if(cp==' ' && used==0) continue;
        char glyph[5]={0};memcpy(glyph,start,(size_t)(s-start));
        used+=text(fb,x+used,y+row,width-used,glyph,px,COLOR_BLACK);
    }
}

static void activity(fb_t *fb,int x,int y,int w,int h,const char *label,
                     const char *list,int px,fb_color_t ink)
{
    if(h<px || w<px*3) return;
    int badge=h>=56 && px>=24?48:24;
    if(h<badge+8) badge=16;
    int box=badge+8;
    fb_fill_rect(fb,x,y,box,box,ink);
    text(fb,x+4,y+4,box-4,label,badge,ink==COLOR_YELLOW?COLOR_BLACK:COLOR_WHITE);
    flow(fb,x+box+8,y,w-box-8,h,list,px);
}

static int week_monday0(int y,int m,int d)
{
    int a=(14-m)/12,yy=y+4800-a,mm=m+12*a-3;
    int jdn=d+(153*mm+2)/5+365*yy+yy/4-yy/100+yy/400-32045;
    return jdn%7;
}

static void month_grid(fb_t *fb,int x,int y,int w,int h,int year,int month,int today,int px,inks_t c)
{
    int days=31;while(!almanac_valid_date(year,month,days)) --days;
    int start=week_monday0(year,month,1),rows=(start+days+6)/7;
    int header=px+6,row=(h-header)/(rows+1);
    if(row<16) return;
    char title[20];snprintf(title,sizeof(title),"%d月",month);
    text(fb,x,y,w,title,px,c.accent);
    const char *week[]={"一","二","三","四","五","六","日"};
    int cw=w/7;
    for(int col=0;col<7;col++)
        text(fb,x+col*cw+(cw-px)/2,y+header,cw,week[col],px,col>=5?c.bad:COLOR_BLACK);
    for(int n=1;n<=days;n++) {
        int index=start+n-1,col=index%7,ry=index/7;
        int cx=x+col*cw,cy=y+header+(ry+1)*row;
        fb_color_t ink=col>=5?c.bad:COLOR_BLACK;
        if(n==today) { fb_fill_rect(fb,cx+1,cy,cw-2,row-2,c.accent);ink=COLOR_WHITE; }
        char day[4];snprintf(day,sizeof(day),"%d",n);
        text(fb,cx+cw/2-px/2,cy+(row-px)/2,cw/2+px/2,day,px,ink);
    }
    fb_hline(fb,x,y+header+row-2,cw*7,COLOR_BLACK);
}

esp_err_t almanac_draw(fb_t *fb,int y,int m,int d,const almanac_options_t *opt)
{
    if(!fb || !opt || fb->width<100 || fb->height<96 || !almanac_valid_date(y,m,d)) return ESP_ERR_INVALID_ARG;
    if (fb->width == 400 && fb->height == 300) {
        almanac_scene_t *scene = calloc(1, sizeof(*scene));
        if (!scene) return ESP_ERR_NO_MEM;
        esp_err_t err = almanac_scene_create(y,m,d,opt,epd_has_red(),fb->yellow != NULL,scene);
        if (err == ESP_OK) err = almanac_scene_draw(scene,fb);
        free(scene);
        return err;
    }
    if(!font_ext_probe_glyph_px(0x65e5,16,NULL))return ESP_ERR_NOT_FOUND;
    almanac_day_t data;
    esp_err_t err=almanac_load(ALMANAC_DATA_PATH,y,m,d,&data);
    if(err!=ESP_OK) return err;
    lunar_date_t lunar;
    if(!lunar_from_solar(y,m,d,&lunar)) return ESP_ERR_NOT_SUPPORTED;
    char lunar_line[64],date_line[40],metadata[64];
    snprintf(lunar_line,sizeof(lunar_line),"农历%s%s%s",lunar.is_leap?"闰":"",lunar_month_str(lunar.month),lunar_day_str(lunar.day));
    snprintf(metadata,sizeof(metadata),"%s年 %s月 %s日",lunar_year_gz(lunar.year),data.month_gz,data.day_gz);
    inks_t c=inks(fb);
    int w=fb->width,h=fb->height,margin=w>=600?16:8,inner=w-2*margin;
    int px=(w>=600 || (w>=400 && h>=600))?24:16;
    bool landscape=w>h,mini=(landscape && w>=600 && h>=400)||(!landscape && w>=400 && h>=600);
    fb_clear(fb);
    fb_rect(fb,margin/2,margin/2,w-margin,h-margin,COLOR_BLACK);
    snprintf(date_line,sizeof(date_line),"%04d-%02d-%02d",y,m,d);
    if(h<180) {
        fb_fill_rect(fb,margin,margin,inner,20,c.season);
        text(fb,margin,margin,inner,date_line,16,c.accent);
        int top=margin+22;
        if(opt->lunar) {text(fb,margin,top,inner,lunar_line,16,COLOR_BLACK);top+=20;}
        if(opt->yiji) {
            activity(fb,margin,top,inner,24,"宜",data.yi,16,c.good);
            activity(fb,margin,top+28,inner,24,"忌",data.ji,16,c.bad);
        }
        text(fb,margin,h-20,inner,"民俗参考",16,COLOR_BLACK);
        return ESP_OK;
    }
    text(fb,margin,margin,inner,"老黄历",px,c.accent);
    if(w>=400) {
        int date_w=text_width(date_line,px)+px/2;
        text(fb,w-margin-date_w,margin,date_w,date_line,px,COLOR_BLACK);
    }
    int top=margin+px+10,footer=h-margin-16;
    fb_hline(fb,margin,top-4,inner,COLOR_BLACK);
    int grid_h=mini?px*8+32:0;
    int body_bottom=footer-(mini?grid_h+12:8);
    const char *week[]={"星期一","星期二","星期三","星期四","星期五","星期六","星期日"};
    char number[4];snprintf(number,sizeof(number),"%02d",d);
    int right=margin,body_y=top,body_w=inner;
    if(landscape) {
        int left_w=inner/3,date_px=w>=600?96:48;
        text(fb,margin,top,left_w,number,date_px,COLOR_BLACK);
        text(fb,margin,top+date_px+4,left_w,week[week_monday0(y,m,d)],px,c.accent);
        if(opt->lunar) {
            text(fb,margin,top+date_px+px+10,left_w,lunar_line,16,COLOR_BLACK);
            text(fb,margin,top+date_px+px+30,left_w,lunar_year_gz(lunar.year),16,COLOR_BLACK);
            char gz[32];snprintf(gz,sizeof(gz),"%s月 %s日",data.month_gz,data.day_gz);
            if(top+date_px+px+66<body_bottom)
                text(fb,margin,top+date_px+px+50,left_w,gz,16,COLOR_BLACK);
        }
        fb_vline(fb,margin+left_w+2,top,body_bottom-top,COLOR_BLACK);
        right=margin+left_w+12;body_w=w-margin-right;
    } else {
        int date_px=w>=400?96:48;
        text(fb,margin,top,inner,number,date_px,COLOR_BLACK);
        int side=margin+date_px+8;
        if(w>=240) {
            text(fb,side,top+8,w-margin-side,week[week_monday0(y,m,d)],px,c.accent);
            if(opt->lunar)text(fb,side,top+px+14,w-margin-side,lunar_line,16,COLOR_BLACK);
        }
        body_y=top+date_px+6;
        if(opt->lunar && w>=400){text(fb,margin,body_y,inner,metadata,16,COLOR_BLACK);body_y+=24;}
        if(w<240) {
            text(fb,margin,body_y,inner,week[week_monday0(y,m,d)],16,c.accent);body_y+=20;
            if(opt->lunar){text(fb,margin,body_y,inner,lunar_line,16,COLOR_BLACK);body_y+=20;}
        }
    }
    if(opt->terms && body_bottom-body_y>=px*4+20) {
        fb_fill_rect(fb,right,body_y,body_w,px+8,c.season);
        char term[48];snprintf(term,sizeof(term),"时节 %s",data.term);
        text(fb,right+4,body_y+4,body_w-8,term,px,COLOR_BLACK);
        body_y+=px+14;
    }
    if(opt->yiji) {
        int row=(body_bottom-body_y-8)/2;
        int activity_px=mini?32:px;
        activity(fb,right,body_y,body_w,row,"宜",data.yi,activity_px,c.good);
        activity(fb,right,body_y+row+8,body_w,row,"忌",data.ji,activity_px,c.bad);
    } else if(opt->lunar) flow(fb,right,body_y,body_w,body_bottom-body_y,metadata,px);
    if(mini) {
        fb_hline(fb,margin,body_bottom+5,inner,COLOR_BLACK);
        month_grid(fb,margin,body_bottom+12,inner,grid_h,y,m,d,px,c);
    }
    text(fb,margin,footer,inner,"民俗参考",16,COLOR_BLACK);
    if(w>=400)text(fb,w-margin-88,footer,88,"MiaooAim",16,c.accent);
    return ESP_OK;
}

static void put32(uint8_t *p,uint32_t v){p[0]=v;p[1]=v>>8;p[2]=v>>16;p[3]=v>>24;}

static uint8_t pixel(const fb_t *fb,int x,int y)
{
    int i=y*fb->row_bytes+x/8;uint8_t mask=0x80>>(x%8);
    if(!(fb->black[i]&mask))return COLOR_BLACK;
    if(fb->red && (fb->red[i]&mask))return COLOR_RED;
    if(fb->yellow && (fb->yellow[i]&mask))return COLOR_YELLOW;
    if(fb->blue && (fb->blue[i]&mask))return COLOR_BLUE;
    if(fb->green && (fb->green[i]&mask))return COLOR_GREEN;
    if(fb->orange && (fb->orange[i]&mask))return COLOR_ORANGE;
    return COLOR_WHITE;
}

esp_err_t almanac_write_bmp(const fb_t *fb,almanac_write_fn write,void *context)
{
    if(!fb || !write || fb->width>FB_MAX_WIDTH || fb->width<=0 || fb->height<=0) return ESP_ERR_INVALID_ARG;
    uint8_t header[118]={0};
    uint32_t stride=(((uint32_t)fb->width+1)/2+3)&~3u;
    header[0]='B';header[1]='M';put32(header+2,118+stride*fb->height);put32(header+10,118);
    put32(header+14,40);put32(header+18,fb->width);put32(header+22,fb->height);
    header[26]=1;header[28]=4;put32(header+34,stride*fb->height);put32(header+46,16);
    const uint8_t rgb[6][3]={{255,255,255},{0,0,0},{192,35,42},{242,197,35},{28,79,165},{34,120,65}};
    for(int i=0;i<6;i++)for(int j=0;j<3;j++)header[54+i*4+j]=rgb[i][2-j];
    if(fb->orange) {
        const uint8_t rgb7[7][3]={{255,255,255},{0,0,0},{255,0,0},{255,255,0},{0,0,255},{0,255,0},{255,128,0}};
        for(int i=0;i<7;i++)for(int j=0;j<3;j++)header[54+i*4+j]=rgb7[i][2-j];
    }
    if(fb->photo_gray16)for(int i=0;i<16;i++)memset(header+54+4*i,17*i,3);
    esp_err_t err=write(header,sizeof(header),context);
    uint8_t row[(FB_MAX_WIDTH/2+3)&~3];
    for(int y=fb->height-1;y>=0 && err==ESP_OK;y--) {
        memset(row,0,stride);
        if(fb->photo_gray16)memcpy(row,fb->photo_gray16+(size_t)y*fb->width/2,(size_t)fb->width/2);
        else for(int x=0;x<fb->width;x++)row[x/2]|=pixel(fb,x,y)<<(x%2?0:4);
        err=write(row,stride,context);
    }
    return err;
}
