#include "backend/settings_backend.h"
#include "backend/common/packages.h"
#include "backend/common/storage.h"
#include "backend/common/system.h"
#include "backend/common/uart_hid.h"
#include "pgs_settings.h"
#include "pgs_clock.h"
#include "backend/device/about.h"
#include "backend/device/playback.h"
#include "backend/device/capture.h"
#include "menus/audio/feedback/feedback.h"
#include "backend/device/wlan.h"

#include <glib.h>

#include <stdlib.h>
#include <string.h>

static const setting_id_t ids[PREF_COUNT] = {[PREF_BRIGHTNESS]  = KEY_DISPLAY_BRIGHTNESS,
                                             [PREF_DIM]         = KEY_DISPLAY_DIM_LEVEL,
                                             [PREF_DIM_TIMEOUT] = KEY_DISPLAY_DIM,
                                             [PREF_OFF_TIMEOUT] = KEY_DISPLAY_TIMEOUT,
                                             [PREF_VOLUME]      = KEY_SOUND_VOLUME,
                                             [PREF_MUTED]       = KEY_SOUND_MUTE,
                                             [PREF_KEYS]        = KEY_SOUND_KEYS,
                                             [PREF_PROMPTS]     = KEY_SOUND_SYSTEM,
                                             [PREF_WARNING]     = KEY_BATTERY_WARNING,
                                             [PREF_SAVER]       = KEY_BATTERY_SAVER};

typedef struct
{
    pgs_settings_t * client;
    pgs_snapshot_t committed, confirmation;
    preferences_t draft, sent;
    unsigned dirty, inflight, job, delay;
    system_result_t reset;
    unsigned reset_job;
    platform_info_t info, pending_info;
    clock_info_t pending_clock;
    bool inspect_clock, inspect_usb;
    unsigned usb_session;
    usb_info_t pending_usb;
    GThread * audio_reader;
    audio_inventory_t pending_audio;
    gint audio_ready;
    mic_filter_t input_filter;
    input_command_t input_command;
    bool inspect_inputs, input_applied;
    gint cancel_input;
    gint64 next_audio;
    /* Only the UI owns queued. One immutable job shares the inventory worker. */
    bool queued, applying;
    playback_target_t queued_target, worker_target;
    playback_status_t worker_result;
    gint generation, worker_generation;
    unsigned audio_session, worker_session, draft_session, sent_session;
    GThread * info_reader;
    gint info_ready;
    unsigned elapsed;
    GThread * keyboard_reader;
    gint keyboard_ready;
    keyboard_info_t pending_keyboard, local_keyboard;
    uint64_t binding, reader_binding;
    gint64 next_scan, next_battery, next_cache;
    bool watched, visible;
} device_t;

static uint8_t from_wire(int field, uint32_t value)
{
    if(field == PREF_WARNING) return value / BATTERY_WARNING_STEP;
    if(field != PREF_DIM_TIMEOUT && field != PREF_OFF_TIMEOUT) return value;
    return pref_preset(field, value);
}

static const char * display_notice(const pgs_display_t * s)
{
    if(!s->valid || !strcmp(s->status, "PreferencesOnly")) return "仅保存偏好 · 未控制屏幕";
    if(!strcmp(s->status, "Waiting")) return !strcmp(s->reason, "NotPrepared") ? "等待屏幕就绪" : "未找到匹配的屏幕";
    if(!strcmp(s->status, "Failed")) return "屏幕状态待核对";
    if(!strcmp(s->reason, "NoWakeSource") || !strcmp(s->reason, "NoGuard") || !strcmp(s->reason, "NoForeground"))
        return "暂不能自动息屏";
    if(!strcmp(s->reason, "SameLevel")) return "主亮度与变暗亮度同档";
    if(!s->can_dim && !s->can_off) return "仅控制主亮度 · 自动调节未启用";
    if(!s->can_off) return "自动息屏未启用";
    if(!s->can_dim) return "自动变暗未启用";
    if(!strcmp(s->status, "Accepted")) return "驱动已接受 · 无硬件读回";
    return NULL;
}

