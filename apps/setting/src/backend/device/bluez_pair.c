/* An outbound job uses the very same private sender for Agent1 and Device1.
 * Never request the default agent, change Trusted, or accept an inbound pair. */
#include "backend/device/bluez.h"

#include <string.h>

#define MANAGER "org.bluez.AgentManager1"
#define REJECTED "org.bluez.Error.Rejected"
#ifdef PGS_BT_FIXTURE
#define PAIR_MS 1000
#define TRANSPORT_MS 600
#else
#define PAIR_MS 60000
#define TRANSPORT_MS 4000
#endif

typedef struct
{
    bluez_t * b;
    bluez_control_t * control;
    GDBusProxy *adapter, *device;
    const char *owner, *path;
    uint64_t token, binding;
    gint64 deadline;
    bt_flow_t flow;
    GDBusMethodInvocation * question;
    const char * failure;
    bool active, released, audio;
    bluez_api_t api;
} job_t;

static const char agent_xml[] = "<node><interface name='org.bluez.Agent1'>"
                                "<method name='Release'/>"
                                "<method name='RequestPinCode'><arg type='o'/><arg type='s' direction='out'/></method>"
                                "<method name='DisplayPinCode'><arg type='o'/><arg type='s'/></method>"
                                "<method name='RequestPasskey'><arg type='o'/><arg type='u' direction='out'/></method>"
                                "<method name='DisplayPasskey'><arg type='o'/><arg type='u'/><arg type='q'/></method>"
                                "<method name='RequestConfirmation'><arg type='o'/><arg type='u'/></method>"
                                "<method name='RequestAuthorization'><arg type='o'/></method>"
                                "<method name='AuthorizeService'><arg type='o'/><arg type='s'/></method>"
                                "<method name='Cancel'/>"
                                "</interface></node>";

static bool flag(GDBusProxy * proxy, const char * name)
{
    g_autoptr(GVariant) value = g_dbus_proxy_get_cached_property(proxy, name);
    return value && g_variant_is_of_type(value, G_VARIANT_TYPE_BOOLEAN) && g_variant_get_boolean(value);
}

static bool bound(job_t * job)
{
    g_autofree char * owner =
        g_dbus_object_manager_client_get_name_owner(G_DBUS_OBJECT_MANAGER_CLIENT(job->b->manager));
    if(g_strcmp0(job->owner, owner) || g_dbus_connection_is_closed(job->b->bus)) return false;
    bluez_report_t * report       = &job->b->scratch;
    g_autoptr(GDBusProxy) adapter = bluez_adapter(job->b, report);
    return adapter == job->adapter && report->binding == job->binding && report->enabled;
}

static bool same_peer(job_t * job)
{
    g_autoptr(GDBusInterface) current = g_dbus_object_manager_get_interface(job->b->manager, job->path, BLUEZ_DEVICE);
    g_autoptr(GVariant) parent        = g_dbus_proxy_get_cached_property(job->device, "Adapter");
    return current == G_DBUS_INTERFACE(job->device) && bluez_matches(job->device, job->token) && parent &&
           g_variant_is_of_type(parent, G_VARIANT_TYPE_OBJECT_PATH) &&
           !strcmp(g_variant_get_string(parent, NULL), g_dbus_proxy_get_object_path(job->adapter));
}

static bool cancelled(job_t * job)
{
    return g_atomic_int_get(&job->control->cancel) || g_cancellable_is_cancelled(job->b->quit);
}

static void publish(job_t * job)
{
    job->control->publish(job->control->context, &job->flow);
}

static void dismiss(job_t * job, bool approve)
{
    if(job->question) {
        GDBusMethodInvocation * question = g_steal_pointer(&job->question);
        if(approve)
            g_dbus_method_invocation_return_value(question, NULL);
        else
            g_dbus_method_invocation_return_dbus_error(question, REJECTED, "Not confirmed");
    }
    job->flow.waiting   = false;
    job->flow.challenge = 0;
    job->flow.prompt    = BT_NO_PROMPT;
    job->flow.service   = NULL;
    job->flow.code = job->flow.entered = job->flow.duration_ms = 0;
    memset(job->flow.pin, 0, sizeof(job->flow.pin));
    publish(job);
}

