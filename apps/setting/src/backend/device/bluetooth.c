#include "backend/device/bluez_retry.h"
#include "backend/device/radio_ipc.h"

#include <string.h>

#ifdef PGS_BT_FIXTURE
#define SCAN_MS 900
#define POLL_MS 100
#else
#define SCAN_MS 30000
#define POLL_MS 500
#endif

enum { DISCOVERY_BATCH_MS = 80 };
typedef enum { SCAN, STOP, POWER, VISIBLE, RENAME, PEER, RETRY, QUIT } action_t;
typedef struct
{
    action_t action;
    unsigned sequence;
    uint64_t binding, token;
    bt_operation_t operation;
    int slot;
    bool value, was_connected;
    char name[BT_NAME_MAX + 1];
} command_t;

typedef struct
{
    bluez_report_t report;
    bt_flow_t flow;
    unsigned sequence;
    const char * error;
} publication_t;

typedef struct
{
    GThread * thread;
    GAsyncQueue * queue;
    GCancellable * quit;
    GMutex lock;
    uint64_t retain;
    publication_t latest;
    bluez_control_t control;
    unsigned job_sequence;
    bluez_policy_t * policy;
    gint suspended;
    /* The following fields belong exclusively to the UI. */
    unsigned submitted;
    publication_t shown;
} observer_t;

static void release_bus(bluez_t * b)
{
    /* A private sender owns at most one discovery session. Losing the
     * connection also releases it after an ambiguous method timeout. */
    g_clear_object(&b->discovery);
    g_clear_object(&b->manager);
    if(b->bus && !g_dbus_connection_is_closed(b->bus)) g_dbus_connection_close_sync(b->bus, NULL, NULL);
    g_clear_object(&b->bus);
}

static void connect_bus(bluez_t * b)
{
    if(b->manager && !g_dbus_connection_is_closed(b->bus)) return;
    release_bus(b);
#ifdef PGS_BT_FIXTURE
    const char * address = g_getenv("PGS_BT_FIXTURE");
#else
    g_autofree char * address = g_dbus_address_get_for_bus_sync(G_BUS_TYPE_SYSTEM, b->quit, NULL);
#endif
    if(!address) return;
    b->bus = g_dbus_connection_new_for_address_sync(
        address, G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT | G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION, NULL,
        b->quit, NULL);
    if(!b->bus) return;
    g_dbus_connection_set_exit_on_close(b->bus, FALSE);
    b->manager = g_dbus_object_manager_client_new_sync(b->bus, G_DBUS_OBJECT_MANAGER_CLIENT_FLAGS_DO_NOT_AUTO_START,
                                                       "org.bluez", "/", NULL, NULL, NULL, b->quit, NULL);
}

static bool call(bluez_t * b, GDBusProxy * adapter, const char * method, GVariant * args)
{
    g_autoptr(GVariant) parameters = args ? g_variant_ref_sink(args) : NULL;
    g_autofree char * owner        = g_dbus_proxy_get_name_owner(adapter);
    if(!owner || !g_dbus_is_unique_name(owner)) return false;
    g_autoptr(GVariant) result = g_dbus_connection_call_sync(
        b->bus, owner, g_dbus_proxy_get_object_path(adapter), args ? "org.freedesktop.DBus.Properties" : BLUEZ_ADAPTER,
        method, parameters, G_VARIANT_TYPE_UNIT, G_DBUS_CALL_FLAGS_NO_AUTO_START, 2500, b->quit, NULL);
    return result != NULL;
}

static bool stop(bluez_t * b, GDBusProxy * adapter)
{
    if(!b->discovery) return true;
    if(b->discovery != adapter || !call(b, adapter, "StopDiscovery", NULL)) {
        release_bus(b);
        return false;
    }
    g_clear_object(&b->discovery);
    return true;
}

static void dispatch(GMainContext * context)
{
    for(int i = 0; i < 128 && g_main_context_iteration(context, FALSE); i++) {
    }
}

