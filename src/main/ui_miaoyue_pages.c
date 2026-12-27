#include "ui_miaoyue_pages.h"
#include "font_ext.h"
#include "lunar.h"
#include "weather_layout.h"
#include <stdio.h>
#include <stdlib.h>

static const char *const weekdays[] = {"星期日","星期一","星期二","星期三","星期四","星期五","星期六"};

static const char *nonempty(const char *s, const char *fallback)
{
    return s && s[0] ? s : fallback;
}

static void centered(fb_t *fb, int y, const char *text, int px)
{
    int w = ui426_font_width(text, px);
    if (w > 752) w = 752;
    ui426_text(fb, (800 - w) / 2, y, text, px, 752, COLOR_BLACK);
}

static void big_number(fb_t *fb, int y, const char *text, int px)
{
    while (px > 32 && ui426_font_width(text, px) > 752) px--;
    centered(fb, y, text, px);
}

static void clock_number(fb_t *fb,const char *text)
{
    /* Study 03: 516px ink span, 160px high. Preserve glyph height while
     * matching the reference face's narrower advances using area coverage. */
    int source_w=ui426_font_width(text,160),stride=(source_w+7)/8;
    uint8_t *pixels=malloc((size_t)stride*160);
    if(!pixels){big_number(fb,136,text,160);return;}
    fb_t glyphs={.width=stride*8,.height=160,.row_bytes=stride,
                 .plane_bytes=stride*160,.black=pixels};
    fb_clear(&glyphs);
    ui426_font_draw(&glyphs,0,0,text,160,source_w,COLOR_BLACK);
    char hours[3]={text[0],text[1],0};
    int cx=ui426_font_width(hours,160),cw=ui426_font_width(":",160);
    fb_fill_rect(&glyphs,cx,0,cw,160,COLOR_WHITE);
    fb_fill_rect(&glyphs,cx+(cw-30)/2,34,30,32,COLOR_BLACK);
    fb_fill_rect(&glyphs,cx+(cw-30)/2,102,30,32,COLOR_BLACK);
    const int target=516,left=(800-target)/2;
    for(int yy=0;yy<160;yy++)for(int xx=0;xx<target;xx++){
        int a=xx*source_w,b=(xx+1)*source_w,ink=0;
        for(int sx=a/target;sx<=(b-1)/target;sx++){
            int covered=(b<(sx+1)*target?b:(sx+1)*target)-(a>sx*target?a:sx*target);
            if(!(pixels[yy*stride+sx/8]&(0x80u>>(sx%8))))ink+=covered;
        }
        if(ink*2>=source_w)fb_pixel(fb,left+xx,136+yy,COLOR_BLACK);
    }
    free(pixels);
}

static void wifi_icon(fb_t *fb,int x,int y,int size)
{
    for(int yy=0;yy<size;yy++)for(int xx=0;xx<size;xx++){
        int dx=(xx-size/2)*100/size,dy=(yy-size*9/10)*100/size;
        int r2=dx*dx+dy*dy;
        bool arc=dy<0&&abs(dx)<=-dy&&((r2>=65*65&&r2<=76*76)||
                 (r2>=40*40&&r2<=51*51));
        bool dot=dx*dx+(dy+8)*(dy+8)<=11*11;
        if(arc||dot)fb_pixel(fb,x+xx,y+yy,COLOR_BLACK);
    }
}

static void status_icons(fb_t *fb,bool connected,int percent,int y)
{
    if(percent<0){if(connected)wifi_icon(fb,730,y,46);return;}
    if(percent>100)percent=100;
    char text[8];snprintf(text,sizeof(text),"%d%%",percent);
    int tw=ui426_font_width(text,28),tx=776-tw,bx=tx-73;
    if(connected)wifi_icon(fb,bx-70,y,46);
    fb_rect(fb,bx,y+6,57,29,COLOR_BLACK);
    fb_rect(fb,bx+1,y+7,55,27,COLOR_BLACK);
    fb_fill_rect(fb,bx+57,y+14,5,12,COLOR_BLACK);
    fb_fill_rect(fb,bx+6,y+12,45*percent/100,17,COLOR_BLACK);
    ui426_text(fb,tx,y+5,text,28,tw,COLOR_BLACK);
}

