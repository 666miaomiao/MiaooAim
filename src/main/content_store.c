#include "content_store.h"
#include "todo.h"
#include "countdown.h"
#include "nvs_utils.h"
#include "esp_random.h"
#include "time_sync.h"
#include "utf8_text.h"
#include <ctype.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CONTENT_VERSION 2u
typedef union { todo_config_t todo; countdown_config_t countdown; } content_config_t;
typedef struct {
    uint32_t version, domain, revision;
    content_config_t config;
    char ids[TODO_MAX_ITEMS][37];
    char operation[37], lease[37];
    uint8_t fingerprint[32];
    uint32_t operation_revision;
    char item_id[37], display_status[16], error_code[48];
} content_record_t;
_Static_assert(sizeof(content_record_t) <= 2048, "Content record exceeds the NVS budget");
static content_record_t s_records[CONTENT_DOMAIN_COUNT];
static bool s_valid[CONTENT_DOMAIN_COUNT];

/* A commit error can be ambiguous. Read back before claiming that nothing saved. */
static esp_err_t save_record(content_domain_t d, const content_record_t *next)
{
    nvs_handle_t h;
    esp_err_t err=nvs_open(content_domain_name(d),NVS_READWRITE,&h);
    if(err!=ESP_OK)return err; /* no write was attempted */
    err=nvs_set_blob(h,"content_v2",next,sizeof(*next));
    if(err==ESP_OK)err=nvs_commit(h);
    nvs_close(h);
    if(err==ESP_OK)return ESP_OK;
    content_record_t verified;
    esp_err_t read=nvs_record_load(content_domain_name(d),"content_v2",&verified,sizeof(verified));
    if(read==ESP_OK&&!memcmp(&verified,next,sizeof(verified)))return ESP_OK;
    if((read==ESP_OK&&s_valid[d]&&!memcmp(&verified,&s_records[d],sizeof(verified)))||
       (read==ESP_ERR_NVS_NOT_FOUND&&!s_valid[d]))return err;
    s_valid[d]=false;return CONTENT_ERR_STORAGE_UNCERTAIN;
}

