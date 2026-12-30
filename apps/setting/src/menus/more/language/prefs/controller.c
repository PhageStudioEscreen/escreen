#include "settings_model.h"

#include <string.h>

unsigned clock_zone_index(const char * id)
{
    if(id)
        for(unsigned i = 0; i < ZONE_COUNT; i++)
            if(!strcmp(id, clock_zone_id(i))) return i;
    return ZONE_UNKNOWN;
}

unsigned clock_effective(const settings_model_t * m)
{
    const clock_page_t * c = &m->clock;
    return c->known && c->base.applied ? clock_zone_index(c->base.timezone) : m->data.clock.local_zone;
}

bool clock_writable(const settings_model_t * m)
{
    const clock_page_t * c = &m->clock;
    return c->known && c->base.writable && !c->job && m->data.clock.mode == CLOCK_OBSERVED;
}

static const char * error_text(const char * code)
{
    static const struct
    {
        const char *code, *message;
    } errors[] = {{"Offline", "服务离线 · 只读"},       {"Unsupported", "系统不支持修改时间显示"},
                  {"AccessDenied", "无访问权限"},       {"ReadOnly", "当前配置只读"},
                  {"NotReady", "服务尚未就绪"},         {"ZoneUnavailable", "时区数据不可用"},
                  {"StorageError", "无法读取时间配置"}, {"UnsupportedSchema", "时间配置版本不支持"},
                  {"WriteFailed", "保存失败，请重试"},  {"InvalidChange", "时区或时制无效"}};
    for(unsigned i = 0; i < sizeof(errors) / sizeof(errors[0]); i++)
        if(!strcmp(code, errors[i].code)) return errors[i].message;
    return "操作未完成，请重试";
}

const char * clock_notice(const settings_model_t * m)
{
    const clock_page_t * c = &m->clock;
    if(c->operation == CLOCK_WRITING) return "正在保存…";
    if(c->operation == CLOCK_VERIFYING) return "正在核实配置…";
    if(c->operation == CLOCK_LOADING) return "正在读取…";
    if(c->notice) return c->notice;
    if(c->known && !c->base.applied) return "已保存，时区尚未生效";
    if(c->known && !c->base.writable) return "当前配置只读";
    return NULL;
}

void clock_close(settings_model_t * m)
{
    clock_job_release(m->clock.job);
    m->clock.job       = NULL;
    m->clock.operation = CLOCK_IDLE;
}

void clock_reload(settings_model_t * m)
{
    clock_page_t * c = &m->clock;
    if(c->job) return;
    m->data.request_info = true;
    c->notice_ms         = 0;
    c->job               = clock_job_start(m->backend->clock, NULL, NULL);
    if(!c->job) {
        c->known     = false;
        c->notice    = error_text("Offline");
        c->operation = CLOCK_IDLE;
        return;
    }
    c->operation = c->check == CLOCK_NORMAL ? CLOCK_LOADING : CLOCK_VERIFYING;
}

static void accept(settings_model_t * m)
{
    clock_page_t * c     = &m->clock;
    c->edit              = 0;
    c->detail            = false;
    c->notice            = "已保存并生效";
    c->notice_ms         = 1500;
    m->data.request_info = true;
    m->data.feedback     = FEEDBACK_SAVED;
}

void clock_commit(settings_model_t * m)
{
    clock_page_t * c = &m->clock;
    if(!clock_writable(m)) return;
    pgs_clock_snapshot_t draft = c->base;
    if(c->edit == CLOCK_ZONE) {
        if(c->zone >= ZONE_COUNT || !m->data.clock.available[c->zone]) {
            c->notice = "缺少时区数据";
            return;
        }
        strcpy(draft.timezone, clock_zone_id(c->zone));
    } else if(c->edit == CLOCK_FORMAT)
        draft.hour_24 = c->draft_hour_24;
    else
        return;
    if(c->base.applied && draft.hour_24 == c->base.hour_24 && !strcmp(draft.timezone, c->base.timezone)) {
        c->detail = false;
        c->edit   = 0;
        c->notice = NULL;
        return;
    }
    c->notice_ms = 0;
    c->job       = clock_job_start(m->backend->clock, &c->base, &draft);
    if(c->job)
        c->operation = CLOCK_WRITING;
    else
        c->notice = "无法启动保存，请重试";
}

static void receive(settings_model_t * m, clock_operation_t op, const clock_reply_t * reply)
{
    clock_page_t * c = &m->clock;
    c->notice        = NULL;
    if(strcmp(reply->result, "OK")) {
        if(op == CLOCK_WRITING && (!strcmp(reply->result, "Conflict") || !strcmp(reply->result, "CommitUncertain"))) {
            c->check = !strcmp(reply->result, "Conflict") ? CLOCK_CONFLICT : CLOCK_UNCERTAIN;
            clock_reload(m);
            return;
        }
        c->notice = error_text(reply->result);
        if(op != CLOCK_WRITING || strcmp(reply->result, "WriteFailed")) {
            c->known             = false;
            m->data.request_info = true;
        }
        return;
    }
    unsigned id = clock_zone_index(reply->snapshot.timezone);
    if(id == ZONE_UNKNOWN) {
        c->known  = false;
        c->notice = error_text("Unsupported");
        return;
    }
    clock_check_t why = c->check;
    c->base           = reply->snapshot;
    c->known          = true;
    c->twelve         = !c->base.hour_24;
    if(!c->edit) c->zone = id;
    if(!c->base.applied) {
        /* Verify once; a saved rule is not proof of a live zone. */
        if(op != CLOCK_VERIFYING) {
            c->check = CLOCK_NOT_APPLIED;
            clock_reload(m);
        } else {
            c->check  = CLOCK_NORMAL;
            c->notice = "已保存，时区尚未生效";
        }
        return;
    }
    c->check = CLOCK_NORMAL;
    if(!m->backend->stage) m->data.clock.local_zone = id;
    if(op == CLOCK_WRITING) {
        accept(m);
    } else if(why == CLOCK_CONFLICT) {
        c->notice = "配置已变化，请重新确认";
    } else if(why == CLOCK_UNCERTAIN || (why == CLOCK_NOT_APPLIED && c->edit)) {
        bool matches = c->edit == CLOCK_ZONE ? id == c->zone : c->base.hour_24 == c->draft_hour_24;
        if(matches) {
            accept(m);
            c->notice = "已核实，配置已生效";
        } else
            c->notice = "回读不一致，请重新确认";
    } else if(c->edit)
        c->notice = "已重新读取，请确认";
}

bool clock_poll(settings_model_t * m, uint32_t elapsed)
{
    clock_page_t * c = &m->clock;
    if(c->notice_ms) {
        c->notice_ms = elapsed >= c->notice_ms ? 0 : c->notice_ms - elapsed;
        if(!c->notice_ms) {
            c->notice = NULL;
            return true;
        }
    }
    clock_reply_t reply;
    if(!clock_job_poll(c->job, &reply)) return false;
    clock_operation_t op = c->operation;
    clock_close(m);
    receive(m, op, &reply);
    return true;
}
