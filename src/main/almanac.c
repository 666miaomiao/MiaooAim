#include "almanac.h"
#include "utf8_text.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24;
}
static uint16_t le16(const uint8_t *p) { return p[0] | (uint16_t)p[1]<<8; }

bool almanac_valid_date(int y, int m, int d)
{
    static const int days[]={31,28,31,30,31,30,31,31,30,31,30,31};
    if(y<1900 || y>2100 || m<1 || m>12 || d<1) return false;
    int max=days[m-1]+(m==2 && y%4==0 && (y%100!=0 || y%400==0));
    return d<=max;
}

/* Gregorian JDN; independent of device time zone and time_t width. */
static int32_t civil_day(int y,int m,int d)
{
    int a=(14-m)/12,yy=y+4800-a,mm=m+12*a-3;
    return d+(153*mm+2)/5+365*yy+yy/4-yy/100+yy/400-32045-2440588;
}

static bool read_at(FILE *f,uint32_t off,void *out,size_t n)
{
    return fseek(f,(long)off,SEEK_SET)==0 && fread(out,1,n,f)==n;
}

static bool read_word(FILE *f,const uint8_t *h,uint16_t id,char *out,size_t size)
{
    uint32_t count=le32(h+12),table=le32(h+16),strings=le32(h+20),total=le32(h+24);
    uint8_t raw[4];
    if(id>=count || !read_at(f,table+(uint32_t)id*4,raw,4)) return false;
    uint32_t rel=le32(raw);
    if(rel>=total-strings) return false;
    size_t n=total-strings-rel;
    if(n>size) n=size;
    if(!read_at(f,strings+rel,out,n) || !memchr(out,0,n)) return false;
    return utf8_text_fits(out,n);
}

esp_err_t almanac_load(const char *path,int y,int m,int d,almanac_day_t *out)
{
    if(!path || !out || !almanac_valid_date(y,m,d)) return ESP_ERR_INVALID_ARG;
    memset(out,0,sizeof(*out));
    FILE *f=fopen(path,"rb");
    if(!f) return ESP_ERR_NOT_FOUND;
    uint8_t h[32],row[8];
    esp_err_t err=ESP_FAIL;
    if(fseek(f,0,SEEK_END)!=0) goto done;
    long size=ftell(f);
    if(size<32 || size>2*1024*1024 || !read_at(f,0,h,32) || memcmp(h,"MAH1",4)) goto done;
    uint32_t days=le32(h+8),count=le32(h+12),table=le32(h+16),strings=le32(h+20);
    if(!days || !count || count>65535 || le32(h+24)!=(uint32_t)size ||
       32ULL+days*8ULL!=table || (uint64_t)table+count*4ULL!=strings || strings>=(uint32_t)size) goto done;
    int64_t index=(int64_t)civil_day(y,m,d)-(int32_t)le32(h+4);
    if(index<0 || index>=days) { err=ESP_ERR_NOT_SUPPORTED; goto done; }
    if(!read_at(f,32+(uint32_t)index*8,row,8) || row[4]>=60 || row[5]>=60) goto done;
    if(!read_word(f,h,le16(row),out->yi,sizeof(out->yi)) ||
       !read_word(f,h,le16(row+2),out->ji,sizeof(out->ji)) ||
       !read_word(f,h,le16(row+6),out->term,sizeof(out->term))) goto done;
    static const char *gan="甲乙丙丁戊己庚辛壬癸",*zhi="子丑寅卯辰巳午未申酉戌亥";
    memcpy(out->day_gz,gan+row[4]%10*3,3);memcpy(out->day_gz+3,zhi+row[4]%12*3,3);
    memcpy(out->month_gz,gan+row[5]%10*3,3);memcpy(out->month_gz+3,zhi+row[5]%12*3,3);
    err=ESP_OK;
done:
    fclose(f);
    if(err!=ESP_OK) memset(out,0,sizeof(*out));
    return err;
}
