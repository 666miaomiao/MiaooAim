/* ID8/64 only. Native 800x480 implementations of design studies 04/05/06/07.
 * Preview and physical rendering enter through cal426_render(), never raster
 * mockups. All dates, weather, battery values and tasks come from device data.
 */
#ifndef ALMANAC_DATA_PATH
#define ALMANAC_DATA_PATH "/fontfs/almanac.bin"
#endif

static const char *const cal426_weekdays[] = {
    "星期日", "星期一", "星期二", "星期三", "星期四", "星期五", "星期六"
};
static const char *const cal426_week_short[] = {"日","一","二","三","四","五","六"};
static const char *const cal426_month_names[] = {
    "一月","二月","三月","四月","五月","六月",
    "七月","八月","九月","十月","十一月","十二月"
};

static void cal426_right(fb_t *fb, int right, int y, const char *text, int px, int max_w)
{
    int w = ui426_font_width(text, px);
    if (w > max_w) w = max_w;
    ui426_text(fb, right-w, y, text, px, max_w, COLOR_BLACK);
}

static void cal426_lunar(int y, int m, int d, char *text, size_t size, char *gz, size_t gz_size)
{
    lunar_date_t ld;
    text[0] = 0; gz[0] = 0;
    if (lunar_from_solar(y,m,d,&ld)) {
        snprintf(text,size,"农历%s%s%s",ld.is_leap?"闰":"",lunar_month_str(ld.month),lunar_day_str(ld.day));
        snprintf(gz,gz_size,"%s年",lunar_year_gz(ld.year));
    }
}

static void cal426_next_term(int y, int m, int d, char *out, size_t size)
{
    out[0]=0;
    for (int n=0;n<60 && y<=2100;n++) {
        const char *term=lunar_solar_term(y,m,d);
        if(term) { snprintf(out,size,"%s · %d月%d日",term,m,d);return; }
        if(++d>cal_days_in_month(y,m)){d=1;if(++m>12){m=1;y++;}}
    }
}

static void cal426_weather(char *out, size_t size)
{
    weather_summary_t data;
    weather_get_summary_copy(&data);
    if (!data.valid) { snprintf(out,size,"天气暂无数据"); return; }
    weather_config_t cfg;
    memset(&cfg,0,sizeof(cfg));
    (void)weather_get_config(&cfg);
    snprintf(out,size,"%s %s %d°C",cfg.city_name,
             weather_text_localized(data.now.icon,data.now.text),data.now.temp);
}

static void cal426_weather_icon(fb_t *fb,int x,int y,int size)
{
    weather_summary_t data;weather_get_summary_copy(&data);
    weather_layout_icon426(fb,x,y,size,data.valid?data.now.icon:999);
}

static void cal426_large_date(fb_t *fb,int x,int y,int w,int max_px,int day)
{
    char number[8];snprintf(number,sizeof(number),"%02d",day);
    int px=max_px;
    while(px>24 && ui426_font_width("88",px)>w)px--;
    int tw=ui426_font_width(number,px);
    ui426_font_draw(fb,x+(w-tw)/2,y+(max_px-px)/2,number,px,w,COLOR_BLACK);
}

static void cal426_battery(fb_t *fb,int right,int y)
{
    battery_status_t battery; battery_mon_get_status(&battery);
    char label[12];
    if(battery.valid)snprintf(label,sizeof(label),"%u%%",battery.percent);
    else snprintf(label,sizeof(label),"--%%");
    int tw=ui426_font_width(label,24),x=right-tw-48;
    fb_rect(fb,x,y+5,36,19,COLOR_BLACK);
    fb_rect(fb,x+1,y+6,34,17,COLOR_BLACK);
    fb_fill_rect(fb,x+36,y+10,3,9,COLOR_BLACK);
    if(battery.valid)fb_fill_rect(fb,x+4,y+9,28*battery.percent/100,11,COLOR_BLACK);
    ui426_text(fb,right-tw,y,label,24,tw,COLOR_BLACK);
}

static void cal426_status(fb_t *fb,bool agenda)
{
    struct tm now; char time[12]="--:--",wx[128];
    if(time_sync_get_local_relaxed(&now))snprintf(time,sizeof(time),"%02d:%02d",now.tm_hour,now.tm_min);
    cal426_weather(wx,sizeof(wx));
    if(agenda){
        ui426_text(fb,24,10,time,40,140,COLOR_BLACK);
        fb_vline(fb,173,13,30,COLOR_BLACK);
        cal426_weather_icon(fb,192,15,40);
        ui426_text(fb,244,18,wx,26,398,COLOR_BLACK);
    } else {
        ui426_text(fb,24,13,"MiaooAim 桌面日历",28,355,COLOR_BLACK);
        cal426_weather_icon(fb,380,15,36);
        ui426_text(fb,426,18,wx,20,150,COLOR_BLACK);
        ui426_text(fb,589,14,time,28,90,COLOR_BLACK);
    }
    cal426_battery(fb,776,16);
    fb_hline(fb,20,57,760,COLOR_BLACK);
}

