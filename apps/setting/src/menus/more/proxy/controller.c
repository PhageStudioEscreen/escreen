#include "settings_model.h"
#include "core/network_form.h"

#include <string.h>

const char * proxy_type_name(pgs_proxy_type_t type)
{
    switch(type) {
        case PGS_PROXY_HTTP: return "HTTP/HTTPS";
        case PGS_PROXY_SOCKS5: return "SOCKS5";
        case PGS_PROXY_MIXED: return "Mixed";
        default: return "未知类型";
    }
}

const char * proxy_error(const char * code)
{
    static const struct
    {
        const char *code, *text;
    } errors[] = {{"InvalidChange", "请检查地址和端口"},
                  {"Conflict", "配置已变化，请重新确认"},
                  {"ReadOnly", "当前配置只读"},
                  {"AccessDenied", "没有访问权限"},
                  {"WriteFailed", "保存失败，请重试"},
                  {"CommitUncertain", "正在确认保存结果"},
                  {"Offline", "系统服务不可用"},
                  {"NotReady", "系统服务正在准备"},
                  {"Unsupported", "当前系统不支持此功能"},
                  {"StorageError", "无法读取代理配置"},
                  {"UnsupportedSchema", "无法识别配置格式"},
                  {"Busy", "正在检测，请稍后重试"},
                  {"ProbeFailed", "网络检测服务不可用"},
                  {"NetworkUnavailable", "网络不可用，请检查连接"},
                  {"DnsFailed", "无法解析代理服务器地址"},
                  {"Timeout", "连接超时"},
                  {"ConnectionFailed", "无法连接代理服务器"},
                  {"AuthRequired", "此代理需要身份认证"},
                  {"ProxyDenied", "代理服务器拒绝连接"},
                  {"ProtocolError", "请检查代理类型和端口"},
                  {"TargetUnavailable", "测试网站响应异常"},
                  {"CertificateError", "安全证书验证失败"},
                  {"ClockOrValidity", "请检查时间和证书有效期"},
                  {"TlsError", "安全连接建立失败"}};
    for(unsigned i = 0; i < sizeof(errors) / sizeof(errors[0]); i++)
        if(!strcmp(code, errors[i].code)) return errors[i].text;
    return "操作未完成，请重试";
}

static bool same(const pgs_proxy_config_t * a, const pgs_proxy_config_t * b)
{
    return a->enabled == b->enabled && a->type == b->type && a->port == b->port && !strcmp(a->host, b->host);
}

bool proxy_dirty(const settings_proxy_t * p)
{
    /* Even hidden edits must not disappear without a discard decision. */
    return !same(&p->draft, &p->base.config);
}

const char * proxy_summary(const settings_proxy_t * p)
{
    if(p->operation == PROXY_READING) return "读取中…";
    if(!p->known) return p->notice ? p->notice : "服务不可用";
    return p->base.config.enabled ? proxy_type_name(p->base.config.type) : "已关闭";
}

static void release(settings_model_t * m)
{
    settings_proxy_t * p = &m->proxy;
    if(p->job) m->backend->proxy->release(p->job);
    p->job       = NULL;
    p->operation = PROXY_IDLE;
}

static void invalidate(settings_model_t * m)
{
    settings_proxy_t * p = &m->proxy;
    if(p->operation == PROXY_TESTING) release(m);
    if(p->watching && m->backend->proxy->unwatch) m->backend->proxy->unwatch(p->watch);
    p->watching   = false;
    p->result     = PROXY_UNTESTED;
    p->elapsed_ms = 0;
    p->failure    = NULL;
}

void proxy_close(settings_model_t * m)
{
    invalidate(m);
    release(m);
}

static void read_snapshot(settings_model_t * m)
{
    settings_proxy_t * p = &m->proxy;
    p->job               = m->backend->proxy ? m->backend->proxy->read() : NULL;
    p->operation         = p->job ? PROXY_READING : PROXY_IDLE;
    p->known             = false;
    p->notice            = p->job ? NULL : proxy_error(m->backend->proxy ? "Offline" : "Unsupported");
}

void proxy_read(settings_model_t * m)
{
    proxy_close(m);
    pgs_proxy_snapshot_t last = m->proxy.base;
    m->proxy                  = (settings_proxy_t){.base = last, .draft = last.config};
    /* Fast navigation can pass straight through More without rendering a
     * frame. Do not start an extra summary request in that case. */
    if(m->page == PAGE_MORE)
        m->proxy.operation = PROXY_READING;
    else
        read_snapshot(m);
}

