"""Run production panel staging/restart with real concurrent host mutexes.

Only the NVS/RTOS and descriptor boundaries are substituted. Every NVS handle
stages its own record, and only a successful commit publishes persistent data.
No firmware build, device access, or serial-port operation.
"""
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import epd_test_extract as extractor

CONFIG = ROOT / "main/epd/config.inc"
source = CONFIG.read_text(encoding="utf-8")
record_type = source[:source.index("\n\nstatic esp_err_t epd_read_config_record_checked")]

HEADER = r'''
#include "epd.h"
#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
'''

FIXTURE = r'''
#define NVS_READONLY 0
#define NVS_READWRITE 1
#define pdTRUE 1
#define portMAX_DELAY UINT32_MAX
#define ESP_LOGI(tag,format,...) do { if(0)printf(format,##__VA_ARGS__); } while(0)
#define ESP_LOGE(tag,format,...) do { if(0)printf(format,##__VA_ARGS__); } while(0)
typedef pthread_mutex_t *SemaphoreHandle_t;
typedef uint32_t TickType_t;
static pthread_mutex_t display_mutex=PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t config_mutex=PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t state_mutex=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t state_changed=PTHREAD_COND_INITIALIZER;
static SemaphoreHandle_t s_epd_mutex=&display_mutex;
static _Thread_local bool owns_display,owns_config;
static unsigned display_attempts,config_attempts,commit_entered,commits,handles_live;
static bool hold_commit,release_commit,restart_reported,release_restart,restart_needed;
static int fault;
static epd_config_record_t persisted;
static size_t persisted_size;
static epd_panel_t s_panel;
static int s_busy_idle_level;
static bool s_epd_ready;
enum {AC073_WAVESHARE,AC073_QC,AC073_INKY,AC073_DRIVER_COUNT};
enum {AC057_WAVESHARE,AC057_ZEPHYR_INIT,AC057_DRIVER_COUNT};
#define AC073_DEFAULT_DRIVER AC073_WAVESHARE
static const char *const ac073_driver_ids[]={"ac073-waveshare-v1","p730010-qc-v0-adapter-v1","ac073-inky-a-adapter-v1"};
static const char *const ac057_driver_ids[]={"ac057-waveshare-v3","ac057-zephyr-init-v1"};
static atomic_int s_ac073_driver,s_ac057_driver;
static const struct {const char *name;int default_busy_idle;} s_specs[EPD_PANEL_COUNT]={
    [EPD_PANEL_REF_UC8176_42_BW]={"UC8176 fixture",1},
    [EPD_PANEL_AC073TC1_7C]={"AC073 fixture",1},
    [EPD_PANEL_AC057TC1_7C]={"AC057 fixture",1},
    [EPD_PANEL_E6_37_6C]={"E6 3.7 fixture",1},
    [EPD_PANEL_E6_GDEH037E01_480X720]={"E6 GDEH037E01 fixture",1},
    [EPD_PANEL_EL073TF1_E6]={"E6 EL073TF1 fixture",1},
};
static bool panel_valid(epd_panel_t panel){return panel>=0 && panel<EPD_PANEL_COUNT && s_specs[panel].name;}
static epd_panel_t panel_normalize(epd_panel_t panel){return panel;}
static int busy_idle_effective(void){return epd_panel_config_busy_idle(s_panel,s_busy_idle_level);}
int epd_panel_default_busy_idle(epd_panel_t panel){return panel_valid(panel)?s_specs[panel].default_busy_idle:-1;}
const char *esp_err_to_name(esp_err_t err){return err==ESP_OK?"ESP_OK":"fixture-error";}

static int xSemaphoreTake(SemaphoreHandle_t sem,TickType_t timeout)
{
    assert(sem==&display_mutex && !owns_display && !owns_config);
    pthread_mutex_lock(&state_mutex);++display_attempts;pthread_cond_broadcast(&state_changed);pthread_mutex_unlock(&state_mutex);
    int result=timeout==0?pthread_mutex_trylock(sem):pthread_mutex_lock(sem);
    if(result==EBUSY)return 0;
    assert(result==0);owns_display=true;return pdTRUE;
}
static int xSemaphoreGive(SemaphoreHandle_t sem)
{
    assert(sem==&display_mutex && owns_display && !owns_config);
    owns_display=false;assert(pthread_mutex_unlock(sem)==0);return pdTRUE;
}
static esp_err_t nvs_config_lock(void)
{
    assert(!owns_config);
    pthread_mutex_lock(&state_mutex);++config_attempts;pthread_cond_broadcast(&state_changed);pthread_mutex_unlock(&state_mutex);
    if(fault==4)return ESP_ERR_TIMEOUT;
    assert(pthread_mutex_lock(&config_mutex)==0);owns_config=true;return ESP_OK;
}
static void nvs_config_unlock(void)
{
    assert(owns_config);owns_config=false;assert(pthread_mutex_unlock(&config_mutex)==0);
}
typedef struct {int mode;bool has_staged;epd_config_record_t staged;} *nvs_handle_t;
static esp_err_t nvs_open(const char *ns,int mode,nvs_handle_t *handle)
{
    assert(!strcmp(ns,"epd"));
    if(mode==NVS_READWRITE){assert(owns_config);if(fault==1)return ESP_FAIL;}
    *handle=calloc(1,sizeof(**handle));assert(*handle);(*handle)->mode=mode;
    pthread_mutex_lock(&state_mutex);++handles_live;pthread_mutex_unlock(&state_mutex);return ESP_OK;
}
static esp_err_t nvs_get_blob(nvs_handle_t handle,const char *key,void *out,size_t *size)
{
    assert(handle && !strcmp(key,"config_v1"));
    if(fault==5)return ESP_FAIL;
    pthread_mutex_lock(&state_mutex);
    if(out){
        assert(*size>=persisted_size&&persisted_size<=sizeof(persisted));
        memcpy(out,&persisted,persisted_size);
    }
    *size=persisted_size;
    pthread_mutex_unlock(&state_mutex);
    return ESP_OK;
}
static esp_err_t nvs_get_u8(nvs_handle_t handle,const char *key,uint8_t *out)
{(void)handle;(void)key;(void)out;return ESP_ERR_NVS_NOT_FOUND;}
static esp_err_t nvs_set_blob(nvs_handle_t handle,const char *key,const void *value,size_t size)
{
    assert(owns_config && handle && handle->mode==NVS_READWRITE && !strcmp(key,"config_v1") && size==sizeof(persisted));
    if(fault==2)return ESP_FAIL;
    memcpy(&handle->staged,value,size);handle->has_staged=true;return ESP_OK;
}
static esp_err_t nvs_commit(nvs_handle_t handle)
{
    assert(owns_config && handle && handle->has_staged);
    pthread_mutex_lock(&state_mutex);++commit_entered;pthread_cond_broadcast(&state_changed);
    while(hold_commit && !release_commit)pthread_cond_wait(&state_changed,&state_mutex);
    if(fault==3){pthread_mutex_unlock(&state_mutex);return ESP_FAIL;}
    persisted=handle->staged;persisted_size=sizeof(persisted);++commits;pthread_mutex_unlock(&state_mutex);return ESP_OK;
}
static void nvs_close(nvs_handle_t handle)
{
    assert(handle);free(handle);
    pthread_mutex_lock(&state_mutex);assert(handles_live);--handles_live;pthread_mutex_unlock(&state_mutex);
}
'''