static const char * service_label(const char * uuid)
{
    static const struct
    {
        const char *uuid, *label;
    } services[] = {
        {"00001124-0000-1000-8000-00805f9b34fb", "键鼠输入"}, {"00001812-0000-1000-8000-00805f9b34fb", "低功耗输入"},
        {"0000110b-0000-1000-8000-00805f9b34fb", "音频接收"}, {"0000110c-0000-1000-8000-00805f9b34fb", "媒体控制"},
        {"0000110e-0000-1000-8000-00805f9b34fb", "媒体控制"}, {"0000111e-0000-1000-8000-00805f9b34fb", "免提通话"},
        {"00001108-0000-1000-8000-00805f9b34fb", "耳机通话"}};
    for(unsigned i = 0; i < G_N_ELEMENTS(services); i++)
        if(!g_ascii_strcasecmp(services[i].uuid, uuid)) return services[i].label;
    return NULL;
}

static void agent_method(GDBusConnection * bus, const char * sender, const char * path, const char * iface,
                         const char * method, GVariant * args, GDBusMethodInvocation * invocation, gpointer data)
{
    (void)path;
    (void)iface;
    job_t * job = data;
    if(bus != job->b->bus || g_strcmp0(job->owner, sender)) goto reject;
    if(!strcmp(method, "Release") || !strcmp(method, "Cancel")) {
        if(!strcmp(method, "Release")) job->released = true;
        if(job->released || job->question) job->failure = "蓝牙验证已取消";
        dismiss(job, false);
        g_dbus_method_invocation_return_value(invocation, NULL);
        return;
    }
    const char * device;
    g_variant_get_child(args, 0, "&o", &device);
    if(!job->active || job->failure || job->question || cancelled(job) || g_get_monotonic_time() >= job->deadline ||
       strcmp(device, job->path) || !bound(job) || !same_peer(job))
        goto reject;

    bt_flow_t * f = &job->flow;
    if(!strcmp(method, "RequestPinCode") || !strcmp(method, "RequestPasskey")) {
        job->failure = "暂不支持在屏幕输入配对码";
        goto reject;
    }
    if(!strcmp(method, "DisplayPinCode")) {
        const char * pin;
        g_variant_get_child(args, 1, "&s", &pin);
        if(!*pin || strlen(pin) >= sizeof(f->pin)) goto reject;
        for(const char * p = pin; *p; p++)
            if(!g_ascii_isprint(*p)) goto reject;
        strcpy(f->pin, pin);
        f->prompt = BT_DISPLAY_CODE;
    } else if(!strcmp(method, "DisplayPasskey") || !strcmp(method, "RequestConfirmation")) {
        guint32 code;
        g_variant_get_child(args, 1, "u", &code);
        if(code > 999999) goto reject;
        g_snprintf(f->pin, sizeof(f->pin), "%06u", code);
        if(!strcmp(method, "DisplayPasskey")) {
            guint16 entered;
            g_variant_get_child(args, 2, "q", &entered);
            f->entered = MIN(entered, 6);
            f->prompt  = BT_DISPLAY_CODE;
        } else
            f->prompt = BT_MATCH_CODE;
    } else if(!strcmp(method, "RequestAuthorization") && f->op == BT_PAIR) {
        f->prompt = BT_AUTHORIZE;
    } else if(!strcmp(method, "AuthorizeService")) {
        const char * uuid;
        g_variant_get_child(args, 1, "&s", &uuid);
        f->service = service_label(uuid);
        if(!f->service) {
            job->failure = "暂不支持此蓝牙服务";
            goto reject;
        }
        f->prompt = BT_SERVICE;
    } else
        goto reject;

    f->waiting     = true;
    f->duration_ms = (uint32_t)MAX(1, (job->deadline - g_get_monotonic_time()) / 1000);
    f->challenge   = ++job->b->challenge;
    if(!f->challenge) f->challenge = ++job->b->challenge;
    if(f->prompt == BT_DISPLAY_CODE)
        g_dbus_method_invocation_return_value(invocation, NULL);
    else
        job->question = invocation; /* owned until answered or rejected */
    publish(job);
    return;
reject:
    g_dbus_method_invocation_return_dbus_error(invocation, REJECTED, "Unexpected request");
}