static void saved(settings_model_t * m, const pgs_proxy_snapshot_t * snapshot)
{
    settings_proxy_t * p = &m->proxy;
    if(!same(&p->draft, &snapshot->config)) invalidate(m);
    p->base          = *snapshot;
    p->draft         = snapshot->config;
    p->confirm       = 0;
    p->saved         = true;
    p->notice        = "已保存，重新打开应用后生效";
    p->known         = true;
    p->focus         = p->draft.enabled ? PROXY_TEST : PROXY_SWITCH;
    m->data.feedback = FEEDBACK_SAVED;
}

static void received(settings_model_t * m, const pgs_proxy_snapshot_t * snapshot)
{
    settings_proxy_t * p    = &m->proxy;
    proxy_recovery_t reason = p->recovery;
    p->recovery             = PROXY_FRESH;
    /* A disabled request is stored with the previous server, not zeroes. */
    pgs_proxy_config_t expected = p->draft.enabled ? p->draft : p->base.config;
    expected.enabled            = p->draft.enabled;
    p->known                    = true;
    p->base                     = *snapshot;
    if(reason == PROXY_FRESH) {
        p->draft = snapshot->config;
        p->focus = !p->base.writable && p->draft.enabled ? PROXY_TEST : PROXY_SWITCH;
    } else if(reason == PROXY_UNCERTAIN && same(&snapshot->config, &expected)) {
        saved(m, snapshot);
        p->notice = "已核对，配置与提交内容一致";
    } else {
        p->notice = reason == PROXY_CONFLICT ? "配置已变化，请重新确认" : "回读不一致，请重新确认";
        p->focus  = PROXY_SWITCH;
    }
}

bool proxy_tick(settings_model_t * m, uint32_t elapsed)
{
    settings_proxy_t * p      = &m->proxy;
    const proxy_backend_t * b = m->backend->proxy;
    bool changed              = false;
    if(p->operation == PROXY_READING && !p->job) {
        read_snapshot(m);
        changed = true;
    }
    if(!b) return changed;
    if((p->operation == PROXY_TESTING || p->result != PROXY_UNTESTED) &&
       (m->data.audio_suspended || (p->watching && b->changed(p->watch)))) {
        invalidate(m);
        changed = true;
    }
    pgs_proxy_event_t event;
    if(!p->job || !b->poll(p->job, &event, elapsed)) return changed;
    proxy_operation_t op = p->operation;
    release(m);
    bool ok = !strcmp(event.result, "OK");
    if(op == PROXY_TESTING) {
        p->result     = ok ? PROXY_SUCCESS : PROXY_FAILURE;
        p->elapsed_ms = ok ? event.elapsed_ms : 0;
        p->failure    = ok ? NULL : proxy_error(event.result);
    } else if(op == PROXY_READING) {
        if(ok)
            received(m, &event.snapshot);
        else
            p->notice = proxy_error(event.result);
    } else if(ok) {
        saved(m, &event.snapshot);
    } else if(!strcmp(event.result, "Conflict") || !strcmp(event.result, "CommitUncertain")) {
        p->recovery = !strcmp(event.result, "Conflict") ? PROXY_CONFLICT : PROXY_UNCERTAIN;
        read_snapshot(m);
    } else {
        p->notice = proxy_error(event.result);
    }
    return true;
}

static void edited(settings_model_t * m)
{
    invalidate(m);
    m->proxy.notice = NULL;
    m->proxy.saved  = false;
}

bool proxy_selectable(const settings_proxy_t * p, int id)
{
    if(p->operation == PROXY_READING || p->operation == PROXY_SAVING) return false;
    if(!p->known) return id == PROXY_RELOAD;
    if(id == PROXY_TEST) return p->draft.enabled && p->operation != PROXY_TESTING;
    if(!p->base.writable) return false;
    if(id == PROXY_SWITCH) return true;
    /* When already disabled the service cannot persist server-only edits. */
    if(id == PROXY_SAVE)
        return (p->draft.enabled || p->base.config.enabled) && proxy_dirty(p) && p->operation != PROXY_TESTING;
    return p->draft.enabled && id >= PROXY_TYPE && id <= PROXY_PORT;
}

static bool select_item(settings_model_t * m, int id)
{
    settings_proxy_t * p = &m->proxy;
    if(p->confirm) return ip_confirm_select(&p->confirm, id);
    if(p->panel == PROXY_PICKER) {
        if(id < PROXY_CHOICE || id > PROXY_CHOICE + PGS_PROXY_MIXED) return false;
        p->choice = id - PROXY_CHOICE;
        return true;
    }
    if(p->panel != PROXY_FORM || !proxy_selectable(p, id)) return false;
    p->focus = id;
    return true;
}

