#pragma once

/* ID8/64-only, data-driven counterparts of UI studies 11 / 12 / 13.
 * These functions only paint. Their callers retain ownership of transactions,
 * persistence, refresh and framebuffer lifetime. */
#include <stdio.h>
#include <time.h>
#include "ui_miaoyue.h"
#include "todo.h"
#include "countdown.h"
#include "timetable.h"

#ifndef UI426_DAILY_NOTE
#define UI426_DAILY_NOTE(x,y,w,h,text) ((void)0)
#endif

static inline int d426_text(fb_t *fb, int x, int y, const char *s,
                            int px, int w, fb_color_t ink)
{
    int drawn = ui426_text(fb, x, y, s, px, w, ink);
    if (drawn > 0) UI426_DAILY_NOTE(x, y, drawn, px, s);
    return drawn;
}

static inline void d426_right(fb_t *fb, int right, int y, const char *s,
                              int px, int max_w)
{
    int w = ui426_font_width(s, px);
    if (w > max_w) w = max_w;
    d426_text(fb, right - w, y, s, px, w, COLOR_BLACK);
}

static inline void d426_header(fb_t *fb, const char *title, const char *right)
{
    int rw = right ? ui426_font_width(right, 28) : 0;
    if (rw > 410) rw = 410;
    d426_text(fb, 24, 8, title, 44, rw ? 728-rw : 752, COLOR_BLACK);
    if (rw) d426_right(fb, 776, 16, right, 28, rw);
    fb_hline(fb, 16, 65, 768, COLOR_BLACK);
    fb_hline(fb, 16, 66, 768, COLOR_BLACK);
}

static inline void d426_round_rect(fb_t *fb, int x, int y, int w, int h,
                                  int r, int thickness, fb_color_t ink)
{
    for (int yy=0; yy<h; ++yy) for (int xx=0; xx<w; ++xx) {
        int cx = xx<r ? r : xx>=w-r ? w-r-1 : xx;
        int cy = yy<r ? r : yy>=h-r ? h-r-1 : yy;
        int dx=xx-cx, dy=yy-cy;
        if (dx*dx+dy*dy > r*r) continue;
        bool inner = xx>=thickness && xx<w-thickness &&
                     yy>=thickness && yy<h-thickness;
        if (inner && (cx!=xx || cy!=yy))
            inner = dx*dx+dy*dy <= (r-thickness)*(r-thickness);
        if (!inner) fb_pixel(fb, x+xx, y+yy, ink);
    }
}

static inline void d426_empty(fb_t *fb, const char *title, const char *hint)
{
    int w=ui426_font_width(title,48);
    if (w>704) w=704;
    d426_text(fb,(800-w)/2,190,title,48,w,COLOR_BLACK);
    w=ui426_font_width(hint,24);
    if (w>704) w=704;
    d426_text(fb,(800-w)/2,268,hint,24,w,COLOR_BLACK);
}

