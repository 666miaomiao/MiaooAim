"""Compile the production counting module against isolated host doubles.

Run with Python 3, gcc and libcrypto.so.3 on Linux. No network or stored secrets.
"""
from __future__ import annotations
import argparse
from hashlib import sha256
import json
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

ap=argparse.ArgumentParser(description=__doc__)
ap.add_argument('project',type=Path,nargs='?',default=Path(__file__).resolve().parents[2])
args=ap.parse_args()
module=(args.project/'main/device_usage.c').read_text(encoding='utf-8')
boot=(args.project/'main/app_main.c').read_text(encoding='utf-8')
assert boot.count('device_usage_start();')==1
assert 'if (healthy) device_usage_start();' in boot
assert 'device_usage_start' not in boot[boot.index('static void quick_refresh_and_sleep'):boot.index('static bool ota_local_services_healthy')]
module=re.sub(r'^#include ".*"$','',module,flags=re.M)
mac="02:AB:CD:00:11:22"
expected=json.dumps({'id':sha256(('MiaooAim/device-count/v1/'+mac).encode()).hexdigest()},separators=(',',':'))
mock=r'''
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <time.h>
#define ESP_OK 0
#define pdPASS 1
#define HTTP_METHOD_POST 2
#define ESP_LOGW(tag, ...) do { warnings++; } while (0)
static time_t wallclock=1796227199;
static int64_t uptime;
static int status=204, attempts, sends, cleanups, holds, writes, locks, tasks, deletes;
static int lock_failures, save_failures, warnings;
static unsigned recorded;
static bool valid, online, dropping, sleeping, writeFail, shaFail;
static void (*callback)(void*),(*pending)(void*);
static bool defer;
static char payload[74];
static time_t fake_now(time_t *t){(void)t;return wallclock;}
#define time fake_now
extern unsigned char *SHA256(const unsigned char *,size_t,unsigned char *);
static int mbedtls_sha256(const unsigned char *src,size_t n,unsigned char *out,int is224){
    assert(!is224);return shaFail||!SHA256(src,n,out);
}
static const char* device_identity_get_sta_mac(void){return "@MAC@";}
static bool wifi_manager_sta_connected(void){return online;}
static bool time_sync_time_trusted(void){return valid;}
static uint32_t power_mgr_operation_begin(uint32_t n){
    assert(n>=6000);if(sleeping)return 0;assert(!holds);holds++;return 4;
}
static void power_mgr_operation_end(uint32_t t){assert(holds==1&&t==4);holds--;}
static int nvs_config_lock(void){
    assert(!locks);
    if(lock_failures){lock_failures--;return -1;}
    locks++;return ESP_OK;
}
static void nvs_config_unlock(void){assert(locks==1);locks--;}
static void check_field(const char *ns,const char *k,size_t n){
    assert(!strcmp(ns,"usage_stat")&&!strcmp(k,"day_v1")&&n==sizeof(unsigned));
}
static int nvs_record_save(const char *ns,const char *k,const void *v,size_t n){
    check_field(ns,k,n);assert(locks==1);writes++;
    if(save_failures){save_failures--;return -1;}
    memcpy(&recorded,v,n);return ESP_OK;
}
static int nvs_record_load(const char *ns,const char *k,void *v,size_t n){
    check_field(ns,k,n);if(!recorded)return -1;memcpy(v,&recorded,n);return ESP_OK;
}
static int64_t esp_timer_get_time(void){return uptime*1000000;}
typedef void* esp_timer_handle_t;
typedef struct{void(*callback)(void*);const char* name;bool skip_unhandled_events;}esp_timer_create_args_t;
static int esp_timer_create(const esp_timer_create_args_t *a,esp_timer_handle_t *out){
    assert(a->skip_unhandled_events);callback=a->callback;*out=(void*)1;return ESP_OK;
}
static int esp_timer_start_periodic(void *handle,uint64_t n){assert(handle&&n>=1000000);return ESP_OK;}
static void esp_timer_delete(void *handle){assert(0);}
static int xTaskCreate(void (*f)(void*),const char* name,int stack,void* arg,int prio,void *result){
    assert(!strcmp(name,"device_usage")&&stack>=8192);tasks++;
    if(dropping)return 0;
    if(defer)pending=f;else f(arg);
    return pdPASS;
}
static void vTaskDelete(void* arg){deletes++;}
typedef void* esp_http_client_handle_t;
static void esp_crt_bundle_attach(void){}
typedef struct{const char* url;int method;void (*crt_bundle_attach)(void);int timeout_ms;
    bool disable_auto_redirect;const char *user_agent;int buffer_size,buffer_size_tx;}esp_http_client_config_t;
static esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *c){
    assert(online&&valid&&holds==1);
    assert(!strcmp(c->url,"https://miaooaim.me/api/epaper/v1/device-count")&&c->method==HTTP_METHOD_POST);
    assert(c->timeout_ms>0&&c->timeout_ms<=10000&&c->disable_auto_redirect&&c->crt_bundle_attach==esp_crt_bundle_attach);
    attempts++;return (void*)1;
}
static int esp_http_client_set_header(void *c,const char *k,const char *v){
    assert(!strcmp(k,"Content-Type")&&!strcmp(v,"application/json"));return ESP_OK;
}
static int esp_http_client_open(void *c,int n){assert(n==73);return ESP_OK;}
static int esp_http_client_write(void *c,const char* bytes,int n){
    assert(n==73);sends++;memcpy(payload,bytes,n);payload[n]=0;return writeFail?n-1:n;
}
static int esp_http_client_fetch_headers(void *c){return 0;}
static int esp_http_client_get_status_code(void *c){return status;}
static void esp_http_client_cleanup(void *c){cleanups++;}
'''
checks=r'''
static void advance(unsigned seconds){uptime+=seconds;wallclock+=seconds;callback(NULL);}
static void restart(void){
    uptime=0;atomic_store(&last_day,0);atomic_store(&next_attempt_s,0);atomic_store(&save_retry_s,0);
    assert(!atomic_load(&in_flight));device_usage_start();
}
int main(void){
    char body[74];
    assert(!build_message(body,NULL));
    assert(!build_message(body,"00:00:00:00:00:00"));
    assert(!build_message(body,"02:XX:CD:00:11:22"));
    assert(!build_message(body,"02:AB:CD:00:11"));
    assert(!build_message(body,"02-AB-CD-00-11-22"));
    shaFail=true;assert(!build_message(body,"@MAC@"));shaFail=false;
    assert(build_message(body,"@MAC@")&&!strcmp(body,@EXPECTED@));
    assert(build_message(body,"02:AB:DE:00:11:22")&&strcmp(body,@EXPECTED@));
    restart();assert(callback&&tasks==0);
    online=true;advance(0);assert(tasks==0);
    valid=true;online=false;advance(0);assert(tasks==0);
    online=true;
    // Complete exactly one request before local midnight.
    wallclock=20001L*86400-8*3600-1;
    defer=true;advance(0);advance(0);assert(tasks==1&&pending&&attempts==0);
    pending(NULL);defer=false;assert(recorded==20000&&writes==1&&sends==1&&!strcmp(payload,@EXPECTED@));
    advance(0);assert(tasks==1);
    advance(60);assert(recorded==20001&&writes==2&&sends==2);
    advance(3600);restart();assert(writes==2&&sends==2);
    status=500;advance(86400);assert(sends==3&&writes==2);
    advance(RETRY_SECONDS-1);assert(sends==3);
    status=302;advance(1);assert(sends==4&&writes==2);
    status=204;writeFail=true;advance(RETRY_SECONDS);assert(sends==5&&writes==2);
    writeFail=false;advance(RETRY_SECONDS);assert(sends==6&&writes==3&&recorded==20002);
    sleeping=true;advance(86400);assert(sends==6&&!holds);sleeping=false;
    dropping=true;advance(RETRY_SECONDS);assert(!atomic_load(&in_flight)&&sends==6);dropping=false;
    advance(RETRY_SECONDS);assert(sends==7&&recorded==20003&&writes==4);

    // A transient NVS failure is recovered before an immediate reboot.
    save_failures=1;advance(86400);
    assert(sends==8&&writes==6&&recorded==20004&&!warnings&&!atomic_load(&save_retry_s));
    restart();assert(sends==8&&writes==6);
    lock_failures=1;advance(86400);restart();
    assert(sends==9&&writes==7&&recorded==20005&&!locks);

    // A persistent storage fault never turns a local retry into another POST.
    save_failures=3;advance(86400);
    assert(sends==10&&writes==9&&recorded==20005&&warnings==1);
    advance(RETRY_SECONDS-1);assert(sends==10&&writes==9);
    advance(1);assert(sends==10&&writes==10&&recorded==20005&&warnings==1);
    online=false;valid=false;advance(RETRY_SECONDS-1);assert(writes==10);
    advance(1);assert(writes==11&&recorded==20006&&!atomic_load(&save_retry_s));
    online=true;valid=true;restart();assert(sends==10&&writes==11);

    // A pending save from yesterday cannot delay today's first report.
    wallclock=20008L*86400-8*3600-1;
    lock_failures=2;advance(0);assert(sends==11&&writes==11&&warnings==2);
    advance(60);assert(sends==12&&writes==12&&recorded==20008&&!atomic_load(&save_retry_s));
    advance(RETRY_SECONDS);restart();assert(sends==12&&writes==12);

    // Retry stays pending when the power hold is denied or the task cannot start.
    save_failures=2;advance(86400);assert(sends==13&&writes==14);
    sleeping=true;advance(RETRY_SECONDS);sleeping=false;
    assert(sends==13&&writes==14&&!holds);
    dropping=true;advance(RETRY_SECONDS);dropping=false;
    assert(sends==13&&writes==14&&!atomic_load(&in_flight));
    advance(RETRY_SECONDS-1);assert(writes==14);
    advance(1);assert(sends==13&&writes==15&&recorded==20009);
    restart();assert(sends==13&&writes==15);
    assert(holds==0&&locks==0&&attempts==cleanups&&tasks==deletes+2);
    puts("usage PASS: digest only, boot, offline, midnight, TLS, NVS faults, local retries, cleanup");
}
'''
with TemporaryDirectory(prefix='msp-usage-') as tmp:
    c=Path(tmp)/'usage.c'
    c.write_text((mock+module+checks).replace('@MAC@',mac).replace('@EXPECTED@',json.dumps(expected)),encoding='utf-8')
    exe=Path(tmp)/'usage'
    subprocess.run(['gcc','-std=c11','-O1','-Wall','-Werror','-Wno-unused-function',
                    '-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie',
                    str(c),'-l:libcrypto.so.3','-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