void ui426_draw_connection(fb_t *fb, const ui426_connection_t *d)
{
    if (!ui426_is_target(fb) || !d) return;
    fb_clear(fb);
    ui426_text(fb,24,12,nonempty(d->title,"MiaooAim"),32,510,COLOR_BLACK);
    if(d->connected)status_icons(fb,true,d->battery_percent,10);
    else ui426_text(fb,680,12,"待配网",32,96,COLOR_BLACK);
    fb_hline(fb,16,54,768,COLOR_BLACK);
    if (d->connected) {
        wifi_icon(fb,160,76,88);
        ui426_text(fb,272,84,"已连接家庭 Wi-Fi",40,500,COLOR_BLACK);
        fb_hline(fb,40,185,236,COLOR_BLACK);fb_hline(fb,524,185,236,COLOR_BLACK);
        centered(fb,166,"设备管理地址",28);
        big_number(fb, 218, nonempty(d->ip, "--"), 88);
        char alternate[96];
        snprintf(alternate, sizeof(alternate), "备用地址   %s", nonempty(d->alternate, "暂不可用"));
        centered(fb, 328, alternate, 28);
        fb_hline(fb,32,372,736,COLOR_BLACK);
        centered(fb,392,nonempty(d->message,"手机与设备连接同一 Wi-Fi"),28);
        fb_hline(fb,16,438,768,COLOR_BLACK);
        ui426_text(fb,20,448,"800×480 · 黑白",24,400,COLOR_BLACK);
        char version[48];snprintf(version,sizeof(version),"固件 %s",nonempty(d->version,"--"));
        int vw=ui426_font_width(version,24);ui426_text(fb,780-vw,448,version,24,vw,COLOR_BLACK);
    } else {
        centered(fb, 82, "连接设备热点", 48);
        const char *ap=nonempty(d->ap,"MiaooAim");
        int apw=ui426_font_width(ap,48), ax=(800-apw-112)/2;
        if(ax<24)ax=24;
        wifi_icon(fb,ax,158,80);ui426_text(fb,ax+108,170,ap,48,752-ax-84,COLOR_BLACK);
        char password[96];
        snprintf(password, sizeof(password), "热点密码: %s", nonempty(d->password, "无需密码"));
        centered(fb,232,password,20);
        fb_hline(fb,32,264,736,COLOR_BLACK);
        centered(fb,282,"浏览器打开",32);
        big_number(fb,326,nonempty(d->ip,"192.168.4.1"),64);
        if(d->message&&d->message[0])centered(fb,420,d->message,28);
        else {
            ui426_text(fb,48,420,"1  手机连接热点",28,336,COLOR_BLACK);
            fb_vline(fb,390,420,32,COLOR_BLACK);
            ui426_text(fb,424,420,"2  打开网页完成配网",28,352,COLOR_BLACK);
        }
    }
}

void ui426_draw_recovery(fb_t *fb, const ui426_connection_t *d, const char *error)
{
    if (!ui426_is_target(fb) || !d) return;
    fb_clear(fb);
    ui426_header(fb, "文件系统恢复", "用户数据已保留");
    centered(fb, 90, "存储暂不可用", 32);
    centered(fb, 142, "请通过网页重试挂载，设备未自动格式化", 24);
    char line[128];
    snprintf(line, sizeof(line), "热点: %s", nonempty(d->ap, "MiaooAim"));
    centered(fb, 198, line, 24);
    snprintf(line, sizeof(line), "密码: %s", nonempty(d->password, "无需密码"));
    centered(fb, 238, line, 24);
    snprintf(line, sizeof(line), "%s/config", nonempty(d->ip, "192.168.4.1"));
    centered(fb, 294, line, 32);
    centered(fb, 356, "确认备份后，再考虑网页中的格式化操作", 24);
    ui426_footer(fb, "等待网页恢复", nonempty(error, "读取失败"));
}

