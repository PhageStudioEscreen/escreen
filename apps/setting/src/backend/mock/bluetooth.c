#include "backend/bluetooth_backend.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Deliberately interleave the device classes. Sorting and folding belong
 * to the list controller, not the adapter or discovery callback order. */
enum { FIRST = 1, SECOND = 2, BOTH = FIRST | SECOND };
typedef struct
{
    bt_device_t device;
    unsigned scans;
} mock_device_t;

static const mock_device_t catalog[] = {
    {{"Keychron K3", "F2:19:86:30:7D:04", "BLE · HID", BT_KEYBOARD, BT_PASSKEY, -42, 86, .paired = true,
      .connected = true},
     BOTH},
    {{"Room Sensor", "C8:01:25:11:3B:10", "BLE · GATT", BT_SENSOR, BT_JUST_WORKS, -39, -1, .paired = false}, BOTH},
    {{"Pebble M350", "E4:20:16:54:2C:B1", "BLE · HID", BT_MOUSE, BT_JUST_WORKS, -57, 72, .paired = true}, FIRST},
    {{"Soundcore Q30", "D4:42:19:CA:7E:01", "A2DP / HFP", BT_HEADPHONES, BT_JUST_WORKS, -46, 90,
      .has_microphone = true},
     BOTH},
    {{"Band 8", "DE:80:3E:77:10:C3", "BLE · GATT", BT_WATCH, BT_COMPARE, -55, 61, .paired = false}, BOTH},
    {{"MX Anywhere 3", "CB:5F:28:BD:C3:30", "BLE · HID", BT_MOUSE, BT_JUST_WORKS, -53, 78, .paired = false}, BOTH},
    {{"K380 蓝牙键盘", "C2:01:9F:36:21:8B", "Bluetooth HID", BT_KEYBOARD, BT_PASSKEY, -62, 93, .paired = false}, BOTH},
    {{"Desk Speaker", "04:B2:50:47:03:EA", "A2DP", BT_SPEAKER, BT_JUST_WORKS, -35, -1, .paired = false}, BOTH},
    {{"Beacon 042", "D8:38:46:37:01:36", "BLE", BT_BEACON, BT_BROADCAST_ONLY, -69, -1, .paired = false}, FIRST},
    {{"Studio Buds", "88:16:67:09:1D:74", "A2DP / HFP", BT_HEADPHONES, BT_JUST_WORKS, -60, 85, .has_microphone = true},
     SECOND},
    {{"Smart Tag", "FA:31:04:82:5E:01", "BLE", BT_TRACKER, BT_JUST_WORKS, -77, -1, .paired = false}, BOTH},
    {{"Pro Controller", "FA:72:05:82:5E:02", "Bluetooth HID", BT_GAMEPAD, BT_JUST_WORKS, -43, 82, .paired = false},
     BOTH},
    {{"触控板", "D2:8C:00:7A:92:18", "BLE · HID", BT_HID, BT_JUST_WORKS, -54, 69, .paired = false}, BOTH},
    {{"Pixel 9", "F2:24:88:CC:92:21", "Bluetooth PAN", BT_PHONE, BT_COMPARE, -44, -1, .paired = false}, BOTH},
    {{"ThinkBook", "74:2B:B0:AA:C4:A8", "Bluetooth PAN", BT_LAPTOP, BT_COMPARE, -51, -1, .paired = false}, BOTH},
    {{"标签打印机", "A8:91:30:8E:BE:AB", "SPP", BT_PRINTER, BT_JUST_WORKS, -64, -1, .paired = false}, BOTH},
    {{"Media Remote", "E8:41:0B:5A:6B:50", "BLE · HID", BT_REMOTE, BT_JUST_WORKS, -57, 68, .paired = false}, BOTH},
    {{"客厅平板", "02:40:FB:01:D2:52", "Bluetooth PAN", BT_TABLET, BT_COMPARE, -58, -1, .paired = false}, BOTH},
    {{"Studio Mic", "92:0A:7C:87:0E:22", "HFP", BT_MICROPHONE, BT_JUST_WORKS, -52, 95, .has_microphone = true}, BOTH},
    {{"客厅电视", "0A:50:45:8D:C6:30", "AVRCP", BT_TV, BT_COMPARE, -67, -1, .paired = false}, BOTH},
    {{"Office Headset", "34:8D:27:86:19:A6", "A2DP / HFP", BT_HEADSET, BT_JUST_WORKS, -72, 76, .has_microphone = true},
     BOTH},
    {{"Pocket Camera", "AB:23:8F:8D:3F:13", "BLE · GATT", BT_CAMERA, BT_COMPARE, -74, 54, .paired = false}, BOTH},
    {{"", "D2:BC:09:BA:4C:7A", "BLE", BT_OTHER, BT_JUST_WORKS, -78, -1, .paired = false}, BOTH},
};

static void publish_scan(bt_snapshot_t * s)
{
    unsigned snapshot = s->scan_generation % 2 ? SECOND : FIRST;
    for(int i = 0; i < s->count && i < BT_CAPACITY; i++)
        s->devices[i].visible = (unsigned)i < sizeof(catalog) / sizeof(catalog[0]) && (catalog[i].scans & snapshot);
}