static gpointer read_info(gpointer data)
{
    device_t * d = data;
    if(!d->inspect_usb) device_read_info(&d->pending_info);
#if !defined(PC_SIM) || !PC_SIM
    if(d->inspect_clock) device_clock_read(&d->pending_clock);
    if(d->inspect_usb) device_usb_read(&d->pending_usb);
#endif
    g_atomic_int_set(&d->info_ready, 1);
    return NULL;
}

static void poll_info(settings_data_t * data, device_t * d, uint32_t elapsed)
{
    if(d->info_reader && g_atomic_int_get(&d->info_ready)) {
        g_thread_join(d->info_reader);
        d->info_reader = NULL;
        g_atomic_int_set(&d->info_ready, 0);
        if(d->inspect_usb && data->usb_watched && d->usb_session == data->usb_session &&
           (data->usb_refresh || memcmp(&data->usb_info, &d->pending_usb, sizeof(data->usb_info)))) {
            data->usb_refresh  = false;
            data->usb_info     = d->pending_usb;
            data->info_changed = true;
        }
        if(d->inspect_clock && d->pending_clock.mode && memcmp(&data->clock, &d->pending_clock, sizeof(data->clock))) {
            data->clock        = d->pending_clock;
            data->info_changed = true;
        }
        if(!d->inspect_usb && memcmp(&d->info, &d->pending_info, sizeof(d->info))) {
            d->info                                = d->pending_info;
            data->values[KEY_ABOUT_MODEL].text     = d->info.model;
            data->values[KEY_MORE_ABOUT].text      = d->info.label;
            data->values[KEY_DEVICE_LABEL].text    = d->info.label;
            data->values[KEY_ABOUT_MEMORY].text    = d->info.memory;
            data->values[KEY_ABOUT_KERNEL].text    = d->info.kernel;
            data->values[KEY_ABOUT_PROCESSOR].text = d->info.soc;
            memcpy(data->partitions, d->info.partitions, sizeof(d->info.partitions));
            data->info_changed = true;
        }
    }
    if(data->info_watched) d->elapsed += elapsed;
    if(!d->info_reader && (data->request_info || (data->info_watched && d->elapsed >= 3000))) {
        data->request_info = false;
        d->elapsed         = 0;
        d->inspect_clock   = data->clock_watched;
        d->inspect_usb     = data->usb_watched;
        d->usb_session     = data->usb_session;
        d->info_reader     = g_thread_try_new("settings-info", read_info, d, NULL);
        if(!d->info_reader && d->inspect_usb) {
            data->usb_refresh  = false;
            data->usb_info     = (usb_info_t){.mode = USB_UNREADABLE};
            data->info_changed = true;
        }
        if(!d->info_reader && d->inspect_clock) {
            data->clock        = (clock_info_t){.mode = CLOCK_OBSERVED, .local_zone = ZONE_UNKNOWN};
            data->info_changed = true;
        }
    }
}

#define PLAYBACK_FIELDS (PREF_BIT(PREF_VOLUME) | PREF_BIT(PREF_MUTED))

static playback_target_t target_of(const preferences_t * p)
{
    return (playback_target_t){.volume = p->value[PREF_VOLUME], .muted = p->value[PREF_MUTED] != 0};
}

static void queue_playback(device_t * d, playback_target_t target)
{
    g_atomic_int_inc(&d->generation);
    d->queued_target = target;
    d->queued        = true;
}

static void project(settings_data_t * data)
{
    device_t * d                = data->preferences.context;
    const pgs_snapshot_t * s    = &d->committed;
    data->preferences.busy      = d->job || (d->dirty && !data->preferences.failed);
    data->preferences.available = s->has_values;
    data->display_notice        = display_notice(&s->display);
    data->preferences.can_reset = s->can_reset;
    for(int i = 0; i < PREF_COUNT; i++) {
        data->preferences.writable[ids[i]] = (s->writable & PREF_BIT(i)) && d->reset != SYSTEM_PENDING;
        const preferences_t * p = d->dirty & PREF_BIT(i) ? &d->draft : d->inflight & PREF_BIT(i) ? &d->sent : &s->prefs;
        if(s->has_values) data->values[ids[i]].number = from_wire(i, p->value[i]);
    }
    data->preferences.internal = s->internal;
    mic_filter_t * mic         = &data->preferences.mic;
    mic->loaded                = s->policy_valid;
    mic->count                 = s->excluded_count;
    for(unsigned i = 0; i < mic->count; i++) {
        strcpy(mic->excluded[i].card, s->excluded[i].card);
        mic->excluded[i].device = s->excluded[i].device;
    }
}

