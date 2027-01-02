#include "backend/ota_backend.h"
#include "package_protocol.h"
#include <stdio.h>
#include <stdlib.h>

static const char * failure(const char * code)
{
    if(!strcmp(code, "NOT_READY")) return "请连接电源，保持 USB 连接后重试";
    if(!strcmp(code, "BAD_PROFILE") || !strcmp(code, "BAD_BACKUP")) return "备份未通过校验，已停止安装";
    if(!strcmp(code, "BAD_RECOVERY") || !strcmp(code, "NOT_PROVISIONED")) return "请用电脑核对恢复环境";
    if(!strcmp(code, "UNKNOWN")) return "未确认结果，请勿重复操作";
    if(!strcmp(code, "NO_CHANNEL")) return "未找到官方更新目录，请稍后再检查";
    if(!strcmp(code, "NO_KEY")) return "系统缺少固件验证公钥，请联系维护者";
    if(!strcmp(code, "CLOCK")) return "请保持联网，等待自动校时后再试";
    if(!strcmp(code, "DNS")) return "域名解析失败，请检查网络";
    if(!strcmp(code, "TLS")) return "安全连接失败，请检查系统时间和网络";
    if(!strcmp(code, "PROXY")) return "请检查代理服务器和端口";
    if(!strcmp(code, "NETWORK") || !strcmp(code, "TIMEOUT")) return "连接失败，请检查网络后重试";
    if(!strcmp(code, "NO_SPACE")) return "用户存储空间不足，请释放空间";
    if(!strcmp(code, "NO_PREVIOUS")) return "没有可清理的上版系统副本";
    if(!strcmp(code, "BAD_BOOT")) return "启动状态未确认，已保留回退副本";
    if(!strcmp(code, "LAYOUT") || !strcmp(code, "WRONG_DEVICE")) return "设备或分区不匹配，请使用电脑核对";
    if(!strcmp(code, "BUSY")) return "更新任务正在进行，请重新查看";
    if(!strcmp(code, "INTERRUPTED")) return "下载已中断，重新检查后可继续";
    if(!strcmp(code, "BAD_SIGNATURE") || !strcmp(code, "CORRUPT") || !strcmp(code, "BAD_MANIFEST"))
        return "更新校验失败，已停止";
    if(!strcmp(code, "CHANGED") || !strcmp(code, "REPLAY") || !strcmp(code, "EXPIRED"))
        return "发布信息已变更或失效，请重新检查";
    if(!strcmp(code, "STORAGE") || !strcmp(code, "UNSAFE")) return "无法使用更新存储，请检查设备";
    return "未能核对更新，请稍后重试";
}

static bool number(const cJSON * v)
{
    return cJSON_IsNumber(v) && v->valuedouble >= 0 && v->valuedouble <= 2147483647 && v->valueint == v->valuedouble;
}

