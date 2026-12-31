#include "settings_model.h"
#include "core/network_form.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>

static settings_model_t m;
static settings_proxy_t * const p = &m.proxy;
static int proxy_id;

static void key(settings_key_t k)
{
    assert(settings_input(&m, k));
}

static void tap(int id)
{
    assert(settings_select(&m, id));
    key(NAV_ENTER);
}

static void settle(void)
{
    assert(settings_tick(&m, 4000));
    assert(!p->job && p->operation == PROXY_IDLE);
}

static void env(const char * name, const char * value)
{
    assert(!(value ? setenv(name, value, 1) : unsetenv(name)));
}

static void enter(void)
{
    assert(m.page == PAGE_MORE);
    tap(proxy_id);
    assert(m.page == PAGE_PROXY && p->operation == PROXY_READING);
    settle();
}

static void leave(void)
{
    key(NAV_BACK);
    assert(m.page == PAGE_MORE && m.tile == proxy_id);
    settle();
}

static void edit(int id, const char * value)
{
    tap(id);
    assert(p->panel == PROXY_INPUT && !proxy_submit(&m, value));
    assert(p->panel == PROXY_FORM);
}

static void check_navigation(void)
{
    settings_init(&m);
    int home = 0;
    while(home < HOME_COUNT && settings_home[home] != PAGE_MORE) home++;
    tap(home);
    assert(m.page == PAGE_MORE && TILE_COUNT == 4 && HOME_COUNT == 10);
    assert(!settings_select(&m, 7) && !settings_item(&m, 7).label);
    const settings_page_t expected[] = {PAGE_ABOUT, PAGE_LANGUAGE, PAGE_PROXY, PAGE_STORAGE,
                                        PAGE_OTA,   PAGE_BACKUP,   PAGE_SYSTEM};
    for(int i = 0; i < 7; i++) {
        assert(settings_item(&m, m.tile).target == expected[i]);
        if(i == 2) proxy_id = m.tile;
        key(NAV_DOWN);
    }
    assert(m.tile == 0);
    key(NAV_UP);
    key(NAV_ENTER);
    assert(m.page == PAGE_SYSTEM);
    key(NAV_BACK);
    assert(settings_item(&m, m.tile).target == PAGE_SYSTEM);
    settle();
    char text[16];
    assert(!strcmp(settings_value(&m, proxy_id, text), "已关闭"));
    enter();
    assert(!p->draft.enabled && !proxy_dirty(p) && !settings_select(&m, PROXY_TEST));
    key(NAV_RIGHT);
    assert(p->draft.enabled && proxy_dirty(p) && !p->base.config.enabled);
    tap(PROXY_SAVE);
    assert(!p->job && p->notice && p->focus == PROXY_HOST);
}

static void check_fields(void)
{
    tap(PROXY_HOST);
    const char * invalid[] = {"",           "http://a.test", "https://a.test",
                              "a.test:80",  "a@b",           "a.test/path",
                              "127.1",      "0127.0.0.1",    "256.256.256.256",
                              "0x7f000001", "a?b",           "host name",
                              "-bad",       "a..b",          "a-",
                              "a_1",        "a\r",           "汉字"};
    for(unsigned i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++)
        assert(proxy_submit(&m, invalid[i]) && !p->draft.host[0] && p->panel == PROXY_INPUT);
    char host[256];
    memset(host, 'a', sizeof(host));
    host[63] = host[127] = host[191] = '.';
    host[254]                        = 0;
    assert(proxy_submit(&m, host));
    host[253] = 0;
    assert(!proxy_submit(&m, host) && !strcmp(p->draft.host, host));
    tap(PROXY_PORT);
    const char * ports[] = {"", "0", "-1", "1.2", "65536", "655350", "99999999999999999999", "12a", " 99", "1 "};
    for(unsigned i = 0; i < sizeof(ports) / sizeof(ports[0]); i++) assert(proxy_submit(&m, ports[i]) && !p->draft.port);
    assert(!proxy_submit(&m, "65535") && p->draft.port == 65535);
    edit(PROXY_PORT, "1");
    edit(PROXY_HOST, "127.0.0.1");
    tap(PROXY_HOST);
    key(NAV_BACK);
    assert(!strcmp(p->draft.host, "127.0.0.1") && p->draft.port == 1);
    edit(PROXY_HOST, "proxy.test");
    edit(PROXY_PORT, "3128");
    tap(PROXY_TYPE);
    key(NAV_LEFT);
    key(NAV_BACK);
    assert(p->draft.type == PGS_PROXY_HTTP);
    settings_proxy_t summary = {.known = true, .base.config = {.enabled = true, .type = PGS_PROXY_HTTP}};
    assert(!strcmp(proxy_summary(&summary), "HTTP/HTTPS"));
    for(int type = PGS_PROXY_HTTP; type <= PGS_PROXY_MIXED; type++) {
        tap(PROXY_TYPE);
        tap(PROXY_CHOICE + type);
        assert((int)p->draft.type == type && p->draft.port == 3128 && !strcmp(p->draft.host, "proxy.test"));
        tap(PROXY_TEST);
        assert(!settings_select(&m, PROXY_TEST) && !settings_select(&m, PROXY_SAVE));
        pgs_proxy_job_t * job = p->job;
        key(NAV_ENTER);
        assert(p->job == job && p->operation == PROXY_TESTING);
        settings_tick(&m, 1399);
        assert(p->operation == PROXY_TESTING && !p->elapsed_ms);
        assert(settings_tick(&m, 1));
        assert(p->result == PROXY_SUCCESS && p->elapsed_ms == 236 && !p->base.config.enabled);
    }
    edit(PROXY_PORT, "3129");
    assert(!p->elapsed_ms && p->result == PROXY_UNTESTED);
    tap(PROXY_TEST);
    tap(PROXY_TYPE);
    tap(PROXY_CHOICE + PGS_PROXY_SOCKS5);
    assert(!p->job && !p->result && p->draft.port == 3129);
    key(NAV_BACK);
    assert(p->confirm == IP_KEEP_EDITING && !settings_select(&m, PROXY_SAVE));
    key(NAV_ENTER);
    assert(!p->confirm && p->focus == PROXY_TYPE && proxy_dirty(p));
}

