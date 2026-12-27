#include "gallery_store.h"
#include "epd.h"
#include "image_png_decode.h"
#include "nvs.h"
#include "nvs_utils.h"
#include "spiffs_mount.h"
#include "esp_spiffs.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "mbedtls/sha256.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utime.h>

#ifndef GALLERY_STORE_DIR
#define GALLERY_STORE_DIR "/spiffs/images"
#endif

/* Read-only compatibility with the on-device v1 image journal. */
#define LEGACY_PNG_LIMIT (1024u * 1024u)
typedef struct {
    uint32_t save_seq;
    char task_id[37], source_id[37], lease[37], sha256[65];
    size_t png_bytes;
    int panel, width, height;
    char profile[64];
} legacy_image_t;

enum { OP_PREPARED=1, OP_SAVED, OP_FAILED, OP_DELETE_PENDING, OP_DELETED };
typedef struct {
    uint32_t version, stage, save_seq, png_bytes;
    int32_t panel, width, height;
    char task_id[37], source_id[37], lease[37], sha256[65];
    char profile[64], filename[64], error_code[40];
} gallery_op_t;

static SemaphoreHandle_t s_store_mutex;
static gallery_op_t s_op;
static bool s_loaded;
static uint32_t s_ticket_counter, s_upload_ticket;
static time_t s_latest_publication;
static bool s_publication_scanned;

