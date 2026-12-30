#include "proxy_wire.h"
#include <string.h>

struct pgs_proxy_job
{
    GCancellable * cancel;
    const char * method;
    GVariant * args;
    pgs_proxy_event_t event;
    gint ready, refs;
};

static const char * failure(GError * error, bool write)
{
    g_autofree char * name = g_dbus_error_get_remote_error(error);
    if(name && g_str_has_prefix(name, SETTINGS_ERROR)) {
        static const char * const known[] = {"AccessDenied",      "Conflict",    "InvalidChange",   "ReadOnly",
                                             "NotReady",          "WriteFailed", "CommitUncertain", "StorageError",
                                             "UnsupportedSchema", "Busy"};
        for(unsigned i = 0; i < G_N_ELEMENTS(known); i++)
            if(!strcmp(name + strlen(SETTINGS_ERROR), known[i])) return known[i];
    }
    if(g_error_matches(error, G_DBUS_ERROR, G_DBUS_ERROR_ACCESS_DENIED)) return "AccessDenied";
    if(g_error_matches(error, G_DBUS_ERROR, G_DBUS_ERROR_UNKNOWN_METHOD) ||
       g_error_matches(error, G_DBUS_ERROR, G_DBUS_ERROR_UNKNOWN_OBJECT))
        return "Unsupported";
    if(g_error_matches(error, G_DBUS_ERROR, G_DBUS_ERROR_SERVICE_UNKNOWN)) return "Offline";
    return write ? "CommitUncertain" : "Offline";
}

static const char * run(pgs_proxy_job_t * job)
{
    bool test                      = !strcmp(job->method, "TestProxy");
    g_autoptr(GDBusConnection) bus = settings_connect(job->cancel);
    if(!bus) return "Offline";
    g_autoptr(GError) error = NULL;
    g_autoptr(GVariant) reply =
        g_dbus_connection_call_sync(bus, SETTINGS_BUS, PROXY_PATH, PROXY_IFACE, job->method, job->args,
                                    G_VARIANT_TYPE(test ? "(suu)" : PROXY_REPLY), G_DBUS_CALL_FLAGS_NO_AUTO_START,
                                    test ? 12000 : 3000, job->cancel, &error);
    if(!reply) return failure(error, !strcmp(job->method, "SetProxy"));
    if(test) {
        const char * result;
        g_variant_get(reply, "(&suu)", &result, &job->event.elapsed_ms, &job->event.http_status);
        if(!*result || strlen(result) >= sizeof(job->event.result)) return "Unsupported";
        strcpy(job->event.result, result);
        return NULL;
    }
    return proxy_unpack(reply, &job->event.snapshot) ? "OK" : "Unsupported";
}

static void release(gpointer data)
{
    pgs_proxy_job_t * job = data;
    if(!g_atomic_int_dec_and_test(&job->refs)) return;
    g_clear_pointer(&job->args, g_variant_unref);
    g_object_unref(job->cancel);
    g_free(job);
}

static gpointer worker(gpointer data)
{
    pgs_proxy_job_t * job = data;
    const char * result   = run(job);
    if(result) g_strlcpy(job->event.result, result, sizeof(job->event.result));
    g_atomic_int_set(&job->ready, 1);
    release(job);
    return NULL;
}

static pgs_proxy_job_t * start(const char * method, GVariant * args)
{
    pgs_proxy_job_t * job = g_new0(pgs_proxy_job_t, 1);
    job->refs             = 1;
    job->cancel           = g_cancellable_new();
    job->method           = method;
    job->args             = args ? g_variant_ref_sink(args) : NULL;
    if(!method) {
        strcpy(job->event.result, "InvalidChange");
        job->ready = 1;
        return job;
    }
    job->refs++;
    g_thread_unref(g_thread_new("proxy-client", worker, job));
    return job;
}

pgs_proxy_job_t * pgs_proxy_read(void)
{
    return start("GetProxy", NULL);
}

pgs_proxy_job_t * pgs_proxy_save(const pgs_proxy_snapshot_t * base, const pgs_proxy_config_t * c)
{
    if(!base || !memchr(base->epoch, 0, sizeof(base->epoch)) || !g_uuid_string_is_valid(base->epoch) ||
       !pgs_proxy_valid(c))
        return start(NULL, NULL);
    return start("SetProxy",
                 g_variant_new("(subusu)", base->epoch, base->revision, c->enabled, (guint)c->type, c->host, c->port));
}

pgs_proxy_job_t * pgs_proxy_test(const pgs_proxy_config_t * c)
{
    if(!pgs_proxy_valid(c) || !c->enabled) return start(NULL, NULL);
    return start("TestProxy", g_variant_new("(usu)", (guint)c->type, c->host, c->port));
}

bool pgs_proxy_poll(pgs_proxy_job_t * job, pgs_proxy_event_t * event)
{
    if(!job || !event || !g_atomic_int_get(&job->ready)) return false;
    *event = job->event;
    return true;
}

void pgs_proxy_free(pgs_proxy_job_t * job)
{
    if(!job) return;
    g_cancellable_cancel(job->cancel);
    release(job);
}