static bool parse(ota_data_t * s, const cJSON * v)
{
    static const char * const phases[] = {"idle",     "checking", "available", "downloading", "verifying",
                                          "verified", "current",  "withdrawn", "rebooting",   "error"};
    if(!object(v)) return false;
    size_t i = 0;
    while(i <= OTA_ERROR && strcmp(text(v, "phase"), phases[i])) i++;
    if(i > OTA_ERROR) return false;
    const char * current = text(v, "current");
    if(!cJSON_IsString(get(v, "current")) || strlen(current) >= sizeof(s->current) ||
       (*current && !packages_version(current)))
        return false;
    strcpy(s->current, current);
    if(i == OTA_ERROR) s->error = failure(text(v, "code"));
    if(i == OTA_CURRENT && !*current) return false;
    if(i >= OTA_AVAILABLE && i <= OTA_VERIFIED) {
        const char *ver = text(v, "version"), *notes = text(v, "notes"), *token = text(v, "token");
        if(!sha(token) || strlen(ver) >= sizeof(s->version) || !packages_version(ver) || !*notes ||
           strlen(notes) >= sizeof(s->notes) || !number(get(v, "total")) || !get(v, "total")->valueint)
            return false;
        strcpy(s->token, token);
        strcpy(s->version, ver);
        strcpy(s->notes, notes);
        s->total = get(v, "total")->valueint;
        if(i != OTA_AVAILABLE) {
            if(!number(get(v, "done"))) return false;
            s->done = get(v, "done")->valueint;
            if(s->done > s->total || (i == OTA_VERIFIED && s->done != s->total)) return false;
        }
        if(i == OTA_DOWNLOADING || i == OTA_VERIFYING) {
            if(!number(get(v, "speed"))) return false;
            s->speed = get(v, "speed")->valueint;
            s->boot  = !strcmp(text(v, "part"), "boot");
            if(!s->boot && strcmp(text(v, "part"), "rootfs")) return false;
        }
    }
    if(get(v, "missing_mib")) {
        if(!number(get(v, "missing_mib")) || !number(get(v, "free_mib")) || !number(get(v, "required_mib")))
            return false;
        s->missing_mib  = get(v, "missing_mib")->valueint;
        s->free_mib     = get(v, "free_mib")->valueint;
        s->required_mib = get(v, "required_mib")->valueint;
    }
    if(get(v, "cleanup_token")) {
        const char * previous = text(v, "previous_version");
        if(!sha(text(v, "cleanup_token")) || !number(get(v, "reclaim_mib")) ||
           strlen(previous) >= sizeof(s->previous) || !packages_version(previous))
            return false;
        strcpy(s->cleanup_token, text(v, "cleanup_token"));
        strcpy(s->previous, previous);
        s->reclaim_mib = get(v, "reclaim_mib")->valueint;
    }
    if(number(get(v, "retry_after"))) s->retry_after = get(v, "retry_after")->valueint;
    s->cleaned     = cJSON_IsTrue(get(v, "cleaned"));
    s->installable = !s->missing_mib && i == OTA_VERIFIED && *current && cJSON_IsTrue(get(v, "installable"));
    s->phase       = (ota_phase_t)i;
    return true;
}

static bool start(ota_data_t * s, ota_op_t op)
{
#if defined(PGS_SETTING_DEVICE_POWER) && !defined(PGS_SETTING_TESTS_ONLY)
    char * tool = "/usr/bin/pgs-ota";
#else
    char * tool = getenv("PGS_OTA_TEST_TOOL");
    if(!tool || tool[0] != '/' || !strcmp(tool, "/usr/bin/pgs-ota")) return false;
#endif
    char * argv[] = {tool, "request", NULL};
    char req[192];
    if(op == OTA_RELEASE) {
        if(!sha(s->cleanup_token)) return false;
        snprintf(req, sizeof(req), "{\"op\":\"release\",\"token\":\"%s\"}\n", s->cleanup_token);
    } else if(op == OTA_INSTALL) {
        if(!s->installable || !sha(s->token) || !packages_version(s->version)) return false;
        snprintf(req, sizeof(req), "{\"op\":\"install\",\"token\":\"%s\",\"confirm\":\"%s\"}\n", s->token, s->version);
    } else if(op == OTA_DOWNLOAD) {
        if(s->missing_mib || !sha(s->token)) return false;
        snprintf(req, sizeof(req), "{\"op\":\"download\",\"token\":\"%s\"}\n", s->token);
    } else
        snprintf(req, sizeof(req), "{\"op\":\"%s\"}\n", op == OTA_CHECK ? "check" : "status");
    s->job = package_run(argv, req, op != OTA_STATUS);
    return s->job != NULL;
}

static bool poll_job(ota_data_t * s)
{
    const char * data = NULL;
    int rc            = package_result(s->job, false, &data);
    if(!rc) return false;
    cJSON * obj =
        (!*data || strlen(data) > 4096 || strstr(data, "\\u0000")) ? NULL : cJSON_ParseWithOpts(data, NULL, true);
    ota_data_t next = {0};
    if(rc != 1 || !object(obj) || !cJSON_IsTrue(get(obj, "ok")) || !parse(&next, get(obj, "result"))) {
        next       = (ota_data_t){.phase = OTA_ERROR};
        next.error = rc == -3 ? "此系统没有在线更新服务" : failure(text(obj, "error"));
    }
    cJSON_Delete(obj);
    package_release(&s->job);
    *s = next;
    return true;
}
static void close_job(ota_data_t * s)
{
    package_release(&s->job);
}
const ota_backend_t ota_provider = {.start = start, .poll = poll_job, .close = close_job};