static bool terminated(const char *text, size_t size) { return memchr(text,0,size)!=NULL; }
static bool uuid_valid(const char *text)
{
    if (!text || strlen(text)!=36) return false;
    for (unsigned i=0;i<36;i++) {
        if (i==8 || i==13 || i==18 || i==23) { if(text[i]!='-')return false; }
        else if(!isxdigit((unsigned char)text[i]))return false;
    }
    return true;
}
static bool hash_valid(const char *text)
{
    if(!text || strlen(text)!=64)return false;
    for(unsigned i=0;i<64;i++)if(!isxdigit((unsigned char)text[i]))return false;
    return true;
}
bool gallery_store_is_published_name(const char *name)
{
    if(!name || !*name || name[0]=='.')return false;
    size_t length=strlen(name);
    if(length>60)return false;
    for(const unsigned char *p=(const unsigned char *)name;*p;p++)
        if(!((*p>='a'&&*p<='z')||(*p>='A'&&*p<='Z')||(*p>='0'&&*p<='9')||*p=='.'||*p=='_'||*p=='-'))return false;
    return length<4 || (strcasecmp(name+length-4,".tmp") && strcasecmp(name+length-4,".bak"));
}
static bool request_valid(const legacy_image_t *r)
{
    return r && r->save_seq && terminated(r->task_id,sizeof(r->task_id)) && uuid_valid(r->task_id) &&
        terminated(r->source_id,sizeof(r->source_id)) && uuid_valid(r->source_id) &&
        terminated(r->lease,sizeof(r->lease)) && uuid_valid(r->lease) &&
        terminated(r->sha256,sizeof(r->sha256)) && hash_valid(r->sha256) &&
        terminated(r->profile,sizeof(r->profile)) && r->profile[0] &&
        r->png_bytes>0 && r->png_bytes<=LEGACY_PNG_LIMIT && r->panel>=0 &&
        r->width>0 && r->height>0 && (uint64_t)r->width*r->height<=IMAGE_PNG_MAX_PIXELS;
}
static void operation_request(const gallery_op_t *op, legacy_image_t *r)
{
    memset(r,0,sizeof(*r));r->save_seq=op->save_seq;r->png_bytes=op->png_bytes;
    r->panel=op->panel;r->width=op->width;r->height=op->height;
    memcpy(r->task_id,op->task_id,sizeof(r->task_id));memcpy(r->source_id,op->source_id,sizeof(r->source_id));
    memcpy(r->lease,op->lease,sizeof(r->lease));memcpy(r->sha256,op->sha256,sizeof(r->sha256));
    memcpy(r->profile,op->profile,sizeof(r->profile));
}
static void legacy_filename(char *out, size_t capacity, const legacy_image_t *r)
{
    snprintf(out,capacity,"ai_%08lx.png",(unsigned long)r->save_seq);
}
static bool operation_valid(const gallery_op_t *op)
{
    if(op->version!=1 || op->stage<OP_PREPARED || op->stage>OP_DELETED ||
       !terminated(op->filename,sizeof(op->filename)) || !terminated(op->error_code,sizeof(op->error_code)))return false;
    legacy_image_t r;operation_request(op,&r);
    if(!request_valid(&r))return false;
    char expected[64];legacy_filename(expected,sizeof(expected),&r);
    bool code_valid=false;
    if(op->stage==OP_PREPARED||op->stage==OP_SAVED)code_valid=!op->error_code[0];
    else if(op->stage==OP_DELETE_PENDING||op->stage==OP_DELETED)code_valid=!strcmp(op->error_code,"image_deleted");
    else {
        const char *codes[]={"image_integrity","save_interrupted","profile_changed","storage_error","gallery_full",
            "storage_full","memory_unavailable","invalid_image","name_conflict"};
        for(unsigned i=0;i<sizeof(codes)/sizeof(codes[0]);i++)if(!strcmp(op->error_code,codes[i]))code_valid=true;
    }
    char legacy[64];snprintf(legacy,sizeof(legacy),"ai_%08lx_%s.png",(unsigned long)r.save_seq,r.task_id);
    return code_valid && (!strcmp(expected,op->filename)||!strcmp(legacy,op->filename)) && gallery_store_is_published_name(op->filename);
}
static esp_err_t lock_store_for(TickType_t wait)
{
    if(!s_store_mutex || !spiffs_mount_is_mounted())return ESP_ERR_INVALID_STATE;
    return xSemaphoreTake(s_store_mutex,wait)==pdTRUE?ESP_OK:ESP_ERR_TIMEOUT;
}
static esp_err_t lock_store(void) { return lock_store_for(pdMS_TO_TICKS(100)); }
static void unlock_store(void) { xSemaphoreGive(s_store_mutex); }
/* Lock order: gallery -> NVS. Never acquire display/raw locks from here. */
static esp_err_t load_operation(void)
{
    gallery_op_t next={0};nvs_handle_t nvs;
    esp_err_t err=nvs_config_lock();if(err!=ESP_OK)return err;
    err=nvs_open("gallery",NVS_READONLY,&nvs);
    if(err==ESP_OK) {
        size_t size=sizeof(next);err=nvs_get_blob(nvs,"operation_v1",&next,&size);nvs_close(nvs);
        if(err==ESP_OK && (size!=sizeof(next)||!operation_valid(&next)))err=ESP_ERR_INVALID_STATE;
    }
    nvs_config_unlock();
    if(err==ESP_ERR_NVS_NOT_FOUND){memset(&next,0,sizeof(next));err=ESP_OK;}
    if(err==ESP_OK){s_op=next;s_loaded=true;}else s_loaded=false;
    return err;
}
static esp_err_t persist_operation(const gallery_op_t *next)
{
    if(!operation_valid(next))return ESP_ERR_INVALID_ARG;
    nvs_handle_t nvs;esp_err_t err=nvs_config_lock();if(err!=ESP_OK)return err;
    err=nvs_open("gallery",NVS_READWRITE,&nvs);
    if(err==ESP_OK){err=nvs_set_blob(nvs,"operation_v1",next,sizeof(*next));if(err==ESP_OK)err=nvs_commit(nvs);nvs_close(nvs);}
    nvs_config_unlock();
    if(err==ESP_OK)s_op=*next;
    else s_loaded=false; /* Re-read durable truth before the next operation. */
    return err;
}
static void paths(const char *name, char *final, char *temporary)
{
    if(final)snprintf(final,160,"%s/%s",GALLERY_STORE_DIR,name);
    if(temporary)snprintf(temporary,168,"%s/%s.tmp",GALLERY_STORE_DIR,name);
}
/* Legacy companion files are not gallery images. */
static esp_err_t origin_marker(const char *name, bool *present, bool create)
{
    char path[168];snprintf(path,sizeof(path),"%s/.%s",GALLERY_STORE_DIR,name);
    struct stat st;
    if(present || create){
        if(stat(path,&st)==0){
            if(!S_ISREG(st.st_mode))return ESP_FAIL;
            if(present)*present=true;
            return ESP_OK;
        }
        if(errno!=ENOENT)return ESP_FAIL;
        if(present)*present=false;
        if(!create)return ESP_OK;
        FILE *f=fopen(path,"wb");
        return f && fclose(f)==0 ? ESP_OK : ESP_FAIL;
    }
    return unlink(path)==0 || errno==ENOENT ? ESP_OK : ESP_FAIL;
}
/* SPIFFS stores a 32-bit seconds field. An erased metadata field reads as
 * all ones. Legacy files with no usable timestamp sort behind dated files. */