TESTS = r'''
static void assert_unlocked(pthread_mutex_t *mutex)
{assert(pthread_mutex_trylock(mutex)==0);assert(pthread_mutex_unlock(mutex)==0);}
static void reset(void)
{
    assert(!handles_live&&!owns_display&&!owns_config);
    assert_unlocked(&display_mutex);assert_unlocked(&config_mutex);
    s_panel=EPD_PANEL_REF_UC8176_42_BW;s_busy_idle_level=1;s_epd_ready=true;
    atomic_store(&s_ac073_driver,AC073_WAVESHARE);atomic_store(&s_ac057_driver,AC057_WAVESHARE);
    atomic_store(&s_panel_config_error,ESP_OK);
    persisted_size=sizeof(persisted);
    persisted=(epd_config_record_t){.version=1,.panel=EPD_PANEL_REF_UC8176_42_BW,.busy_idle=1,.ac073_driver=AC073_WAVESHARE,.ac057_driver=AC057_WAVESHARE};
    display_attempts=config_attempts=commit_entered=commits=0;fault=0;
    hold_commit=release_commit=restart_reported=release_restart=restart_needed=false;
}
static void assert_runtime_unchanged(void)
{
    assert(s_panel==EPD_PANEL_REF_UC8176_42_BW && s_busy_idle_level==1 && s_epd_ready);
    assert(atomic_load(&s_ac073_driver)==AC073_WAVESHARE && atomic_load(&s_ac057_driver)==AC057_WAVESHARE);
}
static void await_counter(unsigned *counter,unsigned target)
{
    struct timespec deadline;assert(clock_gettime(CLOCK_REALTIME,&deadline)==0);deadline.tv_sec+=5;
    pthread_mutex_lock(&state_mutex);
    while(*counter<target)assert(pthread_cond_timedwait(&state_changed,&state_mutex,&deadline)==0);
    pthread_mutex_unlock(&state_mutex);
}
static void unblock_commit(void)
{pthread_mutex_lock(&state_mutex);release_commit=true;pthread_cond_broadcast(&state_changed);pthread_mutex_unlock(&state_mutex);}
typedef struct {epd_panel_t panel;const char *driver;esp_err_t result;} writer_t;
static void *write_config(void *arg)
{
    writer_t *writer=arg;writer->result=epd_stage_panel_config_with_driver(writer->panel,1,writer->driver);
    assert(!owns_display&&!owns_config);return NULL;
}
static void *restart_config(void *unused)
{
    (void)unused;
    bool needed=epd_lock_for_config_restart();
    assert(needed && owns_display && owns_config && !s_epd_ready);
    pthread_mutex_lock(&state_mutex);restart_needed=needed;restart_reported=true;pthread_cond_broadcast(&state_changed);
    while(!release_restart)pthread_cond_wait(&state_changed,&state_mutex);
    pthread_mutex_unlock(&state_mutex);
    /* Real caller immediately esp_restart()s. Release retained locks only in
     * this host fixture, so subsequent scenarios can inspect their lifetime. */
    nvs_config_unlock();xSemaphoreGive(s_epd_mutex);return NULL;
}
static void test_recovery(void)
{
    reset();
    persisted.busy_idle=2;
    atomic_store(&s_panel_config_error,ESP_ERR_INVALID_STATE);
    s_epd_ready=false;
    assert(epd_panel_config_can_recover());
    assert(epd_stage_panel_config_with_driver(s_panel,1,NULL)==ESP_ERR_INVALID_STATE&&!commits);
    assert(epd_recover_panel_config_with_driver(s_panel,1,NULL)==ESP_OK&&commits==1);
    assert(!epd_panel_config_can_recover()&&persisted.busy_idle==1);
    assert(epd_lock_for_config_restart()&&owns_display&&owns_config&&!s_epd_ready);
    nvs_config_unlock();xSemaphoreGive(s_epd_mutex);

    reset();
    persisted_size=2;
    assert(epd_panel_config_can_recover());
    assert(epd_recover_panel_config_with_driver(s_panel,1,NULL)==ESP_OK&&persisted_size==sizeof(persisted));

    const uint8_t blank_versions[]={0,UINT8_MAX};
    for(size_t i=0;i<sizeof(blank_versions);i++){
        reset();
        persisted.version=blank_versions[i];
        assert(epd_panel_config_can_recover());
        assert(epd_stage_panel_config_with_driver(s_panel,1,NULL)==ESP_ERR_INVALID_STATE&&!commits);
        assert(epd_recover_panel_config_with_driver(s_panel,1,NULL)==ESP_OK&&persisted.version==1);
    }

    reset();
    assert(epd_recover_panel_config_with_driver(s_panel,1,NULL)==ESP_ERR_INVALID_STATE&&!commits);
    persisted.version=2;
    assert(!epd_panel_config_can_recover());
    assert(epd_recover_panel_config_with_driver(s_panel,1,NULL)==ESP_ERR_INVALID_STATE&&persisted.version==2);
    persisted.version=1;
    persisted_size=sizeof(persisted)+1;
    assert(!epd_panel_config_can_recover());
    assert(epd_recover_panel_config_with_driver(s_panel,1,NULL)==ESP_ERR_INVALID_SIZE&&!commits);
    persisted_size=sizeof(persisted);
    persisted.busy_idle=2;
    fault=5;
    assert(!epd_panel_config_can_recover());
    assert(epd_recover_panel_config_with_driver(s_panel,1,NULL)==ESP_FAIL&&persisted.busy_idle==2&&!commits);
    puts("PASS explicit recovery replaces only a malformed current record and restarts a blocked display");
}

static void test_fixed_busy(void)
{
    const epd_panel_t panels[]={EPD_PANEL_E6_37_6C,EPD_PANEL_E6_GDEH037E01_480X720,
                               EPD_PANEL_EL073TF1_E6,EPD_PANEL_AC073TC1_7C,EPD_PANEL_AC057TC1_7C};
    for(size_t i=0;i<sizeof(panels)/sizeof(panels[0]);i++){
        reset();
        s_panel=panels[i];
        persisted.panel=s_panel;
        persisted.busy_idle=0;
        int idle=-1;
        assert(epd_get_saved_panel_config(NULL,&idle)==ESP_OK&&idle==1);
        assert(!epd_lock_for_config_restart()&&!owns_display&&!owns_config);
        assert(epd_stage_panel_config_with_driver(s_panel,0,NULL)==ESP_OK&&persisted.busy_idle==1);
    }
    puts("PASS all full-color panels normalize legacy and newly saved BUSY without requesting a reboot");
}

int main(void)
{
    test_recovery();
    test_fixed_busy();
    reset();assert(pthread_mutex_lock(&display_mutex)==0);
    assert(epd_stage_panel_config_with_driver(EPD_PANEL_AC073TC1_7C,0,ac073_driver_ids[AC073_QC])==ESP_OK);
    assert(commits==1 && display_attempts==0 && persisted.panel==EPD_PANEL_AC073TC1_7C && persisted.busy_idle==1);
    assert(pthread_mutex_trylock(&display_mutex)==EBUSY);assert_runtime_unchanged();
    assert(epd_save_panel_config_with_driver(EPD_PANEL_AC073TC1_7C,1,NULL)==ESP_ERR_INVALID_STATE);
    assert(commits==1 && config_attempts==1);assert(pthread_mutex_unlock(&display_mutex)==0);
    puts("PASS panel stage commits while display stays locked; runtime untouched; legacy save remains try-lock");

    reset();hold_commit=true;
    writer_t first={EPD_PANEL_AC073TC1_7C,ac073_driver_ids[AC073_QC],ESP_FAIL};
    writer_t second={EPD_PANEL_AC057TC1_7C,ac057_driver_ids[AC057_ZEPHYR_INIT],ESP_FAIL};
    pthread_t writer1,writer2;
    assert(pthread_create(&writer1,NULL,write_config,&first)==0);await_counter(&commit_entered,1);
    assert(pthread_create(&writer2,NULL,write_config,&second)==0);await_counter(&config_attempts,2);
    pthread_mutex_lock(&state_mutex);assert(commit_entered==1 && commits==0);pthread_mutex_unlock(&state_mutex);
    unblock_commit();assert(pthread_join(writer1,NULL)==0);assert(pthread_join(writer2,NULL)==0);
    assert(first.result==ESP_OK && second.result==ESP_OK && commits==2);
    assert(persisted.ac073_driver==AC073_QC && persisted.ac057_driver==AC057_ZEPHYR_INIT && persisted.panel==EPD_PANEL_AC057TC1_7C);
    assert_runtime_unchanged();puts("PASS concurrent stage writes serialize read-modify-commit and retain both driver preferences");

    for(int stage=1;stage<=5;stage++){
        reset();persisted.ac057_driver=AC057_ZEPHYR_INIT;epd_config_record_t before=persisted;fault=stage;
        assert(epd_stage_panel_config_with_driver(EPD_PANEL_AC073TC1_7C,0,ac073_driver_ids[AC073_QC])!=ESP_OK);
        assert(!memcmp(&persisted,&before,sizeof(before)) && !commits && !handles_live && !owns_config);
        assert_unlocked(&config_mutex);assert_unlocked(&display_mutex);assert_runtime_unchanged();
    }
    reset();assert(epd_stage_panel_config_with_driver(EPD_PANEL_COUNT,1,NULL)==ESP_ERR_INVALID_ARG);
    assert(epd_stage_panel_config_with_driver(s_panel,2,NULL)==ESP_ERR_INVALID_ARG);
    assert(epd_stage_panel_config_with_driver(s_panel,1,ac073_driver_ids[0])==ESP_ERR_INVALID_ARG);
    assert(!config_attempts&&!display_attempts&&!commits);puts("PASS invalid inputs and NVS failures preserve committed configuration and release locks");

    reset();hold_commit=true;
    assert(pthread_mutex_lock(&display_mutex)==0);
    first=(writer_t){EPD_PANEL_AC073TC1_7C,ac073_driver_ids[AC073_QC],ESP_FAIL};
    assert(pthread_create(&writer1,NULL,write_config,&first)==0);await_counter(&commit_entered,1);
    pthread_t restart;assert(pthread_create(&restart,NULL,restart_config,NULL)==0);await_counter(&display_attempts,1);
    pthread_mutex_lock(&state_mutex);assert(!restart_reported && !commits);pthread_mutex_unlock(&state_mutex);
    assert(pthread_mutex_unlock(&display_mutex)==0);await_counter(&config_attempts,2);
    pthread_mutex_lock(&state_mutex);assert(!restart_reported && !commits);pthread_mutex_unlock(&state_mutex);
    assert(pthread_mutex_trylock(&display_mutex)==EBUSY && pthread_mutex_trylock(&config_mutex)==EBUSY);
    unblock_commit();assert(pthread_join(writer1,NULL)==0);
    struct timespec deadline;assert(clock_gettime(CLOCK_REALTIME,&deadline)==0);deadline.tv_sec+=5;
    pthread_mutex_lock(&state_mutex);
    while(!restart_reported)assert(pthread_cond_timedwait(&state_changed,&state_mutex,&deadline)==0);
    assert(restart_needed && commits==1);pthread_mutex_unlock(&state_mutex);
    assert(!s_epd_ready && pthread_mutex_trylock(&display_mutex)==EBUSY && pthread_mutex_trylock(&config_mutex)==EBUSY);
    pthread_mutex_lock(&state_mutex);release_restart=true;pthread_cond_broadcast(&state_changed);pthread_mutex_unlock(&state_mutex);
    assert(pthread_join(restart,NULL)==0);assert(first.result==ESP_OK);
    puts("PASS restart waits for physical display and in-flight NVS commit, then retains both locks until simulated reset");

    reset();assert(epd_stage_panel_config_with_driver(EPD_PANEL_AC073TC1_7C,1,ac073_driver_ids[AC073_QC])==ESP_OK);
    assert(epd_stage_panel_config_with_driver(s_panel,1,NULL)==ESP_OK);
    assert(!epd_lock_for_config_restart() && s_epd_ready && !owns_display && !owns_config);
    assert_unlocked(&display_mutex);assert_unlocked(&config_mutex);
    for(int stage=4;stage<=5;stage++){
        reset();fault=stage;assert(!epd_lock_for_config_restart() && s_epd_ready && !owns_display && !owns_config);
        assert_unlocked(&display_mutex);assert_unlocked(&config_mutex);
    }
    assert(!handles_live);puts("PASS reverted pending config and NVS lock/read errors cancel restart without retaining locks");
}
'''