static void load(settings_data_t * data)
{
    *data                              = (settings_data_t){0};
    data->values[KEY_MIC_INPUT].number = MIC_NONE;
    data->audio.status                 = AUDIO_PROBING;
#if !defined(PC_SIM) || !PC_SIM
    data->usb_info.mode = USB_READING;
    data->clock         = (clock_info_t){.mode = CLOCK_PROBING, .local_zone = ZONE_UNKNOWN};
#endif
    data->preferences.notice = "正在连接设置服务";
    device_t * d             = calloc(1, sizeof(*d));
    if(!d) {
        data->usb_info.mode      = USB_UNREADABLE;
        data->clock.mode         = CLOCK_OBSERVED;
        data->audio.status       = AUDIO_UNREADABLE;
        data->preferences.notice = "设置服务不可用";
        return;
    }
    d->client                 = pgs_settings_open();
    data->preferences.context = d;
    data->request_info        = true;
}

static void refresh(settings_data_t * data)
{
    device_t * d = data->preferences.context;
    if(d) pgs_settings_refresh(d->client);
}

static void close_device(settings_data_t * data)
{
    device_t * d = data->preferences.context;
    if(!d) return;
    g_atomic_int_set(&d->cancel_input, 1);
    pgs_settings_close(d->client);
    if(d->info_reader) g_thread_join(d->info_reader);
    if(d->audio_reader) g_thread_join(d->audio_reader);
    if(d->keyboard_reader) g_thread_join(d->keyboard_reader);
    free(d);
    data->preferences.context = NULL;
}

static void flush(settings_data_t * data)
{
    device_t * d = data->preferences.context;
    if(!d) return;
    d->delay = 0;
    if(!d->dirty || d->job || data->preferences.failed) return;
    d->job = pgs_settings_apply(d->client, &d->committed, &d->draft, d->dirty);
    if(!d->job) {
        data->preferences.notice = "无法提交，请核对偏好";
        data->preferences.failed = true;
    } else {
        d->sent_session = d->draft_session;
        d->sent         = d->draft;
        d->inflight     = d->dirty;
    }
    d->dirty = 0;
    project(data);
}

static bool stage(settings_data_t * data, setting_id_t key, uint8_t value)
{
    device_t * d = data->preferences.context;
    if(!d || key <= KEY_NONE || key >= KEY_COUNT || !data->preferences.writable[key]) return false;
    int i = 0;
    while(i < PREF_COUNT && ids[i] != key) i++;
    if(i == PREF_COUNT) return false;
    preferences_t next = d->draft;
    next.value[i]      = value;
    unsigned patch     = PREF_BIT(i);
    if(i == PREF_BRIGHTNESS) {
        if(!data->preferences.writable[KEY_DISPLAY_DIM_LEVEL]) return false;
        patch                = PREF_LEVELS;
        next.value[PREF_DIM] = display_scaled_dim(value, data->dim_ratio);
    } else if(i == PREF_DIM_TIMEOUT || i == PREF_OFF_TIMEOUT) {
        if(!pref_seconds(i, value, &next.value[i])) return false;
    } else if(i == PREF_WARNING)
        next.value[i] = value * BATTERY_WARNING_STEP;
    if(!pref_valid(&next)) return false;
    if(i == PREF_DIM) data->dim_ratio = (display_dim_ratio_t){next.value[PREF_BRIGHTNESS], value};
    if(patch & PLAYBACK_FIELDS) {
        /* Invalidate an older unmute before even submitting this change.
         * Only a reduction to silence may precede a durable acknowledgement. */
        playback_target_t target = target_of(&next);
        if(target.muted || !target.volume)
            queue_playback(d, target);
        else {
            g_atomic_int_inc(&d->generation);
            d->queued = false;
        }
    }
    if(!d->dirty || (patch & PLAYBACK_FIELDS)) d->draft_session = data->audio_session;
    d->dirty |= patch;
    d->draft                 = next;
    d->delay                 = pref_fields[i].boolean ? 0 : i == PREF_VOLUME ? VOLUME_SETTLE_MS : 500;
    data->preferences.failed = false;
    data->preferences.notice = "正在保存偏好…";
    project(data);
    if(!d->delay) flush(data);
    return true;
}

