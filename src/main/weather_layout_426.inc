/* ID8/64 only: production drawing for the approved 800x480 studies 08/09/10/18.
 * All coordinates are native pixels. Shared 5.7/5.83 layouts stay untouched. */
static int wx426_text(fb_t *fb, int x, int y, int max_w, const char *text, int px, int align)
{
    int w = ui426_font_width(text, px);
    if (w > max_w) w = max_w;
    if (align == RIGHT) x += max_w - w;
    else if (align == CENTER) x += (max_w - w) / 2;
    int used = ui426_text(fb, x, y, text, px, max_w, COLOR_BLACK);
    if (used > 0) weather_layout_note(x, y, used, px, text);
    return used;
}

static void wx426_rule(fb_t *fb, int y)
{
    fb_hline(fb, 16, y, 768, COLOR_BLACK);
    fb_hline(fb, 16, y + 1, 768, COLOR_BLACK);
}

static bool wx426_cloud_inside(int x, int y)
{
    /* 1/16 reference-pixel precision avoids quantized edges when drawn large. */
    const int dx1=x-31*16, dy1=y-43*16, dx2=x-60*16, dy2=y-29*16, dx3=x-93*16, dy3=y-46*16;
    return dx1*dx1+dy1*dy1<=28*28*256 || dx2*dx2+dy2*dy2<=29*29*256 ||
           dx3*dx3+dy3*dy3<=25*25*256 || (x>=31*16&&x<=93*16&&y>=40*16&&y<=71*16);
}

static void wx426_stroke(fb_t *fb,int x0,int y0,int x1,int y1,int thick)
{
    int dx=abs(x1-x0),dy=-abs(y1-y0),sx=x0<x1?1:-1,sy=y0<y1?1:-1,error=dx+dy;
    for (;;) {
        fb_fill_rect(fb,x0-thick/2,y0-thick/2,thick,thick,COLOR_BLACK);
        if(x0==x1&&y0==y1)break;
        int e=2*error;if(e>=dy){error+=dy;x0+=sx;}if(e<=dx){error+=dx;y0+=sy;}
    }
}

void weather_layout_icon426(fb_t *fb,int x,int y,int size,int code)
{
    if (!fb || size < 16 || size > 256) return;
    const int h=size*3/4, thick=size/28<3?3:size/28;
    const bool sunny=code==100||code==150;
    const bool rain=code>=300&&code<400, snow=code>=400&&code<500;
    if (sunny) {
        const int cx=x+size/2,cy=y+h/2,r=size/5;
        for(int yy=-r;yy<=r;yy++)for(int xx=-r;xx<=r;xx++) {
            int d=xx*xx+yy*yy;
            if(d<=r*r&&d>=(r-thick)*(r-thick))fb_pixel(fb,cx+xx,cy+yy,COLOR_BLACK);
        }
        static const int directions[8][2]={{1000,0},{707,707},{0,1000},{-707,707},{-1000,0},{-707,-707},{0,-1000},{707,-707}};
        for(int i=0;i<8;i++) {
            int near=r+size/12,far=r+size/6;
            wx426_stroke(fb,cx+directions[i][0]*near/1000,cy+directions[i][1]*near/1000,
                            cx+directions[i][0]*far/1000,cy+directions[i][1]*far/1000,thick);
        }
        return;
    }
    const int cloud_h=(rain||snow)?h*3/4:h;
    for(int yy=0;yy<cloud_h;yy++)for(int xx=0;xx<size;xx++) {
        int sx=xx*128*16/size,sy=yy*88*16/cloud_h;
        int tx=(thick*128*16+size-1)/size,ty=(thick*88*16+cloud_h-1)/cloud_h;
        if(wx426_cloud_inside(sx,sy)&&
           (!wx426_cloud_inside(sx-tx,sy)||!wx426_cloud_inside(sx+tx,sy)||
            !wx426_cloud_inside(sx,sy-ty)||!wx426_cloud_inside(sx,sy+ty)))
            fb_pixel(fb,x+xx,y+yy,COLOR_BLACK);
    }
    if(rain||snow)for(int i=0;i<3;i++) {
        int rx=x+size*(30+i*25)/128,ry=y+cloud_h;
        wx426_stroke(fb,rx+size/20,ry,rx,ry+h/6,thick);
        if(snow)wx426_stroke(fb,rx,ry,rx+size/20,ry+h/6,thick);
    }
    if(code==999) {
        int cx=x+size*3/4,cy=y+h*3/4,r=size/6;
        for(int yy=-r;yy<=r;yy++)for(int xx=-r;xx<=r;xx++) {
            int d=xx*xx+yy*yy;if(d<=r*r)fb_pixel(fb,cx+xx,cy+yy,
                d>=(r-thick)*(r-thick)?COLOR_BLACK:COLOR_WHITE);
        }
        fb_fill_rect(fb,cx-thick/2,cy-r/2,thick,r*2/3,COLOR_BLACK);
        fb_fill_rect(fb,cx-thick/2,cy+r/3,thick,thick,COLOR_BLACK);
    }
}