functions = [
    "epd_read_config_record_checked", "epd_read_config_record", "epd_panel_config_can_recover",
    "epd_panel_config_boot_blocked", "epd_panel_config_busy_idle", "ac057_driver_index", "epd_ac057_driver_id", "epd_get_saved_ac057_driver",
    "ac073_driver_index", "epd_ac073_driver_id", "epd_ac057_driver_valid", "epd_ac073_driver_valid",
    "epd_get_saved_ac073_driver", "epd_store_config_record_unlocked", "epd_recover_panel_config_with_driver",
    "epd_write_config_record_unlocked", "epd_write_config_record", "epd_stage_panel_config_with_driver",
    "epd_save_panel_config_with_driver", "epd_save_panel_config", "epd_get_saved_panel_config",
    "epd_lock_for_config_restart",
]
with tempfile.TemporaryDirectory(prefix="msp-panel-stage-") as directory:
    build = Path(directory)
    unit = build / "panel_stage.c"
    unit.write_text(HEADER + record_type + FIXTURE + "".join(extractor.extract(CONFIG, name) for name in functions) + TESTS, encoding="utf-8")
    executable = build / "panel_stage"
    subprocess.run([
        "cc", "-std=c11", "-D_POSIX_C_SOURCE=200809L", "-Wall", "-Wextra", "-Werror",
        "-pthread", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie", "-g",
        "-I" + str(ROOT / "main"), "-I" + str(ROOT / "test/epd/include"), str(unit), "-o", str(executable)
    ], check=True)
    subprocess.run([str(executable)], check=True, timeout=30)
