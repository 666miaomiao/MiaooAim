#include "content_http.h"
#include "http_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_http_server.h"
#include "esp_log.h"

#include "cJSON.h"
#include "timetable.h"
#include "todo.h"
#include "countdown.h"
#include "calendar_display.h"
#include "almanac_scene.h"
#include "epd.h"
#include "button.h"
#include "display_mode.h"
#include "display_policy.h"
#include "display_service.h"
#include "power_mgr.h"
#include "time_sync.h"

__attribute__((unused)) static const char *TAG = "http_feat";

/* ── GET /timetable (HTML UI) ─────────────────────────────────────── */

esp_err_t feat_timetable_ui_get(httpd_req_t *req)
{
    return http_send_embedded_html(req, timetable_html_start, timetable_html_end);
}

/* ── GET /timetable.json / POST /timetable / POST /timetable_show ─────
 *  实现位于 timetable.c，此处提供 feat_* 入口供路由注册。 */

esp_err_t feat_timetable_json_get(httpd_req_t *req)
{
    return timetable_http_get_handler(req);
}

esp_err_t feat_timetable_post(httpd_req_t *req)
{
    return timetable_http_post_handler(req);
}

esp_err_t feat_timetable_show_post(httpd_req_t *req)
{
    return timetable_show_http_handler(req);
}

/* ── GET /todo (HTML UI) ──────────────────────────────────────────── */

esp_err_t feat_todo_ui_get(httpd_req_t *req)
{
    return http_send_embedded_html(req, todo_html_start, todo_html_end);
}

/* ── GET /todo.json / POST /todo / POST /todo_show ────────────────────
 *  实现位于 todo.c */

esp_err_t feat_todo_json_get(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    return todo_http_get_handler(req);
}

esp_err_t feat_todo_post(httpd_req_t *req)
{
    return todo_http_post_handler(req);
}

esp_err_t feat_todo_show_post(httpd_req_t *req)
{
    return todo_show_http_handler(req);
}

/* ── POST /calendar_show ──────────────────────────────────────────── */