static time_t publication_time(time_t stamp)
{
    return stamp > 0 && (uint64_t)stamp < UINT32_MAX ? stamp : 0;
}

static esp_err_t gallery_io_error(const char *stage, const char *path, int error, const char **code)
{
    ESP_LOGE("gallery", "Gallery I/O failed: stage=%s path=%s errno=%d", stage, path, error);
    if (code && error == ENOSPC) *code = "storage_full";
    return ESP_FAIL;
}

static esp_err_t scan_images(gallery_list_entry_t **items, size_t *count)
{
    DIR *dir = opendir(GALLERY_STORE_DIR);
    if (!dir) return gallery_io_error("opendir", GALLERY_STORE_DIR, errno, NULL);
    size_t capacity = 0, used = 0;
    time_t latest = s_latest_publication;
    esp_err_t err = ESP_OK;
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) {
            if (errno) err = gallery_io_error("readdir", GALLERY_STORE_DIR, errno, NULL);
            break;
        }
        const char *name = entry->d_name;
        if (!gallery_store_is_published_name(name)) continue;
        char path[160];
        struct stat st;
        paths(name, path, NULL);
        if (stat(path, &st)) { err = gallery_io_error("scan/stat", path, errno, NULL); break; }
        if (!S_ISREG(st.st_mode)) continue;
        time_t stamp = publication_time(st.st_mtime);
        if (stamp > latest) latest = stamp;
        if (items) {
            if (used == capacity) {
                if (capacity > SIZE_MAX / sizeof(**items) / 2) { err = ESP_ERR_NO_MEM; break; }
                size_t next_capacity = capacity ? 2 * capacity : 16;
                gallery_list_entry_t *next = realloc(*items, next_capacity * sizeof(**items));
                if (!next) { err = ESP_ERR_NO_MEM; break; }
                *items = next;
                capacity = next_capacity;
            }
            gallery_list_entry_t *item = &(*items)[used];
            memcpy(item->name, name, strlen(name) + 1);
            item->bytes = (size_t)st.st_size;
            item->stored_at = stamp;
        }
        used++;
    }
    closedir(dir);
    if (err != ESP_OK) {
        if (items) { free(*items); *items = NULL; }
        return err;
    }
    *count = used;
    s_latest_publication = latest;
    s_publication_scanned = true;
    return ESP_OK;
}

static esp_err_t publish_image(const char *temporary, const char *final, const char **code)
{
    if (!s_publication_scanned) {
        size_t count;
        esp_err_t err = scan_images(NULL, &count);
        if (err != ESP_OK) {
            ESP_LOGE("gallery", "Publication failed: stage=scan result=0x%x", (unsigned)err);
            return err;
        }
    }
    /* Order by successful publication even if SNTP has not run, the clock
     * moved backwards, or several uploads finish in the same second. The
     * SPIFFS rename preserves metadata; publish bytes and stamp together. */
    if ((uint64_t)s_latest_publication >= UINT32_MAX - 1u) return ESP_ERR_INVALID_STATE;
    time_t stamp = publication_time(time(NULL));
    if (stamp <= s_latest_publication) stamp = s_latest_publication + 1;
    struct utimbuf times = { .actime = stamp, .modtime = stamp };
    if (utime(temporary, &times)) return gallery_io_error("utime", temporary, errno, code);
    if (rename(temporary, final)) return gallery_io_error("rename", final, errno, code);
    s_latest_publication = stamp;
    return ESP_OK;
}