/* Selection geometry is shared by the real renderer and host assertions. */
static void cal426_grid(fb_t *fb,int x,int top,int w,int bottom,
                       int y,int m,int selected,int px)
{
    int first=cal_solar_weekday_sun0(y,m,1),days=cal_days_in_month(y,m);
    int rows=(first+days+6)/7,cw=w/7,rh=(bottom-top)/rows;
    if(px>rh-8)px=rh-8;
    for(int d=1;d<=days;d++) {
        int cell=first+d-1,cy=top+(cell/7)*rh,cx=x+(cell%7)*cw;
        char number[16];snprintf(number,sizeof(number),"%d",d);
        int tw=ui426_font_width(number,px),dy=cy+(rh-px)/2;
        if(d==selected)fb_fill_rect(fb,cx+(cw-64)/2,cy+2,64,rh-4,COLOR_BLACK);
        ui426_text(fb,cx+(cw-tw)/2,dy,number,px,cw-4,d==selected?COLOR_WHITE:COLOR_BLACK);
    }
}

static void cal426_week_head(fb_t *fb,int x,int y,int w,int px)
{
    int cw=w/7;
    for(int c=0;c<7;c++) {
        int tw=ui426_font_width(cal426_week_short[c],px);
        ui426_text(fb,x+c*cw+(cw-tw)/2,y,cal426_week_short[c],px,cw,COLOR_BLACK);
    }
}

static void cal426_month(fb_t *fb,int y,int m,int d,const calendar_config_t *cfg)
{
    char heading[40],lunar[80],gz[24],term[64];
    cal426_status(fb,false);
    snprintf(heading,sizeof(heading),"%d年%d月",y,m);
    ui426_text(fb,24,72,heading,40,500,COLOR_BLACK);
    cal426_right(fb,776,72,cal426_weekdays[cal_solar_weekday_sun0(y,m,d)],36,224);
    fb_hline(fb,20,120,760,COLOR_BLACK);
    cal426_week_head(fb,24,130,752,32);
    fb_hline(fb,20,169,760,COLOR_BLACK);
    cal426_grid(fb,24,175,752,420,y,m,d,36);
    cal426_lunar(y,m,d,lunar,sizeof(lunar),gz,sizeof(gz));
    cal426_next_term(y,m,d,term,sizeof(term));
    fb_hline(fb,20,426,760,COLOR_BLACK);
    if(cfg->content.lunar)ui426_text(fb,24,438,lunar,26,400,COLOR_BLACK);
    if(cfg->content.terms)cal426_right(fb,776,438,term,26,348);
}

static void cal426_day(fb_t *fb,int y,int m,int d,const calendar_config_t *cfg)
{
    char heading[40],number[8],lunar[80],gz[24],term[64],wx[128];
    snprintf(heading,sizeof(heading),"%d年%d月",y,m);
    ui426_text(fb,24,16,heading,40,500,COLOR_BLACK);
    cal426_right(fb,776,16,cal426_weekdays[cal_solar_weekday_sun0(y,m,d)],40,240);
    fb_hline(fb,20,67,760,COLOR_BLACK);
    cal426_large_date(fb,24,84,352,208,d);
    fb_vline(fb,392,92,180,COLOR_BLACK);
    cal426_lunar(y,m,d,lunar,sizeof(lunar),gz,sizeof(gz));
    if(cfg->content.lunar){
        ui426_text(fb,420,96,lunar,40,356,COLOR_BLACK);
        ui426_text(fb,420,159,gz,44,356,COLOR_BLACK);
    }
    snprintf(heading,sizeof(heading),"%s",cal426_month_names[m-1]);
    int badge=ui426_font_width(heading,36)+28;
    fb_rect(fb,420,218,badge,52,COLOR_BLACK);
    ui426_text(fb,434,224,heading,36,badge-28,COLOR_BLACK);
    fb_hline(fb,20,297,760,COLOR_BLACK);
    cal426_week_head(fb,24,307,752,32);
    fb_hline(fb,20,350,760,COLOR_BLACK);
    int start=d-cal_solar_weekday_sun0(y,m,d),cw=752/7;
    for(int c=0;c<7;c++){
        int yy=y,mm=m,dd=start+c;
        if(dd<1){if(--mm<1){mm=12;yy--;}dd+=cal_days_in_month(yy,mm);}
        else if(dd>cal_days_in_month(yy,mm)){dd-=cal_days_in_month(yy,mm);if(++mm>12){mm=1;yy++;}}
        snprintf(number,sizeof(number),"%d",dd);
        int tw=ui426_font_width(number,40),x=24+c*cw;
        bool selected=yy==y&&mm==m&&dd==d;
        if(selected)fb_fill_rect(fb,x+5,355,cw-10,52,COLOR_BLACK);
        ui426_text(fb,x+(cw-tw)/2,359,number,40,cw-4,selected?COLOR_WHITE:COLOR_BLACK);
    }
    fb_hline(fb,20,414,760,COLOR_BLACK);
    cal426_weather(wx,sizeof(wx));
    cal426_weather_icon(fb,24,430,48);
    ui426_text(fb,88,434,wx,28,326,COLOR_BLACK);
    cal426_next_term(y,m,d,term,sizeof(term));
    if(cfg->content.terms)cal426_right(fb,776,434,term,28,362);
}