static inline bool ui426_draw_todo(fb_t *fb, const todo_config_t *cfg)
{
    if (!ui426_is_target(fb) || !cfg) return false;
    fb_clear(fb);
    int count=cfg->count<TODO_MAX_ITEMS?cfg->count:TODO_MAX_ITEMS;
    int done=0, shown=0, order[5];
    for (int i=0;i<count;++i) if (cfg->items[i].done) done++;
    /* Keep the established urgent / important / ordinary / done ordering. */
    for (int pass=0;pass<4;++pass) for (int i=0;i<count && shown<5;++i) {
        const todo_item_t *it=&cfg->items[i];
        int group=it->done?3:it->priority>=2?0:it->priority==1?1:2;
        if (group==pass) order[shown++]=i;
    }
    char right[48];
    snprintf(right,sizeof(right),"已完成 %d/%d",done,count);
    d426_header(fb,"今日待办",right);
    if (!count) { d426_empty(fb,"暂无待办","通过网页添加待办"); return true; }
    for (int row=0;row<shown;++row) {
        const todo_item_t *it=&cfg->items[order[row]];
        const int y=91+row*65;
        if (it->done) {
            fb_fill_rect(fb,32,y,28,28,COLOR_BLACK);
            for (int t=0;t<3;++t) {
                for (int p=0;p<7;++p) fb_pixel(fb,38+p,y+13+p+t,COLOR_WHITE);
                for (int p=0;p<13;++p) fb_pixel(fb,44+p,y+19-p+t,COLOR_WHITE);
            }
        } else d426_round_rect(fb,32,y,28,28,4,2,COLOR_BLACK);
        const char *tag=!it->done&&it->priority ? (it->priority>=2?"紧急":"重要") : NULL;
        int text_max=tag?588:692;
        int tw=d426_text(fb,86,y-3,it->text,35,text_max,COLOR_BLACK);
        if (tag) {
            int tx=86+tw+20;
            d426_round_rect(fb,tx,y-2,60,32,4,1,COLOR_BLACK);
            d426_text(fb,tx+6,y+1,tag,24,48,COLOR_BLACK);
        }
        fb_hline(fb,16,141+row*65,768,COLOR_BLACK);
    }
    int pct=done*100/count;
    char progress[64];
    if (count>shown) snprintf(progress,sizeof(progress),"完成 %d%% · 另%d项",pct,count-shown);
    else snprintf(progress,sizeof(progress),"完成进度 %d%%",pct);
    int pw=ui426_font_width(progress,24);
    d426_text(fb,24,432,progress,24,340,COLOR_BLACK);
    if (pw>340) pw=340;
    int bx=24+pw+20, bw=776-bx;
    fb_rect(fb,bx,431,bw,23,COLOR_BLACK);
    if (pct) fb_fill_rect(fb,bx+2,433,(bw-4)*pct/100,19,COLOR_BLACK);
    return true;
}

static inline int d426_civil_day(int year, unsigned month, unsigned day)
{
    year -= month<=2;
    int era=(year>=0?year:year-399)/400;
    unsigned yoe=(unsigned)(year-era*400);
    unsigned doy=(153*(month+(month>2?-3:9))+2)/5+day-1;
    return era*146097+(int)(yoe*365+yoe/4-yoe/100+doy);
}

static inline void d426_date(char *dst, size_t len, int year, int month, int day)
{
    snprintf(dst,len,"%04d年%02d月%02d日",year,month,day);
}

/* Countdown titles use the full row width, so even 47 widest ASCII glyphs
 * fit in two 24px lines. The stored title is never abbreviated or rewritten. */
#ifndef UI426_COUNTDOWN_TITLE_NOTE
#define UI426_COUNTDOWN_TITLE_NOTE(item,line,count,px,text) ((void)0)
#endif

typedef struct {
    char line[2][COUNTDOWN_TITLE_LEN];
    int width[2], count, px;
} d426_cd_title_t;

static inline size_t d426_cd_next(const char *text)
{
    const unsigned char *p=(const unsigned char *)text;
    size_t n=p[0]<0x80?1:(p[0]&0xe0)==0xc0?2:(p[0]&0xf0)==0xe0?3:(p[0]&0xf8)==0xf0?4:1;
    for(size_t i=1;i<n;i++)if(!p[i]||(p[i]&0xc0)!=0x80)return 1;
    return n;
}

static inline const char *d426_cd_title_text(const char *text)
{
    size_t length=strnlen(text,COUNTDOWN_TITLE_LEN),at=0;
    if(length==COUNTDOWN_TITLE_LEN)return text;
    const unsigned char *p=(const unsigned char *)text;
    while(at<length) {
        if(p[at]==' ')at++;
        else if(length-at>=3 && p[at]==0xe3 && p[at+1]==0x80 && p[at+2]==0x80)at+=3;
        else return text;
    }
    return "未命名";
}

