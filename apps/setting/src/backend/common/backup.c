/* A bounded, non-interactive client. Only the keyboard owns the archive and policy. */
#include "backend/backup_backend.h"
#include "package_protocol.h"
#include <stdio.h>
#include <stdlib.h>

static const char * const verbs[] = {NULL,        "list",    "verify", "preview", "create",
                                     "configure", "protect", "delete", "queue",   "cancel"};

static bool copy_field(char * out, size_t cap, const char * in)
{
    if(strlen(in) >= cap) return false;
    for(const unsigned char * s = (const unsigned char *)in; *s; ++s)
        if(*s < 32 || *s == 127) return false;
    strcpy(out, in);
    return true;
}
#define COPY(dest, value) copy_field(dest, sizeof(dest), value)

static bool record_id(const char * s)
{
    return strlen(s) == 29 && strspn(s, "0123456789") == 12 && s[12] == '-' && strspn(s + 13, hex) == 16;
}

static bool integer(const cJSON * v, uint64_t max)
{
    return cJSON_IsNumber(v) && v->valuedouble >= 0 && v->valuedouble <= (double)max &&
           (double)(uint64_t)v->valuedouble == v->valuedouble;
}

static bool group_id(const char * key)
{
    static const char * const known[] = {"system",  "clock",          "proxy",          "wifi",         "sources",
                                         "saves",   "app.menu",       "app.pomodoro",   "app.keyboard", "app.quota",
                                         "app.nes", "app.helloworld", "app.flappybird", "app.sushi"};
    for(size_t i = 0; i < sizeof(known) / sizeof(known[0]); i++)
        if(!strcmp(known[i], key)) return true;
    return false;
}

static bool read_schedule(backup_schedule_t * cfg, const cJSON * v)
{
    const cJSON *days = get(v, "days"), *day;
    if(!object(v) || !sha(text(v, "token")) || !cJSON_IsBool(get(v, "enabled")) || !integer(get(v, "minute"), 1439) ||
       !integer(get(v, "keep"), 30) || !get(v, "keep")->valueint || !cJSON_IsArray(days) || !cJSON_GetArraySize(days))
        return false;
    *cfg = (backup_schedule_t){.enabled = cJSON_IsTrue(get(v, "enabled")),
                               .minute  = get(v, "minute")->valueint,
                               .keep    = get(v, "keep")->valueint};
    cJSON_ArrayForEach(day, days)
    {
        if(!integer(day, 6) || (cfg->days & (1 << day->valueint))) return false;
        cfg->days |= 1 << day->valueint;
    }
    const char * result = text(v, "result");
    if(!strcmp(result, "failed")) cfg->result = "上次备份失败";
    if(!strcmp(result, "unchanged")) cfg->result = "内容无变化";
    if(!strcmp(result, "cleanup_pending")) cfg->result = "待清理旧备份";
    if(integer(get(v, "lastSuccess"), UINT32_MAX)) cfg->success = (uint64_t)get(v, "lastSuccess")->valuedouble;
    return COPY(cfg->token, text(v, "token")) && COPY(cfg->next, text(v, "next"));
}

static bool list_response(backup_data_t * b, const cJSON * v)
{
    const cJSON *rows = get(v, "rows"), *groups = get(v, "groups"), *restore = get(v, "restore"), *r;
    if(!integer(get(v, "format"), 1) || get(v, "format")->valueint != 1 || !cJSON_IsArray(rows) ||
       cJSON_GetArraySize(rows) > BK_ROWS || !cJSON_IsBool(get(v, "more")) || !cJSON_IsArray(groups) ||
       cJSON_GetArraySize(groups) > BK_GROUPS || !object(restore) || !cJSON_IsArray(get(v, "invalid")) ||
       !integer(get(v, "free"), 1ULL << 48) || !read_schedule(&b->schedule, get(v, "schedule")))
        return false;
    b->count = b->group_count = 0;
    b->more                   = cJSON_IsTrue(get(v, "more"));
    b->free_bytes             = (uint64_t)get(v, "free")->valuedouble;
    b->invalid                = cJSON_GetArraySize(get(v, "invalid")) > 0;
    b->queued                 = false;
    b->pending[0]             = 0;
    b->restore                = NULL;
    const char * status       = text(restore, "status");
    if(!strcmp(status, "queued") || !strcmp(status, "applying")) {
        if(!record_id(text(restore, "id"))) return false;
        strcpy(b->pending, text(restore, "id"));
        b->queued  = !strcmp(status, "queued");
        b->restore = b->queued ? "待重启恢复" : "待核对恢复结果";
    } else if(!strcmp(status, "failed"))
        b->restore = "恢复失败，请核对";
    else if(!strcmp(status, "restored"))
        b->restore = "上次恢复已完成";
    else if(*status && strcmp(status, "cancelled"))
        return false;
    cJSON_ArrayForEach(r, rows)
    {
        backup_record_t * e = &b->records[b->count++];
        *e                  = (backup_record_t){0};
        if(!object(r) || !record_id(text(r, "id")) || !COPY(e->id, text(r, "id")) || !COPY(e->kind, text(r, "kind")))
            return false;
        if((e->damaged = !strcmp(e->kind, "damaged"))) continue;
        if((strcmp(e->kind, "manual") && strcmp(e->kind, "auto") && strcmp(e->kind, "undo")) ||
           !cJSON_IsString(get(r, "name")) || !COPY(e->name, text(r, "name")) || !cJSON_IsBool(get(r, "protected")) ||
           !integer(get(r, "created"), UINT32_MAX) || !integer(get(r, "bytes"), 32 << 20))
            return false;
        e->created = (uint64_t)get(r, "created")->valuedouble;
        e->bytes   = (uint64_t)get(r, "bytes")->valuedouble;
        e->locked  = cJSON_IsTrue(get(r, "protected"));
    }
    cJSON_ArrayForEach(r, groups)
    {
        if(!cJSON_IsString(r) || !group_id(r->valuestring) || !COPY(b->groups[b->group_count], r->valuestring))
            return false;
        b->group_count++;
    }
    return !b->more || b->count > 0;
}