static void cal426_agenda(fb_t *fb,int y,int m,int d,const calendar_config_t *cfg)
{
    char heading[40],lunar[80],gz[24],term[64];
    cal426_status(fb,true);
    snprintf(heading,sizeof(heading),"%d年%d月",y,m);
    ui426_text(fb,24,86,heading,40,232,COLOR_BLACK);
    snprintf(heading,sizeof(heading),"%d月%02d日 · 周%s",m,d,cal426_week_short[cal_solar_weekday_sun0(y,m,d)]);
    cal426_right(fb,481,96,heading,24,220);
    fb_hline(fb,20,137,464,COLOR_BLACK);
    cal426_week_head(fb,24,153,455,30);
    fb_hline(fb,20,197,464,COLOR_BLACK);
    cal426_grid(fb,24,208,455,450,y,m,d,34);
    fb_vline(fb,500,80,378,COLOR_BLACK);
    ui426_text(fb,520,86,"今日待办",36,256,COLOR_BLACK);
    fb_hline(fb,520,137,260,COLOR_BLACK);
    todo_config_t tasks;esp_err_t err=todo_get_config(&tasks);
    if(err!=ESP_OK)ui426_text(fb,520,174,"待办读取失败",24,256,COLOR_BLACK);
    else if(!tasks.enabled)ui426_text(fb,520,174,"待办未启用",24,256,COLOR_BLACK);
    else if(!tasks.count)ui426_text(fb,520,174,"暂无待办",28,256,COLOR_BLACK);
    else {
        int shown=0,total=tasks.count>TODO_MAX_ITEMS?TODO_MAX_ITEMS:tasks.count;
        for(int pass=0;pass<2&&shown<3;pass++)for(int i=0;i<total&&shown<3;i++){
            const todo_item_t *item=&tasks.items[i];
            if(item->done!=(pass==1))continue;
            int ty=166+shown*61;
            fb_rect(fb,530,ty,27,27,COLOR_BLACK);
            if(item->done){fb_fill_rect(fb,535,ty+5,17,17,COLOR_BLACK);}
            ui426_text(fb,574,ty-2,item->text,32,202,COLOR_BLACK);
            shown++;
        }
        if(total>shown){snprintf(heading,sizeof(heading),"另有 %d 项",total-shown);ui426_text(fb,530,337,heading,20,246,COLOR_BLACK);}
    }
    fb_hline(fb,520,369,260,COLOR_BLACK);
    cal426_lunar(y,m,d,lunar,sizeof(lunar),gz,sizeof(gz));
    if(cfg->content.lunar)ui426_text(fb,520,386,lunar,26,256,COLOR_BLACK);
    cal426_next_term(y,m,d,term,sizeof(term));
    if(cfg->content.terms)ui426_text(fb,520,429,term,26,256,COLOR_BLACK);
}