static inline bool d426_cd_fit_title(const char *text,int max_px,int max_h,
                                     int max_w,d426_cd_title_t *out)
{
    static const int sizes[]={96,88,80,72,64,56,48,44,40,36,32,28,24};
    size_t length=strnlen(text,COUNTDOWN_TITLE_LEN);
    if(length>=COUNTDOWN_TITLE_LEN)return false;
    memset(out,0,sizeof(*out));
    for(unsigned n=0;n<sizeof(sizes)/sizeof(sizes[0]);n++) {
        int px=sizes[n];
        if(px>max_px||px>max_h)continue;
        int width=ui426_font_width(text,px);
        if(width<=max_w) {
            memcpy(out->line[0],text,length+1);out->width[0]=width;
            out->count=1;out->px=px;return true;
        }
        if(px*2+6>max_h)continue;
        size_t best=0;int best_balance=0x7fffffff,left_width=0,right_width=0;
        for(size_t at=d426_cd_next(text);at<length;at+=d426_cd_next(text+at)) {
            char left[COUNTDOWN_TITLE_LEN];memcpy(left,text,at);left[at]=0;
            int lw=ui426_font_width(left,px),rw=ui426_font_width(text+at,px);
            if(lw>max_w||rw>max_w)continue;
            int balance=lw>rw?lw-rw:rw-lw;
            if(balance<best_balance){best=at;best_balance=balance;left_width=lw;right_width=rw;}
        }
        if(best) {
            memcpy(out->line[0],text,best);out->line[0][best]=0;
            memcpy(out->line[1],text+best,length-best+1);
            out->width[0]=left_width;out->width[1]=right_width;
            out->count=2;out->px=px;return true;
        }
    }
    return false;
}

static inline int d426_cd_title(fb_t *fb,const char *text,int item,
                                int x,int y,int w,int h,int max_px,bool centered)
{
    d426_cd_title_t title;
    text=d426_cd_title_text(text);
    if(!d426_cd_fit_title(text,max_px,h,w,&title)) {
        d426_text(fb,x,y,"标题数据无效",24,w,COLOR_BLACK);return 24;
    }
    int height=title.count*title.px+(title.count-1)*6;
    int top=y+(h-height)/2;
    for(int line=0;line<title.count;line++) {
        int tx=centered?x+(w-title.width[line])/2:x;
        int ty=top+line*(title.px+6);
        int drawn=ui426_font_draw(fb,tx,ty,title.line[line],title.px,w,COLOR_BLACK);
        if(drawn>0)UI426_DAILY_NOTE(tx,ty,drawn,title.px,title.line[line]);
        UI426_COUNTDOWN_TITLE_NOTE(item,line,title.count,title.px,title.line[line]);
    }
    return height;
}

static inline bool d426_cd_valid_date(int year,int month,int day)
{
    static const int lengths[]={31,28,31,30,31,30,31,31,30,31,30,31};
    if(year<1||year>9999||month<1||month>12||day<1)return false;
    int last=lengths[month-1];
    if(month==2&&year%4==0&&(year%100!=0||year%400==0))last++;
    return day<=last;
}

static inline void d426_cd_metric_text(bool synced,bool valid,int days,char value[24],
                                       const char **label,const char **unit)
{
    *label=""; *unit="";
    if(!valid || !synced) { strcpy(value,"--"); *label=valid?"待同步":"日期无效"; }
    else if(!days) strcpy(value,"今天");
    else {
        snprintf(value,24,"%lld",days<0?-(long long)days:(long long)days);
        *unit=days<0?"天前":"天";
    }
}

static inline int d426_cd_unit_px(int px)
{
    return px>=160?64:px>=120?48:px>=80?36:px>=56?32:24;
}

static inline int d426_cd_metric_width(const char *value,const char *label,const char *unit,
                                       int px,int label_px)
{
    return ui426_font_width(value,px) +
           (label[0]?ui426_font_width(label,label_px)+12:0) +
           (unit[0]?ui426_font_width(unit,d426_cd_unit_px(px))+(px>=120?16:12):0);
}

