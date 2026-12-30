#include "pgs_proxy.h"
#include <assert.h>
#include <glib.h>
#include <string.h>

static pgs_proxy_event_t wait_result(pgs_proxy_job_t * job, const char * expected)
{
    pgs_proxy_event_t event;
    gint64 deadline = g_get_monotonic_time() + 12 * G_USEC_PER_SEC;
    while(!pgs_proxy_poll(job, &event)) {
        assert(g_get_monotonic_time() < deadline);
        g_usleep(2000);
    }
    pgs_proxy_free(job);
    g_assert_cmpstr(event.result, ==, expected);
    return event;
}

int main(int argc, char ** argv)
{
    assert(argc == 2);
    pgs_proxy_snapshot_t base = wait_result(pgs_proxy_read(), "OK").snapshot;
    assert(!base.config.enabled && !base.revision && base.writable);
    pgs_proxy_config_t draft   = {.enabled = true, .type = PGS_PROXY_MIXED, .host = "proxy.example.org", .port = 7890};
    pgs_proxy_snapshot_t saved = wait_result(pgs_proxy_save(&base, &draft), "OK").snapshot;
    assert(saved.revision == 1 && saved.config.enabled && saved.config.type == PGS_PROXY_MIXED);
    wait_result(pgs_proxy_save(&base, &draft), "Conflict");
    draft.type = PGS_PROXY_SOCKS5;
    strcpy(draft.host, "127.0.0.1");
    draft.port               = g_ascii_strtoull(argv[1], NULL, 10);
    pgs_proxy_event_t result = wait_result(pgs_proxy_test(&draft), "AuthRequired");
    assert(!result.http_status);
    draft.port = 65536;
    wait_result(pgs_proxy_test(&draft), "InvalidChange");
    pgs_proxy_snapshot_t current = wait_result(pgs_proxy_read(), "OK").snapshot;
    assert(current.revision == 1 && current.config.type == PGS_PROXY_MIXED);
    pgs_proxy_config_t off = {0};
    current                = wait_result(pgs_proxy_save(&saved, &off), "OK").snapshot;
    assert(!current.config.enabled && current.config.port == 7890 && current.revision == 2);
    g_assert_cmpstr(current.config.host, ==, "proxy.example.org");
    return 0;
}