static bool applied(const command_t * cmd, const bluez_report_t * report)
{
    if(cmd->action == RENAME) return !strcmp(cmd->name, report->name);
    return (cmd->action == POWER ? report->enabled : report->discoverable) == cmd->value;
}

static const char * execute(bluez_t * b, GMainContext * context, GDBusProxy * adapter, const bluez_report_t * report,
                            const command_t * cmd)
{
    if(cmd->action == STOP) return stop(b, adapter) ? NULL : "扫描状态待确认";
    if(!adapter || report->binding != cmd->binding) return "蓝牙适配器已变化";
    if(cmd->action == SCAN) {
        if(!report->enabled) return "请先开启蓝牙";
        if(b->discovery) {
            b->deadline = g_get_monotonic_time() + SCAN_MS * 1000;
            return NULL;
        }
        if(!call(b, adapter, "StartDiscovery", NULL)) {
            release_bus(b);
            return "无法开始蓝牙扫描";
        }
        b->discovery = g_object_ref(adapter);
        b->deadline  = g_get_monotonic_time() + SCAN_MS * 1000;
        b->sweep++;
        return NULL;
    }
    if(cmd->action == POWER && !stop(b, adapter)) return "请重新检查蓝牙状态";
    if(cmd->action == VISIBLE && cmd->value && (!report->enabled || !report->timeout)) return "未配置安全的可发现时限";
    if(applied(cmd, report)) return NULL;
    const char * property = cmd->action == POWER ? "Powered" : cmd->action == VISIBLE ? "Discoverable" : "Alias";
    GVariant * value      = cmd->action == RENAME ? g_variant_new_string(cmd->name) : g_variant_new_boolean(cmd->value);
    if(!call(b, adapter, "Set", g_variant_new("(ssv)", BLUEZ_ADAPTER, property, value)))
        return "蓝牙设置未确认，请核对";
    /* BlueZ can finish the method before the adapter state changes.
     * Wait only on this worker, and never reissue a write on timeout. */
    gint64 deadline = g_get_monotonic_time() + 2 * G_USEC_PER_SEC;
    do {
        dispatch(context);
        bluez_report_t * check        = &b->scratch;
        g_autoptr(GDBusProxy) current = bluez_adapter(b, check);
        if(!current || check->binding != cmd->binding) return "蓝牙适配器已变化";
        if(applied(cmd, check)) return NULL;
        g_usleep(40000);
    } while(!g_cancellable_is_cancelled(b->quit) && g_get_monotonic_time() < deadline);
    return "蓝牙设置未生效，请重试";
}

static void progress(void * context, const bt_flow_t * flow)
{
    observer_t * o = context;
    g_mutex_lock(&o->lock);
    o->latest.sequence = o->job_sequence;
    o->latest.error    = NULL;
    o->latest.flow     = *flow;
    g_mutex_unlock(&o->lock);
}