static inline void d426_cd_metric(fb_t *fb,int x,int y,int w,int h,
                                  int preferred,bool synced,bool date_valid,
                                  int days,bool centered)
{
    char value[24];const char *label="",*unit="";
    d426_cd_metric_text(synced,date_valid,days,value,&label,&unit);
    int px=preferred>h?h:preferred;
    /* Error/status text stays readable without an oversized empty number. */
    if(label[0]&&px>72)px=72;
    int label_px=preferred>=128?32:24,unit_px=24,uw=0,gaps=0;
    int lw=label[0]?ui426_font_width(label,label_px):0;
    /* Fit number AND unit together. The unit follows the selected number
     * size, so long day counts do not leave a disproportionately large unit. */
    for(;;) {
        unit_px=d426_cd_unit_px(px);
        uw=unit[0]?ui426_font_width(unit,unit_px):0;
        gaps=(lw?12:0)+(uw?(px>=120?16:12):0);
        if(px<=24||ui426_font_width(value,px)+lw+uw+gaps<=w)break;
        px--;
    }
    int nw=ui426_font_width(value,px),total=nw+lw+uw+gaps;
    int tx=centered?x+(w-total)/2:x+w-total;
    int top=y+(h-px)/2;
    if(lw){d426_text(fb,tx,top+px-label_px,label,label_px,lw,COLOR_BLACK);tx+=lw+12;}
    d426_text(fb,tx,top,value,px,nw,COLOR_BLACK);tx+=nw;
    if(uw)d426_text(fb,tx+(px>=120?16:12),top+px-unit_px,unit,unit_px,uw,COLOR_BLACK);
}

static inline bool ui426_draw_countdown(fb_t *fb, const countdown_config_t *cfg,
                                       const struct tm *now)
{
    if (!ui426_is_target(fb) || !cfg) return false;
    fb_clear(fb);
    int idx[COUNTDOWN_MAX_ITEMS],n=0;
    for (int i=0;i<cfg->count && i<COUNTDOWN_MAX_ITEMS;++i)
        if (cfg->items[i].active) idx[n++]=i;
    char date[40]="时间未同步";
    if (now) snprintf(date,sizeof(date),"%d年%d月%d日",now->tm_year+1900,now->tm_mon+1,now->tm_mday);
    d426_header(fb,"倒计时",date);
    if(!cfg->enabled){d426_empty(fb,"倒计时未启用","请通过网页启用倒计时");return true;}
    if (!n) { d426_empty(fb,"暂无倒计时","通过网页添加重要日期"); return true; }
    /* One common row style per page: short titles form a balanced left/right
     * layout; if any title needs more room, all rows use full-width titles. */
    bool compact=n>1;
    int today=now?d426_civil_day(now->tm_year+1900,now->tm_mon+1,now->tm_mday):0;
    int metric_w=0;
    const int preferred=n==2?128:96;
    for(int row=0;n>1 && row<n;row++) {
        const countdown_item_t *item=&cfg->items[idx[row]];
        bool valid=d426_cd_valid_date(item->year,item->month,item->day);
        int days=now&&valid?d426_civil_day(item->year,item->month,item->day)-today:0;
        char value[24]; const char *label,*unit;
        d426_cd_metric_text(now!=NULL,valid,days,value,&label,&unit);
        int width=d426_cd_metric_width(value,label,unit,label[0]?72:preferred,n==2?32:24);
        if(width>metric_w)metric_w=width;
    }
    /* All rows share a right edge and gutter. Very wide counts shrink within
     * their column; a headline that still needs more space gets a full row. */
    if(metric_w>400)metric_w=400;
    const int left_w=776-28-32-metric_w, min_title_px=n==2?48:36;
    for(int row=0;row<n&&compact;row++) {
        const char *title=d426_cd_title_text(cfg->items[idx[row]].title);
        if(strnlen(title,COUNTDOWN_TITLE_LEN)>=COUNTDOWN_TITLE_LEN ||
           ui426_font_width(title,min_title_px)>left_w)compact=false;
    }
    for (int row=0;row<n;++row) {
        const countdown_item_t *it=&cfg->items[idx[row]];
        bool valid=d426_cd_valid_date(it->year,it->month,it->day);
        int days=now&&valid?d426_civil_day(it->year,it->month,it->day)-today:0;
        if(valid)d426_date(date,sizeof(date),it->year,it->month,it->day);
        else snprintf(date,sizeof(date),"日期无效");
        if(n==1) {
            d426_cd_title(fb,it->title,idx[row],28,82,744,112,96,true);
            d426_cd_metric(fb,28,200,744,204,204,now!=NULL,valid,days,true);
            fb_hline(fb,24,418,752,COLOR_BLACK);
            int dw=ui426_font_width(date,32);
            d426_text(fb,(800-dw)/2,434,date,32,dw,COLOR_BLACK);
        } else if(compact) {
            int top=80+row*(n==2?192:128);
            d426_cd_title(fb,it->title,idx[row],28,top+(n==2?12:4),left_w,
                         n==2?88:64,n==2?64:48,false);
            int dp=n==2?28:24,dw=ui426_font_width(date,dp);
            d426_text(fb,28,top+(n==2?124:84),date,dp,dw,COLOR_BLACK);
            d426_cd_metric(fb,776-metric_w,top+(n==2?16:4),metric_w,
                           n==2?144:112,n==2?128:96,now!=NULL,valid,days,false);
            if(row<n-1)fb_hline(fb,24,top+(n==2?184:124),752,COLOR_BLACK);
        } else {
            int top=80+row*(n==2?192:128);
            int title_h=n==2?80:64;
            d426_cd_title(fb,it->title,idx[row],28,top,744,title_h,n==2?48:40,false);
            int metric_y=top+(n==2?94:68),metric_h=n==2?80:52;
            int dp=n==2?28:24,dw=ui426_font_width(date,dp);
            d426_text(fb,28,metric_y+metric_h-dp,date,dp,dw,COLOR_BLACK);
            d426_cd_metric(fb,376,metric_y,400,metric_h,n==2?80:56,now!=NULL,valid,days,false);
            if(row<n-1)fb_hline(fb,24,top+(n==2?184:124),752,COLOR_BLACK);
        }
    }
    return true;
}