static void wx426_icon(fb_t *fb,int x,int y,int size,int code)
{
    weather_layout_note(x,y,size,size*3/4,"weather outline");
    weather_layout_icon426(fb,x,y,size,code);
}

static void wx426_header(fb_t *fb,const weather_config_t *cfg,const struct tm *tm,int line_y)
{
    char date[48];
    if(tm&&tm->tm_wday>=0&&tm->tm_wday<7) {
        static const char *const wd[]={"周日","周一","周二","周三","周四","周五","周六"};
        snprintf(date,sizeof(date),"%d月%d日 · %s",tm->tm_mon+1,tm->tm_mday,wd[tm->tm_wday]);
    } else snprintf(date,sizeof(date),"时间未同步");
    int date_px=line_y<50?28:32;
    int right=ui426_font_width(date,date_px);
    wx426_text(fb,24,line_y<50?3:8,760-right-24,cfg->city_name[0]?cfg->city_name:"天气",line_y<50?32:40,LEFT);
    wx426_text(fb,784-right,line_y<50?6:12,right,date,date_px,RIGHT);
    wx426_rule(fb,line_y);
}

static void wx426_footer(fb_t *fb,const weather_config_t *cfg,const weather_data_t *data)
{
    char stamp[64];
    if(data->update_time[0])snprintf(stamp,sizeof(stamp),"%s 更新",data->update_time);
    else snprintf(stamp,sizeof(stamp),"尚未更新");
    wx426_rule(fb,446);
    wx426_text(fb,20,453,550,stamp,20,LEFT);
    wx426_text(fb,622,453,160,cfg->refresh_min?"自动更新":"手动更新",20,RIGHT);
}

static void wx426_temperature(fb_t *fb,int x,int y,int max_w,int value,int px,int unit_percent)
{
    char number[24];snprintf(number,sizeof(number),"%d",value);
    int unit_px=px*unit_percent/100,unit_w=ui426_font_width("°C",unit_px);
    while(px>48&&ui426_font_width(number,px)+unit_w+2>max_w) {
        px-=8;unit_px=px*unit_percent/100;unit_w=ui426_font_width("°C",unit_px);
    }
    int used=wx426_text(fb,x,y,max_w-unit_w-2,number,px,LEFT);
    wx426_text(fb,x+used+2,y+px/12,unit_w,"°C",unit_px,LEFT);
}

static void wx426_forecast(fb_t *fb,const weather_data_t *data,int top,bool compact)
{
    static const char *const names[]={"今天","明天","后天"};
    const int cw=256;
    for(int i=0;i<3;i++) {
        int x=16+i*cw;const weather_daily_t *day=daily(data,i);char range[40];
        range_text(day,range,sizeof(range));
        if(i)fb_vline(fb,x-4,top+2,442-top,COLOR_BLACK);
        wx426_text(fb,x+10,top+4,90,names[i],28,LEFT);
        if(compact) {
            wx426_text(fb,x+10,top+37,90,day?weather_text_localized(day->icon_day,day->text_day):"--",24,LEFT);
            wx426_icon(fb,x+96,top+15,60,day?day->icon_day:999);
            wx426_text(fb,x+160,top+24,88,range,20,RIGHT);
        } else {
            wx426_icon(fb,x+8,top+42,86,day?day->icon_day:999);
            wx426_text(fb,x+110,top+43,138,day?weather_text_localized(day->icon_day,day->text_day):"--",28,LEFT);
            wx426_text(fb,x+110,top+80,138,range,24,LEFT);
        }
    }
}

static void wx426_simple(fb_t *fb,const weather_data_t *data)
{
    char text[64],value[40];
    wx426_temperature(fb,38,67,335,data->now.temp,136,75);
    fb_vline(fb,400,78,138,COLOR_BLACK);
    wx426_icon(fb,430,88,170,data->now.icon);
    wx426_text(fb,616,111,166,condition(data),48,LEFT);
    range_text(daily(data,0),value,sizeof(value));snprintf(text,sizeof(text),"今日 %s",value);
    wx426_text(fb,24,215,360,text,32,CENTER);
    metric_text(data,0,value,sizeof(value));snprintf(text,sizeof(text),"体感 %s",value);
    wx426_text(fb,432,215,344,text,32,CENTER);
    wx426_rule(fb,262);
    for(int i=0;i<3;i++) {
        metric_text(data,i+1,value,sizeof(value));
        const char *name=i==0?"湿度":i==1?weather_wind_dir_localized(data->now.wind_degree,data->now.wind_dir):"气压";
        snprintf(text,sizeof(text),"%s %s",name,value);
        wx426_text(fb,20+i*256,276,248,text,24,CENTER);
    }
    wx426_rule(fb,312);wx426_forecast(fb,data,320,false);
}