static void run_action(settings_model_t * m, bool testing)
{
    settings_proxy_t * p      = &m->proxy;
    const proxy_backend_t * b = m->backend->proxy;
    pgs_proxy_config_t config = p->draft.enabled ? p->draft : (pgs_proxy_config_t){0};
    p->saved                  = false;
    p->notice                 = NULL;
    if(!pgs_proxy_valid(&config)) {
        p->notice = proxy_error("InvalidChange");
        p->focus  = *config.host ? PROXY_PORT : PROXY_HOST;
        return;
    }
    if(testing) {
        invalidate(m);
        p->watch     = b->watch ? b->watch() : -1;
        p->watching  = p->watch >= 0;
        p->job       = b->test(&config);
        p->operation = PROXY_TESTING;
    } else {
        p->job       = b->save(&p->base, &config);
        p->operation = PROXY_SAVING;
    }
    if(!p->job) {
        if(testing) invalidate(m);
        p->operation = PROXY_IDLE;
        p->notice    = proxy_error("Offline");
    }
}

static bool back(settings_model_t * m)
{
    settings_proxy_t * p = &m->proxy;
    if(p->operation == PROXY_SAVING) return true;
    if(p->panel != PROXY_FORM) {
        p->panel = PROXY_FORM;
        return true;
    }
    if(p->operation == PROXY_TESTING) invalidate(m);
    if(proxy_dirty(p)) {
        p->confirm = IP_KEEP_EDITING;
        return true;
    }
    return false;
}

static bool input(settings_model_t * m, settings_key_t key)
{
    settings_proxy_t * p = &m->proxy;
    if(p->confirm) return !ip_confirm_discard(&p->confirm, key);
    if(key == NAV_BACK) return back(m);
    if(p->operation == PROXY_SAVING || p->operation == PROXY_READING) return true;
    if(!p->known) {
        if(key == NAV_ENTER || key == NAV_SCAN) read_snapshot(m);
        return true;
    }
    int step = key == NAV_UP || key == NAV_LEFT ? -1 : 1;
    if(p->panel == PROXY_PICKER) {
        if(key == NAV_ENTER) {
            if((int)p->draft.type != p->choice) {
                p->draft.type = p->choice;
                edited(m);
            }
            p->panel = PROXY_FORM;
        } else if(key != NAV_SCAN)
            p->choice = settings_cycle(p->choice, 3, step);
        return true;
    }
    if(p->panel == PROXY_INPUT || key == NAV_SCAN) return true;
    if(key == NAV_UP || key == NAV_DOWN) {
        int next = p->focus;
        for(int i = 0; i < PROXY_ACTIONS; i++) {
            next = settings_cycle(next, PROXY_ACTIONS, step);
            if(select_item(m, next)) break;
        }
        return true;
    }
    if(key != NAV_ENTER && p->focus >= PROXY_TEST) {
        select_item(m, key == NAV_LEFT ? PROXY_TEST : PROXY_SAVE);
        return true;
    }
    if(!proxy_selectable(p, p->focus)) return true;
    if(p->focus == PROXY_SWITCH) {
        bool enabled = key == NAV_ENTER ? !p->draft.enabled : key == NAV_RIGHT;
        if(enabled != p->draft.enabled) {
            p->draft.enabled = enabled;
            edited(m);
        }
    } else if(p->focus == PROXY_TEST || p->focus == PROXY_SAVE) {
        run_action(m, p->focus == PROXY_TEST);
    } else if(key != NAV_LEFT) {
        if(p->operation == PROXY_TESTING) invalidate(m);
        p->choice = p->draft.type;
        p->panel  = p->focus == PROXY_TYPE ? PROXY_PICKER : PROXY_INPUT;
    }
    return true;
}

const settings_controller_t proxy_controller = {
    .enter = proxy_read, .input = input, .select = select_item, .tick = proxy_tick};

const char * proxy_submit(settings_model_t * m, const char * text)
{
    settings_proxy_t * p = &m->proxy;
    if(!text || p->panel != PROXY_INPUT || !p->base.writable) return "无法编辑";
    pgs_proxy_config_t next = p->draft;
    if(p->focus == PROXY_HOST) {
        if(strlen(text) >= sizeof(next.host)) return "地址最多 253 个字符";
        strcpy(next.host, text);
        /* Validate a single field even when the other one is still blank. */
        pgs_proxy_config_t check = next;
        if(!check.port) check.port = 1;
        if(!pgs_proxy_valid(&check)) return "请输入有效的 IPv4 地址或域名";
    } else if(p->focus == PROXY_PORT) {
        if(!*text || strlen(text) > 5 || text[strspn(text, "0123456789")]) return "请输入 1 到 65535 的整数";
        unsigned port = 0;
        for(const char * c = text; *c; c++) port = port * 10 + (*c - '0');
        if(!port || port > 65535) return "端口范围为 1 到 65535";
        next.port = port;
    } else
        return "无法编辑";
    if(!same(&p->draft, &next)) {
        p->draft = next;
        edited(m);
    }
    p->panel = PROXY_FORM;
    return NULL;
}
