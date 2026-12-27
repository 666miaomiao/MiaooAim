#include "content_http.h"
#include "utf8_text.h"
#include "http_internal.h"
#include <stdlib.h>
#include <string.h>

static esp_err_t reply(httpd_req_t *req, cJSON *value)
{
    char *text = value ? cJSON_PrintUnformatted(value) : NULL;
    cJSON_Delete(value);
    if (!text) return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "JSON allocation failed");
    httpd_resp_set_type(req,"application/json");
    httpd_resp_set_hdr(req,"Cache-Control","no-store");
    esp_err_t err = httpd_resp_sendstr(req,text); cJSON_free(text); return err;
}
static esp_err_t failure(httpd_req_t *req, esp_err_t err, const char *code)
{
    const char *status = err == CONTENT_ERR_CONFLICT ? "409 Conflict" :
        err == CONTENT_ERR_REVISION_REQUIRED ? "428 Precondition Required" :
        err == ESP_ERR_INVALID_ARG ? "400 Bad Request" : "503 Service Unavailable";
    httpd_resp_set_status(req,status);
    cJSON *out=cJSON_CreateObject();
    if(out){cJSON_AddBoolToObject(out,"ok",false);cJSON_AddStringToObject(out,"code",code);
        cJSON_AddStringToObject(out,"error",err == CONTENT_ERR_CONFLICT ? "内容已被其他操作修改，请重新加载；当前草稿未保存" :
            err == CONTENT_ERR_REVISION_REQUIRED ? "页面版本过旧，请刷新后重新编辑" :
            err == ESP_ERR_INVALID_ARG ? "内容无效：检查日期、条目数量和47字节文字限制" :
            err == CONTENT_ERR_STORAGE_UNCERTAIN ? "保存结果无法确认，请重新读取或重启后核对，不要重复添加" : "设备内容存储不可用，原数据已保留");}
    return reply(req,out);
}
esp_err_t content_http_get(httpd_req_t *req, content_domain_t domain)
{
    if(!http_check_basic_auth(req))return ESP_OK;
    cJSON *out=NULL;esp_err_t err=content_store_snapshot(domain,&out);
    return err==ESP_OK ? reply(req,out) : failure(req,err,"storage_unavailable");
}
esp_err_t content_http_post(httpd_req_t *req, content_domain_t domain)
{
    if(!http_check_basic_auth(req))return ESP_OK;
    char *body=malloc(CONTENT_RESULT_LIMIT+1);
    if(!body)return failure(req,ESP_ERR_NO_MEM,"out_of_memory");
    if(!http_read_request_body(req,body,CONTENT_RESULT_LIMIT+1,"Invalid content configuration")){free(body);return ESP_FAIL;}
    if(strlen(body)!=(size_t)req->content_len||utf8_json_has_nul(body)){free(body);return failure(req,ESP_ERR_INVALID_ARG,"invalid_json");}
    cJSON *input=cJSON_Parse(body);free(body);
    if(!input)return failure(req,ESP_ERR_INVALID_ARG,"invalid_json");
    cJSON *out=NULL;const char *code="storage_unavailable";
    esp_err_t err=content_store_replace(domain,input,&out,&code);cJSON_Delete(input);
    if(err!=ESP_OK)return failure(req,err,code);
    http_note_user_activity(req);return reply(req,out);
}
