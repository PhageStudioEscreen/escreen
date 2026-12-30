#include "menus/audio/view.h"

#include <string.h>

static void heading(settings_model_t * m)
{
    const settings_audio_t * s = audio_state(m);
    const bt_snapshot_t * bt   = &m->bt.state;
    if(m->page == PAGE_MICROPHONE) {
        bool muted = settings_number(m, KEY_MIC_MUTE);
        audio_mute_switch();
        if(s->mute_focus)
            lv_label_set_text(setting_ui.hint_enter, muted ? "取消静音" : "静音");
        else
            lv_label_set_text(setting_ui.hint_enter, s->focus == mic_current_input(m) ? "设置" : "切换");
        if(m->write_failed) {
            lv_obj_set_style_text_color(setting_ui.status, lv_color_hex(0xff928f), 0);
            lv_label_set_text(setting_ui.status, "设置未保存，请重试");
        } else {
            if(muted) lv_obj_set_style_text_color(setting_ui.status, lv_color_hex(CONNECTED), 0);
            lv_label_set_text_fmt(setting_ui.status, "%s%d 个可用输入", muted ? "已静音  ·  " : "", s->count);
        }
        return;
    }
    const bt_device_t * device = bt_valid_id(bt, s->focus) ? &bt->devices[s->focus] : NULL;
    ui_radio_heading_icon("声音  /  输出设备", "", device ? bt_type_name(device->type) : "本机", MUTED,
                          device ? bt_device_icon(device->type) : NULL);
    lv_label_set_text(setting_ui.hint_enter, s->focus == audio_current_device(m) ? "确认" : "切换");
    lv_obj_set_style_text_font(setting_ui.status, base_font_14, 0);
    lv_obj_set_style_text_color(setting_ui.status, lv_color_hex(m->write_failed ? 0xff928f : MUTED), 0);
    if(m->write_failed)
        lv_label_set_text(setting_ui.status, "切换失败，请重试");
    else if(!m->bt.backend || !m->bt.backend->set_audio_output)
        lv_label_set_text(setting_ui.status, "蓝牙音频不可用");
    else if(!bt->enabled)
        lv_label_set_text(setting_ui.status, "蓝牙已关闭");
    else if(s->count == 1)
        lv_label_set_text(setting_ui.status, "未连接蓝牙音频设备");
    else
        lv_label_set_text_fmt(setting_ui.status, "已连接 %d 台蓝牙音频设备", s->count - 1);
}

static void open_settings(lv_event_t * event)
{
    int id = (int)(intptr_t)lv_event_get_user_data(event);
    if(!setting_ui.dirty && settings_select(&setting_ui.model, id))
        setting_ui.dirty = settings_input(&setting_ui.model, NAV_RIGHT);
}

static void device_row(lv_obj_t * group, int y, int id)
{
    settings_model_t * m     = &setting_ui.model;
    bool mic                 = m->page == PAGE_MICROPHONE;
    const bt_snapshot_t * bt = &m->bt.state;
    bool focused             = !audio_state(m)->mute_focus && audio_state(m)->focus == id;
    bool active              = id == audio_current_device(m);
    lv_obj_t * line          = ui_box(group, 0, y, 402, 41, 0, PANEL);
    if(focused)
        ui_radio_focus(line, 10);
    else if(y)
        ui_box(line, 13, 0, 376, 1, 0, 0x303136);
    ui_clickable(line, ui_click_item, id);
    const bt_device_t * d = bt_valid_id(bt, id) ? &bt->devices[id] : NULL;
    const char * name     = mic ? mic_input_name(m, id) : d ? bt_device_name(d) : "系统声卡";
    const char * hint     = active ? (mic ? "当前输入" : "当前输出") : d ? bt_type_name(d->type) : "本机";
    int inset             = mic ? 42 : 0;
    lv_obj_t * title      = ui_text_at(line, name, base_font_16, WHITE, LV_ALIGN_LEFT_MID, 14, 0);
    if(lv_text_get_width(name, strlen(name), base_font_16, 0) > 270 - inset) {
        lv_obj_set_size(title, 270 - inset, lv_font_get_line_height(base_font_16));
        lv_obj_update_layout(title);
        lv_label_set_long_mode(title, focused ? LV_LABEL_LONG_SCROLL_CIRCULAR : LV_LABEL_LONG_DOT);
    }
    ui_text_at(line, hint, base_font_14, active ? CONNECTED : MUTED, LV_ALIGN_RIGHT_MID, (active ? -36 : -14) - inset,
               0);
    if(active) ui_text_at(line, LV_SYMBOL_OK, &lv_font_montserrat_12, CONNECTED, LV_ALIGN_RIGHT_MID, -14 - inset, 0);
    if(mic) {
        lv_obj_t * gear = ui_box(line, 360, 3, 36, 35, 8, 0x2b2c35);
        ui_center(gear, LV_SYMBOL_SETTINGS, &lv_font_montserrat_16, WHITE, 0, 0);
        ui_clickable(gear, open_settings, id);
    }
}

void audio_devices_show(void)
{
    settings_model_t * m       = &setting_ui.model;
    const settings_audio_t * s = audio_state(m);
    if(m->data.audio.status) {
        audio_inventory_show();
        return;
    }
    heading(m);
    int pinned = s->count && s->ids[0] >= BT_CAPACITY;
    if(pinned) {
        lv_obj_t * local = ui_box(setting_ui.body, 122, 0, 402, 41, 10, PANEL);
        lv_obj_set_style_clip_corner(local, true, 0);
        device_row(local, 0, s->ids[0]);
    }
    int count = s->count - pinned;
    if(!count) return;
    int y              = pinned ? 48 : 0;
    int visible        = LV_MIN(count, AUDIO_VISIBLE_ROWS - pinned);
    int list_height    = 41 * visible;
    lv_obj_t * devices = ui_box(setting_ui.body, 122, y, 402, list_height, 10, PANEL);
    lv_obj_set_style_clip_corner(devices, true, 0);
    for(int i = 0; i < visible; i++) device_row(devices, 41 * i, s->ids[pinned + s->top + i]);
    if(count > visible) {
        int height      = list_height * visible / count;
        int top         = (list_height - height) * s->top / (count - visible);
        lv_obj_t * rail = ui_box(setting_ui.body, 529, y, 3, list_height, 2, PANEL);
        ui_accent_gradient(ui_box(rail, 0, top, 3, height, 2, AZURE), LV_GRAD_DIR_VER);
    }
}