static inline bool d426_tt_active(const tt_cell_t *cell, int week)
{
    return cell->name[0] && (week<=0 || (week<=TT_MAX_WEEKS && (cell->weeks&(1u<<(week-1)))));
}

static inline int d426_tt_start(const tt_period_def_t *pd)
{ return pd->start_hour*60+pd->start_minute; }

static inline void d426_tt_time(char *dst, size_t len, const tt_period_def_t *pd)
{ snprintf(dst,len,"%02d:%02d–%02d:%02d",pd->start_hour,pd->start_minute,pd->end_hour,pd->end_minute); }

static inline bool ui426_draw_timetable(fb_t *fb, const timetable_config_t *cfg,
                                       int day, const struct tm *now, int week)
{
    if (!ui426_is_target(fb) || !cfg || day<0 || day>=TT_DAYS) return false;
    fb_clear(fb);
    static const char *const weekdays[]={"周一","周二","周三","周四","周五","周六","周日"};
    int today=now?(now->tm_wday+6)%7:-1;
    bool is_today=day==today;
    char right[48];
    if (now && is_today) snprintf(right,sizeof(right),"%d月%d日 · %s",now->tm_mon+1,now->tm_mday,weekdays[day]);
    else snprintf(right,sizeof(right),"%s",now?weekdays[day]:"时间未同步");
    d426_header(fb,is_today?"今日课程":"课程安排",right);
    if (!cfg->enabled) { d426_empty(fb,"课程表未启用","请通过网页启用课程表"); return true; }
    if (!now) { d426_empty(fb,"等待时间同步","联网后显示当前与下一节课程"); return true; }
    if (week<=0 && cfg->semester_start) { d426_empty(fb,"当前不在学期内","请检查学期起始日期与课程周次"); return true; }
    int order[TT_MAX_PERIODS],n=0,current=-1,next=-1;
    int minute=now->tm_hour*60+now->tm_min;
    for (int i=0;i<cfg->period_count && i<TT_MAX_PERIODS;++i)
        if (d426_tt_active(&cfg->grid[day][i],week)) order[n++]=i;
    /* Sort by start time, so unusual period configuration still has a true next course. */
    for (int i=1;i<n;++i) for (int j=i;j>0 && d426_tt_start(&cfg->periods[order[j]])<d426_tt_start(&cfg->periods[order[j-1]]);--j) {
        int tmp=order[j];order[j]=order[j-1];order[j-1]=tmp;
    }
    for (int k=0;k<n;++k) {
        int i=order[k],begin=d426_tt_start(&cfg->periods[i]);
        int end=cfg->periods[i].end_hour*60+cfg->periods[i].end_minute;
        if (is_today && minute>=begin && minute<end && current<0) current=i;
        if (is_today && begin>minute && next<0) next=i;
    }
    if (!n) { d426_empty(fb,cfg->period_count?"今天没有课程":"课程表未配置","通过网页查看或编辑课程安排"); return true; }
    d426_round_rect(fb,20,84,760,112,10,2,COLOR_BLACK);
    const char *state=current>=0?"正在上课":!is_today?"课程安排":next>=0?"课间休息":"课程结束";
    fb_fill_rect(fb,42,117,168,46,COLOR_BLACK);
    d426_text(fb,51,121,state,32,150,COLOR_WHITE);
    const tt_cell_t *hero=current>=0?&cfg->grid[day][current]:NULL;
    const char *hero_name=hero?hero->name:!is_today?weekdays[day]:"暂无课程";
    int hero_px=ui426_font_width(hero_name,80)<=204?80:40;
    d426_text(fb,252,96+(80-hero_px)/2,hero_name,hero_px,204,COLOR_BLACK);
    fb_vline(fb,470,104,72,COLOR_BLACK);
    char times[32]="--:--";
    if (current>=0) d426_tt_time(times,sizeof(times),&cfg->periods[current]);
    int time_px=44;
    while (time_px>24 && ui426_font_width(times,time_px)>278) time_px--;
    d426_text(fb,490,117,times,time_px,278,COLOR_BLACK);
    char next_line[128];
    if (next>=0) snprintf(next_line,sizeof(next_line),"下一节  %s · %02d:%02d",cfg->grid[day][next].name,cfg->periods[next].start_hour,cfg->periods[next].start_minute);
    else snprintf(next_line,sizeof(next_line),"%s",is_today?"今天没有后续课程":"当日课程");
    d426_text(fb,24,211,next_line,32,752,COLOR_BLACK);
    fb_hline(fb,20,260,760,COLOR_BLACK);
    int start=0;
    if (next>=0) while (start<n && order[start]!=next) start++;
    else if (is_today && n>3) start=n-3;
    int shown=0;
    for (int k=start;k<n && shown<3;++k,++shown) {
        const tt_cell_t *cell=&cfg->grid[day][order[k]];
        int y=271+shown*54;
        d426_tt_time(times,sizeof(times),&cfg->periods[order[k]]);
        d426_text(fb,32,y,times,32,266,COLOR_BLACK);
        fb_vline(fb,313,y,34,COLOR_BLACK);
        int nw=cell->room[0]?282:416;
        d426_text(fb,358,y,cell->name,32,nw,COLOR_BLACK);
        if (cell->room[0]) d426_right(fb,772,y+4,cell->room,24,112);
        fb_hline(fb,20,315+shown*54,760,COLOR_BLACK);
    }
    char foot[64],clock[16];
    if (week>0) snprintf(foot,sizeof(foot),"第%d周",week);
    else snprintf(foot,sizeof(foot),"周次未设置");
    if (n>shown+(current>=0?1:0)) {
        size_t len=strlen(foot);
        snprintf(foot+len,sizeof(foot)-len," · 当日共%d节",n);
    }
    snprintf(clock,sizeof(clock),"%02d:%02d",now->tm_hour,now->tm_min);
    d426_text(fb,24,435,foot,24,600,COLOR_BLACK);
    d426_right(fb,776,435,clock,28,140);
    return true;
}