static bool append_scope(backup_grant_t * g, const cJSON * array, const char * prefix)
{
    const cJSON * a;
    if(!cJSON_IsArray(array)) return false;
    cJSON_ArrayForEach(a, array)
    {
        if(!cJSON_IsString(a) || !valid_id(a->valuestring)) return false;
        size_t n  = strlen(g->scope);
        int count = snprintf(g->scope + n, sizeof(g->scope) - n, "  %s%s", prefix, a->valuestring);
        if(count < 0 || (size_t)count >= sizeof(g->scope) - n) return false;
    }
    return true;
}

static bool preview(backup_data_t * b, const cJSON * v)
{
    const cJSON *trust = get(v, "trust"), *t;
    if((cJSON_GetArraySize(trust) && strcmp(text(v, "key"), "sources")) || !sha(text(v, "token")) ||
       strcmp(text(v, "key"), b->items[b->index].key) || !cJSON_IsBool(get(v, "same")) ||
       !cJSON_IsBool(get(v, "replace")) || !cJSON_IsArray(trust) || cJSON_GetArraySize(trust) > BK_TRUST)
        return false;
    b->same        = cJSON_IsTrue(get(v, "same"));
    b->replace     = cJSON_IsTrue(get(v, "replace"));
    b->grant_count = 0;
    strcpy(b->token, text(v, "token"));
    cJSON_ArrayForEach(t, trust)
    {
        backup_grant_t * g = &b->grants[b->grant_count++];
        if(!object(t) || !source_id_valid(text(t, "id")) || !sha(text(t, "fingerprint")) ||
           !cJSON_IsBool(get(t, "enabled")) || !cJSON_IsBool(get(t, "allow_new")))
            return false;
        strcpy(g->id, text(t, "id"));
        strcpy(g->fingerprint, text(t, "fingerprint"));
        snprintf(g->scope, sizeof(g->scope), "%s%s%s", cJSON_IsTrue(get(t, "enabled")) ? "已启用" : "已停用",
                 cJSON_IsTrue(get(t, "allow_new")) ? " · 允许新增应用" : "",
                 cJSON_GetArraySize(get(t, "apps")) ? "" : " · 无指定应用");
        if(!append_scope(g, get(t, "apps"), "") || !append_scope(g, get(t, "systems"), "系统：")) return false;
    }
    return true;
}

static bool response(backup_data_t * b, const cJSON * v)
{
    if(!object(v)) return false;
    const char * status = text(v, "status");
    switch(b->op) {
        case BK_LIST: return list_response(b, v);
        case BK_VERIFY: {
            const cJSON *items = get(v, "items"), *e;
            if(strcmp(text(v, "id"), b->records[b->selected].id) || !cJSON_IsArray(items) ||
               cJSON_GetArraySize(items) > BK_ITEMS || !cJSON_GetArraySize(items))
                return false;
            b->item_count = 0;
            cJSON_ArrayForEach(e, items)
            {
                backup_item_t * item = &b->items[b->item_count++];
                if(!object(e) || !*text(e, "key") || !COPY(item->key, text(e, "key")) ||
                   !integer(get(e, "size"), 2 << 20))
                    return false;
                item->bytes = get(e, "size")->valueint;
            }
            return true;
        }
        case BK_PREVIEW: return preview(b, v);
        case BK_QUEUE: return !strcmp(status, "queued");
        case BK_CANCEL: return !strcmp(status, "cancelled");
        case BK_SAVE: return !strcmp(status, "saved");
        case BK_DELETE: return !strcmp(status, "deleted");
        case BK_LOCK:
            return !strcmp(text(v, "id"), b->records[b->selected].id) && cJSON_IsBool(get(v, "protected")) &&
                   !!cJSON_IsTrue(get(v, "protected")) != b->records[b->selected].locked;
        case BK_CREATE: return record_id(text(v, "id")) && !strcmp(text(v, "kind"), "manual");
        default: return false;
    }
}

