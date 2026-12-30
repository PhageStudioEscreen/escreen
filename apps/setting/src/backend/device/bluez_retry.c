#include "backend/device/bluez_retry.h"
#include "pgs_paths.h"

#include <errno.h>
#include <string.h>

#define POLICY_FILE "bluetooth-reconnect.v1"
#define HEADER "PGS-BT-1\n"
#ifdef PGS_BT_FIXTURE
static const int backoff_ms[] = {200, 300, 450};
#else
static const int backoff_ms[] = {3000, 9000, 27000};
#endif

typedef struct
{
    char key[65];
    uint64_t token;
    gint64 next;
    unsigned attempts;
    bool paused, revoke_failed, uncertain;
} entry_t;

struct bluez_policy
{
    entry_t entries[BT_CAPACITY];
    bool invalid;
    /* At most one background request. Never register an agent, start a
     * daemon, issue Pair or change Trusted to make a retry succeed. */
    entry_t * active;
    GCancellable * cancel;
    gint64 settle;
    bool done, retryable;
};

static entry_t * find(bluez_policy_t * p, const char * key)
{
    for(int i = 0; i < BT_CAPACITY; i++)
        if(!strcmp(p->entries[i].key, key)) return &p->entries[i];
    return NULL;
}

bluez_policy_t * bluez_policy_open(void)
{
    bluez_policy_t * p     = g_new0(bluez_policy_t, 1);
    errno                  = 0;
    g_autofree char * data = pgs_read_data(POLICY_FILE);
    if(!data) {
        p->invalid = errno != ENOENT;
        return p;
    }
    /* Reject the whole file on a malformed or partial record. Never activate
     * the first few preferences of an unrecognized schema. */
    const char * line = data;
    if(!g_str_has_prefix(line, HEADER)) goto invalid;
    line += strlen(HEADER);
    for(int i = 0; *line; i++, line += 65) {
        if(i == BT_CAPACITY || strspn(line, "0123456789abcdef") != 64 || line[64] != '\n') goto invalid;
        char key[65] = {0};
        memcpy(key, line, 64);
        if(find(p, key)) goto invalid;
        strcpy(p->entries[i].key, key);
    }
    return p;
invalid:
    memset(p->entries, 0, sizeof(p->entries));
    p->invalid = true;
    return p;
}

static void finished(GObject * source, GAsyncResult * result, gpointer context)
{
    bluez_policy_t * p        = context;
    g_autoptr(GError) error   = NULL;
    g_autoptr(GVariant) reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, &error);
    if(error) {
        g_autofree char * name = g_dbus_error_get_remote_error(error);
        p->retryable           = !g_strcmp0(name, "org.bluez.Error.NotReady") ||
                       (!g_strcmp0(name, "org.bluez.Error.Failed") && !strstr(error->message, "key-missing") &&
                        !strstr(error->message, "refused") && !strstr(error->message, "not-supported") &&
                        !strstr(error->message, "already-connected"));
    } else {
        /* A successful method return is not a Connected property. */
        p->settle = g_get_monotonic_time() + 2 * G_USEC_PER_SEC;
    }
    p->done = true;
}

static void release(bluez_policy_t * p)
{
    if(!p->active) return;
    /* Stop listening, not the peer's link. A conflicting request could have
     * been initiated by another BlueZ client. Drain before reusing p. */
    g_cancellable_cancel(p->cancel);
    while(!p->done) g_main_context_iteration(g_main_context_get_thread_default(), TRUE);
    g_clear_object(&p->cancel);
    p->active    = NULL;
    p->settle    = 0;
    p->retryable = p->done = false;
}

void bluez_policy_close(bluez_policy_t * p)
{
    release(p);
    g_free(p);
}

const char * bluez_policy_set(bluez_policy_t * p, const bluez_peer_t * peer, bool enable)
{
    if(p->invalid) return "重连配置不可用";
    if(!*peer->key) {
        /* Old devices without AddressType can still be forgotten if no
         * automatic link could survive the removal. */
        for(int i = 0; i < BT_CAPACITY; i++)
            if(*p->entries[i].key) return "设备身份未确认";
        return enable ? "设备身份未确认" : NULL;
    }
    if(enable && !peer->paired) return "设备身份未确认";
    entry_t * e = find(p, peer->key);
    if(enable) {
        if(e) return NULL;
        if(peer->blocked || !peer->known_block) return "设备状态不可用";
        e = find(p, "");
        if(!e) return "自动重连设备已满";
    } else if(!e)
        return NULL;
    g_autoptr(GString) data = g_string_new(HEADER);
    for(int i = 0; i < BT_CAPACITY; i++) {
        const entry_t * item = &p->entries[i];
        if(item != e && *item->key) g_string_append_printf(data, "%s\n", item->key);
    }
    if(enable) g_string_append_printf(data, "%s\n", peer->key);
    if(!pgs_write_data(POLICY_FILE, data->str, data->len)) return "重连设置保存失败";
    if(e == p->active) release(p);
    *e = (entry_t){0};
    if(enable) strcpy(e->key, peer->key);
    return NULL;
}