static const char * operate(observer_t * o, bluez_t * b, GDBusProxy * adapter, bluez_report_t * report,
                            const command_t * cmd)
{
    if(!b->manager || !adapter || !report->enabled || cmd->binding != report->binding || !cmd->token ||
       o->latest.report.peers[cmd->slot].token != cmd->token)
        return "设备已变化，请重新选择";
    if(cmd->operation == BT_CONNECT && o->latest.report.peers[cmd->slot].retry == BT_RETRY_BUSY) return "设备正在重连";
    bluez_devices(b, adapter, &o->latest.report, report);
    const bluez_peer_t * peer = &report->peers[cmd->slot];
    if(peer->token != cmd->token) return "设备已变化，请重新选择";
    bool remote = radio_managed();
    if(!remote && !o->policy) return "后台服务已变化，请重试";
    if(cmd->action == RETRY) {
        if(remote) return radio_command(cmd->value ? '+' : '-', peer) ? NULL : "后台重连设置未确认";
        return bluez_policy_set(o->policy, peer, cmd->value);
    }
    if(!stop(b, adapter)) return "扫描状态待确认";
    if(cmd->operation == BT_FORGET) {
        /* Check before revoking the retry policy, not just at RemoveDevice.
         * The device may have reconnected while this command was queued. */
        if(g_atomic_int_get(&o->control.cancel)) return "已取消忽略";
        if(!peer->paired || !peer->known_link || peer->connected != cmd->was_connected)
            return "设备状态已变化，请重新确认";
        if(!peer->connected) {
            g_autoptr(GDBusProxy) target = bluez_target(b, cmd->binding, cmd->token);
            if(!target || bluez_audio_transport(b, g_dbus_proxy_get_object_path(target)))
                return "设备未完全断开，未移除配对";
        }
        if(remote) {
            if(!radio_command('-', peer)) return "未确认关闭重连，未移除配对";
        } else {
            const char * error = bluez_policy_set(o->policy, peer, false);
            if(error) return error;
        }
    } else if(cmd->operation == BT_DISCONNECT || cmd->operation == BT_CONNECT) {
        if(remote) {
            if(!radio_command('P', peer)) return "后台重连状态未确认";
        } else
            bluez_policy_manual(o->policy, peer, true);
    }
    o->job_sequence    = cmd->sequence;
    const char * error = bluez_operate(b, adapter, cmd->binding, cmd->token, cmd->operation, cmd->slot, &o->control);
    if(!error && cmd->operation == BT_CONNECT) {
        if(remote) {
            if(!radio_command('R', peer)) return "已连接，后台重连状态待确认";
        } else
            bluez_policy_manual(o->policy, peer, false);
    }
    return error;
}