static bool fill(backup_data_t * b, cJSON * obj)
{
    backup_op_t op            = b->op;
    const backup_record_t * e = &b->records[b->selected];
    if(!cJSON_AddStringToObject(obj, "op", verbs[op])) return false;
    if(op == BK_LIST) return cJSON_AddStringToObject(obj, "before", b->before);
    if(op == BK_CREATE) {
        cJSON * groups = cJSON_AddArrayToObject(obj, "groups");
        if(!groups || !cJSON_AddStringToObject(obj, "name", "")) return false;
        for(int i = 0; i < b->group_count; i++)
            if(b->include[i] && !cJSON_AddItemToArray(groups, cJSON_CreateString(b->groups[i]))) return false;
        return cJSON_GetArraySize(groups) > 0;
    }
    if(op == BK_SAVE) {
        backup_schedule_t * cfg = &b->schedule;
        cJSON * days            = cJSON_AddArrayToObject(obj, "days");
        if(!days) return false;
        for(int i = 0; i < 7; i++)
            if((cfg->days & (1 << i)) && !cJSON_AddItemToArray(days, cJSON_CreateNumber(i))) return false;
        return cJSON_AddBoolToObject(obj, "enabled", cfg->enabled) &&
               cJSON_AddNumberToObject(obj, "minute", cfg->minute) && cJSON_AddNumberToObject(obj, "keep", cfg->keep) &&
               cJSON_AddStringToObject(obj, "token", cfg->token);
    }
    if(!cJSON_AddStringToObject(obj, "id", op == BK_CANCEL ? b->pending : e->id)) return false;
    if(op == BK_LOCK) return cJSON_AddBoolToObject(obj, "value", !e->locked);
    if(op == BK_DELETE) return cJSON_AddStringToObject(obj, "confirm", e->id);
    if((op == BK_PREVIEW || op == BK_QUEUE) && !cJSON_AddNumberToObject(obj, "index", b->index)) return false;
    if(op == BK_QUEUE)
        return cJSON_AddStringToObject(obj, "token", b->token) &&
               cJSON_AddStringToObject(obj, "confirm", b->items[b->index].key);
    return true;
}

static bool start(backup_data_t * b)
{
#if defined(PGS_SETTING_DEVICE_POWER) && !defined(PGS_SETTING_TESTS_ONLY)
    char * tool = "/usr/bin/pgs-backup";
#else
    /* Never fall back to the computer's system tools in the simulator. */
    char * tool = getenv("PGS_BACKUP_TEST_TOOL");
    if(!tool || tool[0] != '/' || !strcmp(tool, "/usr/bin/pgs-backup")) return false;
#endif
    cJSON * obj = cJSON_CreateObject();
    char request[1900];
    char * argv[] = {tool, "request", NULL};
    if(obj && fill(b, obj) && cJSON_PrintPreallocated(obj, request, sizeof(request) - 1, false)) {
        strcat(request, "\n");
        b->job = package_run(argv, request, b->op >= BK_CREATE);
    }
    cJSON_Delete(obj);
    return b->job != NULL;
}

static const char * failure(const char * code)
{
    if(!strcmp(code, "CHANGED")) return "配置已变化，请刷新";
    if(!strcmp(code, "BUSY")) return "设备正忙，请稍后刷新";
    if(!strcmp(code, "NOT_MOUNTED")) return "用户存储未就绪";
    if(!strcmp(code, "NO_SPACE")) return "存储空间不足";
    if(!strcmp(code, "TRUST_EXISTS")) return "不能覆盖现有信任";
    if(!strcmp(code, "INCOMPATIBLE")) return "版本或公钥不匹配";
    if(!strcmp(code, "PROTECTED")) return "备份受保护";
    if(!strcmp(code, "MISMATCH") || !strcmp(code, "CORRUPT")) return "备份校验失败";
    if(!strcmp(code, "UNSUPPORTED")) return "固件不支持机内备份";
    if(!strcmp(code, "SAME")) return "当前内容已相同";
    return "结果未确认，请刷新核对";
}

static bool poll_job(backup_data_t * b)
{
    const char * data = NULL;
    int result        = package_result(b->job, false, &data);
    if(!result) return false;
    cJSON * obj =
        (!*data || strlen(data) > 131072 || strstr(data, "\\u0000")) ? NULL : cJSON_ParseWithOpts(data, NULL, true);
    b->error = "结果未确认，请刷新核对";
    if(result == -3)
        b->error = "固件不支持机内备份";
    else if(object(obj) && cJSON_IsFalse(get(obj, "ok")))
        b->error = failure(text(obj, "error"));
    else if(result == 1 && object(obj) && cJSON_IsTrue(get(obj, "ok")) && response(b, get(obj, "result")))
        b->error = NULL;
    cJSON_Delete(obj);
    package_release(&b->job);
    return true;
}

static void close_job(backup_data_t * b)
{
    package_release(&b->job);
}
const backup_backend_t backup_provider = {.start = start, .poll = poll_job, .close = close_job};