void bluez_policy_manual(bluez_policy_t * p, const bluez_peer_t * peer, bool paused)
{
    if(!*peer->key) return;
    entry_t * e = find(p, peer->key);
    if(!e) return;
    if(p->active == e) release(p);
    e->paused    = paused;
    e->uncertain = false;
    e->attempts = e->next = 0;
}

static void attempt(bluez_policy_t * p, entry_t * e, bluez_t * b, GDBusProxy * adapter, const bluez_report_t * report,
                    GAsyncQueue * queue, gint * suspended)
{
    g_autoptr(GDBusProxy) target = bluez_target(b, report->binding, e->token);
    g_autofree char * owner      = g_dbus_proxy_get_name_owner(adapter);
    if(!target || !owner || !g_dbus_is_unique_name(owner)) return;
    const char * path = g_dbus_proxy_get_object_path(target);
    bluez_api_t api   = {0};
    e->next           = 0;
    if((bluez_audio_sink(target) && (!bluez_source_ready(adapter) || bluez_audio_transport(b, path))) ||
       !bluez_device_api(b, owner, path, &api)) {
        e->attempts++;
        return;
    }

    /* Introspection can queue a peer replacement, manual command or a
     * completed native reconnect. Re-read the actual proxy before Connect. */
    for(int i = 0; i < 128 && g_main_context_iteration(g_main_context_get_thread_default(), FALSE); i++) {
    }
    bluez_report_t * check        = &b->scratch;
    g_autoptr(GDBusProxy) current = bluez_adapter(b, check);
    if(current != adapter || !check->enabled || check->binding != report->binding) return;
    bluez_devices(b, adapter, report, check);
    for(int i = 0; i < BT_CAPACITY; i++) {
        const bluez_peer_t * d = &check->peers[i];
        if(d->token != e->token || strcmp(d->key, e->key) || !d->paired || !d->known_link || d->connected ||
           !d->known_block || d->blocked)
            continue;
        if(g_cancellable_is_cancelled(b->quit) || g_atomic_int_get(suspended) || g_async_queue_length(queue) > 0)
            return;
        e->attempts++;
        p->active       = e;
        p->cancel       = g_cancellable_new();
        GVariant * args = bluez_connect_args(&api, target);
        g_dbus_connection_call(b->bus, owner, path, BLUEZ_DEVICE, "Connect", args, G_VARIANT_TYPE_UNIT,
                               G_DBUS_CALL_FLAGS_NO_AUTO_START, 10000, p->cancel, finished, p);
        return;
    }
}

void bluez_policy_update(bluez_policy_t * p, bluez_t * b, GDBusProxy * adapter, bluez_report_t * report,
                         GAsyncQueue * queue, gint * suspended)
{
    gint64 now = g_get_monotonic_time();
    bool ready = !g_atomic_int_get(suspended);
    if(!adapter || !report->enabled) {
        release(p);
        for(int i = 0; i < BT_CAPACITY; i++) p->entries[i].token = 0;
        return;
    }
    bool active_seen    = false;
    entry_t * first     = NULL;
    bluez_peer_t * next = NULL;
    for(int i = 0; i < BT_CAPACITY; i++) {
        bluez_peer_t * d = &report->peers[i];
        if(!*d->key) continue;
        entry_t * e = find(p, d->key);
        if(!e) continue;
        if(!d->paired) {
            if(d->known_pair && !e->revoke_failed && bluez_policy_set(p, d, false)) e->revoke_failed = true;
            continue;
        }
        if(e->token != d->token) {
            if(p->active == e) release(p);
            e->token     = d->token;
            e->uncertain = false;
            e->next = e->attempts = 0;
        }
        bool paused = !ready || !d->known_link || !d->known_block || d->blocked || e->paused || e->revoke_failed;
        if(paused || d->connected) {
            if(p->active == e) {
                release(p);
                e->uncertain = true;
            }
            e->next = 0;
            if(d->connected) {
                e->attempts  = 0;
                e->uncertain = false;
            }
            d->retry = paused ? BT_RETRY_PAUSED : BT_RETRY_ON;
            continue;
        }
        if(p->active == e) {
            if(!p->done || now < p->settle) {
                d->retry    = BT_RETRY_BUSY;
                active_seen = true;
                continue;
            }
            if(!p->retryable) e->uncertain = true;
            release(p);
        }
        if(e->uncertain) {
            d->retry = BT_RETRY_FAILED;
            continue;
        }
        if(e->attempts >= G_N_ELEMENTS(backoff_ms)) {
#ifdef PGS_RADIO_DAEMON
            /* A peripheral may be switched off for hours. After the short
             * burst, retry transient failures only at a low duty cycle. */
            if(!e->next) e->next = now + 300 * G_USEC_PER_SEC;
#else
            d->retry = BT_RETRY_FAILED;
            continue;
#endif
        } else if(!e->next)
            e->next = now + backoff_ms[e->attempts] * 1000;
        d->retry = BT_RETRY_WAIT;
        if(e->next <= now && (!first || e->next < first->next)) {
            first = e;
            next  = d;
        }
    }
    if(!active_seen) release(p);
    if(first && !p->active && g_async_queue_length(queue) == 0) {
        attempt(p, first, b, adapter, report, queue, suspended);
        if(p->active) next->retry = BT_RETRY_BUSY;
    }
}