static const char * notice(const pgs_snapshot_t * s, pgs_settings_result_t result)
{
    switch(result) {
        case PGS_SETTINGS_UNCERTAIN: return "保存结果待确认，请核对";
        case PGS_SETTINGS_CONFLICT: return "偏好已变更，请核对后重试";
        case PGS_SETTINGS_HARDWARE_FAILED: return "屏幕调节失败 · 偏好未保存";
        case PGS_SETTINGS_WRITE_FAILED: return "保存失败，请检查存储";
        case PGS_SETTINGS_INVALID: return "偏好无效，请调整";
        case PGS_SETTINGS_DENIED: return "没有修改权限";
        case PGS_SETTINGS_INCOMPATIBLE: return "设置服务版本不兼容";
        case PGS_SETTINGS_OFFLINE: return "设置服务离线";
        default: break;
    }
    if(!strcmp(s->state, "Uncertain")) return "保存结果待确认";
    if(!strcmp(s->state, "NeedsReset")) return "偏好损坏，请重置设置";
    if(!strcmp(s->reason, "UnsupportedSchema")) return "偏好版本不兼容 · 只读";
    if(!strcmp(s->reason, "NoMount")) return "用户分区未挂载 · 只读";
    if(!strcmp(s->reason, "ReadOnlyMount")) return "用户分区只读";
    if(!strcmp(s->reason, "StorageError") || !strcmp(s->reason, "StorageChanged")) return "存储异常 · 只读";
    if(!strcmp(s->reason, "InvalidDefaults")) return "出厂设置无效 · 只读";
    if(!s->writable) return "系统偏好只读";
    if(!strcmp(s->state, "Recovered")) return "已从备份读取";
    if(!strcmp(s->reason, "InvalidLegacy")) return "旧配置无效，已用默认值";
    return NULL;
}

