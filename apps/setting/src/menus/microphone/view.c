#include "menus/audio/view.h"
#include "ui/controls.h"

static ui_pairs_t rows;
static lv_obj_t *slider, *reading;
static int slider_target;

static void gain_event(lv_event_t * event)
{
    if(setting_ui.dirty) return;
    settings_model_t * m = &setting_ui.model;
    lv_event_code_t code = lv_event_get_code(event);
    if(code == LV_EVENT_PRESSED) {
        if(settings_select(m, MIC_GAIN)) {
            bool built_in = mic_is_builtin(m, slider_target);
            if(built_in) ui_pairs_focus(&rows, MIC_GAIN);
            ui_adjust_footer(built_in);
        }
    } else if(code == LV_EVENT_PRESS_LOST) {
        setting_ui.dirty = true;
    } else if(code == LV_EVENT_VALUE_CHANGED || code == LV_EVENT_RELEASED) {
        unsigned gain = lv_slider_get_value(slider) * settings_item(m, MIC_GAIN).step;
        if(code == LV_EVENT_RELEASED) {
            if(mic_in_detail(m) && m->microphone.focus == slider_target) mic_set_gain(m, gain);
            setting_ui.dirty = true;
        } else
            lv_label_set_text_fmt(reading, "%u%%", gain);
    }
}

static void gain_slider(lv_obj_t * parent, bool single)
{
    const settings_model_t * m = &setting_ui.model;
    slider_target              = m->microphone.focus;
    unsigned gain              = settings_number(m, KEY_MIC_GAIN);
    ui_box(parent, single ? 75 : UI_TRACK_X, single ? 118 : 17, single ? 252 : UI_TRACK_WIDTH, 6, 3, 0x3c3d49);
    slider = ui_level_slider(parent, MIC_GAIN, gain_event);
    lv_obj_null_on_delete(&slider);
    if(single) {
        lv_obj_set_width(slider, 252);
        lv_obj_align(slider, LV_ALIGN_CENTER, 0, 36);
        reading = ui_center(parent, "", base_font_24, WHITE, 0, -12);
    } else
        reading = ui_text_at(parent, "", base_font_16, WHITE, LV_ALIGN_RIGHT_MID, -14, 0);
    lv_slider_set_value(slider, gain / settings_item(m, MIC_GAIN).step, LV_ANIM_OFF);
    lv_label_set_text_fmt(reading, "%u%%", gain);
}

static void gain_only(void)
{
    lv_obj_t * panel     = ui_box(setting_ui.body, 122, 0, 402, BODY_H, 14, PANEL);
    settings_item_t item = settings_item(&setting_ui.model, MIC_GAIN);
    unsigned gain        = settings_number(&setting_ui.model, item.key);
    ui_center(panel, item.label, base_font_16, MUTED, 0, -46);
    gain_slider(panel, true);
    for(int i = 0; i < 2; i++) {
        lv_obj_t * button = ui_box(panel, i ? 344 : 16, 101, 42, 40, 10, 0x292a34);
        ui_center(button, i ? LV_SYMBOL_PLUS : LV_SYMBOL_MINUS, &lv_font_montserrat_16, WHITE, 0, 0);
        if(i ? gain < item.maximum : gain > item.minimum)
            ui_clickable(button, ui_click_key, i ? NAV_RIGHT : NAV_LEFT);
        else
            lv_obj_set_style_opa(button, LV_OPA_40, 0);
    }
    ui_adjust_footer(false);
}

static void built_in_controls(const settings_model_t * m)
{
    bool manual = audio_level_enabled(m);
    ui_pairs_create(&rows, manual ? -1 : MIC_GAIN);
    if(manual)
        gain_slider(rows.line[MIC_GAIN], false);
    else
        ui_text_at(rows.line[MIC_GAIN], "自动", base_font_16, WHITE, LV_ALIGN_RIGHT_MID, -14, 0);
    for(int row = MIC_AUTO_GAIN; row <= MIC_NOISE_REDUCTION; row++)
        ui_radio_switch(rows.line[row], settings_number(m, settings_item(m, row).key), 22, 165, 0);
    ui_pairs_focus(&rows, m->tile);
    if(m->tile == MIC_GAIN)
        ui_adjust_footer(true);
    else
        lv_label_set_text(setting_ui.hint_enter, "切换");
}

static void detail(const settings_model_t * m)
{
    int id            = m->microphone.focus;
    bool active       = id == mic_current_input(m);
    const char * icon = id < BT_CAPACITY ? bt_device_icon(m->bt.state.devices[id].type) : NULL;
    ui_radio_heading_icon("麦克风  /  设备设置", mic_input_name(m, id), active ? "当前输入" : "未选用",
                          active ? CONNECTED : MUTED, icon);
    if(m->write_failed) {
        lv_obj_set_style_text_color(setting_ui.status, lv_color_hex(0xff928f), 0);
        lv_label_set_text(setting_ui.status, "设置未保存，请重试");
    }
    if(mic_is_builtin(m, id))
        built_in_controls(m);
    else
        gain_only();
}

static void no_microphone(void)
{
    ui_footer(false, true);
    lv_label_set_text(setting_ui.status, "");
    lv_obj_t * side = ui_box(setting_ui.body, 12, 0, 102, BODY_H, 0, NO_FILL);
    ui_clickable(side, ui_click_key, NAV_BACK);
    lv_obj_t * icon = ui_icon(side, setting_ui.model.home, 51, BODY_H / 2, RADIO_ICON);
    lv_obj_set_style_opa(icon, LV_OPA_50, 0);
    lv_obj_t * panel = ui_box(setting_ui.body, 122, 0, 402, BODY_H, 14, PANEL);
    ui_center(panel, "暂无可用麦克风", base_font_18, WHITE, 0, -13);
    ui_center(panel, setting_ui.model.bt.backend ? "可在蓝牙设置中连接麦克风或带麦耳机" : "请连接麦克风后重试",
              base_font_14, MUTED, 0, 14);
}

static void show(void)
{
    settings_model_t * m = &setting_ui.model;
    if(m->data.audio.status)
        audio_inventory_show();
    else if(!m->microphone.count)
        no_microphone();
    else if(mic_in_detail(m))
        detail(m);
    else
        audio_devices_show();
}

static bool refresh(void)
{
    const settings_model_t * m = &setting_ui.model;
    return slider && lv_obj_has_state(slider, LV_STATE_PRESSED) && mic_in_detail(m) &&
           slider_target == m->microphone.focus && audio_level_enabled(m);
}

const settings_view_t microphone_view = {.refresh = refresh, .show = show};