static esp_err_t feat_calendar_show_worker(httpd_req_t *req)
{
    if (!http_require_epd_ready(req))
        return ESP_OK;
    if (!http_require_mode_available(req, DISPLAY_MODE_CALENDAR))
        return ESP_OK;

    int year = 0, month = 0, day = 0;
    if (req->content_len > 0) {
        char buf[128];
        if (http_read_request_body(req, buf, sizeof(buf), "请求体错误")) {
            cJSON *root = cJSON_Parse(buf);
            if (root) {
                cJSON *jy = cJSON_GetObjectItem(root, "year");
                cJSON *jm = cJSON_GetObjectItem(root, "month");
                cJSON *jd = cJSON_GetObjectItem(root, "day");
                if (jy && cJSON_IsNumber(jy)) year  = jy->valueint;
                if (jm && cJSON_IsNumber(jm)) month = jm->valueint;
                if (jd && cJSON_IsNumber(jd)) day = jd->valueint;
                cJSON_Delete(root);
            } else {
                httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Invalid JSON");
                return ESP_OK;
            }
        } else {
            return ESP_OK;
        }
    }

    display_request_token_t token = display_policy_begin_request(
        DISPLAY_MODE_CALENDAR, EPD_REFRESH_FULL);
    unsigned epoch = token.epoch;
    const char *source = NULL;
    esp_err_t err = calendar_display_render_date_epoch(year, month, day, epoch, &source);
    bool canceled = !display_policy_finish_request(&token, err, true);
    if (canceled) {
        err = ESP_ERR_INVALID_STATE;
    } else if (err == ESP_OK) {
        if (display_policy_epoch_is_current(epoch)) {
            button_set_current_mode(DISPLAY_MODE_CALENDAR);
            power_mgr_save_mode(DISPLAY_MODE_CALENDAR);
        } else {
            err = ESP_ERR_INVALID_STATE;
            canceled = true;
        }
    }
    char busy[192] = "", json[384];
    if (!canceled && err != ESP_OK) http_busy_result_json(busy, sizeof(busy), epoch);
    snprintf(json, sizeof(json), "{\"ok\":%s,\"canceled\":%s,\"error\":\"%s\",\"source\":\"%s\",\"epoch\":%lu%s}",
             err == ESP_OK ? "true" : "false",
             canceled ? "true" : "false", esp_err_to_name(err), source ? source : "",
             (unsigned long)epoch, busy);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

esp_err_t feat_calendar_show_post(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    return http_async_dispatch(req, feat_calendar_show_worker, HTTP_ASYNC_SLOW);
}

esp_err_t feat_calendar_config_get(httpd_req_t *req)
{
    if(!http_check_basic_auth(req))return ESP_OK;
    if (!http_require_service_available(req, APP_SERVICE_CALENDAR)) return ESP_OK;
    calendar_config_t cfg;calendar_display_get_config(&cfg);
    struct tm now={0};bool synced=time_sync_get_local_relaxed(&now);
    char body[448];
    snprintf(body,sizeof(body),"{\"style\":%u,\"show_lunar\":%s,\"show_terms\":%s,\"show_yiji\":%s,\"auto_refresh\":%s,\"today\":\"%04d-%02d-%02d\",\"width\":%d,\"height\":%d,\"native_almanac\":%s,\"scene_version\":1,\"native_426\":%s,\"style_count\":%u}",
        cfg.style,cfg.content.lunar?"true":"false",cfg.content.terms?"true":"false",
        cfg.content.yiji?"true":"false",cfg.auto_refresh?"true":"false",
        synced?now.tm_year+1900:0,synced?now.tm_mon+1:0,synced?now.tm_mday:0,epd_width(),epd_height(),epd_width()==400 && epd_height()==300?"true":"false",
        calendar_display_style_supported(CAL_STYLE_AGENDA)?"true":"false",
        calendar_display_style_supported(CAL_STYLE_AGENDA)?CAL_STYLE_COUNT:CAL_STYLE_AGENDA);
    httpd_resp_set_type(req,"application/json");
    return httpd_resp_sendstr(req,body);
}

esp_err_t feat_calendar_config_post(httpd_req_t *req)
{
    if(!http_check_basic_auth(req))return ESP_OK;
    if (!http_require_service_available(req, APP_SERVICE_CALENDAR)) return ESP_OK;
    char body[256];
    if(!http_read_request_body(req,body,sizeof(body),"Invalid body"))return ESP_OK;
    cJSON *root=cJSON_Parse(body);
    if(!cJSON_IsObject(root)) {cJSON_Delete(root);httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Invalid JSON");return ESP_OK;}
    calendar_config_t cfg;calendar_display_get_config(&cfg);
    cJSON *style=cJSON_GetObjectItemCaseSensitive(root,"style");
    bool valid=!style || (cJSON_IsNumber(style) && style->valuedouble==style->valueint && style->valueint>=0 && calendar_display_style_supported((unsigned)style->valueint));
    if(valid && style)cfg.style=style->valueint;
    const char *names[]={"show_lunar","show_terms","show_yiji","auto_refresh"};
    bool *values[]={&cfg.content.lunar,&cfg.content.terms,&cfg.content.yiji,&cfg.auto_refresh};
    for(unsigned i=0;i<4;i++) {
        cJSON *item=cJSON_GetObjectItemCaseSensitive(root,names[i]);
        if(item && !cJSON_IsBool(item))valid=false;
        if(item && cJSON_IsBool(item))*values[i]=cJSON_IsTrue(item);
    }
    cJSON_Delete(root);
    if(!valid){httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Invalid calendar config");return ESP_OK;}
    esp_err_t err=calendar_display_set_config(&cfg);
    if(err!=ESP_OK){httpd_resp_send_err(req,HTTPD_500_INTERNAL_SERVER_ERROR,"Config save failed");return ESP_OK;}
    httpd_resp_set_type(req,"application/json");
    return httpd_resp_sendstr(req,"{\"ok\":true}");
}

static bool calendar_query_int(httpd_req_t *req,const char *name,int *out)
{
    char query[192],value[16];
    if(httpd_req_get_url_query_len(req)>=sizeof(query) ||
       httpd_req_get_url_query_str(req,query,sizeof(query))!=ESP_OK)return false;
    esp_err_t err=httpd_query_key_value(query,name,value,sizeof(value));
    if(err==ESP_ERR_NOT_FOUND)return true;
    if(err!=ESP_OK || !value[0])return false;
    char *end;long n=strtol(value,&end,10);
    if(*end || n<0 || n>2100)return false;
    *out=(int)n;return true;
}

static esp_err_t calendar_bmp_chunk(const void *data,size_t size,void *context)
{
    return httpd_resp_send_chunk((httpd_req_t *)context,data,size);
}

esp_err_t feat_calendar_preview_get(httpd_req_t *req)
{
    if(!http_check_basic_auth(req))return ESP_OK;
    calendar_config_t cfg;calendar_display_get_config(&cfg);
    int y=0,m=0,d=0,style=cfg.style,lunar=cfg.content.lunar,terms=cfg.content.terms,yiji=cfg.content.yiji;
    if(!calendar_query_int(req,"year",&y) || !calendar_query_int(req,"month",&m) ||
       !calendar_query_int(req,"day",&d) || !calendar_query_int(req,"style",&style) ||
       !calendar_query_int(req,"lunar",&lunar) || !calendar_query_int(req,"terms",&terms) ||
       !calendar_query_int(req,"yiji",&yiji) || !almanac_valid_date(y,m,d) || !calendar_display_style_supported((unsigned)style) ||
       lunar>1 || terms>1 || yiji>1) {
        httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Invalid preview date or options");return ESP_OK;
    }
    cfg.style=style;cfg.content=(almanac_options_t){lunar,terms,yiji};
    uint32_t hold=power_mgr_operation_begin(60000);
    if(!hold){httpd_resp_set_status(req,"503 Service Unavailable");return httpd_resp_sendstr(req,"Device busy");}
    epd_panel_t panel=epd_get_panel();
    fb_t *fb=NULL;
    const char *source="local";
    esp_err_t err=calendar_display_preview(y,m,d,&cfg,&fb,&source);
    if(err==ESP_OK && panel!=epd_get_panel())err=ESP_ERR_INVALID_STATE;
    if(err==ESP_OK) {
        httpd_resp_set_type(req,"image/bmp");httpd_resp_set_hdr(req,"Cache-Control","no-store");
        httpd_resp_set_hdr(req,"X-Calendar-Source",source);
        err=almanac_write_bmp(fb,calendar_bmp_chunk,req);
        if(err==ESP_OK)err=httpd_resp_send_chunk(req,NULL,0);
    } else {
        httpd_resp_set_status(req,"503 Service Unavailable");
        httpd_resp_sendstr(req,err==ESP_ERR_NOT_FOUND?"缺少黄历资源，请更新配套 fontfs.bin":"预览失败，请检查日期、资源和内存");
    }
    fb_destroy(fb);power_mgr_operation_end(hold);
    return err==ESP_OK?ESP_OK:ESP_FAIL;
}

/* ── countdown ────────────────────────────────────────────────────── */

esp_err_t feat_calendar_scene_get(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    calendar_config_t cfg; calendar_display_get_config(&cfg);
    int y=0,m=0,d=0,style=cfg.style,lunar=cfg.content.lunar,terms=cfg.content.terms,yiji=cfg.content.yiji;
    if (!calendar_query_int(req,"year",&y) || !calendar_query_int(req,"month",&m) ||
        !calendar_query_int(req,"day",&d) || !calendar_query_int(req,"style",&style) ||
        !calendar_query_int(req,"lunar",&lunar) || !calendar_query_int(req,"terms",&terms) ||
        !calendar_query_int(req,"yiji",&yiji) || !almanac_valid_date(y,m,d) || lunar>1 || terms>1 || yiji>1) {
        httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Invalid scene date or options"); return ESP_OK;
    }
    if (style!=CAL_STYLE_ALMANAC || epd_width()!=400 || epd_height()!=300) {
        httpd_resp_set_status(req,"422 Unprocessable Entity"); return httpd_resp_sendstr(req,"Native scene requires 400x300 almanac");
    }
    uint32_t hold=power_mgr_operation_begin(60000);
    if (!hold) { httpd_resp_set_status(req,"503 Service Unavailable"); return httpd_resp_sendstr(req,"Device busy"); }
    epd_panel_t panel=epd_get_panel();
    almanac_scene_t *scene=calloc(1,sizeof(*scene));
    almanac_options_t opts={lunar,terms,yiji};
    esp_err_t err=scene ? almanac_scene_create(y,m,d,&opts,epd_has_red(),epd_has_yellow(),scene) : ESP_ERR_NO_MEM;
    if (panel!=epd_get_panel()) err=ESP_ERR_INVALID_STATE;
    if (err==ESP_OK) {
        httpd_resp_set_type(req,"application/json"); httpd_resp_set_hdr(req,"Cache-Control","no-store");
        httpd_resp_set_hdr(req,"X-Calendar-Source","local-native42");
        err=almanac_scene_write_json(scene,calendar_bmp_chunk,req);
        if(err==ESP_OK)err=httpd_resp_send_chunk(req,NULL,0);
    } else {
        httpd_resp_set_status(req,"503 Service Unavailable");
        httpd_resp_sendstr(req,"黄历资源不可用，请通过 USB 更新配套 fontfs.bin；实屏将回退本地月历");
    }
    free(scene); power_mgr_operation_end(hold);
    return err==ESP_OK?ESP_OK:ESP_FAIL;
}

esp_err_t feat_calendar_font_get(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    char metrics[8]={0};
    bool has_metrics=http_get_query_param(req,"metrics",metrics,sizeof(metrics));
    if (has_metrics && strcmp(metrics,"1")) {
        httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Invalid font resource"); return ESP_OK;
    }
    const char *path=has_metrics ? "/fontfs/fonts/almanac-metrics.json" : "/fontfs/fonts/almanac-preview.ttf";
    FILE *file=fopen(path,"rb");
    if (!file) {httpd_resp_send_err(req,HTTPD_404_NOT_FOUND,"Calendar font resource missing"); return ESP_OK;}
    if (fseek(file,0,SEEK_END)!=0) {fclose(file);return ESP_FAIL;}
    long size=ftell(file);
    if (size<=0 || size>256*1024 || fseek(file,0,SEEK_SET)!=0) {fclose(file);return ESP_FAIL;}
    uint32_t hold=power_mgr_operation_begin(60000);
    if (!hold) {fclose(file);httpd_resp_set_status(req,"503 Service Unavailable");return httpd_resp_sendstr(req,"Device busy");}
    httpd_resp_set_type(req,has_metrics?"application/json":"font/ttf");
    httpd_resp_set_hdr(req,"Cache-Control","no-store");
    char buffer[1024]; esp_err_t err=ESP_OK; size_t n;
    while ((n=fread(buffer,1,sizeof(buffer),file))>0) {
        err=httpd_resp_send_chunk(req,buffer,n);if(err!=ESP_OK)break;
    }
    if(ferror(file))err=ESP_FAIL;
    fclose(file);
    if(err==ESP_OK)err=httpd_resp_send_chunk(req,NULL,0);
    power_mgr_operation_end(hold);
    return err;
}

esp_err_t feat_countdown_ui_get(httpd_req_t *req)
{
    return http_send_embedded_html(req, countdown_html_start, countdown_html_end);
}

esp_err_t feat_countdown_config_get(httpd_req_t *req)
{ return content_http_get(req, CONTENT_COUNTDOWN); }

esp_err_t feat_countdown_config_post(httpd_req_t *req)
{ return content_http_post(req, CONTENT_COUNTDOWN); }

esp_err_t feat_countdown_show_post(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    if (!http_require_epd_ready(req)) return ESP_OK;
    if (!http_require_mode_available(req, DISPLAY_MODE_COUNTDOWN)) return ESP_OK;
    display_action_result_t action = display_service_show_mode(DISPLAY_MODE_COUNTDOWN);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, action.error == ESP_OK ? "{\"ok\":true}" : "{\"ok\":false}");
    return ESP_OK;
}