static void receive(settings_data_t * data, const pgs_settings_event_t * e)
{
    device_t * d                 = data->preferences.context;
    const pgs_snapshot_t * s     = &e->snapshot;
    bool reset                   = e->job && e->job == d->reset_job;
    bool new_epoch               = strcmp(d->committed.epoch, s->epoch) != 0;
    uint32_t expected            = e->job && e->result == PGS_SETTINGS_OK ? e->revision : d->committed.prefs.revision;
    bool external                = new_epoch || s->prefs.revision != expected;
    pgs_settings_result_t result = e->result;
    if(!e->job && !external && result == PGS_SETTINGS_OK && d->committed.writable == s->writable &&
       d->committed.policy_valid == s->policy_valid && d->committed.excluded_count == s->excluded_count &&
       !memcmp(d->committed.excluded, s->excluded, sizeof(s->excluded)) && d->committed.can_reset == s->can_reset &&
       !strcmp(s->state, d->committed.state) && !strcmp(s->reason, d->committed.reason) &&
       s->internal == d->committed.internal && !pref_diff(&d->committed.prefs, &s->prefs)) {
        /* Runtime-only updates are not acknowledgements. In particular a
         * coalesced display + keyboard change must update BOTH modules. */
        if(!pgs_display_equal(&d->committed.display, &s->display)) {
            data->display_notice  = display_notice(&s->display);
            data->display_changed = true;
        }
        d->committed.display = s->display;
        if(d->committed.keyboard.generation != s->keyboard.generation) d->binding++;
        d->committed.keyboard = s->keyboard;
        return;
    }
    data->preferences_changed = true;
    if(!e->job && d->job) return; /* The worker always re-reads after a request. */
    if(e->job) {
        if(e->job != d->job) return;
        d->job = 0;
        if(reset) d->reset = result == PGS_SETTINGS_OK ? SYSTEM_DONE : SYSTEM_FAILED;
    }
    if(d->dirty && (external || (d->dirty & ~s->writable)) && result == PGS_SETTINGS_OK) result = PGS_SETTINGS_CONFLICT;
    if(result == PGS_SETTINGS_INVALID && !reset && !external && s->writable) {
        /* Keep the rejected batch for an explicit correction, never retry
         * automatically. Edits made during the call take precedence. */
        d->dirty |= d->inflight;
        data->preferences.failed = true;
    } else if(result != PGS_SETTINGS_OK) {
        data->preferences.failed =
            e->job || d->dirty || result == PGS_SETTINGS_CONFLICT || result == PGS_SETTINGS_UNCERTAIN;
        d->dirty = d->delay = 0;
    } else if(e->job) {
        if(reset) d->dirty = d->delay = 0;
        data->preferences.failed = false;
    }

    /* A successful local brightness change does not redefine the ratio.
     * Only explicit dim changes, reloads, rollback and external levels do. */
    if(reset || new_epoch || (result != PGS_SETTINGS_OK && result != PGS_SETTINGS_INVALID) ||
       (external && (pref_diff(&d->committed.prefs, &s->prefs) & PREF_LEVELS)))
        data->dim_ratio = (display_dim_ratio_t){s->prefs.value[PREF_BRIGHTNESS], s->prefs.value[PREF_DIM]};
    if(new_epoch) {
        data->audio_session++;
        data->request_playback = false;
        data->playback         = PLAYBACK_CHECKING;
        data->input_command.op = INPUT_NO_WRITE;
        data->feedback         = FEEDBACK_NONE;
    }
    bool current      = !data->audio_suspended && (!e->job || d->sent_session == data->audio_session);
    bool audio_job    = e->job && (reset || (d->inflight & PLAYBACK_FIELDS));
    bool audio_change = d->committed.has_values && (pref_diff(&d->committed.prefs, &s->prefs) & PLAYBACK_FIELDS);
    if(new_epoch && result == PGS_SETTINGS_OK && s->has_values) {
        d->queued           = false;
        data->request_audio = !data->audio_suspended;
    }
    if(result == PGS_SETTINGS_OK && s->has_values && !(d->dirty & PLAYBACK_FIELDS)) {
        playback_target_t target = target_of(&s->prefs);
        /* Don't overwrite a hardware mute just because a page was opened. */
        bool quiet = target.muted || !target.volume;
        if((audio_job || audio_change || new_epoch) && (quiet || (current && !new_epoch))) queue_playback(d, target);
    } else if(!s->has_values || result != PGS_SETTINGS_OK) {
        /* Keep a safety mute, but never raise the level on a failed save. */
        if(d->queued && d->queued_target.volume && !d->queued_target.muted) d->queued = false;
        if(d->audio_reader && d->applying && !d->worker_target.muted && d->worker_target.volume)
            g_atomic_int_inc(&d->generation);
    }
    /* Only our acknowledged patch can emit a confirmation, never a
     * subscription, reset, failed save or overwritten revision. */
    if(current && e->job && !reset && !external && result == PGS_SETTINGS_OK && s->has_values && !d->dirty &&
       !(pref_diff(&d->sent, &s->prefs) & d->inflight)) {
        for(int i = PREF_COUNT - 1; i >= 0; i--) {
            if(d->inflight & PREF_BIT(i)) {
                feedback_saved(data, ids[i], s->prefs.value[i]);
                break;
            }
        }
    }
    d->inflight = 0;
    if(new_epoch || d->committed.keyboard.generation != s->keyboard.generation) d->binding++;
    d->committed = *s;
    for(int i = 0; i < PREF_COUNT; i++)
        if(!(d->dirty & PREF_BIT(i))) d->draft.value[i] = s->prefs.value[i];
    data->preferences.notice = d->dirty && !data->preferences.failed ? "正在保存偏好…" : notice(s, result);
    if(data->preferences.failed && !data->preferences.notice) data->preferences.notice = "请核对当前偏好";
    project(data);
}