static gpointer observe(gpointer data)
{
    observer_t * o                  = data;
    g_autoptr(GMainContext) context = g_main_context_new();
    g_main_context_push_thread_default(context);
    g_autofree bluez_t * b         = g_new0(bluez_t, 1);
    b->quit                        = o->quit;
    g_autofree publication_t * pub = g_new0(publication_t, 1);
    bluez_report_t * report        = &pub->report;
    o->policy                      = NULL;
    guint64 delay                  = 0;
    gint64 signal_refresh          = 0;
    gint64 input_refresh           = 0;
    uint64_t input_token           = 0;
    const char * input_status      = NULL;
    while(!g_cancellable_is_cancelled(b->quit)) {
        /* Coalesce advertisements; commands and shutdown wake the queue
         * immediately, with no frequent timer running on the UI. */
        g_autofree command_t * cmd = g_async_queue_timeout_pop(o->queue, delay);
        if(cmd && cmd->action == QUIT) break;
        connect_bus(b);
        dispatch(context);
        g_autoptr(GDBusProxy) adapter = bluez_adapter(b, report);
        if(b->discovery && (adapter != b->discovery || !report->enabled || g_get_monotonic_time() >= b->deadline)) {
            if(stop(b, adapter))
                b->completed++;
            else
                pub->error = "扫描状态待确认";
        }
        if(cmd) {
            pub->sequence = cmd->sequence;
            if(cmd->action == PEER || cmd->action == RETRY)
                pub->error = operate(o, b, adapter, report, cmd);
            else
                pub->error = b->manager ? execute(b, context, adapter, report, cmd) : "蓝牙服务不可用";
            dispatch(context);
            g_clear_object(&adapter);
            adapter = bluez_adapter(b, report);
        }
        if(!b->manager) {
            memset(report, 0, sizeof(*report));
            report->status = BT_SERVICE_DOWN;
            g_clear_object(&adapter);
        }
        g_mutex_lock(&o->lock);
        b->retain = o->retain;
        g_mutex_unlock(&o->lock);
        if(report->enabled) bluez_devices(b, adapter, &o->latest.report, report);
        /* Firmware with pgs-radio has exactly one scheduler, including while
         * the UI is running. Keep the old foreground path on older images. */
        if(radio_managed()) {
            if(o->policy) {
                bluez_policy_close(o->policy);
                o->policy = NULL;
            }
            report->background             = radio_read(report);
            report->background_unavailable = !report->background;
        } else {
            if(!o->policy) o->policy = bluez_policy_open();
            bluez_policy_update(o->policy, b, adapter, report, o->queue, &o->suspended);
        }
        /* Publish structural changes on the next short discovery batch.
         * Coalesce signal-only churn to keep rows still under a finger. */
        gint64 now = g_get_monotonic_time();
        /* Check the selected HID only, at most twice per second even during
         * discovery. A Connected property alone says nothing about evdev. */
        bool hid = false;
        for(int i = 0; i < BT_CAPACITY; i++) {
            bluez_peer_t * d = &report->peers[i];
            if(!d->connected || d->token != b->retain ||
               (d->type != BT_KEYBOARD && d->type != BT_MOUSE && d->type != BT_HID))
                continue;
            hid = true;
            if(d->token != input_token || now >= input_refresh || o->latest.report.peers[i].type != d->type) {
                input_status  = bluez_input_status(report->address, d);
                input_token   = d->token;
                input_refresh = now + 500000;
            }
            d->transport = input_status;
        }
        if(!hid) input_token = 0;
        if(now < signal_refresh && b->discovery) {
            for(int i = 0; i < BT_CAPACITY; i++) {
                const bluez_peer_t * old = &o->latest.report.peers[i];
                bluez_peer_t * d         = &report->peers[i];
                if(old->token == d->token && old->rssi && d->rssi) d->rssi = old->rssi;
            }
        } else
            signal_refresh = now + G_USEC_PER_SEC;
        report->scanning  = b->discovery != NULL;
        report->completed = b->completed;
        g_mutex_lock(&o->lock);
        o->latest = *pub;
        g_mutex_unlock(&o->lock);
        delay = (b->discovery ? MIN(POLL_MS, DISCOVERY_BATCH_MS) : POLL_MS) * 1000;
    }
    if(o->policy) bluez_policy_close(o->policy);
    release_bus(b);
    dispatch(context);
    g_main_context_pop_thread_default(context);
    return NULL;
}

static void init(bt_snapshot_t * s)
{
    *s = (bt_snapshot_t){.status = BT_PROBING, .audio_output = BT_SYSTEM_AUDIO};
}

static void submit(bt_snapshot_t * s, action_t action, bool value, const char * name)
{
    observer_t * o = s->context;
    if(!o || s->pending || (s->status != BT_READY && action != STOP)) return;
    command_t * cmd = g_new0(command_t, 1);
    cmd->action     = action;
    cmd->sequence   = ++o->submitted;
    cmd->binding    = s->binding;
    cmd->value      = value;
    if(name) g_strlcpy(cmd->name, name, sizeof(cmd->name));
    s->failure = NULL;
    if(action == SCAN || action == STOP)
        s->flow = (bt_flow_t){.op = action == SCAN ? BT_SCANNING : BT_IDLE, .id = -1};
    else
        s->pending = action == POWER ? BT_SET_POWER : action == RENAME ? BT_SET_NAME : BT_SET_VISIBLE;
    g_async_queue_push(o->queue, cmd);
}

static void power(bt_snapshot_t * s, bool on)
{
    submit(s, POWER, on, NULL);
}

static void discoverable(bt_snapshot_t * s, bool on)
{
    submit(s, VISIBLE, on, NULL);
}

static bool rename_adapter(bt_snapshot_t * s, const char * name)
{
    if(!name || !*name || strlen(name) > BT_NAME_MAX || !g_utf8_validate(name, -1, NULL) || s->pending) return false;
    bool content = false;
    for(const char * p = name; *p; p = g_utf8_next_char(p)) {
        gunichar c = g_utf8_get_char(p);
        if(!g_unichar_isprint(c) || g_unichar_type(c) == G_UNICODE_FORMAT) return false;
        if(!g_unichar_isspace(c)) content = true;
    }
    if(!content) return false;
    submit(s, RENAME, false, name);
    return s->pending == BT_SET_NAME;
}