static void wx426_forecast_date(const weather_daily_t *day,char *out,size_t size)
{
    int year,month,date,used=0;
    static const int mdays[]={31,28,31,30,31,30,31,31,30,31,30,31};
    static const int offset[]={0,3,2,5,0,3,5,1,4,6,2,4};
    static const char *const wd[]={"周日","周一","周二","周三","周四","周五","周六"};
    if(!day||sscanf(day->date,"%4d-%2d-%2d%n",&year,&month,&date,&used)!=3||
       used!=10||day->date[10]||year<1900||year>2199||month<1||month>12) {
        snprintf(out,size,"--");return;
    }
    bool leap=year%4==0&&(year%100!=0||year%400==0);
    if(date<1||date>mdays[month-1]+(month==2&&leap)) {snprintf(out,size,"--");return;}
    int y=year-(month<3),wday=(y+y/4-y/100+y/400+offset[month-1]+date)%7;
    snprintf(out,size,"(%d月%d日 %s)",month,date,wd[wday]);
}

static void wx426_balanced(fb_t *fb,const weather_data_t *data)
{
    char text[48];
    wx426_temperature(fb,16,90,254,data->now.temp,116,60);
    fb_vline(fb,276,84,149,COLOR_BLACK);
    wx426_icon(fb,321,84,112,data->now.icon);
    wx426_text(fb,300,171,174,condition(data),32,CENTER);
    range_text(daily(data,0),text,sizeof(text));wx426_text(fb,298,211,178,text,28,CENTER);
    fb_vline(fb,486,84,149,COLOR_BLACK);
    const char *names[]={"体感","湿度",weather_wind_dir_localized(data->now.wind_degree,data->now.wind_dir),"气压"};
    for(int i=0;i<4;i++) {
        int y=77+i*42;wx426_text(fb,516,y,112,names[i],28,LEFT);
        metric_text(data,i,text,sizeof(text));wx426_text(fb,634,y,144,text,28,RIGHT);
        if(i<3)fb_hline(fb,510,y+35,274,COLOR_BLACK);
    }
    wx426_rule(fb,266);wx426_text(fb,20,273,260,"三日预报",32,LEFT);
    wx426_text(fb,542,278,104,"最低气温",24,CENTER);
    wx426_text(fb,678,278,104,"最高气温",24,CENTER);
    wx426_rule(fb,309);
    static const char *const names_day[]={"今天","明天","后天"};
    for(int i=0;i<3;i++) {
        int y=318+i*44;const weather_daily_t *day=daily(data,i);
        wx426_text(fb,22,y,66,names_day[i],28,LEFT);
        wx426_forecast_date(day,text,sizeof(text));
        wx426_text(fb,96,y+2,184,text,24,LEFT);
        wx426_icon(fb,291,y,44,day?day->icon_day:999);
        wx426_text(fb,356,y+1,152,day?weather_text_localized(day->icon_day,day->text_day):"--",28,LEFT);
        if(day)snprintf(text,sizeof(text),"%d°C",day->temp_min);else snprintf(text,sizeof(text),"--");
        wx426_text(fb,542,y+1,104,text,28,CENTER);
        if(day)snprintf(text,sizeof(text),"%d°C",day->temp_max);else snprintf(text,sizeof(text),"--");
        wx426_text(fb,678,y+1,104,text,28,CENTER);
        if(i<2)fb_hline(fb,16,y+37,768,COLOR_BLACK);
    }
}