const char *content_domain_name(content_domain_t d)
{ return d == CONTENT_TODO ? "todo" : d == CONTENT_COUNTDOWN ? "countdown" : ""; }
static bool item_id_valid(const char *s)
{
    if (!s || strlen(s) != 36) return false;
    for (int i = 0; i < 36; ++i) {
        bool separator = i == 8 || i == 13 || i == 18 || i == 23;
        if (separator ? s[i] != '-' : !isxdigit((unsigned char)s[i])) return false;
    }
    return true;
}
static bool domain_valid(content_domain_t d) { return d >= 0 && d < CONTENT_DOMAIN_COUNT; }
static unsigned count_of(const content_record_t *r)
{ return r->domain == CONTENT_TODO ? r->config.todo.count : r->config.countdown.count; }
static unsigned maximum(content_domain_t d) { return d == CONTENT_TODO ? TODO_MAX_ITEMS : COUNTDOWN_MAX_ITEMS; }
static const char *string(const cJSON *o, const char *key)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    return cJSON_IsString(v) && v->valuestring ? v->valuestring : "";
}
static bool integer(const cJSON *v, double min, double max)
{ return cJSON_IsNumber(v) && v->valuedouble >= min && v->valuedouble <= max && v->valuedouble == (uint32_t)v->valuedouble; }
static bool raw_bool(const bool *v) { return *(const unsigned char *)v <= 1; }
static bool stored_title_valid(const char *v)
{
    if (!utf8_text_fits(v, 48)) return false;
    for (const unsigned char *p = (const unsigned char *)v; *p; ++p) {
        if (*p < 32 || *p == 127) return false;
    }
    return true;
}
static bool title_valid(const char *v)
{
    if(!stored_title_valid(v))return false;
    for(const unsigned char *p=(const unsigned char*)v;*p;++p)if(*p!=' ')return true;
    return false;
}
static bool date_valid(unsigned y, unsigned m, unsigned day)
{
    static const unsigned lengths[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    if (!y || y > 9999 || !m || m > 12 || !day) return false;
    unsigned n = lengths[m - 1] + (m == 2 && (!(y % 400) || (!(y % 4) && y % 100)));
    return day <= n;
}
static bool config_valid(const content_record_t *r)
{
    if (!domain_valid((content_domain_t)r->domain) || count_of(r) > maximum(r->domain)) return false;
    if (r->domain == CONTENT_TODO) {
        const todo_config_t *c = &r->config.todo;
        if (!raw_bool(&c->enabled)) return false;
        for (unsigned i = 0; i < c->count; ++i)
            if (!stored_title_valid(c->items[i].text) || !raw_bool(&c->items[i].done) || c->items[i].priority > 2) return false;
    } else {
        const countdown_config_t *c = &r->config.countdown;
        if (!raw_bool(&c->enabled)) return false;
        for (unsigned i = 0; i < c->count; ++i)
            if (!stored_title_valid(c->items[i].title) || !raw_bool(&c->items[i].active) ||
                !date_valid(c->items[i].year, c->items[i].month, c->items[i].day)) return false;
    }
    return true;
}
static bool display_valid(const char *s)
{
    return !strcmp(s,"pending") || !strcmp(s,"not_requested") || !strcmp(s,"completed") ||
           !strcmp(s,"failed") || !strcmp(s,"unknown") || !strcmp(s,"canceled");
}
static bool record_valid(const content_record_t *r, content_domain_t d)
{
    if (r->version != CONTENT_VERSION || r->domain != (uint32_t)d || !r->revision || !config_valid(r)) return false;
    for (unsigned i = 0; i < count_of(r); ++i) {
        if (r->ids[i][36] || !item_id_valid(r->ids[i])) return false;
        for (unsigned j = 0; j < i; ++j) if (!strcmp(r->ids[i], r->ids[j])) return false;
    }
    if (r->operation[36] || r->lease[36] || r->item_id[36] || r->display_status[15] || r->error_code[47]) return false;
    if (r->operation[0] && (!item_id_valid(r->operation) || !item_id_valid(r->lease) ||
        !r->operation_revision || r->operation_revision > r->revision || !display_valid(r->display_status))) return false;
    return true;
}
static void uuid(char out[37])
{
    uint8_t b[16]; esp_fill_random(b, sizeof(b)); b[6] = (b[6] & 15) | 64; b[8] = (b[8] & 63) | 128;
    snprintf(out,37,"%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
        b[0],b[1],b[2],b[3],b[4],b[5],b[6],b[7],b[8],b[9],b[10],b[11],b[12],b[13],b[14],b[15]);
}
static esp_err_t legacy_load(content_domain_t d, content_config_t *c)
{
    const char *ns = content_domain_name(d);
    size_t size = d == CONTENT_TODO ? sizeof(c->todo) : sizeof(c->countdown);
    esp_err_t err = nvs_config_load(ns, c, size);
    if (err != ESP_ERR_NVS_NOT_FOUND) return err;
    nvs_handle_t h;
    err = nvs_open(ns, NVS_READONLY, &h);
    if (err == ESP_ERR_NVS_NOT_FOUND) return ESP_OK;
    if (err != ESP_OK) return err;
    if (d == CONTENT_TODO) {
        uint8_t enabled = 0;
        err = nvs_get_u8(h, "enabled", &enabled);
        if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
        if (err == ESP_OK && enabled > 1) err = ESP_ERR_INVALID_STATE;
        if (err == ESP_OK) {
            c->todo.enabled = enabled == 1;
            size_t length = 0;
            err = nvs_get_blob(h, "items", NULL, &length);
            if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
            else if (err == ESP_OK) {
                if (length > sizeof(c->todo.items) || length % sizeof(todo_item_t)) err = ESP_ERR_INVALID_SIZE;
                else {
                    err = nvs_get_blob(h, "items", c->todo.items, &length);
                    if (err == ESP_OK) c->todo.count = length / sizeof(todo_item_t);
                }
            }
        }
    } else {
        size_t length = sizeof(c->countdown);
        err = nvs_get_blob(h, "cfg", &c->countdown, &length);
        if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
        else if (err == ESP_OK && length != sizeof(c->countdown)) err = ESP_ERR_INVALID_SIZE;
    }
    nvs_close(h); return err;
}
esp_err_t content_store_init(content_domain_t d)
{
    if (!domain_valid(d)) return ESP_ERR_INVALID_ARG;
    esp_err_t err = nvs_config_lock(); if (err != ESP_OK) return err;
    if (s_valid[d]) { nvs_config_unlock(); return ESP_OK; }
    content_record_t next = {0};
    err = nvs_record_load(content_domain_name(d), "content_v2", &next, sizeof(next));
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        next.version = CONTENT_VERSION; next.domain = d; next.revision = 1;
        err = legacy_load(d, &next.config);
        if (err == ESP_OK && !config_valid(&next)) err = ESP_ERR_INVALID_STATE;
        if (err == ESP_OK) {
            for (unsigned i = 0; i < count_of(&next); ++i) uuid(next.ids[i]);
            err = record_valid(&next,d) ? save_record(d,&next) : ESP_ERR_INVALID_STATE;
        }
    }
    if (err == ESP_OK && !record_valid(&next, d)) err = ESP_ERR_INVALID_STATE;
    if (err == ESP_OK) { s_records[d] = next; s_valid[d] = true; }
    nvs_config_unlock(); return err;
}
esp_err_t content_store_config(content_domain_t d, void *out, size_t size)
{
    if (!domain_valid(d) || !out || size != (d == CONTENT_TODO ? sizeof(todo_config_t) : sizeof(countdown_config_t))) return ESP_ERR_INVALID_ARG;
    esp_err_t err = nvs_config_lock(); if (err != ESP_OK) return err;
    if (!s_valid[d]) err = ESP_ERR_INVALID_STATE;
    else memcpy(out, &s_records[d].config, size);
    nvs_config_unlock(); return err;
}
static int civil_day(int y, unsigned m, unsigned d)
{
    y -= m <= 2; int era = (y >= 0 ? y : y - 399) / 400;
    unsigned yy = (unsigned)(y - era * 400), mm = m > 2 ? m - 3 : m + 9;
    return era * 146097 + (int)(yy * 365 + yy / 4 - yy / 100 + (153 * mm + 2) / 5 + d - 1);
}
static cJSON *snapshot(const content_record_t *r)
{
    cJSON *out = cJSON_CreateObject(), *items = NULL;
    if (!out || !cJSON_AddNumberToObject(out,"revision",r->revision) ||
        !cJSON_AddBoolToObject(out,"enabled",r->domain == CONTENT_TODO ? r->config.todo.enabled : r->config.countdown.enabled) ||
        !(items = cJSON_AddArrayToObject(out,"items"))) goto fail;
    struct tm now = {0}; bool trusted = time_sync_time_trusted() && time_sync_get_local_relaxed(&now);
    if (r->domain == CONTENT_COUNTDOWN) {
        char date[16];
        trusted = trusted && now.tm_year >= -1899 && now.tm_year <= 8099 &&
            date_valid((unsigned)(now.tm_year+1900),(unsigned)(now.tm_mon+1),(unsigned)now.tm_mday);
        if (!strftime(date,sizeof(date),"%Y-%m-%d",&now)) trusted = false;
        if (!cJSON_AddBoolToObject(out,"time_synced",trusted) ||
            !(trusted ? cJSON_AddStringToObject(out,"device_date",date) : cJSON_AddNullToObject(out,"device_date"))) goto fail;
    }
    for (unsigned i = 0; i < count_of(r); ++i) {
        cJSON *item = cJSON_CreateObject();
        if (!item || !cJSON_AddItemToArray(items,item)) { cJSON_Delete(item); goto fail; }
        if (!cJSON_AddStringToObject(item,"id",r->ids[i])) goto fail;
        if (r->domain == CONTENT_TODO) {
            const todo_item_t *v = &r->config.todo.items[i];
            if (!cJSON_AddStringToObject(item,"text",v->text) || !cJSON_AddBoolToObject(item,"done",v->done) ||
                !cJSON_AddNumberToObject(item,"priority",v->priority)) goto fail;
        } else {
            const countdown_item_t *v = &r->config.countdown.items[i];
            if (!cJSON_AddStringToObject(item,"title",v->title) || !cJSON_AddNumberToObject(item,"year",v->year) ||
                !cJSON_AddNumberToObject(item,"month",v->month) || !cJSON_AddNumberToObject(item,"day",v->day) ||
                !cJSON_AddBoolToObject(item,"active",v->active) ||
                !(trusted ? cJSON_AddNumberToObject(item,"days_remaining",civil_day(v->year,v->month,v->day)-civil_day(now.tm_year+1900,now.tm_mon+1,now.tm_mday)) : cJSON_AddNullToObject(item,"days_remaining"))) goto fail;
        }
    }
    return out;
fail: cJSON_Delete(out); return NULL;
}
esp_err_t content_store_snapshot(content_domain_t d, cJSON **out)
{
    if (!out || !domain_valid(d)) return ESP_ERR_INVALID_ARG;
    *out = NULL; esp_err_t err = nvs_config_lock(); if (err != ESP_OK) return err;
    if (!s_valid[d]) err = ESP_ERR_INVALID_STATE;
    else if (!(*out = snapshot(&s_records[d]))) err = ESP_ERR_NO_MEM;
    nvs_config_unlock(); return err;
}
static bool keys(const cJSON *o, const char *const *allowed, size_t n)
{
    if (!cJSON_IsObject(o)) return false;
    for (const cJSON *v = o->child; v; v = v->next) {
        if (!v->string) return false;
        bool found = false;
        for (size_t i = 0; i < n; ++i) if (!strcmp(v->string,allowed[i])) found = true;
        if (!found) return false;
        for (const cJSON *p = o->child; p != v; p = p->next) if (!strcmp(p->string,v->string)) return false;
    }
    return true;
}
static bool patch_item(content_record_t *r, unsigned i, const cJSON *p, bool complete, bool web, bool legacy_empty)
{
    static const char *const todo_keys[] = {"text","done","priority","id"};
    static const char *const countdown_keys[] = {"title","year","month","day","active","id"};
    const char *const *allowed = r->domain == CONTENT_TODO ? todo_keys : countdown_keys;
    size_t n = r->domain == CONTENT_TODO ? 4 : 6;
    if (!keys(p,allowed,n - (web ? 0 : 1)) || !p->child) return false;
    const cJSON *v;
    if (r->domain == CONTENT_TODO) {
        todo_item_t *item = &r->config.todo.items[i];
        v = cJSON_GetObjectItemCaseSensitive(p,"text");
        if (v && (!cJSON_IsString(v) || !(legacy_empty?stored_title_valid(v->valuestring):title_valid(v->valuestring)))) return false;
        if (complete && !v) return false;
        if (v) strcpy(item->text,v->valuestring);
        v = cJSON_GetObjectItemCaseSensitive(p,"done");
        if (complete && web && !v) return false;
        if (v && !cJSON_IsBool(v)) return false;
        if (v) item->done = cJSON_IsTrue(v);
        v = cJSON_GetObjectItemCaseSensitive(p,"priority");
        if (complete && web && !v) return false;
        if (v && !integer(v,0,2)) return false;
        if (v) item->priority = v->valueint;
    } else {
        countdown_item_t *item = &r->config.countdown.items[i];
        v = cJSON_GetObjectItemCaseSensitive(p,"title");
        if (v && (!cJSON_IsString(v) || !(legacy_empty?stored_title_valid(v->valuestring):title_valid(v->valuestring)))) return false;
        if (complete && !v) return false;
        if (v) strcpy(item->title,v->valuestring);
        const cJSON *y = cJSON_GetObjectItemCaseSensitive(p,"year"), *m = cJSON_GetObjectItemCaseSensitive(p,"month"), *day = cJSON_GetObjectItemCaseSensitive(p,"day");
        if ((y || m || day || complete) && (!integer(y,1,9999) || !integer(m,1,12) || !integer(day,1,31))) return false;
        if (y) { item->year=y->valueint; item->month=m->valueint; item->day=day->valueint; }
        v = cJSON_GetObjectItemCaseSensitive(p,"active");
        if (complete && web && !v) return false;
        if (v && !cJSON_IsBool(v)) return false;
        if (v) item->active = cJSON_IsTrue(v);
    }
    return true;
}
static esp_err_t check_revision(const content_record_t *r, const cJSON *v, const char **code)
{
    if (!v) { *code="revision_required"; return CONTENT_ERR_REVISION_REQUIRED; }
    if (!integer(v,1,UINT32_MAX)) { *code="invalid_revision"; return ESP_ERR_INVALID_ARG; }
    if ((uint32_t)v->valuedouble != r->revision) { *code="revision_conflict"; return CONTENT_ERR_CONFLICT; }
    if (r->revision == UINT32_MAX) { *code="revision_exhausted"; return ESP_ERR_INVALID_STATE; }
    return ESP_OK;
}
esp_err_t content_store_replace(content_domain_t d, const cJSON *input, cJSON **out, const char **code)
{
    if (!domain_valid(d) || !out || !code) return ESP_ERR_INVALID_ARG;
    *out=NULL; *code="invalid_content";
    static const char *const allowed[]={"revision","enabled","items","count"};
    if (!keys(input,allowed,4)) return ESP_ERR_INVALID_ARG;
    esp_err_t err=nvs_config_lock(); if(err!=ESP_OK) return err;
    if (!s_valid[d]) { *code="storage_unavailable"; err=ESP_ERR_INVALID_STATE; goto done; }
    err=check_revision(&s_records[d],cJSON_GetObjectItemCaseSensitive(input,"revision"),code); if(err!=ESP_OK) goto done;
    const cJSON *items=cJSON_GetObjectItemCaseSensitive(input,"items"), *enabled=cJSON_GetObjectItemCaseSensitive(input,"enabled");
    if (!cJSON_IsArray(items) || !cJSON_IsBool(enabled) || cJSON_GetArraySize(items)>(int)maximum(d)) { err=ESP_ERR_INVALID_ARG; goto done; }
    content_record_t next=s_records[d]; memset(&next.config,0,sizeof(next.config)); memset(next.ids,0,sizeof(next.ids));
    unsigned count=cJSON_GetArraySize(items);
    if(d==CONTENT_TODO){next.config.todo.enabled=cJSON_IsTrue(enabled);next.config.todo.count=count;}
    else{next.config.countdown.enabled=cJSON_IsTrue(enabled);next.config.countdown.count=count;}
    for(unsigned i=0;i<count;++i){
        const cJSON *item=cJSON_GetArrayItem(items,i); const char *id=string(item,"id");
        bool legacy_empty=false;
        for(unsigned j=0;j<count_of(&s_records[d]);++j)if(!strcmp(s_records[d].ids[j],id)){
            const char *old=d==CONTENT_TODO?s_records[d].config.todo.items[j].text:s_records[d].config.countdown.items[j].title;
            legacy_empty=!title_valid(old)&&!strcmp(old,string(item,d==CONTENT_TODO?"text":"title"));
        }
        if(!item_id_valid(id) || !patch_item(&next,i,item,true,true,legacy_empty)){err=ESP_ERR_INVALID_ARG;goto done;}
        strcpy(next.ids[i],id);
        for(unsigned j=0;j<i;++j)if(!strcmp(next.ids[j],id)){err=ESP_ERR_INVALID_ARG;goto done;}
    }
    ++next.revision;
    if(!record_valid(&next,d)){err=ESP_ERR_INVALID_ARG;goto done;}
    *out=snapshot(&next);
    if(!*out || !cJSON_AddBoolToObject(*out,"ok",true)){cJSON_Delete(*out);*out=NULL;err=ESP_ERR_NO_MEM;goto done;}
    err=save_record(d,&next);
    if(err==ESP_OK)s_records[d]=next;
    else{*code=err==CONTENT_ERR_STORAGE_UNCERTAIN?"storage_write_uncertain":"storage_write_failed";cJSON_Delete(*out);*out=NULL;}
done: nvs_config_unlock(); return err;
}