static void check_network(void)
{
    const char * sources[] = {"wlan", "usb", "both", "none"};
    for(unsigned i = 0; i < 4; i++) {
        env("PGS_SIM_PROXY_NETWORK", sources[i]);
        settings_tick(&m, 80);
        assert(p->result == PROXY_UNTESTED && !p->elapsed_ms);
        tap(PROXY_TEST);
        settle();
        if(i != 3)
            assert(p->result == PROXY_SUCCESS);
        else
            assert(p->result == PROXY_FAILURE && !strcmp(p->failure, proxy_error("NetworkUnavailable")));
    }
    /* No route is still a valid environment for saving. */
    tap(PROXY_SAVE);
    assert(p->operation == PROXY_SAVING && !settings_select(&m, PROXY_SAVE));
    key(NAV_BACK);
    assert(m.page == PAGE_PROXY);
    settle();
    assert(p->saved && !proxy_dirty(p) && p->result == PROXY_FAILURE && p->base.config.enabled);
    leave();
    assert(!strcmp(proxy_summary(p), "SOCKS5"));
    enter();
    assert(p->draft.port == 3129 && p->draft.enabled);
    tap(PROXY_SWITCH);
    tap(PROXY_SAVE);
    settle();
    leave();
    assert(!strcmp(proxy_summary(p), "已关闭"));
    enter();
    tap(PROXY_SWITCH);
    assert(p->draft.type == PGS_PROXY_SOCKS5 && p->draft.port == 3129 && !strcmp(p->draft.host, "proxy.test"));
    tap(PROXY_SAVE);
    settle();
    env("PGS_SIM_PROXY_NETWORK", "usb");
    tap(PROXY_TEST);
    env("PGS_SIM_PROXY_NETWORK", "wlan");
    settings_tick(&m, 40);
    assert(!p->job && !p->result && p->draft.port == 3129);
    const char * errors[] = {
        "Timeout",          "ConnectionFailed", "AuthRequired", "ProxyDenied", "ProtocolError", "TargetUnavailable",
        "CertificateError", "ClockOrValidity",  "TlsError",     "DnsFailed",   "Busy",          "ProbeFailed",
        "Unexpected"};
    for(unsigned i = 0; i < sizeof(errors) / sizeof(errors[0]); i++) {
        env("PGS_SIM_PROXY_TEST", errors[i]);
        tap(PROXY_TEST);
        settle();
        assert(p->result == PROXY_FAILURE && !p->elapsed_ms && !strcmp(p->failure, proxy_error(errors[i])));
        assert(!strstr(p->failure, errors[i]));
        if(!strcmp(errors[i], "Timeout")) assert(!strcmp(p->failure, "连接超时"));
    }
    env("PGS_SIM_PROXY_TEST", NULL);
    tap(PROXY_TEST);
    leave();
    assert(!p->job && !p->result);
    enter();
}

static int token, polls, closes;

static int watch(void)
{
    return token;
}

static bool changed(int fd)
{
    assert(fd == 0);
    polls++;
    return false;
}

static void unwatch(int fd)
{
    assert(fd == 0);
    closes++;
}