static void date_line(const struct tm *now, char *out, size_t size)
{
    if (!now) { snprintf(out, size, "%s", "时间未同步"); return; }
    snprintf(out, size, "%d月%d日  %s", now->tm_mon + 1, now->tm_mday,
             weekdays[now->tm_wday >= 0 && now->tm_wday < 7 ? now->tm_wday : 0]);
}

static void next_term(const struct tm *now, char *out, size_t size)
{
    out[0] = 0;
    if (!now) return;
    struct tm next = *now;
    next.tm_hour = 12;
    next.tm_min = next.tm_sec = 0;
    for (int n = 0; n < 32; n++) {
        if (mktime(&next) == (time_t)-1) return;
        const char *term = lunar_solar_term(next.tm_year + 1900, next.tm_mon + 1, next.tm_mday);
        if (term && *term) {
            snprintf(out, size, "%s · %d月%d日", term, next.tm_mon + 1, next.tm_mday);
            return;
        }
        next.tm_mday++;
    }
}

void ui426_draw_clock(fb_t *fb, const struct tm *now, bool trusted,
                     bool show_weather, const weather_summary_t *wx, const char *city,
                     bool connected,int battery_percent)
{
    if (!ui426_is_target(fb)) return;
    fb_clear(fb);
    char date[64], time_text[8];
    date_line(now, date, sizeof(date));
    ui426_text(fb,28,18,date,40,530,COLOR_BLACK);
    status_icons(fb,connected,battery_percent,18);
    fb_hline(fb,16,72,768,COLOR_BLACK);
    fb_hline(fb,16,73,768,COLOR_BLACK);
    if (now) snprintf(time_text, sizeof(time_text), "%02d:%02d", now->tm_hour, now->tm_min);
    else snprintf(time_text, sizeof(time_text), "%s", "--:--");
    clock_number(fb,time_text);
    lunar_date_t ld;
    if (now && lunar_from_solar(now->tm_year + 1900, now->tm_mon + 1, now->tm_mday, &ld)) {
        char lunar[80];
        snprintf(lunar, sizeof(lunar), "农历%s%s%s", ld.is_leap ? "闰" : "",
                 lunar_month_str(ld.month), lunar_day_str(ld.day));
        centered(fb,324,lunar,48);
    } else centered(fb, 328, "联网后自动校准时间", 32);
    if (now && !trusted) centered(fb,374,"系统时间，等待网络校准",20);
    char weather[128] = "", term[64];
    next_term(now, term, sizeof(term));
    if (show_weather) {
        if (wx && wx->valid)
            snprintf(weather, sizeof(weather), "%s %d°C",
                     weather_text_localized(wx->now.icon, wx->now.text), wx->now.temp);
        else snprintf(weather, sizeof(weather), "%s", "天气暂无数据");
    }
    fb_hline(fb,16,400,768,COLOR_BLACK);
    fb_hline(fb,16,401,768,COLOR_BLACK);
    if(show_weather&&wx&&wx->valid) {
        weather_layout_icon426(fb,24,414,64,wx->now.icon);
        ui426_text(fb,100,420,weather,36,308,COLOR_BLACK);
    } else ui426_text(fb,28,420,weather,36,376,COLOR_BLACK);
    int tw=ui426_font_width(term,36);if(tw>352)tw=352;
    ui426_text(fb,776-tw,420,term,36,tw,COLOR_BLACK);
    (void)city;
}

static int utf8_length(const unsigned char *p)
{
    int n = *p < 0x80 ? 1 : ((*p & 0xe0) == 0xc0 ? 2 : ((*p & 0xf0) == 0xe0 ? 3 : ((*p & 0xf8) == 0xf0 ? 4 : 1)));
    for (int i = 1; i < n; i++) if (!p[i] || (p[i] & 0xc0) != 0x80) return 1;
    return n;
}