static gpointer read_keyboard_info(gpointer context)
{
    device_t * d = context;
#ifdef SETTINGS_TEST
    const char * root = g_getenv("PGS_TEST_ROOT");
    if(root && *root) {
        g_autofree char * sys = g_build_filename(root, "sys", NULL);
        uart_hid_read(&d->pending_keyboard, sys);
    }
#else
    uart_hid_read(&d->pending_keyboard, "/sys");
#endif
    g_atomic_int_set(&d->keyboard_ready, 1);
    return NULL;
}

static const char * battery_status(const pgs_keyboard_t * k)
{
    if(!k->valid) return "暂无键盘数据";
    if(!strcmp(k->link, "Absent") || !strcmp(k->link, "Waiting")) return "键盘未连接";
    if(!strcmp(k->link, "Disabled")) return "键盘查询未启用";
    if(!strcmp(k->link, "Unsupported")) return "键盘协议不支持";
    if(!strcmp(k->link, "Ambiguous")) return "检测到多个键盘接口";
    if(!strcmp(k->link, "Unavailable")) return "键盘暂不可用";
    if(!strcmp(k->sample, "Stale")) return "电量数据已过期";
    if(!strcmp(k->reason, "Timeout") || !strcmp(k->reason, "WriteError"))
        return k->has_level ? "上次读数 · 查询超时" : "键盘查询超时";
    return k->has_level ? NULL : "等待键盘上报电量";
}

static void poll_keyboard(settings_data_t * data, device_t * d)
{
    const pgs_snapshot_t * s = &d->committed;
    const pgs_keyboard_t * k = &s->keyboard;
    gint64 now               = g_get_monotonic_time();
    bool recent              = *s->epoch && pgs_settings_recent(d->client);
    bool visible             = data->battery_visible || data->keyboard_watched;
    if(visible && (!d->visible || now >= d->next_cache)) {
        d->next_cache = now + 5 * G_USEC_PER_SEC;
        pgs_settings_refresh(d->client);
    }
    d->visible = visible;
    if(!data->battery_watched)
        d->next_battery = 0;
    else if(!s->internal && recent && k->valid && now >= d->next_battery) {
        pgs_settings_keyboard_refresh(d->client, s, PGS_KBD_BATTERY);
        d->next_battery = now + 5 * G_USEC_PER_SEC;
    }
    bool fresh          = recent && k->valid && !s->internal && !strcmp(k->sample, "Fresh");
    bool reported       = fresh && k->has_level;
    unsigned level      = reported ? k->level : 0;
    unsigned charge     = !fresh                           ? CHARGE_UNKNOWN
                          : k->charge == PGS_CHARGE_ACTIVE ? CHARGE_ACTIVE
                          : k->charge == PGS_CHARGE_IDLE   ? CHARGE_IDLE
                                                           : CHARGE_UNKNOWN;
    const char * notice = s->internal ? NULL : !recent ? "设置服务不可用" : battery_status(k);
    if(data->battery.level_reported != reported || data->values[KEY_BATTERY_LEVEL].number != level ||
       data->values[KEY_BATTERY_CHARGING].number != charge || data->battery_notice != notice) {
        data->battery.level_reported              = reported;
        data->values[KEY_BATTERY_LEVEL].number    = level;
        data->values[KEY_BATTERY_CHARGING].number = charge;
        data->battery_notice                      = notice;
        data->battery_changed                     = true;
    }

    if(d->watched != data->keyboard_watched || (d->watched && d->reader_binding != d->binding)) {
        if(d->watched != data->keyboard_watched) d->binding++;
        d->watched             = data->keyboard_watched;
        d->next_scan           = 0;
        d->local_keyboard      = (keyboard_info_t){0};
        data->keyboard_changed = true;
    }
    if(d->keyboard_reader && g_atomic_int_get(&d->keyboard_ready)) {
        g_thread_join(d->keyboard_reader);
        d->keyboard_reader = NULL;
        g_atomic_int_set(&d->keyboard_ready, 0);
        if(d->watched && d->reader_binding == d->binding) {
            d->local_keyboard      = d->pending_keyboard;
            data->keyboard_changed = true;
        }
    }
    if(!d->watched) {
        data->request_keyboard = false;
        data->keyboard_info    = (keyboard_info_t){0};
        return;
    }
    if(data->request_keyboard) {
        pgs_settings_keyboard_refresh(d->client, s, PGS_KBD_DETAILS);
        data->request_keyboard = false;
        d->next_scan           = 0;
    }
    if(!d->keyboard_reader && now >= d->next_scan) {
        d->reader_binding  = d->binding;
        d->next_scan       = now + G_USEC_PER_SEC;
        d->keyboard_reader = g_thread_new("keyboard-info", read_keyboard_info, d);
    }
    keyboard_info_t info = d->local_keyboard;
    if(recent && k->valid && k->has_protocol && info.state == KBD_ENUMERATED && !strcmp(info.port, k->port) &&
       !strcmp(info.instance, k->instance)) {
        info.has_escreen_version = true;
        info.escreen_version     = k->protocol;
    }
    if(data->keyboard_info.has_escreen_version != info.has_escreen_version ||
       data->keyboard_info.escreen_version != info.escreen_version)
        data->keyboard_changed = true;
    data->keyboard_info = info;
}

