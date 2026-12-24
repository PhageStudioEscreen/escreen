#include "menus/audio/view.h"
#include "ui/controls.h"
#include "menus/sound/mute/option.h"
#include "menus/microphone/mute/option.h"

static ui_pairs_t rows;
static lv_obj_t *mute_focus, *slider, *reading;
static int slider_device;

static const settings_item_t * mute_item(void)
{
    return setting_ui.model.page == PAGE_MICROPHONE ? &mic_mute_option : &mute_option;
}

static void show_focus(void)
{
    settings_model_t * m = &setting_ui.model;
    int focus            = audio_state(m)->mute_focus ? AUDIO_MUTE : m->tile;
    bool muted           = settings_number(m, mute_item()->key);
    lv_obj_update_flag(mute_focus, LV_OBJ_FLAG_HIDDEN, focus != AUDIO_MUTE);
    ui_pairs_focus(&rows, focus);
    if(focus == AUDIO_LEVEL)
        ui_adjust_footer(true);
    else
        lv_label_set_text(setting_ui.hint_enter, focus == AUDIO_DEVICE ? "进入"
                                                 : focus == AUDIO_MUTE ? (muted ? "取消静音" : "静音")
                                                                       : "切换");
}

static void status(unsigned volume)
{
    const settings_model_t * m = &setting_ui.model;
    int id                     = audio_current_device(m);
    lv_obj_t * label           = setting_ui.status;
    lv_obj_set_style_text_color(label, lv_color_hex(MUTED), 0);
    if(m->write_failed) {
        lv_obj_set_style_text_color(label, lv_color_hex(0xff928f), 0);
        lv_label_set_text(label, "设置未保存，请重试");
    } else if(settings_number(m, mute_item()->key)) {
        lv_obj_set_style_text_color(label, lv_color_hex(CONNECTED), 0);
        lv_label_set_text_fmt(label, "已静音  ·  %s", bt_output_name(&m->bt));
    } else if(!volume) {
        lv_label_set_text(label, "媒体音量为 0");
    } else if(id >= BT_CAPACITY) {
        lv_label_set_text(label, "本机输出");
    } else {
        const bt_device_t * d = &m->bt.state.devices[id];
        if(d->battery >= 0)
            lv_label_set_text_fmt(label, "蓝牙%s  ·  电量 %d%%", bt_type_name(d->type), d->battery);
        else
            lv_label_set_text_fmt(label, "蓝牙%s", bt_type_name(d->type));
    }
}

void audio_mute_switch(void)
{
    settings_model_t * m = &setting_ui.model;
    bool muted           = settings_number(m, mute_item()->key);
    lv_obj_t * side      = ui_box(setting_ui.body, 12, 0, 102, BODY_H, 0, NO_FILL);
    if(settings_can_edit(m, mute_item()->key))
        ui_clickable(side, ui_click_item, m->page == PAGE_MICROPHONE ? MIC_MUTE : SOUND_MUTE);
    lv_obj_t * icon = ui_icon(side, m->home, 51, 62, RADIO_ICON);
    if(muted) lv_obj_set_style_opa(icon, LV_OPA_50, 0);
    lv_obj_t * button = ui_box(side, 2, 112, 98, 38, 11, NO_FILL);
    mute_focus        = ui_radio_focus(button, 11);
    lv_obj_update_flag(mute_focus, LV_OBJ_FLAG_HIDDEN, !audio_state(m)->mute_focus);
    ui_text_at(button, mute_item()->label, base_font_14, WHITE, LV_ALIGN_LEFT_MID, 8, 0);
    ui_radio_switch(button, muted, 22, 19, 0);
}

static void volume_event(lv_event_t * event)
{
    if(setting_ui.dirty) return;
    settings_model_t * m = &setting_ui.model;
    lv_event_code_t code = lv_event_get_code(event);
    if(code == LV_EVENT_PRESSED) {
        m->data.preferences.dragging = true;
        if(settings_select(m, AUDIO_LEVEL)) {
            m->write_failed = false;
            show_focus();
        }
    } else if(code == LV_EVENT_PRESS_LOST) {
        m->data.preferences.dragging = false;
        setting_ui.dirty             = true;
    } else if(code == LV_EVENT_VALUE_CHANGED || code == LV_EVENT_RELEASED) {
        unsigned level = lv_slider_get_value(slider) * settings_item(m, AUDIO_LEVEL).step;
        if(code == LV_EVENT_RELEASED) {
            m->data.preferences.dragging = false;
            if(slider_device == audio_current_device(m)) audio_set_level(m, level);
            settings_flush(m);
            setting_ui.dirty = true;
        } else {
            lv_label_set_text_fmt(reading, "%u%%", level);
            status(level);
        }
    }
}

static void volume_row(const settings_model_t * m)
{
    lv_obj_t * line      = rows.line[AUDIO_LEVEL];
    settings_item_t item = settings_item(m, AUDIO_LEVEL);
    unsigned level       = settings_clamp_level(&item, settings_number(m, item.key));
    status(level);
    ui_box(line, UI_TRACK_X, 17, UI_TRACK_WIDTH, 6, 3, 0x3c3d49);
    slider_device = audio_current_device(m);
    slider        = ui_level_slider(line, AUDIO_LEVEL, settings_can_edit(m, item.key) ? volume_event : NULL);
    lv_obj_null_on_delete(&slider);
    lv_slider_set_value(slider, level / item.step, LV_ANIM_OFF);
    reading = ui_text_at(line, "", base_font_16, WHITE, LV_ALIGN_RIGHT_MID, -14, 0);
    lv_label_set_text_fmt(reading, "%u%%", level);
}

static void show(void)
{
    settings_model_t * m = &setting_ui.model;
    if(audio_state(m)->picking) {
        audio_devices_show();
        return;
    }
    audio_mute_switch();
    ui_pairs_create(&rows, -1);
    volume_row(m);
    lv_obj_t * line = rows.line[AUDIO_DEVICE];
    char text[16];
    lv_obj_t * name =
        ui_text_at(line, settings_value(m, AUDIO_DEVICE, text), base_font_14, MUTED, LV_ALIGN_RIGHT_MID, -36, 0);
    lv_obj_set_style_max_width(name, 250, 0);
    lv_label_set_long_mode(name, LV_LABEL_LONG_SCROLL_CIRCULAR);
    ui_text_at(line, LV_SYMBOL_RIGHT, &lv_font_montserrat_12, MUTED, LV_ALIGN_RIGHT_MID, -15, 0);
    for(int row = AUDIO_FIRST_SWITCH; row <= AUDIO_SECOND_SWITCH; row++)
        ui_radio_switch(rows.line[row], settings_number(m, settings_item(m, row).key), 22, 165, 0);
    show_focus();
}

static bool refresh(void)
{
    return slider && lv_obj_has_state(slider, LV_STATE_PRESSED) &&
           slider_device == audio_current_device(&setting_ui.model);
}

const settings_view_t audio_view = {.refresh = refresh, .show = show};