int ui426_draw_message(fb_t *fb, const msg_config_t *cfg, const struct tm *now)
{
    if (!ui426_is_target(fb) || !cfg) return 0;
    fb_clear(fb);
    char date[64]; date_line(now, date, sizeof(date));
    ui426_text(fb,28,20,"今日留言",40,360,COLOR_BLACK);
    int dw=now?ui426_font_width(date,28):0;
    if(dw)ui426_text(fb,776-dw,28,date,28,dw,COLOR_BLACK);
    fb_hline(fb,28,76,748,COLOR_BLACK);
    int px = 16 * ((int)cfg->font_size + 1);
    if (px < 24) px = 24;
    if (px > 96) px = 96;
    const int line_h = px + 12, max_lines = 272 / line_h;
    struct { const unsigned char *start; int bytes; } lines[10] = {0};
    int count = 0, width = 0, used = 0;
    const unsigned char *p = (const unsigned char *)cfg->text;
    lines[0].start = p;
    while (*p && count < max_lines) {
        if (*p == '\n') {
            p++; count++; used = width = 0;
            if (count < max_lines) lines[count].start = p;
            continue;
        }
        int n = utf8_length(p);
        char one[5] = {0}; memcpy(one, p, (size_t)n);
        int cw = ui426_font_width(one, px);
        if (width + cw > 660 && used) {
            count++; used = width = 0;
            if (count >= max_lines) break;
            lines[count].start = p;
        }
        if (used + n > MSG_MAX_LEN) break;
        used += n; lines[count].bytes = used; width += cw; p += n;
    }
    if (count < max_lines && used) count++;
    bool overflow = *p != 0;
    int start_y = 116 + (260 - count * line_h) / 2 + cfg->y_offset;
    if (start_y < 112) start_y = 112;
    int max_y = 400 - count * line_h;
    if (max_y < 112) max_y = 112;
    if (start_y > max_y) start_y = max_y;
    /* Decoration must never cover text when saved offsets move the content. */
    bool quote=count<=3&&px>=48;
    int first_w=count?ui426_font_width(cfg->text,px):0;
    int first_x=(cfg->align==MSG_ALIGN_CENTER?(800-first_w)/2:116)+cfg->x_offset;
    if(first_x<112)quote=false;
    if(quote)ui426_text(fb,32,114,"“",72,76,COLOR_BLACK);
    fb_color_t ink = fb_is_tone_ink(cfg->color) ? (fb_color_t)cfg->color : COLOR_BLACK;
    for (int i = 0; i < count; i++) {
        char line[MSG_MAX_LEN + 1];
        memcpy(line, lines[i].start, (size_t)lines[i].bytes);
        line[lines[i].bytes] = 0;
        int w = ui426_font_width(line, px);
        int x = (cfg->align == MSG_ALIGN_CENTER ? (800 - w) / 2 : 116) + cfg->x_offset;
        if (x < 24) x = 24;
        if (x + w > 776) x = 776 - w;
        if (x < 24) x = 24;
        ui426_font_draw(fb, x, start_y + i * line_h, line, px, 776 - x, ink);
    }
    if(quote && start_y+count*line_h<358)fb_fill_rect(fb,116,370,110,5,COLOR_BLACK);
    fb_hline(fb,28,420,748,COLOR_BLACK);
    ui426_text(fb,28,434,"MiaooAim",28,260,COLOR_BLACK);
    if(overflow)ui426_text(fb,448,440,"更多内容请在网页查看",24,328,COLOR_BLACK);
    return count;
}

void ui426_draw_photo_clock(fb_t *fb, const struct tm *now)
{
    if (!ui426_is_target(fb) || !now) return;
    char text[8]; snprintf(text, sizeof(text), "%02d:%02d", now->tm_hour, now->tm_min);
    int w = ui426_font_width(text, 32);
    fb_fill_rect(fb, 776 - w - 12, 20, w + 24, 56, COLOR_WHITE);
    fb_rect(fb, 776 - w - 12, 20, w + 24, 56, COLOR_BLACK);
    ui426_text(fb, 776 - w, 32, text, 32, w, COLOR_BLACK);
}