static void cal426_activities(fb_t *fb,int x,const char *label,const char *words,bool inverse)
{
    fb_rect(fb,x,295,372,126,COLOR_BLACK);
    if(inverse)fb_fill_rect(fb,x,295,68,48,COLOR_BLACK);
    else fb_rect(fb,x,295,68,48,COLOR_BLACK);
    ui426_text(fb,x+17,298,label,36,40,inverse?COLOR_WHITE:COLOR_BLACK);
    char joined[128]="",word[64];size_t used=0;unsigned count=0;
    const char *p=words;
    while(*p && count<3){
        while(*p==' ')p++;
        size_t n=strcspn(p," ");if(!n)break;
        if(n<sizeof(word)&&used+n+2<sizeof(joined)){
            memcpy(word,p,n);word[n]=0;
            char trial[128];memcpy(trial,joined,used);
            size_t at=used;if(at)trial[at++]=' ';
            memcpy(trial+at,word,n+1);
            if(ui426_font_width(trial,36)>332)break;
            strcpy(joined,trial);used=strlen(joined);count++;
        }
        p+=n;
    }
    if(!joined[0])strcpy(joined,"暂无事项");
    int tw=ui426_font_width(joined,36);
    ui426_text(fb,x+(372-tw)/2,359,joined,36,332,COLOR_BLACK);
}

static esp_err_t cal426_almanac(fb_t *fb,int y,int m,int d,const calendar_config_t *cfg)
{
    almanac_day_t data;memset(&data,0,sizeof(data));
    if(cfg->content.yiji){
        esp_err_t err=almanac_load(ALMANAC_DATA_PATH,y,m,d,&data);
        if(err!=ESP_OK)return err;
    }
    char text[128],lunar[80],gz[24],term[64],wx[128];
    ui426_text(fb,24,16,"今日黄历",32,250,COLOR_BLACK);
    snprintf(text,sizeof(text),"%d年%d月",y,m);
    ui426_text(fb,302,14,text,40,235,COLOR_BLACK);
    struct tm now;char time[12]="--:--";
    if(time_sync_get_local_relaxed(&now))snprintf(time,sizeof(time),"%02d:%02d",now.tm_hour,now.tm_min);
    cal426_weather(wx,sizeof(wx));
    battery_status_t battery;battery_mon_get_status(&battery);
    char percent[12]="--%";
    if(battery.valid)snprintf(percent,sizeof(percent),"%u%%",battery.percent);
    snprintf(text,sizeof(text),"%s | %.72s | 电量 %s",time,wx,percent);
    ui426_text(fb,534,25,text,14,242,COLOR_BLACK);
    fb_hline(fb,20,60,760,COLOR_BLACK);
    cal426_large_date(fb,24,80,306,208,d);
    fb_vline(fb,348,97,164,COLOR_BLACK);
    cal426_lunar(y,m,d,lunar,sizeof(lunar),gz,sizeof(gz));
    snprintf(text,sizeof(text),"%s%s%s",cal426_weekdays[cal_solar_weekday_sun0(y,m,d)],
             cfg->content.lunar&&lunar[0]?" · ":"",cfg->content.lunar&&lunar[0]?lunar+6:"");
    ui426_text(fb,376,119,text,40,400,COLOR_BLACK);
    if(cfg->content.lunar)ui426_text(fb,376,193,gz,44,400,COLOR_BLACK);
    if(cfg->content.yiji){
        cal426_activities(fb,20,"宜",data.yi,true);
        cal426_activities(fb,408,"忌",data.ji,false);
    }
    cal426_next_term(y,m,d,term,sizeof(term));
    if(cfg->content.terms&&term[0]){
        int tw=ui426_font_width(term,32),x=(800-tw)/2;
        fb_hline(fb,20,453,x-40,COLOR_BLACK);
        ui426_text(fb,x,437,term,32,752,COLOR_BLACK);
        fb_hline(fb,x+tw+20,453,780-x-tw-20,COLOR_BLACK);
    }
    return ESP_OK;
}

static const char *cal426_render(fb_t *fb,int y,int m,int d,const calendar_config_t *cfg)
{
    fb_clear(fb);
    if(cfg->style==CAL_STYLE_OVERVIEW)cal426_day(fb,y,m,d,cfg);
    else if(cfg->style==CAL_STYLE_AGENDA)cal426_agenda(fb,y,m,d,cfg);
    else if(cfg->style==CAL_STYLE_ALMANAC){
        if(cal426_almanac(fb,y,m,d,cfg)!=ESP_OK){
            fb_clear(fb);cal426_month(fb,y,m,d,cfg);
            fb_fill_rect(fb,20,432,760,40,COLOR_WHITE);
            ui426_text(fb,24,438,"黄历资源不可用，已显示月历",24,752,COLOR_BLACK);
            return "local-calendar";
        }
    } else cal426_month(fb,y,m,d,cfg);
    return "local-native426";
}