static void init(bt_snapshot_t * s)
{
    enum { COUNT = sizeof(catalog) / sizeof(catalog[0]) };
    _Static_assert((int)COUNT <= (int)BT_CAPACITY, "Bluetooth catalog exceeds slot count");
    *s = (bt_snapshot_t){
        .name = "EScreen 191", .enabled = true, .simulated = true, .audio_output = BT_SYSTEM_AUDIO, .count = COUNT};
    for(int i = 0; i < s->count; i++) s->devices[i] = catalog[i].device;
    publish_scan(s);
#ifndef PGS_SETTING_TESTS_ONLY
    /* Preview the board's read-only peer details without accessing a PC bus. */
    const char * mode = getenv("PGS_SIM_BT");
    if(mode && (!strcmp(mode, "ready") || !strcmp(mode, "delayed"))) {
        s->status               = BT_READY;
        s->binding              = 1;
        s->background           = true;
        s->discoverable_timeout = 180;
        for(int i = 0; i < s->count; i++) {
            s->token[i] = i + 1;
            if(!strcmp(mode, "delayed")) s->devices[i].visible = s->devices[i].connected = s->devices[i].paired = false;
            if(s->devices[i].connected && s->devices[i].type == BT_KEYBOARD)
                s->devices[i].transport = "HID · 已识别键盘";
        }
    } else if(mode && !strcmp(mode, "waiting")) {
        *s = (bt_snapshot_t){.status = BT_SERVICE_DOWN, .simulated = true, .audio_output = BT_SYSTEM_AUDIO};
    }
#endif
}

static void cancel(bt_snapshot_t * s)
{
    s->flow = (bt_flow_t){0};
}

static void set_stage(bt_snapshot_t * s)
{
    static const uint32_t duration[] = {
        [BT_LINK] = 850, [BT_AUTH] = 850, [BT_BOND] = 900, [BT_SERVICES] = 1050, [BT_DROP] = 950, [BT_REMOVE] = 700};
    bt_flow_t * f = &s->flow;
    f->elapsed_ms = 0;
    if(f->step == f->count) {
        f->committed   = false;
        f->duration_ms = 950;
        return;
    }
    bt_step_t stage = f->steps[f->step];
    f->duration_ms  = duration[stage];
    f->committed    = s->status == BT_READY && stage == BT_REMOVE;
    if(stage == BT_AUTH && s->devices[f->id].pairing != BT_JUST_WORKS) {
        f->waiting     = true;
        f->code        = (387214 + f->id * 13753 + s->scan_generation * 139) % 1000000;
        f->duration_ms = 30000;
        if(s->status == BT_READY) {
            f->prompt    = s->devices[f->id].pairing == BT_PASSKEY ? BT_DISPLAY_CODE : BT_MATCH_CODE;
            f->challenge = 1;
            snprintf(f->pin, sizeof(f->pin), "%06u", f->code);
        }
    }
}

static void start(bt_snapshot_t * s, bt_operation_t op, int id)
{
    bt_flow_t * f = &s->flow;
    if(!s->enabled || f->op != BT_IDLE) return;
    if(op == BT_SCANNING) {
        *f = (bt_flow_t){.op = op, .id = -1, .duration_ms = 1800};
        return;
    }
    if(op != BT_DISABLE) {
        if(!bt_valid_id(s, id)) return;
        const bt_device_t * d = &s->devices[id];
        if(op == BT_PAIR || op == BT_CONNECT) {
            if((!d->visible && !(s->status == BT_READY && d->paired)) || d->connected ||
               d->pairing == BT_BROADCAST_ONLY || d->paired != (op == BT_CONNECT))
                return;
        } else if(op == BT_FORGET) {
            if(!d->paired) return;
        } else if(op != BT_DISCONNECT || !d->connected)
            return;
    }
    *f = (bt_flow_t){.op = op, .id = id};
    if(op == BT_PAIR || op == BT_CONNECT) {
        f->steps[f->count++] = BT_LINK;
        if(op == BT_PAIR) {
            f->steps[f->count++] = BT_AUTH;
            f->steps[f->count++] = BT_BOND;
        }
        f->steps[f->count++] = BT_SERVICES;
    } else {
        if(op != BT_FORGET || s->devices[id].connected) f->steps[f->count++] = BT_DROP;
        if(op == BT_FORGET) f->steps[f->count++] = BT_REMOVE;
    }
    set_stage(s);
}

static void confirm(bt_snapshot_t * s)
{
    bt_flow_t * f = &s->flow;
    if(!f->waiting) return;
    f->waiting = false;
    f->prompt  = BT_NO_PROMPT;
    f->step++;
    set_stage(s);
}

static void power(bt_snapshot_t * s, bool enabled)
{
    if(!enabled) {
        start(s, BT_DISABLE, -1);
    } else {
        s->enabled = true;
        start(s, BT_SCANNING, -1);
    }
}

static void discoverable(bt_snapshot_t * s, bool enabled)
{
    s->discoverable = s->enabled && enabled;
}