static gpointer read_audio(gpointer context)
{
    device_t * d = context;
#if defined(PC_SIM) && PC_SIM
    d->pending_audio = (audio_inventory_t){.status = AUDIO_UNREADABLE};
    d->worker_result = PLAYBACK_UNSUPPORTED;
#else
    audio_read_inventory(&d->pending_audio, "");
    if(d->inspect_inputs)
        d->input_applied = capture_probe(&d->pending_audio, &d->input_filter, &d->input_command, &d->cancel_input);
    d->worker_result =
        device_playback(&d->pending_audio, d->worker_target, d->applying, &d->generation, d->worker_generation);
#endif
    g_atomic_int_set(&d->audio_ready, 1);
    return NULL;
}

static void poll_audio(settings_data_t * data, device_t * d)
{
    playback_status_t before = data->playback;
    bool busy                = data->playback_busy;
    if(d->audio_session != data->audio_session) {
        /* Invalidate work from the old foreground or settings owner.
         * A safety mute is allowed to finish; a delayed unmute is not. */
        d->audio_session = data->audio_session;
        g_atomic_int_set(&d->cancel_input, 1);
        if(d->audio_reader && d->applying && d->worker_target.volume && !d->worker_target.muted)
            g_atomic_int_inc(&d->generation);
        if(d->queued && d->queued_target.volume && !d->queued_target.muted) d->queued = false;
        d->next_audio = 0;
    }
    if(data->request_playback && !data->audio_suspended) {
        data->request_playback = false;
        if(d->committed.has_values && !data->preferences.failed && !data->preferences.busy)
            queue_playback(d, target_of(&d->committed.prefs));
    }
    if(d->audio_reader && d->input_command.op &&
       (!data->input_watched || !data->input_command.op ||
        memcmp(&d->input_filter, &data->preferences.mic, sizeof(d->input_filter))))
        g_atomic_int_set(&d->cancel_input, 1);
    if(d->audio_reader && g_atomic_int_get(&d->audio_ready)) {
        g_thread_join(d->audio_reader);
        d->audio_reader = NULL;
        g_atomic_int_set(&d->audio_ready, 0);
        bool fresh = d->worker_session == data->audio_session;
        if(fresh && d->worker_generation == g_atomic_int_get(&d->generation)) {
            data->playback = d->worker_result;
            /* A missing endpoint is a deferred preference, not a failed
             * write. Retry when this page next detects the exact board. */
            if(d->applying && d->worker_result == PLAYBACK_WAIT) d->queued = true;
        }
        d->applying = false;
        if(fresh && d->input_command.op) {
            data->input_failed     = !d->input_applied;
            data->input_command.op = INPUT_NO_WRITE;
            data->audio_changed    = true;
        }
        if(fresh && memcmp(&data->audio, &d->pending_audio, sizeof(data->audio))) {
            data->audio         = d->pending_audio;
            data->audio_changed = true;
        }
    }
    gint64 now = g_get_monotonic_time();
    bool due   = !data->audio_suspended && (data->request_audio || (data->audio_watched && now >= d->next_audio));
    if(!data->audio_watched) d->next_audio = 0;
    if(!d->audio_reader && (due || (d->queued && data->playback != PLAYBACK_WAIT))) {
        d->worker_session = data->audio_session;
        d->inspect_inputs = data->input_watched;
        d->input_filter   = data->preferences.mic;
        d->input_command  = data->input_command;
        d->input_applied  = false;
        g_atomic_int_set(&d->cancel_input, !d->inspect_inputs);
        d->applying          = d->queued;
        d->worker_target     = d->queued ? d->queued_target : target_of(&d->committed.prefs);
        d->worker_generation = g_atomic_int_get(&d->generation);
        d->queued            = false;
        data->request_audio  = false;
        d->next_audio        = now + 2 * G_USEC_PER_SEC;
        d->audio_reader      = g_thread_try_new("setting-audio", read_audio, d, NULL);
        if(!d->audio_reader) {
            data->audio            = (audio_inventory_t){.status = AUDIO_UNREADABLE};
            data->audio_changed    = true;
            data->playback         = PLAYBACK_FAILED;
            data->input_failed     = data->input_command.op != INPUT_NO_WRITE;
            data->input_command.op = INPUT_NO_WRITE;
            d->applying            = false;
        }
    }
    data->playback_busy = (d->applying || d->queued) && data->playback != PLAYBACK_WAIT;
    if(before != data->playback || busy != data->playback_busy) data->audio_changed = true;
}