static const GDBusInterfaceVTable agent = {.method_call = agent_method};

static bool agent_call(job_t * job, const char * name, GVariant * args)
{
    g_autoptr(GVariant) result =
        g_dbus_connection_call_sync(job->b->bus, job->owner, "/org/bluez", MANAGER, name, args, G_VARIANT_TYPE_UNIT,
                                    G_DBUS_CALL_FLAGS_NO_AUTO_START, 2000, job->b->quit, NULL);
    return result != NULL;
}

typedef struct
{
    bool done;
    GError * error;
} reply_t;

static void finished(GObject * bus, GAsyncResult * result, gpointer data)
{
    reply_t * reply              = data;
    g_autoptr(GVariant) response = g_dbus_connection_call_finish(G_DBUS_CONNECTION(bus), result, &reply->error);
    reply->done                  = true;
}

static const char * failure(GError * error, bt_operation_t op)
{
    g_autofree char * name = g_dbus_error_get_remote_error(error);
    if(!name) return "操作结果待确认，请刷新";
    if(strstr(error->message, "profile-unavailable")) return "蓝牙音频协议未就绪";
    if(g_str_has_suffix(name, ".UnknownMethod") || g_str_has_suffix(name, ".InvalidArgs") ||
       strstr(error->message, "invalid-argument"))
        return "蓝牙服务接口不兼容";
    if(g_str_has_suffix(name, ".NotReady") || strstr(error->message, "adapter-not-powered")) return "蓝牙适配器未就绪";
    if(strstr(error->message, "connection-page-timeout") || strstr(error->message, "connection-timeout"))
        return "连接超时，请检查设备是否开机";
    if(strstr(error->message, "connection-refused")) return "对方拒绝连接，请检查设备";
    if(strstr(error->message, "connection-key-missing")) return "配对信息不匹配，请检查设备";
    if(strstr(error->message, "connection-concurrent-connection-limit")) return "设备连接数已达上限";
    if(strstr(error->message, "connection-busy")) return "蓝牙忙，请稍后重试";
    if(strstr(error->message, "connection-aborted-by-remote") || strstr(error->message, "connection-abort-by-remote"))
        return "对方已中止连接";
    if(strstr(error->message, "connection-aborted-by-local") || strstr(error->message, "connection-abort-by-local") ||
       strstr(error->message, "connection-canceled"))
        return "本机已中止连接";
    if(g_str_has_suffix(name, ".AuthenticationTimeout")) return "配对超时，请重新尝试";
    if(g_str_has_suffix(name, ".AuthenticationRejected")) return "对方拒绝了配对";
    if(g_str_has_suffix(name, ".AuthenticationCanceled")) return "配对已取消";
    if(g_str_has_suffix(name, ".AuthenticationFailed")) return "蓝牙验证失败";
    if(g_str_has_suffix(name, ".InProgress")) return "设备正在处理其他请求";
    if(g_str_has_suffix(name, ".NotSupported")) return "设备不支持此操作";
    if(op == BT_CONNECT) return "连接失败，请检查设备状态";
    if(op == BT_DISCONNECT) return "断开失败，请刷新设备状态";
    if(op == BT_FORGET) return "移除未确认，请核对配对状态";
    return "操作失败，请检查设备状态";
}

static bool readback(job_t * job, bt_operation_t op)
{
    if(op == BT_FORGET) {
        g_autoptr(GDBusInterface) peer = g_dbus_object_manager_get_interface(job->b->manager, job->path, BLUEZ_DEVICE);
        return !peer;
    }
    if(!same_peer(job)) return false;
    if(op == BT_PAIR) return flag(job->device, "Paired");
    if(op == BT_CONNECT && !flag(job->device, "Paired")) return false;
    if(job->audio && !!bluez_audio_transport(job->b, job->path) != (op == BT_CONNECT)) return false;
    g_autoptr(GVariant) connected = g_dbus_proxy_get_cached_property(job->device, "Connected");
    return connected && g_variant_is_of_type(connected, G_VARIANT_TYPE_BOOLEAN) &&
           g_variant_get_boolean(connected) == (op == BT_CONNECT);
}