static void foreground(bt_snapshot_t * s, bool active)
{
    observer_t * o = s->context;
    if(o) g_atomic_int_set(&o->suspended, !active);
}

static void reconnect(bt_snapshot_t * s, int id, bool enable)
{
    observer_t * o = s->context;
    if(!o || !s->enabled || s->pending || s->status != BT_READY || s->flow.count || !bt_valid_id(s, id) ||
       !s->devices[id].paired)
        return;
    command_t * cmd = g_new0(command_t, 1);
    *cmd            = (command_t){.action   = RETRY,
                                  .sequence = ++o->submitted,
                                  .binding  = s->binding,
                                  .slot     = id,
                                  .token    = s->token[id],
                                  .value    = enable};
    s->failure      = NULL;
    s->pending      = BT_SET_RETRY;
    g_async_queue_push(o->queue, cmd);
}

static void start(bt_snapshot_t * s, bt_operation_t op, int id)
{
    if(!s->enabled || s->pending || s->status != BT_READY) return;
    if(op == BT_SCANNING) {
        if(s->flow.op == BT_IDLE || s->flow.op == BT_SCANNING) submit(s, SCAN, false, NULL);
        return;
    }
    if(s->flow.op != BT_IDLE || !bt_valid_id(s, id)) return;
    const bt_device_t * d = &s->devices[id];
    if(op == BT_PAIR && (d->paired || !d->visible || d->pairing == BT_BROADCAST_ONLY)) return;
    if(op == BT_CONNECT && (!d->paired || d->connected || d->retry == BT_RETRY_BUSY)) return;
    if(op == BT_DISCONNECT && !d->connected) return;
    if(op == BT_FORGET && !d->paired) return;
    if(op != BT_PAIR && op != BT_CONNECT && op != BT_DISCONNECT && op != BT_FORGET) return;
    observer_t * o  = s->context;
    command_t * cmd = g_new0(command_t, 1);
    *cmd            = (command_t){.action        = PEER,
                                  .sequence      = ++o->submitted,
                                  .binding       = s->binding,
                                  .slot          = id,
                                  .token         = s->token[id],
                                  .was_connected = d->connected,
                                  .operation     = op};
    g_atomic_int_set(&o->control.cancel, 0);
    g_atomic_int_set(&o->control.answer, 0);
    s->failure       = NULL;
    s->flow          = (bt_flow_t){.op = op, .id = id, .count = 1};
    s->flow.steps[0] = op == BT_PAIR ? BT_BOND : op == BT_CONNECT ? BT_LINK : op == BT_DISCONNECT ? BT_DROP : BT_REMOVE;
    if(op == BT_FORGET && d->connected) {
        s->flow.count    = 2;
        s->flow.steps[0] = BT_DROP;
        s->flow.steps[1] = BT_REMOVE;
    }
    g_async_queue_push(o->queue, cmd);
}

static void confirm(bt_snapshot_t * s)
{
    observer_t * o = s->context;
    bt_flow_t * f  = &s->flow;
    if(o && f->waiting && f->prompt >= BT_MATCH_CODE && f->challenge) {
        g_atomic_int_set(&o->control.answer, (gint)f->challenge);
        f->waiting   = false;
        f->prompt    = BT_NO_PROMPT;
        f->challenge = 0;
        memset(f->pin, 0, sizeof(f->pin));
    }
}

static void cancel(bt_snapshot_t * s)
{
    if(s->flow.op == BT_SCANNING)
        submit(s, STOP, false, NULL);
    else if(s->flow.count && !s->flow.committed) {
        observer_t * o = s->context;
        g_atomic_int_set(&o->control.cancel, 1);
        s->flow.waiting   = false;
        s->flow.prompt    = BT_NO_PROMPT;
        s->flow.challenge = 0;
        memset(s->flow.pin, 0, sizeof(s->flow.pin));
    }
}