static bool poll_device(settings_data_t * data, uint32_t elapsed)
{
    device_t * d = data->preferences.context;
    if(!d && data->usb_refresh) {
        data->usb_refresh  = false;
        data->info_changed = true;
        return true;
    }
    if(!d || data->preferences.dragging) return false;
    poll_info(data, d, elapsed);
    pgs_settings_event_t e;
    while(pgs_settings_poll(d->client, &e)) {
        receive(data, &e);
    }
    poll_audio(data, d);
    poll_keyboard(data, d);
    if(d->dirty && !data->preferences.failed) {
        if(d->delay > elapsed)
            d->delay -= elapsed;
        else
            flush(data);
    }
    return data->preferences_changed || data->display_changed || data->info_changed || data->battery_changed ||
           data->keyboard_changed || data->audio_changed;
}

static bool prepare_action(settings_data_t * data, setting_id_t action)
{
    device_t * d = data->preferences.context;
    flush(data);
    if(data->preferences.busy) return false;
    if(action != KEY_SYSTEM_RESET) return true;
    if(!d || !d->committed.can_reset) return false;
    d->confirmation = d->committed;
    return true;
}

static system_result_t system_action(settings_data_t * data, setting_id_t action, int * job)
{
    if(action == KEY_SYSTEM_LOADER || action == KEY_SYSTEM_RESTART)
        return platform_reboot(action == KEY_SYSTEM_LOADER, job);
    device_t * d = data->preferences.context;
    if(!d || action != KEY_SYSTEM_RESET) return SYSTEM_FAILED;
    if(*job) return (unsigned)*job == d->reset_job ? d->reset : SYSTEM_FAILED;
    if(data->preferences.busy) return SYSTEM_FAILED;
    d->job = pgs_settings_reset(d->client, &d->confirmation);
    if(!d->job) return SYSTEM_FAILED;
    d->sent_session = data->audio_session;
    *job = d->reset_job = d->job;
    d->reset            = SYSTEM_PENDING;
    project(data);
    return SYSTEM_PENDING;
}

const settings_backend_t settings_default_backend = {
    .load    = load,
    .stage   = stage,
    .flush   = flush,
    .refresh = refresh,
    .close   = close_device,
    .poll    = poll_device,
    .apps    = &platform_apps_backend,
#if !defined(PC_SIM) || !PC_SIM
    .clock  = &(const clock_backend_t){.read = pgs_clock_read, .save = pgs_clock_save},
    .backup = &backup_provider,
    .ota    = &ota_provider,
    .proxy  = &device_proxy_backend,
#endif
    .prepare_action = prepare_action,
    .system_action  = system_action,
#ifdef PGS_SETTING_DEVICE_WLAN
    .wifi = &device_wifi_backend,
#endif
    /* No Bluetooth provider while paused: never start discovery or reconnect jobs. */
};