/* Pair is asynchronous: a blocking call on this connection would prevent
 * Agent1 callbacks from ever reaching the user. All callbacks and the
 * stack-owned reply are drained before the job goes out of scope. */
static const char * run(job_t * job, bt_operation_t op)
{
    /* Registration/StopDiscovery can have queued removals. Apply them
     * before resolving the first call and again before a follow-up Connect. */
    GMainContext * context = g_main_context_get_thread_default();
    for(int i = 0; i < 128 && g_main_context_iteration(context, FALSE); i++) {
    }
    if(job->failure) return job->failure;
    if(cancelled(job)) return "操作已取消";
    if(!bound(job) || !same_peer(job)) return "设备已变化，请重新选择";
    if(job->flow.op == BT_FORGET && !flag(job->device, "Paired")) return "配对状态已变化";
    bool profile = false;
    if(op == BT_DISCONNECT) job->audio = bluez_audio_sink(job->device) || bluez_audio_transport(job->b, job->path);
    if(op == BT_CONNECT || op == BT_PAIR) {
        g_autoptr(GVariant) paired = g_dbus_proxy_get_cached_property(job->device, "Paired");
        if(!paired || !g_variant_is_of_type(paired, G_VARIANT_TYPE_BOOLEAN) || flag(job->device, "Blocked") ||
           g_variant_get_boolean(paired) != (op == BT_CONNECT))
            return "设备状态已变化，请刷新";
        job->audio = bluez_audio_sink(job->device);
        if(op == BT_CONNECT && job->audio) {
            if(!bluez_ensure_source(job->b, job->adapter, job->control))
                return cancelled(job) ? "操作已取消" : "蓝牙音频发送服务未就绪";
            if(cancelled(job) || job->failure || !bound(job) || !same_peer(job) || !flag(job->device, "Paired") ||
               flag(job->device, "Blocked"))
                return "设备状态已变化";
        }
        if(flag(job->device, "Connected")) {
            if(op == BT_PAIR) return "设备状态已变化，请刷新";
            if(!job->audio || bluez_audio_transport(job->b, job->path)) return NULL;
            /* Pair can leave an ACL link without a usable A2DP transport. */
            if(!job->api.connect_profile) return "设备不支持单独连接音频";
            profile = true;
        } else if(op == BT_CONNECT && job->audio && bluez_audio_transport(job->b, job->path))
            return "上次音频连接正在释放，请稍后重试";
    } else if(!flag(job->device, op == BT_FORGET ? "Paired" : "Connected"))
        return "设备状态已变化";
    bool remove = op == BT_FORGET;
    if(remove) {
        /* A peer can reappear between Disconnect and RemoveDevice. Do not
         * ask the daemon to tear down a live HID while deleting its bond. */
        g_autoptr(GVariant) link = g_dbus_proxy_get_cached_property(job->device, "Connected");
        if(!link || !g_variant_is_of_type(link, G_VARIANT_TYPE_BOOLEAN) || g_variant_get_boolean(link) ||
           bluez_audio_transport(job->b, job->path))
            return "设备未断开，未移除配对";
    }
    const char * method             = profile            ? "ConnectProfile"
                                      : remove           ? "RemoveDevice"
                                      : op == BT_PAIR    ? "Pair"
                                      : op == BT_CONNECT ? "Connect"
                                                         : "Disconnect";
    g_autoptr(GCancellable) cancel  = g_cancellable_new();
    reply_t reply                   = {0};
    job->active                     = op == BT_PAIR || op == BT_CONNECT;
    job->flow.steps[job->flow.step] = op == BT_PAIR      ? BT_BOND
                                      : op == BT_CONNECT ? BT_LINK
                                      : remove           ? BT_REMOVE
                                                         : BT_DROP;
    job->deadline                   = g_get_monotonic_time() + (op == BT_PAIR ? PAIR_MS : 15000) * 1000;
    GVariant * args                 = NULL;
    if(remove)
        args = g_variant_new("(o)", job->path);
    else if(profile)
        args = g_variant_new("(s)", BLUEZ_AUDIO_SINK);
    else if(op == BT_CONNECT)
        args = bluez_connect_args(&job->api, job->device);
    else if(op == BT_DISCONNECT && job->api.disconnect_type)
        args = g_variant_new("(s)", "auto");
    if(remove && cancelled(job)) {
        g_variant_unref(args);
        return "已取消忽略";
    }
    g_dbus_connection_call(job->b->bus, job->owner, remove ? g_dbus_proxy_get_object_path(job->adapter) : job->path,
                           remove ? BLUEZ_ADAPTER : BLUEZ_DEVICE, method, args, G_VARIANT_TYPE_UNIT,
                           G_DBUS_CALL_FLAGS_NO_AUTO_START, 65000, cancel, finished, &reply);
    job->flow.committed = remove;
    publish(job);
    gint64 settle = 0;
    while(!job->failure) {
        for(int i = 0; i < 64 && g_main_context_iteration(context, FALSE); i++) {
        }
        gint64 now = g_get_monotonic_time();
        if(job->failure) break;
        /* Local cancellation cannot revoke a submitted RemoveDevice. Keep
         * observing its one reply, except when the observer itself exits. */
        if(g_cancellable_is_cancelled(job->b->quit) || (!remove && cancelled(job)))
            job->failure = job->flow.op == BT_FORGET ? "移除已停止，请核对设备状态" : "操作已取消";
        else if(!bound(job) || (!remove && !same_peer(job)))
            job->failure = "设备已变化，请刷新";
        else if(now >= job->deadline)
            job->failure = remove ? "移除结果待确认，请刷新" : "操作超时，请检查设备";
        else if(reply.done) {
            if(reply.error) {
                /* BlueZ may have completed a racing operation itself. Do
                 * not resubmit it, or treat a bare ACL as audio readiness. */
                if((op == BT_CONNECT || op == BT_DISCONNECT) && readback(job, op)) break;
                job->failure = failure(reply.error, op);
            } else if(readback(job, op)) {
                break;
            } else if(!settle) {
                settle = now + (job->audio ? TRANSPORT_MS : 1500) * 1000;
            } else if(now >= settle) {
                /* Connect may succeed on a control profile alone. Only a
                 * confirmed success can advance to this one distinct call;
                 * keep the original job deadline, owner and cancellation. */
                if(op == BT_CONNECT && job->audio && !profile && job->api.connect_profile &&
                   flag(job->device, "Connected") && flag(job->device, "Paired") && !flag(job->device, "Blocked") &&
                   bluez_source_ready(job->adapter) && bluez_audio_sink(job->device) &&
                   !bluez_audio_transport(job->b, job->path)) {
                    profile            = true;
                    settle             = 0;
                    reply.done         = false;
                    job->flow.steps[0] = BT_SERVICES;
                    publish(job);
                    g_dbus_connection_call(job->b->bus, job->owner, job->path, BLUEZ_DEVICE, "ConnectProfile",
                                           g_variant_new("(s)", BLUEZ_AUDIO_SINK), G_VARIANT_TYPE_UNIT,
                                           G_DBUS_CALL_FLAGS_NO_AUTO_START, 15000, cancel, finished, &reply);
                } else if(job->audio && op == BT_DISCONNECT)
                    job->failure = "音频断开未完成，请刷新";
                else
                    job->failure = job->audio && op == BT_CONNECT ? "音频连接未就绪" : "设备状态未确认，请刷新";
            }
        } else if(job->question && (uint32_t)g_atomic_int_get(&job->control->answer) == job->flow.challenge) {
            dismiss(job, true);
        } else if(job->flow.waiting) {
            unsigned left = (unsigned)((job->deadline - now + 999999) / G_USEC_PER_SEC);
            if(left != (job->flow.duration_ms + 999) / 1000) {
                job->flow.duration_ms = left * 1000;
                publish(job);
            }
        }
        if(!job->failure) g_usleep(20000);
    }
    job->active = false;
    dismiss(job, false);
    if(!reply.done) {
        g_cancellable_cancel(cancel);
        while(!reply.done) g_main_context_iteration(context, TRUE);
        /* Cancelling a local D-Bus wait does not cancel the radio operation.
         * Never undo an already established bond or an existing link. */
        if(bound(job) && same_peer(job) &&
           ((op == BT_PAIR && !flag(job->device, "Paired")) || (op == BT_CONNECT && !flag(job->device, "Connected")))) {
            if(op == BT_PAIR && job->api.cancel_type) {
                /* Rockchip CancelPairing(s) removes a bond if pairing just
                 * finished. Drop only our private sender instead: BlueZ's
                 * requestor-exit handler cancels a still-pending pair. */
                g_dbus_connection_close_sync(job->b->bus, NULL, NULL);
            } else if(!profile) {
                GVariant * stop_args =
                    op == BT_CONNECT && job->api.disconnect_type ? g_variant_new("(s)", "auto") : NULL;
                g_autoptr(GVariant) result = g_dbus_connection_call_sync(
                    job->b->bus, job->owner, job->path, BLUEZ_DEVICE, op == BT_PAIR ? "CancelPairing" : "Disconnect",
                    stop_args, G_VARIANT_TYPE_UNIT, G_DBUS_CALL_FLAGS_NO_AUTO_START, 1500, NULL, NULL);
            }
        }
    }
    g_clear_error(&reply.error);
    return job->failure;
}

