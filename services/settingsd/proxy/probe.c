#include "proxy.h"
#include <stdio.h>
#include <string.h>

/* One fixed-destination probe at a time. Its input stays off the command line.
 * The wall deadline also covers resolver stalls and slow proxy responses. */
typedef struct
{
    GDBusMethodInvocation * call;
    GSubprocess * process;
    char input[288];
    guint timer;
    gint64 started;
} probe_t;

static gint busy;

static gboolean timeout(gpointer data)
{
    probe_t * p = data;
    p->timer    = 0;
    g_subprocess_force_exit(p->process);
    return G_SOURCE_REMOVE;
}

static void finish(probe_t * p, const char * result, guint elapsed, guint status)
{
    g_atomic_int_set(&busy, 0);
    g_dbus_method_invocation_return_value(p->call, g_variant_new("(suu)", result, elapsed, status));
    g_clear_object(&p->process);
    g_free(p);
}

static void probed(GObject * source, GAsyncResult * res, gpointer data)
{
    probe_t * p              = data;
    g_autofree char * output = NULL;
    bool ok                  = g_subprocess_communicate_utf8_finish(G_SUBPROCESS(source), res, &output, NULL, NULL);
    if(!p->timer) {
        finish(p, "Timeout", (g_get_monotonic_time() - p->started) / 1000, 0);
        return;
    }
    g_source_remove(p->timer);
    char result[32];
    guint elapsed, status;
    if(!ok || !g_subprocess_get_successful(p->process) || !output ||
       sscanf(output, "%31[A-Za-z] %u %u", result, &elapsed, &status) != 3 || status > 599 ||
       (!strcmp(result, "OK") && status < 100)) {
        finish(p, "ProbeFailed", 0, 0);
        return;
    }
    finish(p, result, elapsed, status);
}

static gboolean launch(gpointer data)
{
    probe_t * p                             = data;
    g_autoptr(GSubprocessLauncher) launcher = g_subprocess_launcher_new(
        G_SUBPROCESS_FLAGS_STDIN_PIPE | G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE);
    char * env[] = {"PATH=/usr/bin:/bin", NULL};
    g_subprocess_launcher_set_environ(launcher, env);
    p->process = g_subprocess_launcher_spawn(launcher, NULL, "/usr/bin/python3", "-I", "-B",
#ifdef SETTINGS_TEST
                                             PROXY_TEST_SCRIPT,
#else
                                             "-m", "pgs_proxy",
#endif
                                             NULL);
    if(!p->process) {
        finish(p, "ProbeFailed", 0, 0);
        return G_SOURCE_REMOVE;
    }
    p->started = g_get_monotonic_time();
    p->timer   = g_timeout_add(9000, timeout, p);
    g_subprocess_communicate_utf8_async(p->process, p->input, NULL, probed, p);
    return G_SOURCE_REMOVE;
}

const char * proxy_test(GDBusMethodInvocation * call, const pgs_proxy_config_t * draft)
{
    if(!g_atomic_int_compare_and_exchange(&busy, 0, 1)) return "Busy";
    probe_t * p = g_new0(probe_t, 1);
    p->call     = call;
    g_snprintf(p->input, sizeof(p->input), "%u %s %u\n", (unsigned)draft->type, draft->host, draft->port);
    g_idle_add(launch, p);
    return NULL;
}