static int newest_first(const void *a, const void *b)
{
    const gallery_list_entry_t *left = a, *right = b;
    if (left->stored_at != right->stored_at) return left->stored_at > right->stored_at ? -1 : 1;
    return strcmp(left->name, right->name);
}
static esp_err_t check_space(size_t bytes)
{
    size_t total=0,used=0;
    esp_err_t err=esp_spiffs_info("spiffs",&total,&used);
    if(err!=ESP_OK || !total || used>total)return ESP_FAIL;
    return (uint64_t)bytes+16384<=total-used?ESP_OK:ESP_ERR_NO_MEM;
}
static bool pixel_allowed(const uint8_t *p, const epd_image_profile_t *profile, bool photo_gray16)
{
    if(p[3]!=255)return false;
    if(photo_gray16)return p[0]==p[1] && p[0]==p[2] && p[0]%17==0;
    if((p[0]==0&&p[1]==0&&p[2]==0)||(p[0]==255&&p[1]==255&&p[2]==255))return true;
    const bool e6=profile->color_type&&!strcmp(profile->color_type,"e6");
    const bool e7=profile->color_type&&!strcmp(profile->color_type,"e7");
    static const uint8_t normal[][3]={{192,57,43},{210,165,24}};
    static const uint8_t six[][3]={{196,36,28},{255,232,0},{20,80,185},{40,150,90}};
    static const uint8_t seven[][3]={{255,0,0},{255,255,0},{0,0,255},{0,255,0},{255,128,0}};
    if(e6||e7) {
        const uint8_t (*palette)[3]=e7?seven:six;unsigned size=e7?5:4;
        for(unsigned i=0;i<size;i++)if(!memcmp(p,palette[i],3))return true;
        return false;
    }
    return (profile->has_red&&!memcmp(p,normal[0],3)) || (profile->has_yellow&&!memcmp(p,normal[1],3));
}
static esp_err_t validate_png(const legacy_image_t *r, const uint8_t *png, size_t length)
{
    static const uint8_t signature[]={137,80,78,71,13,10,26,10};
    if(!png || length!=r->png_bytes || length<33 || memcmp(png,signature,8) || png[25]!=3)return ESP_ERR_INVALID_ARG;
    epd_image_profile_t profile;
    if(!epd_panel_image_profile((epd_panel_t)r->panel,&profile)||profile.width!=r->width||profile.height!=r->height||strcmp(profile.id,r->profile))return ESP_ERR_INVALID_ARG;
    uint8_t hash[32];char hex[65];
    if(mbedtls_sha256(png,length,hash,0))return ESP_FAIL;
    for(unsigned i=0;i<32;i++)snprintf(hex+i*2,3,"%02x",hash[i]);
    if(strcasecmp(hex,r->sha256))return ESP_ERR_INVALID_ARG;
    image_png_source_t source={.data=png,.length=length};image_png_output_t output={0};
    esp_err_t err=image_png_probe(&source,&output);
    if(err!=ESP_OK||output.width!=(unsigned)r->width||output.height!=(unsigned)r->height)return ESP_ERR_INVALID_ARG;
    epd_panel_t panel=(epd_panel_t)r->panel;
    bool bwr_photo=output.photo_profile==IMAGE_PNG_PHOTO_BWR_V1 || output.photo_profile==IMAGE_PNG_PHOTO_BWR_V2;
    bool hink_photo=output.photo_profile==IMAGE_PNG_PHOTO_HINK_GRAY_V2 || output.photo_profile==IMAGE_PNG_PHOTO_HINK_PORTRAIT;
    bool jd37_photo=output.photo_profile==IMAGE_PNG_PHOTO_JD37_TONE16;
    if (jd37_photo && !epd_supports_jd37_tone16(panel)) return ESP_ERR_INVALID_ARG;
    if ((bwr_photo && !epd_supports_bwr42_trial(panel)) || (hink_photo && panel!=EPD_PANEL_HINK_E0583A51_BW))
        return ESP_ERR_INVALID_ARG;
    image_decode_stats_t stats={0};
    err=image_png_decode(&source,false,(unsigned)r->width,(unsigned)r->height,NULL,NULL,&output,&stats);
    if(err==ESP_OK && !output.rgba)err=ESP_FAIL;
    bool photo_gray16 = hink_photo || epd_panel_supports_photo_gray16(panel);
    if(err==ESP_OK)for(size_t i=0;i<(size_t)r->width*r->height;i++) {
        const uint8_t *pixel=output.rgba+i*4;
        bool allowed=jd37_photo ? image_png_jd37_tone16_code(pixel)>=0 :
                     bwr_photo ? image_png_bwr_photo_code(pixel)>=0 : pixel_allowed(pixel,&profile,photo_gray16);
        if(!allowed){err=ESP_ERR_INVALID_ARG;break;}
    }
    free(output.rgba);return err;
}
static esp_err_t verify_file(const gallery_op_t *op, const char *path, bool *exists)
{
    struct stat st;*exists=false;
    if(stat(path,&st))return errno==ENOENT?ESP_OK:ESP_FAIL;
    *exists=true;
    if(!S_ISREG(st.st_mode)||st.st_size!=(long)op->png_bytes)return ESP_ERR_INVALID_SIZE;
    uint8_t *data=heap_caps_malloc(op->png_bytes,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if (!data) {
        data = malloc(op->png_bytes);
    }
    if (!data) {
        return ESP_ERR_NO_MEM;
    }
    FILE *file=fopen(path,"rb");esp_err_t err=ESP_FAIL;
    if(file){bool read=fread(data,1,op->png_bytes,file)==op->png_bytes;bool closed=fclose(file)==0;
        if(read&&closed){legacy_image_t r;operation_request(op,&r);err=validate_png(&r,data,op->png_bytes);}}
    free(data);return err;
}
static esp_err_t cleanup_temporary(const char *path)
{
    struct stat st;
    if(stat(path,&st))return errno==ENOENT?ESP_OK:ESP_FAIL;
    if(!S_ISREG(st.st_mode))return ESP_FAIL;
    return unlink(path)?ESP_FAIL:ESP_OK;
}
static esp_err_t recover_operation(bool supersede)
{
    if(!s_loaded){esp_err_t err=load_operation();if(err!=ESP_OK)return err;}
    if(!s_op.version)return ESP_OK;
    gallery_op_t next=s_op;
    char final[160],temporary[168];paths(s_op.filename,final,temporary);
    if(s_op.stage==OP_DELETE_PENDING) {
        if(unlink(final) && errno!=ENOENT)return ESP_FAIL;
        if(origin_marker(s_op.filename,NULL,false)!=ESP_OK)return ESP_FAIL;
        next.stage=OP_DELETED;snprintf(next.error_code,sizeof(next.error_code),"image_deleted");
        return persist_operation(&next);
    }
    if(s_op.stage!=OP_PREPARED)return cleanup_temporary(temporary);
    bool exists=false;esp_err_t err=verify_file(&s_op,final,&exists);
    if(err!=ESP_OK) {
        if(err==ESP_ERR_INVALID_ARG||err==ESP_ERR_INVALID_SIZE){next.stage=OP_FAILED;snprintf(next.error_code,sizeof(next.error_code),"image_integrity");return persist_operation(&next);}
        return err;
    }
    if(exists){
        if(origin_marker(s_op.filename,NULL,true)!=ESP_OK)return ESP_FAIL;
        next.stage=OP_SAVED;next.error_code[0]=0;return persist_operation(&next);
    }
    if(supersede) {
        if(cleanup_temporary(temporary)!=ESP_OK)return ESP_FAIL;
        next.stage=OP_FAILED;snprintf(next.error_code,sizeof(next.error_code),"save_interrupted");
        return persist_operation(&next);
    }
    return ESP_OK;
}
esp_err_t gallery_store_init(void)
{
    /* Startup/mount retry serializes initialization before handlers are served. */
    if(!s_store_mutex)s_store_mutex=xSemaphoreCreateMutex();
    if(!s_store_mutex)return ESP_ERR_NO_MEM;
    esp_err_t err=lock_store();if(err!=ESP_OK)return err;
    s_publication_scanned = false;
    s_latest_publication = 0;
    err=load_operation();
    if(err==ESP_OK)err=recover_operation(false);
    if(err==ESP_OK && s_op.stage==OP_SAVED){
        bool marked=false;
        err=origin_marker(s_op.filename,&marked,false);
        if(err==ESP_OK && !marked){
            /* Only the last legacy operation has a verifiable signature. */
            char final[160];bool exists=false;paths(s_op.filename,final,NULL);
            esp_err_t verified=verify_file(&s_op,final,&exists);
            if(verified==ESP_OK && exists)err=origin_marker(s_op.filename,NULL,true);
        }
    }
    unlock_store();return err;
}
static esp_err_t store_info_locked(gallery_store_info_t *out, size_t count)
{
    out->count = (unsigned)count;
    esp_err_t err=s_loaded?ESP_OK:load_operation();
    size_t total=0,used=0;
    esp_err_t info_error=esp_spiffs_info("spiffs",&total,&used);
    if(info_error==ESP_OK && total && used<=total){out->total_bytes=total;out->free_bytes=total-used;}
    else if(err==ESP_OK)err=info_error==ESP_OK?ESP_FAIL:info_error;
    out->available=err==ESP_OK&&s_op.stage!=OP_DELETE_PENDING;
    return err;
}

esp_err_t gallery_store_get_info(gallery_store_info_t *out)
{
    if(!out)return ESP_ERR_INVALID_ARG;
    memset(out,0,sizeof(*out));
    esp_err_t err=lock_store();if(err!=ESP_OK)return err;
    size_t count = 0;
    err = scan_images(NULL, &count);
    if (err == ESP_OK) err = store_info_locked(out, count);
    unlock_store();return err;
}

esp_err_t gallery_store_list_images(gallery_list_entry_t **items, size_t *count, gallery_store_info_t *info)
{
    if (!items || !count) return ESP_ERR_INVALID_ARG;
    *items = NULL;
    *count = 0;
    if (info) memset(info, 0, sizeof(*info));
    esp_err_t err = lock_store();
    if (err != ESP_OK) return err;
    err = scan_images(items, count);
    /* A quota/journal read failure disables new saves but leaves photos readable. */
    if (err == ESP_OK && info) (void)store_info_locked(info, *count);
    unlock_store();
    if (err == ESP_OK && *count > 1) qsort(*items, *count, sizeof(**items), newest_first);
    return err;
}
esp_err_t gallery_store_upload_begin(size_t bytes,const char *name,gallery_upload_ticket_t *ticket,const char **code)
{
    if (code) {
        *code = "storage_error";
    }
    if (!ticket) {
        return ESP_ERR_INVALID_ARG;
    }
    ticket->id = 0;
    if(!bytes || (name&&!gallery_store_is_published_name(name))){if(code)*code="invalid_filename";return ESP_ERR_INVALID_ARG;}
    esp_err_t err=lock_store();if(err!=ESP_OK){if(code)*code="gallery_busy";return err;}
    /* An explicit new local upload may abandon an interrupted unpublished
     * legacy save. A published file is reconciled first and is never removed. */
    err=recover_operation(true);
    if(err==ESP_OK && s_upload_ticket){if(code)*code="gallery_busy";err=ESP_ERR_INVALID_STATE;}
    if(err==ESP_OK && name){char final[160];paths(name,final,NULL);struct stat st;
        if(stat(final,&st)==0){if(code)*code="name_conflict";err=ESP_ERR_INVALID_STATE;}
        else if(errno!=ENOENT)err=ESP_FAIL;}
    if(err==ESP_OK){err=check_space(bytes);if(err==ESP_ERR_NO_MEM&&code)*code="storage_full";}
    if(err==ESP_OK){if(++s_ticket_counter==0)++s_ticket_counter;s_upload_ticket=ticket->id=s_ticket_counter;if(code)*code=NULL;}
    unlock_store();return err;
}
esp_err_t gallery_store_upload_commit(gallery_upload_ticket_t *ticket,const char *temporary,const char *name,const char **code)
{
    if(code)*code="storage_error";
    if(!ticket || !temporary || !gallery_store_is_published_name(name)){if(code)*code="invalid_filename";return ESP_ERR_INVALID_ARG;}
    char expected[168],final[160];paths(name,final,expected);
    if(strcmp(expected,temporary)){if(code)*code="invalid_filename";return ESP_ERR_INVALID_ARG;}
    /* The request already holds the single upload ticket and has staged its bytes.
     * Let an in-flight directory scan finish, as ticket cleanup does below. */
    esp_err_t err = lock_store_for(portMAX_DELAY);
    if (err != ESP_OK) {
        if (err == ESP_ERR_TIMEOUT && code) *code = "gallery_busy";
        return err;
    }
    if(!ticket->id || ticket->id!=s_upload_ticket){if(code)*code="gallery_busy";err=ESP_ERR_INVALID_STATE;}
    if(err==ESP_OK){struct stat st;if(stat(final,&st)==0){if(code)*code="name_conflict";err=ESP_ERR_INVALID_STATE;}
        else if(errno!=ENOENT)err=gallery_io_error("publish/stat",final,errno,code);}
    if(err==ESP_OK && !strncmp(name,"ai_",3)) {
        err=origin_marker(name,NULL,false);
        if (err != ESP_OK) err=gallery_io_error("publish/origin_marker",name,errno,code);
    }
    if(err==ESP_OK)err=publish_image(temporary,final,code);
    if(err==ESP_OK){s_upload_ticket=0;ticket->id=0;if(code)*code=NULL;}
    unlock_store();return err;
}
void gallery_store_upload_end(gallery_upload_ticket_t *ticket)
{
    if(!ticket||!ticket->id||!s_store_mutex)return;
    /* Cleanup must not lose a reserved slot because another commit is running. */
    if(xSemaphoreTake(s_store_mutex,portMAX_DELAY)!=pdTRUE)return;
    if (s_upload_ticket == ticket->id) {
        s_upload_ticket = 0;
    }
    ticket->id = 0;
    unlock_store();
}
esp_err_t gallery_store_delete(const char *name,const char **code)
{
    if(code)*code="storage_error";
    if(!gallery_store_is_published_name(name)){if(code)*code="invalid_filename";return ESP_ERR_INVALID_ARG;}
    esp_err_t err=lock_store();if(err!=ESP_OK){if(code)*code="gallery_busy";return err;}
    if(!s_loaded)err=load_operation();
    if(err!=ESP_OK){unlock_store();return err;}
    bool latest=s_op.version&&!strcmp(name,s_op.filename);
    char final[160];paths(name,final,NULL);struct stat st;
    if(stat(final,&st)){
        if (errno == ENOENT) {
            if (latest && s_op.stage == OP_DELETE_PENDING) {
                err = recover_operation(false);
            } else {
                err = ESP_ERR_NOT_FOUND;
            }
            if (code) {
                *code = "image_not_found";
            }
        } else {
            err = ESP_FAIL;
        }
        unlock_store();return err;
    }
    if(latest){gallery_op_t next=s_op;next.stage=OP_DELETE_PENDING;snprintf(next.error_code,sizeof(next.error_code),"image_deleted");err=persist_operation(&next);}
    if(err==ESP_OK&&unlink(final))err=ESP_FAIL;
    if(err==ESP_OK&&!strncmp(name,"ai_",3))err=origin_marker(name,NULL,false);
    if(err==ESP_OK&&latest){gallery_op_t next=s_op;next.stage=OP_DELETED;err=persist_operation(&next);}
    if(err==ESP_OK&&code)*code=NULL;
    unlock_store();return err;
}