static void wx426_trend(fb_t *fb,const weather_data_t *data,const weather_layout_trend_t *trend,const struct tm *tm)
{
    char text[64],value[40];
    wx426_temperature(fb,38,46,324,data->now.temp,104,75);
    fb_vline(fb,375,61,77,COLOR_BLACK);
    wx426_icon(fb,453,62,121,data->now.icon);
    wx426_text(fb,607,61,174,condition(data),40,LEFT);
    range_text(daily(data,0),value,sizeof(value));wx426_text(fb,588,110,194,value,28,CENTER);
    for(int i=0;i<4;i++) {
        metric_text(data,i,value,sizeof(value));
        const char *name=i==0?"体感":i==1?"湿度":i==2?weather_wind_dir_localized(data->now.wind_degree,data->now.wind_dir):"气压";
        snprintf(text,sizeof(text),"%s %s",name,value);
        wx426_text(fb,24+i*194,154,184,text,24,CENTER);
    }
    wx426_rule(fb,187);
    wx426_text(fb,24,197,420,trend&&trend->history?"已记录温度 (°C)":"逐时预报 (°C)",24,LEFT);
    int minute[25],low,high;
    if(!tm||!weather_trend_axis(trend,minute,&low,&high)) {
        wx426_text(fb,24,270,752,tm?"暂无温度趋势数据":"时间未同步，暂不显示趋势",28,CENTER);
    } else {
        int count=trend->count,px[25],py[25];
        int range=high-low,step=range>100?20:range>50?10:range>20?5:2;
        low=(low>=0?low/step:(low-step+1)/step)*step;
        high=(high>=0?(high+step-1)/step:high/step)*step;
        if(high<=low)high=low+step;
        const int x0=140,x1=700,y0=242,y1=322;
        snprintf(value,sizeof(value),"%d",high);wx426_text(fb,20,y0-8,44,value,20,LEFT);
        snprintf(value,sizeof(value),"%d",low);wx426_text(fb,20,y1-8,44,value,20,LEFT);
        fb_vline(fb,x0-6,y0,y1-y0+1,COLOR_BLACK);fb_hline(fb,x0-6,y1+2,x1-x0+16,COLOR_BLACK);
        for(int i=0;i<count;i++) {
            px[i]=x0+(minute[i]-minute[0])*(x1-x0)/(minute[count-1]-minute[0]);
            py[i]=y1-4-(trend->temp[i]-low)*(y1-y0-8)/(high-low);
            if(i)wx426_stroke(fb,px[i-1],py[i-1],px[i],py[i],2);
        }
        int last_right=-1;
        for(int t=0;t<4;t++) {
            int i=t*(count-1)/3,left=px[i]-36;if(left<66)left=66;if(left>710)left=710;
            if(left<=last_right+10)continue;
            for(int yy=-4;yy<4;yy++)for(int xx=-4;xx<4;xx++)
                if((2*xx+1)*(2*xx+1)+(2*yy+1)*(2*yy+1)<=64)
                    fb_pixel(fb,px[i]+xx,py[i]+yy,COLOR_BLACK);
            snprintf(value,sizeof(value),"%d°C",trend->temp[i]);
            wx426_text(fb,left,py[i]-30,74,value,24,CENTER);
            wx426_text(fb,left,333,74,trend->time[i],24,CENTER);
            last_right=left+74;
        }
    }
    wx426_rule(fb,368);wx426_forecast(fb,data,373,true);
}

static void weather426_draw(fb_t *fb,const weather_config_t *cfg,const weather_data_t *data,
                            const struct tm *tm,const weather_layout_trend_t *trend,const char *address)
{
    weather_config_t title_cfg=*cfg;
    if(!data->valid&&cfg->city_name[0]) {
        size_t n=utf8_text_prefix(cfg->city_name,sizeof(title_cfg.city_name)-sizeof("天气"));
        memcpy(title_cfg.city_name,cfg->city_name,n);
        memcpy(title_cfg.city_name+n,"天气",sizeof("天气"));
    }
    wx426_header(fb,&title_cfg,tm,cfg->style==WEATHER_STYLE_TREND&&data->valid?43:55);
    if(!data->valid) {
        wx426_icon(fb,210,95,164,999);
        wx426_text(fb,400,108,350,"--°C",128,LEFT);
        wx426_text(fb,24,250,752,"天气暂不可用",64,CENTER);
        wx426_text(fb,24,324,752,"请检查网络与天气设置",32,CENTER);
        wx426_text(fb,24,371,752,cfg->refresh_min?"恢复连接后将自动更新":"请在后台手动更新天气",28,CENTER);
        wx426_rule(fb,426);
        wx426_text(fb,24,439,300,"设备管理地址",28,LEFT);
        wx426_text(fb,340,439,436,address&&*address?address:"请查看网络设置",28,RIGHT);
        return;
    }
    wx426_footer(fb,cfg,data);
    switch(cfg->style) {
    case WEATHER_STYLE_SIMPLE:wx426_simple(fb,data);break;
    case WEATHER_STYLE_TREND:wx426_trend(fb,data,trend,tm);break;
    default:wx426_balanced(fb,data);break;
    }
}

void weather_layout_unavailable426(fb_t *fb,const weather_config_t *cfg,
                                  const struct tm *local_time,const char *address)
{
    if(!ui426_is_target(fb)||!cfg)return;
    const weather_data_t data={0};
    fb_clear(fb);
    weather426_draw(fb,cfg,&data,local_time,NULL,address);
}