static void check_watch_lifetime(void)
{
    const settings_backend_t * original = m.backend;
    settings_backend_t backend          = *original;
    proxy_backend_t proxy               = *backend.proxy;
    proxy.watch                         = watch;
    proxy.changed                       = changed;
    proxy.unwatch                       = unwatch;
    backend.proxy                       = &proxy;
    m.backend                           = &backend;
    token                               = 0;
    tap(PROXY_TEST);
    settle();
    assert(polls == 1 && !closes);
    proxy_close(&m);
    proxy_close(&m);
    assert(closes == 1);
    tap(PROXY_TEST);
    key(NAV_BACK);
    assert(closes == 2 && !p->job);
    settle();
    enter();
    token = -1;
    tap(PROXY_TEST);
    settle();
    assert(p->result == PROXY_SUCCESS && polls == 1);
    proxy_close(&m);
    assert(closes == 2);
    m.backend = original;
}

static void check_recovery(void)
{
    edit(PROXY_PORT, "8888");
    env("PGS_SIM_PROXY_SAVE", "WriteFailed");
    tap(PROXY_SAVE);
    settle();
    assert(p->draft.port == 8888 && p->base.config.port == 3129 && !p->saved && proxy_dirty(p));
    const char * cases[] = {"Conflict", "Unconfirmed", "CommitUncertain"};
    for(int i = 0; i < 3; i++) {
        env("PGS_SIM_PROXY_SAVE", cases[i]);
        tap(PROXY_SAVE);
        if(!i) env("PGS_SIM_PROXY_READ", "Offline");
        assert(settings_tick(&m, 450) && p->operation == PROXY_READING && !p->saved);
        settle();
        if(!i) {
            assert(!p->known && !settings_select(&m, PROXY_SAVE) && p->base.config.port == 3129);
            env("PGS_SIM_PROXY_READ", NULL);
            tap(PROXY_RELOAD);
            settle();
        }
        assert(p->draft.port == 8888 && p->known && !p->job);
        assert(p->saved == (i == 2) && proxy_dirty(p) == (i != 2));
    }
    tap(PROXY_SWITCH);
    tap(PROXY_SAVE);
    settings_tick(&m, 450);
    settle();
    assert(!p->draft.enabled && p->draft.port == 8888 && p->saved);
    env("PGS_SIM_PROXY_SAVE", NULL);
    leave();
    env("PGS_SIM_PROXY_READ", "ReadOnly");
    enter();
    assert(!p->base.writable && !settings_select(&m, PROXY_SWITCH) && !settings_select(&m, PROXY_SAVE));
    leave();
    const char * failures[] = {"NotReady",          "Unsupported",  "StorageError",
                               "UnsupportedSchema", "AccessDenied", "Offline"};
    for(unsigned i = 0; i < sizeof(failures) / sizeof(failures[0]); i++) {
        env("PGS_SIM_PROXY_READ", failures[i]);
        enter();
        assert(!p->known && !strcmp(proxy_summary(p), proxy_error(failures[i])) && p->base.config.port == 8888);
        leave();
    }
    env("PGS_SIM_PROXY_READ", NULL);
    enter();
    tap(PROXY_SWITCH);
    edit(PROXY_HOST, "example.test");
    tap(PROXY_SWITCH);
    assert(proxy_dirty(p) && !settings_select(&m, PROXY_SAVE));
    key(NAV_BACK);
    assert(p->confirm == IP_KEEP_EDITING);
    key(NAV_BACK);
    tap(PROXY_SWITCH);
    assert(!strcmp(p->draft.host, "example.test"));
    tap(PROXY_TEST);
    key(NAV_BACK);
    assert(!p->job && p->confirm == IP_KEEP_EDITING);
    tap(IP_DISCARD);
    settle();
    assert(m.page == PAGE_MORE && !p->base.config.enabled && !strcmp(p->base.config.host, "proxy.test"));
    for(int i = 0; i < 120; i++) {
        tap(proxy_id);
        assert(p->job);
        key(NAV_BACK);
        assert(m.page == PAGE_MORE);
    }
    key(NAV_BACK);
    assert(m.page == PAGE_HOME && !p->job);
    proxy_close(&m);
}

int main(void)
{
    env("PGS_SIM_PROXY", "off");
    env("PGS_SIM_PROXY_READ", NULL);
    env("PGS_SIM_PROXY_SAVE", NULL);
    env("PGS_SIM_PROXY_TEST", NULL);
    env("PGS_SIM_PROXY_NETWORK", "both");
    check_navigation();
    check_fields();
    check_network();
    check_watch_lifetime();
    check_recovery();
    /* A missing implementation must not inherit simulator results. */
    settings_backend_t missing = settings_default_backend;
    missing.proxy              = NULL;
    settings_init_with_backend(&m, &missing);
    tap(HOME_COUNT - 1);
    settle();
    assert(!p->known && !strcmp(proxy_summary(p), proxy_error("Unsupported")));
    tap(proxy_id);
    assert(!p->job && !p->known && !settings_select(&m, PROXY_SWITCH));
    tap(PROXY_RELOAD);
    assert(!p->job && !p->known);
    key(NAV_BACK);
    key(NAV_BACK);
    return 0;
}