const char * bluez_operate(bluez_t * b, GDBusProxy * adapter, uint64_t binding, uint64_t token, bt_operation_t op,
                           int slot, bluez_control_t * control)
{
    g_autoptr(GDBusProxy) device = bluez_target(b, binding, token);
    g_autofree char * owner      = g_dbus_proxy_get_name_owner(adapter);
    if(!device || !owner || !g_dbus_is_unique_name(owner)) return "设备已离开，请重新扫描";
    job_t job = {.b       = b,
                 .adapter = adapter,
                 .device  = device,
                 .owner   = owner,
                 .control = control,
                 .path    = g_dbus_proxy_get_object_path(device),
                 .token   = token,
                 .binding = binding,
                 .flow    = {.op = op, .id = slot, .count = 1}};
    if(op == BT_FORGET && !flag(device, "Connected")) return run(&job, op);
    if(!bluez_device_api(b, owner, job.path, &job.api)) return "无法确认蓝牙设备接口";
    if(op == BT_DISCONNECT) return run(&job, op);
    if(op == BT_FORGET) {
        job.flow.count     = 2;
        job.flow.steps[1]  = BT_REMOVE;
        const char * error = run(&job, BT_DISCONNECT);
        if(error) return error;
        job.flow.step = 1;
        return run(&job, BT_FORGET);
    }
    if(cancelled(&job)) return "操作已取消";
    g_autoptr(GDBusNodeInfo) info = g_dbus_node_info_new_for_xml(agent_xml, NULL);
    if(!info) return "无法初始化配对";
    char path[80];
    g_snprintf(path, sizeof(path), "/com/pgs/setting/agent_%" G_GUINT64_FORMAT, (guint64)++b->serial);
    guint id = g_dbus_connection_register_object(b->bus, path, info->interfaces[0], &agent, &job, NULL, NULL);
    if(!id) return "无法注册配对代理";
    const char * error = "无法注册配对代理";
    if(agent_call(&job, "RegisterAgent", g_variant_new("(os)", path, "DisplayYesNo"))) {
        error = run(&job, op);
        if(op == BT_PAIR && !error) {
            error = run(&job, BT_CONNECT);
            if(error) error = job.audio ? "已配对，音频连接未完成" : "已配对，连接未完成";
        }
        if(!g_dbus_connection_is_closed(b->bus) && !job.released &&
           !agent_call(&job, "UnregisterAgent", g_variant_new("(o)", path)))
            g_dbus_connection_close_sync(b->bus, NULL, NULL);
    } else {
        /* Release any registration left behind by a lost RegisterAgent reply. */
        g_dbus_connection_close_sync(b->bus, NULL, NULL);
    }
    g_dbus_connection_unregister_object(b->bus, id);
    return error;
}