static bool poll_bt(bt_snapshot_t * s, uint32_t elapsed)
{
    (void)elapsed;
    observer_t * o = s->context;
    if(!o) {
        o          = g_new0(observer_t, 1);
        s->context = o;
        o->control = (bluez_control_t){.context = o, .publish = progress};
        o->queue   = g_async_queue_new_full(g_free);
        o->quit    = g_cancellable_new();
        g_mutex_init(&o->lock);
        o->thread = g_thread_try_new("setting-bluez", observe, o, NULL);
        if(!o->thread) {
            s->status = BT_SERVICE_DOWN;
            return true;
        }
    }
    g_mutex_lock(&o->lock);
    o->retain = s->retain;
    if(!o->latest.report.status || o->latest.sequence != o->submitted ||
       !memcmp(&o->shown, &o->latest, sizeof(o->shown))) {
        g_mutex_unlock(&o->lock);
        return false;
    }
    bool reply = o->shown.sequence != o->latest.sequence;
    o->shown   = o->latest;
    g_mutex_unlock(&o->lock);
    const bluez_report_t * r = &o->shown.report;
    if(reply || s->binding != r->binding || s->flow.op == BT_SCANNING || s->flow.count) s->failure = o->shown.error;
    s->status                 = r->status;
    s->binding                = r->binding;
    s->background             = r->background;
    s->background_unavailable = r->background_unavailable;
    s->enabled                = r->enabled;
    s->discoverable           = r->discoverable;
    s->discoverable_timeout   = r->timeout;
    s->truncated              = r->truncated;
    s->scan_generation        = r->completed;
    s->pending                = BT_NO_WRITE;
    s->flow = o->shown.flow.count ? o->shown.flow : (bt_flow_t){.op = r->scanning ? BT_SCANNING : BT_IDLE, .id = -1};
    g_strlcpy(s->name, r->name, sizeof(s->name));
    s->count = 0;
    for(int i = 0; i < BT_CAPACITY; i++) {
        const bluez_peer_t * d = &r->peers[i];
        s->token[i]            = d->token;
        s->named[i]            = d->named;
        s->devices[i]          = (bt_device_t){.type      = d->type,
                                               .pairing   = d->blocked ? BT_BROADCAST_ONLY : BT_JUST_WORKS,
                                               .name      = d->name,
                                               .address   = d->address,
                                               .transport = d->transport,
                                               .battery   = d->battery,
                                               .rssi      = d->rssi,
                                               .paired    = d->paired,
                                               .connected = d->connected,
                                               .visible   = d->visible,
                                               .retry     = d->retry};
        if(d->token) s->count = i + 1;
    }
    return true;
}

static void close_bt(bt_snapshot_t * s)
{
    observer_t * o = s->context;
    if(!o) return;
    g_cancellable_cancel(o->quit);
    if(o->thread) {
        command_t * quit = g_new0(command_t, 1);
        quit->action     = QUIT;
        g_async_queue_push_front(o->queue, quit);
        g_thread_join(o->thread);
    }
    g_async_queue_unref(o->queue);
    g_object_unref(o->quit);
    g_mutex_clear(&o->lock);
    g_free(o);
    *s = (bt_snapshot_t){.audio_output = BT_SYSTEM_AUDIO};
}

const bt_backend_t device_bluetooth_backend = {.init         = init,
                                               .power        = power,
                                               .discoverable = discoverable,
                                               .rename       = rename_adapter,
                                               .start        = start,
                                               .confirm      = confirm,
                                               .cancel       = cancel,
                                               .poll         = poll_bt,
                                               .reconnect    = reconnect,
                                               .foreground   = foreground,
                                               .close        = close_bt};