static bool rename_local(bt_snapshot_t * s, const char * name)
{
    if(!name || !*name || strlen(name) > BT_NAME_MAX) return false;
    snprintf(s->name, sizeof(s->name), "%s", name);
    return true;
}

static void reconnect(bt_snapshot_t * s, int id, bool enable)
{
    if(s->status != BT_READY || !s->enabled || !bt_valid_id(s, id) || !s->devices[id].paired) return;
    s->devices[id].retry = !enable ? BT_RETRY_OFF : s->devices[id].connected ? BT_RETRY_ON : BT_RETRY_WAIT;
}

static void set_audio_output(bt_snapshot_t * s, int id)
{
    if(id == BT_SYSTEM_AUDIO || bt_can_play(s, id)) s->audio_output = id;
}

static int first_audio(const bt_snapshot_t * s)
{
    for(int i = 0; i < s->count; i++)
        if(bt_can_play(s, i)) return i;
    return BT_SYSTEM_AUDIO;
}

static void finish(bt_snapshot_t * s)
{
    bt_flow_t * f = &s->flow;
    if(f->op == BT_DISABLE) {
        s->enabled = s->discoverable = false;
        s->audio_output              = BT_SYSTEM_AUDIO;
        for(int i = 0; i < s->count; i++) s->devices[i].connected = s->devices[i].visible = false;
        return;
    }
    bt_device_t * d = &s->devices[f->id];
    if(f->op == BT_PAIR || f->op == BT_CONNECT) {
        /* Only the first audio link takes over automatically. Additional
         * connections preserve both a selected device and an explicit opt-out. */
        bool first   = bt_is_audio(d) && first_audio(s) == BT_SYSTEM_AUDIO;
        d->connected = d->paired = true;
        if(d->retry != BT_RETRY_OFF) d->retry = BT_RETRY_ON;
        if(s->status == BT_READY && d->type == BT_KEYBOARD)
            d->transport = "HID · 已识别键盘";
        else if(s->status == BT_READY && d->type == BT_MOUSE)
            d->transport = "HID · 已识别鼠标";
        else if(s->status == BT_READY && bt_is_audio(d))
            d->transport = "A2DP · SBC";
        else if(first)
            set_audio_output(s, f->id);
    } else {
        d->connected = false;
        if(s->status == BT_READY) d->transport = NULL;
        if(s->audio_output == f->id) set_audio_output(s, first_audio(s));
        if(f->op == BT_FORGET) {
            d->paired = false;
            d->retry  = BT_RETRY_OFF;
        } else if(d->retry != BT_RETRY_OFF)
            d->retry = BT_RETRY_PAUSED;
    }
}

static bool poll(bt_snapshot_t * s, uint32_t ms)
{
    bt_flow_t * f = &s->flow;
    bool changed  = false;
    if(f->count && f->step < f->count && f->op != BT_DISABLE &&
       (!bt_valid_id(s, f->id) || ((f->op == BT_PAIR || f->op == BT_CONNECT) && !s->devices[f->id].visible))) {
        cancel(s);
        return true;
    }
    /* In the hardware preview, a saved peripheral can return with a later
     * scan. Don't trigger a pairing dialog or select a media output. */
    if(s->status == BT_READY && s->enabled && f->op == BT_IDLE) {
        for(int i = 0; i < s->count; i++) {
            bt_device_t * d = &s->devices[i];
            if(d->retry != BT_RETRY_WAIT || !d->paired || !d->visible || d->connected) continue;
            d->retry     = BT_RETRY_ON;
            d->connected = true;
            if(d->type == BT_KEYBOARD) d->transport = "HID · 已识别键盘";
            if(d->type == BT_MOUSE) d->transport = "HID · 已识别鼠标";
            if(bt_is_audio(d)) d->transport = "A2DP · SBC";
            changed = true;
        }
    }
    while(f->duration_ms) {
        uint32_t left = f->duration_ms - f->elapsed_ms;
        if(ms < left) {
            /* Publish only whole-second changes while waiting for a passkey. */
            if(f->waiting && (left - 1) / 1000 != (left - ms - 1) / 1000) changed = true;
            f->elapsed_ms += ms;
            break;
        }
        ms -= left;
        changed = true;
        if(f->op == BT_SCANNING) {
            s->scan_generation++;
            publish_scan(s);
            cancel(s);
            break;
        }
        if(f->waiting) {
            f->waiting     = false;
            f->failed      = true;
            f->duration_ms = 0;
            break;
        }
        if(f->step == f->count) {
            cancel(s);
            break;
        }
        if(++f->step == f->count) finish(s);
        set_stage(s);
    }
    return changed;
}

const bt_backend_t mock_bluetooth_backend = {.init             = init,
                                             .power            = power,
                                             .discoverable     = discoverable,
                                             .rename           = rename_local,
                                             .set_audio_output = set_audio_output,
                                             .reconnect        = reconnect,
                                             .start            = start,
                                             .confirm          = confirm,
                                             .cancel           = cancel,
                                             .poll             = poll};
